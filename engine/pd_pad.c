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
/* Controller build, engine side: keys, turning, level loop, new game. */
#include "pd_pad.h"

#include <string.h>

#include "doomgeneric.h"
#include "pd_keys.h"
#include "pd_port.h"

#include "d_event.h"
#include "d_main.h"
#include "doomstat.h"
#include "g_game.h"
#include "m_controls.h"

extern boolean advancedemo;

/* Free key codes bound to weapon cycling. */
#define PD_PAD_KEY_PREV '['
#define PD_PAD_KEY_NEXT ']'

static const uint8_t ACTION_KEYS[PD_ACT_COUNT] = {
    PD_KEY_FIRE,         PD_KEY_USE,       PD_KEY_ENTER,      PD_KEY_ESCAPE,
    PD_PAD_KEY_PREV,     PD_PAD_KEY_NEXT,  PD_KEY_STRAFE_LEFT, PD_KEY_STRAFE_RIGHT,
    PD_KEY_UP,           PD_KEY_DOWN,      PD_KEY_LEFT,       PD_KEY_RIGHT,
    'y',                 PD_KEY_RSHIFT,
};

static pd_pad_state_t s_state;
static pd_pad_out_t s_out;
static uint32_t s_want;   /* actions the controller holds */
static uint32_t s_down;   /* actions the engine has seen down */
static uint32_t s_prev_buttons;
static uint32_t s_latched; /* buttons ignored until released */
static int s_trig_down;    /* a trigger past the fire threshold */
static int s_trig_latched; /* triggers ignored until released */
static int s_start_wanted; /* title press waiting to start */
static pd_pad_info_t s_info;
static pd_pad_config_t s_cfg;
static int s_have_cfg;
static int s_pic_preset, s_pic_view;

void pd_pad_set_config(const pd_pad_config_t *config) {
  s_cfg = *config;
  s_have_cfg = 1;
}

void pd_pad_take_picture(int *preset_steps, int *view_steps) {
  *preset_steps = s_pic_preset;
  *view_steps = s_pic_view;
  s_pic_preset = s_pic_view = 0;
}

void pd_pad_init(void) {
  if (!s_have_cfg) {
    pd_pad_config_init(&s_cfg, 1, PD_PAD_AIM_SPEED, PD_PAD_AIM_CURVE);
    s_have_cfg = 1;
  }
  key_prevweapon = PD_PAD_KEY_PREV;
  key_nextweapon = PD_PAD_KEY_NEXT;
}

static int attract_running(void) { return gamestate == GS_DEMOSCREEN || demoplayback; }

void pd_pad_update(const pd_pad_state_t *state) {
  s_state = *state;
  const uint32_t pressed = s_state.buttons & ~s_prev_buttons;
  s_prev_buttons = s_state.buttons;
  s_latched &= s_state.buttons;
  const int trig_hi = s_state.rt >= PD_PAD_TRIGGER_ON || s_state.lt >= PD_PAD_TRIGGER_ON;
  const int trig_on = trig_hi || (s_trig_down && (s_state.rt > PD_PAD_TRIGGER_OFF || s_state.lt > PD_PAD_TRIGGER_OFF));
  const int trig_pressed = trig_on && !s_trig_down;
  s_trig_down = trig_on;
  if (!trig_on)
    s_trig_latched = 0;
  if (attract_running()) {
    /* Any button or trigger starts the first map, skill 3. */
    if ((pressed != 0 || trig_pressed) && !menuactive && !s_start_wanted) {
      s_start_wanted = 1;
      s_info.new_games++;
      s_latched = s_state.buttons;
      s_trig_latched = trig_on;
    }
    /* A demo advance clears gameaction; ask again after it. */
    if (s_start_wanted && !advancedemo && gameaction != ga_newgame)
      G_DeferedInitNew(sk_medium, 1, PD_PAD_MAP_FIRST);
    s_want = 0;
    s_out.turn = s_out.move = 0;
    return;
  }
  s_start_wanted = 0;
  pd_pad_state_t live = s_state;
  live.buttons &= ~s_latched;
  if (s_trig_latched)
    live.rt = live.lt = 0;
  const int in_game = gamestate == GS_LEVEL && !menuactive && !demoplayback;
  const int pic = pd_pad_picture_presses(pressed & ~s_latched, s_state.buttons, in_game);
  s_pic_preset += (pic & PD_PIC_PRESET) != 0;
  s_pic_view += (pic & PD_PIC_VIEW) != 0;
  pd_pad_map(&live, menuactive, s_want, &s_cfg, &s_out);
  s_want = s_out.actions;
  s_info.actions = s_want;
}

int pd_pad_get_key(int *pressed, unsigned char *key) {
  const uint32_t diff = s_want ^ s_down;
  if (diff != 0) {
    for (int i = 0; i < PD_ACT_COUNT; i++) {
      const uint32_t bit = 1u << i;
      if (diff & bit) {
        s_down ^= bit;
        *pressed = (s_want & bit) != 0;
        *key = bit == PD_ACT_YES ? (unsigned char) key_menu_confirm : ACTION_KEYS[i];
        return 1;
      }
    }
  }
  if (DG_GetKey(pressed, key))
    return 1;
  /* End of this tic's events: one mouse event. */
  if (gamestate == GS_LEVEL && !menuactive && !demoplayback && (s_out.turn != 0 || s_out.move != 0)) {
    event_t ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = ev_mouse;
    ev.data2 = s_out.turn;
    ev.data3 = s_out.move;
    D_PostEvent(&ev);
  }
  return 0;
}

void pd_pad_tick(void) {
  pd_tick();
  /* Either map's exit leads to the other. */
  if (gamestate == GS_INTERMISSION && wminfo.epsd == 0) {
    const int next = pd_pad_next_map(wminfo.last + 1) - 1;
    if (wminfo.next != next) {
      wminfo.next = next;
      s_info.exits_redirected++;
    }
  }
}

void pd_pad_get_info(pd_pad_info_t *info) { *info = s_info; }
