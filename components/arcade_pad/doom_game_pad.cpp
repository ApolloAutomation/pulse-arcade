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
// Controller build's game task, guards and frame path.
#include "esphome/components/arcade/doom_game.h"

#if defined(USE_ARCADE_DOOM) && defined(USE_ARCADE_PAD)

#include <atomic>
#include <cinttypes>
#include <cstdio>
#include <cstring>
#include <new>

#include <esp_heap_caps.h>
#include <esp_system.h>
#include <esp_task_wdt.h>
#include <esp_timer.h>
#include <freertos/task.h>

#include "esphome/components/arcade/blackbox.h"
#include "esphome/components/arcade/boot_guard.h"
#include "esphome/components/arcade/doom_picture.h"
#include "esphome/core/log.h"

#include "arcade_pad.h"
#include "pad_ble.h"
#include "pad_blit.h"
#include "pad_overlay.h"
#include "pd_idf.h"
#include "pd_pad.h"
#include "pd_port.h"

namespace arcade {

static const char *const TAG = "arcade.doom";
static constexpr BaseType_t GAME_CORE = 1;
static constexpr UBaseType_t GAME_PRIORITY = 1;
static constexpr uint32_t FATAL_GRACE_MS = 2000;

static DoomView s_view;
static DoomConfig s_cfg;
static uint8_t *s_prev = nullptr;
static PanelWriter s_writer;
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
static std::atomic<uint32_t> s_px_per_frame{0};
static std::atomic<uint32_t> s_frame_us{0};
static std::atomic<const char *> s_fatal{nullptr};
static std::atomic<int> s_fatal_code{0};
static uint32_t s_fps_window_ms = 0;
static uint32_t s_fps_window_frames = 0;
static uint64_t s_window_px = 0;
static uint64_t s_window_us = 0;

static uint32_t now_ms() { return static_cast<uint32_t>(esp_timer_get_time() / 1000); }

static int32_t age_ms(uint32_t now, uint32_t stamp) { return static_cast<int32_t>(now - stamp); }

static void plat_sleep(uint32_t ms) { vTaskDelay(ms >= portTICK_PERIOD_MS ? pdMS_TO_TICKS(ms) : 1); }

static void draw_run(int x, int y, int w) {
  s_view.display->draw_pixels_at(x, y, w, 1, s_view.frame + (static_cast<size_t>(y) * s_view.width + x) * 3,
                                 esphome::display::COLOR_ORDER_RGB, esphome::display::COLOR_BITNESS_888, false, 0,
                                 0, 0);
}

static void plat_frame(const uint8_t *pixels, const uint8_t *palette) {
  if (xSemaphoreTake(s_view.lock, pdMS_TO_TICKS(20)) != pdTRUE) {
    s_frames_skipped++;
    return;
  }
  const int64_t t0 = esp_timer_get_time();
  if (picture_render(pixels, palette, s_view.frame))
    s_writer.repaint();
  // Black outside the picture; old prompts cleared.
  picture_clear_borders(s_view.frame, s_view.width, s_view.height);
  PadStatus st;
  pad_status(&st);
  const uint32_t now = now_ms();
  pd_menu_box_t menu;
  const int ask = pd_menu_box(&menu) == PD_MENU_MESSAGE ? menu.ask : PD_ASK_NONE;
  draw_prompt(s_view.frame, s_view.width, s_view.height,
              game_prompt(ask, st.link, st.ever_connected, now - st.connected_at_ms, pad_hold_progress(),
                          picture_banner(now)));
  auto emit = [](int x, int y, int w) { draw_run(x, y, w); };
  const uint32_t px = static_cast<uint32_t>(s_writer.write(s_view.frame, s_prev, s_view.width, s_view.height, emit));
  xSemaphoreGive(s_view.lock);
  if (s_frames_drawn++ == 0)
    bb_mark(BB_FIRST_FRAME);
  s_window_px += px;
  s_window_us += static_cast<uint64_t>(esp_timer_get_time() - t0);
  s_fps_window_frames++;
  if (now - s_fps_window_ms >= 1000) {
    s_fps_x10 = s_fps_window_frames * 10000 / (now - s_fps_window_ms);
    s_px_per_frame = static_cast<uint32_t>(s_window_px / s_fps_window_frames);
    s_frame_us = static_cast<uint32_t>(s_window_us / s_fps_window_frames);
    s_fps_window_ms = now;
    s_fps_window_frames = 0;
    s_window_px = 0;
    s_window_us = 0;
  }
}

[[noreturn]] static void plat_fatal(const char *why, int code) {
  bb_error(code);
  bb_reason(BB_R_GAME_FATAL, why);
  s_fatal_code = code;
  s_fatal = why;
  const uint32_t t0 = now_ms();
  while (now_ms() - t0 < FATAL_GRACE_MS)
    vTaskDelay(pdMS_TO_TICKS(50));
  bb_reason(BB_R_GAME_FATAL_BACKSTOP, why);
  esp_restart();
}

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
  pd_pad_init();
  s_engine_ready = true;
  bb_mark(BB_ENGINE_READY);
  if (esp_task_wdt_add(nullptr) != ESP_OK)
    plat_fatal("task watchdog refused the game", -2);
  for (;;) {
    pd_pad_state_t pad;
    pad_snapshot(&pad);
    pd_pad_update(&pad);
    int preset_steps = 0, view_steps = 0;
    pd_pad_take_picture(&preset_steps, &view_steps);
    picture_cycle(preset_steps, view_steps, now_ms());
    pd_pad_tick();
    game_beat();
    s_ticks++;
    vTaskDelay(1);
  }
}

bool doom_start(const DoomView &view, const DoomConfig &cfg) {
  const uint32_t now = now_ms();
  if (s_started)
    return true;
  s_view = view;
  s_cfg = cfg;
  s_prev = static_cast<uint8_t *>(heap_caps_calloc(1, (size_t) view.width * view.height * 3, MALLOC_CAP_SPIRAM));
  s_stack = static_cast<StackType_t *>(heap_caps_malloc(DOOM_STACK_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (s_prev == nullptr || s_stack == nullptr || view.lock == nullptr || view.frame == nullptr ||
      !picture_setup(PictureSetup{view.width, view.height, cfg.bcm_t, cfg.dma_width, cfg.latch_blanking,
                                  cfg.brightness, cfg.picture, cfg.view})) {
    ESP_LOGE(TAG, "Game set-up failed");
    return false;
  }
  // Info tables live in zeroed PSRAM; fill them first.
  pd_info_load();
  size_t wad_size = 0;
  pd_platform_t plat{};
  plat.ms = now_ms;
  plat.sleep_ms = plat_sleep;
  plat.frame = plat_frame;
  plat.fatal = plat_fatal;
  plat.wad = pd_idf_wad(&wad_size);
  plat.wad_size = wad_size;
  pd_set_platform(&plat);
  ESP_LOGI(TAG, "Starting with a controller in %dx%d, zone %d MB, WAD %u bytes", view.width, view.height,
           cfg.zone_mb, (unsigned) wad_size);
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

bool doom_key(uint8_t code, int pressed) {
  if (!s_engine_ready || pd_key_event(code, pressed) != 1)
    return false;
  pad_note_input();
  return true;
}

int doom_state_json(char *buf, size_t cap) {
  pd_status_t st;
  pd_get_status(&st);
  const uint32_t fps10 = s_fps_x10;
  const unsigned stack_free = s_task != nullptr ? (unsigned) uxTaskGetStackHighWaterMark(s_task) : 0;
  const int n = snprintf(
      buf, cap,
      "{\"engine\":\"doom\",\"started\":%s,\"state\":\"%s\",\"tics\":%" PRIu32 ",\"ticks\":%" PRIu32
      ",\"frames\":%" PRIu32 ",\"frames_skipped\":%" PRIu32 ",\"fps\":%" PRIu32 ".%" PRIu32 ",\"blit_us\":%" PRIu32
      ",\"px_frame\":%" PRIu32 ",\"map\":\"E%dM%d\",\"demo\":%s,\"zone_mb\":%d,\"stack_free\":%u,"
      "\"keys_queued\":%" PRIu32 ",\"keys_dropped\":%" PRIu32 ",\"fatal\":\"%s\",\"fatal_code\":%d,\"pad\":",
      s_started ? "true" : "false", pd_state_name(st.state), st.tics, s_ticks.load(), s_frames_drawn.load(),
      s_frames_skipped.load(), fps10 / 10, fps10 % 10, s_frame_us.load(), s_px_per_frame.load(), st.episode, st.map,
      st.demo_playing ? "true" : "false", s_cfg.zone_mb, stack_free, st.keys_queued, st.keys_dropped,
      s_fatal.load() ? s_fatal.load() : "", s_fatal_code.load());
  // Truncated output is refused, never sent.
  if (n <= 0 || static_cast<size_t>(n) + 6 >= cap)
    return -1;
  int p = pad_state_json(buf + n, cap - n - 1);
  if (p <= 0 || static_cast<size_t>(n + p) + 2 > cap) {
    memcpy(buf + n, "null", 4);
    p = 4;
  }
  buf[n + p] = '}';
  buf[n + p + 1] = '\0';
  return n + p + 1;
}

}

#endif
