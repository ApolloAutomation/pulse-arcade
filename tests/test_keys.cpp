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
// Key queue, key names and the /arcade/key query parser.
#include <atomic>
#include <thread>
#include <vector>

#include "check.h"
#include "doomkeys.h"
#include "key_query.h"
#include "pd_keys.h"

int main() {
  // Names map to the core's own key codes.
  CHECK_EQ(pd_key_code("fire"), KEY_FIRE);
  CHECK_EQ(pd_key_code("use"), KEY_USE);
  CHECK_EQ(pd_key_code("up"), KEY_UPARROW);
  CHECK_EQ(pd_key_code("down"), KEY_DOWNARROW);
  CHECK_EQ(pd_key_code("left"), KEY_LEFTARROW);
  CHECK_EQ(pd_key_code("right"), KEY_RIGHTARROW);
  CHECK_EQ(pd_key_code("enter"), KEY_ENTER);
  CHECK_EQ(pd_key_code("escape"), KEY_ESCAPE);
  CHECK_EQ(pd_key_code("strafe_left"), KEY_STRAFE_L);
  CHECK_EQ(pd_key_code("strafe_right"), KEY_STRAFE_R);
  CHECK_EQ(pd_key_code("strafe"), KEY_RALT);
  CHECK_EQ(pd_key_code("run"), KEY_RSHIFT);
  CHECK_EQ(pd_key_code("map"), KEY_TAB);
  CHECK_EQ(pd_key_code("yes"), 'y');
  CHECK_EQ(pd_key_code("7"), '7');
  CHECK_EQ(pd_key_code("FIRE"), 0);
  CHECK_EQ(pd_key_code(""), 0);
  CHECK_EQ(pd_key_code(nullptr), 0);
  CHECK_EQ(pd_key_code("fire2"), 0);
  for (const pd_key_name_t &k : PD_KEY_NAMES)
    CHECK(k.code != 0);

  // Order, press flag and capacity.
  static pd_keyq_t q{};
  uint8_t key;
  int pressed;
  CHECK(!pd_keyq_pop(&q, &key, &pressed));
  CHECK(!pd_keyq_push(&q, 0, 1));
  CHECK(pd_keyq_push(&q, KEY_FIRE, 1));
  CHECK(pd_keyq_push(&q, KEY_FIRE, 0));
  CHECK_EQ(pd_keyq_size(&q), 2);
  CHECK(pd_keyq_pop(&q, &key, &pressed));
  CHECK_EQ(key, KEY_FIRE);
  CHECK_EQ(pressed, 1);
  CHECK(pd_keyq_pop(&q, &key, &pressed));
  CHECK_EQ(pressed, 0);
  CHECK(!pd_keyq_pop(&q, &key, &pressed));
  int pushed = 0;
  for (int i = 0; i < 100; i++)
    pushed += pd_keyq_push(&q, static_cast<uint8_t>(1 + i), i & 1);
  CHECK_EQ(pushed, PD_KEYQ_CAP);
  CHECK_EQ(q.dropped, 100 - PD_KEYQ_CAP);
  for (unsigned i = 0; i < PD_KEYQ_CAP; i++) {
    CHECK(pd_keyq_pop(&q, &key, &pressed));
    CHECK_EQ(key, 1 + i);
    CHECK_EQ(pressed, static_cast<int>(i & 1));
  }
  CHECK(!pd_keyq_pop(&q, &key, &pressed));

  // Index wrap past 2^32.
  static pd_keyq_t w{};
  w.head = w.tail = 0xFFFFFFF0u;
  for (int i = 0; i < 40; i++) {
    CHECK(pd_keyq_push(&w, static_cast<uint8_t>(10 + i), 1));
    CHECK(pd_keyq_pop(&w, &key, &pressed));
    CHECK_EQ(key, 10 + i);
  }
  CHECK_EQ(pd_keyq_size(&w), 0);

  // One producer thread, one consumer thread.
  static pd_keyq_t s{};
  constexpr int N = 200000;
  std::atomic<bool> bad{false};
  std::thread producer([&] {
    for (int i = 0; i < N; i++)
      while (!pd_keyq_push(&s, static_cast<uint8_t>(1 + i % 250), i & 1))
        std::this_thread::yield();
  });
  int got = 0;
  while (got < N) {
    uint8_t k;
    int p;
    if (!pd_keyq_pop(&s, &k, &p)) {
      std::this_thread::yield();
      continue;
    }
    if (k != 1 + got % 250 || p != (got & 1))
      bad = true;
    got++;
  }
  producer.join();
  CHECK(!bad);
  CHECK_EQ(got, N);

  // Query parsing for GET /arcade/key.
  uint8_t code = 0;
  int down = -1;
  CHECK(arcade::parse_key_query("k=fire&d=1", &code, &down));
  CHECK_EQ(code, KEY_FIRE);
  CHECK_EQ(down, 1);
  CHECK(arcade::parse_key_query("d=0&k=strafe_left", &code, &down));
  CHECK_EQ(code, KEY_STRAFE_L);
  CHECK_EQ(down, 0);
  CHECK(arcade::parse_key_query("x=1&k=up&d=1&y=2", &code, &down));
  CHECK_EQ(code, KEY_UPARROW);
  CHECK(!arcade::parse_key_query("k=fire", &code, &down));
  CHECK(!arcade::parse_key_query("d=1", &code, &down));
  CHECK(!arcade::parse_key_query("k=fire&d=2", &code, &down));
  CHECK(!arcade::parse_key_query("k=fire&d=", &code, &down));
  CHECK(!arcade::parse_key_query("k=jump&d=1", &code, &down));
  CHECK(!arcade::parse_key_query("k=fireeeeeeeeeeeeeeeeeeeeeeeeeeee&d=1", &code, &down));
  CHECK(!arcade::parse_key_query("kk=fire&d=1", &code, &down));
  CHECK(!arcade::parse_key_query("", &code, &down));
  CHECK(!arcade::parse_key_query(nullptr, &code, &down));

  return report("test_keys");
}
