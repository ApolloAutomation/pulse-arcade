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
#include "doom_game.h"

#ifdef USE_ARCADE_DOOM

#include <atomic>
#include <cinttypes>
#include <cstdio>

#include <esp_heap_caps.h>
#include <esp_system.h>
#include <esp_task_wdt.h>
#include <esp_timer.h>
#include <freertos/task.h>

#include "esphome/core/log.h"

#include "blackbox.h"
#include "boot_guard.h"
#include "doom_picture.h"
#include "pd_idf.h"
#include "pd_port.h"

namespace arcade {

static const char *const TAG = "arcade.doom";
// Same core and priority as ESPHome's loop.
static constexpr BaseType_t GAME_CORE = 1;
static constexpr UBaseType_t GAME_PRIORITY = 1;
static constexpr uint32_t FATAL_GRACE_MS = 2000;

static DoomView s_view;
static DoomConfig s_cfg;
static StaticTask_t s_tcb;
static StackType_t *s_stack = nullptr;
static TaskHandle_t s_task = nullptr;

static std::atomic<bool> s_started{false};
static std::atomic<bool> s_engine_ready{false};
static std::atomic<uint32_t> s_start_ms{0};
static std::atomic<uint32_t> s_main_beat_ms{0};
static std::atomic<uint32_t> s_game_beat_ms{0};
static std::atomic<uint32_t> s_ticks{0};
static std::atomic<uint32_t> s_fps_x10{0};
static std::atomic<uint32_t> s_frames_drawn{0};
static std::atomic<uint32_t> s_frames_skipped{0};
static std::atomic<const char *> s_fatal{nullptr};
static std::atomic<int> s_fatal_code{0};
static uint32_t s_fps_window_ms = 0;
static uint32_t s_fps_window_frames = 0;

static uint32_t now_ms() { return static_cast<uint32_t>(esp_timer_get_time() / 1000); }

// Signed: the other task may stamp a later time.
static int32_t age_ms(uint32_t now, uint32_t stamp) { return static_cast<int32_t>(now - stamp); }

static void plat_sleep(uint32_t ms) { vTaskDelay(ms >= portTICK_PERIOD_MS ? pdMS_TO_TICKS(ms) : 1); }

static void plat_frame(const uint8_t *pixels, const uint8_t *palette) {
  // Skip a frame rather than wait on an HTTP copy.
  if (xSemaphoreTake(s_view.lock, pdMS_TO_TICKS(20)) != pdTRUE) {
    s_frames_skipped++;
    return;
  }
  picture_render(pixels, palette, s_view.frame);
  picture_clear_borders(s_view.frame, s_view.width, s_view.height);
  s_view.display->draw_pixels_at(0, 0, s_view.width, s_view.height, s_view.frame, esphome::display::COLOR_ORDER_RGB,
                                 esphome::display::COLOR_BITNESS_888, false, 0, 0, 0);
  xSemaphoreGive(s_view.lock);
  if (s_frames_drawn++ == 0)
    bb_mark(BB_FIRST_FRAME);
  const uint32_t now = now_ms();
  s_fps_window_frames++;
  if (now - s_fps_window_ms >= 1000) {
    s_fps_x10 = s_fps_window_frames * 10000 / (now - s_fps_window_ms);
    s_fps_window_ms = now;
    s_fps_window_frames = 0;
  }
}

// Never writes flash, so a PSRAM stack is safe.
[[noreturn]] static void plat_fatal(const char *why, int code) {
  bb_error(code);
  bb_reason(BB_R_GAME_FATAL, why);
  s_fatal_code = code;
  s_fatal = why;
  const uint32_t t0 = now_ms();
  // The loop restarts into Pulse; this is the backstop.
  while (now_ms() - t0 < FATAL_GRACE_MS)
    vTaskDelay(pdMS_TO_TICKS(50));
  bb_reason(BB_R_GAME_FATAL_BACKSTOP, why);
  esp_restart();
}

// Feeds both watchdogs only while the loop also runs.
static void game_beat() {
  const uint32_t now = now_ms();
  s_game_beat_ms = now;
  if (age_ms(now, s_main_beat_ms.load()) < static_cast<int32_t>(DOOM_LOOP_FRESH_MS))
    feed_guards();
}

static void game_task(void *) {
  pd_options_t opts;
  pd_default_options(&opts);
  opts.autoplay = s_cfg.autoplay ? 1 : 0;
  opts.zone_mb = s_cfg.zone_mb;
  opts.blocks = picture_blocks();
  pd_start(&opts);
  s_engine_ready = true;
  bb_mark(BB_ENGINE_READY);
  if (esp_task_wdt_add(nullptr) != ESP_OK)
    plat_fatal("task watchdog refused the game", -2);
  for (;;) {
    pd_tick();
    game_beat();
    s_ticks++;
    // Lets IDLE1 run, which the task watchdog checks.
    vTaskDelay(1);
  }
}

bool doom_start(const DoomView &view, const DoomConfig &cfg) {
  const uint32_t now = now_ms();
  if (s_started)
    return true;
  s_view = view;
  s_cfg = cfg;
  s_stack = static_cast<StackType_t *>(heap_caps_malloc(DOOM_STACK_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (s_stack == nullptr || view.lock == nullptr || view.frame == nullptr ||
      !picture_setup(PictureSetup{view.width, view.height, cfg.bcm_t, cfg.dma_width, cfg.latch_blanking,
                                  cfg.brightness, cfg.picture, cfg.view})) {
    ESP_LOGE(TAG, "Game set-up failed");
    return false;
  }
  size_t wad_size = 0;
  pd_platform_t plat{};
  plat.ms = now_ms;
  plat.sleep_ms = plat_sleep;
  plat.frame = plat_frame;
  plat.fatal = plat_fatal;
  plat.wad = pd_idf_wad(&wad_size);
  plat.wad_size = wad_size;
  pd_set_platform(&plat);
  ESP_LOGI(TAG, "Starting in %dx%d, zone %d MB, %s, WAD %u bytes", view.width, view.height, cfg.zone_mb,
           cfg.autoplay ? "autoplay" : "demos", (unsigned) wad_size);
  s_start_ms = now;
  s_main_beat_ms = now;
  s_game_beat_ms = now;
  s_fps_window_ms = now;
  s_task = xTaskCreateStaticPinnedToCore(game_task, "game", DOOM_STACK_BYTES, nullptr, GAME_PRIORITY, s_stack,
                                         &s_tcb, GAME_CORE);
  if (s_task == nullptr)
    return false;
  bb_mark(BB_GAME_TASK);
  s_started = true;
  return true;
}

bool doom_started() { return s_started; }

bool doom_drew_frame() { return s_frames_drawn.load() != 0; }

void doom_main_beat() { s_main_beat_ms = now_ms(); }

bool doom_main_feeds_rwdt() {
  const uint32_t now = now_ms();
  if (!s_started)
    return true;
  return s_frames_drawn.load() == 0 && now - s_start_ms.load() < DOOM_INIT_LIMIT_MS;
}

const char *doom_failure() {
  const uint32_t now = now_ms();
  if (!s_started)
    return nullptr;
  if (const char *why = s_fatal.load())
    return why;
  if (s_ticks.load() == 0)
    return now - s_start_ms.load() > DOOM_INIT_LIMIT_MS ? "game start-up too slow" : nullptr;
  return age_ms(now, s_game_beat_ms.load()) > static_cast<int32_t>(DOOM_STALL_LIMIT_MS) ? "game stalled" : nullptr;
}

bool doom_key(uint8_t code, int pressed) { return s_engine_ready && pd_key_event(code, pressed) == 1; }

int doom_state_json(char *buf, size_t cap) {
  pd_status_t st;
  pd_get_status(&st);
  const uint32_t fps10 = s_fps_x10;
  const unsigned stack_free = s_task != nullptr ? (unsigned) uxTaskGetStackHighWaterMark(s_task) : 0;
  return snprintf(buf, cap,
                  "{\"engine\":\"doom\",\"started\":%s,\"state\":\"%s\",\"tics\":%" PRIu32 ",\"ticks\":%" PRIu32
                  ",\"frames\":%" PRIu32 ",\"frames_skipped\":%" PRIu32 ",\"fps\":%" PRIu32 ".%" PRIu32
                  ",\"map\":\"E%dM%d\",\"demo\":%s,\"autoplay\":%s,\"zone_mb\":%d,\"stack_free\":%u,"
                  "\"keys_queued\":%" PRIu32 ",\"keys_dropped\":%" PRIu32 ",\"fatal\":\"%s\",\"fatal_code\":%d}",
                  s_started ? "true" : "false", pd_state_name(st.state), st.tics, s_ticks.load(),
                  s_frames_drawn.load(), s_frames_skipped.load(), fps10 / 10, fps10 % 10, st.episode, st.map,
                  st.demo_playing ? "true" : "false", st.autoplay ? "true" : "false", s_cfg.zone_mb, stack_free,
                  st.keys_queued, st.keys_dropped, s_fatal.load() ? s_fatal.load() : "", s_fatal_code.load());
}

}  // namespace arcade

#endif
