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
// Area-filter downscaler: views, weights, accuracy, orientation.
#include <cmath>
#include <cstdlib>
#include <vector>

#include "check.h"
#include "pd_scale.h"

namespace {

struct Size {
  int w, h;
};

std::vector<uint8_t> palette_random(unsigned seed) {
  std::vector<uint8_t> pal(768);
  for (auto &c : pal) {
    seed = seed * 1103515245u + 12345u;
    c = static_cast<uint8_t>(seed >> 16);
  }
  return pal;
}

// Exact box-filter integral in doubles.
double reference(const pd_scaler_t &s, const uint8_t *src, const uint8_t *pal, int vx, int vy, int ch) {
  const double x0 = (s.src_x + static_cast<double>(s.src_w) * vx / s.view_w) / PD_FP;
  const double x1 = (s.src_x + static_cast<double>(s.src_w) * (vx + 1) / s.view_w) / PD_FP;
  const double y0 = (s.src_y + static_cast<double>(s.src_h) * vy / s.view_h) / PD_FP;
  const double y1 = (s.src_y + static_cast<double>(s.src_h) * (vy + 1) / s.view_h) / PD_FP;
  double sum = 0;
  for (int y = static_cast<int>(y0); y < static_cast<int>(std::ceil(y1)); y++) {
    const double wy = std::fmin(y1, y + 1) - std::fmax(y0, y);
    for (int x = static_cast<int>(x0); x < static_cast<int>(std::ceil(x1)); x++) {
      const double wx = std::fmin(x1, x + 1) - std::fmax(x0, x);
      sum += wx * wy * pal[src[y * PD_SRC_W + x] * 3 + ch];
    }
  }
  return sum / ((x1 - x0) * (y1 - y0));
}

void check_spans(const pd_span_t *spans, int n, int start, int len) {
  int max_dev = 0;
  for (int i = 0; i < n; i++) {
    int sum = 0;
    for (int k = 0; k < spans[i].count; k++)
      sum += spans[i].w[k];
    CHECK_EQ(sum, PD_FP);
    CHECK(spans[i].count >= 1 && spans[i].count <= PD_MAX_TAPS);
    if (i > 0)
      CHECK(spans[i].first >= spans[i - 1].first);
    const int dev = std::abs(static_cast<int>(spans[i].first) - (start + len * i / n) / PD_FP);
    max_dev = dev > max_dev ? dev : max_dev;
  }
  CHECK_EQ(max_dev, 0);
  CHECK_EQ(spans[0].first, start / PD_FP);
  CHECK_EQ(spans[n - 1].first + spans[n - 1].count, (start + len + PD_FP - 1) / PD_FP);
}

}  // namespace

int main() {
  std::vector<uint8_t> src(PD_SRC_W * PD_SRC_H);
  pd_scaler_t s;

  // Views chosen per panel size.
  CHECK(pd_scaler_init(&s, 128, 128));
  CHECK_EQ(s.view_x, 0);
  CHECK_EQ(s.view_y, 16);
  CHECK_EQ(s.view_w, 128);
  CHECK_EQ(s.view_h, 96);
  CHECK_EQ(s.src_h, PD_SRC_H * PD_FP);
  CHECK(pd_scaler_init(&s, 128, 64));
  CHECK_EQ(s.view_y, 0);
  CHECK_EQ(s.view_h, 64);
  CHECK_EQ(s.src_y / PD_FP, 33);
  CHECK_EQ((s.src_y + s.src_h) / PD_FP, 166);
  CHECK(pd_scaler_init(&s, 64, 64));
  CHECK_EQ(s.view_y, 8);
  CHECK_EQ(s.view_w, 64);
  CHECK_EQ(s.view_h, 48);
  CHECK(pd_scaler_init(&s, 256, 64));
  CHECK_EQ(s.view_x, 85);
  CHECK_EQ(s.view_w, 85);
  CHECK_EQ(s.view_h, 64);
  CHECK(pd_scaler_init(&s, 192, 64));
  CHECK_EQ(s.view_w, 85);
  CHECK_EQ(s.view_x, 53);

  // Bad sizes are refused.
  CHECK(!pd_scaler_init(&s, 0, 64));
  CHECK(!pd_scaler_init(&s, 512, 64));
  CHECK(!pd_scaler_init(&s, 64, 300));
  CHECK(!pd_scaler_init_rect(&s, 64, 64, 0, 0, PD_SRC_W * PD_FP + 1, PD_SRC_H * PD_FP, 0, 0, 64, 64));
  CHECK(!pd_scaler_init_rect(&s, 64, 64, 0, 0, PD_SRC_W * PD_FP, PD_SRC_H * PD_FP, 1, 0, 64, 64));
  // A 1 px view needs too many taps.
  CHECK(!pd_scaler_init_rect(&s, 64, 64, 0, 0, PD_SRC_W * PD_FP, PD_SRC_H * PD_FP, 0, 0, 1, 64));

  const Size sizes[] = {{128, 128}, {128, 64}, {64, 64}, {256, 64}, {192, 64}};
  const auto pal = palette_random(7);
  for (const Size &z : sizes) {
    CHECK(pd_scaler_init(&s, z.w, z.h));
    check_spans(s.cols, s.view_w, s.src_x, s.src_w);
    check_spans(s.rows, s.view_h, s.src_y, s.src_h);
    std::vector<uint8_t> out(z.w * z.h * 3 + 16, 0xAA);

    // Flat input gives the exact colour; borders are black.
    for (int idx : {0, 17, 200, 255}) {
      std::fill(src.begin(), src.end(), static_cast<uint8_t>(idx));
      pd_scale(&s, src.data(), pal.data(), out.data());
      int wrong = 0;
      for (int y = 0; y < z.h; y++)
        for (int x = 0; x < z.w; x++) {
          const bool inside = x >= s.view_x && x < s.view_x + s.view_w && y >= s.view_y && y < s.view_y + s.view_h;
          for (int c = 0; c < 3; c++) {
            const int want = inside ? pal[idx * 3 + c] : 0;
            wrong += out[(y * z.w + x) * 3 + c] != want;
          }
        }
      CHECK_EQ(wrong, 0);
    }
    // Nothing written past the frame.
    int guard = 0;
    for (int i = 0; i < 16; i++)
      guard += out[z.w * z.h * 3 + i] != 0xAA;
    CHECK_EQ(guard, 0);

    // Random input: rounding plus weight steps stay small.
    unsigned seed = 99;
    for (auto &p : src) {
      seed = seed * 1103515245u + 12345u;
      p = static_cast<uint8_t>(seed >> 16);
    }
    pd_scale(&s, src.data(), pal.data(), out.data());
    double worst = 0;
    for (int y = 0; y < s.view_h; y++)
      for (int x = 0; x < s.view_w; x++)
        for (int c = 0; c < 3; c++) {
          const double ref = reference(s, src.data(), pal.data(), x, y, c);
          const double got = out[((s.view_y + y) * z.w + s.view_x + x) * 3 + c];
          worst = std::fmax(worst, std::fabs(got - ref));
        }
    CHECK(worst < 1.25);

    // Orientation: source corners land in view corners.
    std::vector<uint8_t> pal2(768, 0);
    pal2[1 * 3 + 0] = 255;  // index 1 red
    pal2[2 * 3 + 2] = 255;  // index 2 blue
    std::fill(src.begin(), src.end(), 0);
    const int y_top = s.src_y / PD_FP, y_bot = (s.src_y + s.src_h - 1) / PD_FP;
    for (int y = y_top; y < y_top + 16; y++)
      for (int x = 0; x < 24; x++)
        src[y * PD_SRC_W + x] = 1;
    for (int y = y_bot - 15; y <= y_bot; y++)
      for (int x = PD_SRC_W - 24; x < PD_SRC_W; x++)
        src[y * PD_SRC_W + x] = 2;
    pd_scale(&s, src.data(), pal2.data(), out.data());
    const uint8_t *tl = &out[(s.view_y * z.w + s.view_x) * 3];
    const uint8_t *br = &out[((s.view_y + s.view_h - 1) * z.w + s.view_x + s.view_w - 1) * 3];
    CHECK_EQ(tl[0], 255);
    CHECK_EQ(tl[2], 0);
    CHECK_EQ(br[0], 0);
    CHECK_EQ(br[2], 255);
  }

  // 2.5 px columns: (1, 1, 0.5), then (0.5, 1, 1).
  CHECK(pd_scaler_init(&s, 128, 128));
  CHECK_EQ(s.cols[0].count, 3);
  CHECK_EQ(s.cols[0].w[0] + s.cols[0].w[1], 820);
  CHECK_EQ(s.cols[0].w[2], 204);
  CHECK_EQ(s.cols[1].first, 2);
  CHECK_EQ(s.cols[1].w[0], 204);

  return report("test_scale");
}
