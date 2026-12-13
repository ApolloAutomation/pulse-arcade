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
// Layout mapping against the HUB75 driver's own remap.
#include <vector>

#include "check.h"
#include "layout_map.h"
#include "panel_layout.h"

using arcade::DriverLayout;
using arcade::Layout;

static Hub75PanelLayout to_hub(DriverLayout l) {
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

static void check_layout(uint8_t cols, uint8_t rows, uint8_t wiring) {
  const Layout l{cols, rows, wiring, 2};
  const int w = cols * 64, h = rows * 64, chain = w * rows;
  const DriverLayout dl = arcade::driver_layout(l);
  if (rows == 1)
    CHECK(dl == DriverLayout::HORIZONTAL);
  std::vector<int> hits(static_cast<size_t>(chain) * 64, 0);
  int mismatches = 0;
  for (int y = 0; y < h; y++)
    for (int x = 0; x < w; x++) {
      const arcade::Phys p = arcade::to_phys(x, y, l);
      const hub75::Coords d = hub75::PanelLayoutRemap::remap(
          hub75::Coords{static_cast<uint16_t>(x), static_cast<uint16_t>(y)}, to_hub(dl), 64, 64, rows, cols);
      if (p.chain_x != d.x || p.y != d.y)
        mismatches++;
      if (d.x < chain && d.y < 64)
        hits[static_cast<size_t>(d.y) * chain + d.x]++;
    }
  CHECK_EQ(mismatches, 0);
  int bad = 0;
  for (int v : hits)
    bad += v != 1;
  CHECK_EQ(bad, 0);
}

int main() {
  const uint8_t sizes[][2] = {{1, 1}, {2, 1}, {4, 1}, {2, 2}};
  for (const auto &s : sizes)
    for (uint8_t wiring = 0; wiring < 3; wiring++)
      check_layout(s[0], s[1], wiring);

  // The display study's 2x2 folded table, spelled out.
  const Layout folded{2, 2, arcade::WIRING_FOLDED, 2};
  CHECK(arcade::driver_layout(folded) == DriverLayout::TOP_RIGHT_DOWN);
  for (int y = 0; y < 128; y++)
    for (int x = 0; x < 128; x++) {
      const arcade::Phys p = arcade::to_phys(x, y, folded);
      const int ex = y < 64 ? 128 + x : 127 - x;
      const int ey = y < 64 ? y : 63 - (y - 64);
      if (p.chain_x != ex || p.y != ey) {
        CHECK_EQ(p.chain_x, ex);
        CHECK_EQ(p.y, ey);
      }
    }
  CHECK(arcade::driver_layout(Layout{2, 2, arcade::WIRING_UPRIGHT, 2}) == DriverLayout::TOP_RIGHT_DOWN_ZIGZAG);
  CHECK(arcade::driver_layout(Layout{2, 2, arcade::WIRING_TOP_FLIPPED, 2}) == DriverLayout::TOP_LEFT_DOWN);
  // Upright: top row is chain 128-255, no flips.
  CHECK_EQ(arcade::to_phys(0, 0, Layout{2, 2, 1, 2}).chain_x, 128);
  CHECK_EQ(arcade::to_phys(0, 64, Layout{2, 2, 1, 2}).chain_x, 0);
  // Top flipped: top-left pixel is the chain's last.
  CHECK_EQ(arcade::to_phys(0, 0, Layout{2, 2, 2, 2}).chain_x, 255);
  CHECK_EQ(arcade::to_phys(0, 0, Layout{2, 2, 2, 2}).y, 63);
  return report("test_layout");
}
