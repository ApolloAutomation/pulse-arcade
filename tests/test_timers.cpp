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
// Controller build timers: even, odd and wrapping millis.
#include <cstdint>

#include "check.h"
#include "pd_pad.h"

static constexpr uint32_t START_LIMIT = 60000;
static constexpr uint32_t FAILED_LIMIT = 10000;
static constexpr int STARTING = 1, FAILED = 6, SCANNING = 2;

// Field case: guard armed at an even millisecond.
static void bt_guard_from(uint32_t t0) {
  pd_bt_guard_t g{};
  CHECK_EQ(pd_bt_guard_update(&g, 1, STARTING, t0, START_LIMIT), 0);
  CHECK_EQ(pd_bt_guard_update(&g, 1, STARTING, t0 + 1, START_LIMIT), 0);
  CHECK_EQ(pd_bt_guard_update(&g, 1, STARTING, t0 + 2, START_LIMIT), 0);
  CHECK_EQ(pd_bt_guard_update(&g, 1, STARTING, t0 + START_LIMIT - 1, START_LIMIT), 0);
  CHECK_EQ(pd_bt_guard_update(&g, 1, STARTING, t0 + START_LIMIT, START_LIMIT), 1);
  // Good link stops it; a later bad state starts afresh.
  pd_bt_guard_t h{};
  CHECK_EQ(pd_bt_guard_update(&h, 1, STARTING, t0, START_LIMIT), 0);
  CHECK_EQ(pd_bt_guard_update(&h, 0, SCANNING, t0 + 500, START_LIMIT), 0);
  CHECK(!h.bad.running);
  CHECK_EQ(pd_bt_guard_update(&h, 1, FAILED, t0 + 70000, FAILED_LIMIT), 0);
  CHECK_EQ(pd_bt_guard_update(&h, 1, FAILED, t0 + 79999, FAILED_LIMIT), 0);
  CHECK_EQ(pd_bt_guard_update(&h, 1, FAILED, t0 + 80000, FAILED_LIMIT), 1);
  // A changed bad link restarts the count.
  pd_bt_guard_t k{};
  CHECK_EQ(pd_bt_guard_update(&k, 1, STARTING, t0, START_LIMIT), 0);
  CHECK_EQ(pd_bt_guard_update(&k, 1, FAILED, t0 + 59000, FAILED_LIMIT), 0);
  CHECK_EQ(pd_bt_guard_update(&k, 1, FAILED, t0 + 68999, FAILED_LIMIT), 0);
  CHECK_EQ(pd_bt_guard_update(&k, 1, FAILED, t0 + 69000, FAILED_LIMIT), 1);
}

static void bt_delay_from(uint32_t t0) {
  pd_bt_delay_t d{};
  CHECK_EQ(pd_bt_delay_due(&d, 0, t0, 8000), 0);
  CHECK(!d.since_frame.running);
  CHECK_EQ(pd_bt_delay_due(&d, 1, t0 + 1, 8000), 0);
  CHECK_EQ(pd_bt_delay_due(&d, 1, t0 + 2, 8000), 0);
  CHECK_EQ(pd_bt_delay_due(&d, 1, t0 + 8000, 8000), 0);
  CHECK_EQ(pd_bt_delay_due(&d, 1, t0 + 8001, 8000), 1);
  CHECK_EQ(pd_bt_delay_due(&d, 1, t0 + 8002, 8000), 0);
  pd_bt_delay_t z{};
  CHECK_EQ(pd_bt_delay_due(&z, 1, t0, 0), 1);
}

static void hold_from(uint32_t t0) {
  pd_pad_hold_t h{};
  CHECK_EQ(pd_pad_hold_update(&h, 1, t0, 2000), 0);
  CHECK_EQ(pd_pad_hold_update(&h, 1, t0 + 1, 2000), 0);
  CHECK_EQ(pd_pad_hold_update(&h, 1, t0 + 1000, 2000), 500);
  CHECK(!h.fired);
  CHECK_EQ(pd_pad_hold_update(&h, 1, t0 + 1999, 2000), 999);
  CHECK(!h.fired);
  CHECK_EQ(pd_pad_hold_update(&h, 1, t0 + 2000, 2000), 1000);
  CHECK(h.fired);
}

static void idle_from(uint32_t t0) {
  const uint32_t idle = 600000, none = 1200000;
  pd_pad_idle_t t{};
  t.start = t0;
  CHECK_EQ(pd_pad_idle_check(&t, t0, idle, none), PD_IDLE_OK);
  CHECK_EQ(pd_pad_idle_check(&t, t0 + 1, idle, none), PD_IDLE_OK);
  CHECK_EQ(pd_pad_idle_check(&t, t0 + none - 1, idle, none), PD_IDLE_OK);
  CHECK_EQ(pd_pad_idle_check(&t, t0 + none, idle, none), PD_IDLE_NO_CONTROLLER);
  pd_pad_idle_t u{};
  u.start = t0;
  pd_pad_idle_connected(&u, t0 + 3);
  CHECK_EQ(pd_pad_idle_check(&u, t0 + 3, idle, none), PD_IDLE_OK);
  CHECK_EQ(pd_pad_idle_check(&u, t0 + 4, idle, none), PD_IDLE_OK);
  pd_pad_idle_input(&u, t0 + 10);
  CHECK_EQ(pd_pad_idle_check(&u, t0 + 10 + idle - 1, idle, none), PD_IDLE_OK);
  CHECK_EQ(pd_pad_idle_check(&u, t0 + 10 + idle, idle, none), PD_IDLE_NO_INPUT);
}

static void timer_from(uint32_t t0) {
  pd_timer_t t{};
  CHECK_EQ(pd_timer_elapsed(&t, t0), 0);
  pd_timer_start(&t, t0);
  CHECK_EQ(pd_timer_elapsed(&t, t0), 0);
  CHECK_EQ(pd_timer_elapsed(&t, t0 + 1), 1);
  CHECK_EQ(pd_timer_elapsed(&t, t0 + 2), 2);
  pd_timer_stop(&t);
  CHECK_EQ(pd_timer_elapsed(&t, t0 + 5), 0);
}

int main() {
  // Even, odd, zero, and both sides of the 32-bit wrap.
  const uint32_t starts[] = {0u, 1u, 2u, 1234u, 1235u, 0x7FFFFFFFu, 0x80000000u, 0xFFFFFFFEu, 0xFFFFFFFFu,
                             0xFFFF0000u, 0xFFFFFF00u - 1};
  for (uint32_t t0 : starts) {
    bt_guard_from(t0);
    bt_delay_from(t0);
    hold_from(t0);
    idle_from(t0);
    timer_from(t0);
  }
  // Odd and even start times wait the full delay.
  for (uint32_t now = 1000; now < 1010; now++) {
    const uint32_t old_since = now | 1u;
    const bool old_fired = now - old_since >= START_LIMIT;
    CHECK_EQ(old_fired, (now & 1u) == 0);
    pd_bt_guard_t g{};
    CHECK_EQ(pd_bt_guard_update(&g, 1, STARTING, now, START_LIMIT), 0);
  }
  return report("test_timers");
}
