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
// Picture settings shared by the game glue and HTTP.
#pragma once

#include "esphome/core/defines.h"

#ifdef USE_ARCADE_DOOM

#include <cstddef>
#include <cstdint>

namespace arcade {

struct PictureSetup {
  int out_w, out_h;
  int bcm_t;           // driver's lsbMsbTransitionBit
  int dma_width;       // driver's DMA row width
  int latch_blanking;  // driver's latch blanking
  uint8_t brightness;  // brightness the panel runs at
  int preset;  // index into PRESETS
  int view;    // index into View
};

// Before the game task starts.
bool picture_setup(const PictureSetup &s);
// Engine screen size for the current view.
int picture_blocks();

// Game task only. Returns true after a change: rewrite everything.
bool picture_render(const uint8_t *src, const uint8_t *pal, uint8_t *frame);
void picture_clear_borders(uint8_t *frame, int w, int h);
void picture_cycle(int preset_steps, int view_steps, uint32_t now_ms);
// Name shown briefly after a change, or null.
const char *picture_banner(uint32_t now_ms);

// Called from the HTTP task.
int picture_route(const char *query, char *out, size_t cap);
int picture_json(char *buf, size_t cap);
// Copies the next frame before the tone stage into dst.
bool picture_raw_frame(uint8_t *dst, size_t size, uint32_t wait_ms);
// Panel code to sRGB of its emitted light.
bool picture_emitted_table(uint8_t *enc);

}  // namespace arcade

#endif
