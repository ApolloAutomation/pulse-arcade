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
// Controller build: report parser, mapping, timers, prompts, frame path.
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "check.h"
#include "pad_blit.h"
#include "pad_overlay.h"
#include "pd_pad.h"
#include "xbox_report.h"

using namespace arcade;

namespace {

// Fixture builder: payload as GATT notifies it.
struct Report {
  uint8_t b[16]{};
  size_t n;
  explicit Report(size_t len) : n(len) {
    for (int i = 0; i < 4; i++)
      axis(i, 0x8000);
  }
  void axis(int i, uint16_t v) {
    b[i * 2] = v & 0xFF;
    b[i * 2 + 1] = v >> 8;
  }
  void trig(int i, uint16_t v) {
    b[8 + i * 2] = v & 0xFF;
    b[9 + i * 2] = v >> 8;
  }
};

pd_pad_state_t parse(const Report &r, XboxLayout *l = nullptr) {
  pd_pad_state_t s{};
  XboxLayout dummy;
  CHECK(parse_xbox_report(r.b, r.n, &s, l ? l : &dummy));
  return s;
}

pd_pad_state_t idle_state() {
  pd_pad_state_t s{};
  return s;
}

}

int main() {
  // Both layouts at rest: centred, nothing pressed.
  for (size_t n : {size_t(15), size_t(16)}) {
    Report r(n);
    XboxLayout l = XboxLayout::UNKNOWN;
    const pd_pad_state_t s = parse(r, &l);
    CHECK(l == (n == 15 ? XboxLayout::LEGACY : XboxLayout::BLE));
    CHECK_EQ(s.lx, 0);
    CHECK_EQ(s.ly, 0);
    CHECK_EQ(s.rx, 0);
    CHECK_EQ(s.ry, 0);
    CHECK_EQ(s.lt, 0);
    CHECK_EQ(s.rt, 0);
    CHECK_EQ(s.buttons, 0);
    CHECK(!pd_pad_active(&s));
  }
  // Too short (guide or battery report): not a state.
  {
    uint8_t one[1] = {1};
    pd_pad_state_t s;
    XboxLayout l;
    CHECK(!parse_xbox_report(one, 1, &s, &l));
    CHECK(!parse_xbox_report(nullptr, 16, &s, &l));
    Report r(14);
    CHECK(!parse_xbox_report(r.b, 14, &s, &l));
  }
  // Stick extremes: 0 is up/left, 65535 down/right.
  for (size_t n : {size_t(15), size_t(16)}) {
    Report r(n);
    r.axis(0, 0);
    r.axis(1, 0);
    r.axis(2, 0xFFFF);
    r.axis(3, 0xFFFF);
    pd_pad_state_t s = parse(r);
    CHECK_EQ(s.lx, -32768);
    CHECK_EQ(s.ly, -32768);
    CHECK_EQ(s.rx, 32767);
    CHECK_EQ(s.ry, 32767);
    CHECK(pd_pad_active(&s));
    // Triggers: 10 bits, upper bits ignored.
    r.trig(0, 1023);
    r.trig(1, 0xFFFF);
    s = parse(r);
    CHECK_EQ(s.lt, 1023);
    CHECK_EQ(s.rt, 1023);
    r.trig(0, 512);
    r.trig(1, 7);
    s = parse(r);
    CHECK_EQ(s.lt, 512);
    CHECK_EQ(s.rt, 7);
  }
  // Each button of the BLE (firmware 5.x) layout.
  struct Bit {
    int byte;
    uint8_t mask;
    uint32_t button;
  };
  const Bit ble_bits[] = {
      {13, 0x01, PD_BTN_A},     {13, 0x02, PD_BTN_B},    {13, 0x08, PD_BTN_X},     {13, 0x10, PD_BTN_Y},
      {13, 0x40, PD_BTN_LB},    {13, 0x80, PD_BTN_RB},   {14, 0x04, PD_BTN_VIEW},  {14, 0x08, PD_BTN_MENU},
      {14, 0x10, PD_BTN_GUIDE}, {14, 0x20, PD_BTN_LS},   {14, 0x40, PD_BTN_RS},    {15, 0x01, PD_BTN_SHARE},
  };
  for (const Bit &bit : ble_bits) {
    Report r(16);
    r.b[bit.byte] = bit.mask;
    CHECK_EQ(parse(r).buttons, bit.button);
  }
  // Unused BLE bits stay unmapped.
  {
    Report r(16);
    r.b[13] = 0x24;
    r.b[14] = 0x83;
    CHECK_EQ(parse(r).buttons, 0);
  }
  const Bit legacy_bits[] = {
      {13, 0x01, PD_BTN_A},  {13, 0x02, PD_BTN_B},  {13, 0x04, PD_BTN_X},    {13, 0x08, PD_BTN_Y},
      {13, 0x10, PD_BTN_LB}, {13, 0x20, PD_BTN_RB}, {13, 0x40, PD_BTN_VIEW}, {13, 0x80, PD_BTN_MENU},
      {14, 0x01, PD_BTN_LS}, {14, 0x02, PD_BTN_RS},
  };
  for (const Bit &bit : legacy_bits) {
    Report r(15);
    r.b[bit.byte] = bit.mask;
    CHECK_EQ(parse(r).buttons, bit.button);
  }
  // D-pad hat, both layouts.
  const uint32_t hats[] = {0,
                           PD_BTN_UP,
                           PD_BTN_UP | PD_BTN_RIGHT,
                           PD_BTN_RIGHT,
                           PD_BTN_DOWN | PD_BTN_RIGHT,
                           PD_BTN_DOWN,
                           PD_BTN_DOWN | PD_BTN_LEFT,
                           PD_BTN_LEFT,
                           PD_BTN_UP | PD_BTN_LEFT,
                           0};
  for (size_t n : {size_t(15), size_t(16)})
    for (int v = 0; v <= 9; v++) {
      Report r(n);
      r.b[12] = static_cast<uint8_t>(v);
      CHECK_EQ(parse(r).buttons, hats[v]);
    }
  // Hat padding bits in the high nibble are ignored.
  for (size_t n : {size_t(15), size_t(16)})
    for (int v = 0; v <= 9; v++) {
      Report r(n);
      r.b[12] = static_cast<uint8_t>(0xF0 | v);
      CHECK_EQ(parse(r).buttons, hats[v]);
    }
  // Longer reports (Elite paddles) still parse as BLE.
  {
    uint8_t big[20] = {};
    for (int i = 0; i < 8; i += 2)
      big[i + 1] = 0x80;
    big[13] = 0x01;
    pd_pad_state_t s;
    XboxLayout l;
    CHECK(parse_xbox_report(big, sizeof(big), &s, &l));
    CHECK(l == XboxLayout::BLE);
    CHECK_EQ(s.buttons, PD_BTN_A);
  }

  // Dead zone and scaling.
  CHECK_EQ(pd_pad_axis(0, PD_PAD_DEAD), 0);
  CHECK_EQ(pd_pad_axis(PD_PAD_DEAD, PD_PAD_DEAD), 0);
  CHECK_EQ(pd_pad_axis(-PD_PAD_DEAD, PD_PAD_DEAD), 0);
  CHECK(pd_pad_axis(PD_PAD_DEAD + 300, PD_PAD_DEAD) > 0);
  CHECK_EQ(pd_pad_axis(32767, PD_PAD_DEAD), 1000);
  CHECK_EQ(pd_pad_axis(-32768, PD_PAD_DEAD), -1000);

  // Game mapping: left stick walks and sidesteps.
  pd_pad_config_t cfg;
  pd_pad_config_init(&cfg, 1, PD_PAD_AIM_SPEED, PD_PAD_AIM_CURVE);
  CHECK_EQ(cfg.aim_max, 156);
  CHECK_EQ(cfg.curve[0], 0);
  CHECK_EQ(cfg.curve[PD_PAD_CURVE_POINTS - 1], 1000);
  pd_pad_out_t o;
  pd_pad_state_t s = idle_state();
  pd_pad_map(&s, 0, 0, &cfg, &o);
  CHECK_EQ(o.actions, 0);
  CHECK_EQ(o.turn, 0);
  CHECK_EQ(o.move, 0);
  s.ly = -32768;
  pd_pad_map(&s, 0, 0, &cfg, &o);
  CHECK_EQ(o.move, PD_PAD_MOVE_MAX);
  CHECK_EQ(o.turn, 0);
  s.ly = 32767;
  pd_pad_map(&s, 0, 0, &cfg, &o);
  CHECK_EQ(o.move, -PD_PAD_MOVE_MAX);
  // Half push walks about half speed.
  s.ly = -(PD_PAD_DEAD + (32767 - PD_PAD_DEAD) / 2);
  pd_pad_map(&s, 0, 0, &cfg, &o);
  CHECK(o.move >= PD_PAD_MOVE_MAX / 2 - 1 && o.move <= PD_PAD_MOVE_MAX / 2 + 1);
  // Left x sidesteps, never turns.
  s = idle_state();
  s.lx = 32767;
  pd_pad_map(&s, 0, 0, &cfg, &o);
  CHECK_EQ(o.actions, PD_ACT_STRAFE_RIGHT | PD_ACT_RUN);
  CHECK_EQ(o.turn, 0);
  s.lx = -32768;
  pd_pad_map(&s, 0, 0, &cfg, &o);
  CHECK_EQ(o.actions, PD_ACT_STRAFE_LEFT | PD_ACT_RUN);
  s.lx = PD_PAD_STRAFE_ON;
  pd_pad_map(&s, 0, 0, &cfg, &o);
  CHECK_EQ(o.actions, PD_ACT_STRAFE_RIGHT);
  s.lx = PD_PAD_STRAFE_ON - 1;
  pd_pad_map(&s, 0, 0, &cfg, &o);
  CHECK_EQ(o.actions, 0);
  // Hysteresis on the sidestep and its run.
  s.lx = (PD_PAD_STRAFE_ON + PD_PAD_STRAFE_OFF) / 2;
  pd_pad_map(&s, 0, PD_ACT_STRAFE_RIGHT, &cfg, &o);
  CHECK_EQ(o.actions, PD_ACT_STRAFE_RIGHT);
  s.lx = PD_PAD_STRAFE_OFF;
  pd_pad_map(&s, 0, PD_ACT_STRAFE_RIGHT, &cfg, &o);
  CHECK_EQ(o.actions, 0);
  s.lx = -(PD_PAD_STRAFE_FAST_ON + PD_PAD_STRAFE_FAST_OFF) / 2;
  pd_pad_map(&s, 0, PD_ACT_STRAFE_LEFT, &cfg, &o);
  CHECK_EQ(o.actions, PD_ACT_STRAFE_LEFT);
  pd_pad_map(&s, 0, PD_ACT_STRAFE_LEFT | PD_ACT_RUN, &cfg, &o);
  CHECK_EQ(o.actions, PD_ACT_STRAFE_LEFT | PD_ACT_RUN);
  // Inside the dead zone nothing moves.
  s = idle_state();
  s.lx = PD_PAD_STRAFE_ON - 1;
  s.ly = -(PD_PAD_DEAD - 1);
  s.rx = PD_PAD_AIM_DEAD;
  pd_pad_map(&s, 0, 0, &cfg, &o);
  CHECK_EQ(o.turn, 0);
  CHECK_EQ(o.move, 0);
  CHECK_EQ(o.actions, 0);
  // Sidestep off: left x does nothing.
  {
    pd_pad_config_t off;
    pd_pad_config_init(&off, 0, PD_PAD_AIM_SPEED, PD_PAD_AIM_CURVE);
    s = idle_state();
    s.lx = 32767;
    pd_pad_map(&s, 0, 0, &off, &o);
    CHECK_EQ(o.actions, 0);
    CHECK_EQ(o.turn, 0);
    CHECK_EQ(o.move, 0);
  }

  // Right stick x only aims; full push is top speed.
  s = idle_state();
  s.rx = 32767;
  pd_pad_map(&s, 0, 0, &cfg, &o);
  CHECK_EQ(o.turn, cfg.aim_max);
  CHECK_EQ(o.actions, 0);
  CHECK_EQ(o.move, 0);
  s.rx = -32768;
  pd_pad_map(&s, 0, 0, &cfg, &o);
  CHECK_EQ(o.turn, -cfg.aim_max);
  CHECK_EQ(o.actions, 0);
  // Right stick y does nothing.
  s = idle_state();
  s.ry = -32768;
  pd_pad_map(&s, 0, 0, &cfg, &o);
  CHECK_EQ(o.actions, 0);
  CHECK_EQ(o.turn, 0);
  CHECK_EQ(o.move, 0);
  // Curve: fine near the centre, monotonic, odd.
  {
    const int quarter = PD_PAD_AIM_DEAD + (32767 - PD_PAD_AIM_DEAD) / 4;
    const int half = PD_PAD_AIM_DEAD + (32767 - PD_PAD_AIM_DEAD) / 2;
    CHECK(pd_pad_aim(quarter, &cfg) > 0 && pd_pad_aim(quarter, &cfg) <= cfg.aim_max / 14);
    CHECK(pd_pad_aim(half, &cfg) >= cfg.aim_max / 4 - 2 && pd_pad_aim(half, &cfg) <= cfg.aim_max / 4 + 2);
    int last = 0, mono = 1;
    for (int v = 0; v <= 32767; v += 97) {
      const int t = pd_pad_aim(v, &cfg);
      mono &= t >= last;
      last = t;
      CHECK_EQ(pd_pad_aim(-v, &cfg), -t);
    }
    CHECK(mono);
    // Linear curve: half push is half speed.
    pd_pad_config_t lin;
    pd_pad_config_init(&lin, 1, 480, 100);
    CHECK_EQ(lin.aim_max, 312);
    CHECK(pd_pad_aim(half, &lin) >= 155 && pd_pad_aim(half, &lin) <= 157);
  }
  // Both sticks together: walk, sidestep and turn.
  s = idle_state();
  s.ly = -32768;
  s.lx = 20000;
  s.rx = -32768;
  pd_pad_map(&s, 0, 0, &cfg, &o);
  CHECK_EQ(o.move, PD_PAD_MOVE_MAX);
  CHECK_EQ(o.actions, PD_ACT_STRAFE_RIGHT);
  CHECK_EQ(o.turn, -cfg.aim_max);

  // Y and X change the picture only in the game.
  CHECK_EQ(pd_pad_picture_presses(PD_BTN_Y, PD_BTN_Y, 1), PD_PIC_PRESET);
  CHECK_EQ(pd_pad_picture_presses(PD_BTN_X, PD_BTN_X, 1), PD_PIC_VIEW);
  CHECK_EQ(pd_pad_picture_presses(PD_BTN_X | PD_BTN_Y | PD_BTN_A, PD_BTN_X | PD_BTN_Y | PD_BTN_A, 1),
           PD_PIC_PRESET | PD_PIC_VIEW);
  CHECK_EQ(pd_pad_picture_presses(PD_BTN_Y | PD_BTN_X, PD_BTN_Y | PD_BTN_X, 0), 0);
  CHECK_EQ(pd_pad_picture_presses(PD_BTN_A, PD_BTN_A, 1), 0);
  // Not while View or Share is held to quit.
  CHECK_EQ(pd_pad_picture_presses(PD_BTN_Y, PD_BTN_Y | PD_BTN_VIEW, 1), 0);
  CHECK_EQ(pd_pad_picture_presses(PD_BTN_X, PD_BTN_X | PD_BTN_SHARE, 1), 0);
  // Fine aim counts as input for the idle limit.
  s = idle_state();
  s.rx = PD_PAD_DEAD - 100;
  CHECK(pd_pad_aim(s.rx, &cfg) > 0);
  CHECK(pd_pad_active(&s));
  s.rx = -(PD_PAD_AIM_DEAD + 500);
  CHECK(pd_pad_active(&s));

  // Right trigger fires, with hysteresis.
  s = idle_state();
  s.rt = PD_PAD_TRIGGER_ON - 1;
  pd_pad_map(&s, 0, 0, &cfg, &o);
  CHECK_EQ(o.actions, 0);
  s.rt = PD_PAD_TRIGGER_ON;
  pd_pad_map(&s, 0, 0, &cfg, &o);
  CHECK_EQ(o.actions, PD_ACT_FIRE);
  s.rt = PD_PAD_TRIGGER_OFF + 1;
  pd_pad_map(&s, 0, PD_ACT_FIRE, &cfg, &o);
  CHECK_EQ(o.actions, PD_ACT_FIRE);
  s.rt = PD_PAD_TRIGGER_OFF;
  pd_pad_map(&s, 0, PD_ACT_FIRE, &cfg, &o);
  CHECK_EQ(o.actions, 0);
  // Left trigger is unused.
  s = idle_state();
  s.lt = 1023;
  pd_pad_map(&s, 0, 0, &cfg, &o);
  CHECK_EQ(o.actions, 0);

  // Buttons in the game and in the menu.
  struct Case {
    uint32_t button;
    uint32_t game;
    uint32_t menu;
  };
  const Case cases[] = {
      {PD_BTN_A, PD_ACT_USE, PD_ACT_ENTER},
      {PD_BTN_B, 0, PD_ACT_ESCAPE},
      {PD_BTN_LB, PD_ACT_PREV_WEAPON, 0},
      {PD_BTN_RB, PD_ACT_NEXT_WEAPON, 0},
      {PD_BTN_MENU, PD_ACT_ESCAPE, PD_ACT_ESCAPE},
      {PD_BTN_UP, PD_ACT_UP, PD_ACT_UP},
      {PD_BTN_DOWN, PD_ACT_DOWN, PD_ACT_DOWN},
      {PD_BTN_LEFT, PD_ACT_LEFT, PD_ACT_LEFT},
      {PD_BTN_RIGHT, PD_ACT_RIGHT, PD_ACT_RIGHT},
      {PD_BTN_X, 0, 0},
      {PD_BTN_Y, 0, PD_ACT_YES},
      {PD_BTN_VIEW, 0, 0},
      {PD_BTN_GUIDE, 0, 0},
  };
  for (const Case &c : cases) {
    s = idle_state();
    s.buttons = c.button;
    pd_pad_map(&s, 0, 0, &cfg, &o);
    CHECK_EQ(o.actions, c.game);
    pd_pad_map(&s, 1, 0, &cfg, &o);
    CHECK_EQ(o.actions, c.menu);
  }
  // In the menu sticks and the trigger do nothing.
  s = idle_state();
  s.lx = 32767;
  s.ly = -32768;
  s.rx = 32767;
  s.rt = 1023;
  pd_pad_map(&s, 1, 0, &cfg, &o);
  CHECK_EQ(o.actions, 0);
  CHECK_EQ(o.turn, 0);
  CHECK_EQ(o.move, 0);

  // View hold: 2 s fires, a release resets.
  pd_pad_hold_t h{};
  CHECK_EQ(pd_pad_hold_update(&h, 0, 1000, PD_PAD_QUIT_HOLD_MS), 0);
  CHECK_EQ(pd_pad_hold_update(&h, 1, 1000, PD_PAD_QUIT_HOLD_MS), 0);
  CHECK_EQ(pd_pad_hold_update(&h, 1, 2000, PD_PAD_QUIT_HOLD_MS), 500);
  CHECK(!h.fired);
  CHECK_EQ(pd_pad_hold_update(&h, 0, 2100, PD_PAD_QUIT_HOLD_MS), 0);
  CHECK_EQ(pd_pad_hold_update(&h, 1, 2200, PD_PAD_QUIT_HOLD_MS), 0);
  CHECK_EQ(pd_pad_hold_update(&h, 1, 4199, PD_PAD_QUIT_HOLD_MS), 999);
  CHECK(!h.fired);
  CHECK_EQ(pd_pad_hold_update(&h, 1, 4200, PD_PAD_QUIT_HOLD_MS), 1000);
  CHECK(h.fired);
  // Wraps past 2^32 ms.
  pd_pad_hold_t hw{};
  pd_pad_hold_update(&hw, 1, 0xFFFFFF00u, PD_PAD_QUIT_HOLD_MS);
  CHECK_EQ(pd_pad_hold_update(&hw, 1, 0xFFFFFF00u + 1000, PD_PAD_QUIT_HOLD_MS), 500);

  // Inactivity: 20 min with no controller, then 10 min idle.
  const uint32_t MIN = 60000;
  pd_pad_idle_t t{};
  t.start = 5000;
  CHECK_EQ(pd_pad_idle_check(&t, 5000 + 19 * MIN, 10 * MIN, 20 * MIN), PD_IDLE_OK);
  CHECK_EQ(pd_pad_idle_check(&t, 5000 + 20 * MIN, 10 * MIN, 20 * MIN), PD_IDLE_NO_CONTROLLER);
  pd_pad_idle_t u{};
  u.start = 0;
  pd_pad_idle_connected(&u, 15 * MIN);
  CHECK_EQ(pd_pad_idle_check(&u, 21 * MIN, 10 * MIN, 20 * MIN), PD_IDLE_OK);
  CHECK_EQ(pd_pad_idle_check(&u, 25 * MIN, 10 * MIN, 20 * MIN), PD_IDLE_NO_INPUT);
  pd_pad_idle_input(&u, 24 * MIN);
  CHECK_EQ(pd_pad_idle_check(&u, 25 * MIN, 10 * MIN, 20 * MIN), PD_IDLE_OK);
  CHECK_EQ(pd_pad_idle_check(&u, 34 * MIN - 1, 10 * MIN, 20 * MIN), PD_IDLE_OK);
  CHECK_EQ(pd_pad_idle_check(&u, 34 * MIN, 10 * MIN, 20 * MIN), PD_IDLE_NO_INPUT);
  // A second connect does not reset the idle clock.
  pd_pad_idle_connected(&u, 33 * MIN);
  CHECK_EQ(pd_pad_idle_check(&u, 34 * MIN, 10 * MIN, 20 * MIN), PD_IDLE_NO_INPUT);
  CHECK(u.any_input);

  // Level loop between the two maps.
  CHECK_EQ(pd_pad_next_map(1), 6);
  CHECK_EQ(pd_pad_next_map(6), 1);
  CHECK_EQ(pd_pad_next_map(2), 1);

  // Prompt choice by link state.
  Prompt p = choose_prompt(PadLink::SCANNING, false, 0, 0);
  CHECK(p.top != nullptr && strcmp(p.top, "HOLD PAIR BUTTON") == 0);
  CHECK(p.second != nullptr && strcmp(p.second, "ON CONTROLLER") == 0);
  CHECK_EQ(p.hold, -1);
  p = choose_prompt(PadLink::PAIRING, false, 0, 0);
  CHECK(strcmp(p.second, "PAIRING") == 0);
  p = choose_prompt(PadLink::CONNECTED, true, 1999, 0);
  CHECK(strcmp(p.top, "CONTROLLER CONNECTED") == 0);
  p = choose_prompt(PadLink::CONNECTED, true, 2000, 0);
  CHECK(p.top == nullptr);
  p = choose_prompt(PadLink::SCANNING, true, 0, 0);
  CHECK(strcmp(p.top, "CONTROLLER LOST") == 0);
  CHECK(p.second == nullptr);
  p = choose_prompt(PadLink::CONNECTED, true, 9000, 400);
  CHECK(p.top == nullptr);
  CHECK_EQ(p.hold, 400);
  p = choose_prompt(PadLink::OFF, false, 0, 0);
  CHECK(p.top == nullptr);
  p = choose_prompt(PadLink::FAILED, false, 0, 0);
  CHECK(strcmp(p.top, "NO BLUETOOTH") == 0);
  // A picture name takes a free line.
  p = choose_prompt(PadLink::CONNECTED, true, 9000, 0, "SHARP+DEEP");
  CHECK(strcmp(p.top, "SHARP+DEEP") == 0);
  p = choose_prompt(PadLink::CONNECTED, true, 100, 0, "FILL");
  CHECK(strcmp(p.top, "CONTROLLER CONNECTED") == 0);
  CHECK(strcmp(p.second, "FILL") == 0);

  // Word wrap fits each panel width.
  Line lines[PAD_MAX_LINES];
  CHECK_EQ(wrap_text("CONTROLLER CONNECTED", 126, lines, PAD_MAX_LINES), 1);
  CHECK_EQ(wrap_text("CONTROLLER CONNECTED", 62, lines, PAD_MAX_LINES), 2);
  CHECK_EQ(lines[0].n, 10);
  CHECK_EQ(lines[1].n, 9);
  CHECK(strncmp(lines[1].s, "CONNECTED", 9) == 0);
  CHECK_EQ(wrap_text("HOLD PAIR BUTTON", 62, lines, PAD_MAX_LINES), 2);
  CHECK_EQ(wrap_text("ABCDEFGHIJKLMNOP", 30, lines, PAD_MAX_LINES), 4);
  CHECK_EQ(lines[0].n, 5);
  CHECK_EQ(wrap_text("", 30, lines, PAD_MAX_LINES), 0);
  for (char ch : std::string("ABCDEFGHIJKLMNOPQRSTUVWXYZ.-+"))
    CHECK(pad_glyph(ch) != nullptr);

  // Drawing stays inside the frame and inside the bands.
  for (auto [w, hgt] : {std::pair{128, 128}, std::pair{128, 64}, std::pair{64, 64}, std::pair{256, 64}}) {
    std::vector<uint8_t> f(w * hgt * 3 + 32, 0x55);
    const Prompt all{"HOLD PAIR BUTTON", "ON CONTROLLER", 500};
    draw_prompt(f.data(), w, hgt, all);
    int guard = 0;
    for (int i = 0; i < 32; i++)
      guard += f[w * hgt * 3 + i] != 0x55;
    CHECK_EQ(guard, 0);
    // Middle rows keep the picture.
    int touched = 0;
    for (int y = 32; y < hgt - 14; y++)
      for (int x = 0; x < w * 3; x++)
        touched += f[(y * w) * 3 + x] != 0x55;
    CHECK_EQ(touched, 0);
    // White pixels drawn at the top.
    int white = 0;
    for (int i = 0; i < w * 8 * 3; i += 3)
      white += f[i] == 0xFF && f[i + 1] == 0xFF && f[i + 2] == 0xFF;
    CHECK(white > 20);
  }
  // On 128x128 the prompt fits the 16 black rows.
  {
    std::vector<uint8_t> f(128 * 128 * 3, 0x55);
    draw_prompt(f.data(), 128, 128, choose_prompt(PadLink::SCANNING, false, 0, 0));
    int below = 0;
    for (int i = 16 * 128 * 3; i < 128 * 128 * 3; i++)
      below += f[i] != 0x55;
    CHECK_EQ(below, 0);
    std::vector<uint8_t> g(128 * 128 * 3, 0x55);
    draw_prompt(g.data(), 128, 128, Prompt{nullptr, nullptr, 1000});
    int above = 0;
    for (int i = 0; i < 112 * 128 * 3; i++)
      above += g[i] != 0x55;
    CHECK_EQ(above, 0);
    // Full bar reaches the right end.
    const uint8_t *px = &g[((128 - 3) * 128 + 123) * 3];
    CHECK_EQ(px[0], (PAD_BAR >> 16) & 0xFF);
    CHECK_EQ(px[2], PAD_BAR & 0xFF);
  }
  // Per layout: rows each prompt covers, short forms.
  {
    CHECK(strcmp(fit_prompt("HOLD PAIR BUTTON", 62), "HOLD PAIR") == 0);
    CHECK(strcmp(fit_prompt("HOLD PAIR BUTTON", 126), "HOLD PAIR BUTTON") == 0);
    CHECK(strcmp(fit_prompt("CONTROLLER LOST", 62), "PAD LOST") == 0);
    CHECK(strcmp(fit_prompt("CONTROLLER CONNECTED", 62), "CONNECTED") == 0);
    CHECK(strcmp(fit_prompt("HOLD TO QUIT", 62), "QUIT") == 0);
    CHECK(strcmp(fit_prompt("SHARP+DEEP", 62), "SHARP+DEEP") == 0);
    CHECK(fit_prompt(nullptr, 62) == nullptr);
    auto rows_used = [](int w, int hgt, const Prompt &p) {
      std::vector<uint8_t> f(w * hgt * 3, 0x55);
      draw_prompt(f.data(), w, hgt, p);
      int last = -1;
      for (int y = 0; y < hgt / 2; y++)
        for (int x = 0; x < w * 3; x++)
          if (f[(y * w) * 3 + x] != 0x55)
            last = y;
      return last + 1;
    };
    const Prompt pairing = choose_prompt(PadLink::SCANNING, false, 0, 0);
    const Prompt lost = choose_prompt(PadLink::LOST, true, 0, 0);
    const Prompt hello = choose_prompt(PadLink::CONNECTED, true, 0, 0);
    // Each message one line, both on one line when wide.
    CHECK_EQ(rows_used(64, 64, pairing), 16);
    CHECK_EQ(rows_used(128, 64, pairing), 16);
    CHECK_EQ(rows_used(192, 64, pairing), 8);
    CHECK_EQ(rows_used(256, 64, pairing), 8);
    for (int w : {64, 128, 192, 256}) {
      CHECK_EQ(rows_used(w, 64, lost), 8);
      CHECK_EQ(rows_used(w, 64, hello), 8);
      CHECK_EQ(rows_used(w, 64, choose_prompt(PadLink::CONNECTED, true, 9000, 0, "SHARP+DEEP")), 8);
    }
    // The band hugs the text: picture kept at the sides.
    std::vector<uint8_t> f(256 * 64 * 3, 0x55);
    draw_prompt(f.data(), 256, 64, lost);
    CHECK_EQ(f[(2 * 256 + 2) * 3], 0x55);
    CHECK_EQ(f[(2 * 256 + 128) * 3 + 1] != 0x55, true);
    // Quit bar label fits a single panel.
    std::vector<uint8_t> q(64 * 64 * 3, 0x55);
    draw_prompt(q.data(), 64, 64, Prompt{nullptr, nullptr, 500});
    int white = 0;
    for (int i = 0; i < 64 * 64 * 3; i += 3)
      white += q[i] == 0xFF && q[i + 1] == 0xFF && q[i + 2] == 0xFF;
    CHECK(white > 10);
    int above = 0;
    for (int i = 0; i < (64 - 14) * 64 * 3; i++)
      above += q[i] != 0x55;
    CHECK_EQ(above, 0);
  }

  // Changed runs: only differences are written, prev follows.
  {
    const int w = 16, hh = 3;
    std::vector<uint8_t> cur(w * hh * 3, 0), prev(w * hh * 3, 0);
    std::vector<std::array<int, 3>> runs;
    auto emit = [&](int x, int y, int len) { runs.push_back({x, y, len}); };
    CHECK_EQ(diff_runs(cur.data(), prev.data(), w, 0, hh, 2, emit), 0);
    CHECK(runs.empty());
    cur[(1 * w + 3) * 3] = 9;
    cur[(1 * w + 5) * 3 + 2] = 9;
    cur[(1 * w + 12) * 3 + 1] = 9;
    cur[(2 * w + 15) * 3] = 9;
    const int n = diff_runs(cur.data(), prev.data(), w, 0, hh, 2, emit);
    CHECK_EQ(runs.size(), 3);
    CHECK((runs[0] == std::array<int, 3>{3, 1, 3}));
    CHECK((runs[1] == std::array<int, 3>{12, 1, 1}));
    CHECK((runs[2] == std::array<int, 3>{15, 2, 1}));
    CHECK_EQ(n, 5);
    CHECK(cur == prev);
    runs.clear();
    CHECK_EQ(diff_runs(cur.data(), prev.data(), w, 0, hh, 2, emit), 0);
    CHECK(runs.empty());
    CHECK_EQ(refresh_rows(cur.data(), prev.data(), w, 1, 3, emit), 2 * w);
    CHECK_EQ(runs.size(), 2);
  }

  // Panel writer: simulated panel always equals the frame.
  {
    const int w = 37, hh = 23;
    std::vector<uint8_t> cur(w * hh * 3, 0), prev(w * hh * 3, 0), panel(w * hh * 3, 0x5A);
    auto emit = [&](int x, int y, int len) {
      CHECK(x >= 0 && len > 0 && x + len <= w && y >= 0 && y < hh);
      const size_t at = (static_cast<size_t>(y) * w + x) * 3;
      memcpy(panel.data() + at, cur.data() + at, static_cast<size_t>(len) * 3);
    };
    PanelWriter pw;
    unsigned seed = 11;
    auto rnd = [&]() {
      seed = seed * 1103515245u + 12345u;
      return seed >> 16;
    };
    int bad = 0;
    for (int step = 0; step < 3000; step++) {
      const unsigned kind = rnd() % 4;
      if (kind == 0)
        for (auto &c : cur)
          c = static_cast<uint8_t>(rnd());
      else if (kind == 1)
        for (int k = 0; k < 5; k++)
          cur[rnd() % cur.size()] ^= static_cast<uint8_t>(1 + rnd() % 255);
      else if (kind == 2)
        memset(cur.data() + (rnd() % hh) * w * 3, 0, static_cast<size_t>(w) * 3);
      const int n = pw.write(cur.data(), prev.data(), w, hh, emit);
      CHECK(n >= 0 && n <= w * hh + PanelWriter::REFRESH_ROWS * w);
      bad += panel != cur;
      bad += prev != cur;
    }
    CHECK_EQ(bad, 0);
    // Refresh rows rotate through every row.
    PanelWriter r;
    std::vector<int> seen(hh, 0);
    auto mark = [&](int, int y, int len) {
      if (len == w)
        seen[y]++;
    };
    for (int f = 0; f < 1 + (hh + PanelWriter::REFRESH_ROWS - 1) / PanelWriter::REFRESH_ROWS; f++)
      r.write(cur.data(), prev.data(), w, hh, mark);
    int missing = 0;
    for (int y = 0; y < hh; y++)
      missing += seen[y] < 2;
    CHECK_EQ(missing, 0);
  }

  // Fast scaler against the reference scaler.
  {
    std::vector<uint8_t> src(PD_SRC_W * PD_SRC_H), pal(768);
    unsigned seed = 3;
    for (auto &c : pal) {
      seed = seed * 1103515245u + 12345u;
      c = static_cast<uint8_t>(seed >> 16);
    }
    for (auto &c : src) {
      seed = seed * 1103515245u + 12345u;
      c = static_cast<uint8_t>(seed >> 16);
    }
    static FastScaler fs;
    static pd_scaler_t ref;
    for (auto [w, hgt] : {std::pair{128, 128}, std::pair{128, 64}, std::pair{64, 64}, std::pair{256, 64}}) {
      CHECK(fs.init(w, hgt));
      CHECK(pd_scaler_init(&ref, w, hgt));
      CHECK_EQ(fs.geometry().view_y, ref.view_y);
      CHECK_EQ(fs.geometry().view_x, ref.view_x);
      std::vector<uint8_t> a(w * hgt * 3, 0x77), b(w * hgt * 3);
      fs.set_palette(pal.data());
      fs.scale(src.data(), a.data());
      pd_scale(&ref, src.data(), pal.data(), b.data());
      int worst = 0, border = 0;
      double sum = 0;
      int cnt = 0;
      for (int y = 0; y < hgt; y++)
        for (int x = 0; x < w; x++) {
          const bool in = x >= ref.view_x && x < ref.view_x + ref.view_w && y >= ref.view_y &&
                          y < ref.view_y + ref.view_h;
          for (int c = 0; c < 3; c++) {
            const int i = (y * w + x) * 3 + c;
            if (!in) {
              border += a[i] != 0x77;
              continue;
            }
            const int d = std::abs(a[i] - b[i]);
            worst = d > worst ? d : worst;
            sum += d;
            cnt++;
          }
        }
      CHECK(worst <= 3);
      CHECK(sum / cnt < 0.6);
      CHECK_EQ(border, 0);
      // Flat colour stays exact.
      std::vector<uint8_t> flat(PD_SRC_W * PD_SRC_H, 200);
      fs.scale(flat.data(), a.data());
      int wrong = 0;
      for (int y = ref.view_y; y < ref.view_y + ref.view_h; y++)
        for (int x = ref.view_x; x < ref.view_x + ref.view_w; x++)
          for (int c = 0; c < 3; c++)
            wrong += a[(y * w + x) * 3 + c] != pal[200 * 3 + c];
      CHECK_EQ(wrong, 0);
    }
    // A palette change is picked up.
    std::vector<uint8_t> pal2(768, 0), out(128 * 128 * 3);
    CHECK(fs.init(128, 128));
    fs.set_palette(pal.data());
    pal2[200 * 3] = 255;
    fs.set_palette(pal2.data());
    std::vector<uint8_t> flat(PD_SRC_W * PD_SRC_H, 200);
    fs.scale(flat.data(), out.data());
    CHECK_EQ(out[(20 * 128 + 5) * 3], 255);
    CHECK_EQ(out[(20 * 128 + 5) * 3 + 1], 0);
  }

  return report("test_pad");
}
