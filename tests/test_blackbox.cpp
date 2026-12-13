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
// Black box record: CRC, rotation, ring, JSON.
#include <cstdint>
#include <cstring>
#include <string>

#include "bb_record.h"
#include "check.h"

using namespace arcade;

static bool has(const char *json, const char *part) { return std::strstr(json, part) != nullptr; }

int main() {
  // Standard CRC-32 check value.
  const char *digits = "123456789";
  CHECK_EQ(bb_crc32(reinterpret_cast<const uint8_t *>(digits), 9), 0xCBF43926u);
  CHECK_EQ(offsetof(BbRecord, crc), sizeof(BbRecord) - 4);
  CHECK(BB_AREA_ADDR == 0x50001C00u);
  CHECK(BB_AREA_ADDR + sizeof(BbArea) <= BB_RTC_SLOW_END);

  // Power-on garbage: neither record valid.
  BbArea a;
  std::memset(&a, 0xA5, sizeof(a));
  CHECK(!bb_valid(a.current));
  CHECK(!bb_valid(a.previous));
  bb_begin(a, BB_TARGET_BLE, 0x11111111u, 0xDFE63AA2u);
  CHECK(bb_valid(a.current));
  CHECK(!bb_shaped(a.previous));
  CHECK_EQ(a.current.launch, 1);
  CHECK_EQ(a.current.target, BB_TARGET_BLE);

  // Breadcrumbs keep the record valid once sealed.
  bb_push(a.current, BB_BOOT_SWITCHED, 0, 120);
  CHECK(!bb_valid(a.current));
  bb_seal(a.current);
  CHECK(bb_valid(a.current));
  // A torn write fails the CRC.
  a.current.ring[0].ms ^= 1;
  CHECK(!bb_valid(a.current));
  a.current.ring[0].ms ^= 1;
  CHECK(bb_valid(a.current));

  // Ring: oldest first after wrapping.
  for (int i = 0; i < 40; i++)
    bb_push(a.current, BB_ADV, static_cast<uint16_t>(i), 200 + i);
  bb_seal(a.current);
  BbCrumb c[BB_CRUMBS];
  const int n = bb_crumbs(a.current, c);
  CHECK_EQ(n, BB_CRUMBS);
  CHECK_EQ(a.current.total, 41);
  CHECK_EQ(c[0].arg, 40 - BB_CRUMBS);
  CHECK_EQ(c[BB_CRUMBS - 1].arg, 39);
  CHECK_EQ(c[BB_CRUMBS - 1].ms, 239);
  for (int i = 1; i < n; i++)
    CHECK(c[i].ms > c[i - 1].ms);

  // Short ring: in order from slot 0.
  BbArea s{};
  bb_begin(s, BB_TARGET_PROBE, 1, 2);
  bb_push(s.current, BB_NVS_RO, 0, 5);
  CHECK_EQ(bb_crumbs(s.current, c), 1);
  CHECK_EQ(c[0].id, BB_NVS_RO);

  // Reason text is bounded and terminated.
  BbRecord &r = a.current;
  r.reason = BB_R_RESTART_TO_PULSE;
  bb_copy_text(r.why, sizeof(r.why), "Bluetooth failed and a very long tail that is cut");
  CHECK_EQ(std::strlen(r.why), sizeof(r.why) - 1);
  bb_copy_text(r.why, sizeof(r.why), "Bluetooth failed");
  CHECK(std::strcmp(r.why, "Bluetooth failed") == 0);
  CHECK_EQ(r.why[sizeof(r.why) - 1], 0);
  bb_copy_text(r.why, sizeof(r.why), nullptr);
  CHECK_EQ(r.why[0], 0);
  bb_copy_text(r.why, sizeof(r.why), "Bluetooth failed");
  bb_seal(r);

  // Next boot: current moves to previous.
  const BbRecord failed = a.current;
  bb_begin(a, BB_TARGET_PROBE, 0x22222222u, 0x21B6A51Au);
  CHECK(std::memcmp(&a.previous, &failed, sizeof(BbRecord)) == 0);
  CHECK(bb_valid(a.previous));
  CHECK_EQ(a.current.launch, 2);
  CHECK_EQ(a.current.total, 0);
  CHECK_EQ(a.current.target, BB_TARGET_PROBE);

  // A torn current still moves; the reader flags its CRC.
  a.current.total = 99;
  bb_begin(a, BB_TARGET_GAME, 3, 4);
  CHECK(bb_shaped(a.previous));
  CHECK(!bb_valid(a.previous));
  CHECK_EQ(a.current.launch, 3);

  // Garbage current keeps the older previous.
  BbArea g{};
  bb_begin(g, BB_TARGET_BLE, 5, 6);
  bb_begin(g, BB_TARGET_PROBE, 7, 8);
  std::memset(&g.current, 0x5A, sizeof(g.current));
  bb_begin(g, BB_TARGET_PROBE, 9, 10);
  CHECK(bb_valid(g.previous));
  CHECK_EQ(g.previous.boot_id, 5);
  CHECK_EQ(g.current.launch, 2);

  // JSON: a restart record and a panic record.
  BbArea j{};
  bb_begin(j, BB_TARGET_BLE, 0xABCDEF01u, 0xDFE63AA2u);
  bb_push(j.current, BB_APP_MAIN, 0, 310);
  bb_push(j.current, BB_BT_START, 0, 1020);
  j.current.reason = BB_R_RESTART_TO_PULSE;
  bb_copy_text(j.current.why, sizeof(j.current.why), "Bluetooth \"failed\"\n");
  bb_seal(j.current);
  bb_begin(j, BB_TARGET_PROBE, 0x12345678u, 0x21B6A51Au);
  BbPanic &p = j.current.panic;
  p.kind = BB_P_FAULT;
  p.cause = 28;
  p.pc = 0x42001234u;
  p.excvaddr = 0x0000001Cu;
  p.depth = 3;
  p.backtrace[0] = 0x42001234u;
  p.backtrace[1] = 0x42005678u;
  p.backtrace[2] = 0x4037ABCDu;
  bb_copy_text(p.task, sizeof(p.task), "nimble_host");
  bb_copy_text(p.what, sizeof(p.what), "LoadProhibited");
  j.current.flags |= BB_F_PANIC;
  bb_seal(j.current);
  static char buf[8192];
  const int len = bb_area_json(j, buf, sizeof(buf));
  CHECK(len > 0);
  CHECK_EQ(static_cast<int>(std::strlen(buf)), len);
  CHECK(has(buf, "\"address\":\"0x50001c00\""));
  CHECK(has(buf, "\"previous\":{\"crc_ok\":true,\"target\":\"ble\",\"boot_id\":\"abcdef01\""));
  CHECK(has(buf, "\"elf_sha\":\"dfe63aa2\""));
  CHECK(has(buf, "\"why\":\"Bluetooth failed\""));
  CHECK(has(buf, "\"reason\":\"restart_to_pulse\""));
  CHECK(has(buf, "{\"ms\":1020,\"stage\":\"bt_start\",\"arg\":0}"));
  CHECK(has(buf, "\"panic\":{\"kind\":\"exception\",\"cause\":28"));
  CHECK(has(buf, "\"pc\":\"0x42001234\""));
  CHECK(has(buf, "\"backtrace\":[\"0x42001234\",\"0x42005678\",\"0x4037abcd\"]"));
  CHECK(has(buf, "\"task\":\"nimble_host\""));
  CHECK(has(buf, "\"panic\":null}"));
  // Full rings still fit the route's buffer.
  for (int i = 0; i < 64; i++) {
    bb_push(j.current, BB_DISCONNECT, 0xFFFF, 0xFFFFFFFFu);
    bb_push(j.previous, BB_BT_CTRL_ENABLE_DONE, 0xFFFF, 0xFFFFFFFFu);
  }
  CHECK(bb_area_json(j, buf, sizeof(buf)) > 0);
  CHECK_EQ(bb_area_json(j, buf, 64), -1);
  // Never written: null.
  BbArea z{};
  CHECK(bb_area_json(z, buf, sizeof(buf)) > 0);
  CHECK(has(buf, "\"current\":null,\"previous\":null"));
  // Every stage and reason has a name.
  for (int i = 1; i < BB_STAGE_COUNT; i++)
    CHECK(std::strcmp(bb_stage_name(static_cast<uint16_t>(i)), "unknown") != 0);
  CHECK(std::strcmp(bb_stage_name(BB_STAGE_COUNT), "unknown") == 0);
  for (int i = 0; i < BB_R_COUNT; i++)
    CHECK(bb_reason_name(static_cast<uint16_t>(i)) != nullptr);
  return report("test_blackbox");
}
