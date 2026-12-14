/*
 * Pulse Arcade
 * Copyright (C) 2026 Apollo Automation
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * This program is free software: you can redistribute it and/or modify it
 * under the terms of the GNU General Public License as published by the Free
 * Software Foundation, either version 3 of the License, or (at your option)
 * any later version. See the LICENSE file at the top of this project.
 */
#include "arcade.h"

#include <cinttypes>
#include <cstdio>
#include <cstring>

#include <esp_app_desc.h>
#include <esp_heap_caps.h>
#include <esp_ota_ops.h>
#include <esp_system.h>
#include <esp_task_wdt.h>
#include <esp_timer.h>
#include <esp_wifi.h>
#include <hal/wdt_hal.h>
#include <nvs.h>
#include <soc/rtc.h>

#include "esphome/components/logger/logger.h"
#include "esphome/core/application.h"
#include "esphome/core/hal.h"
#include "esphome/core/log.h"

#include "blackbox.h"
#include "bmp.h"
#include "boot_guard.h"
#include "doom_game.h"
#include "layout_map.h"
#include "pattern.h"
#ifdef USE_ARCADE_DOOM
#include "doom_picture.h"
#include "key_query.h"
#include "panels/scan_patterns.h"
#include "pd_picture.h"
#include "hub75_config.h"
// The panel model assumes 8 bit planes.
static_assert(HUB75_BIT_DEPTH == arcade::PANEL_BITS, "arcade needs hub75 bit_depth 8");
#endif

namespace arcade {

static const char *const TAG = "arcade";
static constexpr uint32_t FRAME_MS = 33;
static constexpr uint32_t NO_WIFI_RESTART_MS = 10000;
static constexpr size_t LOG_SIZE = 8192;
static constexpr size_t BLACKBOX_JSON_SIZE = 8192;
static constexpr size_t STATE_JSON_SIZE = 4096;

// Same access trick as Pulse's panel_layout.cpp.
struct ConfigTag {
  using type = Hub75Config esphome::hub75::HUB75Display::*;
  friend type get(ConfigTag);
};
template<typename Tag, typename Tag::type M> struct Rob {
  friend typename Tag::type get(Tag) { return M; }
};
template struct Rob<ConfigTag, &esphome::hub75::HUB75Display::config_>;

static Hub75PanelLayout to_driver(DriverLayout l) {
  switch (l) {
    case DriverLayout::TOP_RIGHT_DOWN:
      return Hub75PanelLayout::TOP_RIGHT_DOWN;
    case DriverLayout::TOP_RIGHT_DOWN_ZIGZAG:
      return Hub75PanelLayout::TOP_RIGHT_DOWN_ZIGZAG;
    case DriverLayout::TOP_LEFT_DOWN:
      return Hub75PanelLayout::TOP_LEFT_DOWN;
    default:
      return Hub75PanelLayout::HORIZONTAL;
  }
}

static wdt_hal_context_t s_rwdt = RWDT_HAL_CONTEXT_DEFAULT();
static std::atomic<bool> s_rwdt_armed{false};
// Loop and game task may both feed.
static portMUX_TYPE s_rwdt_mux = portMUX_INITIALIZER_UNLOCKED;

static void feed_rwdt() {
  if (!s_rwdt_armed)
    return;
  portENTER_CRITICAL(&s_rwdt_mux);
  wdt_hal_write_protect_disable(&s_rwdt);
  wdt_hal_feed(&s_rwdt);
  wdt_hal_write_protect_enable(&s_rwdt);
  portEXIT_CRITICAL(&s_rwdt_mux);
}

void feed_guards() {
  if (esp_task_wdt_status(nullptr) == ESP_OK)
    esp_task_wdt_reset();
  feed_rwdt();
}

static bool nvs_blob(nvs_handle_t h, const char *key, uint8_t *buf, size_t cap, size_t *len) {
  size_t n = 0;
  if (nvs_get_blob(h, key, nullptr, &n) != ESP_OK || n > cap)
    return false;
  *len = n;
  return nvs_get_blob(h, key, buf, len) == ESP_OK;
}

void ArcadeProbe::read_settings_() {
  // Static: keeps passwords off the loop stack.
  static uint8_t list[LIST_SIZE], slot[SLOT_SIZE];
  uint8_t layout[4], layout_v1[1], bright[4], setup[4], power[POWER_LOG_SIZE];
  size_t list_len = 0, slot_len = 0, layout_len = 0, v1_len = 0, bright_len = 0, setup_len = 0, power_len = 0;
  // Unknown power history: stay at the brownout cap.
  this->brightness_ = power_limited(this->default_brightness_, true);
  nvs_handle_t h;
  this->nvs_open_err_ = nvs_open(NVS_NAMESPACE, NVS_READONLY, &h);
  if (this->nvs_open_err_ != ESP_OK) {
    ESP_LOGE(TAG, "Pulse settings unreadable: %s", esp_err_to_name(this->nvs_open_err_));
    return;
  }
  const bool has_list = nvs_blob(h, KEY_WIFI_LIST, list, sizeof(list), &list_len);
  const bool has_slot = nvs_blob(h, KEY_WIFI_SLOT, slot, sizeof(slot), &slot_len);
  const bool has_layout = nvs_blob(h, KEY_LAYOUT, layout, sizeof(layout), &layout_len);
  const bool has_v1 = nvs_blob(h, KEY_LAYOUT_V1, layout_v1, sizeof(layout_v1), &v1_len);
  const bool has_bright = nvs_blob(h, KEY_BRIGHTNESS, bright, sizeof(bright), &bright_len);
  const bool has_setup = nvs_blob(h, KEY_WIFI_SETUP, setup, sizeof(setup), &setup_len);
  const bool has_power = nvs_blob(h, KEY_POWER, power, sizeof(power), &power_len);
  nvs_close(h);

  const int listed = has_list ? parse_network_list(list, list_len, this->creds_) : -1;
  const bool slotted = has_slot && parse_wifi_slot(slot, slot_len, this->creds_);
  memset(list, 0, sizeof(list));
  memset(slot, 0, sizeof(slot));
  this->wifi_setup_pending_ = has_setup && wifi_setup_pending(setup, setup_len);
  this->layout_ = parse_layout(has_layout ? layout : nullptr, layout_len, has_v1 ? layout_v1 : nullptr, v1_len);
  this->brightness_saved_ = has_bright && bright_len == sizeof(float);
  this->brightness_ = parse_brightness(has_bright ? bright : nullptr, bright_len, this->min_brightness_,
                                       this->max_brightness_, this->default_brightness_);
  // A brownout here makes Pulse rewrite its power log.
  this->power_guarded_ = has_power && power_guarded(power, power_len);
  this->brightness_ = power_limited(this->brightness_, this->power_guarded_);
  ESP_LOGI(TAG, "Saved networks: %d from Pulse's list, %s from ESPHome's slot, %u to try", listed < 0 ? 0 : listed,
           slotted ? "one more" : "none new", (unsigned) this->creds_.count);
  if (this->wifi_setup_pending_)
    ESP_LOGW(TAG, "Pulse has a Wi-Fi reset pending; not joining");
}

void ArcadeProbe::apply_layout_() {
  if (this->display_ == nullptr)
    return;
  Hub75Config &cfg = this->display_->*get(ConfigTag());
  cfg.layout_cols = this->layout_.cols;
  cfg.layout_rows = this->layout_.rows;
  cfg.layout = to_driver(driver_layout(this->layout_));
  this->width_ = this->layout_.cols * PANEL_PX;
  this->height_ = this->layout_.rows * PANEL_PX;
}

void ArcadeProbe::arm_loop_guard_() {
  const uint32_t ticks = (uint32_t) ((uint64_t) this->loop_guard_ms_ * rtc_clk_slow_freq_get_hz() / 1000ULL);
  wdt_hal_init(&s_rwdt, WDT_RWDT, 0, false);
  wdt_hal_write_protect_disable(&s_rwdt);
  // System reset keeps strapping pins and RTC memory.
  wdt_hal_config_stage(&s_rwdt, WDT_STAGE0, ticks, WDT_STAGE_ACTION_RESET_SYSTEM);
  wdt_hal_config_stage(&s_rwdt, WDT_STAGE1, ticks / 6, WDT_STAGE_ACTION_RESET_RTC);
  wdt_hal_enable(&s_rwdt);
  wdt_hal_write_protect_enable(&s_rwdt);
  s_rwdt_armed = true;
}

void ArcadeProbe::setup() {
  bb_mark(BB_SETUP_START);
  const BootReport &r = boot_report();
  ESP_LOGI(TAG, "Running %s (%s); next boot %s (%s)", r.running, ota_state_name(r.running_state), r.next,
           ota_state_name(r.next_state));
  this->arm_loop_guard_();

  this->log_buf_ = static_cast<char *>(heap_caps_calloc(1, LOG_SIZE, MALLOC_CAP_SPIRAM));
  if (this->log_buf_ != nullptr && esphome::logger::global_logger != nullptr)
    esphome::logger::global_logger->add_log_callback(
        this, [](void *self, uint8_t level, const char *tag, const char *msg, size_t len) {
          static_cast<ArcadeProbe *>(self)->on_log_(level, tag, msg, len);
        });

  this->read_settings_();
  this->apply_layout_();
  bb_mark(BB_SETTINGS_READ, static_cast<uint16_t>(this->creds_.count));
  ESP_LOGI(TAG, "Layout %ux%u, wiring %s (%s), brightness %u (%s%s)", this->layout_.cols, this->layout_.rows,
           wiring_name(this->layout_.wiring), this->layout_.source == 0 ? "default" : "saved", this->brightness_,
           this->brightness_saved_ ? "saved" : "default", this->power_guarded_ ? ", brownout cap" : "");

  this->frame_lock_ = xSemaphoreCreateMutex();
  this->frame_ = static_cast<uint8_t *>(
      heap_caps_calloc(1, (size_t) this->width_ * this->height_ * 3, MALLOC_CAP_SPIRAM));
  if (this->frame_lock_ == nullptr || this->frame_ == nullptr)
    restart_to_pulse("no memory for the frame");
  bb_mark(BB_FRAME_ALLOC);

#ifndef USE_ARCADE_DOOM
  this->start_wifi_();
#endif
  // Game build: Wi-Fi waits so DMA buffers come first.
}

void ArcadeProbe::start_wifi_() {
  if (this->creds_.count == 0 || this->wifi_setup_pending_)
    return;
  if (esp_netif_init() != ESP_OK || esp_event_loop_create_default() != ESP_OK)
    restart_to_pulse("network stack failed");
  this->netif_ = esp_netif_create_default_wifi_sta();
  if (this->netif_ == nullptr)
    restart_to_pulse("no station interface");
  esp_netif_set_hostname(this->netif_, esphome::App.get_name().c_str());
  wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
  cfg.nvs_enable = 0;
  const esp_err_t init_err = esp_wifi_init(&cfg);
  bb_mark(BB_WIFI_INIT, static_cast<uint16_t>(init_err));
  bool ok = init_err == ESP_OK;
  ok = ok && esp_wifi_set_storage(WIFI_STORAGE_RAM) == ESP_OK;
  ok = ok && esp_event_handler_instance_register(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, &ArcadeProbe::wifi_event_,
                                                 this, nullptr) == ESP_OK;
  ok = ok && esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &ArcadeProbe::wifi_event_, this,
                                                 nullptr) == ESP_OK;
  ok = ok && esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_LOST_IP, &ArcadeProbe::wifi_event_, this,
                                                 nullptr) == ESP_OK;
  ok = ok && esp_wifi_set_mode(WIFI_MODE_STA) == ESP_OK;
  ok = ok && esp_wifi_start() == ESP_OK;
  if (!ok) {
    bb_error(init_err);
    restart_to_pulse("Wi-Fi driver failed");
  }
  bb_mark(BB_WIFI_START);
  esp_wifi_set_ps(WIFI_PS_NONE);
  this->wifi_started_ = true;
  this->next_try_ms_ = esphome::millis() + 100;
  this->retry_on_ = true;
}

void ArcadeProbe::try_network_(size_t index) {
  const Credential &c = this->creds_.items[index];
  wifi_config_t wc{};
  memcpy(wc.sta.ssid, c.ssid, strnlen(c.ssid, sizeof(wc.sta.ssid)));
  memcpy(wc.sta.password, c.password, strnlen(c.password, sizeof(wc.sta.password)));
  wc.sta.threshold.authmode = c.password[0] == '\0' ? WIFI_AUTH_OPEN : WIFI_AUTH_WPA_PSK;
  wc.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
  wc.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;
  wc.sta.pmf_cfg.capable = true;
  wc.sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;
  esp_wifi_set_config(WIFI_IF_STA, &wc);
  memset(&wc, 0, sizeof(wc));
  ESP_LOGI(TAG, "Joining saved network %u of %u", (unsigned) index + 1, (unsigned) this->creds_.count);
  esp_wifi_connect();
}

void ArcadeProbe::wifi_event_(void *arg, esp_event_base_t base, int32_t id, void *data) {
  auto *self = static_cast<ArcadeProbe *>(arg);
  if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
    self->connected_ = false;
    self->disconnect_seen_ = true;
  } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
    self->ip_addr_ = static_cast<ip_event_got_ip_t *>(data)->ip_info.ip.addr;
    self->connected_ = true;
  } else if (base == IP_EVENT && id == IP_EVENT_STA_LOST_IP) {
    // Rejoin; the offline timer runs meanwhile.
    self->connected_ = false;
    esp_wifi_disconnect();
  }
}

void ArcadeProbe::manage_wifi_(uint32_t now) {
  if (this->creds_.count == 0 || this->wifi_setup_pending_) {
    if (now > NO_WIFI_RESTART_MS)
      restart_to_pulse("no saved Wi-Fi to join");
    return;
  }
  if (this->connected_) {
    if (!this->online_) {
      bb_mark(BB_WIFI_CONNECTED, static_cast<uint16_t>(this->net_index_));
      const uint32_t ip = this->ip_addr_;
      ESP_LOGI(TAG, "Connected, address %u.%u.%u.%u", (unsigned) (ip & 0xFF), (unsigned) ((ip >> 8) & 0xFF),
               (unsigned) ((ip >> 16) & 0xFF), (unsigned) (ip >> 24));
      this->online_ = true;
      this->retry_on_ = false;
      this->net_attempts_ = 0;
      this->joins_++;
      this->start_http_();
    }
    return;
  }
  if (this->online_) {
    this->online_ = false;
    this->offline_since_ms_ = now;
  }
  if (now - this->offline_since_ms_ > this->wifi_timeout_ms_)
    restart_to_pulse("Wi-Fi not connected in time");
  if (this->disconnect_seen_.exchange(false)) {
    if (++this->net_attempts_ >= 2) {
      this->net_attempts_ = 0;
      this->net_index_ = (this->net_index_ + 1) % this->creds_.count;
    }
    this->next_try_ms_ = now + 1000;
    this->retry_on_ = true;
  }
  if (this->retry_on_ && (int32_t) (now - this->next_try_ms_) >= 0) {
    // Retry anyway if no event arrives.
    this->next_try_ms_ = now + 15000;
    this->try_network_(this->net_index_);
  }
}

void ArcadeProbe::render_(uint32_t now) {
  if (!this->display_ready_) {
    if (this->display_ == nullptr || this->display_->get_width() != this->width_ ||
        this->display_->get_height() != this->height_)
      return;
    this->display_->set_brightness(this->brightness_);
    this->display_ready_ = true;
    bb_mark(BB_DISPLAY_READY);
    this->fps_window_ms_ = now;
#ifdef USE_ARCADE_DOOM
    this->start_wifi_();
    this->start_game_(now);
#endif
  }
#ifdef USE_ARCADE_DOOM
  // From here only the game task draws.
  return;
#endif
  if (now - this->last_frame_ms_ < FRAME_MS)
    return;
  this->last_frame_ms_ = now;
  if (xSemaphoreTake(this->frame_lock_, pdMS_TO_TICKS(50)) != pdTRUE)
    return;
  render_test_pattern(this->frame_, this->width_, this->height_, this->frames_);
  this->display_->draw_pixels_at(0, 0, this->width_, this->height_, this->frame_,
                                 esphome::display::COLOR_ORDER_RGB, esphome::display::COLOR_BITNESS_888, false, 0,
                                 0, 0);
  xSemaphoreGive(this->frame_lock_);
  this->frames_++;
  this->fps_window_frames_++;
  if (now - this->fps_window_ms_ >= 1000) {
    this->fps_x10_ = this->fps_window_frames_ * 10000 / (now - this->fps_window_ms_);
    this->fps_window_ms_ = now;
    this->fps_window_frames_ = 0;
  }
}

#ifdef USE_ARCADE_DOOM
void ArcadeProbe::start_game_(uint32_t now) {
  (void) now;
  const DoomView view{this->display_, this->frame_, this->width_, this->height_, this->frame_lock_};
  // The driver's bit-plane timing, for the picture's panel model.
  const Hub75Config &hc = this->display_->*get(ConfigTag());
  const int dma_width = hub75::get_effective_dma_width(hc.scan_wiring, hc.panel_width, hc.layout_rows, hc.layout_cols);
  const int rows = hub75::get_effective_num_rows(hc.scan_wiring, hc.panel_height);
  this->game_cfg_.bcm_t = bcm_transition(dma_width, rows, static_cast<uint32_t>(hc.output_clock_speed),
                                         hc.min_refresh_rate);
  // Driver's own choice, when it published one.
  const hub75::OeDriverState ds = hub75::oe_driver_state();
  if (ds.transition < 0)
    ESP_LOGW(TAG, "Driver bit-plane timing unknown; computed t=%d", this->game_cfg_.bcm_t);
  else if (ds.transition != this->game_cfg_.bcm_t || ds.bit_depth != PANEL_BITS)
    ESP_LOGW(TAG, "Driver t=%d, %d bits; computed t=%d, %d bits: picture model off", ds.transition, ds.bit_depth,
             this->game_cfg_.bcm_t, PANEL_BITS);
  else
    ESP_LOGI(TAG, "Bit-plane timing t=%d, %d bits (driver and computed agree)", ds.transition, ds.bit_depth);
  this->game_cfg_.dma_width = dma_width;
  this->game_cfg_.latch_blanking = hc.latch_blanking;
  // Set once in render_ before the game starts.
  this->game_cfg_.brightness = this->brightness_;
  // YAML choice for this layout, else the size's default.
  const int slot = layout_slot(this->layout_.cols, this->layout_.rows);
  this->game_cfg_.picture = slot >= 0 ? this->picture_by_layout_[slot] : -1;
  this->game_cfg_.view = slot >= 0 ? this->view_by_layout_[slot] : -1;
  if (!doom_start(view, this->game_cfg_))
    restart_to_pulse("game failed to start");
}
#endif

void ArcadeProbe::loop() {
  const uint32_t now = esphome::millis();
  if (!this->looped_) {
    this->looped_ = true;
    bb_mark(BB_SETUP_END);
  }
#ifdef USE_ARCADE_DOOM
  // After start-up only the game feeds, while this loop beats.
  doom_main_beat();
  if (doom_main_feeds_rwdt())
    feed_rwdt();
  if (const char *why = doom_failure())
    restart_to_pulse(why);
#else
  feed_rwdt();
#endif
  if (now > this->max_runtime_ms_)
    restart_to_pulse("maximum run time reached");
  this->render_(now);
  this->manage_wifi_(now);
}

void ArcadeProbe::on_log_(uint8_t level, const char *tag, const char *msg, size_t len) {
  // IDF lines can carry the network name.
  if (tag == nullptr || strcmp(tag, "esp-idf") == 0)
    return;
  if (len > 512)
    len = 512;
  portENTER_CRITICAL(&this->log_mux_);
  for (size_t i = 0; i <= len; i++) {
    this->log_buf_[this->log_head_] = i < len ? msg[i] : '\n';
    if (++this->log_head_ == LOG_SIZE) {
      this->log_head_ = 0;
      this->log_wrapped_ = true;
    }
  }
  portEXIT_CRITICAL(&this->log_mux_);
}

void ArcadeProbe::start_http_() {
  if (this->server_ != nullptr)
    return;
  httpd_config_t c = HTTPD_DEFAULT_CONFIG();
  c.server_port = this->http_port_;
  c.stack_size = 6144;
  c.max_open_sockets = 4;
  c.max_uri_handlers = 10;
  c.lru_purge_enable = true;
  const esp_err_t err = httpd_start(&this->server_, &c);
  if (err != ESP_OK) {
    bb_error(err);
    restart_to_pulse("HTTP server failed");
  }
  const httpd_uri_t routes[] = {
      {"/arcade/state", HTTP_GET, &ArcadeProbe::handle_state_, this},
      {"/arcade/frame.bmp", HTTP_GET, &ArcadeProbe::handle_frame_, this},
      {"/arcade/back", HTTP_GET, &ArcadeProbe::handle_back_, this},
      {"/arcade/log", HTTP_GET, &ArcadeProbe::handle_log_, this},
      {"/arcade/blackbox", HTTP_GET, &ArcadeProbe::handle_blackbox_, this},
      {"/", HTTP_GET, &ArcadeProbe::handle_root_, this},
#ifdef USE_ARCADE_DOOM
      {"/arcade/key", HTTP_GET, &ArcadeProbe::handle_key_, this},
      {"/arcade/picture", HTTP_GET, &ArcadeProbe::handle_picture_, this},
#endif
#ifdef USE_ARCADE_PAD
      {"/arcade/pad", HTTP_GET, &ArcadeProbe::handle_pad_, this},
#endif
  };
  static_assert(sizeof(routes) / sizeof(routes[0]) <= 10, "max_uri_handlers");
  for (const httpd_uri_t &r : routes)
    httpd_register_uri_handler(this->server_, &r);
  bb_mark(BB_HTTP_STARTED);
  ESP_LOGI(TAG, "HTTP on port %u", this->http_port_);
}

esp_err_t ArcadeProbe::handle_state_(httpd_req_t *req) {
  auto *self = static_cast<ArcadeProbe *>(req->user_ctx);
  auto *buf = static_cast<char *>(heap_caps_malloc(STATE_JSON_SIZE, MALLOC_CAP_SPIRAM));
  if (buf == nullptr)
    return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "no memory");
  const esp_partition_t *running = esp_ota_get_running_partition();
  const esp_partition_t *boot = esp_ota_get_boot_partition();
  const bool ok = running != nullptr && boot != nullptr && boot->address != running->address;
  esp_ota_img_states_t rs = ESP_OTA_IMG_UNDEFINED, bs = ESP_OTA_IMG_UNDEFINED;
  const int rs_ok = running != nullptr && esp_ota_get_state_partition(running, &rs) == ESP_OK;
  const int bs_ok = boot != nullptr && esp_ota_get_state_partition(boot, &bs) == ESP_OK;
  wifi_ap_record_t ap{};
  const bool have_ap = self->connected_ && esp_wifi_sta_get_ap_info(&ap) == ESP_OK;
  const GuardCounters g = guard_counters();
  const BootReport &r = boot_report();
  const uint32_t fps10 = self->fps_x10_;
  const int n = snprintf(
      buf, STATE_JSON_SIZE,
      "{\"fw\":\"%s\",\"version\":\"%s\",\"app_version\":\"%s\",\"slot_running\":\"%s\",\"slot_next\":\"%s\","
      "\"switch_back\":\"%s\",\"ota_state_running\":\"%s\",\"ota_state_next\":\"%s\",\"switch_at_ms\":%" PRIu32
      ",\"uptime_s\":%" PRIu32 ",\"reset_reason\":%d,\"heap_internal\":%u,\"heap_internal_largest\":%u,"
      "\"heap_psram\":%u,\"layout\":{\"cols\":%u,\"rows\":%u,\"wiring\":%u,\"wiring_name\":\"%s\","
      "\"source\":\"%s\",\"width\":%d,\"height\":%d},\"brightness\":%u,\"brightness_source\":\"%s\","
      "\"power_guarded\":%s,\"bootloader_rollback\":%s,\"max_runtime_s\":%" PRIu32 ",\"display_ready\":%s,\"wifi_rssi\":%d,\"wifi_network\":%u,\"wifi_networks\":%u,\"wifi_joins\":%" PRIu32
      ",\"frames\":%" PRIu32 ",\"fps\":%" PRIu32 ".%" PRIu32
      ",\"guards\":{\"nvs_rw_downgraded\":%" PRIu32 ",\"flash_writes_refused\":%" PRIu32
      ",\"mark_valid_refused\":%" PRIu32 "}",
      self->fw_, self->version_, esp_app_get_description()->version, running != nullptr ? running->label : "", boot != nullptr ? boot->label : "",
      ok ? "ok" : "failed", rs_ok ? ota_state_name(rs) : "unknown", bs_ok ? ota_state_name(bs) : "unknown",
      (uint32_t) (r.at_us / 1000), (uint32_t) (esp_timer_get_time() / 1000000), (int) esp_reset_reason(),
      (unsigned) heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
      (unsigned) heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
      (unsigned) heap_caps_get_free_size(MALLOC_CAP_SPIRAM), self->layout_.cols, self->layout_.rows,
      self->layout_.wiring, wiring_name(self->layout_.wiring), self->layout_.source == 0 ? "default" : "saved",
      self->width_, self->height_, self->brightness_, self->brightness_saved_ ? "saved" : "default",
      self->power_guarded_ ? "true" : "false", r.running_state == (int) ESP_OTA_IMG_PENDING_VERIFY ? "true" : "false",
      self->max_runtime_ms_ / 1000, self->display_ready_ ? "true" : "false", have_ap ? (int) ap.rssi : 0, (unsigned) self->net_index_ + 1,
      (unsigned) self->creds_.count, self->joins_, self->frames_.load(), fps10 / 10, fps10 % 10, g.nvs_rw_downgraded,
      g.flash_writes_refused, g.mark_valid_refused);
  const int cap = (int) STATE_JSON_SIZE;
  int len = n > 0 && n < cap ? n : 0;
#ifdef USE_ARCADE_DOOM
  if (len > 0 && len + 16 < cap) {
    memcpy(buf + len, ",\"game\":", 8);
    const int g = doom_state_json(buf + len + 8, cap - len - 10);
    len = g > 0 && len + 8 + g + 1 < cap ? len + 8 + g : 0;
  }
  if (len > 0 && len + 16 < cap) {
    memcpy(buf + len, ",\"picture\":", 11);
    const int p = picture_json(buf + len + 11, cap - len - 13);
    len = p > 0 && len + 11 + p + 1 < cap ? len + 11 + p : 0;
  }
#endif
  if (len > 0)
    buf[len++] = '}';
  httpd_resp_set_type(req, "application/json");
  httpd_resp_set_hdr(req, "Cache-Control", "no-store");
  const esp_err_t err = httpd_resp_send(req, buf, len);
  heap_caps_free(buf);
  return err;
}

esp_err_t ArcadeProbe::handle_frame_(httpd_req_t *req) {
  auto *self = static_cast<ArcadeProbe *>(req->user_ctx);
  const int w = self->width_, h = self->height_;
  const size_t size = (size_t) w * h * 3;
  auto *copy = static_cast<uint8_t *>(heap_caps_malloc(size, MALLOC_CAP_SPIRAM));
  if (copy == nullptr)
    return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "no memory");
#ifdef USE_ARCADE_DOOM
  char query[16] = {};
  httpd_req_get_url_query_str(req, query, sizeof(query));
  if (strcmp(query, "raw=1") == 0) {
    // Waits for the game task; never holds the lock.
    if (!picture_raw_frame(copy, size, 1000)) {
      heap_caps_free(copy);
      return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "no game frame");
    }
  } else
#endif
  {
    if (xSemaphoreTake(self->frame_lock_, pdMS_TO_TICKS(500)) != pdTRUE) {
      heap_caps_free(copy);
      return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "busy");
    }
    memcpy(copy, self->frame_, size);
    xSemaphoreGive(self->frame_lock_);
#ifdef USE_ARCADE_DOOM
    // As the panel lights it, for a monitor.
    static uint8_t enc[256];
    if (strcmp(query, "emitted=1") == 0 && picture_emitted_table(enc))
      for (size_t i = 0; i < size; i++)
        copy[i] = enc[copy[i]];
#endif
  }

  // Widest layout is 4 x 64 px.
  static uint8_t row[4 * PANEL_PX * 3 + 4];
  httpd_resp_set_type(req, "image/bmp");
  httpd_resp_set_hdr(req, "Cache-Control", "no-store");
  bmp_header(row, w, h);
  esp_err_t err = httpd_resp_send_chunk(req, (const char *) row, BMP_HEADER_SIZE);
  for (int y = h - 1; y >= 0 && err == ESP_OK; y--) {
    bmp_row(copy + (size_t) y * w * 3, w, row);
    err = httpd_resp_send_chunk(req, (const char *) row, bmp_row_bytes(w));
  }
  heap_caps_free(copy);
  if (err == ESP_OK)
    err = httpd_resp_send_chunk(req, nullptr, 0);
  return err;
}

esp_err_t ArcadeProbe::handle_back_(httpd_req_t *req) {
  static esp_timer_handle_t timer = nullptr;
  const esp_partition_t *boot = esp_ota_get_boot_partition();
  char buf[96];
  const int n = snprintf(buf, sizeof(buf), "{\"restarting\":true,\"boot\":\"%s\"}", boot ? boot->label : "");
  httpd_resp_set_type(req, "application/json");
  httpd_resp_send(req, buf, n);
  if (timer == nullptr) {
    const esp_timer_create_args_t args = {
        .callback = [](void *) { restart_to_pulse("GET /arcade/back"); },
        .arg = nullptr,
        .dispatch_method = ESP_TIMER_TASK,
        .name = "arcade_back",
        .skip_unhandled_events = true,
    };
    if (esp_timer_create(&args, &timer) != ESP_OK)
      restart_to_pulse("GET /arcade/back");
  }
  esp_timer_start_once(timer, 500 * 1000);
  return ESP_OK;
}

esp_err_t ArcadeProbe::handle_log_(httpd_req_t *req) {
  auto *self = static_cast<ArcadeProbe *>(req->user_ctx);
  if (self->log_buf_ == nullptr)
    return httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "no log");
  auto *copy = static_cast<char *>(heap_caps_malloc(LOG_SIZE, MALLOC_CAP_SPIRAM));
  if (copy == nullptr)
    return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "no memory");
  size_t len;
  portENTER_CRITICAL(&self->log_mux_);
  if (self->log_wrapped_) {
    const size_t tail = LOG_SIZE - self->log_head_;
    memcpy(copy, self->log_buf_ + self->log_head_, tail);
    memcpy(copy + tail, self->log_buf_, self->log_head_);
    len = LOG_SIZE;
  } else {
    memcpy(copy, self->log_buf_, self->log_head_);
    len = self->log_head_;
  }
  portEXIT_CRITICAL(&self->log_mux_);
  httpd_resp_set_type(req, "text/plain; charset=utf-8");
  httpd_resp_set_hdr(req, "Cache-Control", "no-store");
  const esp_err_t err = httpd_resp_send(req, copy, len);
  heap_caps_free(copy);
  return err;
}

esp_err_t ArcadeProbe::handle_blackbox_(httpd_req_t *req) {
  auto *buf = static_cast<char *>(heap_caps_malloc(BLACKBOX_JSON_SIZE, MALLOC_CAP_SPIRAM));
  if (buf == nullptr)
    return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "no memory");
  const int n = bb_json(buf, BLACKBOX_JSON_SIZE);
  esp_err_t err;
  if (n < 0) {
    err = httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "black box too large");
  } else {
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    err = httpd_resp_send(req, buf, n);
  }
  heap_caps_free(buf);
  return err;
}

#ifdef USE_ARCADE_PAD
esp_err_t ArcadeProbe::handle_pad_(httpd_req_t *req) {
  char query[32] = {};
  char out[96];
  httpd_req_get_url_query_str(req, query, sizeof(query));
  const int n = pad_route(query, out, sizeof(out));
  if (n <= 0)
    return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "use ble=0 or ble=1");
  httpd_resp_set_type(req, "application/json");
  httpd_resp_set_hdr(req, "Cache-Control", "no-store");
  return httpd_resp_send(req, out, n);
}
#endif

#ifdef USE_ARCADE_DOOM
esp_err_t ArcadeProbe::handle_key_(httpd_req_t *req) {
  char query[64];
  uint8_t code = 0;
  int pressed = 0;
  if (httpd_req_get_url_query_str(req, query, sizeof(query)) != ESP_OK || !parse_key_query(query, &code, &pressed))
    return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "use k=<name>&d=<0|1>");
  const bool queued = doom_key(code, pressed);
  httpd_resp_set_type(req, "application/json");
  httpd_resp_set_hdr(req, "Cache-Control", "no-store");
  return httpd_resp_sendstr(req, queued ? "{\"queued\":true}" : "{\"queued\":false}");
}

esp_err_t ArcadeProbe::handle_picture_(httpd_req_t *req) {
  char query[160] = {};
  char out[400];
  int n = -1;
  const esp_err_t q = httpd_req_get_url_query_str(req, query, sizeof(query));
  if (q == ESP_OK)
    n = picture_route(query, out, sizeof(out));
  else if (q == ESP_ERR_NOT_FOUND)
    n = picture_json(out, sizeof(out));
  if (n <= 0 || n >= (int) sizeof(out))
    return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST,
                               "use preset, view, gamma, black, contrast, sat, sharp, rolloff, linear, led, dither, "
                               "resample or detail");
  httpd_resp_set_type(req, "application/json");
  httpd_resp_set_hdr(req, "Cache-Control", "no-store");
  return httpd_resp_send(req, out, n);
}
#endif

esp_err_t ArcadeProbe::handle_root_(httpd_req_t *req) {
  static const char text[] =
#ifdef USE_ARCADE_DOOM
      "Apollo Pulse arcade\n"
      "GET /arcade/state           JSON status, with the game\n"
      "GET /arcade/frame.bmp       panel codes (?emitted=1: as lit; ?raw=1: before the tone stage)\n"
      "GET /arcade/key?k=fire&d=1  press (d=1) or release (d=0) a key\n"
      "GET /arcade/picture?preset=DEEP&view=fill  picture settings (any subset)\n"
#ifdef USE_ARCADE_PAD
      "GET /arcade/pad?ble=0       stop Bluetooth scanning (ble=1 starts it)\n"
#endif
#else
      "Apollo Pulse arcade probe\n"
      "GET /arcade/state      JSON status\n"
      "GET /arcade/frame.bmp  what the panel shows\n"
#endif
      "GET /arcade/log        recent log lines\n"
      "GET /arcade/blackbox   this and the last launch's black box\n"
      "GET /arcade/back       restart into Pulse\n";
  httpd_resp_set_type(req, "text/plain; charset=utf-8");
  return httpd_resp_send(req, text, sizeof(text) - 1);
}

void ArcadeProbe::dump_config() {
  const BootReport &r = boot_report();
  ESP_LOGCONFIG(TAG,
                "Arcade %s %s\n"
                "  Running slot: %s (%s)\n"
                "  Next boot: %s (%s)\n"
                "  Panels: %ux%u, %dx%d px, wiring %s\n"
                "  Brightness: %u\n"
                "  Saved networks: %u",
                this->fw_, this->version_, r.running, ota_state_name(r.running_state), r.next, ota_state_name(r.next_state),
                this->layout_.cols, this->layout_.rows, this->width_, this->height_,
                wiring_name(this->layout_.wiring), this->brightness_, (unsigned) this->creds_.count);
}

}
