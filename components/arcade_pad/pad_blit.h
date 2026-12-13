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
// Controller build frame path: changed-run diff. Host-testable.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

#include "pd_picture.h"

namespace arcade {

// Letterbox with the palette untouched, for comparisons.
class FastScaler {
 public:
  bool init(int out_w, int out_h) {
    ViewGeom g;
    have_pal_ = false;
    return view_geometry(View::LETTERBOX, out_w, out_h, &g) && s_.init(g, out_w, out_h, Resample::AREA);
  }

  const pd_scaler_t &geometry() const { return s_.geometry(); }

  void set_palette(const uint8_t *pal) {
    if (have_pal_ && memcmp(pal, pal_copy_, sizeof(pal_copy_)) == 0)
      return;
    memcpy(pal_copy_, pal, sizeof(pal_copy_));
    build_raw(pal, &tbl_);
    have_pal_ = true;
  }

  // Writes the view rectangle only; borders are left alone.
  void scale(const uint8_t *src, uint8_t *out) { s_.scale(src, out, tbl_, nullptr); }

 private:
  PictureScaler s_{};
  ColorTable tbl_{};
  uint8_t pal_copy_[768]{};
  bool have_pal_{false};
};

// Emits merged changed runs; updates prev.
template<typename Emit> int diff_runs(const uint8_t *cur, uint8_t *prev, int w, int y0, int y1, int gap, Emit &&emit) {
  int written = 0;
  for (int y = y0; y < y1; y++) {
    const uint8_t *c = cur + static_cast<size_t>(y) * w * 3;
    uint8_t *p = prev + static_cast<size_t>(y) * w * 3;
    if (memcmp(c, p, static_cast<size_t>(w) * 3) == 0)
      continue;
    int x = 0;
    while (x < w) {
      while (x < w && memcmp(c + x * 3, p + x * 3, 3) == 0)
        x++;
      if (x >= w)
        break;
      const int start = x;
      int last = x, same = 0;
      for (x++; x < w; x++) {
        if (memcmp(c + x * 3, p + x * 3, 3) != 0) {
          last = x;
          same = 0;
        } else if (++same > gap) {
          break;
        }
      }
      const int len = last - start + 1;
      memcpy(p + start * 3, c + start * 3, static_cast<size_t>(len) * 3);
      emit(start, y, len);
      written += len;
      x = last + 1;
    }
  }
  return written;
}

// Rows y0..y1 written whole, to heal any lost write.
template<typename Emit> int refresh_rows(const uint8_t *cur, uint8_t *prev, int w, int y0, int y1, Emit &&emit) {
  for (int y = y0; y < y1; y++) {
    memcpy(prev + static_cast<size_t>(y) * w * 3, cur + static_cast<size_t>(y) * w * 3, static_cast<size_t>(w) * 3);
    emit(0, y, w);
  }
  return (y1 - y0) * w;
}

// Panel output: whole first frame, then refresh rows plus changes.
struct PanelWriter {
  // Next write sends the whole panel.
  void repaint() { first = true; }
  // Runs closer than this are written as one.
  static constexpr int RUN_GAP = 4;
  // Rows rewritten whole each frame, to heal lost writes.
  static constexpr int REFRESH_ROWS = 4;
  bool first{true};
  int refresh_row{0};

  template<typename Emit> int write(const uint8_t *cur, uint8_t *prev, int w, int h, Emit &&emit) {
    if (first) {
      first = false;
      refresh_row = 0;
      return refresh_rows(cur, prev, w, 0, h, emit);
    }
    if (refresh_row >= h)
      refresh_row = 0;
    const int y1 = refresh_row + REFRESH_ROWS < h ? refresh_row + REFRESH_ROWS : h;
    int px = refresh_rows(cur, prev, w, refresh_row, y1, emit);
    refresh_row = y1 >= h ? 0 : y1;
    px += diff_runs(cur, prev, w, 0, h, RUN_GAP, emit);
    return px;
  }
};

}
