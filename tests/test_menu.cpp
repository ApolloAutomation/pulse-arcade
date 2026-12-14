// Pulse Arcade
// Copyright (C) 2026 Apollo Automation
// SPDX-License-Identifier: GPL-3.0-or-later
//
// This program is free software: you can redistribute it and/or modify it
// under the terms of the GNU General Public License as published by the Free
// Software Foundation, either version 3 of the License, or (at your option)
// any later version. See the LICENSE file at the top of this project.
//
// Menu view: box building and source rectangle per layout.
#include <cstring>
#include <vector>

#include "check.h"
#include "pad_overlay.h"
#include "pd_picture.h"

using namespace arcade;

namespace {

// Patch sizes from the shipped game data.
struct Patch {
  int w, h, left, top;
};
constexpr Patch M_DOOM{159, 37, 13, -16}, M_SKULL{20, 19, 0, -1}, M_OPTTTL{90, 15, 0, 0},
    M_LOADG{98, 15, 0, 0}, M_LSLEFT{8, 14, 3, 11}, M_LSCNTR{8, 14, 3, 11}, M_LSRGHT{8, 14, 3, 11},
    M_THERML{6, 13, -2, 0}, M_THERMM{9, 13, 0, 0}, M_THERMR{6, 13, 0, 0}, M_THERMO{5, 11, -2, -1},
    M_GDLOW{33, 15, 26, 1}, M_MSGON{23, 15, 20, 1}, FONT{8, 7, 0, 0};

// As pd_menu_patch in pd_port.c.
void draw(pd_menu_collect_t *c, int x, int y, const Patch &p, int origin) {
  pd_rect_t r{x - p.left, y - p.top, x - p.left + p.w, y - p.top + p.h};
  r.x0 = r.x0 < 0 ? 0 : r.x0;
  r.y0 = r.y0 < 0 ? 0 : r.y0;
  r.x1 = r.x1 > 320 ? 320 : r.x1;
  r.y1 = r.y1 > 200 ? 200 : r.y1;
  pd_menu_add(c, &r, y, origin);
}

void skull(pd_menu_collect_t *c, int mx, int my, int on) { draw(c, mx - 32, my - 5 + on * 16, M_SKULL, my); }

pd_menu_box_t main_menu(int on) {
  pd_menu_collect_t c;
  pd_menu_reset(&c);
  draw(&c, 94, 2, M_DOOM, 64);
  const int widths[6] = {88, 78, 98, 98, 98, 98};
  for (int k = 0; k < 6; k++)
    draw(&c, 97, 64 + 16 * k, Patch{widths[k], 15, 0, 0}, 64);
  skull(&c, 97, 64, on);
  pd_menu_box_t m;
  pd_menu_list(&c, 64, 6, on, &m);
  return m;
}

void thermo(pd_menu_collect_t *c, int x, int y, int width, int dot, int origin) {
  draw(c, x, y, M_THERML, origin);
  int xx = x + 8;
  for (int i = 0; i < width; i++, xx += 8)
    draw(c, xx, y, M_THERMM, origin);
  draw(c, xx, y, M_THERMR, origin);
  draw(c, x + 8 + dot * 8, y, M_THERMO, origin);
}

pd_menu_box_t options_menu(int on) {
  pd_menu_collect_t c;
  pd_menu_reset(&c);
  const int x = 60, y = 37;
  draw(&c, 108, 15, M_OPTTTL, y);
  draw(&c, x + 175, y + 16 * 2, M_GDLOW, y);
  draw(&c, x + 120, y + 16 * 1, M_MSGON, y);
  thermo(&c, x, y + 16 * 6, 10, 5, y);
  thermo(&c, x, y + 16 * 4, 9, 7, y);
  const int widths[8] = {87, 96, 143, 112, 0, 182, 0, 131};
  const int tops[8] = {1, 1, 1, 1, 0, 1, 0, 0};
  for (int k = 0; k < 8; k++)
    if (widths[k] > 0)
      draw(&c, x, y + 16 * k, Patch{widths[k], 15, 0, tops[k]}, y);
  skull(&c, x, y, on);
  pd_menu_box_t m;
  pd_menu_list(&c, y, 8, on, &m);
  return m;
}

// Six slots: 26 border pieces and ten letters each.
pd_menu_box_t load_menu(int on, int *patches) {
  pd_menu_collect_t c;
  pd_menu_reset(&c);
  const int x = 80, y = 54;
  draw(&c, 72, 28, M_LOADG, y);
  for (int i = 0; i < 6; i++) {
    const int sy = y + 16 * i;
    draw(&c, x - 8, sy + 7, M_LSLEFT, y);
    int xx = x;
    for (int k = 0; k < 24; k++, xx += 8)
      draw(&c, xx, sy + 7, M_LSCNTR, y);
    draw(&c, xx, sy + 7, M_LSRGHT, y);
    for (int k = 0; k < 10; k++)
      draw(&c, x + 8 * k, sy, FONT, y);
  }
  skull(&c, x, y, on);
  *patches = c.patches;
  pd_menu_box_t m;
  pd_menu_list(&c, y, 6, on, &m);
  return m;
}

pd_menu_box_t quit_message() {
  pd_menu_collect_t c;
  pd_menu_reset(&c);
  draw(&c, 54, 86, Patch{213, 7, 0, 0}, PD_MENU_NO_ORIGIN);
  draw(&c, 60, 107, Patch{200, 7, 0, 0}, PD_MENU_NO_ORIGIN);
  pd_menu_box_t m;
  pd_menu_block(&c, PD_MENU_MESSAGE, PD_ASK_QUIT, &m);
  return m;
}

bool same(const pd_rect_t &a, int x0, int y0, int x1, int y1) {
  return a.x0 == x0 && a.y0 == y0 && a.x1 == x1 && a.y1 == y1;
}

struct Src {
  int x, y, w, h;  // in source pixels
};

struct Case {
  const char *name;
  pd_menu_box_t box;
  int scale[5];  // expected, one per layout, 1/64
  Src src[5];    // expected, one per layout
};

constexpr int OUT[5][2] = {{128, 128}, {64, 64}, {128, 64}, {192, 64}, {256, 64}};

// Whole span inside or none of it.
bool whole_or_none(int a0, int a1, int y0, int y1) { return (a0 >= y0 && a1 <= y1) || a1 <= y0 || a0 >= y1; }

}  // namespace

int main() {
  // Box building, as the engine reports it.
  {
    const pd_menu_box_t m = main_menu(0);
    CHECK_EQ(m.kind, PD_MENU_LIST);
    CHECK(same(m.all, 65, 18, 240, 159));
    CHECK(same(m.items, 65, 60, 195, 159));
    CHECK(m.focus_y0 == 60 && m.focus_y1 == 79);
    CHECK(m.rows == 6 && m.on == 0 && m.row_y0 == 64 && m.row_h == 15 && m.title_y1 == 55);
    const pd_menu_box_t q = main_menu(5);
    CHECK(same(q.all, 65, 18, 240, 159) && same(q.items, 65, 60, 195, 159));
    CHECK(q.focus_y0 == 140 && q.focus_y1 == 159 && q.on == 5);
  }
  {
    const pd_menu_box_t m = options_menu(0);
    CHECK(same(m.all, 28, 15, 242, 164));
    CHECK(same(m.items, 28, 33, 242, 164));
    // Labels one row up or not; rows fill the pitch.
    CHECK(m.rows == 8 && m.row_y0 == 36 && m.row_h == 16 && m.title_y1 == 30);
  }
  {
    // More patches than any fixed list held.
    int patches = 0;
    const pd_menu_box_t m = load_menu(0, &patches);
    CHECK(patches > 200);
    CHECK(same(m.all, 48, 28, 277, 149));
    CHECK(same(m.items, 48, 50, 277, 149));
    CHECK(m.focus_y0 == 50 && m.focus_y1 == 69);
    CHECK(m.rows == 6 && m.row_y0 == 50 && m.row_h == 14 && m.title_y1 == 43);
  }
  {
    // Rows clamped; a bad selection drops rows.
    pd_menu_collect_t c;
    pd_menu_reset(&c);
    skull(&c, 97, 64, 0);
    pd_menu_box_t m;
    pd_menu_list(&c, 64, 500, 0, &m);
    CHECK_EQ(m.rows, PD_MENU_MAX_ROWS);
    pd_menu_list(&c, 64, -3, 0, &m);
    CHECK_EQ(m.rows, 1);
    pd_menu_list(&c, 64, 6, 9, &m);
    CHECK_EQ(m.rows, 0);
    CHECK_EQ(m.kind, PD_MENU_LIST);
    // Unknown origin: no rows, nothing taken as title.
    pd_menu_reset(&c);
    draw(&c, 94, 2, M_DOOM, PD_MENU_NO_ORIGIN);
    skull(&c, 97, 64, 0);
    pd_menu_list(&c, PD_MENU_NO_ORIGIN, 6, 0, &m);
    CHECK(m.rows == 0 && m.title_y1 == 0 && same(m.items, m.all.x0, m.all.y0, m.all.x1, m.all.y1));
    // Nothing drawn: no menu.
    pd_menu_reset(&c);
    pd_menu_list(&c, 64, 6, 0, &m);
    CHECK_EQ(m.kind, PD_MENU_NONE);
  }

  // Layouts: 128x128, 64x64, 128x64, 192x64, 256x64.
  int patches = 0;
  const Case cases[] = {
      {"main",
       main_menu(0),
       {60, 30, 60, 64, 64},
       {{62, 57, 136, 105}, {62, 57, 136, 105}, {62, 57, 136, 55}, {62, 57, 136, 55}, {62, 57, 136, 55}}},
      {"main at save",
       main_menu(3),
       {60, 30, 60, 64, 64},
       {{62, 57, 136, 105}, {62, 57, 136, 105}, {62, 96, 136, 66}, {62, 96, 136, 48}, {62, 96, 136, 48}}},
      {"main at quit",
       main_menu(5),
       {60, 30, 60, 64, 64},
       {{62, 57, 136, 105}, {62, 57, 136, 105}, {62, 96, 136, 66}, {62, 112, 136, 50}, {62, 112, 136, 50}}},
      {"options",
       options_menu(0),
       {37, 18, 37, 55, 64},
       {{25, 12, 220, 155}, {25, 12, 220, 155}, {25, 30, 220, 102}, {25, 30, 220, 70}, {25, 30, 220, 54}}},
      {"options at mouse",
       options_menu(5),
       {37, 18, 37, 55, 64},
       {{25, 12, 220, 155}, {25, 12, 220, 155}, {25, 68, 220, 99}, {25, 100, 220, 67}, {25, 100, 220, 48}}},
      {"load",
       load_menu(0, &patches),
       {34, 17, 34, 52, 64},
       {{45, 25, 235, 127}, {45, 25, 235, 127}, {45, 47, 235, 105}, {45, 47, 235, 66}, {45, 47, 235, 50}}},
      {"quit question",
       quit_message(),
       {37, 18, 37, 56, 64},
       {{51, 83, 219, 34}, {51, 83, 219, 34}, {51, 83, 219, 34}, {51, 83, 219, 34}, {51, 83, 219, 34}}},
  };
  for (const Case &c : cases)
    for (int l = 0; l < 5; l++) {
      const int w = OUT[l][0], h = OUT[l][1];
      ViewGeom g{};
      int s = 0;
      CHECK(menu_geometry(c.box, w, h, &g, &s));
      const Src got{g.src_x / PD_FP, g.src_y / PD_FP, g.src_w / PD_FP, g.src_h / PD_FP};
      const Src &want = c.src[l];
      if (s != c.scale[l] || got.x != want.x || got.y != want.y || got.w != want.w || got.h != want.h)
        std::fprintf(stderr, "%dx%d %s: scale %d source %d,%d %dx%d\n", w, h, c.name, s, got.x, got.y, got.w,
                     got.h);
      CHECK_EQ(s, c.scale[l]);
      CHECK(got.x == want.x && got.y == want.y && got.w == want.w && got.h == want.h);
      // Whole source pixels; the box alone, centred.
      CHECK(g.src_x % PD_FP == 0 && g.src_y % PD_FP == 0 && g.src_w % PD_FP == 0 && g.src_h % PD_FP == 0);
      CHECK(g.view_x >= 0 && g.view_y >= 0 && g.view_x + g.view_w <= w && g.view_y + g.view_h <= h);
      CHECK(std::abs(g.view_w - (got.w * s + 32) / 64) <= 0 && std::abs(g.view_h - (got.h * s + 32) / 64) <= 0);
      pd_scaler_t ps;
      CHECK(pd_scaler_init_rect(&ps, w, h, g.src_x, g.src_y, g.src_w, g.src_h, g.view_x, g.view_y, g.view_w,
                                g.view_h));
      const pd_menu_box_t &m = c.box;
      const int y0 = got.y, y1 = got.y + got.h;
      // Nothing outside the padded box.
      const pd_rect_t all = menu_pad(m.all);
      CHECK(got.x >= all.x0 && got.x + got.w <= all.x1 && y0 >= all.y0 && y1 <= all.y1);
      if (m.kind != PD_MENU_LIST) {
        CHECK(y0 <= m.all.y0 && y1 >= m.all.y1);
        continue;
      }
      // Items whole across; title whole or hidden.
      CHECK(got.x <= m.items.x0 && got.x + got.w >= m.items.x1);
      CHECK(whole_or_none(m.all.y0, m.title_y1, y0, y1));
      // Rows whole or hidden; the selection shown.
      int shown = 0;
      for (int k = 0; k < m.rows; k++) {
        const int r0 = m.row_y0 + k * MENU_LINE, r1 = r0 + m.row_h;
        CHECK(whole_or_none(r0, r1, y0, y1));
        shown += r0 >= y0 && r1 <= y1;
      }
      CHECK(shown >= (m.rows < MENU_SCROLL_ROWS ? m.rows : MENU_SCROLL_ROWS));
      CHECK(m.focus_y0 >= y0 && m.focus_y1 <= y1);
    }

  // Help pages and no menu keep the normal view.
  {
    ViewGeom g{};
    pd_menu_box_t m{};
    CHECK(!menu_geometry(m, 128, 128, &g));
    m.kind = PD_MENU_PAGE;
    m.all = m.items = pd_rect_t{0, 0, 320, 200};
    CHECK(!menu_geometry(m, 128, 128, &g));
  }

  // Unknown rows: the whole box, bars around it.
  {
    pd_menu_box_t m = main_menu(0);
    m.rows = 0;
    ViewGeom g{};
    int s = 0;
    CHECK(menu_geometry(m, 128, 64, &g, &s));
    CHECK(g.src_y == 15 * PD_FP && g.src_h == 147 * PD_FP);
  }

  // On, the same again, off: changes reported, saved view kept.
  {
    static Picture pic;
    const PanelDrive d = panel_drive(256, 32, 20000000, 60, 1, 64);
    std::vector<uint8_t> src(PD_SRC_W * PD_SRC_H, 7), pal(768, 0), f(256 * 64 * 3 + 16, 0x77);
    for (int k = 0; k < 768; k++)
      pal[k] = static_cast<uint8_t>(k);
    CHECK(pic.init(256, 64, d));
    CHECK(pic.set(PRESETS[2].p, View::TALL, 2));
    const pd_scaler_t before = pic.geometry();
    const pd_menu_box_t top = main_menu(0), quit = main_menu(5);
    CHECK(pic.set_menu(&top));
    CHECK(pic.menu());
    CHECK_EQ(pic.menu_scale_x64(), 64);
    CHECK(!pic.set_menu(&top));
    // Moving the selection scrolls: a change.
    CHECK(pic.set_menu(&quit));
    pic.render(src.data(), pal.data(), f.data());
    for (int k = 0; k < 16; k++)
      CHECK_EQ(f[256 * 64 * 3 + k], 0x77);
    CHECK(pic.view() == View::TALL);
    CHECK_EQ(pic.preset(), 2);
    CHECK_EQ(pic.blocks(), 11);
    // A preset change in the menu keeps the menu view.
    CHECK(pic.set(PRESETS[0].p, View::TALL, 0));
    CHECK(pic.menu());
    CHECK(pic.set_menu(nullptr));
    CHECK(!pic.menu());
    CHECK(!pic.set_menu(nullptr));
    const pd_scaler_t &after = pic.geometry();
    CHECK(after.src_x == before.src_x && after.src_y == before.src_y && after.src_w == before.src_w &&
          after.src_h == before.src_h && after.view_h == before.view_h);
  }

  // Questions as plain prompts that fit every layout.
  {
    Prompt base;
    base.top = "CONTROLLER CONNECTED";
    base.hold = 300;
    const Prompt q = ask_prompt(PD_ASK_QUIT, base);
    CHECK(strcmp(q.top, "QUIT GAME?") == 0);
    CHECK(strcmp(q.second, "Y=YES B=NO") == 0);
    CHECK_EQ(q.hold, 300);
    CHECK(text_px(static_cast<int>(strlen(q.top))) <= 62);
    CHECK(text_px(static_cast<int>(strlen(q.second))) <= 62);
    CHECK(pad_glyph('?') != nullptr && pad_glyph('=') != nullptr);
    const Prompt k = ask_prompt(PD_ASK_ANY_KEY, base);
    CHECK(strcmp(k.top, "PRESS A") == 0 && k.second == nullptr);
    const Prompt n = ask_prompt(PD_ASK_NONE, base);
    CHECK(n.top == base.top);
    for (int a = PD_ASK_QUIT; a <= PD_ASK_YES_NO; a++) {
      const Prompt p = ask_prompt(a, base);
      Line lines[PAD_MAX_LINES];
      CHECK(wrap_text(p.top, 62, lines, PAD_MAX_LINES) <= 2);
    }
  }

  // Link prompts and banners win over questions.
  {
    Prompt p = game_prompt(PD_ASK_QUIT, PadLink::CONNECTED, true, 9000, 0);
    CHECK(strcmp(p.top, "QUIT GAME?") == 0);
    p = game_prompt(PD_ASK_QUIT, PadLink::CONNECTED, true, 100, 0);
    CHECK(strcmp(p.top, "QUIT GAME?") == 0);
    p = game_prompt(PD_ASK_QUIT, PadLink::LOST, true, 9000, 0);
    CHECK(strcmp(p.top, "CONTROLLER LOST") == 0);
    p = game_prompt(PD_ASK_END_GAME, PadLink::PAIRING, false, 0, 0);
    CHECK(strcmp(p.top, "HOLD PAIR BUTTON") == 0 && strcmp(p.second, "PAIRING") == 0);
    p = game_prompt(PD_ASK_YES_NO, PadLink::SCANNING, true, 0, 0);
    CHECK(strcmp(p.top, "CONTROLLER LOST") == 0);
    p = game_prompt(PD_ASK_QUIT, PadLink::FAILED, false, 0, 0);
    CHECK(strcmp(p.top, "NO BLUETOOTH") == 0);
    p = game_prompt(PD_ASK_QUIT, PadLink::CONNECTED, true, 9000, 0, "VIVID");
    CHECK(strcmp(p.top, "VIVID") == 0 && p.second == nullptr);
    // Quit bar kept under a question.
    p = game_prompt(PD_ASK_QUIT, PadLink::CONNECTED, true, 9000, 400);
    CHECK(strcmp(p.top, "QUIT GAME?") == 0 && p.hold == 400);
    p = game_prompt(PD_ASK_NONE, PadLink::CONNECTED, true, 9000, 0);
    CHECK(p.top == nullptr);
  }

  return report("test_menu");
}
