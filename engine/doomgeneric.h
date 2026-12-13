/*
 * Pulse Arcade
 * Copyright (C) 2026 Apollo Automation
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Interface follows ozkl/doomgeneric doomgeneric.h (GPL-2.0-or-later).
 *
 * This program is free software: you can redistribute it and/or modify it
 * under the terms of the GNU General Public License as published by the Free
 * Software Foundation, either version 3 of the License, or (at your option)
 * any later version. See the LICENSE file at the top of this project.
 */
/* Platform interface names the engine core expects. */
#ifndef DOOM_GENERIC
#define DOOM_GENERIC

#include <stdint.h>
#include <stdlib.h>

#ifndef DOOMGENERIC_RESX
#define DOOMGENERIC_RESX 320
#endif

#ifndef DOOMGENERIC_RESY
#define DOOMGENERIC_RESY 200
#endif

#ifdef CMAP256
typedef uint8_t pixel_t;
#else
typedef uint32_t pixel_t;
#endif

#ifdef __cplusplus
extern "C" {
#endif

extern pixel_t *DG_ScreenBuffer;

/* Defined by the core, in d_main.c. */
void doomgeneric_Tick(void);

/* Defined by this project, in pd_port.c. */
void DG_Init(void);
void DG_DrawFrame(void);
void DG_SleepMs(uint32_t ms);
uint32_t DG_GetTicksMs(void);
int DG_GetKey(int *pressed, unsigned char *key);
void DG_SetWindowTitle(const char *title);

#ifdef __cplusplus
}
#endif

#endif
