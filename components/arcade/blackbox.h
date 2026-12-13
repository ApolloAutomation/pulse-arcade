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
// RTC black box; survives resets, not power loss.
#pragma once

#include <cstddef>
#include <cstdint>

#include "bb_record.h"

namespace arcade {

// First thing in app_main: rotates and opens a record.
void bb_boot();
void bb_mark(uint16_t stage, uint16_t arg = 0);
void bb_error(int32_t err);
// Records why the launch ends; call before restarting.
void bb_reason(uint16_t reason, const char *why);
// GAP event type, recorded the first time only.
void bb_gap_event(uint8_t type);
// First few adverts: address type and data length.
void bb_advert(uint8_t addr_type, uint8_t len);
// Both records as JSON; -1 when buf is too small.
int bb_json(char *buf, size_t cap);

}  // namespace arcade
