/*
 * Pulse Arcade
 * Copyright (C) 2026 Apollo Automation
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Parts follow Apollo Automation Pulse (MIT); see README.
 *
 * This program is free software: you can redistribute it and/or modify it
 * under the terms of the GNU General Public License as published by the Free
 * Software Foundation, either version 3 of the License, or (at your option)
 * any later version. See the LICENSE file at the top of this project.
 */
// Parsers for Pulse's saved NVS settings; host-testable.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace arcade {

// Pulse's NVS namespace and keys (decimal FNV-1 of each name).
constexpr const char *NVS_NAMESPACE = "esphome";
constexpr const char *KEY_WIFI_LIST = "1431954511";   // hash of gameday_wifi_list_v2
constexpr const char *KEY_WIFI_SETUP = "2124514165";  // hash of gameday_wifi_setup_v1
constexpr const char *KEY_WIFI_SLOT = "88491487";     // ESPHome slot, no networks
constexpr const char *KEY_LAYOUT = "1672464653";      // hash of panel_layout_v2
constexpr const char *KEY_LAYOUT_V1 = "2376976304";   // hash of panel_layout_cols_v1
constexpr const char *KEY_BRIGHTNESS = "4100859180";  // Pulse's Brightness number entity
constexpr const char *KEY_POWER = "283765355";        // hash of gameday_power_v1

constexpr uint32_t WIFI_SETUP_PENDING = 0x53455455;

// Pulse's power guard cap, and ours after brownouts.
constexpr uint8_t PULSE_POWER_CAP = 64;
constexpr uint8_t BROWNOUT_CAP = 32;
// PowerLog {u32 brownouts; u8 streak; u8 capped; u8 pad[2]}
constexpr size_t POWER_LOG_SIZE = 8;

// True when Pulse saw brownouts or capped brightness.
inline bool power_guarded(const uint8_t *blob, size_t len) {
  if (blob == nullptr || len != POWER_LOG_SIZE)
    return false;
  return blob[4] != 0 || blob[5] != 0;
}

inline uint8_t power_limited(uint8_t brightness, bool guarded) {
  const uint8_t cap = guarded ? BROWNOUT_CAP : PULSE_POWER_CAP;
  return brightness > cap ? cap : brightness;
}

constexpr size_t SSID_SIZE = 33;
constexpr size_t PASSWORD_SIZE = 65;
constexpr size_t MAX_NETWORKS = 5;
constexpr size_t NETWORK_SIZE = SSID_SIZE + PASSWORD_SIZE;
// sizeof(wifi_list::NetworkList): u32, u8, 5 x 98, padded to 4.
constexpr size_t LIST_COUNT_OFFSET = 4;
constexpr size_t LIST_NETS_OFFSET = 5;
constexpr size_t LIST_SIZE = 496;
constexpr size_t SLOT_SIZE = NETWORK_SIZE;

// Bounded copy that always terminates.
inline void copy_str(char *dst, size_t cap, const char *src) {
  const size_t n = strnlen(src, cap - 1);
  memcpy(dst, src, n);
  dst[n] = '\0';
}

struct Credential {
  char ssid[SSID_SIZE];
  char password[PASSWORD_SIZE];
};

struct Credentials {
  Credential items[MAX_NETWORKS + 1];
  size_t count{0};

  bool has(const char *ssid) const {
    for (size_t i = 0; i < count; i++)
      if (strncmp(items[i].ssid, ssid, SSID_SIZE) == 0)
        return true;
    return false;
  }
  bool add(const char *ssid, const char *password) {
    if (count >= MAX_NETWORKS + 1 || has(ssid))
      return false;
    Credential &c = items[count++];
    memset(&c, 0, sizeof(c));
    copy_str(c.ssid, SSID_SIZE, ssid);
    copy_str(c.password, PASSWORD_SIZE, password);
    return true;
  }
};

// Same test as Pulse's wifi_list::valid() for one entry.
inline bool network_ok(const uint8_t *net) {
  const char *ssid = reinterpret_cast<const char *>(net);
  const char *pw = ssid + SSID_SIZE;
  return ssid[0] != '\0' && ssid[SSID_SIZE - 1] == '\0' && pw[PASSWORD_SIZE - 1] == '\0';
}

// Pulse's saved list, most recent first. Returns networks added.
inline int parse_network_list(const uint8_t *blob, size_t len, Credentials &out) {
  if (blob == nullptr || len != LIST_SIZE)
    return -1;
  const uint8_t count = blob[LIST_COUNT_OFFSET];
  if (count > MAX_NETWORKS)
    return -1;
  for (size_t i = 0; i < count; i++)
    if (!network_ok(blob + LIST_NETS_OFFSET + i * NETWORK_SIZE))
      return -1;
  int added = 0;
  for (size_t i = 0; i < count; i++) {
    const uint8_t *net = blob + LIST_NETS_OFFSET + i * NETWORK_SIZE;
    const char *ssid = reinterpret_cast<const char *>(net);
    if (out.add(ssid, ssid + SSID_SIZE))
      added++;
  }
  return added;
}

// ESPHome's single slot; blank name means none.
inline bool parse_wifi_slot(const uint8_t *blob, size_t len, Credentials &out) {
  if (blob == nullptr || len != SLOT_SIZE || !network_ok(blob))
    return false;
  const char *ssid = reinterpret_cast<const char *>(blob);
  return out.add(ssid, ssid + SSID_SIZE);
}

inline bool wifi_setup_pending(const uint8_t *blob, size_t len) {
  if (blob == nullptr || len != sizeof(uint32_t))
    return false;
  uint32_t v;
  memcpy(&v, blob, sizeof(v));
  return v == WIFI_SETUP_PENDING;
}

enum Wiring : uint8_t { WIRING_FOLDED = 0, WIRING_UPRIGHT = 1, WIRING_TOP_FLIPPED = 2 };

struct Layout {
  uint8_t cols{1};
  uint8_t rows{1};
  uint8_t wiring{WIRING_FOLDED};
  // 2 = panel_layout_v2, 1 = v1 key, 0 = default
  uint8_t source{0};
};

// Pulse's panel_layouts::layout_ok with max_cols 4, max_rows 2.
inline bool layout_ok(int cols, int rows) {
  constexpr int max_cols = 4, max_rows = 2;
  if (rows == 1)
    return cols >= 1 && cols <= max_cols;
  return rows == 2 && rows <= max_rows && cols == 2 && cols * rows <= max_cols;
}

// Same fallbacks as PanelLayout::setup(), minus the save.
inline Layout parse_layout(const uint8_t *v2, size_t v2_len, const uint8_t *v1, size_t v1_len) {
  if (v2 != nullptr && v2_len == 4 && layout_ok(v2[0], v2[1]) && v2[2] < 3)
    return Layout{v2[0], v2[1], v2[2], 2};
  if (v1 != nullptr && v1_len == 1 && layout_ok(v1[0], 1))
    return Layout{v1[0], 1, WIRING_FOLDED, 1};
  return Layout{};
}

// Pulse stores a float 1..255; clamp into [lo, hi].
inline uint8_t parse_brightness(const uint8_t *blob, size_t len, uint8_t lo, uint8_t hi, uint8_t fallback) {
  float f = 0;
  if (blob == nullptr || len != sizeof(float))
    return fallback;
  memcpy(&f, blob, sizeof(f));
  if (!(f >= 1.0f && f <= 255.0f))
    return fallback;
  int v = static_cast<int>(f + 0.5f);
  if (v < lo)
    v = lo;
  if (v > hi)
    v = hi;
  return static_cast<uint8_t>(v);
}

// ESPHome's fnv1_hash, for checking the key constants.
inline uint32_t fnv1_hash(const char *s) {
  uint32_t h = 2166136261UL;
  for (; *s != '\0'; s++) {
    h *= 16777619UL;
    h ^= static_cast<uint8_t>(*s);
  }
  return h;
}

}
