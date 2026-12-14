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
/* Engine backend: DG_* calls, mapped IWAD, keys, libc redirects. */
#include "pd_port.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "doomgeneric.h"
#include "pd_keys.h"

#include "d_loop.h"
#include "d_player.h"
#include "doomstat.h"
#include "i_swap.h"
#include "i_video.h"
#include "m_argv.h"
#include "m_menu.h"
#include "r_main.h"
#include "v_video.h"
#include "w_file.h"

void D_DoomMain(void);

pixel_t *DG_ScreenBuffer = NULL;

static pd_platform_t s_plat;
static pd_options_t s_opts;
static pd_keyq_t s_keys;
static uint8_t s_palette[256 * 3];
static volatile uint32_t s_frames;
static volatile int s_started;

/* Replaces the dropped headerless dummy.c. */
boolean net_client_connected = false;
boolean drone = false;
void I_InitTimidityConfig(void) {}

void pd_set_platform(const pd_platform_t *platform) { s_plat = *platform; }

void pd_default_options(pd_options_t *o) {
  o->autoplay = 0;
  o->zone_mb = 4;
  o->low_detail = 1;
  o->gamma = 2;
  o->blocks = 10;
}

static void *buffer_alloc(size_t n) {
#ifdef PD_PSRAM_HEAP
  extern void *pd_malloc(size_t size);
  return pd_malloc(n);
#else
  return malloc(n);
#endif
}

static int is_iwad(const char *path) {
  if (path == NULL)
    return 0;
  const char *base = strrchr(path, '/');
  base = base ? base + 1 : path;
  return strcmp(base, PD_IWAD_NAME) == 0;
}

static int read_only(const char *mode) { return mode != NULL && mode[0] == 'r' && strchr(mode, '+') == NULL; }

FILE *pd_fopen(const char *path, const char *mode) {
  if (is_iwad(path) && read_only(mode) && s_plat.wad != NULL && s_plat.wad_size > 0)
    return fmemopen((void *) s_plat.wad, s_plat.wad_size, "rb");
  errno = ENOENT;
  return NULL;
}

int pd_mkdir(const char *path) {
  (void) path;
  errno = EROFS;
  return -1;
}

int pd_system(const char *command) {
  (void) command;
  return -1;
}

int pd_remove(const char *path) {
  (void) path;
  errno = EROFS;
  return -1;
}

void pd_exit(int code) {
  if (s_plat.fatal != NULL)
    s_plat.fatal(code == 0 ? "engine quit" : "engine error", code);
  abort();
}

/* Mapped IWAD file class; the core expects this name. */
static wad_file_t s_wad;
extern wad_file_class_t stdc_wad_file;

static wad_file_t *wad_open(char *path) {
  if (!is_iwad(path) || s_plat.wad == NULL)
    return NULL;
  s_wad.file_class = &stdc_wad_file;
  s_wad.mapped = (byte *) s_plat.wad;
  s_wad.length = (unsigned int) s_plat.wad_size;
  return &s_wad;
}

static void wad_close(wad_file_t *file) { (void) file; }

static size_t wad_read(wad_file_t *file, unsigned int offset, void *buffer, size_t len) {
  if (offset >= file->length)
    return 0;
  if (len > file->length - offset)
    len = file->length - offset;
  memcpy(buffer, file->mapped + offset, len);
  return len;
}

wad_file_class_t stdc_wad_file = {wad_open, wad_close, wad_read};

/* Scripted attract run: walk, turn, open doors, shoot. */
enum { AP_UP = 1, AP_LEFT = 2, AP_RIGHT = 4, AP_USE = 8, AP_FIRE = 16 };
static const uint8_t AP_CODES[] = {PD_KEY_UP, PD_KEY_LEFT, PD_KEY_RIGHT, PD_KEY_USE, PD_KEY_FIRE};
static unsigned s_ap_down;

static int s_ap_turn_until, s_ap_check_tic;
static fixed_t s_ap_x, s_ap_y;

static unsigned autoplay_mask(void) {
  const player_t *p = &players[consoleplayer];
  const int t = gametic;
  if (gamestate != GS_LEVEL || p->mo == NULL)
    return 0;
  if (p->playerstate == PST_DEAD)
    return (t % 35) < 2 ? AP_USE : 0;
  /* Stuck for a second: turn away from the wall. */
  if (t >= s_ap_check_tic) {
    const fixed_t dx = p->mo->x - s_ap_x, dy = p->mo->y - s_ap_y;
    if (abs(dx) + abs(dy) < 32 * FRACUNIT && t > s_ap_turn_until)
      s_ap_turn_until = t + 12 + (t / 35) % 24;
    s_ap_x = p->mo->x;
    s_ap_y = p->mo->y;
    s_ap_check_tic = t + 35;
  }
  unsigned m = AP_UP;
  if (t < s_ap_turn_until)
    m |= ((t / 105) % 2) ? AP_LEFT : AP_RIGHT;
  if (t % 35 < 2)
    m |= AP_USE;
  if (t % 50 < 6)
    m |= AP_FIRE;
  return m;
}

static int autoplay_event(int *pressed, unsigned char *key) {
  const unsigned want = autoplay_mask();
  const unsigned diff = want ^ s_ap_down;
  for (unsigned i = 0; i < sizeof(AP_CODES); i++) {
    const unsigned bit = 1u << i;
    if (diff & bit) {
      s_ap_down ^= bit;
      *pressed = (want & bit) != 0;
      *key = AP_CODES[i];
      return 1;
    }
  }
  return 0;
}

void DG_Init(void) {
  usegamma = s_opts.gamma;
  detailLevel = s_opts.low_detail ? 1 : 0;
  screenblocks = s_opts.blocks == 11 ? 11 : 10;
}

/* The menu's slider copy, from m_menu.c. */
extern int screenSize;

void pd_set_view_size(int blocks, int low_detail) {
  blocks = blocks == 11 ? 11 : 10;
  low_detail = low_detail ? 1 : 0;
  if (blocks == screenblocks && low_detail == detailLevel)
    return;
  screenblocks = blocks;
  screenSize = blocks - 3;
  detailLevel = low_detail;
  R_SetViewSize(screenblocks, detailLevel);
}

/* Menu state from m_menu.c; menu_s is its menu_t. */
struct menu_s;
extern struct menu_s *currentMenu;
extern short itemOn;
extern int messageToPrint;
extern boolean messageNeedsInput;
extern boolean inhelpscreens;
extern void (*messageRoutine)(int response);
void M_QuitResponse(int key);
void M_EndGameResponse(int key);
void M_VerifyNightmare(int key);

/* Head of m_menu.c's menu_t, mirrored. */
typedef struct {
  short numitems;
  struct menu_s *prevMenu;
  void *menuitems;
  void (*routine)(void);
  short x;
  short y;
  short lastOn;
} pd_menu_head_t;
extern struct menu_s MainDef, OptionsDef;

/* Checked once against MainDef's known values. */
static int s_layout = -1;

int pd_menu_layout_ok(void) {
  if (s_layout < 0) {
    const pd_menu_head_t *main_def = (const pd_menu_head_t *) (const void *) &MainDef;
    const pd_menu_head_t *opt_def = (const pd_menu_head_t *) (const void *) &OptionsDef;
    s_layout = main_def->x == 97 && main_def->y == 64 && main_def->prevMenu == NULL &&
               main_def->numitems >= 1 && main_def->numitems <= 32 && opt_def->prevMenu == &MainDef &&
               opt_def->x == 60 && opt_def->y == 37;
  }
  return s_layout;
}

static int menu_origin(void) {
  if (currentMenu == NULL || !pd_menu_layout_ok())
    return PD_MENU_NO_ORIGIN;
  return ((const pd_menu_head_t *) (const void *) currentMenu)->y;
}

static pd_menu_collect_t s_collect;
static int s_collect_ready;
static pd_menu_box_t s_menu;

/* m_menu.c is built with V_DrawPatchDirect renamed to this. */
void pd_menu_patch(int x, int y, patch_t *patch) {
  pd_rect_t r;
  r.x0 = x - SHORT(patch->leftoffset);
  r.y0 = y - SHORT(patch->topoffset);
  r.x1 = r.x0 + SHORT(patch->width);
  r.y1 = r.y0 + SHORT(patch->height);
  r.x0 = r.x0 < 0 ? 0 : r.x0;
  r.y0 = r.y0 < 0 ? 0 : r.y0;
  r.x1 = r.x1 > SCREENWIDTH ? SCREENWIDTH : r.x1;
  r.y1 = r.y1 > SCREENHEIGHT ? SCREENHEIGHT : r.y1;
  if (!s_collect_ready) {
    pd_menu_reset(&s_collect);
    s_collect_ready = 1;
  }
  pd_menu_add(&s_collect, &r, y, menu_origin());
  V_DrawPatchDirect(x, y, patch);
}

static int menu_ask(void) {
  if (!messageNeedsInput)
    return PD_ASK_ANY_KEY;
  if (messageRoutine == M_QuitResponse)
    return PD_ASK_QUIT;
  if (messageRoutine == M_EndGameResponse)
    return PD_ASK_END_GAME;
  if (messageRoutine == M_VerifyNightmare)
    return PD_ASK_NIGHTMARE;
  return PD_ASK_YES_NO;
}

/* Turns this frame's patches into the menu's boxes. */
static void menu_finish(void) {
  pd_menu_box_t m;
  memset(&m, 0, sizeof(m));
  if (s_collect_ready && s_collect.patches > 0 && menuactive) {
    if (messageToPrint) {
      pd_menu_block(&s_collect, PD_MENU_MESSAGE, menu_ask(), &m);
    } else if (inhelpscreens || currentMenu == NULL) {
      pd_menu_block(&s_collect, PD_MENU_PAGE, PD_ASK_NONE, &m);
    } else {
      const int rows = pd_menu_layout_ok() ? ((const pd_menu_head_t *) (const void *) currentMenu)->numitems : 0;
      pd_menu_list(&s_collect, menu_origin(), rows, itemOn, &m);
    }
  }
  s_menu = m;
  s_collect_ready = 0;
}

int pd_menu_box(pd_menu_box_t *box) {
  *box = s_menu;
  return s_menu.kind;
}

void DG_DrawFrame(void) {
  static int have_palette;
  if (palette_changed || !have_palette) {
    for (int i = 0; i < 256; i++) {
      s_palette[i * 3 + 0] = (uint8_t) colors[i].r;
      s_palette[i * 3 + 1] = (uint8_t) colors[i].g;
      s_palette[i * 3 + 2] = (uint8_t) colors[i].b;
    }
    palette_changed = false;
    have_palette = 1;
  }
  menu_finish();
  s_frames++;
  if (s_plat.frame != NULL)
    s_plat.frame((const uint8_t *) DG_ScreenBuffer, s_palette);
}

void DG_SleepMs(uint32_t ms) { s_plat.sleep_ms(ms); }

uint32_t DG_GetTicksMs(void) { return s_plat.ms(); }

int DG_GetKey(int *pressed, unsigned char *key) {
  if (s_opts.autoplay && autoplay_event(pressed, key))
    return 1;
  uint8_t k;
  if (pd_keyq_pop(&s_keys, &k, pressed)) {
    *key = k;
    return 1;
  }
  return 0;
}

void DG_SetWindowTitle(const char *title) { (void) title; }

void pd_start(const pd_options_t *options) {
  static char zone[8];
  static char *args[20];
  int n = 0;
  s_opts = *options;
  snprintf(zone, sizeof(zone), "%d", s_opts.zone_mb);
  args[n++] = "pulse-arcade";
  args[n++] = "-iwad";
  args[n++] = PD_IWAD_NAME;
  args[n++] = "-mb";
  args[n++] = zone;
  /* Demo rules; the trimmed IWAD reads as shareware. */
  args[n++] = "-gameversion";
  args[n++] = "ultimate";
  args[n++] = "-nogui";
  if (s_opts.autoplay) {
    args[n++] = "-warp";
    args[n++] = "1";
    args[n++] = "1";
    args[n++] = "-skill";
    args[n++] = "1";
  }
  args[n] = NULL;
  myargc = n;
  myargv = args;
  M_FindResponseFile();
  DG_ScreenBuffer = (pixel_t *) buffer_alloc((size_t) DOOMGENERIC_RESX * DOOMGENERIC_RESY * sizeof(pixel_t));
  if (DG_ScreenBuffer == NULL)
    pd_exit(-1);
  DG_Init();
  s_started = 1;
  D_DoomMain();
}

void pd_tick(void) { doomgeneric_Tick(); }

int pd_key_event(uint8_t code, int pressed) { return pd_keyq_push(&s_keys, code, pressed); }

void pd_get_status(pd_status_t *st) {
  memset(st, 0, sizeof(*st));
  st->tics = (uint32_t) gametic;
  st->frames = s_frames;
  st->episode = gameepisode;
  st->map = gamemap;
  st->autoplay = s_opts.autoplay;
  st->demo_playing = demoplayback ? 1 : 0;
  st->keys_queued = pd_keyq_size(&s_keys);
  st->keys_dropped = __atomic_load_n(&s_keys.dropped, __ATOMIC_RELAXED);
  if (!s_started || s_frames == 0)
    st->state = PD_STATE_INIT;
  else if (gamestate == GS_DEMOSCREEN)
    st->state = PD_STATE_TITLE;
  else if (gamestate == GS_LEVEL && (demoplayback || s_opts.autoplay))
    st->state = PD_STATE_DEMO;
  else
    st->state = PD_STATE_LEVEL;
}

int pd_full_page(void) { return gamestate != GS_LEVEL || menuactive ? 1 : 0; }

const char *pd_state_name(int state) {
  switch (state) {
    case PD_STATE_TITLE:
      return "title";
    case PD_STATE_DEMO:
      return "demo";
    case PD_STATE_LEVEL:
      return "level";
    default:
      return "init";
  }
}
