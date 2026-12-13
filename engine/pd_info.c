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
/* Controller build: info tables' flash copy, loaded into PSRAM. */
#define states pd_rom_states
#define mobjinfo pd_rom_mobjinfo
#define sprnames pd_rom_sprnames
#include "info.c"
#undef states
#undef mobjinfo
#undef sprnames

#include <string.h>

#include "pd_pad.h"

extern state_t states[NUMSTATES];
extern mobjinfo_t mobjinfo[NUMMOBJTYPES];
extern char *sprnames[];

void pd_info_load(void) {
  memcpy(states, pd_rom_states, sizeof(pd_rom_states));
  memcpy(mobjinfo, pd_rom_mobjinfo, sizeof(pd_rom_mobjinfo));
  memcpy(sprnames, pd_rom_sprnames, sizeof(pd_rom_sprnames));
}
