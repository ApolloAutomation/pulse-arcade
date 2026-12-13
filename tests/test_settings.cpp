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
// Parsing Pulse's saved blobs, fixtures built from Pulse's own structs.
#include <cmath>
#include <cstring>
#include <vector>

#include <string>

#include "check.h"
#include "guard.h"
#include "layouts.h"
#include "network_list.h"
#include "pulse_settings.h"

using namespace arcade;

template<typename T> static std::vector<uint8_t> bytes_of(const T &v) {
  std::vector<uint8_t> b(sizeof(T));
  memcpy(b.data(), &v, sizeof(T));
  return b;
}

// ESPHome's SavedWifiSettings, as wifi_component.h declares it.
struct __attribute__((packed)) SavedWifiSettings {
  char ssid[33];
  char password[65];
};

// PanelLayout::Saved from Pulse's panel_layout.h.
struct PanelLayoutSaved {
  uint8_t cols, rows, wiring, reserved;
};

static void test_keys() {
  CHECK_EQ(fnv1_hash("gameday_wifi_list_v2"), 1431954511u);
  CHECK_EQ(fnv1_hash("gameday_wifi_setup_v1"), 2124514165u);
  CHECK_EQ(fnv1_hash("panel_layout_v2"), 1672464653u);
  CHECK_EQ(fnv1_hash("panel_layout_cols_v1"), 2376976304u);
  CHECK(strcmp(KEY_WIFI_LIST, "1431954511") == 0);
  CHECK(strcmp(KEY_LAYOUT, "1672464653") == 0);
}

static void test_network_list() {
  CHECK_EQ(sizeof(wifi_list::NetworkList), LIST_SIZE);
  CHECK_EQ(offsetof(wifi_list::NetworkList, count), LIST_COUNT_OFFSET);
  CHECK_EQ(offsetof(wifi_list::NetworkList, nets), LIST_NETS_OFFSET);
  CHECK_EQ(sizeof(SavedWifiSettings), SLOT_SIZE);

  wifi_list::NetworkList list;
  wifi_list::clear(list);
  wifi_list::put_front(list, "Example Home", "correct horse");
  wifi_list::put_front(list, "Example Cabin", "");
  wifi_list::put_front(list, "Example Shop", "battery staple");
  list.slot_hash = wifi_list::slot_hash("Example Shop", "battery staple");
  std::vector<uint8_t> blob = bytes_of(list);

  Credentials c;
  CHECK_EQ(parse_network_list(blob.data(), blob.size(), c), 3);
  CHECK_EQ(c.count, 3);
  CHECK(strcmp(c.items[0].ssid, "Example Shop") == 0);
  CHECK(strcmp(c.items[0].password, "battery staple") == 0);
  CHECK(strcmp(c.items[1].ssid, "Example Cabin") == 0);
  CHECK(c.items[1].password[0] == '\0');
  CHECK(strcmp(c.items[2].ssid, "Example Home") == 0);

  // ESPHome's slot: a duplicate is skipped, a new one appended.
  SavedWifiSettings slot{};
  strcpy(slot.ssid, "Example Home");
  strcpy(slot.password, "correct horse");
  std::vector<uint8_t> sb = bytes_of(slot);
  CHECK(!parse_wifi_slot(sb.data(), sb.size(), c));
  strcpy(slot.ssid, "Example Garage");
  sb = bytes_of(slot);
  CHECK(parse_wifi_slot(sb.data(), sb.size(), c));
  CHECK_EQ(c.count, 4);
  CHECK(strcmp(c.items[3].ssid, "Example Garage") == 0);

  // Blank slot is "none", as Pulse reads it.
  SavedWifiSettings blank{};
  std::vector<uint8_t> bb = bytes_of(blank);
  Credentials c2;
  CHECK(!parse_wifi_slot(bb.data(), bb.size(), c2));
  CHECK_EQ(c2.count, 0);

  // Full list, then longest legal name and password.
  wifi_list::NetworkList full;
  wifi_list::clear(full);
  const char *names[] = {"Example A", "Example B", "Example C", "Example D", "Example E", "Example F"};
  for (const char *n : names)
    wifi_list::put_front(full, n, "pw");
  CHECK_EQ(full.count, 5);
  Credentials c3;
  blob = bytes_of(full);
  CHECK_EQ(parse_network_list(blob.data(), blob.size(), c3), 5);
  CHECK(strcmp(c3.items[0].ssid, "Example F") == 0);
  CHECK(strcmp(c3.items[4].ssid, "Example B") == 0);

  wifi_list::NetworkList longest;
  wifi_list::clear(longest);
  const std::string ssid32(32, 'S'), pw64(64, 'p');
  wifi_list::put_front(longest, ssid32.c_str(), pw64.c_str());
  blob = bytes_of(longest);
  Credentials c4;
  CHECK_EQ(parse_network_list(blob.data(), blob.size(), c4), 1);
  CHECK_EQ(strlen(c4.items[0].ssid), 32);
  CHECK_EQ(strlen(c4.items[0].password), 64);

  // Rejected like Pulse's wifi_list::valid().
  blob = bytes_of(list);
  Credentials bad;
  CHECK_EQ(parse_network_list(blob.data(), blob.size() - 1, bad), -1);
  std::vector<uint8_t> b2 = blob;
  b2[LIST_COUNT_OFFSET] = 6;
  CHECK_EQ(parse_network_list(b2.data(), b2.size(), bad), -1);
  b2 = blob;
  b2[LIST_NETS_OFFSET + SSID_SIZE - 1] = 'X';
  CHECK_EQ(parse_network_list(b2.data(), b2.size(), bad), -1);
  b2 = blob;
  b2[LIST_NETS_OFFSET + NETWORK_SIZE] = 0;
  CHECK_EQ(parse_network_list(b2.data(), b2.size(), bad), -1);
  CHECK_EQ(bad.count, 0);
  wifi_list::NetworkList empty;
  wifi_list::clear(empty);
  blob = bytes_of(empty);
  CHECK_EQ(parse_network_list(blob.data(), blob.size(), bad), 0);
  CHECK(wifi_list::valid(empty));
}

static void test_setup_flag() {
  const uint32_t pending = 0x53455455, other = 0;
  std::vector<uint8_t> p = bytes_of(pending), o = bytes_of(other);
  CHECK(wifi_setup_pending(p.data(), p.size()));
  CHECK(!wifi_setup_pending(o.data(), o.size()));
  CHECK(!wifi_setup_pending(nullptr, 0));
}

static void test_layout() {
  for (int rows = 0; rows <= 3; rows++)
    for (int cols = 0; cols <= 5; cols++)
      CHECK_EQ(layout_ok(cols, rows), panel_layouts::layout_ok(cols, rows, 4, 2));

  const PanelLayoutSaved grid{2, 2, panel_layouts::WIRING_FOLDED, 0};
  std::vector<uint8_t> v2 = bytes_of(grid);
  Layout l = parse_layout(v2.data(), v2.size(), nullptr, 0);
  CHECK(l.cols == 2 && l.rows == 2 && l.wiring == 0 && l.source == 2);

  const PanelLayoutSaved flipped{2, 2, panel_layouts::WIRING_TOP_FLIPPED, 0};
  v2 = bytes_of(flipped);
  l = parse_layout(v2.data(), v2.size(), nullptr, 0);
  CHECK(l.wiring == 2);

  const PanelLayoutSaved wide{4, 1, panel_layouts::WIRING_UPRIGHT, 0};
  v2 = bytes_of(wide);
  l = parse_layout(v2.data(), v2.size(), nullptr, 0);
  CHECK(l.cols == 4 && l.rows == 1 && l.wiring == 1);

  // Invalid v2 falls back to v1, then to 1x1.
  const PanelLayoutSaved bad{3, 2, 0, 0};
  v2 = bytes_of(bad);
  const uint8_t v1[1] = {2};
  l = parse_layout(v2.data(), v2.size(), v1, 1);
  CHECK(l.cols == 2 && l.rows == 1 && l.source == 1);
  const PanelLayoutSaved bad_wiring{2, 2, 3, 0};
  v2 = bytes_of(bad_wiring);
  l = parse_layout(v2.data(), v2.size(), nullptr, 0);
  CHECK(l.cols == 1 && l.rows == 1 && l.source == 0);
  l = parse_layout(v2.data(), 3, nullptr, 0);
  CHECK(l.source == 0);
  const uint8_t v1_bad[1] = {5};
  l = parse_layout(nullptr, 0, v1_bad, 1);
  CHECK(l.cols == 1 && l.source == 0);
}

static void test_brightness() {
  auto b = [](float f) {
    std::vector<uint8_t> v = bytes_of(f);
    return parse_brightness(v.data(), v.size(), 16, 255, 128);
  };
  CHECK_EQ(b(200.0f), 200);
  CHECK_EQ(b(128.0f), 128);
  CHECK_EQ(b(254.6f), 255);
  CHECK_EQ(b(5.0f), 16);
  CHECK_EQ(b(1.0f), 16);
  CHECK_EQ(b(0.0f), 128);
  CHECK_EQ(b(300.0f), 128);
  CHECK_EQ(b(NAN), 128);
  CHECK_EQ(b(-4.0f), 128);
  CHECK_EQ(parse_brightness(nullptr, 0, 16, 255, 128), 128);
  const uint8_t two[2] = {1, 2};
  CHECK_EQ(parse_brightness(two, 2, 16, 255, 128), 128);
  std::vector<uint8_t> v = bytes_of(250.0f);
  CHECK_EQ(parse_brightness(v.data(), v.size(), 16, 200, 128), 200);
}

static void test_power() {
  CHECK_EQ(fnv1_hash("gameday_power_v1"), 283765355u);
  CHECK(std::string(KEY_POWER) == std::to_string(fnv1_hash("gameday_power_v1")));
  CHECK_EQ(sizeof(espn::PowerLog), POWER_LOG_SIZE);
  // Fixtures from Pulse's own power log logic.
  espn::PowerLog log{};
  CHECK(!power_guarded(nullptr, 0));
  CHECK(!power_guarded(bytes_of(log).data(), POWER_LOG_SIZE));
  log.brownouts = 7;
  CHECK(!power_guarded(bytes_of(log).data(), POWER_LOG_SIZE));
  espn::power_log_start(log, true);
  CHECK_EQ(log.capped, 0);
  CHECK(power_guarded(bytes_of(log).data(), POWER_LOG_SIZE));
  espn::power_log_start(log, true);
  CHECK_EQ(log.capped, 1);
  espn::power_log_settled(log);
  CHECK(power_guarded(bytes_of(log).data(), POWER_LOG_SIZE));
  espn::power_log_clear(log);
  CHECK(!power_guarded(bytes_of(log).data(), POWER_LOG_SIZE));
  CHECK(!power_guarded(bytes_of(log).data(), POWER_LOG_SIZE - 1));
  CHECK_EQ(PULSE_POWER_CAP, espn::kPowerCap);
  CHECK_EQ(power_limited(255, false), 64);
  CHECK_EQ(power_limited(40, false), 40);
  CHECK_EQ(power_limited(255, true), 32);
  CHECK_EQ(power_limited(20, true), 20);
}

int main() {
  test_keys();
  test_network_list();
  test_setup_flag();
  test_layout();
  test_brightness();
  test_power();
  return report("test_settings");
}
