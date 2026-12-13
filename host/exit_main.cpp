// Pulse Arcade
// Copyright (C) 2026 Apollo Automation
// SPDX-License-Identifier: GPL-3.0-or-later
// Menu quit and save must end in the fatal hook.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include "pd_keys.h"
#include "pd_port.h"

namespace {

uint32_t g_ms = 0;
int g_expect = 0;

uint32_t host_ms() { return g_ms; }
void host_sleep(uint32_t ms) { g_ms += ms ? ms : 1; }
void host_frame(const uint8_t *, const uint8_t *) {}

[[noreturn]] void host_fatal(const char *why, int code) {
  const int got = code == 0 ? 1 : 2;
  std::printf("%s: fatal hook, %s (%d)\n", got == g_expect ? "PASS" : "FAIL", why, code);
  std::fflush(stdout);
  std::_Exit(got == g_expect ? 0 : 1);
}

void press(uint8_t key) {
  pd_key_event(key, 1);
  for (int i = 0; i < 3; i++)
    pd_tick();
  pd_key_event(key, 0);
  for (int i = 0; i < 3; i++)
    pd_tick();
}

}  // namespace

int main(int argc, char **argv) {
  if (argc != 3 || (std::strcmp(argv[2], "quit") != 0 && std::strcmp(argv[2], "save") != 0)) {
    std::fprintf(stderr, "usage: doom_exit WAD quit|save\n");
    return 64;
  }
  const int fd = open(argv[1], O_RDONLY);
  struct stat sb {};
  if (fd < 0 || fstat(fd, &sb) != 0 || sb.st_size <= 0)
    return 66;
  void *map = mmap(nullptr, sb.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
  if (map == MAP_FAILED)
    return 66;
  pd_platform_t plat{};
  plat.ms = host_ms;
  plat.sleep_ms = host_sleep;
  plat.frame = host_frame;
  plat.fatal = host_fatal;
  plat.wad = static_cast<const uint8_t *>(map);
  plat.wad_size = static_cast<size_t>(sb.st_size);
  pd_set_platform(&plat);
  pd_options_t opts;
  pd_default_options(&opts);
  pd_start(&opts);
  for (int i = 0; i < 200; i++)
    pd_tick();
  std::vector<uint8_t> keys;
  if (std::strcmp(argv[2], "quit") == 0) {
    g_expect = 1;
    keys = {PD_KEY_ESCAPE, PD_KEY_UP, PD_KEY_ENTER, 'y'};
  } else {
    g_expect = 2;
    // New game, then the save menu's first slot.
    keys = {PD_KEY_ESCAPE, PD_KEY_ENTER, PD_KEY_ENTER, PD_KEY_ENTER};
    for (uint8_t k : keys)
      press(k);
    for (int i = 0; i < 200; i++)
      pd_tick();
    keys = {PD_KEY_ESCAPE, PD_KEY_DOWN, PD_KEY_DOWN, PD_KEY_DOWN, PD_KEY_ENTER, PD_KEY_ENTER, 'a', PD_KEY_ENTER};
  }
  for (uint8_t k : keys)
    press(k);
  for (int i = 0; i < 2000; i++)
    pd_tick();
  std::printf("FAIL: %s did not reach the fatal hook\n", argv[2]);
  return 1;
}
