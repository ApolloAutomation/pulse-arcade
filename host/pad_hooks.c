/*
 * Pulse Arcade
 * Copyright (C) 2026 Apollo Automation
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
/* Host-only probes into engine state for the scripted controller run. */
#include <string.h>

#include "d_player.h"
#include "info.h"
#include "doomstat.h"
#include "g_game.h"

typedef struct {
  int gamestate, menu, demo, episode, map, health, weapon, kills, attacking;
  int x, y, angle;
  int ammo;
} host_player_t;

/* As on the panel: the tables start zeroed. */
void host_zero_info(void) {
  memset(states, 0, sizeof(states));
  memset(mobjinfo, 0, sizeof(mobjinfo));
  memset(sprnames, 0, sizeof(char *) * NUMSPRITES);
}

void host_exit_level(void) {
  if (gamestate == GS_LEVEL && !demoplayback)
    G_ExitLevel();
}

void host_player(host_player_t *o) {
  const player_t *p = &players[consoleplayer];
  o->gamestate = (int) gamestate;
  o->menu = menuactive ? 1 : 0;
  o->demo = demoplayback ? 1 : 0;
  o->episode = gameepisode;
  o->map = gamemap;
  o->health = p->health;
  o->weapon = (int) p->readyweapon;
  o->kills = p->killcount;
  o->attacking = p->attackdown ? 1 : 0;
  o->x = p->mo ? p->mo->x >> 16 : 0;
  o->y = p->mo ? p->mo->y >> 16 : 0;
  o->angle = p->mo ? (int) (p->mo->angle >> 24) : 0;
  o->ammo = p->readyweapon < NUMWEAPONS && weaponinfo[p->readyweapon].ammo < NUMAMMO
                ? p->ammo[weaponinfo[p->readyweapon].ammo]
                : -1;
}
