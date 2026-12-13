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
// Probe test pattern drawn into an RGB888 frame. Host-testable.
#pragma once

#include <cstdint>
#include <cstring>

namespace arcade {

constexpr uint32_t COLOR_BORDER = 0xFFFFFF;
constexpr uint32_t COLOR_TOP_LEFT = 0xFF0000;
constexpr uint32_t COLOR_TOP_RIGHT = 0x00FF00;
constexpr uint32_t COLOR_BOTTOM_LEFT = 0x0000FF;
constexpr uint32_t COLOR_BOTTOM_RIGHT = 0xFFFF00;
constexpr uint32_t COLOR_TEXT = 0x00FFFF;
constexpr uint32_t COLOR_BAR = 0xFF00FF;
constexpr uint32_t COLOR_TILE = 0x606060;
constexpr int CORNER_PX = 4;

// 5x7 glyphs, one byte per row, bit 4 leftmost.
struct Glyph {
  char ch;
  uint8_t rows[7];
};
constexpr Glyph FONT[] = {
    {'A', {0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11}}, {'C', {0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E}},
    {'D', {0x1C, 0x12, 0x11, 0x11, 0x11, 0x12, 0x1C}}, {'E', {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F}},
    {'R', {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11}}, {'0', {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E}},
    {'1', {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E}}, {'2', {0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F}},
    {'3', {0x1F, 0x02, 0x04, 0x02, 0x01, 0x11, 0x0E}}, {'4', {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02}},
    {'5', {0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E}}, {'6', {0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E}},
    {'7', {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08}}, {'8', {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E}},
    {'9', {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C}},
};

inline const Glyph *find_glyph(char c) {
  for (const Glyph &g : FONT)
    if (g.ch == c)
      return &g;
  return nullptr;
}

class Canvas {
 public:
  Canvas(uint8_t *buf, int w, int h) : buf_(buf), w_(w), h_(h) {}

  void clear() { memset(buf_, 0, static_cast<size_t>(w_) * h_ * 3); }

  void put(int x, int y, uint32_t rgb) {
    if (x < 0 || y < 0 || x >= w_ || y >= h_)
      return;
    uint8_t *p = buf_ + (static_cast<size_t>(y) * w_ + x) * 3;
    p[0] = (rgb >> 16) & 0xFF;
    p[1] = (rgb >> 8) & 0xFF;
    p[2] = rgb & 0xFF;
  }

  uint32_t get(int x, int y) const {
    const uint8_t *p = buf_ + (static_cast<size_t>(y) * w_ + x) * 3;
    return (uint32_t(p[0]) << 16) | (uint32_t(p[1]) << 8) | p[2];
  }

  void fill_rect(int x, int y, int w, int h, uint32_t rgb) {
    for (int j = y; j < y + h; j++)
      for (int i = x; i < x + w; i++)
        put(i, j, rgb);
  }

  // Returns the drawn width in pixels.
  int text(int x, int y, const char *s, int scale, uint32_t rgb) {
    int cx = x;
    for (; *s != '\0'; s++) {
      const Glyph *g = find_glyph(*s);
      if (g != nullptr)
        for (int r = 0; r < 7; r++)
          for (int c = 0; c < 5; c++)
            if (g->rows[r] & (0x10 >> c))
              fill_rect(cx + c * scale, y + r * scale, scale, scale, rgb);
      cx += 6 * scale;
    }
    return cx - x - scale;
  }

  static int text_width(const char *s, int scale) { return static_cast<int>(strlen(s)) * 6 * scale - scale; }

  int width() const { return w_; }
  int height() const { return h_; }

 private:
  uint8_t *buf_;
  int w_, h_;
};

inline int bar_x(int w, uint32_t frame) { return 1 + static_cast<int>(frame % static_cast<uint32_t>(w - 3)); }

// Bar, tile numbers, text, then border and corners on top.
inline void render_test_pattern(uint8_t *buf, int w, int h, uint32_t frame, int panel_px = 64) {
  Canvas c(buf, w, h);
  c.clear();
  c.fill_rect(bar_x(w, frame), 1, 2, h - 2, COLOR_BAR);
  int n = 1;
  for (int ty = 0; ty < h / panel_px; ty++)
    for (int tx = 0; tx < w / panel_px; tx++) {
      char d[2] = {static_cast<char>('0' + (n++ % 10)), '\0'};
      c.text(tx * panel_px + CORNER_PX + 3, ty * panel_px + CORNER_PX + 3, d, 1, COLOR_TILE);
    }
  const int scale = w >= 128 ? 2 : 1;
  const char *label = "ARCADE";
  c.text((w - Canvas::text_width(label, scale)) / 2, (h - 7 * scale) / 2, label, scale, COLOR_TEXT);
  c.fill_rect(0, 0, w, 1, COLOR_BORDER);
  c.fill_rect(0, h - 1, w, 1, COLOR_BORDER);
  c.fill_rect(0, 0, 1, h, COLOR_BORDER);
  c.fill_rect(w - 1, 0, 1, h, COLOR_BORDER);
  c.fill_rect(0, 0, CORNER_PX, CORNER_PX, COLOR_TOP_LEFT);
  c.fill_rect(w - CORNER_PX, 0, CORNER_PX, CORNER_PX, COLOR_TOP_RIGHT);
  c.fill_rect(0, h - CORNER_PX, CORNER_PX, CORNER_PX, COLOR_BOTTOM_LEFT);
  c.fill_rect(w - CORNER_PX, h - CORNER_PX, CORNER_PX, CORNER_PX, COLOR_BOTTOM_RIGHT);
}

}
