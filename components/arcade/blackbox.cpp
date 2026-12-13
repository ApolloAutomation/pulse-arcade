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
#include "blackbox.h"

#include <cstring>

#include <esp_app_desc.h>
#include <esp_attr.h>
#include <esp_debug_helpers.h>
#include <esp_heap_caps.h>
#include <esp_memory_utils.h>
#include <esp_random.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <xtensa_context.h>

#include "esp_private/panic_internal.h"
#include "esphome/core/defines.h"

// Pulse's boot log: never loaded or cleared here.
extern "C" {
RTC_NOINIT_ATTR __attribute__((used, aligned(4))) uint8_t arcade_pulse_rtc_keep[arcade::PULSE_RTC_LOG_SIZE];
}

namespace arcade {

#if defined(USE_ARCADE_PAD)
static constexpr uint8_t TARGET = BB_TARGET_BLE;
#elif defined(USE_ARCADE_DOOM)
static constexpr uint8_t TARGET = BB_TARGET_GAME;
#else
static constexpr uint8_t TARGET = BB_TARGET_PROBE;
#endif
static constexpr uint8_t LOGGED_ADVERTS = 4;

// Absolute address: identical in every build.
static BbArea *const s_area = reinterpret_cast<BbArea *>(BB_AREA_ADDR);
static DRAM_ATTR portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static bool s_open = false;

// As IDF's backtrace: window bits off, previous instruction.
static inline __attribute__((always_inline)) uint32_t stack_pc(uint32_t pc) {
  if (pc & 0x80000000u)
    pc = (pc & 0x3FFFFFFFu) | 0x40000000u;
  return pc - 3;
}

static uint32_t IRAM_ATTR now_ms() { return static_cast<uint32_t>(esp_timer_get_time() / 1000); }

void bb_boot() {
  const esp_app_desc_t *d = esp_app_get_description();
  const uint8_t *s = d->app_elf_sha256;
  const uint32_t sha = (uint32_t) s[0] << 24 | (uint32_t) s[1] << 16 | (uint32_t) s[2] << 8 | s[3];
  portENTER_CRITICAL(&s_mux);
  bb_begin(*s_area, TARGET, esp_random(), sha);
  s_open = true;
  bb_push(s_area->current, BB_APP_MAIN, 0, now_ms());
  bb_seal(s_area->current);
  portEXIT_CRITICAL(&s_mux);
}

void bb_mark(uint16_t stage, uint16_t arg) {
  if (!s_open)
    return;
  const uint32_t ms = now_ms();
  portENTER_CRITICAL(&s_mux);
  bb_push(s_area->current, stage, arg, ms);
  bb_seal(s_area->current);
  portEXIT_CRITICAL(&s_mux);
}

void bb_error(int32_t err) {
  if (!s_open)
    return;
  portENTER_CRITICAL(&s_mux);
  s_area->current.last_error = err;
  bb_seal(s_area->current);
  portEXIT_CRITICAL(&s_mux);
}

void bb_reason(uint16_t reason, const char *why) {
  if (!s_open)
    return;
  const uint32_t ms = now_ms();
  portENTER_CRITICAL(&s_mux);
  BbRecord &r = s_area->current;
  r.reason = reason;
  bb_copy_text(r.why, sizeof(r.why), why);
  bb_push(r, reason == BB_R_GAME_FATAL ? BB_FATAL : BB_RESTART, reason, ms);
  bb_seal(r);
  portEXIT_CRITICAL(&s_mux);
}

void bb_gap_event(uint8_t type) {
  if (!s_open)
    return;
  const uint32_t bit = 1u << (type & 31);
  const uint32_t ms = now_ms();
  portENTER_CRITICAL(&s_mux);
  BbRecord &r = s_area->current;
  if (!(r.gap_seen & bit)) {
    r.gap_seen |= bit;
    bb_push(r, BB_GAP_EVENT, type, ms);
    bb_seal(r);
  }
  portEXIT_CRITICAL(&s_mux);
}

void bb_advert(uint8_t addr_type, uint8_t len) {
  if (!s_open)
    return;
  const uint32_t ms = now_ms();
  portENTER_CRITICAL(&s_mux);
  BbRecord &r = s_area->current;
  if (r.adverts < LOGGED_ADVERTS) {
    r.adverts++;
    bb_push(r, BB_ADV, static_cast<uint16_t>(addr_type << 8 | len), ms);
    bb_seal(r);
  }
  portEXIT_CRITICAL(&s_mux);
}

int bb_json(char *buf, size_t cap) {
  auto *copy = static_cast<BbArea *>(heap_caps_malloc(sizeof(BbArea), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
  if (copy == nullptr)
    return -1;
  portENTER_CRITICAL(&s_mux);
  memcpy(copy, s_area, sizeof(BbArea));
  portEXIT_CRITICAL(&s_mux);
  const int n = bb_area_json(*copy, buf, cap);
  heap_caps_free(copy);
  return n;
}

}  // namespace arcade

extern "C" {

extern bool g_panic_abort;
extern char *g_panic_abort_details;
extern bool g_twdt_isr;
void __real_panic_arch_fill_info(void *frame, panic_info_t *info);
void __real_panic_soc_fill_info(void *frame, panic_info_t *info);

// Panic context: other core stalled, cache on, no heap.
static void IRAM_ATTR bb_capture(const void *frame, const panic_info_t *info) {
  using namespace arcade;
  if (!s_open || info == nullptr)
    return;
  BbRecord &r = s_area->current;
  BbPanic &p = r.panic;
  const XtExcFrame *f = static_cast<const XtExcFrame *>(frame);
  memset(&p, 0, sizeof(p));
  p.core = static_cast<uint8_t>(info->core);
  p.pseudo = info->pseudo_excause ? 1 : 0;
  p.at_ms = now_ms();
  if (g_panic_abort && g_twdt_isr)
    p.kind = BB_P_TASK_WDT;
  else if (g_panic_abort)
    p.kind = BB_P_ABORT;
  else if (info->exception == PANIC_EXCEPTION_IWDT)
    p.kind = BB_P_INT_WDT;
  else if (info->exception == PANIC_EXCEPTION_DEBUG)
    p.kind = BB_P_DEBUG;
  else if (info->exception == PANIC_EXCEPTION_FAULT)
    p.kind = BB_P_FAULT;
  else
    p.kind = BB_P_OTHER;
  bb_copy_text(p.what, sizeof(p.what), g_panic_abort ? g_panic_abort_details : info->reason);
  if (f != nullptr && esp_ptr_byte_accessible(f)) {
    p.cause = f->exccause;
    p.pc = f->pc;
    p.excvaddr = f->excvaddr;
    p.a0 = f->a0;
    p.sp = f->a1;
    esp_backtrace_frame_t bt = {.pc = (uint32_t) f->pc, .sp = (uint32_t) f->a1, .next_pc = (uint32_t) f->a0,
                                .exc_frame = f};
    p.backtrace[0] = stack_pc(bt.pc);
    int depth = 1;
    while (depth < BB_BACKTRACE && bt.next_pc != 0 && esp_stack_ptr_is_sane(bt.sp) &&
           esp_backtrace_get_next_frame(&bt))
      p.backtrace[depth++] = stack_pc(bt.pc);
    p.depth = static_cast<uint8_t>(depth);
  }
  TaskHandle_t t = xTaskGetCurrentTaskHandleForCore(info->core);
  if (t != nullptr)
    bb_copy_text(p.task, sizeof(p.task), pcTaskGetName(t));
  r.flags |= BB_F_PANIC;
  r.reason = BB_R_PANIC;
  bb_copy_text(r.why, sizeof(r.why), bb_panic_kind_name(p.kind));
  bb_push(r, BB_PANIC, p.kind, p.at_ms);
  bb_seal(r);
}

// ESPHome wraps esp_panic_handler; these run just before it.
void IRAM_ATTR __wrap_panic_arch_fill_info(void *frame, panic_info_t *info) {
  __real_panic_arch_fill_info(frame, info);
  bb_capture(frame, info);
}

void IRAM_ATTR __wrap_panic_soc_fill_info(void *frame, panic_info_t *info) {
  __real_panic_soc_fill_info(frame, info);
  bb_capture(frame, info);
}

}
