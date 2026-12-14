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
// Controller prompts drawn over the game picture. Host-testable.
#pragma once

#include <cstdint>
#include <cstring>

#include "pd_menu.h"

namespace arcade {

// Link states shown by the prompts.
enum class PadLink : uint8_t { OFF, STARTING, SCANNING, CONNECTING, PAIRING, CONNECTED, LOST, FAILED };

inline const char *pad_link_name(PadLink l) {
  switch (l) {
    case PadLink::STARTING:
      return "starting";
    case PadLink::SCANNING:
      return "scanning";
    case PadLink::CONNECTING:
      return "connecting";
    case PadLink::PAIRING:
      return "pairing";
    case PadLink::CONNECTED:
      return "connected";
    case PadLink::LOST:
      return "lost";
    case PadLink::FAILED:
      return "failed";
    default:
      return "off";
  }
}

// 5x7 glyphs, one byte per row, bit 4 leftmost.
struct PadGlyph {
  char ch;
  uint8_t rows[7];
};
constexpr PadGlyph PAD_FONT[] = {
    {'A', {0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11}}, {'B', {0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E}},
    {'C', {0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E}}, {'D', {0x1C, 0x12, 0x11, 0x11, 0x11, 0x12, 0x1C}},
    {'E', {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F}}, {'F', {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10}},
    {'G', {0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F}}, {'H', {0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11}},
    {'I', {0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E}}, {'J', {0x07, 0x02, 0x02, 0x02, 0x02, 0x12, 0x0C}},
    {'K', {0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11}}, {'L', {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F}},
    {'M', {0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11}}, {'N', {0x11, 0x11, 0x19, 0x15, 0x13, 0x11, 0x11}},
    {'O', {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}}, {'P', {0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10}},
    {'Q', {0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D}}, {'R', {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11}},
    {'S', {0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E}}, {'T', {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04}},
    {'U', {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}}, {'V', {0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04}},
    {'W', {0x11, 0x11, 0x11, 0x15, 0x15, 0x15, 0x0A}}, {'X', {0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11}},
    {'Y', {0x11, 0x11, 0x11, 0x0A, 0x04, 0x04, 0x04}}, {'Z', {0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F}},
    {'.', {0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C}}, {'-', {0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00}},
    {'+', {0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00}}, {'?', {0x0E, 0x11, 0x01, 0x02, 0x04, 0x00, 0x04}},
    {'=', {0x00, 0x00, 0x1F, 0x00, 0x1F, 0x00, 0x00}},
};

inline const PadGlyph *pad_glyph(char c) {
  for (const PadGlyph &g : PAD_FONT)
    if (g.ch == c)
      return &g;
  return nullptr;
}

constexpr int PAD_GLYPH_W = 6;
constexpr int PAD_LINE_H = 8;
constexpr int PAD_MAX_LINES = 4;
constexpr uint32_t PAD_TEXT = 0xFFFFFF;
constexpr uint32_t PAD_TEXT_DIM = 0xFFC000;
constexpr uint32_t PAD_BAR = 0x30C0FF;
constexpr uint32_t PAD_BAR_BACK = 0x202020;
constexpr uint32_t PAD_CONNECTED_MS = 2000;
// Picture or view name after Y or X.
constexpr uint32_t PAD_BANNER_MS = 1500;

struct Prompt {
  const char *top{nullptr};    // main message line
  const char *second{nullptr}; // smaller hint below
  int hold{-1};                // quit bar 0..1000, -1 none
};

// Which prompt shows, from the link and the hold timer.
inline Prompt choose_prompt(PadLink link, bool ever_connected, uint32_t ms_since_connect, int hold,
                            const char *banner = nullptr) {
  Prompt p;
  if (hold > 0)
    p.hold = hold;
  switch (link) {
    case PadLink::FAILED:
      p.top = "NO BLUETOOTH";
      break;
    case PadLink::CONNECTED:
      if (ms_since_connect < PAD_CONNECTED_MS)
        p.top = "CONTROLLER CONNECTED";
      break;
    case PadLink::OFF:
      break;
    default:
      if (ever_connected) {
        p.top = "CONTROLLER LOST";
      } else {
        p.top = "HOLD PAIR BUTTON";
        p.second = (link == PadLink::CONNECTING || link == PadLink::PAIRING) ? "PAIRING" : "ON CONTROLLER";
      }
      break;
  }
  if (banner != nullptr) {
    if (p.top == nullptr)
      p.top = banner;
    else
      p.second = banner;
  }
  return p;
}

// Plain line for the game's question boxes.
inline Prompt ask_prompt(int ask, const Prompt &base) {
  Prompt p;
  p.hold = base.hold;
  switch (ask) {
    case PD_ASK_QUIT:
      p.top = "QUIT GAME?";
      break;
    case PD_ASK_END_GAME:
      p.top = "END GAME?";
      break;
    case PD_ASK_NIGHTMARE:
      p.top = "NIGHTMARE?";
      break;
    case PD_ASK_YES_NO:
      p.top = "ARE YOU SURE?";
      break;
    case PD_ASK_ANY_KEY:
      p.top = "PRESS A";
      return p;
    default:
      return base;
  }
  p.second = "Y=YES B=NO";
  return p;
}

// Question only while connected and no banner is due.
inline Prompt game_prompt(int ask, PadLink link, bool ever_connected, uint32_t ms_since_connect, int hold,
                          const char *banner = nullptr) {
  const Prompt base = choose_prompt(link, ever_connected, ms_since_connect, hold, banner);
  if (link != PadLink::CONNECTED || banner != nullptr)
    return base;
  return ask_prompt(ask, base);
}

class PadCanvas {
 public:
  PadCanvas(uint8_t *buf, int w, int h) : buf_(buf), w_(w), h_(h) {}

  void fill(int x, int y, int w, int h, uint32_t rgb) {
    for (int j = y < 0 ? 0 : y; j < y + h && j < h_; j++)
      for (int i = x < 0 ? 0 : x; i < x + w && i < w_; i++) {
        uint8_t *p = buf_ + (static_cast<size_t>(j) * w_ + i) * 3;
        p[0] = (rgb >> 16) & 0xFF;
        p[1] = (rgb >> 8) & 0xFF;
        p[2] = rgb & 0xFF;
      }
  }

  void text(int x, int y, const char *s, int n, uint32_t rgb) {
    for (int k = 0; k < n; k++, x += PAD_GLYPH_W) {
      const PadGlyph *g = pad_glyph(s[k]);
      if (g == nullptr)
        continue;
      for (int r = 0; r < 7; r++)
        for (int c = 0; c < 5; c++)
          if (g->rows[r] & (0x10 >> c))
            fill(x + c, y + r, 1, 1, rgb);
    }
  }

  int width() const { return w_; }
  int height() const { return h_; }

 private:
  uint8_t *buf_;
  int w_, h_;
};

struct Line {
  const char *s;
  int n;
};

inline int text_px(int n) { return n > 0 ? n * PAD_GLYPH_W - 1 : 0; }

// Greedy word wrap to max_px; returns the line count.
inline int wrap_text(const char *s, int max_px, Line *out, int cap) {
  const int fit = (max_px + 1) / PAD_GLYPH_W;
  int count = 0;
  const char *p = s;
  while (*p != '\0' && count < cap) {
    while (*p == ' ')
      p++;
    if (*p == '\0')
      break;
    const char *line = p, *end = nullptr, *q = p;
    while (*q != '\0') {
      const char *we = q;
      while (*we != '\0' && *we != ' ')
        we++;
      if (text_px(static_cast<int>(we - line)) > max_px)
        break;
      end = we;
      q = we;
      while (*q == ' ')
        q++;
    }
    // A word wider than the panel is cut.
    if (end == nullptr) {
      end = line;
      while (*end != '\0' && *end != ' ' && end - line < fit)
        end++;
    }
    out[count++] = Line{line, static_cast<int>(end - line)};
    p = end;
  }
  return count;
}

// Shorter wording for prompts too wide for one line.
struct PadShort {
  const char *full;
  const char *brief;
};
constexpr PadShort PAD_SHORT[] = {
    {"HOLD PAIR BUTTON", "HOLD PAIR"}, {"ON CONTROLLER", "ON PAD"}, {"CONTROLLER CONNECTED", "CONNECTED"},
    {"CONTROLLER LOST", "PAD LOST"},   {"HOLD TO QUIT", "QUIT"},
};

// Full text if it fits, else its short form.
inline const char *fit_prompt(const char *s, int max_px) {
  if (s == nullptr || text_px(static_cast<int>(strlen(s))) <= max_px)
    return s;
  for (const PadShort &p : PAD_SHORT)
    if (strcmp(p.full, s) == 0)
      return p.brief;
  return s;
}

// Black margin around prompt text, panel pixels.
constexpr int PAD_BAND_PAD = 3;

// One line on a black band hugging the text.
inline void draw_band_line(PadCanvas &c, int y, const Line *parts, const uint32_t *colours, int count) {
  int px = 0;
  for (int i = 0; i < count; i++)
    px += text_px(parts[i].n) + (i > 0 ? 2 * PAD_GLYPH_W + 1 : 0);
  const int x0 = (c.width() - px) / 2;
  c.fill(x0 - PAD_BAND_PAD, y, px + 2 * PAD_BAND_PAD, PAD_LINE_H, 0);
  int x = x0;
  for (int i = 0; i < count; i++) {
    c.text(x, y, parts[i].s, parts[i].n, colours[i]);
    x += text_px(parts[i].n) + 2 * PAD_GLYPH_W + 1;
  }
}

// Text in black top bands; bar at bottom.
inline void draw_prompt(uint8_t *rgb, int w, int h, const Prompt &pr) {
  PadCanvas c(rgb, w, h);
  // Wide panels: both messages on one line.
  if (pr.top != nullptr && pr.second != nullptr) {
    const int a = static_cast<int>(strlen(pr.top)), b = static_cast<int>(strlen(pr.second));
    if (text_px(a + 2 + b) <= w - 2 * PAD_BAND_PAD) {
      const Line parts[2] = {{pr.top, a}, {pr.second, b}};
      const uint32_t cols[2] = {PAD_TEXT, PAD_TEXT_DIM};
      draw_band_line(c, 0, parts, cols, 2);
      Prompt rest;
      rest.hold = pr.hold;
      draw_prompt(rgb, w, h, rest);
      return;
    }
  }
  Line lines[PAD_MAX_LINES];
  uint32_t colours[PAD_MAX_LINES];
  int n = 0;
  if (pr.top != nullptr) {
    const int k = wrap_text(fit_prompt(pr.top, w - 2), w - 2, lines + n, PAD_MAX_LINES - n);
    for (int i = 0; i < k; i++)
      colours[n + i] = PAD_TEXT;
    n += k;
  }
  if (pr.second != nullptr && n < PAD_MAX_LINES) {
    const int k = wrap_text(fit_prompt(pr.second, w - 2), w - 2, lines + n, PAD_MAX_LINES - n);
    for (int i = 0; i < k; i++)
      colours[n + i] = PAD_TEXT_DIM;
    n += k;
  }
  for (int i = 0; i < n; i++)
    draw_band_line(c, i * PAD_LINE_H, &lines[i], &colours[i], 1);
  if (pr.hold >= 0) {
    const char *label = fit_prompt("HOLD TO QUIT", w - 2);
    Line l[2];
    const int k = wrap_text(label, w - 2, l, 1);
    const int bar_y = h - 5, text_y = h - 5 - PAD_LINE_H;
    c.fill(0, text_y - 1, w, h - text_y + 1, 0);
    if (k > 0)
      c.text((w - text_px(l[0].n)) / 2, text_y, l[0].s, l[0].n, PAD_TEXT);
    const int full = w - 8;
    c.fill(4, bar_y, full, 4, PAD_BAR_BACK);
    c.fill(4, bar_y, full * (pr.hold > 1000 ? 1000 : pr.hold) / 1000, 4, PAD_BAR);
  }
}

}
