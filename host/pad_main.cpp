// Pulse Arcade
// Copyright (C) 2026 Apollo Automation
// SPDX-License-Identifier: GPL-3.0-or-later
// Controller build on the host: scripted pad, PNG frames.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include "pad_blit.h"
#include "pad_overlay.h"
#include "pd_pad.h"
#include "pd_picture.h"
#include "pd_port.h"
#include "pd_scale.h"
#include "png.h"
#include "xbox_report.h"

extern "C" {
typedef struct {
  int gamestate, menu, demo, episode, map, health, weapon, kills, attacking;
  int x, y, angle;
  int ammo;
} host_player_t;
void host_exit_level(void);
void host_zero_info(void);
void host_player(host_player_t *o);
}

namespace {

using arcade::PadLink;

struct Step {
  uint32_t tic;
  pd_pad_state_t state;
  PadLink link;
  bool exit_level;
  std::string note;
};

uint32_t g_ms = 0;
std::string g_out = "out";
std::string g_prefix = "pad";
FILE *g_log = nullptr;
std::vector<Step> g_steps;
std::vector<uint32_t> g_dump_tics;
size_t g_step = 0, g_dump = 0;
pd_pad_state_t g_state{};
PadLink g_link = PadLink::SCANNING;
uint32_t g_connected_ms = 0;
bool g_ever = false;
pd_pad_hold_t g_hold{};

arcade::FastScaler g_fast;
pd_scaler_t g_ref;
// The panel's picture path, as on the device.
arcade::Picture g_pic;
arcade::PanelDrive g_drive{};
int g_brightness = 48;
const char *g_banner = nullptr;
uint32_t g_banner_ms = 0;
double g_t_pic = 0;
// Picture comparison: one frame per screen size.
uint32_t g_pic_at = 0;
int g_pic_stage = 0;
std::string g_pic_out;
std::vector<uint8_t> g_cap_a, g_cap_b, g_pal_a, g_pal_b;
uint32_t g_cap_tic_a = 0, g_cap_tic_b = 0;
// -1: the panel size's default.
int g_start_preset = -1;
int g_start_view = -1;
// g_panel is what the panel would show.
std::vector<uint8_t> g_frame, g_prev, g_ref_frame, g_panel;
arcade::PanelWriter g_writer;
uint64_t g_frames = 0, g_px_written = 0;
uint64_t g_frames_mark = 0, g_px_mark = 0;
double g_t_ref = 0, g_t_fast = 0, g_t_diff = 0;
int g_out_w = 128, g_out_h = 128;
// Simulated time each frame takes on the panel.
uint32_t g_frame_ms = 0;
uint32_t g_tic = 0;
// Dumped panel frames, for --sheet.
std::string g_sheet;
std::vector<std::vector<uint8_t>> g_sheet_frames;
std::vector<std::string> g_sheet_labels;
std::string g_note;

uint32_t host_ms() { return g_ms; }
void host_sleep(uint32_t ms) { g_ms += ms ? ms : 1; }

[[noreturn]] void host_fatal(const char *why, int code) {
  std::fprintf(stderr, "fatal: %s (%d)\n", why, code);
  if (g_log) {
    std::fprintf(g_log, "FATAL %s (%d)\n", why, code);
    std::fclose(g_log);
  }
  std::_Exit(code == 0 ? 3 : 2);
}

double now_s() {
  return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

const char *state_name(int gs, int demo) {
  if (gs == 3)
    return "title";
  if (gs == 0)
    return demo ? "demo" : "level";
  if (gs == 1)
    return "intermission";
  return "finale";
}

void write_picture_set();

// Same path as the panel: picture, prompt, changed runs.
void host_frame(const uint8_t *px, const uint8_t *pal) {
  double t0 = now_s();
  pd_scale(&g_ref, px, pal, g_ref_frame.data());
  double t1 = now_s();
  g_fast.set_palette(pal);
  g_fast.scale(px, g_ref_frame.data());
  double t1b = now_s();
  g_pic.set_page(pd_full_page() != 0);
  pd_menu_box_t menu;
  if (g_pic.set_menu(pd_menu_box(&menu) != PD_MENU_NONE ? &menu : nullptr)) {
    g_writer.repaint();
    if (g_log) {
      const pd_scaler_t &m = g_pic.geometry();
      std::fprintf(g_log,
                   "tic %u menu view %s: kind %d ask %d all %d,%d-%d,%d items %d,%d-%d,%d focus %d-%d rows %d on %d; source %.1f,%.1f "
                   "%.1fx%.1f at %.2fx, view %d,%d %dx%d\n",
                   g_tic, g_pic.menu() ? "on" : "off", menu.kind, menu.ask, menu.all.x0, menu.all.y0, menu.all.x1,
                   menu.all.y1, menu.items.x0, menu.items.y0, menu.items.x1, menu.items.y1, menu.focus_y0,
                   menu.focus_y1, menu.rows, menu.on, m.src_x / 1024.0, m.src_y / 1024.0, m.src_w / 1024.0, m.src_h / 1024.0,
                   g_pic.menu_scale_x64() / 64.0, m.view_x, m.view_y, m.view_w, m.view_h);
    }
  }
  g_pic.render(px, pal, g_frame.data());
  const pd_scaler_t &s = g_pic.geometry();
  // Borders as the device clears them.
  std::memset(g_frame.data(), 0, static_cast<size_t>(s.view_y) * g_out_w * 3);
  const int below = s.view_y + s.view_h;
  std::memset(g_frame.data() + static_cast<size_t>(below) * g_out_w * 3, 0,
              static_cast<size_t>(g_out_h - below) * g_out_w * 3);
  for (int y = s.view_y; y < below; y++) {
    uint8_t *row = g_frame.data() + static_cast<size_t>(y) * g_out_w * 3;
    std::memset(row, 0, static_cast<size_t>(s.view_x) * 3);
    std::memset(row + (s.view_x + s.view_w) * 3, 0, static_cast<size_t>(g_out_w - s.view_x - s.view_w) * 3);
  }
  const int hold = g_hold.held ? pd_pad_hold_update(&g_hold, 1, g_ms, PD_PAD_QUIT_HOLD_MS) : 0;
  const char *banner = g_banner != nullptr && g_ms - g_banner_ms < arcade::PAD_BANNER_MS ? g_banner : nullptr;
  const int ask = menu.kind == PD_MENU_MESSAGE ? menu.ask : PD_ASK_NONE;
  arcade::draw_prompt(g_frame.data(), g_out_w, g_out_h,
                      arcade::game_prompt(ask, g_link, g_ever, g_ms - g_connected_ms, hold, banner));
  double t2 = now_s();
  uint64_t n = 0;
  auto emit = [&](int x, int y, int len) {
    const size_t at = (static_cast<size_t>(y) * g_out_w + x) * 3;
    std::memcpy(g_panel.data() + at, g_frame.data() + at, static_cast<size_t>(len) * 3);
    n += len;
  };
  g_writer.write(g_frame.data(), g_prev.data(), g_out_w, g_out_h, emit);
  double t3 = now_s();
  if (g_panel != g_frame) {
    std::fprintf(stderr, "panel differs from the frame at tic %u\n", g_tic);
    if (g_log)
      std::fprintf(g_log, "PANEL MISMATCH tic %u\n", g_tic);
    std::_Exit(4);
  }
  g_t_ref += t1 - t0;
  g_t_fast += t1b - t1;
  g_t_pic += t2 - t1b;
  g_t_diff += t3 - t2;
  g_px_written += n;
  g_frames++;
  g_ms += g_frame_ms;

  // One frame for three views; the next for tall.
  if (g_pic_at != 0) {
    host_player_t p;
    host_player(&p);
    // Size 10 first, whatever the running view uses.
    if (g_pic_stage == 0 && g_tic >= g_pic_at && p.gamestate == 0 && !p.menu) {
      pd_set_view_size(10, 1);
      g_pic_stage = 1;
    } else if (g_pic_stage == 1) {
      g_pic_stage = 2;
    } else if (g_pic_stage == 2) {
      g_cap_a.assign(px, px + PD_SRC_W * PD_SRC_H);
      g_pal_a.assign(pal, pal + 768);
      g_cap_tic_a = g_tic;
      pd_set_view_size(11, 1);
      g_pic_stage = 3;
    } else if (g_pic_stage == 3) {
      g_pic_stage = 4;
    } else if (g_pic_stage == 4) {
      g_cap_b.assign(px, px + PD_SRC_W * PD_SRC_H);
      g_pal_b.assign(pal, pal + 768);
      g_cap_tic_b = g_tic;
      pd_set_view_size(g_pic.blocks(), 1);
      g_writer.repaint();
      g_pic_stage = 5;
      write_picture_set();
    }
  }

  if (g_dump < g_dump_tics.size() && g_tic >= g_dump_tics[g_dump]) {
    host_player_t p;
    host_player(&p);
    char name[512];
    std::snprintf(name, sizeof(name), "%s/%s-%02zu-tic%05u-%s-E%dM%d-%dx%d.png", g_out.c_str(), g_prefix.c_str(),
                  g_dump, g_tic, state_name(p.gamestate, p.demo), p.episode, p.map, g_out_w, g_out_h);
    host::write_png(name, g_panel.data(), g_out_w, g_out_h);
    if (!g_sheet.empty()) {
      g_sheet_frames.push_back(g_panel);
      // Sheet font: capitals only.
      std::string label = g_note;
      for (char &c : label)
        c = c >= 'a' && c <= 'z' ? static_cast<char>(c - 32) : c;
      g_sheet_labels.push_back(label);
    }
    std::vector<uint8_t> full(PD_SRC_W * PD_SRC_H * 3);
    for (int i = 0; i < PD_SRC_W * PD_SRC_H; i++)
      std::memcpy(&full[i * 3], pal + px[i] * 3, 3);
    std::snprintf(name, sizeof(name), "%s/%s-%02zu-tic%05u-320x200.png", g_out.c_str(), g_prefix.c_str(), g_dump,
                  g_tic);
    host::write_png(name, full.data(), PD_SRC_W, PD_SRC_H);
    std::fprintf(g_log,
                 "dump %02zu tic %u %s E%dM%d menu %d health %d weapon %d ammo %d kills %d pos %d,%d angle %d "
                 "link %s; panel pixels written since last dump %.1f%%\n",
                 g_dump, g_tic, state_name(p.gamestate, p.demo), p.episode, p.map, p.menu, p.health, p.weapon,
                 p.ammo, p.kills, p.x, p.y, p.angle, arcade::pad_link_name(g_link),
                 100.0 * (g_px_written - g_px_mark) /
                     (static_cast<double>(g_frames - g_frames_mark > 0 ? g_frames - g_frames_mark : 1) * g_out_w *
                      g_out_h));
    g_frames_mark = g_frames;
    g_px_mark = g_px_written;
    g_dump++;
  }
}

// File-name form of a preset or view name.
std::string slug(const char *name) {
  std::string out;
  for (const char *c = name; *c; c++)
    out += *c == '+' ? '-' : static_cast<char>(*c >= 'A' && *c <= 'Z' ? *c + 32 : *c);
  return out;
}

// Panel light as sRGB, relative to its white.
void emitted(const std::vector<uint8_t> &codes, const arcade::PanelDrive &t, std::vector<uint8_t> &out) {
  double e[256];
  arcade::panel_emission(t, e);
  uint8_t enc[256];
  for (int i = 0; i < 256; i++)
    enc[i] = static_cast<uint8_t>(arcade::srgb_encode(e[i]) * 255.0 + 0.5);
  out.resize(codes.size());
  for (size_t i = 0; i < codes.size(); i++)
    out[i] = enc[codes[i]];
}

struct Sheet {
  int cols, rows, tile_w, tile_h, scale, label;
  int w() const { return cols * (tile_w * scale + 4) + 4; }
  int h() const { return rows * (tile_h * scale + label + 4) + 4; }
  std::vector<uint8_t> px;
  void init() { px.assign(static_cast<size_t>(w()) * h() * 3, 40); }
  void put(int c, int r, const std::vector<uint8_t> &img, const char *text) {
    const int x0 = 4 + c * (tile_w * scale + 4), y0 = 4 + r * (tile_h * scale + label + 4);
    arcade::PadCanvas cv(px.data(), w(), h());
    cv.fill(x0, y0, tile_w * scale, label, 0x101010);
    cv.text(x0 + 2, y0 + (label - 7) / 2, text, static_cast<int>(std::strlen(text)), 0xFFFFFF);
    for (int y = 0; y < tile_h * scale; y++)
      for (int x = 0; x < tile_w * scale; x++)
        std::memcpy(&px[(static_cast<size_t>(y0 + label + y) * w() + x0 + x) * 3],
                    &img[(static_cast<size_t>(y / scale) * tile_w + x / scale) * 3], 3);
  }
};

double mean_lstar(const std::vector<uint8_t> &codes, const arcade::PanelDrive &t, const pd_scaler_t &g) {
  double e[256], sum = 0;
  arcade::panel_emission(t, e);
  int n = 0;
  for (int y = g.view_y; y < g.view_y + g.view_h; y++)
    for (int x = g.view_x; x < g.view_x + g.view_w; x++) {
      const uint8_t *p = &codes[(static_cast<size_t>(y) * g_out_w + x) * 3];
      sum += arcade::lstar(0.2126 * e[p[0]] + 0.7152 * e[p[1]] + 0.0722 * e[p[2]]);
      n++;
    }
  return n ? sum / n : 0;
}

// Mean emitted light per channel, 0..1, over the panel.
double mean_light(const std::vector<uint8_t> &codes, const arcade::PanelDrive &t) {
  double e[256], sum = 0;
  arcade::panel_emission(t, e);
  for (uint8_t c : codes)
    sum += e[c];
  return sum / codes.size();
}

// Neighbour L* differences: local contrast as emitted.
double edge_lstar(const std::vector<uint8_t> &codes, const arcade::PanelDrive &t, const pd_scaler_t &g) {
  double e[256], sum = 0;
  arcade::panel_emission(t, e);
  auto L = [&](int x, int y) {
    const uint8_t *p = &codes[(static_cast<size_t>(y) * g_out_w + x) * 3];
    return arcade::lstar(0.2126 * e[p[0]] + 0.7152 * e[p[1]] + 0.0722 * e[p[2]]);
  };
  int n = 0;
  for (int y = g.view_y; y < g.view_y + g.view_h; y++)
    for (int x = g.view_x; x + 1 < g.view_x + g.view_w; x++) {
      sum += std::fabs(L(x, y) - L(x + 1, y));
      n++;
    }
  return n ? sum / n : 0;
}

int distinct_levels(const std::vector<uint8_t> &codes, const arcade::PanelDrive &t) {
  double e[256];
  arcade::panel_emission(t, e);
  std::map<double, int> seen;
  for (uint8_t c : codes)
    seen[e[c]]++;
  return static_cast<int>(seen.size());
}

// Darkest non-black level the panel has.
double first_step_lstar(const arcade::PanelDrive &t) {
  double e[256];
  arcade::panel_emission(t, e);
  for (double v : e)
    if (v > 0)
      return arcade::lstar(v);
  return 0;
}

// Share of view pixels fully black, as emitted.
double black_share(const std::vector<uint8_t> &codes, const arcade::PanelDrive &t, const pd_scaler_t &g) {
  double e[256];
  arcade::panel_emission(t, e);
  int n = 0, black = 0;
  for (int y = g.view_y; y < g.view_y + g.view_h; y++)
    for (int x = g.view_x; x < g.view_x + g.view_w; x++) {
      const uint8_t *p = &codes[(static_cast<size_t>(y) * g_out_w + x) * 3];
      black += e[p[0]] == 0 && e[p[1]] == 0 && e[p[2]] == 0;
      n++;
    }
  return n ? static_cast<double>(black) / n : 0;
}

// L* of the darkest glowing channel level in use.
double darkest_lstar(const std::vector<uint8_t> &codes, const arcade::PanelDrive &t) {
  double e[256], lo = 2;
  arcade::panel_emission(t, e);
  for (uint8_t c : codes)
    if (e[c] > 0 && e[c] < lo)
      lo = e[c];
  return lo > 1 ? 0 : arcade::lstar(lo);
}

// Every preset and view of one engine frame, plus sheets.
void write_picture_set() {
  const std::string dir = g_pic_out;
  mkdir(dir.c_str(), 0755);
  FILE *log = std::fopen((dir + "/picture-run.txt").c_str(), "w");
  if (!log)
    return;
  std::fprintf(log,
               "frame: tic %u (screen size 10) and tic %u (size 11, full-height views); panel %dx%d, low bit planes "
               "shown once: %d, brightness %u, light levels %d\n",
               g_cap_tic_a, g_cap_tic_b, g_out_w, g_out_h, g_drive.t + 1, static_cast<unsigned>(g_drive.brightness),
               arcade::panel_level_count(g_drive));
  std::fprintf(log, "panel's darkest glowing step: L* %.2f\n", first_step_lstar(g_drive));
  Sheet sheet{arcade::VIEW_COUNT, arcade::PRESET_COUNT, g_out_w, g_out_h, 3, 14, {}};
  Sheet sheet_e = sheet;
  sheet.init();
  sheet_e.init();
  static arcade::Picture pic;
  pic.init(g_out_w, g_out_h, g_drive);
  std::vector<uint8_t> img(static_cast<size_t>(g_out_w) * g_out_h * 3), emi;
  for (int i = 0; i < arcade::PRESET_COUNT; i++)
    for (int v = 0; v < arcade::VIEW_COUNT; v++) {
      const arcade::View view = static_cast<arcade::View>(v);
      pic.set(arcade::PRESETS[i].p, view, i);
      const bool tall = pic.blocks() == 11;
      const uint8_t *src = tall ? g_cap_b.data() : g_cap_a.data();
      const uint8_t *pal = tall ? g_pal_b.data() : g_pal_a.data();
      std::fill(img.begin(), img.end(), 0);
      pic.render(src, pal, img.data());
      // Timing: many renders of the same frame.
      const int reps = 300;
      const double t0 = now_s();
      for (int k = 0; k < reps; k++)
        pic.render(src, pal, img.data());
      const double us = 1e6 * (now_s() - t0) / reps;
      std::fill(img.begin(), img.end(), 0);
      pic.render(src, pal, img.data());
      emitted(img, g_drive, emi);
      const std::string base = dir + "/" + slug(arcade::PRESETS[i].name) + "-" + slug(arcade::view_name(view));
      host::write_png((base + ".png").c_str(), img.data(), g_out_w, g_out_h);
      host::write_png((base + "-emitted.png").c_str(), emi.data(), g_out_w, g_out_h);
      char label[48];
      std::snprintf(label, sizeof(label), "%s %s", arcade::PRESETS[i].name, arcade::view_name(view));
      sheet.put(v, i, img, label);
      sheet_e.put(v, i, emi, label);
      std::fprintf(log,
                   "%-10s %-9s render %6.1f us on the host; emitted: mean light %.3f, mean L* %.1f, "
                   "neighbour L* step %.2f, distinct levels %d, black %.1f%%, darkest glow L* %.2f\n",
                   arcade::PRESETS[i].name, arcade::view_name(view), us, mean_light(img, g_drive),
                   mean_lstar(img, g_drive, pic.geometry()), edge_lstar(img, g_drive, pic.geometry()),
                   distinct_levels(img, g_drive), 100 * black_share(img, g_drive, pic.geometry()),
                   darkest_lstar(img, g_drive));
    }
  host::write_png((dir + "/contact.png").c_str(), sheet.px.data(), sheet.w(), sheet.h());
  host::write_png((dir + "/contact-emitted.png").c_str(), sheet_e.px.data(), sheet_e.w(), sheet_e.h());
  // This panel's default, alone and under each prompt.
  {
    using arcade::PadLink;
    using arcade::choose_prompt;
    const int dp = arcade::default_preset(g_out_w, g_out_h);
    const arcade::View dv = arcade::default_view(g_out_w, g_out_h);
    pic.set(arcade::PRESETS[dp].p, dv, dp);
    const bool tall = pic.blocks() == 11;
    std::vector<uint8_t> base(img.size(), 0);
    pic.render(tall ? g_cap_b.data() : g_cap_a.data(), tall ? g_pal_b.data() : g_pal_a.data(), base.data());
    emitted(base, g_drive, emi);
    host::write_png((dir + "/default.png").c_str(), base.data(), g_out_w, g_out_h);
    host::write_png((dir + "/default-emitted.png").c_str(), emi.data(), g_out_w, g_out_h);
    std::fprintf(log, "default for %dx%d: %s %s\n", g_out_w, g_out_h, arcade::PRESETS[dp].name,
                 arcade::view_name(dv));
    const struct {
      const char *label;
      arcade::Prompt pr;
    } cases[] = {
        {"NO PROMPT", arcade::Prompt{}},
        {"WAITING", choose_prompt(PadLink::SCANNING, false, 0, 0)},
        {"PAIRING", choose_prompt(PadLink::PAIRING, false, 0, 0)},
        {"CONNECTED", choose_prompt(PadLink::CONNECTED, true, 0, 0)},
        {"LOST", choose_prompt(PadLink::LOST, true, 0, 0)},
        {"PRESET NAME", choose_prompt(PadLink::CONNECTED, true, 60000, 0, "SHARP+DEEP")},
        {"VIEW NAME", choose_prompt(PadLink::CONNECTED, true, 60000, 0, "LETTERBOX")},
        {"QUIT BAR", choose_prompt(PadLink::CONNECTED, true, 60000, 600)},
        {"NO BLUETOOTH", choose_prompt(PadLink::FAILED, false, 0, 0)},
    };
    const int n = static_cast<int>(sizeof(cases) / sizeof(cases[0]));
    const int cols = g_out_w > g_out_h ? 3 : 5;
    Sheet ps{cols, (n + cols - 1) / cols, g_out_w, g_out_h, 3, 14, {}};
    ps.init();
    for (int k = 0; k < n; k++) {
      std::vector<uint8_t> f = base;
      arcade::draw_prompt(f.data(), g_out_w, g_out_h, cases[k].pr);
      emitted(f, g_drive, emi);
      ps.put(k % cols, k / cols, emi, cases[k].label);
    }
    host::write_png((dir + "/prompts-emitted.png").c_str(), ps.px.data(), ps.w(), ps.h());
  }
  // Averaging in gamma space against linear light.
  for (int lin = 0; lin < 2; lin++) {
    arcade::PictureParams p = arcade::PRESETS[1].p;
    p.linear = lin == 1;
    pic.set(p, arcade::View::LETTERBOX, -1);
    std::fill(img.begin(), img.end(), 0);
    pic.render(g_cap_a.data(), g_pal_a.data(), img.data());
    std::fprintf(log, "PUNCHY letterbox averaged in %s: mean light %.3f, neighbour L* step %.2f\n",
                 lin ? "linear light" : "gamma space", mean_light(img, g_drive),
                 edge_lstar(img, g_drive, pic.geometry()));
  }
  // The earlier reference and fast scalers, same frame.
  {
    const int reps = 300;
    std::vector<uint8_t> out(img.size());
    double t0 = now_s();
    for (int k = 0; k < reps; k++)
      pd_scale(&g_ref, g_cap_a.data(), g_pal_a.data(), out.data());
    const double ref_us = 1e6 * (now_s() - t0) / reps;
    t0 = now_s();
    for (int k = 0; k < reps; k++) {
      g_fast.set_palette(g_pal_a.data());
      g_fast.scale(g_cap_a.data(), out.data());
    }
    const double fast_us = 1e6 * (now_s() - t0) / reps;
    std::fprintf(log, "reference area scaler %.1f us, letterbox scaler with untouched colours %.1f us (host)\n", ref_us,
                 fast_us);
  }
  std::fclose(log);
  std::fprintf(g_log, "tic %u picture set written to %s\n", g_tic, dir.c_str());
}

uint32_t button_bit(const std::string &n) {
  static const std::map<std::string, uint32_t> m = {
      {"A", PD_BTN_A},       {"B", PD_BTN_B},       {"X", PD_BTN_X},         {"Y", PD_BTN_Y},
      {"LB", PD_BTN_LB},     {"RB", PD_BTN_RB},     {"VIEW", PD_BTN_VIEW},   {"MENU", PD_BTN_MENU},
      {"UP", PD_BTN_UP},     {"DOWN", PD_BTN_DOWN}, {"LEFT", PD_BTN_LEFT},   {"RIGHT", PD_BTN_RIGHT},
      {"GUIDE", PD_BTN_GUIDE}, {"SHARE", PD_BTN_SHARE},
  };
  auto it = m.find(n);
  return it == m.end() ? 0 : it->second;
}

PadLink link_of(const std::string &n) {
  if (n == "off")
    return PadLink::OFF;
  if (n == "scanning")
    return PadLink::SCANNING;
  if (n == "pairing")
    return PadLink::PAIRING;
  if (n == "connected")
    return PadLink::CONNECTED;
  if (n == "lost")
    return PadLink::LOST;
  return PadLink::SCANNING;
}

// Script line: tic, buttons, axes, link, exit, note.
bool load_script(const char *path) {
  FILE *f = std::fopen(path, "r");
  if (!f)
    return false;
  char line[512];
  PadLink link = PadLink::SCANNING;
  while (std::fgets(line, sizeof(line), f)) {
    std::string l = line;
    std::string note;
    if (auto h = l.find('#'); h != std::string::npos) {
      note = l.substr(h + 1);
      while (!note.empty() && (note.back() == '\n' || note.back() == ' '))
        note.pop_back();
      l = l.substr(0, h);
    }
    char *save = nullptr;
    std::vector<char> buf(l.begin(), l.end());
    buf.push_back('\0');
    char *tok = strtok_r(buf.data(), " \t\n", &save);
    if (!tok)
      continue;
    Step s{};
    s.tic = std::strtoul(tok, nullptr, 10);
    s.link = link;
    s.note = note;
    while ((tok = strtok_r(nullptr, " \t\n", &save))) {
      std::string t = tok;
      auto eq = t.find('=');
      if (t == "exit") {
        s.exit_level = true;
      } else if (eq != std::string::npos) {
        const std::string k = t.substr(0, eq), v = t.substr(eq + 1);
        const long n = std::strtol(v.c_str(), nullptr, 10);
        if (k == "lx")
          s.state.lx = static_cast<int16_t>(n);
        else if (k == "ly")
          s.state.ly = static_cast<int16_t>(n);
        else if (k == "rx")
          s.state.rx = static_cast<int16_t>(n);
        else if (k == "ry")
          s.state.ry = static_cast<int16_t>(n);
        else if (k == "lt")
          s.state.lt = static_cast<uint16_t>(n);
        else if (k == "rt")
          s.state.rt = static_cast<uint16_t>(n);
        else if (k == "link")
          s.link = link = link_of(v);
      } else if (uint32_t b = button_bit(t)) {
        s.state.buttons |= b;
      } else {
        std::fprintf(stderr, "%s: unknown token %s\n", path, tok);
        std::fclose(f);
        return false;
      }
    }
    g_steps.push_back(s);
  }
  std::fclose(f);
  return true;
}

// The dumped frames side by side, enlarged.
bool write_sheet() {
  const int n = static_cast<int>(g_sheet_frames.size());
  if (n == 0)
    return false;
  const int cols = n < 4 ? n : 4;
  const int scale = g_out_w > 128 ? 2 : (g_out_w > 64 ? 3 : 4);
  Sheet sheet{cols, (n + cols - 1) / cols, g_out_w, g_out_h, scale, 14, {}};
  sheet.init();
  for (int i = 0; i < n; i++)
    sheet.put(i % cols, i / cols, g_sheet_frames[i], g_sheet_labels[i].c_str());
  host::write_png(g_sheet.c_str(), sheet.px.data(), sheet.w(), sheet.h());
  return true;
}

int usage() {
  std::fprintf(stderr,
               "usage: doom_pad_host --wad FILE --script FILE [--out DIR] [--prefix NAME] [--tics N]\n"
               "                     [--dump TIC]... [--size WxH] [--frame-ms N] [--picture NAME] [--view NAME]\n"
               "                     [--picture-at TIC --picture-out DIR] [--brightness 1-255] [--sheet FILE]\n");
  return 64;
}

}

int main(int argc, char **argv) {
  const char *wad = nullptr, *script = nullptr;
  uint32_t tics = 3000;
  for (int i = 1; i < argc; i++) {
    const std::string a = argv[i];
    const bool more = i + 1 < argc;
    if (a == "--wad" && more)
      wad = argv[++i];
    else if (a == "--script" && more)
      script = argv[++i];
    else if (a == "--out" && more)
      g_out = argv[++i];
    else if (a == "--prefix" && more)
      g_prefix = argv[++i];
    else if (a == "--tics" && more)
      tics = std::strtoul(argv[++i], nullptr, 10);
    else if (a == "--dump" && more)
      g_dump_tics.push_back(std::strtoul(argv[++i], nullptr, 10));
    else if (a == "--picture" && more) {
      g_start_preset = arcade::preset_index(argv[++i]);
      if (g_start_preset < 0)
        return usage();
    } else if (a == "--view" && more) {
      g_start_view = arcade::view_index(argv[++i]);
      if (g_start_view < 0)
        return usage();
    } else if (a == "--picture-at" && more)
      g_pic_at = std::strtoul(argv[++i], nullptr, 10);
    else if (a == "--picture-out" && more)
      g_pic_out = argv[++i];
    else if (a == "--sheet" && more)
      g_sheet = argv[++i];
    else if (a == "--brightness" && more)
      g_brightness = std::atoi(argv[++i]);
    else if (a == "--frame-ms" && more)
      g_frame_ms = std::strtoul(argv[++i], nullptr, 10);
    else if (a == "--size" && more) {
      if (std::sscanf(argv[++i], "%dx%d", &g_out_w, &g_out_h) != 2)
        return usage();
    } else
      return usage();
  }
  if (!wad || !script || !load_script(script))
    return usage();
  if ((g_pic_at != 0 && g_pic_out.empty()) || g_brightness < 1 || g_brightness > 255)
    return usage();
  g_drive = arcade::panel_drive(g_out_w * g_out_h / 64, 32, 20000000, 60, 1, static_cast<uint8_t>(g_brightness));
  if (g_start_preset < 0)
    g_start_preset = arcade::default_preset(g_out_w, g_out_h);
  if (g_start_view < 0)
    g_start_view = static_cast<int>(arcade::default_view(g_out_w, g_out_h));
  if (!g_fast.init(g_out_w, g_out_h) || !pd_scaler_init(&g_ref, g_out_w, g_out_h) ||
      !g_pic.init(g_out_w, g_out_h, g_drive) ||
      !g_pic.set(arcade::PRESETS[g_start_preset].p, static_cast<arcade::View>(g_start_view), g_start_preset))
    return usage();
  g_frame.assign(static_cast<size_t>(g_out_w) * g_out_h * 3, 0);
  g_prev = g_frame;
  g_panel = g_frame;
  g_ref_frame = g_frame;

  const int fd = open(wad, O_RDONLY);
  struct stat sb {};
  if (fd < 0 || fstat(fd, &sb) != 0 || sb.st_size <= 0)
    return 66;
  void *map = mmap(nullptr, sb.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
  if (map == MAP_FAILED)
    return 66;
  mkdir(g_out.c_str(), 0755);
  const std::string log_path = g_out + "/" + g_prefix + "-run.txt";
  g_log = std::fopen(log_path.c_str(), "w");
  if (!g_log)
    return 73;

  pd_platform_t plat{};
  plat.ms = host_ms;
  plat.sleep_ms = host_sleep;
  plat.frame = host_frame;
  plat.fatal = host_fatal;
  plat.wad = static_cast<const uint8_t *>(map);
  plat.wad_size = static_cast<size_t>(sb.st_size);
  pd_set_platform(&plat);
  host_zero_info();
  pd_info_load();
  pd_options_t opts;
  pd_default_options(&opts);
  opts.blocks = g_pic.blocks();
  pd_start(&opts);
  pd_pad_init();

  std::string last;
  const double t_start = now_s();
  double t_engine = 0;
  for (;;) {
    pd_status_t st;
    pd_get_status(&st);
    g_tic = st.tics;
    if (g_tic >= tics)
      break;
    while (g_step < g_steps.size() && g_steps[g_step].tic <= g_tic) {
      const Step &s = g_steps[g_step++];
      g_state = s.state;
      if (s.link != g_link) {
        if (s.link == PadLink::CONNECTED) {
          g_connected_ms = g_ms;
          g_ever = true;
        }
        g_link = s.link;
      }
      if (s.exit_level)
        host_exit_level();
      if (!s.note.empty()) {
        std::fprintf(g_log, "tic %u script: %s\n", g_tic, s.note.c_str());
        g_note = s.note;
      }
    }
    const bool quit_down = g_link == PadLink::CONNECTED && (g_state.buttons & arcade::XBOX_QUIT_BUTTONS) != 0;
    pd_pad_hold_update(&g_hold, quit_down, g_ms, PD_PAD_QUIT_HOLD_MS);
    if (g_hold.fired) {
      std::fprintf(g_log, "tic %u View held %u ms: the panel would restart into Pulse\n", g_tic,
                   PD_PAD_QUIT_HOLD_MS);
      g_hold.fired = 0;
      g_hold.held = 0;
      g_state.buttons &= ~arcade::XBOX_QUIT_BUTTONS;
    }
    pd_pad_update(&g_state);
    int preset_steps = 0, view_steps = 0;
    pd_pad_take_picture(&preset_steps, &view_steps);
    if (preset_steps != 0 || view_steps != 0) {
      // As picture_cycle on the device.
      const int preset = arcade::cycle_index(g_pic.preset() >= 0 ? g_pic.preset() : 0, preset_steps,
                                             arcade::PRESET_COUNT);
      const arcade::View view = static_cast<arcade::View>(
          arcade::cycle_index(static_cast<int>(g_pic.view()), view_steps, arcade::VIEW_COUNT));
      g_pic.set(arcade::PRESETS[preset].p, view, preset);
      pd_set_view_size(g_pic.blocks(), 1);
      g_banner = view_steps != 0 ? arcade::view_name(view) : arcade::PRESETS[preset].name;
      g_banner_ms = g_ms;
      g_writer.repaint();
      std::fprintf(g_log, "tic %u picture %s view %s\n", g_tic, arcade::PRESETS[preset].name,
                   arcade::view_name(view));
    }
    const double a = now_s();
    pd_pad_tick();
    t_engine += now_s() - a;
    host_player_t p;
    host_player(&p);
    pd_pad_info_t info;
    pd_pad_get_info(&info);
    char key[160];
    std::snprintf(key, sizeof(key), "%s E%dM%d menu %d new_games %u exits_redirected %u",
                  state_name(p.gamestate, p.demo), p.episode, p.map, p.menu, info.new_games, info.exits_redirected);
    if (last != key) {
      std::fprintf(g_log, "tic %u %s\n", g_tic, key);
      last = key;
    }
  }
  const double wall = now_s() - t_start;
  const double engine_only = t_engine - g_t_ref - g_t_fast - g_t_pic - g_t_diff;
  std::fprintf(g_log,
               "%llu frames in %.3f s; per frame: engine %.1f us, reference scale %.1f us, untouched fast scale %.1f "
               "us, picture+prompt %.1f us, diff %.1f us; panel pixels written %.1f%% of a full write\n",
               (unsigned long long) g_frames, wall, 1e6 * engine_only / g_frames, 1e6 * g_t_ref / g_frames,
               1e6 * g_t_fast / g_frames, 1e6 * g_t_pic / g_frames, 1e6 * g_t_diff / g_frames,
               100.0 * g_px_written / (static_cast<double>(g_frames) * g_out_w * g_out_h));
  std::fclose(g_log);
  if (!g_sheet.empty() && !write_sheet())
    return 73;
  std::printf("done: %llu frames, log %s\n", (unsigned long long) g_frames, log_path.c_str());
  return 0;
}
