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
#include "doom_picture.h"

#ifdef USE_ARCADE_DOOM

#include <atomic>
#include <cstring>
#include <new>

#include <esp_heap_caps.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "esphome/core/log.h"

#include "pd_picture.h"
#include "pd_port.h"

namespace arcade {

static const char *const TAG = "arcade.picture";

// Requests and the active values, guarded by s_mux.
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static Picture *s_pic = nullptr;
static int s_out_w = 0, s_out_h = 0;
static PictureParams s_want_p{};
static View s_want_v{View::LETTERBOX};
static int s_want_preset = 0;
static bool s_want_high = false;
static uint32_t s_want_seq = 0;
static PictureParams s_active_p{};
static View s_active_v{View::LETTERBOX};
static int s_active_preset = 0;
static bool s_active_high = false;
static int s_active_blocks = 10;
static std::atomic<uint32_t> s_render_us{0};

// Game task only.
static uint32_t s_seen_seq = 0;
static const char *s_banner = nullptr;
static uint32_t s_banner_ms = 0;
static constexpr uint32_t BANNER_MS = 1500;

// Raw copy for frame.bmp?raw=1; ids stop stale reuse.
static uint8_t *s_raw = nullptr;
static std::atomic<uint32_t> s_raw_want{0};
static std::atomic<uint32_t> s_raw_done{0};
static uint32_t s_raw_next = 0;

bool picture_setup(const PictureSetup &s) {
  void *mem = heap_caps_calloc(1, sizeof(Picture), MALLOC_CAP_SPIRAM);
  if (mem == nullptr)
    return false;
  s_pic = new (mem) Picture();
  s_out_w = s.out_w;
  s_out_h = s.out_h;
  // Unset choices: this panel size's defaults.
  const int preset = s.preset >= 0 && s.preset < PRESET_COUNT ? s.preset : default_preset(s.out_w, s.out_h);
  const View view = s.view >= 0 && s.view < VIEW_COUNT ? static_cast<View>(s.view) : default_view(s.out_w, s.out_h);
  const PanelDrive drive{s.dma_width, s.latch_blanking, s.bcm_t, s.brightness};
  if (!s_pic->init(s.out_w, s.out_h, drive) || !s_pic->set(PRESETS[preset].p, view, preset))
    return false;
  s_want_p = s_active_p = PRESETS[preset].p;
  s_want_v = s_active_v = view;
  s_want_preset = s_active_preset = preset;
  s_active_blocks = s_pic->blocks();
  ESP_LOGI(TAG, "Picture %s, view %s%s, %dx%d, %d light levels at brightness %u", PRESETS[preset].name,
           view_name(view), s.view < 0 ? " (default)" : "", s.out_w, s.out_h, s_pic->levels(),
           static_cast<unsigned>(s.brightness));
  return true;
}

int picture_blocks() { return s_active_blocks; }

static void publish_active() {
  portENTER_CRITICAL(&s_mux);
  s_active_p = s_pic->params();
  s_active_v = s_pic->view();
  s_active_preset = s_pic->preset();
  s_active_blocks = s_pic->blocks();
  portEXIT_CRITICAL(&s_mux);
}

bool picture_render(const uint8_t *src, const uint8_t *pal, uint8_t *frame) {
  bool changed = false;
  portENTER_CRITICAL(&s_mux);
  const uint32_t seq = s_want_seq;
  const PictureParams p = s_want_p;
  const View v = s_want_v;
  const int preset = s_want_preset;
  const bool high = s_want_high;
  portEXIT_CRITICAL(&s_mux);
  if (seq != s_seen_seq) {
    s_seen_seq = seq;
    if (!s_pic->set(p, v, preset))
      ESP_LOGW(TAG, "Picture change refused");
    pd_set_view_size(s_pic->blocks(), high ? 0 : 1);
    portENTER_CRITICAL(&s_mux);
    s_active_high = high;
    portEXIT_CRITICAL(&s_mux);
    publish_active();
    changed = true;
  }
  const int64_t t0 = esp_timer_get_time();
  s_pic->set_page(pd_full_page() != 0);
  pd_menu_box_t menu;
  if (s_pic->set_menu(pd_menu_box(&menu) != PD_MENU_NONE ? &menu : nullptr))
    changed = true;
  s_pic->render(src, pal, frame);
  const uint32_t us = static_cast<uint32_t>(esp_timer_get_time() - t0);
  s_render_us = (s_render_us.load() * 7 + us) / 8;
  uint32_t want = s_raw_want.load();
  if (want != 0 && s_raw != nullptr) {
    memset(s_raw, 0, static_cast<size_t>(s_out_w) * s_out_h * 3);
    s_pic->render_raw(src, pal, s_raw);
    s_raw_done = want;
    s_raw_want.compare_exchange_strong(want, 0);
  }
  return changed;
}

void picture_clear_borders(uint8_t *f, int w, int h) {
  const pd_scaler_t &g = s_pic->geometry();
  memset(f, 0, static_cast<size_t>(g.view_y) * w * 3);
  const int below = g.view_y + g.view_h;
  memset(f + static_cast<size_t>(below) * w * 3, 0, static_cast<size_t>(h - below) * w * 3);
  if (g.view_w == w)
    return;
  for (int y = g.view_y; y < below; y++) {
    uint8_t *row = f + static_cast<size_t>(y) * w * 3;
    memset(row, 0, static_cast<size_t>(g.view_x) * 3);
    memset(row + (g.view_x + g.view_w) * 3, 0, static_cast<size_t>(w - g.view_x - g.view_w) * 3);
  }
}

void picture_cycle(int preset_steps, int view_steps, uint32_t now_ms) {
  if (preset_steps == 0 && view_steps == 0)
    return;
  portENTER_CRITICAL(&s_mux);
  if (preset_steps != 0) {
    const int from = s_want_preset >= 0 ? s_want_preset : 0;
    s_want_preset = cycle_index(from, preset_steps, PRESET_COUNT);
    s_want_p = PRESETS[s_want_preset].p;
  }
  if (view_steps != 0)
    s_want_v = static_cast<View>(cycle_index(static_cast<int>(s_want_v), view_steps, VIEW_COUNT));
  s_want_seq++;
  s_banner = view_steps != 0 ? view_name(s_want_v) : PRESETS[s_want_preset].name;
  portEXIT_CRITICAL(&s_mux);
  s_banner_ms = now_ms;
}

const char *picture_banner(uint32_t now_ms) {
  if (s_banner == nullptr || now_ms - s_banner_ms >= BANNER_MS)
    return nullptr;
  return s_banner;
}

int picture_json(char *buf, size_t cap) {
  if (s_pic == nullptr)
    return snprintf(buf, cap, "null");
  portENTER_CRITICAL(&s_mux);
  const PictureParams p = s_active_p;
  const View v = s_active_v;
  const int preset = s_active_preset;
  const bool high = s_active_high;
  portEXIT_CRITICAL(&s_mux);
  return picture_params_json(buf, cap, p, v, preset, high ? 1 : 0, s_pic->drive(), s_pic->levels(),
                             s_render_us.load());
}

int picture_route(const char *query, char *out, size_t cap) {
  PictureRequest r;
  if (s_pic == nullptr || !parse_picture_query(query, &r))
    return -1;
  portENTER_CRITICAL(&s_mux);
  apply_request(r, &s_want_p, &s_want_v, &s_want_preset);
  if (r.detail >= 0)
    s_want_high = r.detail == 1;
  s_want_seq++;
  const PictureParams p = s_want_p;
  const View v = s_want_v;
  const int preset = s_want_preset;
  const bool high = s_want_high;
  portEXIT_CRITICAL(&s_mux);
  return picture_params_json(out, cap, p, v, preset, high ? 1 : 0, s_pic->drive(), s_pic->levels(),
                             s_render_us.load());
}

bool picture_raw_frame(uint8_t *dst, size_t size, uint32_t wait_ms) {
  if (s_pic == nullptr || size != static_cast<size_t>(s_out_w) * s_out_h * 3)
    return false;
  // Kept for the run; game task writes it.
  if (s_raw == nullptr)
    s_raw = static_cast<uint8_t *>(heap_caps_calloc(1, size, MALLOC_CAP_SPIRAM));
  if (s_raw == nullptr)
    return false;
  if (++s_raw_next == 0)
    s_raw_next = 1;
  uint32_t id = s_raw_next;
  s_raw_want = id;
  for (uint32_t waited = 0; s_raw_done.load() != id && waited < wait_ms; waited += 10)
    vTaskDelay(pdMS_TO_TICKS(10));
  if (s_raw_done.load() != id) {
    s_raw_want.compare_exchange_strong(id, 0);
    return false;
  }
  memcpy(dst, s_raw, size);
  return true;
}

bool picture_emitted_table(uint8_t *enc) {
  if (s_pic == nullptr)
    return false;
  s_pic->emitted_srgb(enc);
  return true;
}

}  // namespace arcade

#endif
