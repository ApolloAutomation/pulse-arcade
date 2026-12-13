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
// Black box record: layout, CRC, ring, JSON. Host-testable.
#pragma once

#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

#ifndef BB_FAST
#define BB_FAST inline __attribute__((always_inline))
#endif

namespace arcade {

// Top 1 KB of RTC slow memory.
constexpr uint32_t BB_RTC_SLOW_END = 0x50002000;
constexpr uint32_t BB_AREA_SIZE = 0x400;
constexpr uint32_t BB_AREA_ADDR = BB_RTC_SLOW_END - BB_AREA_SIZE;
// Pulse's boot log range, left untouched.
constexpr uint32_t PULSE_RTC_LOG_ADDR = 0x50000000;
constexpr uint32_t PULSE_RTC_LOG_SIZE = 0x40;
constexpr uint32_t BB_MAGIC = 0x31424241;  // Magic bytes "ABB1" in memory.
constexpr int BB_CRUMBS = 32;
constexpr int BB_BACKTRACE = 6;

enum BbTarget : uint8_t { BB_TARGET_PROBE = 1, BB_TARGET_GAME = 2, BB_TARGET_BLE = 3 };

// Breadcrumb ids; names in bb_stage_name.
enum BbStage : uint16_t {
  BB_APP_MAIN = 1,
  BB_BOOT_SWITCHED,
  BB_NVS_RO,
  BB_SETUP_START,
  BB_SETTINGS_READ,
  BB_FRAME_ALLOC,
  BB_SETUP_END,
  BB_DISPLAY_READY,
  BB_WIFI_INIT,
  BB_WIFI_START,
  BB_WIFI_CONNECTED,
  BB_HTTP_STARTED,
  BB_GAME_TASK,
  BB_ENGINE_READY,
  BB_FIRST_FRAME,
  BB_BT_WAIT,
  BB_BT_START,
  BB_BT_CTRL_INIT,
  BB_BT_CTRL_INIT_DONE,
  BB_BT_CTRL_ENABLE,
  BB_BT_CTRL_ENABLE_DONE,
  BB_NIMBLE_INIT_DONE,
  BB_HOST_TASK,
  BB_HOST_SYNC,
  BB_HOST_RESET,
  BB_SCAN_START,
  BB_SCAN_FAILED,
  BB_ADV,
  BB_GAP_EVENT,
  BB_CONNECT_TRY,
  BB_CONNECT_RESULT,
  BB_SECURITY,
  BB_DISC_SVC,
  BB_DISC_CHR,
  BB_DISC_DSC,
  BB_SUBSCRIBED,
  BB_PAD_READY,
  BB_DISCONNECT,
  BB_SCAN_SWITCH,
  BB_RESTART,
  BB_FATAL,
  BB_PANIC,
  BB_STAGE_COUNT
};

// Why this launch ended (or is ending).
enum BbReason : uint16_t {
  BB_R_NONE = 0,
  BB_R_BOOT_TABLE,
  BB_R_BOOT_SLOTS,
  BB_R_BOOT_SWITCH,
  BB_R_NVS_PART,
  BB_R_NVS_INIT,
  BB_R_NVS_ERASE,
  BB_R_RESTART_TO_PULSE,
  BB_R_GAME_FATAL,
  BB_R_GAME_FATAL_BACKSTOP,
  BB_R_PANIC,
  BB_R_COUNT
};

// What the panic hook saw.
enum BbPanicKind : uint8_t {
  BB_P_NONE = 0,
  BB_P_FAULT,
  BB_P_ABORT,
  BB_P_INT_WDT,
  BB_P_TASK_WDT,
  BB_P_DEBUG,
  BB_P_OTHER
};

struct BbCrumb {
  uint16_t id;
  uint16_t arg;
  uint32_t ms;
};

struct BbPanic {
  uint32_t cause;
  uint32_t pc;
  uint32_t excvaddr;
  uint32_t a0;
  uint32_t sp;
  uint32_t backtrace[BB_BACKTRACE];
  uint32_t at_ms;
  uint8_t kind;
  uint8_t core;
  uint8_t depth;
  uint8_t pseudo;
  char task[16];
  char what[48];
};

struct BbRecord {
  uint32_t magic;
  uint16_t size;
  uint8_t target;
  uint8_t flags;
  uint32_t boot_id;
  uint32_t launch;
  uint32_t app_sha;
  uint32_t total;
  uint16_t reason;
  uint16_t head;
  int32_t last_error;
  uint32_t last_ms;
  uint32_t gap_seen;
  uint8_t adverts;
  uint8_t pad[3];
  char why[32];
  BbCrumb ring[BB_CRUMBS];
  BbPanic panic;
  uint32_t crc;
};

struct BbArea {
  BbRecord previous;
  BbRecord current;
};

static_assert(sizeof(BbCrumb) == 8, "BbCrumb layout");
static_assert(sizeof(BbPanic) == 116, "BbPanic layout");
static_assert(sizeof(BbRecord) == 452, "BbRecord layout");
static_assert(sizeof(BbArea) <= BB_AREA_SIZE, "black box fits its area");

constexpr uint8_t BB_F_PANIC = 1;

// CRC-32 (IEEE), bitwise: no table, panic-safe.
BB_FAST uint32_t bb_crc32(const uint8_t *p, size_t n) {
  uint32_t c = 0xFFFFFFFFu;
  for (size_t i = 0; i < n; i++) {
    c ^= p[i];
    for (int k = 0; k < 8; k++)
      c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
  }
  return ~c;
}

BB_FAST uint32_t bb_record_crc(const BbRecord &r) {
  return bb_crc32(reinterpret_cast<const uint8_t *>(&r), offsetof(BbRecord, crc));
}

BB_FAST void bb_seal(BbRecord &r) { r.crc = bb_record_crc(r); }

inline bool bb_shaped(const BbRecord &r) { return r.magic == BB_MAGIC && r.size == sizeof(BbRecord); }

inline bool bb_valid(const BbRecord &r) { return bb_shaped(r) && r.crc == bb_record_crc(r); }

// Boot: keep the last launch, start a new one.
inline void bb_begin(BbArea &a, uint8_t target, uint32_t boot_id, uint32_t app_sha) {
  uint32_t launch = 0;
  if (bb_shaped(a.current)) {
    launch = a.current.launch;
    memcpy(&a.previous, &a.current, sizeof(BbRecord));
  } else if (bb_valid(a.previous)) {
    launch = a.previous.launch;
  }
  memset(&a.current, 0, sizeof(BbRecord));
  BbRecord &r = a.current;
  r.magic = BB_MAGIC;
  r.size = sizeof(BbRecord);
  r.target = target;
  r.boot_id = boot_id;
  r.launch = launch + 1;
  r.app_sha = app_sha;
  bb_seal(r);
}

BB_FAST void bb_push(BbRecord &r, uint16_t id, uint16_t arg, uint32_t ms) {
  const uint16_t slot = r.head % BB_CRUMBS;
  r.ring[slot].id = id;
  r.ring[slot].arg = arg;
  r.ring[slot].ms = ms;
  r.head = static_cast<uint16_t>((slot + 1) % BB_CRUMBS);
  r.total++;
  r.last_ms = ms;
}

// Breadcrumbs oldest first; returns the count.
inline int bb_crumbs(const BbRecord &r, BbCrumb *out) {
  const int n = r.total < BB_CRUMBS ? static_cast<int>(r.total) : BB_CRUMBS;
  const int first = r.total < BB_CRUMBS ? 0 : r.head % BB_CRUMBS;
  for (int i = 0; i < n; i++)
    out[i] = r.ring[(first + i) % BB_CRUMBS];
  return n;
}

// Copies at most cap-1 chars, always terminated.
BB_FAST void bb_copy_text(char *dst, size_t cap, const char *src) {
  size_t i = 0;
  if (src != nullptr)
    for (; i + 1 < cap && src[i] != '\0'; i++)
      dst[i] = src[i];
  for (; i < cap; i++)
    dst[i] = '\0';
}

inline const char *bb_stage_name(uint16_t id) {
  static const char *const names[BB_STAGE_COUNT] = {
      "none",          "app_main",         "boot_switched",    "nvs_read_only",     "setup_start",
      "settings_read", "frame_alloc",      "setup_end",        "display_ready",     "wifi_init",
      "wifi_start",    "wifi_connected",   "http_started",     "game_task",         "engine_ready",
      "first_frame",   "bt_wait",          "bt_start",         "bt_ctrl_init",      "bt_ctrl_init_done",
      "bt_ctrl_enable", "bt_ctrl_enable_done", "nimble_init_done", "host_task",      "host_sync",
      "host_reset",    "scan_start",       "scan_failed",      "advert",            "gap_event",
      "connect_try",   "connect_result",   "security",         "disc_svc",          "disc_chr",
      "disc_dsc",      "subscribed",       "pad_ready",        "disconnect",        "scan_switch",
      "restart",       "fatal",            "panic"};
  return id < BB_STAGE_COUNT ? names[id] : "unknown";
}

inline const char *bb_reason_name(uint16_t r) {
  static const char *const names[BB_R_COUNT] = {"none",
                                                "partition table not two slots",
                                                "no other app slot",
                                                "boot switch failed",
                                                "no nvs partition",
                                                "nvs read-only mount failed",
                                                "nvs erase requested",
                                                "restart_to_pulse",
                                                "game fatal",
                                                "game fatal backstop restart",
                                                "panic"};
  return r < BB_R_COUNT ? names[r] : "unknown";
}

inline const char *bb_panic_kind_name(uint8_t k) {
  switch (k) {
    case BB_P_FAULT:
      return "exception";
    case BB_P_ABORT:
      return "abort";
    case BB_P_INT_WDT:
      return "interrupt_watchdog";
    case BB_P_TASK_WDT:
      return "task_watchdog";
    case BB_P_DEBUG:
      return "debug";
    case BB_P_OTHER:
      return "other";
    default:
      return "none";
  }
}

inline const char *bb_target_name(uint8_t t) {
  return t == BB_TARGET_PROBE ? "probe" : t == BB_TARGET_GAME ? "game" : t == BB_TARGET_BLE ? "ble" : "unknown";
}

// Printable ASCII only; quotes and backslashes dropped.
inline void bb_json_text(char *dst, size_t cap, const char *src, size_t n) {
  size_t o = 0;
  for (size_t i = 0; i < n && src[i] != '\0' && o + 1 < cap; i++) {
    const char c = src[i];
    if (c >= 0x20 && c < 0x7F && c != '"' && c != '\\')
      dst[o++] = c;
  }
  dst[o] = '\0';
}

// Appends with bounds; tracks overflow.
struct BbOut {
  char *buf;
  size_t cap;
  size_t len;
  bool full;
  void add(const char *fmt, ...) __attribute__((format(printf, 2, 3)));
};

inline void BbOut::add(const char *fmt, ...) {
  if (this->full)
    return;
  va_list ap;
  va_start(ap, fmt);
  const int n = vsnprintf(this->buf + this->len, this->cap - this->len, fmt, ap);
  va_end(ap);
  if (n < 0 || static_cast<size_t>(n) >= this->cap - this->len) {
    this->full = true;
    return;
  }
  this->len += static_cast<size_t>(n);
}

// One record as JSON; "null" when never written.
inline void bb_record_json(BbOut &o, const BbRecord &r) {
  if (!bb_shaped(r)) {
    o.add("null");
    return;
  }
  char why[sizeof(r.why) + 1], task[sizeof(r.panic.task) + 1], what[sizeof(r.panic.what) + 1];
  bb_json_text(why, sizeof(why), r.why, sizeof(r.why));
  o.add("{\"crc_ok\":%s,\"target\":\"%s\",\"boot_id\":\"%08x\",\"launch\":%u,\"elf_sha\":\"%08x\","
        "\"reason\":\"%s\",\"reason_code\":%u,\"why\":\"%s\",\"last_error\":%d,\"last_ms\":%u,"
        "\"crumbs_total\":%u,\"gap_seen\":\"%08x\",\"crumbs\":[",
        bb_valid(r) ? "true" : "false", bb_target_name(r.target), (unsigned) r.boot_id, (unsigned) r.launch,
        (unsigned) r.app_sha, bb_reason_name(r.reason), (unsigned) r.reason, why, (int) r.last_error,
        (unsigned) r.last_ms, (unsigned) r.total, (unsigned) r.gap_seen);
  BbCrumb c[BB_CRUMBS];
  const int n = bb_crumbs(r, c);
  for (int i = 0; i < n; i++)
    o.add("%s{\"ms\":%u,\"stage\":\"%s\",\"arg\":%u}", i ? "," : "", (unsigned) c[i].ms, bb_stage_name(c[i].id),
          (unsigned) c[i].arg);
  o.add("],\"panic\":");
  if (!(r.flags & BB_F_PANIC)) {
    o.add("null}");
    return;
  }
  const BbPanic &p = r.panic;
  bb_json_text(task, sizeof(task), p.task, sizeof(p.task));
  bb_json_text(what, sizeof(what), p.what, sizeof(p.what));
  o.add("{\"kind\":\"%s\",\"cause\":%u,\"pseudo\":%s,\"pc\":\"0x%08x\",\"excvaddr\":\"0x%08x\",\"a0\":\"0x%08x\","
        "\"sp\":\"0x%08x\",\"core\":%u,\"task\":\"%s\",\"what\":\"%s\",\"at_ms\":%u,\"backtrace\":[",
        bb_panic_kind_name(p.kind), (unsigned) p.cause, p.pseudo ? "true" : "false", (unsigned) p.pc,
        (unsigned) p.excvaddr, (unsigned) p.a0, (unsigned) p.sp, (unsigned) p.core, task, what, (unsigned) p.at_ms);
  const int depth = p.depth < BB_BACKTRACE ? p.depth : BB_BACKTRACE;
  for (int i = 0; i < depth; i++)
    o.add("%s\"0x%08x\"", i ? "," : "", (unsigned) p.backtrace[i]);
  o.add("]}}");
}

// Both records; returns length, -1 when too small.
inline int bb_area_json(const BbArea &a, char *buf, size_t cap) {
  BbOut o{buf, cap, 0, false};
  o.add("{\"address\":\"0x%08x\",\"current\":", (unsigned) BB_AREA_ADDR);
  bb_record_json(o, a.current);
  o.add(",\"previous\":");
  bb_record_json(o, a.previous);
  o.add("}");
  return o.full ? -1 : static_cast<int>(o.len);
}

}  // namespace arcade
