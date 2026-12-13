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
#pragma once

#include <atomic>
#include <cstdint>

#include <esp_event.h>
#include <esp_http_server.h>
#include <esp_netif.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include "esphome/components/hub75/hub75_component.h"
#include "esphome/core/component.h"
#include "esphome/core/defines.h"

#include "doom_game.h"
#include "pulse_settings.h"

namespace arcade {

#ifdef USE_ARCADE_PAD
// Controller build: GET /arcade/pad, in arcade_pad.cpp.
int pad_route(const char *query, char *out, size_t cap);
#endif

class ArcadeProbe : public esphome::Component {
 public:
  void set_display(esphome::hub75::HUB75Display *d) { this->display_ = d; }
  // Image name and version, as in the app description.
  void set_version(const char *fw, const char *v) {
    this->fw_ = fw;
    this->version_ = v;
  }
  void set_brightness_limits(uint8_t lo, uint8_t hi, uint8_t fallback) {
    this->min_brightness_ = lo;
    this->max_brightness_ = hi;
    this->default_brightness_ = fallback;
  }
  void set_wifi_timeout(uint32_t ms) { this->wifi_timeout_ms_ = ms; }
  void set_loop_guard(uint32_t ms) { this->loop_guard_ms_ = ms; }
  void set_http_port(uint16_t port) { this->http_port_ = port; }
  void set_max_runtime(uint32_t ms) { this->max_runtime_ms_ = ms; }
#ifdef USE_ARCADE_DOOM
  void set_game(bool autoplay, int zone_mb) {
    this->game_cfg_.autoplay = autoplay;
    this->game_cfg_.zone_mb = zone_mb;
  }
  // YAML choice per layout slot; -1 is the default.
  void set_layout_choice(int slot, int picture, int view) {
    if (slot < 0 || slot >= LAYOUT_CHOICES)
      return;
    this->picture_by_layout_[slot] = static_cast<int8_t>(picture);
    this->view_by_layout_[slot] = static_cast<int8_t>(view);
  }
#endif

  // Before the display (PROCESSOR) sizes its DMA buffers.
  float get_setup_priority() const override { return esphome::setup_priority::HARDWARE; }
  void setup() override;
  void loop() override;
  void dump_config() override;

 protected:
  void read_settings_();
  void apply_layout_();
  void arm_loop_guard_();
  void start_wifi_();
  void try_network_(size_t index);
  void manage_wifi_(uint32_t now);
  void start_http_();
  void render_(uint32_t now);
  void on_log_(uint8_t level, const char *tag, const char *msg, size_t len);

  static void wifi_event_(void *arg, esp_event_base_t base, int32_t id, void *data);
  static esp_err_t handle_state_(httpd_req_t *req);
  static esp_err_t handle_frame_(httpd_req_t *req);
  static esp_err_t handle_back_(httpd_req_t *req);
  static esp_err_t handle_log_(httpd_req_t *req);
  static esp_err_t handle_root_(httpd_req_t *req);
  static esp_err_t handle_blackbox_(httpd_req_t *req);
#ifdef USE_ARCADE_PAD
  static esp_err_t handle_pad_(httpd_req_t *req);
#endif
#ifdef USE_ARCADE_DOOM
  static esp_err_t handle_key_(httpd_req_t *req);
  static esp_err_t handle_picture_(httpd_req_t *req);
  void start_game_(uint32_t now);
  DoomConfig game_cfg_{};
  // Same count and order as layout_slot().
  static constexpr int LAYOUT_CHOICES = 5;
  int8_t picture_by_layout_[LAYOUT_CHOICES]{-1, -1, -1, -1, -1};
  int8_t view_by_layout_[LAYOUT_CHOICES]{-1, -1, -1, -1, -1};
#endif

  esphome::hub75::HUB75Display *display_{nullptr};
  const char *fw_{""};
  const char *version_{""};
  uint8_t min_brightness_{16};
  uint8_t max_brightness_{PULSE_POWER_CAP};
  uint8_t default_brightness_{48};
  uint8_t brightness_{0};
  bool brightness_saved_{false};
  bool power_guarded_{false};
  uint32_t max_runtime_ms_{20 * 60 * 1000};
  uint32_t wifi_timeout_ms_{90000};
  uint32_t loop_guard_ms_{30000};
  uint16_t http_port_{80};

  Layout layout_{};
  Credentials creds_{};
  bool wifi_setup_pending_{false};
  esp_err_t nvs_open_err_{ESP_OK};

  // Logical RGB888 frame, in PSRAM.
  uint8_t *frame_{nullptr};
  int width_{0};
  int height_{0};
  SemaphoreHandle_t frame_lock_{nullptr};
  bool display_ready_{false};
  bool looped_{false};
  std::atomic<uint32_t> frames_{0};
  std::atomic<uint32_t> fps_x10_{0};
  uint32_t last_frame_ms_{0};
  uint32_t fps_window_ms_{0};
  uint32_t fps_window_frames_{0};

  esp_netif_t *netif_{nullptr};
  std::atomic<bool> connected_{false};
  std::atomic<bool> disconnect_seen_{false};
  std::atomic<uint32_t> ip_addr_{0};
  bool wifi_started_{false};
  size_t net_index_{0};
  uint8_t net_attempts_{0};
  // Retry timer runs only while retry_on_.
  bool retry_on_{false};
  uint32_t next_try_ms_{0};
  bool online_{false};
  uint32_t offline_since_ms_{0};
  uint32_t joins_{0};

  httpd_handle_t server_{nullptr};

  // Recent log lines for GET /arcade/log.
  char *log_buf_{nullptr};
  size_t log_head_{0};
  bool log_wrapped_{false};
  portMUX_TYPE log_mux_ = portMUX_INITIALIZER_UNLOCKED;
};

}
