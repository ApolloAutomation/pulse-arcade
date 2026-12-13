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

#include <cstdint>

#include <esp_err.h>

namespace arcade {

struct BootReport {
  bool switched{false};
  esp_err_t err{ESP_OK};
  int64_t at_us{0};  // esp_timer time of the switch
  char running[17]{};
  char next[17]{};
  int running_state{-1};  // esp_ota_img_states_t of each slot
  int next_state{-1};
  esp_err_t nvs_init_err{ESP_OK};
};

const BootReport &boot_report();

// Counters bumped by the linker-wrapped guards.
struct GuardCounters {
  uint32_t nvs_rw_downgraded;
  uint32_t flash_writes_refused;
  uint32_t mark_valid_refused;
};
GuardCounters guard_counters();

const char *ota_state_name(int state);

// Feeds the task and RTC watchdogs.
void feed_guards();

// Re-checks the boot slot, then restarts.
[[noreturn]] void restart_to_pulse(const char *why);

}
