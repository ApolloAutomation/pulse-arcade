// SPDX-FileCopyrightText: 2025 Stuart Parmenter
// SPDX-FileCopyrightText: 2026 Apollo Automation
// SPDX-License-Identifier: MIT
//
// @file hub75_oe_weights.h
// @brief OE widths and light per bit plane (GDMA)
// Added for Pulse Arcade; see README.md, "Pulse Arcade changes".

#pragma once

#include <stdint.h>

// Marks this patched copy for code that needs it.
#define HUB75_PULSE_ARCADE_OE 1

namespace hub75 {

// Timing the GDMA driver chose at start; -1 before.
struct OeDriverState {
  int bit_depth{-1};
  int transition{-1};
};
inline OeDriverState g_oe_driver_state;
inline OeDriverState oe_driver_state() { return g_oe_driver_state; }

// Floor: the full planes get at least 4 pixels.
constexpr int oe_min_brightness(int dma_width, int latch_blanking) {
  const int max_pixels = dma_width - latch_blanking;
  if (max_pixels <= 0)
    return 255;
  const int m = (4 * 256 + max_pixels - 1) / max_pixels;
  return m > 255 ? 255 : m;
}

// Upstream's curve through (1,min), (128,128), (255,255), exact.
constexpr int oe_remap_brightness(uint8_t brightness, int min_brightness) {
  if (brightness == 0)
    return 0;
  const int64_t x = brightness, m = min_brightness;
  const int64_t num = m * (x - 128) * (x - 255) - 256 * (x - 1) * (x - 255) + 255 * (x - 1) * (x - 128);
  constexpr int64_t den = 32258;
  const int64_t twice = 2 * num + den;
  const int64_t r = twice >= 0 ? twice / (2 * den) : -((-twice + 2 * den - 1) / (2 * den));
  if (r < m)
    return static_cast<int>(m);
  return r > 255 ? 255 : static_cast<int>(r);
}

// Descriptor repetitions of plane buffer k.
constexpr int oe_repetitions(int bit, int transition) {
  return bit <= transition ? 1 : 1 << (bit - transition - 1);
}

// Enabled pixels of the full-width planes.
constexpr int oe_base_pixels(int dma_width, int latch_blanking, int effective) {
  const int max_pixels = dma_width - latch_blanking;
  if (effective <= 0 || max_pixels < 2)
    return 0;
  int n = (max_pixels * effective) >> 8;
  if (n == 0)
    n = 1;
  // One pixel of margin before the latch.
  return n > max_pixels - 1 ? max_pixels - 1 : n;
}

// Centred window [x_min, x_max) of n enabled pixels.
constexpr int oe_window_min(int dma_width, int pixels) { return (dma_width - pixels) / 2; }
constexpr int oe_window_max(int dma_width, int pixels) { return (dma_width + pixels) / 2; }

// Window minus latch blanking at both buffer ends.
constexpr int oe_lit_pixels(int dma_width, int latch_blanking, int pixels) {
  int lo = oe_window_min(dma_width, pixels), hi = oe_window_max(dma_width, pixels);
  const int keep_lo = latch_blanking, keep_hi = dma_width - 1 - latch_blanking;
  lo = lo < keep_lo ? keep_lo : lo;
  hi = hi > keep_hi ? keep_hi : hi;
  return hi > lo ? hi - lo : 0;
}

struct OeTiming {
  int dma_width;
  int latch_blanking;
  int bit_depth;
  int transition;
};

// Enabled pixels of buffer k; it shows plane k-1 first.
// Half up keeps light monotonic; zero is allowed.
constexpr int oe_plane_pixels(const OeTiming &t, int effective, int k) {
  const int base = oe_base_pixels(t.dma_width, t.latch_blanking, effective);
  const int shown = (k + t.bit_depth - 1) % t.bit_depth;
  if (base == 0 || shown > t.transition)
    return base;
  // Every plane shown once: top keeps full window.
  const int top = t.transition >= t.bit_depth - 1 ? 1 : 0;
  const int shift = t.transition + 1 - shown - top;
  if (shift <= 0)
    return base;
  const int lit = oe_lit_pixels(t.dma_width, t.latch_blanking, base);
  return (lit + (1 << (shift - 1))) >> shift;
}

// Plane b: own repeats, then the next buffer's first pass.
constexpr uint32_t oe_plane_light(const OeTiming &t, int effective, int b) {
  const int next = (b + 1) % t.bit_depth;
  const int lit_b = oe_lit_pixels(t.dma_width, t.latch_blanking, oe_plane_pixels(t, effective, b));
  const int lit_next = oe_lit_pixels(t.dma_width, t.latch_blanking, oe_plane_pixels(t, effective, next));
  return static_cast<uint32_t>((oe_repetitions(b, t.transition) - 1) * lit_b + lit_next);
}

// Light of every data plane at a user brightness.
inline void oe_light_weights(const OeTiming &t, uint8_t brightness, uint32_t *light) {
  const int eff = oe_remap_brightness(brightness, oe_min_brightness(t.dma_width, t.latch_blanking));
  for (int b = 0; b < t.bit_depth; b++)
    light[b] = oe_plane_light(t, eff, b);
}

}  // namespace hub75
