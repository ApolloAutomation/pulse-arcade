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
/* Area-filter downscaler: 320x200 palette frame to RGB888. Host-testable. */
#ifndef PD_SCALE_H
#define PD_SCALE_H

#include <stdint.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PD_SRC_W 320
#define PD_SRC_H 200
#define PD_MAX_OUT 256
#define PD_MAX_TAPS 8
/* Weights and positions in 1/1024 source pixel. */
#define PD_FP 1024

typedef struct {
  uint16_t first;
  uint8_t count;
  uint16_t w[PD_MAX_TAPS]; /* sums to PD_FP */
} pd_span_t;

typedef struct {
  int out_w, out_h;                  /* panel logical size */
  int view_x, view_y, view_w, view_h; /* where the picture lands */
  int src_x, src_y, src_w, src_h;    /* source rectangle, PD_FP units */
  pd_span_t cols[PD_MAX_OUT];
  pd_span_t rows[PD_MAX_OUT];
} pd_scaler_t;

/* n spans over [start, start + len), PD_FP units. */
static inline int pd_spans(pd_span_t *spans, int n, int start, int len, int limit_px) {
  if (n <= 0 || n > PD_MAX_OUT || len <= 0)
    return 0;
  for (int i = 0; i < n; i++) {
    const int a = start + (int) ((int64_t) len * i / n);
    const int b = start + (int) ((int64_t) len * (i + 1) / n);
    pd_span_t *s = &spans[i];
    const int p0 = a / PD_FP, p1 = (b + PD_FP - 1) / PD_FP;
    if (b <= a || p0 < 0 || p1 > limit_px || p1 - p0 > PD_MAX_TAPS)
      return 0;
    s->first = (uint16_t) p0;
    s->count = (uint8_t) (p1 - p0);
    int sum = 0, big = 0;
    for (int p = p0; p < p1; p++) {
      const int lo = a > p * PD_FP ? a : p * PD_FP;
      const int hi = b < (p + 1) * PD_FP ? b : (p + 1) * PD_FP;
      const int w = (hi - lo) * PD_FP / (b - a);
      s->w[p - p0] = (uint16_t) w;
      sum += w;
      if (w > s->w[big])
        big = p - p0;
    }
    /* Rounding remainder goes to the heaviest tap. */
    s->w[big] = (uint16_t) (s->w[big] + PD_FP - sum);
  }
  return 1;
}

/* Explicit source and view rectangles. Returns 1 on success. */
static inline int pd_scaler_init_rect(pd_scaler_t *s, int out_w, int out_h, int src_x, int src_y, int src_w,
                                      int src_h, int view_x, int view_y, int view_w, int view_h) {
  memset(s, 0, sizeof(*s));
  if (out_w <= 0 || out_h <= 0 || out_w > PD_MAX_OUT || out_h > PD_MAX_OUT || view_x < 0 || view_y < 0 ||
      view_x + view_w > out_w || view_y + view_h > out_h || src_x < 0 || src_y < 0 ||
      src_x + src_w > PD_SRC_W * PD_FP || src_y + src_h > PD_SRC_H * PD_FP)
    return 0;
  s->out_w = out_w;
  s->out_h = out_h;
  s->view_x = view_x;
  s->view_y = view_y;
  s->view_w = view_w;
  s->view_h = view_h;
  s->src_x = src_x;
  s->src_y = src_y;
  s->src_w = src_w;
  s->src_h = src_h;
  return pd_spans(s->cols, view_w, src_x, src_w, PD_SRC_W) && pd_spans(s->rows, view_h, src_y, src_h, PD_SRC_H);
}

/* 4:3 letterbox, crop-zoom if 60% rows remain, else pillarbox. */
static inline int pd_scaler_init(pd_scaler_t *s, int out_w, int out_h) {
  const int full_w = PD_SRC_W * PD_FP, full_h = PD_SRC_H * PD_FP;
  const int fit_h = (out_w * 3 + 2) / 4;
  if (fit_h <= out_h)
    return pd_scaler_init_rect(s, out_w, out_h, 0, 0, full_w, full_h, 0, (out_h - fit_h) / 2, out_w, fit_h);
  if (out_h * 10 >= fit_h * 6) {
    const int keep = (int) ((int64_t) full_h * out_h / fit_h);
    return pd_scaler_init_rect(s, out_w, out_h, 0, (full_h - keep) / 2, full_w, keep, 0, 0, out_w, out_h);
  }
  const int fit_w = (out_h * 4 + 1) / 3;
  return pd_scaler_init_rect(s, out_w, out_h, 0, 0, full_w, full_h, (out_w - fit_w) / 2, 0, fit_w, out_h);
}

/* src: 320x200 indices; pal: 256 RGB triples; out: RGB888. */
static inline void pd_scale(const pd_scaler_t *s, const uint8_t *src, const uint8_t *pal, uint8_t *out) {
  memset(out, 0, (size_t) s->out_w * s->out_h * 3);
  for (int y = 0; y < s->view_h; y++) {
    const pd_span_t *ry = &s->rows[y];
    uint8_t *o = out + ((size_t) (s->view_y + y) * s->out_w + s->view_x) * 3;
    for (int x = 0; x < s->view_w; x++) {
      const pd_span_t *rx = &s->cols[x];
      uint32_t r = 0, g = 0, b = 0;
      for (int j = 0; j < ry->count; j++) {
        const uint8_t *row = src + (size_t) (ry->first + j) * PD_SRC_W + rx->first;
        uint32_t rr = 0, gg = 0, bb = 0;
        for (int i = 0; i < rx->count; i++) {
          const uint8_t *c = pal + row[i] * 3;
          rr += c[0] * rx->w[i];
          gg += c[1] * rx->w[i];
          bb += c[2] * rx->w[i];
        }
        r += rr * ry->w[j];
        g += gg * ry->w[j];
        b += bb * ry->w[j];
      }
      o[0] = (uint8_t) ((r + PD_FP * PD_FP / 2) / (PD_FP * PD_FP));
      o[1] = (uint8_t) ((g + PD_FP * PD_FP / 2) / (PD_FP * PD_FP));
      o[2] = (uint8_t) ((b + PD_FP * PD_FP / 2) / (PD_FP * PD_FP));
      o += 3;
    }
  }
}

#ifdef __cplusplus
}
#endif

#endif
