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
// BMP writer: header fields, padding, bottom-up row order.
#include <cstring>
#include <vector>

#include "bmp.h"
#include "check.h"
#include "pattern.h"

static uint32_t rd32(const uint8_t *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | (uint32_t(p[3]) << 24); }
static uint16_t rd16(const uint8_t *p) { return p[0] | (p[1] << 8); }

// Same order as the firmware's frame route.
static std::vector<uint8_t> encode(const uint8_t *rgb, int w, int h) {
  std::vector<uint8_t> out(arcade::BMP_HEADER_SIZE);
  arcade::bmp_header(out.data(), w, h);
  std::vector<uint8_t> row(arcade::bmp_row_bytes(w));
  for (int y = h - 1; y >= 0; y--) {
    arcade::bmp_row(rgb + static_cast<size_t>(y) * w * 3, w, row.data());
    out.insert(out.end(), row.begin(), row.end());
  }
  return out;
}

static void check_round_trip(int w, int h) {
  std::vector<uint8_t> rgb(static_cast<size_t>(w) * h * 3);
  for (size_t i = 0; i < rgb.size(); i++)
    rgb[i] = static_cast<uint8_t>(i * 7 + 3);
  const std::vector<uint8_t> f = encode(rgb.data(), w, h);
  CHECK_EQ(f.size(), arcade::bmp_file_size(w, h));
  CHECK(f[0] == 'B' && f[1] == 'M');
  CHECK_EQ(rd32(&f[2]), f.size());
  CHECK_EQ(rd32(&f[10]), 54);
  CHECK_EQ(rd32(&f[14]), 40);
  CHECK_EQ(static_cast<int32_t>(rd32(&f[18])), w);
  CHECK_EQ(static_cast<int32_t>(rd32(&f[22])), h);
  CHECK_EQ(rd16(&f[26]), 1);
  CHECK_EQ(rd16(&f[28]), 24);
  CHECK_EQ(rd32(&f[30]), 0);
  CHECK_EQ(rd32(&f[34]), arcade::bmp_row_bytes(w) * h);
  const size_t stride = arcade::bmp_row_bytes(w);
  CHECK_EQ(stride % 4, 0);
  int bad = 0;
  for (int y = 0; y < h; y++) {
    const uint8_t *row = &f[54 + (h - 1 - y) * stride];
    for (int x = 0; x < w; x++) {
      const uint8_t *s = &rgb[(static_cast<size_t>(y) * w + x) * 3];
      bad += row[x * 3] != s[2] || row[x * 3 + 1] != s[1] || row[x * 3 + 2] != s[0];
    }
    for (size_t i = static_cast<size_t>(w) * 3; i < stride; i++)
      bad += row[i] != 0;
  }
  CHECK_EQ(bad, 0);
}

int main() {
  check_round_trip(64, 64);
  check_round_trip(128, 64);
  check_round_trip(256, 64);
  check_round_trip(128, 128);
  check_round_trip(5, 3);  // 15-byte rows pad to 16
  check_round_trip(1, 1);
  CHECK_EQ(arcade::bmp_row_bytes(5), 16);
  CHECK_EQ(arcade::bmp_file_size(128, 128), 49206);

  // Top-left red lands in the last BMP row.
  std::vector<uint8_t> frame(128 * 128 * 3);
  arcade::render_test_pattern(frame.data(), 128, 128, 0);
  const std::vector<uint8_t> f = encode(frame.data(), 128, 128);
  const uint8_t *last_row = &f[54 + 127 * arcade::bmp_row_bytes(128)];
  CHECK(last_row[0] == 0x00 && last_row[1] == 0x00 && last_row[2] == 0xFF);
  return report("test_bmp");
}
