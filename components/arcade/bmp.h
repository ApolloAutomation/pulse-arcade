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
// 24-bit BMP pieces for streaming an RGB888 frame. Host-testable.
#pragma once

#include <cstddef>
#include <cstdint>

namespace arcade {

constexpr size_t BMP_HEADER_SIZE = 54;

inline size_t bmp_row_bytes(int w) { return (static_cast<size_t>(w) * 3 + 3) & ~static_cast<size_t>(3); }

inline size_t bmp_file_size(int w, int h) { return BMP_HEADER_SIZE + bmp_row_bytes(w) * h; }

inline void bmp_put32(uint8_t *p, uint32_t v) {
  p[0] = v & 0xFF;
  p[1] = (v >> 8) & 0xFF;
  p[2] = (v >> 16) & 0xFF;
  p[3] = (v >> 24) & 0xFF;
}

// Bottom-up rows, so stream rows h-1 down to 0.
inline void bmp_header(uint8_t *hdr, int w, int h) {
  for (size_t i = 0; i < BMP_HEADER_SIZE; i++)
    hdr[i] = 0;
  hdr[0] = 'B';
  hdr[1] = 'M';
  bmp_put32(hdr + 2, static_cast<uint32_t>(bmp_file_size(w, h)));
  bmp_put32(hdr + 10, BMP_HEADER_SIZE);
  bmp_put32(hdr + 14, 40);
  bmp_put32(hdr + 18, static_cast<uint32_t>(w));
  bmp_put32(hdr + 22, static_cast<uint32_t>(h));
  hdr[26] = 1;
  hdr[28] = 24;
  bmp_put32(hdr + 34, static_cast<uint32_t>(bmp_row_bytes(w) * h));
  bmp_put32(hdr + 38, 2835);  // 72 dots per inch
  bmp_put32(hdr + 42, 2835);
}

// One RGB888 row to BGR plus zero padding.
inline void bmp_row(const uint8_t *rgb, int w, uint8_t *out) {
  for (int x = 0; x < w; x++) {
    out[x * 3 + 0] = rgb[x * 3 + 2];
    out[x * 3 + 1] = rgb[x * 3 + 1];
    out[x * 3 + 2] = rgb[x * 3 + 0];
  }
  for (size_t i = static_cast<size_t>(w) * 3; i < bmp_row_bytes(w); i++)
    out[i] = 0;
}

}
