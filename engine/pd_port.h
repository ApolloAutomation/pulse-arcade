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
/* Our engine backend, shared by the host and the panel. */
#ifndef PD_PORT_H
#define PD_PORT_H

#include <stddef.h>
#include <stdint.h>

#include "pd_menu.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Name the engine looks for; any other path fails. */
#define PD_IWAD_NAME "freedoom1.wad"

typedef struct {
  /* Milliseconds since start, and a sleep. */
  uint32_t (*ms)(void);
  void (*sleep_ms)(uint32_t ms);
  /* 320x200 palette indices plus 256 RGB triples. */
  void (*frame)(const uint8_t *pixels, const uint8_t *palette);
  /* Must not return. */
  void (*fatal)(const char *why, int code);
  /* Read-only IWAD bytes, never copied. */
  const uint8_t *wad;
  size_t wad_size;
} pd_platform_t;

typedef struct {
  int autoplay;   /* scripted attract run instead of demos */
  int zone_mb;    /* engine heap size */
  int low_detail; /* half horizontal resolution, faster */
  int gamma;      /* engine gamma level, 0 to 4 */
  int blocks;     /* screen size: 10 status bar, 11 none */
} pd_options_t;

enum { PD_STATE_INIT = 0, PD_STATE_TITLE, PD_STATE_DEMO, PD_STATE_LEVEL };

typedef struct {
  int state;
  uint32_t tics;
  uint32_t frames;
  int episode, map;
  int autoplay;
  int demo_playing;
  uint32_t keys_queued;
  uint32_t keys_dropped;
} pd_status_t;

void pd_set_platform(const pd_platform_t *platform);
void pd_default_options(pd_options_t *options);
/* Runs engine start-up, then one tick. */
void pd_start(const pd_options_t *options);
void pd_tick(void);
/* Safe from one other task. Returns 1 if queued. */
int pd_key_event(uint8_t code, int pressed);
void pd_get_status(pd_status_t *status);
/* Game task only: screen size and detail. */
void pd_set_view_size(int blocks, int low_detail);
/* Game task only: 1 for title, tally, finale or menu. */
int pd_full_page(void);
/* Game task only: last frame's menu boxes; returns kind. */
int pd_menu_box(pd_menu_box_t *box);
/* 1 if menu_t matches the mirrored layout. */
int pd_menu_layout_ok(void);
const char *pd_state_name(int state);

#ifdef __cplusplus
}
#endif

#endif
