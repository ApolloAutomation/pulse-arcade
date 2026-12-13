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
// Xbox controller over BLE: NimBLE central, HID-over-GATT, RAM-only bonds.
#pragma once

#include "esphome/core/defines.h"

#ifdef USE_ARCADE_PAD

#include <cstdint>

#include "pad_overlay.h"
#include "pd_pad.h"
#include "xbox_report.h"

namespace arcade {

struct PadStatus {
  PadLink link;
  bool ever_connected;
  uint32_t connected_at_ms;
  uint32_t reports;
  uint32_t connects;
  uint32_t drops;
  uint32_t pair_failures;
  uint32_t matches;
  uint32_t rejected;
  int last_error;
  XboxLayout layout;
  uint8_t last_len;
  uint8_t last[16];
  char peer[18];
};

// Starts controller, host and scanning. Loop task only.
bool pad_ble_start();
PadLink pad_link();
void pad_status(PadStatus *out);
// Latest state; centred and released when not connected.
void pad_snapshot(pd_pad_state_t *out);
// Counts active reports; a change means new input.
uint32_t pad_input_seq();
// Scanning on or off at run time; any task.
void pad_ble_set_scan(bool on);
bool pad_ble_scan_on();

}

#endif
