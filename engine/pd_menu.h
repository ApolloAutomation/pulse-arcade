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
/* What the game's menu drew, for the menu view. */
#ifndef PD_MENU_H
#define PD_MENU_H

#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
  PD_MENU_NONE = 0,
  PD_MENU_LIST,    /* items and the skull cursor */
  PD_MENU_PAGE,    /* full-screen help page */
  PD_MENU_MESSAGE, /* centred message box */
};

/* The question a message box asks, if any. */
enum {
  PD_ASK_NONE = 0,
  PD_ASK_QUIT,
  PD_ASK_END_GAME,
  PD_ASK_NIGHTMARE,
  PD_ASK_YES_NO,
  PD_ASK_ANY_KEY,
};

/* Source pixels, half-open: [x0, x1) by [y0, y1). */
typedef struct {
  int x0, y0, x1, y1;
} pd_rect_t;

typedef struct {
  int kind;
  int ask;
  pd_rect_t all;   /* everything the menu drew */
  pd_rect_t items; /* items, values, skull at every row */
  int focus_y0;    /* selected row, source rows */
  int focus_y1;
  int rows;     /* list rows; 0 if unknown */
  int on;       /* index of the selected row */
  int row_y0;   /* row 0 content top, skull aside */
  int row_h;    /* content height of every row */
  int title_y1; /* bottom of the title; 0 if none */
} pd_menu_box_t;

/* Row pitch of the game's menus. */
#define PD_MENU_LINE 16
/* Most rows a list may report. */
#define PD_MENU_MAX_ROWS 32
/* Origin unknown: every patch counts as an item. */
#define PD_MENU_NO_ORIGIN (-100000)

/* One frame's patches, in running rectangles. */
typedef struct {
  pd_rect_t drawn, items, last;
  int title_y1;
  int lo, hi;           /* row content, origin relative */
  int prev_lo, prev_hi; /* the same without the last patch */
  int patches;
} pd_menu_collect_t;

static inline void pd_rect_add(pd_rect_t *r, const pd_rect_t *a) {
  if (a->x1 <= a->x0 || a->y1 <= a->y0)
    return;
  if (r->x1 <= r->x0 || r->y1 <= r->y0) {
    *r = *a;
    return;
  }
  r->x0 = a->x0 < r->x0 ? a->x0 : r->x0;
  r->y0 = a->y0 < r->y0 ? a->y0 : r->y0;
  r->x1 = a->x1 > r->x1 ? a->x1 : r->x1;
  r->y1 = a->y1 > r->y1 ? a->y1 : r->y1;
}

static inline void pd_menu_reset(pd_menu_collect_t *c) {
  memset(c, 0, sizeof(*c));
  c->lo = c->prev_lo = 1 << 20;
  c->hi = c->prev_hi = -(1 << 20);
}

/* Floor division by the row pitch. */
static inline int pd_menu_row_of(int dy) {
  return dy >= 0 ? dy / PD_MENU_LINE : -((-dy + PD_MENU_LINE - 1) / PD_MENU_LINE);
}

/* A patch drawn at y; origin is the menu's y. */
static inline void pd_menu_add(pd_menu_collect_t *c, const pd_rect_t *r, int y, int origin) {
  pd_rect_add(&c->drawn, r);
  c->prev_lo = c->lo;
  c->prev_hi = c->hi;
  c->last = *r;
  c->patches++;
  if (r->x1 <= r->x0 || r->y1 <= r->y0)
    return;
  if (origin == PD_MENU_NO_ORIGIN) {
    pd_rect_add(&c->items, r);
    return;
  }
  /* Nearest row; the title sits above row 0. */
  const int row = pd_menu_row_of(y - origin + PD_MENU_LINE / 2);
  if (row < 0) {
    c->title_y1 = r->y1 > c->title_y1 ? r->y1 : c->title_y1;
    return;
  }
  pd_rect_add(&c->items, r);
  const int base = origin + row * PD_MENU_LINE;
  c->lo = r->y0 - base < c->lo ? r->y0 - base : c->lo;
  c->hi = r->y1 - base > c->hi ? r->y1 - base : c->hi;
}

/* List box: last patch is the skull; rows clamped. */
static inline void pd_menu_list(const pd_menu_collect_t *c, int origin, int rows, int on, pd_menu_box_t *m) {
  memset(m, 0, sizeof(*m));
  if (c->patches <= 0)
    return;
  m->kind = PD_MENU_LIST;
  m->all = c->drawn;
  m->items = c->items;
  m->focus_y0 = c->last.y0;
  m->focus_y1 = c->last.y1;
  rows = rows < 1 ? 1 : (rows > PD_MENU_MAX_ROWS ? PD_MENU_MAX_ROWS : rows);
  if (origin == PD_MENU_NO_ORIGIN || on < 0 || on >= rows)
    return;
  m->rows = rows;
  m->on = on;
  m->title_y1 = c->title_y1;
  /* Skull aside, unless it is all there is. */
  int lo = c->prev_lo, hi = c->prev_hi;
  if (lo > hi) {
    lo = c->last.y0 - (origin + on * PD_MENU_LINE);
    hi = c->last.y1 - (origin + on * PD_MENU_LINE);
  }
  m->row_y0 = origin + lo;
  m->row_h = hi - lo;
  /* The skull column at every row. */
  for (int k = 0; k < rows; k++) {
    pd_rect_t r = c->last;
    r.y0 += (k - on) * PD_MENU_LINE;
    r.y1 += (k - on) * PD_MENU_LINE;
    r.y0 = r.y0 < 0 ? 0 : r.y0;
    r.y1 = r.y1 > 200 ? 200 : r.y1;
    pd_rect_add(&m->items, &r);
    pd_rect_add(&m->all, &r);
  }
}

/* Message box or help page: one block. */
static inline void pd_menu_block(const pd_menu_collect_t *c, int kind, int ask, pd_menu_box_t *m) {
  memset(m, 0, sizeof(*m));
  if (c->patches <= 0)
    return;
  m->kind = kind;
  m->ask = ask;
  m->all = m->items = c->drawn;
  m->focus_y0 = c->drawn.y0;
  m->focus_y1 = c->drawn.y1;
}

#ifdef __cplusplus
}
#endif

#endif
