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
// Picture path: panel model, tone tables, views, sharpening, presets.
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "check.h"
#include "pad_blit.h"
#include "pd_picture.h"

using namespace arcade;

namespace {

std::vector<uint8_t> random_bytes(size_t n, unsigned seed) {
  std::vector<uint8_t> v(n);
  for (auto &c : v) {
    seed = seed * 1103515245u + 12345u;
    c = static_cast<uint8_t>(seed >> 16);
  }
  return v;
}

bool monotonic(const uint16_t *v, int n) {
  for (int i = 1; i < n; i++)
    if (v[i] < v[i - 1])
      return false;
  return true;
}

}  // namespace

// Views the engine draws at full height.
static bool g_full_height(View v, int w, int h) { return v == View::TALL || (v == View::CROP && w == h); }

int main() {
  // Bit planes shown once, as the driver picks them.
  CHECK_EQ(bcm_transition(256, 32, 20000000, 60), 2);
  CHECK_EQ(bcm_transition(128, 32, 20000000, 60), 1);
  CHECK_EQ(bcm_transition(64, 32, 20000000, 60), 0);
  CHECK_EQ(bcm_weight(255, 2), 34);
  CHECK_EQ(bcm_weight(255, 0), 128);
  CHECK_EQ(bcm_weight(7, 2), 3);
  CHECK_EQ(bcm_weight(8, 2), 1);

  // Emission: monotonic, black and white endpoints.
  for (int t = 0; t <= 2; t++) {
    double e[256];
    panel_emission(t, e);
    CHECK_EQ(e[0], 0.0);
    CHECK(std::fabs(e[255] - 1.0) < 1e-9);
    bool mono = true;
    for (int i = 1; i < 256; i++)
      mono &= e[i] >= e[i - 1];
    CHECK(mono);
  }
  {
    // On 2x2 the first step is 1/34: a lift.
    double e[256];
    panel_emission(2, e);
    int first = 0;
    while (e[first] == 0)
      first++;
    CHECK(std::fabs(e[first] - 1.0 / 34) < 1e-9);
    CHECK(e[16] > 4 * srgb_decode(16 / 255.0));
  }

  // Tone curves: monotonic, endpoints, black point.
  for (int i = 0; i < PRESET_COUNT; i++) {
    const PictureParams &p = PRESETS[i].p;
    uint16_t c[256];
    build_curve(p, c);
    CHECK(monotonic(c, 256));
    CHECK_EQ(c[0], 0);
    if (p.rolloff == 0)
      CHECK_EQ(c[255], p.linear ? VMAX : 255 * VCODE);
    else
      CHECK(c[255] < (p.linear ? VMAX : 255 * VCODE) && c[255] > VMAX / 2);
    for (int k = 0; k <= p.black; k++)
      CHECK_EQ(c[k], 0);
    if (p.black > 0)
      CHECK(c[p.black + 24] > 0);
  }
  {
    // Identity: code x2, exact.
    PictureParams id;
    uint16_t c[256];
    build_curve(id, c);
    bool exact = true;
    for (int k = 0; k < 256; k++)
      exact &= c[k] == k * VCODE;
    CHECK(exact);
    // Black point 40 with nothing else.
    PictureParams bp;
    bp.black = 40;
    build_curve(bp, c);
    CHECK_EQ(c[40], 0);
    CHECK(c[41] > 0 && c[41] < 6);
    CHECK_EQ(c[255], 255 * VCODE);
    // Contrast darkens below mid grey, lifts above.
    PictureParams ct;
    ct.contrast = 150;
    build_curve(ct, c);
    CHECK(c[64] < 64 * VCODE && c[192] > 192 * VCODE);
    CHECK(std::abs(c[128] - 128 * VCODE) < 5);
    // Gamma above 1 darkens the mid-tones.
    PictureParams gm;
    gm.gamma = 150;
    build_curve(gm, c);
    CHECK(c[128] < 128 * VCODE * 3 / 4);
  }
  // Saturation: grey stays grey, colour moves from luma.
  {
    const uint8_t grey[3] = {90, 90, 90}, red[3] = {200, 60, 40};
    uint8_t o[3];
    saturate(grey, 200, o);
    CHECK(o[0] == 90 && o[1] == 90 && o[2] == 90);
    saturate(red, 150, o);
    CHECK(o[0] > 200 && o[1] < 60 && o[2] < 40);
    saturate(red, 0, o);
    CHECK(o[0] == o[1] && o[1] == o[2]);
    saturate(red, 100, o);
    CHECK(o[0] == 200 && o[1] == 60 && o[2] == 40);
  }

  // Panel mapping: monotonic, real steps only, darks to black.
  {
    PictureParams p;
    p.led = true;
    uint8_t lut[4][256];
    build_led(p, 2, lut);
    double e[256];
    panel_emission(2, e);
    bool mono = true, steps = true;
    for (int i = 1; i < 256; i++)
      mono &= lut[0][i] >= lut[0][i - 1];
    for (int i = 0; i < 256; i++)
      steps &= lut[0][i] == 0 || e[lut[0][i] - 1] < e[lut[0][i]];
    CHECK(mono);
    CHECK(steps);
    CHECK_EQ(lut[0][0], 0);
    CHECK_EQ(lut[0][255], 255);
    CHECK_EQ(lut[0][20], 0);
    CHECK(lut[0][40] > 0);
    // Off: identity mapping.
    PictureParams off;
    build_led(off, 2, lut);
    bool id = true;
    for (int i = 0; i < 256; i++)
      id &= lut[0][i] == i && lut[3][i] == i;
    CHECK(id);
    // Dither: four phases average near the target.
    p.dither = true;
    build_led(p, 2, lut);
    double worst = 0;
    int mixed = 0;
    for (int i = 60; i < 256; i++) {
      double avg = 0;
      for (int ph = 0; ph < 4; ph++)
        avg += e[lut[ph][i]] / 4;
      mixed += lut[0][i] != lut[2][i];
      const double err = std::fabs(avg - srgb_decode(i / 255.0));
      worst = err > worst ? err : worst;
    }
    CHECK(mixed > 50);
    CHECK(worst < 1.0 / 34 / 2);
    // Never between black and the first step.
    for (int ph = 0; ph < 4; ph++)
      CHECK_EQ(lut[ph][20], 0);
  }

  // Black cut: below the first step's share, black.
  {
    static PanelModel m;
    build_panel_model(2, &m);
    double first = 0;
    for (int i = 0; i < 256 && first == 0; i++)
      first = m.lv_y[i] > 0 ? m.lv_y[i] : 0;
    for (int i = 1; i < 256; i++) {
      const double l = lstar(srgb_decode(i / 255.0));
      if (l < lstar(first) * BLACK_CUT - 0.5)
        CHECK_EQ(m.near[i], 0);
      else if (l > lstar(first) * BLACK_CUT + 0.5 && l < lstar(first))
        CHECK(m.near[i] > 0);
    }
  }
  // Luma tone: identity keeps colour, hue holds under tone.
  {
    static float lin[256], ty[TONE_STEPS + 1];
    for (int c = 0; c < 256; c++)
      lin[c] = static_cast<float>(srgb_decode(c / 255.0));
    PictureParams id;
    id.linear = true;
    build_tone_y(id, ty);
    uint8_t pal[768];
    for (int i = 0; i < 256; i++) {
      pal[i * 3] = static_cast<uint8_t>(i);
      pal[i * 3 + 1] = static_cast<uint8_t>(i * 3 / 5);
      pal[i * 3 + 2] = static_cast<uint8_t>(i / 3);
    }
    ColorTable t;
    build_palette_luma(pal, 100, lin, ty, &t);
    int worst = 0;
    for (int i = 0; i < 256; i++) {
      const int r = static_cast<int>(t.rb[i] & 0xFFFF), b = static_cast<int>(t.rb[i] >> 16);
      const int want_r = static_cast<int>(lin[pal[i * 3]] * VMAX + 0.5f);
      const int want_b = static_cast<int>(lin[pal[i * 3 + 2]] * VMAX + 0.5f);
      worst = std::max(worst, std::max(std::abs(r - want_r), std::abs(b - want_b)));
      CHECK(r <= VMAX && b <= VMAX && static_cast<int>(t.g[i]) <= VMAX);
    }
    CHECK(worst <= 2);
    // Darker tone: channel ratios kept for a brown.
    PictureParams dk = PRESETS[preset_index("DEEP")].p;
    build_tone_y(dk, ty);
    build_palette_luma(pal, 100, lin, ty, &t);
    const int i = 120;
    const double r0 = lin[pal[i * 3]], g0 = lin[pal[i * 3 + 1]];
    const double r1 = t.rb[i] & 0xFFFF, g1 = t.g[i];
    CHECK(g1 > 0 && std::fabs(r1 / g1 - r0 / g0) < 0.05 * r0 / g0);
    CHECK(r1 < r0 * VMAX);
    // Black stays black, white stays white.
    CHECK_EQ(t.rb[0], 0u);
    CHECK_EQ(t.g[0], 0u);
    const uint8_t white[768] = {255, 255, 255};
    build_tone_y(PRESETS[0].p, ty);
    build_palette_luma(white, 100, lin, ty, &t);
    CHECK_EQ(t.g[0], static_cast<uint32_t>(VMAX));
  }

  // Sharpen: clamped to the neighbours, so no halos.
  CHECK_EQ(sharpen_delta(100, 100, 100, 100, 100, 100), 0);
  CHECK_EQ(sharpen_delta(0, 255, 0, 0, 0, 100), 0);
  CHECK_EQ(sharpen_delta(255, 0, 0, 0, 0, 100), 0);
  CHECK(sharpen_delta(130, 130, 130, 100, 200, 100) < 0);
  CHECK(130 + sharpen_delta(130, 130, 130, 100, 200, 100) >= 100);
  for (int k = 0; k < 2000; k++) {
    const auto v = random_bytes(5, 7 + k);
    const int d = sharpen_delta(v[0], v[1], v[2], v[3], v[4], k % 101);
    int lo = 255, hi = 0;
    for (int x : v) {
      lo = x < lo ? x : lo;
      hi = x > hi ? x : hi;
    }
    CHECK(v[0] + d >= lo && v[0] + d <= hi);
  }
  {
    // White text on black keeps its edges and background.
    const int w = 32, h = 16;
    std::vector<uint8_t> f(w * h * 3, 0);
    for (int x = 4; x < 28; x++)
      for (int c = 0; c < 3; c++)
        f[(8 * w + x) * 3 + c] = 255;
    std::vector<uint8_t> before = f;
    pd_scaler_t g{};
    g.out_w = w;
    g.out_h = h;
    g.view_w = w;
    g.view_h = h;
    uint8_t id[4][256], ring[3][PD_MAX_OUT];
    for (int ph = 0; ph < 4; ph++)
      for (int i = 0; i < 256; i++)
        id[ph][i] = static_cast<uint8_t>(i);
    finish_view(f.data(), w, g, 100, id, ring);
    CHECK(f == before);
    // A soft edge gets steeper, within its range.
    for (int y = 0; y < h; y++)
      for (int x = 0; x < w; x++)
        for (int c = 0; c < 3; c++)
          f[(y * w + x) * 3 + c] = static_cast<uint8_t>(x < 10 ? 60 : (x == 10 ? 100 : (x == 11 ? 170 : 200)));
    finish_view(f.data(), w, g, 100, id, ring);
    CHECK(f[(4 * w + 10) * 3] < 100 && f[(4 * w + 10) * 3] >= 60);
    CHECK(f[(4 * w + 11) * 3] > 170 && f[(4 * w + 11) * 3] <= 200);
    CHECK_EQ(f[(4 * w + 5) * 3], 60);
    CHECK_EQ(f[(4 * w + 20) * 3], 200);
  }

  // Views: geometry on every Pulse layout.
  const std::pair<int, int> sizes[] = {{64, 64}, {128, 64}, {192, 64}, {256, 64}, {128, 128}};
  for (auto [w, h] : sizes) {
    for (int v = 0; v < VIEW_COUNT; v++) {
      ViewGeom g{};
      CHECK(view_geometry(static_cast<View>(v), w, h, &g));
      CHECK(g.src_x >= 0 && g.src_y >= 0 && g.src_x + g.src_w <= PD_SRC_W * PD_FP &&
            g.src_y + g.src_h <= PD_SRC_H * PD_FP);
      CHECK(g.view_x >= 0 && g.view_y >= 0 && g.view_x + g.view_w <= w && g.view_y + g.view_h <= h);
      for (int r = 0; r < 2; r++) {
        static PictureScaler sc;
        CHECK(sc.init(g, w, h, static_cast<Resample>(r)));
      }
      const View view = static_cast<View>(v);
      // Square panels crop the full-height view.
      const bool full_height = view == View::TALL || (view == View::CROP && w == h);
      CHECK_EQ(g.blocks, full_height ? 11 : 10);
      if (view != View::LETTERBOX) {
        CHECK(g.view_x == 0 && g.view_y == 0 && g.view_w == w && g.view_h == h);
      }
      if (view == View::FILL) {
        CHECK(g.src_w == PD_SRC_W * PD_FP && g.src_h == PD_SRC_H * PD_FP);
      }
      if (view == View::CROP) {
        // Square pixels, inside the 3D view, horizon centred.
        const int rows = g.blocks == 11 ? PD_SRC_H : PD_VIEW_ROWS;
        CHECK(g.src_y + g.src_h <= rows * PD_FP);
        CHECK(std::abs(2 * g.src_y + g.src_h - rows * PD_FP) <= 1);
        CHECK(std::abs(2 * g.src_x + g.src_w - PD_SRC_W * PD_FP) <= 1);
        const double aspect = (g.src_w / static_cast<double>(w)) / (g.src_h * 1.2 / h);
        CHECK(std::fabs(aspect - 1.0) < 0.02);
        // Wide panels: full width; square: full height.
        if (w > h)
          CHECK_EQ(g.src_w, PD_SRC_W * PD_FP);
        else
          CHECK_EQ(g.src_h, PD_SRC_H * PD_FP);
      }
      if (view == View::TALL) {
        // Centred rows of the full-height view.
        CHECK(std::abs(2 * g.src_y + g.src_h - PD_SRC_H * PD_FP) <= 1);
        CHECK_EQ(g.src_w, PD_SRC_W * PD_FP);
      }
      if (view == View::LETTERBOX) {
        static pd_scaler_t ref;
        CHECK(pd_scaler_init(&ref, w, h));
        CHECK(ref.view_x == g.view_x && ref.view_y == g.view_y && ref.view_w == g.view_w &&
              ref.view_h == g.view_h && ref.src_y == g.src_y && ref.src_h == g.src_h);
        // 4:3 or wider shown at its own shape.
        if (g.view_w < w)
          CHECK(std::abs(g.view_w * 3 - g.view_h * 4) <= 3);
      }
    }
  }
  {
    ViewGeom g{};
    view_geometry(View::LETTERBOX, 128, 128, &g);
    CHECK(g.view_y == 16 && g.view_h == 96 && g.view_w == 128);
    view_geometry(View::LETTERBOX, 64, 64, &g);
    CHECK(g.view_y == 8 && g.view_h == 48 && g.view_w == 64);
    view_geometry(View::LETTERBOX, 192, 64, &g);
    CHECK(g.view_x == 53 && g.view_w == 85 && g.view_h == 64);
    view_geometry(View::LETTERBOX, 256, 64, &g);
    CHECK(g.view_x == 85 && g.view_w == 85 && g.view_h == 64);
    view_geometry(View::CROP, 128, 128, &g);
    CHECK(g.src_w == 240 * PD_FP && g.src_h == 200 * PD_FP && g.src_x == 40 * PD_FP && g.src_y == 0);
    view_geometry(View::CROP, 64, 64, &g);
    CHECK(g.src_w == 240 * PD_FP && g.src_h == 200 * PD_FP);
    view_geometry(View::CROP, 128, 64, &g);
    CHECK(g.src_h / PD_FP == 133 && g.blocks == 10);
    view_geometry(View::CROP, 192, 64, &g);
    CHECK(g.src_h / PD_FP == 88 && g.blocks == 10);
    view_geometry(View::CROP, 256, 64, &g);
    CHECK(g.src_h / PD_FP == 66 && g.blocks == 10);
    view_geometry(View::TALL, 128, 64, &g);
    CHECK_EQ(g.src_h, 100 * PD_FP);
    view_geometry(View::TALL, 64, 64, &g);
    CHECK_EQ(g.src_h, 200 * PD_FP);
    CHECK(!view_geometry(View::FILL, 0, 64, &g));
  }

  // Start-up picture and view per layout.
  {
    CHECK(default_view(128, 128) == View::FILL);
    CHECK(default_view(64, 64) == View::CROP);
    CHECK(default_view(128, 64) == View::CROP);
    CHECK(default_view(192, 64) == View::CROP);
    CHECK(default_view(256, 64) == View::CROP);
    for (auto [w, h] : sizes)
      CHECK_EQ(default_preset(w, h), preset_index("NATURAL"));
    CHECK_EQ(layout_slot(1, 1), 0);
    CHECK_EQ(layout_slot(2, 1), 1);
    CHECK_EQ(layout_slot(3, 1), 2);
    CHECK_EQ(layout_slot(4, 1), 3);
    CHECK_EQ(layout_slot(2, 2), 4);
    CHECK_EQ(layout_slot(1, 2), -1);
    CHECK_EQ(layout_slot(5, 1), -1);
    CHECK_EQ(LAYOUT_SLOTS, 5);
    // A fresh Picture starts on the layout's default.
    static Picture pic;
    for (auto [w, h] : sizes) {
      CHECK(pic.init(w, h, bcm_transition(w * h / 64, 32, 20000000, 60)));
      CHECK(pic.view() == default_view(w, h));
      CHECK_EQ(pic.preset(), default_preset(w, h));
      CHECK_EQ(pic.blocks(), (default_view(w, h) == View::CROP && w == h) ? 11 : 10);
    }
    // Pages: whole frame at 4:3, inside the panel.
    for (auto [w, h] : sizes) {
      ViewGeom g{};
      CHECK(page_geometry(w, h, &g));
      CHECK(g.src_x == 0 && g.src_y == 0 && g.src_w == PD_SRC_W * PD_FP && g.src_h == PD_SRC_H * PD_FP);
      CHECK(g.view_w == w || g.view_h == h);
      CHECK(std::abs(g.view_w * 3 - g.view_h * 4) <= 3);
      CHECK(std::abs(2 * g.view_x + g.view_w - w) <= 1 && std::abs(2 * g.view_y + g.view_h - h) <= 1);
      CHECK(pic.init(w, h, 2));
      for (int v = 0; v < VIEW_COUNT; v++) {
        CHECK(pic.set(PRESETS[0].p, static_cast<View>(v), 0));
        const pd_scaler_t view_g = pic.geometry();
        pic.set_page(true);
        const bool fits = static_cast<View>(v) == View::CROP || static_cast<View>(v) == View::TALL;
        CHECK_EQ(pic.page(), fits);
        CHECK_EQ(pic.geometry().view_w, fits ? g.view_w : view_g.view_w);
        CHECK_EQ(pic.geometry().view_h, fits ? g.view_h : view_g.view_h);
        CHECK_EQ(pic.blocks(), g_full_height(static_cast<View>(v), w, h) ? 11 : 10);
        pic.set_page(false);
        CHECK_EQ(pic.geometry().view_w, view_g.view_w);
      }
      // A view change off CROP drops page mode.
      CHECK(pic.set(PRESETS[0].p, View::CROP, 0));
      pic.set_page(true);
      CHECK(pic.set(PRESETS[0].p, View::FILL, 0));
      CHECK(!pic.page());
    }
    // Fewer chained panels: more brightness steps.
    const int t1 = bcm_transition(64, 32, 20000000, 60), t2 = bcm_transition(128, 32, 20000000, 60);
    const int t4 = bcm_transition(256, 32, 20000000, 60);
    CHECK(t1 <= t2 && t2 <= t4);
    CHECK(t1 < t4);
  }

  // Sharp resampling: narrower taps, weights still sum.
  {
    pd_span_t a[128], b[128];
    CHECK(pd_spans(a, 128, 0, PD_SRC_W * PD_FP, PD_SRC_W));
    CHECK(spans_sharp(b, 128, 0, PD_SRC_W * PD_FP, PD_SRC_W));
    int taps_a = 0, taps_b = 0, bad = 0;
    for (int i = 0; i < 128; i++) {
      taps_a += a[i].count;
      taps_b += b[i].count;
      int sum = 0;
      for (int k = 0; k < b[i].count; k++)
        sum += b[i].w[k];
      bad += sum != PD_FP;
    }
    CHECK_EQ(bad, 0);
    CHECK(taps_b < taps_a);
  }

  // Names and cycling.
  CHECK_EQ(preset_index("NATURAL"), 0);
  CHECK_EQ(preset_index("ORIGINAL"), ORIGINAL_PRESET);
  CHECK_EQ(preset_index("sharp+deep"), 4);
  CHECK_EQ(preset_index("SHARP DEEP"), 4);
  CHECK_EQ(preset_index("Sharp-Deep"), 4);
  CHECK_EQ(DEFAULT_PRESET, preset_index("natural"));
  // Dither only as a remote option.
  for (int i = 0; i < PRESET_COUNT; i++)
    CHECK(!PRESETS[i].p.dither);
  CHECK_EQ(preset_index("deeper"), -1);
  CHECK_EQ(view_index("crop"), 3);
  CHECK_EQ(view_index("LetterBox"), 0);
  CHECK_EQ(view_index("wide"), -1);
  CHECK_EQ(cycle_index(PRESET_COUNT - 1, 1, PRESET_COUNT), 0);
  CHECK_EQ(cycle_index(0, -1, PRESET_COUNT), PRESET_COUNT - 1);
  CHECK_EQ(cycle_index(1, 7, PRESET_COUNT), 2);
  CHECK_EQ(cycle_index(3, 1, VIEW_COUNT), 0);
  {
    int p = DEFAULT_PRESET, seen = 0;
    for (int k = 0; k < PRESET_COUNT; k++) {
      p = cycle_index(p, 1, PRESET_COUNT);
      seen |= 1 << p;
    }
    CHECK_EQ(p, DEFAULT_PRESET);
    CHECK_EQ(seen, (1 << PRESET_COUNT) - 1);
  }

  // The HTTP query parser.
  {
    PictureRequest r;
    CHECK(parse_picture_query("preset=vivid&view=crop", &r));
    CHECK(r.preset == 2 && r.view == 3 && r.gamma == -1);
    CHECK(parse_picture_query("preset=SHARP%2BDEEP", &r));
    CHECK_EQ(r.preset, 4);
    CHECK(parse_picture_query("gamma=140&black=12&contrast=120&sat=130&sharp=40&detail=1", &r));
    CHECK(r.gamma == 140 && r.black == 12 && r.contrast == 120 && r.sat == 130 && r.sharp == 40 && r.detail == 1);
    CHECK(!parse_picture_query("gamma=20", &r));
    CHECK(!parse_picture_query("black=65", &r));
    CHECK(!parse_picture_query("colour=1", &r));
    CHECK(!parse_picture_query("sharp=", &r));
    CHECK(!parse_picture_query("", &r));
    CHECK(!parse_picture_query("view=wide", &r));
    PictureParams p = PRESETS[1].p;
    View v = View::FILL;
    int preset = 1;
    parse_picture_query("preset=deep&sharp=30", &r);
    apply_request(r, &p, &v, &preset);
    CHECK_EQ(preset, 3);
    parse_picture_query("sharp=55", &r);
    apply_request(r, &p, &v, &preset);
    CHECK_EQ(preset, -1);
    CHECK_EQ(p.sharp, 55);
    CHECK(v == View::FILL);
    char buf[512];
    const int n = picture_params_json(buf, sizeof(buf), p, v, preset, 0, 2, 1234);
    CHECK(n > 0 && n < static_cast<int>(sizeof(buf)));
    CHECK(strstr(buf, "\"preset\":\"CUSTOM\"") != nullptr);
    CHECK(strstr(buf, "\"view\":\"FILL\"") != nullptr);
    CHECK(strstr(buf, "\"panel_low_planes\":3") != nullptr);
  }

  // Whole path: ORIGINAL matches the untouched scaler.
  {
    const auto src = random_bytes(PD_SRC_W * PD_SRC_H, 3), pal = random_bytes(768, 5);
    static Picture pic;
    static FastScaler fs;
    for (auto [w, h] : sizes) {
      CHECK(pic.init(w, h, bcm_transition(w * h / 64, 32, 20000000, 60)));
      CHECK(pic.set(PRESETS[ORIGINAL_PRESET].p, View::LETTERBOX, ORIGINAL_PRESET));
      CHECK(fs.init(w, h));
      std::vector<uint8_t> a(w * h * 3, 0x77), b(w * h * 3, 0x77), raw(w * h * 3, 0x77);
      pic.render(src.data(), pal.data(), a.data());
      fs.set_palette(pal.data());
      fs.scale(src.data(), b.data());
      CHECK(a == b);
      pic.render_raw(src.data(), pal.data(), raw.data());
      CHECK(raw == b);
      // Every preset and view writes only its view.
      for (int i = 0; i < PRESET_COUNT; i++)
        for (int v = 0; v < 2 * VIEW_COUNT; v++) {
          CHECK(pic.set(PRESETS[i].p, static_cast<View>(v % VIEW_COUNT), i));
          // Second pass: as on a title page.
          pic.set_page(v >= VIEW_COUNT);
          std::vector<uint8_t> f(w * h * 3 + 16, 0x77);
          pic.render(src.data(), pal.data(), f.data());
          const pd_scaler_t &g = pic.geometry();
          int outside = 0;
          for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
              const bool in = x >= g.view_x && x < g.view_x + g.view_w && y >= g.view_y && y < g.view_y + g.view_h;
              if (!in)
                outside += f[(y * w + x) * 3] != 0x77;
            }
          for (int k = 0; k < 16; k++)
            outside += f[w * h * 3 + k] != 0x77;
          CHECK_EQ(outside, 0);
          CHECK_EQ(pic.blocks(), g_full_height(static_cast<View>(v % VIEW_COUNT), w, h) ? 11 : 10);
        }
      pic.set_page(false);
    }
    // Flat colour: the tone stage, exactly.
    CHECK(pic.init(128, 128, 2));
    PictureParams p = PRESETS[1].p;
    p.sharp = 0;
    CHECK(pic.set(p, View::FILL, -1));
    std::vector<uint8_t> flat(PD_SRC_W * PD_SRC_H, 77), f(128 * 128 * 3);
    pic.render(flat.data(), pal.data(), f.data());
    bool same = true;
    for (int k = 3; k < 128 * 128 * 3; k++)
      same &= f[k] == f[k % 3];
    CHECK(same);
  }

  return report("test_picture");
}
