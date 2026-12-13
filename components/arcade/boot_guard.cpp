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
// Runs before ESPHome's app_main via -Wl,--wrap=app_main.
#include "boot_guard.h"

#include <atomic>
#include <cstring>

#include <esp_ota_ops.h>
#include <esp_partition.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <driver/gpio.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <nvs.h>
#include <nvs_flash.h>

#include "esphome/core/log.h"

#include "blackbox.h"
#include "pulse_settings.h"

namespace arcade {

static const char *const TAG = "arcade.boot";

static BootReport s_report;
// Read-only copy of the nvs partition entry.
static esp_partition_t s_nvs_ro;
static std::atomic<uint32_t> s_nvs_rw_downgraded{0};
static std::atomic<uint32_t> s_flash_writes_refused{0};
static std::atomic<uint32_t> s_mark_valid_refused{0};

const BootReport &boot_report() { return s_report; }

GuardCounters guard_counters() {
  return GuardCounters{s_nvs_rw_downgraded.load(), s_flash_writes_refused.load(), s_mark_valid_refused.load()};
}

const char *ota_state_name(int state) {
  switch (static_cast<uint32_t>(state)) {
    case ESP_OTA_IMG_NEW:
      return "new";
    case ESP_OTA_IMG_PENDING_VERIFY:
      return "pending_verify";
    case ESP_OTA_IMG_VALID:
      return "valid";
    case ESP_OTA_IMG_INVALID:
      return "invalid";
    case ESP_OTA_IMG_ABORTED:
      return "aborted";
    case ESP_OTA_IMG_UNDEFINED:
      return "undefined";
    default:
      return "unknown";
  }
}

static int state_of(const esp_partition_t *p) {
  esp_ota_img_states_t st;
  if (p == nullptr || esp_ota_get_state_partition(p, &st) != ESP_OK)
    return -1;
  return static_cast<int>(st);
}

static bool same(const esp_partition_t *a, const esp_partition_t *b) {
  return a != nullptr && b != nullptr && a->address == b->address;
}

// Exactly Pulse's table: two app slots, otadata, no factory.
static bool two_slot_table() {
  return esp_ota_get_app_partition_count() == 2 &&
         esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_FACTORY, nullptr) == nullptr &&
         esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_OTA, nullptr) != nullptr;
}

// Point the next boot at the other slot.
static void switch_back_or_restart() {
  if (!two_slot_table()) {
    bb_reason(BB_R_BOOT_TABLE, "partition table");
    esp_restart();
  }
  const esp_partition_t *running = esp_ota_get_running_partition();
  const esp_partition_t *next = esp_ota_get_next_update_partition(nullptr);
  if (running == nullptr || next == nullptr || same(running, next) || next->type != ESP_PARTITION_TYPE_APP) {
    bb_reason(BB_R_BOOT_SLOTS, "no other slot");
    esp_restart();
  }
  const esp_err_t err = esp_ota_set_boot_partition(next);
  if (err != ESP_OK || !same(esp_ota_get_boot_partition(), next)) {
    bb_error(err);
    bb_reason(BB_R_BOOT_SWITCH, "boot switch");
    esp_restart();
  }
  s_report.switched = true;
  s_report.err = err;
  s_report.at_us = esp_timer_get_time();
  copy_str(s_report.running, sizeof(s_report.running), running->label);
  copy_str(s_report.next, sizeof(s_report.next), next->label);
  s_report.running_state = state_of(running);
  s_report.next_state = state_of(next);
}

// NVS on a read-only partition: no repair writes either.
static void nvs_read_only_or_restart() {
  const esp_partition_t *p =
      esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_NVS, NVS_DEFAULT_PART_NAME);
  if (p == nullptr) {
    bb_reason(BB_R_NVS_PART, "no nvs partition");
    esp_restart();
  }
  s_nvs_ro = *p;
  s_nvs_ro.readonly = true;
  s_report.nvs_init_err = nvs_flash_init_partition_ptr(&s_nvs_ro);
  if (s_report.nvs_init_err != ESP_OK) {
    bb_error(s_report.nvs_init_err);
    bb_reason(BB_R_NVS_INIT, "nvs read-only mount");
    esp_restart();
  }
}

void restart_to_pulse(const char *why) {
  bb_reason(BB_R_RESTART_TO_PULSE, why);
  ESP_LOGW(TAG, "Restarting to Pulse: %s", why);
  // GPIO0 is a strapping pin; wait for release.
  for (int i = 0; i < 500 && gpio_get_level(GPIO_NUM_0) == 0; i++) {
    feed_guards();
    vTaskDelay(pdMS_TO_TICKS(20));
  }
  const esp_partition_t *running = esp_ota_get_running_partition();
  if (same(esp_ota_get_boot_partition(), running)) {
    const esp_partition_t *next = esp_ota_get_next_update_partition(nullptr);
    if (next != nullptr && !same(next, running))
      esp_ota_set_boot_partition(next);
  }
  esp_restart();
}

static bool otadata_partition(const esp_partition_t *p) {
  return p != nullptr && p->type == ESP_PARTITION_TYPE_DATA && p->subtype == ESP_PARTITION_SUBTYPE_DATA_OTA;
}

}

using arcade::otadata_partition;

extern "C" {

void __real_app_main(void);
esp_err_t __real_nvs_open(const char *name, nvs_open_mode_t mode, nvs_handle_t *out);
esp_err_t __real_nvs_open_from_partition(const char *part, const char *name, nvs_open_mode_t mode,
                                         nvs_handle_t *out);
esp_err_t __real_esp_partition_write(const esp_partition_t *p, size_t off, const void *src, size_t size);
esp_err_t __real_esp_partition_write_raw(const esp_partition_t *p, size_t off, const void *src, size_t size);
esp_err_t __real_esp_partition_erase_range(const esp_partition_t *p, size_t off, size_t size);

void __wrap_app_main(void) {
  arcade::bb_boot();
  arcade::switch_back_or_restart();
  arcade::bb_mark(arcade::BB_BOOT_SWITCHED);
  arcade::nvs_read_only_or_restart();
  arcade::bb_mark(arcade::BB_NVS_RO);
  __real_app_main();
}

// Never mark any image valid.
esp_err_t __wrap_esp_ota_mark_app_valid_cancel_rollback(void) {
  arcade::s_mark_valid_refused++;
  return ESP_OK;
}

// Every NVS handle is read-only.
esp_err_t __wrap_nvs_open(const char *name, nvs_open_mode_t mode, nvs_handle_t *out) {
  if (mode != NVS_READONLY)
    arcade::s_nvs_rw_downgraded++;
  return __real_nvs_open(name, NVS_READONLY, out);
}

esp_err_t __wrap_nvs_open_from_partition(const char *part, const char *name, nvs_open_mode_t mode,
                                         nvs_handle_t *out) {
  if (mode != NVS_READONLY)
    arcade::s_nvs_rw_downgraded++;
  return __real_nvs_open_from_partition(part, name, NVS_READONLY, out);
}

// An erase request restarts into Pulse instead.
esp_err_t __wrap_nvs_flash_erase(void) {
  arcade::bb_reason(arcade::BB_R_NVS_ERASE, "nvs_flash_erase");
  esp_restart();
}
esp_err_t __wrap_nvs_flash_erase_partition(const char *) {
  arcade::bb_reason(arcade::BB_R_NVS_ERASE, "nvs_flash_erase_partition");
  esp_restart();
}
esp_err_t __wrap_nvs_flash_erase_partition_ptr(const esp_partition_t *) {
  arcade::bb_reason(arcade::BB_R_NVS_ERASE, "nvs_flash_erase_partition_ptr");
  esp_restart();
}

// Flash writes only to otadata.
esp_err_t __wrap_esp_partition_write(const esp_partition_t *p, size_t off, const void *src, size_t size) {
  if (!otadata_partition(p)) {
    arcade::s_flash_writes_refused++;
    return ESP_ERR_NOT_ALLOWED;
  }
  return __real_esp_partition_write(p, off, src, size);
}

esp_err_t __wrap_esp_partition_write_raw(const esp_partition_t *p, size_t off, const void *src, size_t size) {
  if (!otadata_partition(p)) {
    arcade::s_flash_writes_refused++;
    return ESP_ERR_NOT_ALLOWED;
  }
  return __real_esp_partition_write_raw(p, off, src, size);
}

esp_err_t __wrap_esp_partition_erase_range(const esp_partition_t *p, size_t off, size_t size) {
  if (!otadata_partition(p)) {
    arcade::s_flash_writes_refused++;
    return ESP_ERR_NOT_ALLOWED;
  }
  return __real_esp_partition_erase_range(p, off, size);
}

}
