// Pulse Arcade
// Copyright (C) 2026 Apollo Automation
// SPDX-License-Identifier: GPL-3.0-or-later
// Headless host run: same engine and backend, frames to PNG.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include "pd_port.h"
#include "pd_scale.h"
#include "png.h"

namespace {

uint32_t g_ms = 0;
uint32_t g_tics_wanted = 2400;
int g_dumps_wanted = 12;
int g_dumped = 0;
uint32_t g_next_dump_tic = 0;
std::string g_out = "out";
std::string g_prefix = "frame";
bool g_full = false;
std::vector<pd_scaler_t> g_scalers;
std::vector<std::string> g_size_names;
std::vector<uint8_t> g_rgb;
FILE *g_log = nullptr;
uint32_t g_last_state = 0xFFFFFFFF;

// Virtual clock: rendering takes no time.
uint32_t host_ms() { return g_ms; }
void host_sleep(uint32_t ms) { g_ms += ms ? ms : 1; }

[[noreturn]] void host_fatal(const char *why, int code) {
  std::fprintf(stderr, "fatal: %s (%d)\n", why, code);
  std::_Exit(code == 0 ? 3 : 2);
}

void dump(const uint8_t *px, const uint8_t *pal, const pd_status_t &st) {
  char name[512];
  for (size_t i = 0; i < g_scalers.size(); i++) {
    const pd_scaler_t &s = g_scalers[i];
    g_rgb.resize(static_cast<size_t>(s.out_w) * s.out_h * 3);
    pd_scale(&s, px, pal, g_rgb.data());
    std::snprintf(name, sizeof(name), "%s/%s-%02d-tic%05u-%s-%s.png", g_out.c_str(), g_prefix.c_str(), g_dumped,
                  st.tics, pd_state_name(st.state), g_size_names[i].c_str());
    host::write_png(name, g_rgb.data(), s.out_w, s.out_h);
  }
  if (g_full) {
    std::vector<uint8_t> full(PD_SRC_W * PD_SRC_H * 3);
    for (int i = 0; i < PD_SRC_W * PD_SRC_H; i++)
      std::memcpy(&full[i * 3], pal + px[i] * 3, 3);
    std::snprintf(name, sizeof(name), "%s/%s-%02d-tic%05u-%s-320x200.png", g_out.c_str(), g_prefix.c_str(),
                  g_dumped, st.tics, pd_state_name(st.state));
    host::write_png(name, full.data(), PD_SRC_W, PD_SRC_H);
  }
  std::fprintf(g_log, "dump %02d tic %u state %s E%dM%d\n", g_dumped, st.tics, pd_state_name(st.state), st.episode,
               st.map);
  g_dumped++;
}

void host_frame(const uint8_t *px, const uint8_t *pal) {
  pd_status_t st;
  pd_get_status(&st);
  const uint32_t key = (uint32_t) st.state << 16 | (uint32_t) st.map << 8 | (uint32_t) st.demo_playing;
  if (key != g_last_state) {
    std::fprintf(g_log, "tic %u frame %u state %s demo %d E%dM%d\n", st.tics, st.frames, pd_state_name(st.state),
                 st.demo_playing, st.episode, st.map);
    g_last_state = key;
  }
  if (g_dumped < g_dumps_wanted && st.tics >= g_next_dump_tic) {
    dump(px, pal, st);
    g_next_dump_tic += g_tics_wanted / g_dumps_wanted;
  }
}

bool parse_size(const char *s, int *w, int *h) { return std::sscanf(s, "%dx%d", w, h) == 2; }

int usage() {
  std::fprintf(stderr,
               "usage: doom_host --wad FILE [--out DIR] [--tics N] [--dumps N] [--size WxH]...\n"
               "                 [--autoplay] [--mb N] [--full] [--prefix NAME] [--first-dump TIC]\n");
  return 64;
}

}  // namespace

int main(int argc, char **argv) {
  const char *wad = nullptr;
  pd_options_t opts;
  pd_default_options(&opts);
  std::vector<std::pair<int, int>> sizes;
  for (int i = 1; i < argc; i++) {
    const std::string a = argv[i];
    const bool more = i + 1 < argc;
    if (a == "--wad" && more)
      wad = argv[++i];
    else if (a == "--out" && more)
      g_out = argv[++i];
    else if (a == "--tics" && more)
      g_tics_wanted = std::strtoul(argv[++i], nullptr, 10);
    else if (a == "--dumps" && more)
      g_dumps_wanted = std::atoi(argv[++i]);
    else if (a == "--first-dump" && more)
      g_next_dump_tic = std::strtoul(argv[++i], nullptr, 10);
    else if (a == "--mb" && more)
      opts.zone_mb = std::atoi(argv[++i]);
    else if (a == "--prefix" && more)
      g_prefix = argv[++i];
    else if (a == "--autoplay")
      opts.autoplay = 1;
    else if (a == "--full")
      g_full = true;
    else if (a == "--size" && more) {
      int w, h;
      if (!parse_size(argv[++i], &w, &h))
        return usage();
      sizes.emplace_back(w, h);
    } else
      return usage();
  }
  if (wad == nullptr || g_dumps_wanted <= 0)
    return usage();
  if (sizes.empty())
    sizes.emplace_back(128, 128);
  for (auto [w, h] : sizes) {
    pd_scaler_t s;
    if (!pd_scaler_init(&s, w, h)) {
      std::fprintf(stderr, "unsupported size %dx%d\n", w, h);
      return 64;
    }
    g_scalers.push_back(s);
    g_size_names.push_back(std::to_string(w) + "x" + std::to_string(h));
  }

  // Read-only, so a WAD write faults as on the panel.
  const int fd = open(wad, O_RDONLY);
  struct stat sb {};
  if (fd < 0 || fstat(fd, &sb) != 0 || sb.st_size <= 0) {
    std::perror(wad);
    return 66;
  }
  void *map = mmap(nullptr, sb.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
  if (map == MAP_FAILED) {
    std::perror("mmap");
    return 66;
  }
  mkdir(g_out.c_str(), 0755);
  const std::string log_path = g_out + "/" + g_prefix + "-run.txt";
  g_log = std::fopen(log_path.c_str(), "w");
  if (g_log == nullptr) {
    std::perror(log_path.c_str());
    return 73;
  }

  pd_platform_t plat{};
  plat.ms = host_ms;
  plat.sleep_ms = host_sleep;
  plat.frame = host_frame;
  plat.fatal = host_fatal;
  plat.wad = static_cast<const uint8_t *>(map);
  plat.wad_size = static_cast<size_t>(sb.st_size);
  pd_set_platform(&plat);

  const auto t0 = std::chrono::steady_clock::now();
  pd_start(&opts);
  const auto t1 = std::chrono::steady_clock::now();
  pd_status_t st;
  uint32_t start_frames;
  pd_get_status(&st);
  start_frames = st.frames;
  for (;;) {
    pd_get_status(&st);
    if (st.tics >= g_tics_wanted)
      break;
    pd_tick();
  }
  const auto t2 = std::chrono::steady_clock::now();
  const double init_s = std::chrono::duration<double>(t1 - t0).count();
  const double run_s = std::chrono::duration<double>(t2 - t1).count();
  const double fps = (st.frames - start_frames) / (run_s > 0 ? run_s : 1e-9);
  std::fprintf(g_log, "init %.3f s; %u frames, %u tics in %.3f s wall: %.0f frames/s (host, pure engine)\n", init_s,
               st.frames, st.tics, run_s, fps);
  std::printf("init %.3f s; %u frames, %u tics in %.3f s wall: %.0f frames/s (host, pure engine)\n", init_s,
              st.frames, st.tics, run_s, fps);
  std::fclose(g_log);
  return 0;
}
