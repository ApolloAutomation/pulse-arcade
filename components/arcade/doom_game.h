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
// The game build: engine task, frame output, guards.
#pragma once

#include "esphome/core/defines.h"

#ifdef USE_ARCADE_DOOM

#include <cstddef>
#include <cstdint>

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include "esphome/components/hub75/hub75_component.h"

namespace arcade {

struct DoomConfig {
  bool autoplay{false};
  int zone_mb{4};
  int picture{-1};  // preset index, -1 default
  int view{-1};     // View, -1 default
  int bcm_t{0};     // driver's lsbMsbTransitionBit
  int dma_width{0};
  int latch_blanking{1};
  uint8_t brightness{0};
};

// Shared with the probe: frame buffer and its lock.
struct DoomView {
  esphome::hub75::HUB75Display *display;
  uint8_t *frame;
  int width;
  int height;
  SemaphoreHandle_t lock;
};

// Game task stack, in PSRAM.
constexpr uint32_t DOOM_STACK_BYTES = 48 * 1024;
// Engine start-up must finish within this.
constexpr uint32_t DOOM_INIT_LIMIT_MS = 20000;
// A running game must beat this often.
constexpr uint32_t DOOM_STALL_LIMIT_MS = 10000;
// Game feeds the RTC watchdog only while the loop beats.
constexpr uint32_t DOOM_LOOP_FRESH_MS = 5000;

bool doom_start(const DoomView &view, const DoomConfig &cfg);
bool doom_started();
// True once the panel got its first frame.
bool doom_drew_frame();
void doom_main_beat();
// True while start-up runs; then only the game feeds.
bool doom_main_feeds_rwdt();
// Non-null when the game failed or stalled.
const char *doom_failure();
bool doom_key(uint8_t code, int pressed);
int doom_state_json(char *buf, size_t cap);

}  // namespace arcade

#endif
