/*
 * Pulse Arcade
 * Copyright (C) 2026 Apollo Automation
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Parts follow Apollo Automation Pulse (MIT); see README.
 *
 * This program is free software: you can redistribute it and/or modify it
 * under the terms of the GNU General Public License as published by the Free
 * Software Foundation, either version 3 of the License, or (at your option)
 * any later version. See the LICENSE file at the top of this project.
 */
// Pulse's wiring choice to the HUB75 driver's layout. Host-testable.
#pragma once

#include <cstdint>

#include "pulse_settings.h"

namespace arcade {

constexpr int PANEL_PX = 64;

// Mirrors the driver's Hub75PanelLayout names that Pulse uses.
enum class DriverLayout : uint8_t { HORIZONTAL, TOP_RIGHT_DOWN, TOP_RIGHT_DOWN_ZIGZAG, TOP_LEFT_DOWN };

// Same as Pulse's panel_layout.cpp grid_layout().
inline DriverLayout driver_layout(const Layout &l) {
  if (l.rows < 2)
    return DriverLayout::HORIZONTAL;
  switch (l.wiring) {
    case WIRING_UPRIGHT:
      return DriverLayout::TOP_RIGHT_DOWN_ZIGZAG;
    case WIRING_TOP_FLIPPED:
      return DriverLayout::TOP_LEFT_DOWN;
    default:
      return DriverLayout::TOP_RIGHT_DOWN;
  }
}

inline const char *wiring_name(uint8_t wiring) {
  switch (wiring) {
    case WIRING_UPRIGHT:
      return "upright";
    case WIRING_TOP_FLIPPED:
      return "top_flipped";
    default:
      return "folded";
  }
}

struct Phys {
  int chain_x;  // along the DMA chain
  int y;        // row within one panel
};

// The display study's logical-to-chain table, for checks only.
inline Phys to_phys(int x, int y, const Layout &l) {
  if (l.rows < 2)
    return {x, y};
  const int row = y / PANEL_PX, ly = y % PANEL_PX;
  const int vw = l.cols * PANEL_PX;
  const int last = vw * l.rows - 1;
  switch (l.wiring) {
    case WIRING_UPRIGHT:
      return {(l.rows - 1 - row) * vw + x, ly};
    case WIRING_TOP_FLIPPED:
      if (row == 0)
        return {last - x, PANEL_PX - 1 - ly};
      return {x, ly};
    default:
      if (row == 0)
        return {vw + x, ly};
      return {last - x - vw, PANEL_PX - 1 - ly};
  }
}

}
