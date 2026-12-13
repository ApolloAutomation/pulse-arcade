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
#include "pd_idf.h"

#include <esp_heap_caps.h>

extern const uint8_t pd_wad_start[] asm("_binary_pulse_e1m1_e1m6_wad_start");
extern const uint8_t pd_wad_end[] asm("_binary_pulse_e1m1_e1m6_wad_end");

const uint8_t *pd_idf_wad(size_t *size) {
  *size = (size_t) (pd_wad_end - pd_wad_start);
  return pd_wad_start;
}

/* Engine heap stays out of internal RAM. */
#define PD_CAPS (MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)

void *pd_malloc(size_t size) { return heap_caps_malloc(size, PD_CAPS); }

void *pd_calloc(size_t count, size_t size) { return heap_caps_calloc(count, size, PD_CAPS); }

void *pd_realloc(void *ptr, size_t size) { return heap_caps_realloc(ptr, size, PD_CAPS); }

void pd_free(void *ptr) { heap_caps_free(ptr); }
