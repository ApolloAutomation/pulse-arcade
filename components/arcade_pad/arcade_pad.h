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
// Controller build: Bluetooth start, play mode, quit hold, run-time rules.
#pragma once

#include "esphome/core/defines.h"

#ifdef USE_ARCADE_PAD

#include <cstddef>
#include <cstdint>

#include "esphome/components/arcade/arcade.h"
#include "esphome/core/component.h"

#include "pad_overlay.h"
#include "pd_pad.h"

namespace arcade {

class ArcadePad : public esphome::Component {
 public:
  void set_arcade(ArcadeProbe *a) { this->arcade_ = a; }
  void set_play_mode(bool on, uint32_t after_ms) {
    this->play_mode_ = on;
    this->play_after_ms_ = after_ms;
  }
  void set_bt_delay(uint32_t ms) { this->bt_delay_ms_ = ms; }
  void set_controls(bool left_strafe, int aim_speed, int aim_curve_x100) {
    this->left_strafe_ = left_strafe;
    this->aim_speed_ = aim_speed;
    this->aim_curve_ = aim_curve_x100;
  }
  void set_timeouts(uint32_t idle_ms, uint32_t none_ms, uint32_t hold_ms) {
    this->idle_ms_ = idle_ms;
    this->none_ms_ = none_ms;
    this->hold_ms_ = hold_ms;
  }

  float get_setup_priority() const override { return esphome::setup_priority::LATE; }
  void setup() override;
  void loop() override;
  void dump_config() override;

 protected:
  void enter_play_mode_(uint32_t now);
  void finish_play_mode_(uint32_t now);

  ArcadeProbe *arcade_{nullptr};
  bool play_mode_{false};
  uint32_t play_after_ms_{120000};
  uint32_t idle_ms_{600000};
  uint32_t none_ms_{1200000};
  uint32_t hold_ms_{PD_PAD_QUIT_HOLD_MS};
  uint32_t bt_delay_ms_{8000};
  bool left_strafe_{true};
  int aim_speed_{PD_PAD_AIM_SPEED};
  int aim_curve_{PD_PAD_AIM_CURVE};

  bool ble_started_{false};
  pd_pad_idle_t idle_{};
  pd_pad_hold_t hold_{};
  pd_bt_delay_t bt_delay_{};
  uint32_t seen_input_{0};
  pd_bt_guard_t bt_guard_{};
  // 0 Wi-Fi, 1 stopping, 2 play
  uint8_t stage_{0};
  uint32_t stage_ms_{0};
};

// Shared with the game glue and the state route.
int pad_hold_progress();
void pad_note_input();
int pad_state_json(char *buf, size_t cap);

}

#endif
