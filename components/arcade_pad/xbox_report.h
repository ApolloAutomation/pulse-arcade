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
// Xbox controller BLE input report; see third_party/README.md.
#pragma once

#include <cstddef>
#include <cstdint>

#include "pd_pad.h"

namespace arcade {

// Payload without the report ID, as GATT notifies it.
enum class XboxLayout : uint8_t {
  UNKNOWN,
  // 15 bytes: contiguous buttons, LS and RS after.
  LEGACY,
  // 16+ bytes (firmware 5.x): gapped bits, Share byte.
  BLE,
};

inline const char *xbox_layout_name(XboxLayout l) {
  switch (l) {
    case XboxLayout::LEGACY:
      return "legacy";
    case XboxLayout::BLE:
      return "ble";
    default:
      return "unknown";
  }
}

constexpr size_t XBOX_LEGACY_LEN = 15;
constexpr size_t XBOX_BLE_MIN_LEN = 16;

inline uint16_t xbox_u16(const uint8_t *p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }

// 0..65535 with centre 32768 to signed.
inline int16_t xbox_axis(const uint8_t *p) { return static_cast<int16_t>(xbox_u16(p) - 0x8000); }

// Hat 1..8 clockwise from up; anything else is centred.
inline uint32_t xbox_hat(uint8_t v) {
  switch (v) {
    case 1:
      return PD_BTN_UP;
    case 2:
      return PD_BTN_UP | PD_BTN_RIGHT;
    case 3:
      return PD_BTN_RIGHT;
    case 4:
      return PD_BTN_DOWN | PD_BTN_RIGHT;
    case 5:
      return PD_BTN_DOWN;
    case 6:
      return PD_BTN_DOWN | PD_BTN_LEFT;
    case 7:
      return PD_BTN_LEFT;
    case 8:
      return PD_BTN_UP | PD_BTN_LEFT;
    default:
      return 0;
  }
}

inline uint32_t bit_if(uint8_t byte, uint8_t mask, uint32_t button) { return (byte & mask) ? button : 0; }

// False for reports that are not the gamepad state.
inline bool parse_xbox_report(const uint8_t *p, size_t n, pd_pad_state_t *out, XboxLayout *layout) {
  if (p == nullptr || n < XBOX_LEGACY_LEN)
    return false;
  pd_pad_state_t s{};
  s.lx = xbox_axis(p + 0);
  s.ly = xbox_axis(p + 2);
  s.rx = xbox_axis(p + 4);
  s.ry = xbox_axis(p + 6);
  const uint16_t lt = xbox_u16(p + 8) & 0x3FF, rt = xbox_u16(p + 10) & 0x3FF;
  s.lt = lt;
  s.rt = rt;
  // Hat is the low nibble; upper four bits pad.
  uint32_t b = xbox_hat(p[12] & 0x0F);
  const uint8_t b0 = p[13], b1 = p[14];
  if (n == XBOX_LEGACY_LEN) {
    b |= bit_if(b0, 0x01, PD_BTN_A) | bit_if(b0, 0x02, PD_BTN_B) | bit_if(b0, 0x04, PD_BTN_X) |
         bit_if(b0, 0x08, PD_BTN_Y) | bit_if(b0, 0x10, PD_BTN_LB) | bit_if(b0, 0x20, PD_BTN_RB) |
         bit_if(b0, 0x40, PD_BTN_VIEW) | bit_if(b0, 0x80, PD_BTN_MENU);
    b |= bit_if(b1, 0x01, PD_BTN_LS) | bit_if(b1, 0x02, PD_BTN_RS);
    *layout = XboxLayout::LEGACY;
  } else {
    b |= bit_if(b0, 0x01, PD_BTN_A) | bit_if(b0, 0x02, PD_BTN_B) | bit_if(b0, 0x08, PD_BTN_X) |
         bit_if(b0, 0x10, PD_BTN_Y) | bit_if(b0, 0x40, PD_BTN_LB) | bit_if(b0, 0x80, PD_BTN_RB);
    b |= bit_if(b1, 0x04, PD_BTN_VIEW) | bit_if(b1, 0x08, PD_BTN_MENU) | bit_if(b1, 0x10, PD_BTN_GUIDE) |
         bit_if(b1, 0x20, PD_BTN_LS) | bit_if(b1, 0x40, PD_BTN_RS);
    b |= bit_if(p[15], 0x01, PD_BTN_SHARE);
    *layout = XboxLayout::BLE;
  }
  s.buttons = b;
  *out = s;
  return true;
}

// View quits; One S may report View as Share.
constexpr uint32_t XBOX_QUIT_BUTTONS = PD_BTN_VIEW | PD_BTN_SHARE;

}
