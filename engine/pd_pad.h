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
/* Controller state, its mapping to game actions, timers. Host-testable. */
#ifndef PD_PAD_H
#define PD_PAD_H

#include <math.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Buttons; the d-pad hat is folded into four bits. */
enum {
  PD_BTN_A = 1u << 0,
  PD_BTN_B = 1u << 1,
  PD_BTN_X = 1u << 2,
  PD_BTN_Y = 1u << 3,
  PD_BTN_LB = 1u << 4,
  PD_BTN_RB = 1u << 5,
  PD_BTN_VIEW = 1u << 6,
  PD_BTN_MENU = 1u << 7,
  PD_BTN_GUIDE = 1u << 8,
  PD_BTN_LS = 1u << 9,
  PD_BTN_RS = 1u << 10,
  PD_BTN_SHARE = 1u << 11,
  PD_BTN_UP = 1u << 12,
  PD_BTN_DOWN = 1u << 13,
  PD_BTN_LEFT = 1u << 14,
  PD_BTN_RIGHT = 1u << 15,
};

/* Sticks centre 0, up and left negative; triggers 0..1023. */
typedef struct {
  uint32_t buttons;
  int16_t lx, ly, rx, ry;
  uint16_t lt, rt;
} pd_pad_state_t;

/* Game actions the mapping can hold down. */
enum {
  PD_ACT_FIRE = 1u << 0,
  PD_ACT_USE = 1u << 1,
  PD_ACT_ENTER = 1u << 2,
  PD_ACT_ESCAPE = 1u << 3,
  PD_ACT_PREV_WEAPON = 1u << 4,
  PD_ACT_NEXT_WEAPON = 1u << 5,
  PD_ACT_STRAFE_LEFT = 1u << 6,
  PD_ACT_STRAFE_RIGHT = 1u << 7,
  PD_ACT_UP = 1u << 8,
  PD_ACT_DOWN = 1u << 9,
  PD_ACT_LEFT = 1u << 10,
  PD_ACT_RIGHT = 1u << 11,
  PD_ACT_YES = 1u << 12,
  PD_ACT_RUN = 1u << 13,
  PD_ACT_COUNT = 14,
};

/* Stick dead zone, about 21% of full deflection. */
#define PD_PAD_DEAD 7000
/* Right stick dead zone, smaller for fine aim. */
#define PD_PAD_AIM_DEAD 5000
/* Left stick sidestep threshold, with hysteresis. */
#define PD_PAD_STRAFE_ON 13000
#define PD_PAD_STRAFE_OFF 10000
/* Past this the sidestep runs. */
#define PD_PAD_STRAFE_FAST_ON 28000
#define PD_PAD_STRAFE_FAST_OFF 25000
/* Right trigger fire threshold, with hysteresis. */
#define PD_PAD_TRIGGER_ON 300
#define PD_PAD_TRIGGER_OFF 200
/* Forward speed at full deflection: the run speed. */
#define PD_PAD_MOVE_MAX 50
/* View held this long returns to Pulse. */
#define PD_PAD_QUIT_HOLD_MS 2000
/* Aim defaults: degrees per second, curve x100. */
#define PD_PAD_AIM_SPEED 240
#define PD_PAD_AIM_CURVE 200
#define PD_PAD_CURVE_POINTS 33

typedef struct {
  int left_strafe; /* left stick x sidesteps */
  int aim_max;     /* mouse turn units at full push */
  /* Response 0..1000 at 1/32 steps of push. */
  uint16_t curve[PD_PAD_CURVE_POINTS];
} pd_pad_config_t;

/* One mouse unit turns 8/65536 turn per tic. */
static inline int pd_pad_aim_units(int deg_per_s) { return (deg_per_s * 65536 + 8 * 35 * 180) / (8 * 35 * 360); }

static inline void pd_pad_config_init(pd_pad_config_t *c, int left_strafe, int deg_per_s, int curve_x100) {
  c->left_strafe = left_strafe ? 1 : 0;
  c->aim_max = pd_pad_aim_units(deg_per_s);
  const double e = curve_x100 / 100.0;
  for (int i = 0; i < PD_PAD_CURVE_POINTS; i++)
    c->curve[i] = (uint16_t) (pow(i / (double) (PD_PAD_CURVE_POINTS - 1), e) * 1000.0 + 0.5);
}

typedef struct {
  uint32_t actions; /* PD_ACT_* actions held */
  int turn;         /* mouse x: positive turns right */
  int move;         /* mouse y: positive walks forward */
} pd_pad_out_t;

/* Deflection past the dead zone, scaled to -1000..1000. */
static inline int pd_pad_axis(int v, int dead) {
  const int a = v < 0 ? -v : v;
  if (a <= dead)
    return 0;
  int s = (a - dead) * 1000 / (32767 - dead);
  if (s > 1000)
    s = 1000;
  return v < 0 ? -s : s;
}

/* Right stick x to turn, through the response curve. */
static inline int pd_pad_aim(int v, const pd_pad_config_t *c) {
  const int k = pd_pad_axis(v, PD_PAD_AIM_DEAD);
  const int a = k < 0 ? -k : k;
  if (a == 0)
    return 0;
  const int pos = a * (PD_PAD_CURVE_POINTS - 1);
  const int i = pos / 1000, f = pos % 1000;
  const int r = i >= PD_PAD_CURVE_POINTS - 1 ? c->curve[PD_PAD_CURVE_POINTS - 1]
                                             : c->curve[i] + (c->curve[i + 1] - c->curve[i]) * f / 1000;
  const int t = (r * c->aim_max + 500) / 1000;
  return k < 0 ? -t : t;
}

/* Hysteresis: on past on_at, off below off_at. */
static inline int pd_pad_past(int v, int was, int on_at, int off_at) { return v >= on_at || (was && v > off_at); }

/* One frame of mapping; prev gives hysteresis. */
static inline void pd_pad_map(const pd_pad_state_t *s, int in_menu, uint32_t prev, const pd_pad_config_t *c,
                              pd_pad_out_t *o) {
  const uint32_t b = s->buttons;
  uint32_t a = 0;
  if (b & PD_BTN_UP)
    a |= PD_ACT_UP;
  if (b & PD_BTN_DOWN)
    a |= PD_ACT_DOWN;
  if (b & PD_BTN_LEFT)
    a |= PD_ACT_LEFT;
  if (b & PD_BTN_RIGHT)
    a |= PD_ACT_RIGHT;
  if (b & PD_BTN_MENU)
    a |= PD_ACT_ESCAPE;
  o->turn = 0;
  o->move = 0;
  if (in_menu) {
    if (b & PD_BTN_A)
      a |= PD_ACT_ENTER;
    if (b & PD_BTN_B)
      a |= PD_ACT_ESCAPE;
    if (b & PD_BTN_Y)
      a |= PD_ACT_YES;
    o->actions = a;
    return;
  }
  if (b & PD_BTN_A)
    a |= PD_ACT_USE;
  if (b & PD_BTN_LB)
    a |= PD_ACT_PREV_WEAPON;
  if (b & PD_BTN_RB)
    a |= PD_ACT_NEXT_WEAPON;
  if (pd_pad_past(s->rt, (prev & PD_ACT_FIRE) != 0, PD_PAD_TRIGGER_ON, PD_PAD_TRIGGER_OFF))
    a |= PD_ACT_FIRE;
  /* Left stick x: digital sidestep, running near full. */
  if (c->left_strafe) {
    const int x = s->lx;
    if (pd_pad_past(-x, (prev & PD_ACT_STRAFE_LEFT) != 0, PD_PAD_STRAFE_ON, PD_PAD_STRAFE_OFF))
      a |= PD_ACT_STRAFE_LEFT;
    else if (pd_pad_past(x, (prev & PD_ACT_STRAFE_RIGHT) != 0, PD_PAD_STRAFE_ON, PD_PAD_STRAFE_OFF))
      a |= PD_ACT_STRAFE_RIGHT;
    const int ax = x < 0 ? -x : x;
    if ((a & (PD_ACT_STRAFE_LEFT | PD_ACT_STRAFE_RIGHT)) &&
        pd_pad_past(ax, (prev & PD_ACT_RUN) != 0, PD_PAD_STRAFE_FAST_ON, PD_PAD_STRAFE_FAST_OFF))
      a |= PD_ACT_RUN;
  }
  o->turn = pd_pad_aim(s->rx, c);
  o->move = -pd_pad_axis(s->ly, PD_PAD_DEAD) * PD_PAD_MOVE_MAX / 1000;
  o->actions = a;
}

/* Y and X presses that change the picture. */
enum { PD_PIC_PRESET = 1, PD_PIC_VIEW = 2 };
static inline int pd_pad_picture_presses(uint32_t pressed, uint32_t held, int in_game) {
  /* Not while holding View or Share to quit. */
  if (!in_game || (held & (PD_BTN_VIEW | PD_BTN_SHARE)))
    return 0;
  return ((pressed & PD_BTN_Y) ? PD_PIC_PRESET : 0) | ((pressed & PD_BTN_X) ? PD_PIC_VIEW : 0);
}

/* True when the owner is touching the controller. */
static inline int pd_pad_active(const pd_pad_state_t *s) {
  return s->buttons != 0 || pd_pad_axis(s->lx, PD_PAD_DEAD) != 0 || pd_pad_axis(s->ly, PD_PAD_DEAD) != 0 ||
         pd_pad_axis(s->rx, PD_PAD_AIM_DEAD) != 0 || pd_pad_axis(s->ry, PD_PAD_DEAD) != 0 ||
         s->lt >= PD_PAD_TRIGGER_ON || s->rt >= PD_PAD_TRIGGER_ON;
}

/* View held for hold_ms: progress 0..1000, then fired. */
typedef struct {
  uint32_t since;
  int held;
  int fired;
} pd_pad_hold_t;

static inline int pd_pad_hold_update(pd_pad_hold_t *h, int down, uint32_t now, uint32_t hold_ms) {
  if (!down) {
    h->held = 0;
    return 0;
  }
  if (!h->held) {
    h->held = 1;
    h->since = now;
  }
  const uint32_t t = now - h->since;
  if (t >= hold_ms) {
    h->fired = 1;
    return 1000;
  }
  return (int) (t * 1000u / hold_ms);
}

/* Idle limit after input, or none_ms without controller. */
typedef struct {
  uint32_t start;
  uint32_t last_input;
  int ever_connected;
  int any_input;
} pd_pad_idle_t;

enum { PD_IDLE_OK = 0, PD_IDLE_NO_INPUT, PD_IDLE_NO_CONTROLLER };

static inline void pd_pad_idle_connected(pd_pad_idle_t *t, uint32_t now) {
  if (!t->ever_connected) {
    t->ever_connected = 1;
    t->last_input = now;
  }
}

static inline void pd_pad_idle_input(pd_pad_idle_t *t, uint32_t now) {
  t->last_input = now;
  t->any_input = 1;
}

static inline int pd_pad_idle_check(const pd_pad_idle_t *t, uint32_t now, uint32_t idle_ms, uint32_t none_ms) {
  if (t->ever_connected)
    return now - t->last_input >= idle_ms ? PD_IDLE_NO_INPUT : PD_IDLE_OK;
  return now - t->start >= none_ms ? PD_IDLE_NO_CONTROLLER : PD_IDLE_OK;
}

/* Elapsed-time timer: a running flag, no sentinel time. */
typedef struct {
  uint32_t since;
  int running;
} pd_timer_t;

static inline void pd_timer_start(pd_timer_t *t, uint32_t now) {
  t->since = now;
  t->running = 1;
}

static inline void pd_timer_stop(pd_timer_t *t) { t->running = 0; }

/* Wrap-safe: since is never later than now. */
static inline uint32_t pd_timer_elapsed(const pd_timer_t *t, uint32_t now) {
  return t->running ? now - t->since : 0;
}

/* Bluetooth not ready: limit per bad link state. */
typedef struct {
  pd_timer_t bad;
  int link;
} pd_bt_guard_t;

/* 1 once link stayed bad for limit_ms. */
static inline int pd_bt_guard_update(pd_bt_guard_t *g, int bad, int link, uint32_t now, uint32_t limit_ms) {
  if (!bad) {
    pd_timer_stop(&g->bad);
    return 0;
  }
  if (!g->bad.running || link != g->link)
    pd_timer_start(&g->bad, now);
  g->link = link;
  return pd_timer_elapsed(&g->bad, now) >= limit_ms;
}

/* Bluetooth starts delay_ms after the first frame. */
typedef struct {
  pd_timer_t since_frame;
  int started;
} pd_bt_delay_t;

static inline int pd_bt_delay_due(pd_bt_delay_t *d, int drew_frame, uint32_t now, uint32_t delay_ms) {
  if (d->started || !drew_frame)
    return 0;
  if (!d->since_frame.running)
    pd_timer_start(&d->since_frame, now);
  if (pd_timer_elapsed(&d->since_frame, now) < delay_ms)
    return 0;
  d->started = 1;
  return 1;
}

/* Engine side, pd_pad.c: needs the engine core. */
void pd_pad_init(void);
/* Before the game task starts. */
void pd_pad_set_config(const pd_pad_config_t *config);
/* Picture presses since the last call. */
void pd_pad_take_picture(int *preset_steps, int *view_steps);
/* From the game task, before each pd_pad_tick. */
void pd_pad_update(const pd_pad_state_t *state);
/* pd_tick plus level loop and title start. */
void pd_pad_tick(void);
/* Replaces DG_GetKey in i_input.c. */
int pd_pad_get_key(int *pressed, unsigned char *key);

/* Fills the engine's info tables from the flash copy. */
void pd_info_load(void);

typedef struct {
  uint32_t new_games;
  uint32_t exits_redirected;
  uint32_t actions;
} pd_pad_info_t;
void pd_pad_get_info(pd_pad_info_t *info);

/* The two maps in the game data. */
#define PD_PAD_MAP_FIRST 1
#define PD_PAD_MAP_SECOND 6
/* Next map after one in the data, 1-based. */
static inline int pd_pad_next_map(int finished) { return finished == PD_PAD_MAP_FIRST ? PD_PAD_MAP_SECOND : PD_PAD_MAP_FIRST; }

#ifdef __cplusplus
}
#endif

#endif
