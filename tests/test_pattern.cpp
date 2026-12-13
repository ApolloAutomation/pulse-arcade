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
// Test pattern: border, corner colours, text and moving bar.
#include <vector>

#include "check.h"
#include "pattern.h"

using namespace arcade;

static void check_size(int w, int h) {
  std::vector<uint8_t> a(static_cast<size_t>(w) * h * 3), b(a.size());
  render_test_pattern(a.data(), w, h, 0);
  render_test_pattern(b.data(), w, h, 10);
  Canvas ca(a.data(), w, h), cb(b.data(), w, h);
  CHECK_EQ(ca.get(0, 0), COLOR_TOP_LEFT);
  CHECK_EQ(ca.get(CORNER_PX - 1, CORNER_PX - 1), COLOR_TOP_LEFT);
  CHECK_EQ(ca.get(w - 1, 0), COLOR_TOP_RIGHT);
  CHECK_EQ(ca.get(0, h - 1), COLOR_BOTTOM_LEFT);
  CHECK_EQ(ca.get(w - 1, h - 1), COLOR_BOTTOM_RIGHT);
  int border_bad = 0;
  for (int x = CORNER_PX; x < w - CORNER_PX; x++)
    border_bad += ca.get(x, 0) != COLOR_BORDER || ca.get(x, h - 1) != COLOR_BORDER;
  for (int y = CORNER_PX; y < h - CORNER_PX; y++)
    border_bad += ca.get(0, y) != COLOR_BORDER || ca.get(w - 1, y) != COLOR_BORDER;
  CHECK_EQ(border_bad, 0);
  int text = 0, bar_a = 0, bar_b = 0;
  for (int y = 1; y < h - 1; y++)
    for (int x = 1; x < w - 1; x++) {
      text += ca.get(x, y) == COLOR_TEXT;
      bar_a += ca.get(x, y) == COLOR_BAR && x == bar_x(w, 0);
      bar_b += cb.get(x, y) == COLOR_BAR && x == bar_x(w, 10);
    }
  CHECK(text > 0);
  CHECK(bar_a > 0);
  CHECK(bar_b > 0);
  CHECK(bar_x(w, 0) != bar_x(w, 10));
  // Bar stays inside the border for every frame.
  for (uint32_t f = 0; f < 1000; f++) {
    const int x = bar_x(w, f);
    if (x < 1 || x + 1 > w - 2) {
      CHECK(false);
      break;
    }
  }
}

int main() {
  check_size(64, 64);
  check_size(128, 64);
  check_size(256, 64);
  check_size(128, 128);
  CHECK_EQ(Canvas::text_width("ARCADE", 1), 35);
  CHECK(find_glyph('A') != nullptr && find_glyph('9') != nullptr && find_glyph('Z') == nullptr);
  return report("test_pattern");
}
