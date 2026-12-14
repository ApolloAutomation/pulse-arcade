// Pulse Arcade
// Copyright (C) 2026 Apollo Automation
// SPDX-License-Identifier: GPL-3.0-or-later
//
// This program is free software: you can redistribute it and/or modify it
// under the terms of the GNU General Public License as published by the Free
// Software Foundation, either version 3 of the License, or (at your option)
// any later version. See the LICENSE file at the top of this project.
//
// Picture path for LED panels. Host-testable, C++ only.
// Panel model uses esp-hub75's OE weights (MIT); see README.
#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "hub75_oe_weights.h"
#ifndef HUB75_PULSE_ARCADE_OE
#error "Needs the patched esp-hub75 in third_party/esp-hub75"
#endif
#include "pd_menu.h"
#include "pd_scale.h"

namespace arcade {

enum class View : uint8_t { LETTERBOX = 0, FILL, TALL, CROP, COUNT };
enum class Resample : uint8_t { AREA = 0, SHARP };

inline const char *view_name(View v) {
  switch (v) {
    case View::FILL:
      return "FILL";
    case View::TALL:
      return "TALL";
    case View::CROP:
      return "CROP";
    default:
      return "LETTERBOX";
  }
}

// Case-insensitive name match; -1 if unknown.
inline int name_index(const char *s, const char *const *names, int n) {
  if (s == nullptr)
    return -1;
  for (int i = 0; i < n; i++) {
    const char *a = s, *b = names[i];
    while (*a != '\0' && *b != '\0') {
      char ca = *a, cb = *b;
      if (ca >= 'a' && ca <= 'z')
        ca = static_cast<char>(ca - 32);
      if (ca == ' ' || ca == '_' || ca == '-')
        ca = '+';
      if (ca != cb)
        break;
      a++;
      b++;
    }
    if (*a == '\0' && *b == '\0')
      return i;
  }
  return -1;
}

inline int view_index(const char *s) {
  static const char *const names[] = {"LETTERBOX", "FILL", "TALL", "CROP"};
  return name_index(s, names, 4);
}

struct PictureParams {
  uint16_t gamma{100};     // x100, extra gamma on the code
  uint8_t black{0};        // codes up to this go dark
  uint16_t contrast{100};  // x100, S-curve slope at mid grey
  uint16_t sat{100};       // x100, luma/chroma saturation
  uint8_t sharp{0};        // 0..100, clamped unsharp mask
  uint8_t rolloff{0};      // 0..100, highlight compression
  bool linear{false};      // average in linear light
  bool led{false};         // map to the panel's real steps
  bool dither{false};      // 2x2 ordered dither between steps
  Resample resample{Resample::AREA};
};

struct Preset {
  const char *name;
  PictureParams p;
};

// Y cycles in this order; ORIGINAL is the earlier path.
constexpr Preset PRESETS[] = {
    {"NATURAL", {95, 2, 110, 120, 0, 0, true, true, false, Resample::AREA}},
    {"PUNCHY", {110, 6, 115, 115, 0, 0, true, true, false, Resample::AREA}},
    {"VIVID", {110, 6, 115, 160, 30, 10, true, true, false, Resample::AREA}},
    {"DEEP", {115, 4, 115, 120, 30, 10, true, true, false, Resample::AREA}},
    {"SHARP+DEEP", {110, 4, 115, 120, 50, 10, true, true, false, Resample::SHARP}},
    {"ORIGINAL", {100, 0, 100, 100, 0, 0, false, false, false, Resample::AREA}},
};
constexpr int PRESET_COUNT = sizeof(PRESETS) / sizeof(PRESETS[0]);
constexpr int VIEW_COUNT = static_cast<int>(View::COUNT);
constexpr int ORIGINAL_PRESET = PRESET_COUNT - 1;
// Fallback preset; see default_preset() per panel.
constexpr int DEFAULT_PRESET = 0;

// Start-up view per panel size; see docs/game.md.
inline View default_view(int out_w, int out_h) {
  if (out_w > out_h)
    return View::CROP;
  return out_w <= 64 ? View::CROP : View::FILL;
}

// Start-up preset per panel size.
inline int default_preset(int out_w, int out_h) {
  (void) out_w;
  (void) out_h;
  return DEFAULT_PRESET;
}

// Pulse layouts in a fixed order, for per-layout choices.
constexpr int LAYOUT_SLOTS = 5;
inline int layout_slot(int cols, int rows) {
  if (rows == 2 && cols == 2)
    return 4;
  return rows == 1 && cols >= 1 && cols <= 4 ? cols - 1 : -1;
}

inline int preset_index(const char *s) {
  static const char *names[PRESET_COUNT];
  for (int i = 0; i < PRESET_COUNT; i++)
    names[i] = PRESETS[i].name;
  return name_index(s, names, PRESET_COUNT);
}

// Next index after steps presses, wrapping.
inline int cycle_index(int index, int steps, int count) {
  if (count <= 0)
    return 0;
  const int r = (index + steps) % count;
  return r < 0 ? r + count : r;
}

// Panel model: light emitted per code.

// Lowest bit planes shown once, as the driver picks.
inline int bcm_transition(int dma_width, int rows, uint32_t clock_hz, int min_hz, int bits = 8) {
  if (dma_width <= 0 || rows <= 0 || clock_hz == 0)
    return 0;
  uint32_t div = (160000000u + clock_hz / 2) / clock_hz;
  if (div < 2)
    div = 2;
  const double clk = 160000000.0 / div;
  const double buf_us = dma_width * 1e6 / clk;
  for (int t = 0;; t++) {
    int trans = t + 1;
    for (int i = t + 1; i < bits; i++)
      trans += 1 << (i - t - 1);
    const int hz = static_cast<int>(1e6 / (trans * buf_us * rows));
    if (hz >= min_hz || t >= bits - 1)
      return t;
  }
}

// Driver timing and brightness the model is built for.
constexpr int PANEL_BITS = 8;
struct PanelDrive {
  int dma_width{256};
  int latch_blanking{1};
  int t{2};
  uint8_t brightness{64};
};

inline PanelDrive panel_drive(int dma_width, int rows, uint32_t clock_hz, int min_hz, int latch_blanking,
                              uint8_t brightness) {
  return PanelDrive{dma_width, latch_blanking, bcm_transition(dma_width, rows, clock_hz, min_hz, PANEL_BITS),
                    brightness};
}

// Light per data bit plane, as the driver lights it.
inline void panel_plane_light(const PanelDrive &d, uint32_t *w) {
  const hub75::OeTiming tm{d.dma_width, d.latch_blanking, PANEL_BITS, d.t};
  hub75::oe_light_weights(tm, d.brightness, w);
}

inline uint32_t plane_sum(int value, const uint32_t *w) {
  uint32_t s = 0;
  for (int b = 0; b < PANEL_BITS; b++)
    if (value & (1 << b))
      s += w[b];
  return s;
}

// Driver's 8-bit CIE 1931 table.
inline void panel_codes(uint16_t *lut) {
  for (int i = 0; i < 256; i++) {
    const double l = i / 255.0 * 100.0;
    const double y = l <= 8.0 ? l / 902.3 : std::pow((l + 16.0) / 116.0, 3);
    int v = static_cast<int>(y * 255 + 0.5);
    lut[i] = static_cast<uint16_t>(v < 0 ? 0 : (v > 255 ? 255 : v));
  }
}

// Emitted light per code, relative to full white.
inline void panel_emission(const PanelDrive &d, double *e) {
  uint16_t lut[256];
  uint32_t w[PANEL_BITS];
  panel_codes(lut);
  panel_plane_light(d, w);
  const double full = plane_sum(255, w);
  for (int i = 0; i < 256; i++)
    e[i] = full > 0 ? plane_sum(lut[i], w) / full : 0.0;
}

// Distinct light levels the codes reach, black included.
inline int panel_level_count(const PanelDrive &d) {
  double e[256];
  panel_emission(d, e);
  int n = 0;
  for (int i = 0; i < 256; i++)
    if (i == 0 || e[i] > e[i - 1])
      n++;
  return n;
}

inline double srgb_decode(double v) { return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); }
inline double srgb_encode(double y) {
  if (y <= 0)
    return 0;
  return y <= 0.0031308 ? y * 12.92 : 1.055 * std::pow(y, 1 / 2.4) - 0.055;
}
inline double lstar(double y) { return y > 0.008856 ? 116 * std::cbrt(y) - 16 : 903.3 * y; }

// Tone stage, run at table build.

// Code 0..1 to tone-mapped 0..1, before any decode.
inline double tone_curve(double x, const PictureParams &p) {
  const double bp = p.black / 255.0;
  x = x <= bp ? 0.0 : (x - bp) / (1.0 - bp);
  if (p.gamma != 100 && x > 0)
    x = std::pow(x, p.gamma / 100.0);
  if (p.contrast != 100 && x > 0 && x < 1) {
    const double k = p.contrast / 100.0, a = std::pow(x, k), b = std::pow(1 - x, k);
    x = a / (a + b);
  }
  if (p.rolloff != 0) {
    constexpr double knee = 0.6;
    if (x > knee) {
      const double t = (x - knee) / (1 - knee);
      x = knee + (1 - knee) * (t - p.rolloff / 100.0 * 0.35 * t * t);
    }
  }
  return x < 0 ? 0 : (x > 1 ? 1 : x);
}

// Scaler values: 9 bits, linear light or code x2.
constexpr int VBITS = 9;
constexpr int VMAX = (1 << VBITS) - 1;
constexpr int VCODE = 2;

inline void build_curve(const PictureParams &p, uint16_t *curve) {
  for (int c = 0; c < 256; c++) {
    const double y = tone_curve(c / 255.0, p);
    const double v = p.linear ? srgb_decode(y) * VMAX : y * 255.0 * VCODE;
    curve[c] = static_cast<uint16_t>(v + 0.5);
  }
}

// Integer luma/chroma saturation of one colour.
inline void saturate(const uint8_t *in, int sat, uint8_t *out) {
  const int y = (77 * in[0] + 150 * in[1] + 29 * in[2] + 128) >> 8;
  for (int i = 0; i < 3; i++) {
    int v = sat == 100 ? in[i] : y + ((in[i] - y) * sat + (in[i] >= y ? 50 : -50)) / 100;
    out[i] = static_cast<uint8_t>(v < 0 ? 0 : (v > 255 ? 255 : v));
  }
}

// Weights in 1/128; red and blue share a word.
constexpr int WBITS = 7;
constexpr uint32_t RB_MASK = static_cast<uint32_t>(VMAX) | static_cast<uint32_t>(VMAX) << 16;
constexpr uint32_t RB_HALF = (1u << (WBITS - 1)) | (1u << (WBITS - 1)) << 16;

struct ColorTable {
  uint32_t rb[256];
  uint32_t g[256];
};

// Palette to scaler values through saturation and curve.
inline void build_palette(const uint8_t *pal, int sat, const uint16_t *curve, ColorTable *t) {
  for (int i = 0; i < 256; i++) {
    uint8_t c[3];
    saturate(pal + i * 3, sat, c);
    t->rb[i] = curve[c[0]] | static_cast<uint32_t>(curve[c[2]]) << 16;
    t->g[i] = curve[c[1]];
  }
}

// Palette untouched: code x2.
inline void build_raw(const uint8_t *pal, ColorTable *t) {
  for (int i = 0; i < 256; i++) {
    t->rb[i] = pal[i * 3] * VCODE | static_cast<uint32_t>(pal[i * 3 + 2] * VCODE) << 16;
    t->g[i] = pal[i * 3 + 1] * VCODE;
  }
}

// Bayer 2x2 thresholds by pixel phase.
constexpr double DITHER_T[4] = {0.125, 0.625, 0.875, 0.375};

// Below this share of the first step: black.
constexpr double BLACK_CUT = 0.4;

// Panel steps per code; built once, kept off the stack.
struct PanelModel {
  double e[256];
  double lv_y[256];
  int lv_code[256];
  uint8_t near[256];
  uint8_t dith[4][256];
};

inline void build_panel_model(const PanelDrive &d, PanelModel *m) {
  panel_emission(d, m->e);
  // One code per distinct level, the lowest.
  int n = 0;
  for (int i = 0; i < 256; i++)
    if (n == 0 || m->e[i] > m->lv_y[n - 1]) {
      m->lv_code[n] = i;
      m->lv_y[n] = m->e[i];
      n++;
    }
  for (int i = 0; i < 256; i++) {
    const double yt = srgb_decode(i / 255.0), lt = lstar(yt);
    int hi = 0;
    while (hi < n - 1 && m->lv_y[hi] < yt)
      hi++;
    const int lo = hi > 0 && m->lv_y[hi] > yt ? hi - 1 : hi;
    const double l_lo = lstar(m->lv_y[lo]), l_hi = lstar(m->lv_y[hi]);
    const double cut = lo == 0 ? l_lo + (l_hi - l_lo) * BLACK_CUT : (l_lo + l_hi) / 2;
    const int near = lt < cut ? lo : hi;
    m->near[i] = static_cast<uint8_t>(m->lv_code[near]);
    for (int ph = 0; ph < 4; ph++) {
      int pick = near;
      // Never dither between black and the first step.
      if (lo != hi && lo > 0) {
        const double f = (yt - m->lv_y[lo]) / (m->lv_y[hi] - m->lv_y[lo]);
        pick = f > DITHER_T[ph] ? hi : lo;
      }
      m->dith[ph][i] = static_cast<uint8_t>(m->lv_code[pick]);
    }
  }
}

// Perceptual code to panel code; 4 dither phases.
inline void led_from_model(const PictureParams &p, const PanelModel &m, uint8_t (*out)[256]) {
  for (int ph = 0; ph < 4; ph++)
    for (int i = 0; i < 256; i++)
      out[ph][i] = !p.led ? static_cast<uint8_t>(i) : (p.dither ? m.dith[ph][i] : m.near[i]);
}

// Host and test form; not for small stacks.
inline void build_led(const PictureParams &p, const PanelDrive &d, uint8_t (*out)[256]) {
  static PanelModel m;
  build_panel_model(d, &m);
  led_from_model(p, m, out);
}

// Luma tone: index sqrt(Y) x TONE_STEPS.
constexpr int TONE_STEPS = 256;

// Tone curve on luminance only, so hue holds.
inline void build_tone_y(const PictureParams &p, float *ty) {
  for (int k = 0; k <= TONE_STEPS; k++) {
    const double s = static_cast<double>(k) / TONE_STEPS, y = s * s;
    ty[k] = static_cast<float>(srgb_decode(tone_curve(srgb_encode(y), p)));
  }
}

// Palette in linear light, tone scaled by luma.
inline void build_palette_luma(const uint8_t *pal, int sat, const float *lin, const float *ty, ColorTable *t) {
  for (int i = 0; i < 256; i++) {
    uint8_t c[3];
    saturate(pal + i * 3, sat, c);
    const float r = lin[c[0]], g = lin[c[1]], b = lin[c[2]];
    const float y = 0.2126f * r + 0.7152f * g + 0.0722f * b;
    float k = 0;
    if (y > 0) {
      float q = std::sqrt(y) * TONE_STEPS;
      q = q > TONE_STEPS ? TONE_STEPS : q;
      const int j = static_cast<int>(q);
      const float yt = j >= TONE_STEPS ? ty[TONE_STEPS] : ty[j] + (ty[j + 1] - ty[j]) * (q - j);
      k = yt / y;
    }
    auto v = [&](float x) {
      x *= k;
      x = x > 1 ? 1 : x;
      return static_cast<uint32_t>(x * VMAX + 0.5f);
    };
    t->rb[i] = v(r) | v(b) << 16;
    t->g[i] = v(g);
  }
}

// View geometry per panel shape.

struct ViewGeom {
  int src_x, src_y, src_w, src_h;     // source rectangle, PD_FP units
  int view_x, view_y, view_w, view_h; // picture rectangle, panel pixels
  int blocks;                         // engine screen size
};

// 3D view height with the status bar.
constexpr int PD_VIEW_ROWS = 168;

inline bool view_geometry(View v, int out_w, int out_h, ViewGeom *g) {
  if (out_w <= 0 || out_h <= 0 || out_w > PD_MAX_OUT || out_h > PD_MAX_OUT)
    return false;
  const int full_w = PD_SRC_W * PD_FP, full_h = PD_SRC_H * PD_FP;
  *g = ViewGeom{0, 0, full_w, full_h, 0, 0, out_w, out_h, 10};
  switch (v) {
    case View::FILL:
      return true;
    case View::TALL: {
      g->blocks = 11;
      // Same vertical stretch on every panel shape.
      const int keep = static_cast<int>(static_cast<int64_t>(full_h) * out_h / out_w);
      if (keep < full_h) {
        g->src_h = keep;
        g->src_y = (full_h - keep) / 2;
      }
      return true;
    }
    case View::CROP: {
      // Square pixels, horizon centred; source pixels 1.2 tall.
      int w = full_w;
      int h = static_cast<int>(static_cast<int64_t>(w) * 5 * out_h / (6 * out_w));
      int rows = PD_VIEW_ROWS * PD_FP;
      if (h > rows) {
        // Squarer panels: the full-height view, size 11.
        g->blocks = 11;
        rows = full_h;
        h = rows;
        w = static_cast<int>(static_cast<int64_t>(h) * 6 * out_w / (5 * out_h));
        if (w > full_w) {
          w = full_w;
          h = static_cast<int>(static_cast<int64_t>(w) * 5 * out_h / (6 * out_w));
        }
      }
      g->src_w = w;
      g->src_h = h;
      g->src_x = (full_w - w) / 2;
      g->src_y = (rows - h) / 2;
      return true;
    }
    default: {
      // As pd_scaler_init: 4:3 letterbox, crop-zoom, pillarbox.
      const int fit_h = (out_w * 3 + 2) / 4;
      if (fit_h <= out_h) {
        g->view_y = (out_h - fit_h) / 2;
        g->view_h = fit_h;
      } else if (out_h * 10 >= fit_h * 6) {
        const int keep = static_cast<int>(static_cast<int64_t>(full_h) * out_h / fit_h);
        g->src_y = (full_h - keep) / 2;
        g->src_h = keep;
      } else {
        const int fit_w = (out_h * 4 + 1) / 3;
        g->view_x = (out_w - fit_w) / 2;
        g->view_w = fit_w;
      }
      return true;
    }
  }
}

// Whole 320x200 page at 4:3, for title, tally and menu.
inline bool page_geometry(int out_w, int out_h, ViewGeom *g) {
  if (!view_geometry(View::FILL, out_w, out_h, g))
    return false;
  if (out_w * 3 <= out_h * 4) {
    g->view_h = (out_w * 3 + 2) / 4;
    g->view_y = (out_h - g->view_h) / 2;
  } else {
    g->view_w = (out_h * 4 + 1) / 3;
    g->view_x = (out_w - g->view_w) / 2;
  }
  return true;
}

// Views that crop or stretch pages show them whole.
inline bool view_fits_pages(View v) { return v == View::CROP || v == View::TALL; }

// Menu view: the menu's own box, as large as fits.

// Scales in 1/64; source pixels stay square.
constexpr int MENU_ONE = 64;
constexpr int MENU_MAX_SCALE = 2 * MENU_ONE;
// Below this the big menu font blurs.
constexpr int MENU_READ_SCALE = 48;
constexpr int MENU_MARGIN = 3;
// Rows kept in view when the list scrolls.
constexpr int MENU_SCROLL_ROWS = 3;
constexpr int MENU_LINE = PD_MENU_LINE;
// Title kept if it costs at most 15%.
constexpr int MENU_KEEP_ALL_PCT = 85;

inline pd_rect_t menu_pad(const pd_rect_t &r) {
  pd_rect_t p{r.x0 - MENU_MARGIN, r.y0 - MENU_MARGIN, r.x1 + MENU_MARGIN, r.y1 + MENU_MARGIN};
  p.x0 = p.x0 < 0 ? 0 : p.x0;
  p.y0 = p.y0 < 0 ? 0 : p.y0;
  p.x1 = p.x1 > PD_SRC_W ? PD_SRC_W : p.x1;
  p.y1 = p.y1 > PD_SRC_H ? PD_SRC_H : p.y1;
  return p;
}

// Largest scale for the box; whole numbers above 1x.
inline int menu_scale(int w, int h, int out_w, int out_h) {
  if (w <= 0 || h <= 0)
    return 0;
  int s = out_w * MENU_ONE / w;
  const int sy = out_h * MENU_ONE / h;
  s = sy < s ? sy : s;
  s = s > MENU_MAX_SCALE ? MENU_MAX_SCALE : s;
  if (s >= MENU_ONE)
    s = s / MENU_ONE * MENU_ONE;
  return s < 1 ? 1 : s;
}

// Source pixels that fit out panel pixels.
inline int menu_window(int out, int s) { return s > 0 ? out * MENU_ONE / s : 0; }

// Source span [a, b) alone, centred; black elsewhere.
inline void menu_axis(int a, int b, int out, int s, int *src, int *len, int *view, int *view_len) {
  *src = a * PD_FP;
  *len = (b - a) * PD_FP;
  int v = ((b - a) * s + MENU_ONE / 2) / MENU_ONE;
  v = v > out ? out : (v < 1 ? 1 : v);
  *view_len = v;
  *view = (out - v) / 2;
}

// Cut between rows k-1 and k, in their gap.
inline int menu_cut(const pd_menu_box_t &m, int k) {
  const int gap = MENU_LINE - m.row_h;
  return m.row_y0 + k * MENU_LINE - (gap > 0 ? gap / 2 : 0);
}

// Whole rows around the selection that fit win; row count.
inline int menu_rows(const pd_menu_box_t &m, int top, int bottom, int win, int *y0, int *y1) {
  for (int n = m.rows; n >= 1; n--) {
    int j = m.on - (n - 1) / 2;
    j = j > m.rows - n ? m.rows - n : j;
    j = j < 0 ? 0 : j;
    // The selection never on a cut edge.
    if ((m.on == j && j > 0) || (m.on == j + n - 1 && j + n < m.rows))
      continue;
    const int t = j == 0 ? top : menu_cut(m, j);
    const int b = j + n == m.rows ? bottom : menu_cut(m, j + n);
    if (b - t <= win) {
      *y0 = t;
      *y1 = b;
      return n;
    }
  }
  // Nothing fits: the selected row alone.
  *y0 = m.on == 0 ? top : menu_cut(m, m.on);
  *y1 = m.on + 1 == m.rows ? bottom : menu_cut(m, m.on + 1);
  if (*y1 - *y0 > win) {
    *y0 = (*y0 + *y1 - win) / 2;
    *y1 = *y0 + win;
  }
  return 0;
}

// Source rectangle for the menu; false keeps the normal view.
inline bool menu_geometry(const pd_menu_box_t &m, int out_w, int out_h, ViewGeom *g, int *scale = nullptr) {
  if ((m.kind != PD_MENU_LIST && m.kind != PD_MENU_MESSAGE) || out_w <= 0 || out_h <= 0 || out_w > PD_MAX_OUT ||
      out_h > PD_MAX_OUT)
    return false;
  const pd_rect_t all = menu_pad(m.all);
  pd_rect_t items = menu_pad(m.items);
  // Items box never takes in the title's edge.
  items.y0 = items.y0 < m.title_y1 ? m.title_y1 : items.y0;
  const int s_all = menu_scale(all.x1 - all.x0, all.y1 - all.y0, out_w, out_h);
  if (s_all == 0)
    return false;
  pd_rect_t box = all;
  int s = s_all;
  const bool rows = m.kind == PD_MENU_LIST && m.rows > 0 && m.row_h > 0 && items.y1 > items.y0;
  if (rows) {
    const int iw = items.x1 - items.x0, ih = items.y1 - items.y0;
    const int s_items = menu_scale(iw, ih, out_w, out_h);
    if (s_items >= MENU_READ_SCALE) {
      if (s_all * 100 < s_items * MENU_KEEP_ALL_PCT) {
        box = items;
        s = s_items;
      }
    } else {
      // Too small whole: fit the width, scroll whole rows.
      const int tall = MENU_SCROLL_ROWS * MENU_LINE + 2 * MENU_MARGIN;
      const int si = menu_scale(iw, tall, out_w, out_h);
      const int sa = menu_scale(all.x1 - all.x0, tall, out_w, out_h);
      const bool title = m.title_y1 > 0 && sa * 100 >= si * MENU_KEEP_ALL_PCT;
      box = title ? all : items;
      s = title ? sa : si;
      const int whole = menu_scale(box.x1 - box.x0, box.y1 - box.y0, out_w, out_h);
      s = s < whole ? whole : s;
      const int win = menu_window(out_h, s);
      const int n = menu_rows(m, items.y0, items.y1, win, &box.y0, &box.y1);
      int t0 = 0, t1 = 0;
      // Title on top when it costs at most 15%.
      if (title && menu_rows(m, all.y0, items.y1, win, &t0, &t1) * 100 >= n * MENU_KEEP_ALL_PCT && t0 < items.y0) {
        box.y0 = t0;
        box.y1 = t1;
      } else {
        box.x0 = items.x0;
        box.x1 = items.x1;
      }
    }
  }
  *g = ViewGeom{0, 0, 0, 0, 0, 0, out_w, out_h, 10};
  menu_axis(box.x0, box.x1, out_w, s, &g->src_x, &g->src_w, &g->view_x, &g->view_w);
  menu_axis(box.y0, box.y1, out_h, s, &g->src_y, &g->src_h, &g->view_y, &g->view_h);
  if (scale != nullptr)
    *scale = s;
  return true;
}

inline bool same_geom(const ViewGeom &a, const ViewGeom &b) {
  return a.src_x == b.src_x && a.src_y == b.src_y && a.src_w == b.src_w && a.src_h == b.src_h &&
         a.view_x == b.view_x && a.view_y == b.view_y && a.view_w == b.view_w && a.view_h == b.view_h;
}

// Narrower footprint than area: about half a step.
inline int spans_sharp(pd_span_t *spans, int n, int start, int len, int limit_px) {
  if (n <= 0 || n > PD_MAX_OUT || len <= 0)
    return 0;
  const int step = len / n;
  const int width = step > PD_FP ? (step / 2 > PD_FP ? step / 2 : PD_FP) : step;
  for (int i = 0; i < n; i++) {
    const int c = start + static_cast<int>(static_cast<int64_t>(len) * (2 * i + 1) / (2 * n));
    int a = c - width / 2, b = a + width;
    if (a < 0) {
      b -= a;
      a = 0;
    }
    if (b > limit_px * PD_FP) {
      a -= b - limit_px * PD_FP;
      b = limit_px * PD_FP;
    }
    pd_span_t *s = &spans[i];
    const int p0 = a / PD_FP, p1 = (b + PD_FP - 1) / PD_FP;
    if (b <= a || p0 < 0 || p1 > limit_px || p1 - p0 > PD_MAX_TAPS)
      return 0;
    s->first = static_cast<uint16_t>(p0);
    s->count = static_cast<uint8_t>(p1 - p0);
    int sum = 0, big = 0;
    for (int p = p0; p < p1; p++) {
      const int lo = a > p * PD_FP ? a : p * PD_FP;
      const int hi = b < (p + 1) * PD_FP ? b : (p + 1) * PD_FP;
      const int w = (hi - lo) * PD_FP / (b - a);
      s->w[p - p0] = static_cast<uint16_t>(w);
      sum += w;
      if (w > s->w[big])
        big = p - p0;
    }
    s->w[big] = static_cast<uint16_t>(s->w[big] + PD_FP - sum);
  }
  return 1;
}

// Scaler: rows filtered once, then columns.

struct Tap {
  uint16_t first;
  uint8_t count;
  uint8_t w[PD_MAX_TAPS];
};

// 1/1024 weights to 1/128, remainder on the heaviest tap.
inline void to_tap(const pd_span_t &s, Tap &t) {
  t.first = s.first;
  t.count = s.count;
  int sum = 0, big = 0;
  constexpr int shift = 10 - WBITS;
  for (int i = 0; i < s.count; i++) {
    t.w[i] = static_cast<uint8_t>((s.w[i] + (1 << (shift - 1))) >> shift);
    sum += t.w[i];
    if (s.w[i] > s.w[big])
      big = i;
  }
  t.w[big] = static_cast<uint8_t>(t.w[big] + (1 << WBITS) - sum);
}

// Rows filtered once, then columns; 16-bit lanes.
class PictureScaler {
 public:
  static constexpr int RING = PD_MAX_TAPS;

  bool init(const ViewGeom &g, int out_w, int out_h, Resample r) {
    pd_scaler_t *s = &geom_;
    if (!pd_scaler_init_rect(s, out_w, out_h, g.src_x, g.src_y, g.src_w, g.src_h, g.view_x, g.view_y, g.view_w,
                             g.view_h))
      return false;
    if (r == Resample::SHARP && (!spans_sharp(s->cols, g.view_w, g.src_x, g.src_w, PD_SRC_W) ||
                                 !spans_sharp(s->rows, g.view_h, g.src_y, g.src_h, PD_SRC_H)))
      return false;
    for (int x = 0; x < s->view_w; x++)
      to_tap(s->cols[x], cols_[x]);
    for (int y = 0; y < s->view_h; y++)
      to_tap(s->rows[y], rows_[y]);
    return true;
  }

  const pd_scaler_t &geometry() const { return geom_; }

  // View only; lut maps to 8 bits, or halves.
  void scale(const uint8_t *src, uint8_t *out, const ColorTable &t, const uint8_t *lut) {
    const pd_scaler_t &s = geom_;
    for (int i = 0; i < RING; i++)
      tag_[i] = -1;
    for (int y = 0; y < s.view_h; y++) {
      const Tap &ry = rows_[y];
      const uint32_t *rbs[PD_MAX_TAPS];
      const uint16_t *gs[PD_MAX_TAPS];
      for (int j = 0; j < ry.count; j++) {
        row_(src, t, ry.first + j);
        rbs[j] = hrb_[(ry.first + j) % RING];
        gs[j] = hg_[(ry.first + j) % RING];
      }
      uint8_t *o = out + (static_cast<size_t>(s.view_y + y) * s.out_w + s.view_x) * 3;
      for (int x = 0; x < s.view_w; x++) {
        uint32_t rb = 0, g = 0;
        for (int j = 0; j < ry.count; j++) {
          rb += rbs[j][x] * ry.w[j];
          g += gs[j][x] * ry.w[j];
        }
        rb = ((rb + RB_HALF) >> WBITS) & RB_MASK;
        g = (g + (1u << (WBITS - 1))) >> WBITS;
        const uint32_t r = rb & 0xFFFF, b = rb >> 16;
        if (lut != nullptr) {
          o[0] = lut[r];
          o[1] = lut[g];
          o[2] = lut[b];
        } else {
          o[0] = static_cast<uint8_t>((r + 1) >> 1);
          o[1] = static_cast<uint8_t>((g + 1) >> 1);
          o[2] = static_cast<uint8_t>((b + 1) >> 1);
        }
        o += 3;
      }
    }
  }

 private:
  void row_(const uint8_t *src, const ColorTable &t, int r) {
    const int slot = r % RING;
    if (tag_[slot] == r)
      return;
    tag_[slot] = r;
    const uint8_t *line = src + static_cast<size_t>(r) * PD_SRC_W;
    uint32_t *hrb = hrb_[slot];
    uint16_t *hg = hg_[slot];
    for (int x = 0; x < geom_.view_w; x++) {
      const Tap &tp = cols_[x];
      const uint8_t *p = line + tp.first;
      uint32_t rb = 0, g = 0;
      for (int i = 0; i < tp.count; i++) {
        rb += t.rb[p[i]] * tp.w[i];
        g += t.g[p[i]] * tp.w[i];
      }
      hrb[x] = ((rb + RB_HALF) >> WBITS) & RB_MASK;
      hg[x] = static_cast<uint16_t>((g + (1u << (WBITS - 1))) >> WBITS);
    }
  }

  pd_scaler_t geom_{};
  Tap cols_[PD_MAX_OUT]{};
  Tap rows_[PD_MAX_OUT]{};
  int tag_[RING]{};
  uint32_t hrb_[RING][PD_MAX_OUT]{};
  uint16_t hg_[RING][PD_MAX_OUT]{};
};

// Sharpen and panel mapping, in place.

inline uint8_t luma(const uint8_t *p) { return static_cast<uint8_t>((77 * p[0] + 150 * p[1] + 29 * p[2] + 128) >> 8); }

inline uint8_t clamp8(int v) { return static_cast<uint8_t>(v < 0 ? 0 : (v > 255 ? 255 : v)); }

// Luma unsharp mask clamped to the 5-pixel range: no halos.
inline int sharpen_delta(int c, int n, int s, int w, int e, int amount) {
  const int v[4] = {n, s, w, e};
  int lo = c, hi = c;
  for (int i = 0; i < 4; i++) {
    lo = v[i] < lo ? v[i] : lo;
    hi = v[i] > hi ? v[i] : hi;
  }
  int t = c + (4 * c - n - s - w - e) * amount / 200;
  t = t < lo ? lo : (t > hi ? hi : t);
  return t - c;
}

// Sharpens (amount > 0), then maps through lut phases.
inline void finish_view(uint8_t *f, int w, const pd_scaler_t &g, int amount, const uint8_t (*lut)[256],
                        uint8_t (*ring)[PD_MAX_OUT]) {
  const int x0 = g.view_x, y0 = g.view_y, vw = g.view_w, vh = g.view_h;
  auto row_ptr = [&](int y) { return f + (static_cast<size_t>(y) * w + x0) * 3; };
  auto luma_row = [&](int y, uint8_t *dst) {
    const uint8_t *p = row_ptr(y);
    for (int x = 0; x < vw; x++, p += 3)
      dst[x] = luma(p);
  };
  uint8_t *prev = ring[0], *cur = ring[1], *next = ring[2];
  if (amount > 0) {
    luma_row(y0, cur);
    memcpy(prev, cur, static_cast<size_t>(vw));
  }
  for (int y = y0; y < y0 + vh; y++) {
    uint8_t *p = row_ptr(y);
    const uint8_t *l0 = lut[(y & 1) * 2], *l1 = lut[(y & 1) * 2 + 1];
    if (amount > 0) {
      if (y + 1 < y0 + vh)
        luma_row(y + 1, next);
      else
        memcpy(next, cur, static_cast<size_t>(vw));
      for (int x = 0; x < vw; x++, p += 3) {
        const int c = cur[x];
        const int d = sharpen_delta(c, prev[x], next[x], cur[x > 0 ? x - 1 : x], cur[x + 1 < vw ? x + 1 : x], amount);
        const uint8_t *l = ((x0 + x) & 1) ? l1 : l0;
        p[0] = l[clamp8(p[0] + d)];
        p[1] = l[clamp8(p[1] + d)];
        p[2] = l[clamp8(p[2] + d)];
      }
      uint8_t *t = prev;
      prev = cur;
      cur = next;
      next = t;
    } else {
      for (int x = 0; x < vw; x++, p += 3) {
        const uint8_t *l = ((x0 + x) & 1) ? l1 : l0;
        p[0] = l[p[0]];
        p[1] = l[p[1]];
        p[2] = l[p[2]];
      }
    }
  }
}

// The whole picture path.

class Picture {
 public:
  // Drive from panel_drive for this panel and brightness.
  bool init(int out_w, int out_h, const PanelDrive &drive) {
    out_w_ = out_w;
    out_h_ = out_h;
    drive_ = drive;
    levels_ = panel_level_count(drive);
    for (int v = 0; v <= VMAX; v++)
      enc_[v] = static_cast<uint8_t>(srgb_encode(v / static_cast<double>(VMAX)) * 255.0 + 0.5);
    for (int c = 0; c < 256; c++)
      lin_[c] = static_cast<float>(srgb_decode(c / 255.0));
    build_panel_model(drive, &model_);
    const int preset = default_preset(out_w, out_h);
    return set(PRESETS[preset].p, default_view(out_w, out_h), preset);
  }

  // preset is -1 for custom values.
  bool set(const PictureParams &p, View v, int preset) {
    ViewGeom g, pg;
    if (!view_geometry(v, out_w_, out_h_, &g) || !scaler_.init(g, out_w_, out_h_, p.resample) ||
        !page_geometry(out_w_, out_h_, &pg) || !page_.init(pg, out_w_, out_h_, p.resample)) {
      // Keep the last working geometry.
      if (view_geometry(view_, out_w_, out_h_, &g))
        scaler_.init(g, out_w_, out_h_, p_.resample);
      if (page_geometry(out_w_, out_h_, &pg))
        page_.init(pg, out_w_, out_h_, p_.resample);
      return false;
    }
    p_ = p;
    view_ = v;
    page_on_ = page_on_ && view_fits_pages(v);
    preset_ = preset;
    blocks_ = g.blocks;
    if (p_.linear)
      build_tone_y(p_, tone_y_);
    else
      build_curve(p_, curve_);
    led_from_model(p_, model_, led_);
    finish_ = p_.sharp > 0 || (p_.led && p_.dither);
    for (int v9 = 0; v9 <= VMAX; v9++) {
      const uint8_t c = p_.linear ? enc_[v9] : static_cast<uint8_t>((v9 + 1) >> 1);
      out_[v9] = finish_ ? c : led_[0][c];
    }
    have_pal_ = false;
    return true;
  }

  const PictureParams &params() const { return p_; }
  View view() const { return view_; }
  int preset() const { return preset_; }
  int blocks() const { return blocks_; }
  // New brightness or timing: model and tables again.
  bool set_drive(const PanelDrive &drive) {
    drive_ = drive;
    levels_ = panel_level_count(drive);
    build_panel_model(drive, &model_);
    return set(p_, view_, preset_);
  }
  const PanelDrive &drive() const { return drive_; }
  int levels() const { return levels_; }
  const pd_scaler_t &geometry() const { return active_().geometry(); }
  // Pages; CROP and TALL show them whole.
  void set_page(bool page) { page_on_ = page && view_fits_pages(view_); }
  bool page() const { return page_on_; }

  // Menu view over any view; true when the geometry changed.
  bool set_menu(const pd_menu_box_t *m) {
    ViewGeom g{};
    int s = 0;
    const bool was = menu_on_;
    if (m == nullptr || !menu_geometry(*m, out_w_, out_h_, &g, &s)) {
      menu_on_ = false;
      return was;
    }
    if (was && same_geom(g, menu_geom_))
      return false;
    // Whole scales: area is exact nearest; else the narrow filter.
    const Resample r = s % MENU_ONE == 0 ? Resample::AREA : Resample::SHARP;
    if (!menu_.init(g, out_w_, out_h_, r)) {
      menu_on_ = false;
      return was;
    }
    menu_geom_ = g;
    menu_scale_ = s;
    menu_on_ = true;
    return true;
  }
  bool menu() const { return menu_on_; }
  // Menu scale in 1/64 while the menu view is on.
  int menu_scale_x64() const { return menu_on_ ? menu_scale_ : 0; }

  // Panel code to sRGB of the light emitted.
  void emitted_srgb(uint8_t *enc) const {
    for (int i = 0; i < 256; i++)
      enc[i] = static_cast<uint8_t>(srgb_encode(model_.e[i]) * 255.0 + 0.5);
  }

  // Tables rebuilt only when the palette changes.
  void set_palette(const uint8_t *pal) {
    if (have_pal_ && memcmp(pal, pal_copy_, sizeof(pal_copy_)) == 0)
      return;
    memcpy(pal_copy_, pal, sizeof(pal_copy_));
    if (p_.linear)
      build_palette_luma(pal, p_.sat, lin_, tone_y_, &tbl_);
    else
      build_palette(pal, p_.sat, curve_, &tbl_);
    build_raw(pal, &raw_);
    have_pal_ = true;
  }

  // Writes the view rectangle of frame only.
  void render(const uint8_t *src, const uint8_t *pal, uint8_t *frame) {
    set_palette(pal);
    active_().scale(src, frame, tbl_, out_);
    if (finish_)
      finish_view(frame, out_w_, active_().geometry(), p_.sharp, led_, ring_);
  }

  // Same view, palette colours untouched.
  void render_raw(const uint8_t *src, const uint8_t *pal, uint8_t *frame) {
    set_palette(pal);
    active_().scale(src, frame, raw_, nullptr);
  }

 private:
  PictureScaler &active_() { return menu_on_ ? menu_ : (page_on_ ? page_ : scaler_); }
  const PictureScaler &active_() const { return menu_on_ ? menu_ : (page_on_ ? page_ : scaler_); }

  int out_w_{0}, out_h_{0}, levels_{0};
  PanelDrive drive_{};
  PictureParams p_{};
  View view_{View::LETTERBOX};
  int preset_{0};
  int blocks_{10};
  bool finish_{false};
  bool have_pal_{false};
  PictureScaler scaler_{};
  PictureScaler page_{};
  bool page_on_{false};
  PictureScaler menu_{};
  ViewGeom menu_geom_{};
  int menu_scale_{0};
  bool menu_on_{false};
  uint16_t curve_[256]{};
  float tone_y_[TONE_STEPS + 1]{};
  float lin_[256]{};
  PanelModel model_{};
  uint8_t enc_[VMAX + 1]{};
  uint8_t out_[VMAX + 1]{};
  uint8_t led_[4][256]{};
  ColorTable tbl_{};
  ColorTable raw_{};
  uint8_t pal_copy_[768]{};
  uint8_t ring_[3][PD_MAX_OUT]{};
};

// HTTP query: preset, view and overrides.

struct PictureRequest {
  int preset{-1};
  int view{-1};
  int detail{-1};
  // Set fields, -1 when absent.
  int gamma{-1}, black{-1}, contrast{-1}, sat{-1}, sharp{-1}, rolloff{-1};
  int linear{-1}, led{-1}, dither{-1}, resample{-1};
};

inline bool parse_int(const char *s, size_t n, int lo, int hi, int *out) {
  if (n == 0 || n > 4)
    return false;
  int v = 0;
  for (size_t i = 0; i < n; i++) {
    if (s[i] < '0' || s[i] > '9')
      return false;
    v = v * 10 + (s[i] - '0');
  }
  if (v < lo || v > hi)
    return false;
  *out = v;
  return true;
}

// Any subset; false on unknown or out of range.
inline bool parse_picture_query(const char *q, PictureRequest *r) {
  *r = PictureRequest{};
  if (q == nullptr)
    return false;
  bool any = false;
  while (*q != '\0') {
    const char *amp = strchr(q, '&');
    const size_t len = amp ? static_cast<size_t>(amp - q) : strlen(q);
    const char *eq = static_cast<const char *>(memchr(q, '=', len));
    if (eq == nullptr)
      return false;
    const size_t kl = static_cast<size_t>(eq - q), vl = len - kl - 1;
    char key[12] = {}, val[16] = {};
    if (kl == 0 || kl >= sizeof(key) || vl >= sizeof(val))
      return false;
    memcpy(key, q, kl);
    memcpy(val, eq + 1, vl);
    // Query '+' is a space; %2B is a plus.
    for (char *c = val; *c; c++)
      if (*c == '%' && c[1] == '2' && (c[2] == 'B' || c[2] == 'b')) {
        *c = '+';
        memmove(c + 1, c + 3, strlen(c + 3) + 1);
      }
    bool ok;
    if (strcmp(key, "preset") == 0)
      ok = (r->preset = preset_index(val)) >= 0;
    else if (strcmp(key, "view") == 0)
      ok = (r->view = view_index(val)) >= 0;
    else if (strcmp(key, "resample") == 0)
      ok = (r->resample = strcmp(val, "sharp") == 0 ? 1 : (strcmp(val, "area") == 0 ? 0 : -1)) >= 0;
    else if (strcmp(key, "gamma") == 0)
      ok = parse_int(val, vl, 50, 300, &r->gamma);
    else if (strcmp(key, "black") == 0)
      ok = parse_int(val, vl, 0, 64, &r->black);
    else if (strcmp(key, "contrast") == 0)
      ok = parse_int(val, vl, 50, 200, &r->contrast);
    else if (strcmp(key, "sat") == 0)
      ok = parse_int(val, vl, 0, 250, &r->sat);
    else if (strcmp(key, "sharp") == 0)
      ok = parse_int(val, vl, 0, 100, &r->sharp);
    else if (strcmp(key, "rolloff") == 0)
      ok = parse_int(val, vl, 0, 100, &r->rolloff);
    else if (strcmp(key, "linear") == 0)
      ok = parse_int(val, vl, 0, 1, &r->linear);
    else if (strcmp(key, "led") == 0)
      ok = parse_int(val, vl, 0, 1, &r->led);
    else if (strcmp(key, "dither") == 0)
      ok = parse_int(val, vl, 0, 1, &r->dither);
    else if (strcmp(key, "detail") == 0)
      ok = parse_int(val, vl, 0, 1, &r->detail);
    else
      ok = false;
    if (!ok)
      return false;
    any = true;
    q += len;
    if (*q == '&')
      q++;
  }
  return any;
}

// Preset first, then overrides; preset becomes -1 if changed.
inline void apply_request(const PictureRequest &r, PictureParams *p, View *v, int *preset) {
  if (r.preset >= 0) {
    *p = PRESETS[r.preset].p;
    *preset = r.preset;
  }
  if (r.view >= 0)
    *v = static_cast<View>(r.view);
  bool custom = false;
  auto set16 = [&](int x, uint16_t &f) {
    if (x >= 0) {
      custom |= f != x;
      f = static_cast<uint16_t>(x);
    }
  };
  auto set8 = [&](int x, uint8_t &f) {
    if (x >= 0) {
      custom |= f != x;
      f = static_cast<uint8_t>(x);
    }
  };
  auto setb = [&](int x, bool &f) {
    if (x >= 0) {
      custom |= f != (x == 1);
      f = x == 1;
    }
  };
  set16(r.gamma, p->gamma);
  set8(r.black, p->black);
  set16(r.contrast, p->contrast);
  set16(r.sat, p->sat);
  set8(r.sharp, p->sharp);
  set8(r.rolloff, p->rolloff);
  setb(r.linear, p->linear);
  setb(r.led, p->led);
  setb(r.dither, p->dither);
  if (r.resample >= 0) {
    custom |= p->resample != static_cast<Resample>(r.resample);
    p->resample = static_cast<Resample>(r.resample);
  }
  if (custom)
    *preset = -1;
}

inline int picture_params_json(char *buf, size_t cap, const PictureParams &p, View v, int preset, int detail,
                               const PanelDrive &d, int levels, uint32_t render_us) {
  return snprintf(buf, cap,
                  "{\"preset\":\"%s\",\"view\":\"%s\",\"gamma\":%u,\"black\":%u,\"contrast\":%u,\"sat\":%u,"
                  "\"sharp\":%u,\"rolloff\":%u,\"linear\":%d,\"led\":%d,\"dither\":%d,\"resample\":\"%s\","
                  "\"detail\":%d,\"panel_low_planes\":%d,\"panel_levels\":%d,\"panel_brightness\":%u,"
                  "\"render_us\":%u}",
                  preset >= 0 ? PRESETS[preset].name : "CUSTOM", view_name(v), p.gamma, p.black, p.contrast, p.sat,
                  p.sharp, p.rolloff, p.linear ? 1 : 0, p.led ? 1 : 0, p.dither ? 1 : 0,
                  p.resample == Resample::SHARP ? "sharp" : "area", detail, d.t + 1, levels,
                  static_cast<unsigned>(d.brightness),
                  static_cast<unsigned>(render_us));
}

}  // namespace arcade
