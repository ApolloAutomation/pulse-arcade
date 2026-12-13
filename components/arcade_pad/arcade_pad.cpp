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
#include "arcade_pad.h"

#ifdef USE_ARCADE_PAD

#include <atomic>
#include <cinttypes>
#include <cstdio>
#include <cstring>

#include <esp_heap_caps.h>
#include <esp_http_server.h>
#include <esp_wifi.h>

#include "esphome/components/arcade/blackbox.h"
#include "esphome/components/arcade/boot_guard.h"
#include "esphome/components/arcade/doom_game.h"
#include "esphome/core/hal.h"
#include "esphome/core/log.h"

#include "pad_ble.h"
#include "xbox_report.h"

namespace arcade {

static const char *const TAG = "arcade.pad";
// Wi-Fi driver gets this long to settle before deinit.
static constexpr uint32_t WIFI_STOP_MS = 1000;
// "NO BLUETOOTH" stays readable this long first.
static constexpr uint32_t BT_FAILED_MS = 10000;
// Bluetooth that never becomes ready counts as failed.
static constexpr uint32_t BT_START_LIMIT_MS = 60000;

// The arcade keeps these private; same access trick as arcade.cpp.
struct ServerTag {
  using type = httpd_handle_t ArcadeProbe::*;
  friend type get(ServerTag);
};
struct RetryTag {
  using type = bool ArcadeProbe::*;
  friend type get(RetryTag);
};
template<typename Tag, typename Tag::type M> struct PadRob {
  friend typename Tag::type get(Tag) { return M; }
};
template struct PadRob<ServerTag, &ArcadeProbe::server_>;
template struct PadRob<RetryTag, &ArcadeProbe::retry_on_>;

static std::atomic<int> s_hold{0};
static std::atomic<bool> s_http_input{false};
static std::atomic<uint8_t> s_stage{0};
static std::atomic<uint32_t> s_idle_s{0};
static std::atomic<uint32_t> s_play_in_s{0};
static std::atomic<bool> s_bt_started{false};
static std::atomic<bool> s_start_now{false};
static uint32_t s_heap_before = 0, s_heap_after = 0;

int pad_hold_progress() { return s_hold; }

void pad_note_input() { s_http_input = true; }

static const char *stage_name(uint8_t s) { return s == 0 ? "wifi" : (s == 1 ? "stopping_wifi" : "play"); }

int pad_state_json(char *buf, size_t cap) {
  PadStatus st;
  pad_status(&st);
  pd_pad_info_t info;
  pd_pad_get_info(&info);
  char hex[2 * 16 + 1] = {};
  for (int i = 0; i < st.last_len && i < 16; i++)
    snprintf(hex + i * 2, 3, "%02x", st.last[i]);
  return snprintf(buf, cap,
                  "{\"mode\":\"%s\",\"play_in_s\":%" PRIu32 ",\"link\":\"%s\",\"ever\":%s,\"layout\":\"%s\","
                  "\"reports\":%" PRIu32 ",\"connects\":%" PRIu32 ",\"drops\":%" PRIu32 ",\"pair_fail\":%" PRIu32
                  ",\"rejected\":%" PRIu32 ",\"err\":%d,\"peer\":\"%s\",\"idle_s\":%" PRIu32 ",\"new_games\":%" PRIu32
                  ",\"level_loops\":%" PRIu32 ",\"heap_play\":[%" PRIu32 ",%" PRIu32 "],\"bt_started\":%s,"
                  "\"scan\":%s,\"last\":\"%s\"}",
                  stage_name(s_stage), s_play_in_s.load(), pad_link_name(st.link), st.ever_connected ? "true" : "false",
                  xbox_layout_name(st.layout), st.reports, st.connects, st.drops, st.pair_failures, st.rejected, st.last_error,
                  st.peer, s_idle_s.load(), info.new_games, info.exits_redirected, s_heap_before, s_heap_after,
                  s_bt_started ? "true" : "false", pad_ble_scan_on() ? "true" : "false", hex);
}

int pad_route(const char *query, char *out, size_t cap) {
  int on = -1;
  if (strcmp(query, "ble=0") == 0)
    on = 0;
  else if (strcmp(query, "ble=1") == 0)
    on = 1;
  if (on < 0)
    return -1;
  pad_ble_set_scan(on == 1);
  // ble=1 also skips the start delay.
  if (on == 1)
    s_start_now = true;
  return snprintf(out, cap, "{\"scan\":%s,\"bt_started\":%s}", on ? "true" : "false",
                  s_bt_started ? "true" : "false");
}

void ArcadePad::setup() {
  this->idle_.start = esphome::millis();
  // Before the game task reads it.
  pd_pad_config_t c;
  pd_pad_config_init(&c, this->left_strafe_, this->aim_speed_, this->aim_curve_);
  pd_pad_set_config(&c);
}

void ArcadePad::enter_play_mode_(uint32_t now) {
  s_heap_before = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
  ESP_LOGI(TAG, "Play mode: stopping Wi-Fi and HTTP; internal heap %u", (unsigned) s_heap_before);
  // The input rules replace the Wi-Fi guard.
  this->arcade_->set_wifi_timeout(UINT32_MAX);
  httpd_handle_t &server = this->arcade_->*get(ServerTag());
  if (server != nullptr) {
    httpd_stop(server);
    server = nullptr;
  }
  esp_wifi_disconnect();
  esp_wifi_stop();
  this->stage_ = 1;
  this->stage_ms_ = now;
}

void ArcadePad::finish_play_mode_(uint32_t now) {
  esp_wifi_deinit();
  this->stage_ = 2;
  this->stage_ms_ = now;
  s_heap_after = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
  ESP_LOGI(TAG, "Play mode on; internal heap %u, largest %u", (unsigned) s_heap_after,
           (unsigned) heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
}

void ArcadePad::loop() {
  const uint32_t now = esphome::millis();
  if (!this->ble_started_ && doom_started()) {
    const bool waiting = this->bt_delay_.since_frame.running;
    const bool early = s_start_now.load() && doom_drew_frame();
    if (pd_bt_delay_due(&this->bt_delay_, doom_drew_frame(), now, this->bt_delay_ms_) || early) {
      this->ble_started_ = true;
      this->bt_delay_.started = 1;
      s_bt_started = true;
      // Coexistence wants Wi-Fi modem sleep.
      const esp_err_t ps = esp_wifi_set_ps(WIFI_PS_MIN_MODEM);
      bb_mark(BB_BT_START, static_cast<uint16_t>(ps));
      pad_ble_start();
    } else if (!waiting && this->bt_delay_.since_frame.running) {
      bb_mark(BB_BT_WAIT, static_cast<uint16_t>(this->bt_delay_ms_ / 1000));
    }
  }
  const PadLink link = pad_link();
  const bool connected = link == PadLink::CONNECTED;
  // Without Bluetooth this build is useless: back to Pulse.
  const bool failed = link == PadLink::FAILED;
  const bool bad = failed || link == PadLink::STARTING;
  if (pd_bt_guard_update(&this->bt_guard_, bad, static_cast<int>(link), now,
                         failed ? BT_FAILED_MS : BT_START_LIMIT_MS))
    restart_to_pulse(failed ? "Bluetooth failed" : "Bluetooth not ready in time");
  if (connected)
    pd_pad_idle_connected(&this->idle_, now);
  const uint32_t seq = pad_input_seq();
  if (seq != this->seen_input_) {
    this->seen_input_ = seq;
    pd_pad_idle_input(&this->idle_, now);
  }
  if (s_http_input.exchange(false))
    pd_pad_idle_input(&this->idle_, now);

  pd_pad_state_t st;
  pad_snapshot(&st);
  const bool quit_down = connected && (st.buttons & XBOX_QUIT_BUTTONS) != 0;
  s_hold = pd_pad_hold_update(&this->hold_, quit_down, now, this->hold_ms_);
  if (this->hold_.fired)
    restart_to_pulse("View held: back to Pulse");

  switch (pd_pad_idle_check(&this->idle_, now, this->idle_ms_, this->none_ms_)) {
    case PD_IDLE_NO_INPUT:
      restart_to_pulse("no controller input for the idle limit");
    case PD_IDLE_NO_CONTROLLER:
      restart_to_pulse("no controller connected in time");
    default:
      break;
  }
  s_idle_s = (now - (this->idle_.ever_connected ? this->idle_.last_input : this->idle_.start)) / 1000;

  if (this->play_mode_ && this->stage_ == 0) {
    const uint32_t up = now;
    s_play_in_s = up < this->play_after_ms_ ? (this->play_after_ms_ - up) / 1000 : 0;
    if (connected && this->idle_.any_input && up >= this->play_after_ms_)
      this->enter_play_mode_(now);
  }
  if (this->stage_ == 1 && now - this->stage_ms_ >= WIFI_STOP_MS)
    this->finish_play_mode_(now);
  if (this->stage_ != 0) {
    // No rejoin attempts once Wi-Fi is off.
    this->arcade_->*get(RetryTag()) = false;
  }
  s_stage = this->stage_;
}

void ArcadePad::dump_config() {
  ESP_LOGCONFIG(TAG,
                "Arcade controller\n"
                "  Bluetooth start: %" PRIu32 " s after the first frame\n"
                "  Play mode: %s after %" PRIu32 " s\n"
                "  Idle limit: %" PRIu32 " s, no controller: %" PRIu32 " s, quit hold: %" PRIu32 " ms\n"
                "  Left stick sidestep: %s, aim %d deg/s, curve %d.%02d",
                this->bt_delay_ms_ / 1000, this->play_mode_ ? "on" : "off", this->play_after_ms_ / 1000, this->idle_ms_ / 1000,
                this->none_ms_ / 1000, this->hold_ms_, this->left_strafe_ ? "on" : "off", this->aim_speed_,
                this->aim_curve_ / 100, this->aim_curve_ % 100);
}

}

#endif
