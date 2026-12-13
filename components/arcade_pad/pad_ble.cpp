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
#include "pad_ble.h"

#ifdef USE_ARCADE_PAD

#include <atomic>
#include <cstdio>
#include <cstring>

#include <esp_bt.h>
#include <esp_heap_caps.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "host/ble_hs.h"
#include "host/ble_hs_adv.h"
#include "host/util/util.h"
#include "nimble/nimble_npl.h"
#include "nimble/nimble_port.h"

#include "esphome/components/arcade/blackbox.h"
#include "esphome/core/log.h"

// RAM store from NimBLE; persistence is compiled out.
extern "C" void ble_store_config_init(void);

namespace arcade {

static const char *const TAG = "arcade.pad";

static constexpr uint16_t UUID_HID = 0x1812;
static constexpr uint16_t UUID_REPORT = 0x2A4D;
static constexpr uint16_t UUID_REPORT_MAP = 0x2A4B;
static constexpr uint16_t UUID_CCCD = 0x2902;
static constexpr uint16_t UUID_PNP_ID = 0x2A50;
static constexpr uint16_t APPEARANCE_GAMEPAD = 0x03C4;
// Microsoft: USB vendor ID and Bluetooth company ID.
static constexpr uint16_t MS_USB_VENDOR = 0x045E;
static constexpr uint16_t MS_BT_COMPANY = 0x0006;
static constexpr const char *XBOX_NAME = "Xbox Wireless Controller";
static constexpr int MAX_REPORTS = 8;
static constexpr int32_t CONNECT_TIMEOUT_MS = 8000;
static constexpr uint32_t HOST_STACK = 6144;
static constexpr int LOGGED_REPORTS = 3;
// Scan restart retry after a failed start.
static constexpr uint32_t RETRY_MS = 2000;
// A device that failed setup is skipped this long.
static constexpr uint32_t SKIP_MS = 5000;
static constexpr int MAX_REJECTED = 4;

struct ReportChr {
  uint16_t def_handle;
  uint16_t val_handle;
  uint16_t cccd;
};

static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static std::atomic<PadLink> s_link{PadLink::OFF};
static std::atomic<uint32_t> s_input_seq{0};
static std::atomic<bool> s_scan_on{true};
static std::atomic<bool> s_host_up{false};
static PadStatus s_stat{};
static pd_pad_state_t s_state{};

static uint8_t s_own_addr_type = BLE_OWN_ADDR_RANDOM;
static bool s_have_addr = false;
static ble_addr_t s_peer{};
static bool s_have_peer = false;
static uint16_t s_conn = BLE_HS_CONN_HANDLE_NONE;
static uint16_t s_svc_start = 0, s_svc_end = 0;
static ReportChr s_chrs[MAX_REPORTS];
static int s_nchrs = 0, s_step = 0;
static uint16_t s_map_handle = 0;
// The first notifying handle with a full report.
static uint16_t s_report_handle = 0;
static ble_addr_t s_try{};
static ble_addr_t s_skip{};
static uint32_t s_skip_until = 0;
static ble_addr_t s_rejected[MAX_REJECTED];
static int s_nrejected = 0;
static int s_pnp_vendor = -1;
static struct ble_npl_callout s_retry;
static bool s_retry_ready = false;
static struct ble_npl_event s_scan_ev;
// Host task only: black box first-seen filters.
static uint32_t s_gap_seen = 0;
static uint8_t s_adverts = 0;
static constexpr uint8_t BB_ADVERTS = 4;

static StaticTask_t s_tcb;
static StackType_t *s_stack = nullptr;

static uint32_t now_ms() { return static_cast<uint32_t>(esp_timer_get_time() / 1000); }

static void set_link(PadLink l) {
  s_link = l;
  portENTER_CRITICAL(&s_mux);
  s_stat.link = l;
  if (l == PadLink::CONNECTED) {
    s_stat.ever_connected = true;
    s_stat.connected_at_ms = now_ms();
    s_stat.connects++;
  }
  portEXIT_CRITICAL(&s_mux);
}

static void note_error(int rc) {
  portENTER_CRITICAL(&s_mux);
  s_stat.last_error = rc;
  portEXIT_CRITICAL(&s_mux);
}

static void clear_state() {
  portENTER_CRITICAL(&s_mux);
  s_state = pd_pad_state_t{};
  portEXIT_CRITICAL(&s_mux);
}

static int gap_event(struct ble_gap_event *event, void *arg);
static void start_scan();

static bool same_addr(const ble_addr_t &a, const ble_addr_t &b) {
  return a.type == b.type && memcmp(a.val, b.val, sizeof(a.val)) == 0;
}

static bool skipped(const ble_addr_t &a) {
  for (int i = 0; i < s_nrejected; i++)
    if (same_addr(a, s_rejected[i]))
      return true;
  return same_addr(a, s_skip) && static_cast<int32_t>(s_skip_until - now_ms()) > 0;
}

static void schedule_retry() {
  if (s_retry_ready)
    ble_npl_callout_reset(&s_retry, ble_npl_time_ms_to_ticks32(RETRY_MS));
}

// Pairing-mode advert, scan response or our bonded peer.
static bool looks_like_pad(const struct ble_gap_disc_desc &d) {
  if (skipped(d.addr))
    return false;
  if (s_have_peer && same_addr(d.addr, s_peer))
    return true;
  // Directed adverts only come from a bonded peer.
  if (s_have_peer && d.event_type == BLE_HCI_ADV_RPT_EVTYPE_DIR_IND)
    return true;
  struct ble_hs_adv_fields f;
  if (ble_hs_adv_parse_fields(&f, d.data, d.length_data) != 0)
    return false;
  bool hid = false;
  for (int i = 0; i < f.num_uuids16; i++)
    hid |= ble_uuid_u16(&f.uuids16[i].u) == UUID_HID;
  if (hid && f.appearance_is_present && f.appearance == APPEARANCE_GAMEPAD)
    return true;
  const size_t n = strlen(XBOX_NAME);
  return f.name != nullptr && f.name_len >= n && memcmp(f.name, XBOX_NAME, n) == 0;
}

static void connect_to(const ble_addr_t &addr) {
  ble_gap_disc_cancel();
  struct ble_gap_conn_params p {};
  p.scan_itvl = 0x30;
  p.scan_window = 0x30;
  p.itvl_min = 6;  // 7.5 ms minimum
  p.itvl_max = 12;
  p.latency = 0;
  p.supervision_timeout = 300;  // 3 s timeout
  p.min_ce_len = 0;
  p.max_ce_len = 0;
  s_try = addr;
  const int rc = ble_gap_connect(s_own_addr_type, &addr, CONNECT_TIMEOUT_MS, &p, gap_event, nullptr);
  bb_mark(BB_CONNECT_TRY, static_cast<uint16_t>(rc));
  if (rc != 0) {
    note_error(rc);
    start_scan();
    return;
  }
  set_link(PadLink::CONNECTING);
}

static void start_scan() {
  if (!s_scan_on) {
    portENTER_CRITICAL(&s_mux);
    const bool ever = s_stat.ever_connected;
    portEXIT_CRITICAL(&s_mux);
    set_link(ever ? PadLink::LOST : PadLink::SCANNING);
    return;
  }
  struct ble_gap_disc_params p {};
  // Leaves air time for Wi-Fi.
  p.itvl = 0x50;
  p.window = 0x30;
  p.filter_policy = BLE_HCI_SCAN_FILT_NO_WL;
  p.limited = 0;
  p.passive = 0;
  p.filter_duplicates = 0;
  const int rc = ble_gap_disc(s_own_addr_type, BLE_HS_FOREVER, &p, gap_event, nullptr);
  portENTER_CRITICAL(&s_mux);
  const bool ever = s_stat.ever_connected;
  portEXIT_CRITICAL(&s_mux);
  set_link(ever ? PadLink::LOST : PadLink::SCANNING);
  bb_mark(rc == 0 || rc == BLE_HS_EALREADY ? BB_SCAN_START : BB_SCAN_FAILED, static_cast<uint16_t>(rc));
  if (rc != 0 && rc != BLE_HS_EALREADY) {
    note_error(rc);
    ESP_LOGW(TAG, "Scan failed: %d", rc);
    schedule_retry();
  }
}

static void drop(int reason) {
  if (s_conn != BLE_HS_CONN_HANDLE_NONE)
    ble_gap_terminate(s_conn, reason);
}

static int on_subscribed(uint16_t conn, const struct ble_gatt_error *err, struct ble_gatt_attr *attr, void *arg);

// Writes the next CCCD; all done means connected.
static void subscribe_next() {
  while (s_step < s_nchrs) {
    const ReportChr &c = s_chrs[s_step++];
    static const uint8_t on[2] = {0x01, 0x00};
    const uint16_t h = c.cccd != 0 ? c.cccd : static_cast<uint16_t>(c.val_handle + 1);
    if (ble_gattc_write_flat(s_conn, h, on, sizeof(on), on_subscribed, nullptr) == 0)
      return;
  }
  set_link(PadLink::CONNECTED);
  bb_mark(BB_PAD_READY, static_cast<uint16_t>(s_nchrs));
  ESP_LOGI(TAG, "Controller ready, %d input reports", s_nchrs);
}

static int on_subscribed(uint16_t conn, const struct ble_gatt_error *err, struct ble_gatt_attr *attr, void *arg) {
  if (err->status != 0)
    note_error(err->status);
  bb_mark(BB_SUBSCRIBED, err->status);
  subscribe_next();
  return 0;
}

static int on_dsc(uint16_t conn, const struct ble_gatt_error *err, uint16_t chr_val_handle,
                  const struct ble_gatt_dsc *dsc, void *arg);

static int on_map(uint16_t conn, const struct ble_gatt_error *err, struct ble_gatt_attr *attr, void *arg) {
  // Read it like desktop hosts; content unused.
  if (err->status != 0) {
    s_step = 0;
    subscribe_next();
  }
  return 0;
}

static void read_map_then_subscribe() {
  s_step = 0;
  if (s_map_handle == 0 || ble_gattc_read_long(s_conn, s_map_handle, 0, on_map, nullptr) != 0)
    subscribe_next();
}

static void discover_next_dsc() {
  while (s_step < s_nchrs) {
    const int i = s_step++;
    const uint16_t end = i + 1 < s_nchrs ? s_chrs[i + 1].def_handle - 1 : s_svc_end;
    if (end <= s_chrs[i].val_handle)
      continue;
    if (ble_gattc_disc_all_dscs(s_conn, s_chrs[i].val_handle, end, on_dsc, reinterpret_cast<void *>(i)) == 0)
      return;
  }
  read_map_then_subscribe();
}

static int on_dsc(uint16_t conn, const struct ble_gatt_error *err, uint16_t chr_val_handle,
                  const struct ble_gatt_dsc *dsc, void *arg) {
  const int i = static_cast<int>(reinterpret_cast<intptr_t>(arg));
  if (err->status == 0 && dsc != nullptr && ble_uuid_u16(&dsc->uuid.u) == UUID_CCCD && s_chrs[i].cccd == 0)
    s_chrs[i].cccd = dsc->handle;
  if (err->status == BLE_HS_EDONE || err->status != 0) {
    bb_mark(BB_DISC_DSC, static_cast<uint16_t>(i << 8 | (err->status & 0xFF)));
    discover_next_dsc();
  }
  return 0;
}

static int on_chr(uint16_t conn, const struct ble_gatt_error *err, const struct ble_gatt_chr *chr, void *arg) {
  if (err->status == 0 && chr != nullptr) {
    if (ble_uuid_u16(&chr->uuid.u) == UUID_REPORT_MAP)
      s_map_handle = chr->val_handle;
    if (ble_uuid_u16(&chr->uuid.u) == UUID_REPORT && (chr->properties & BLE_GATT_CHR_PROP_NOTIFY) &&
        s_nchrs < MAX_REPORTS)
      s_chrs[s_nchrs++] = ReportChr{chr->def_handle, chr->val_handle, 0};
    return 0;
  }
  bb_mark(BB_DISC_CHR, static_cast<uint16_t>(s_nchrs << 8 | (err->status & 0xFF)));
  if (err->status == BLE_HS_EDONE && s_nchrs > 0) {
    s_step = 0;
    discover_next_dsc();
  } else {
    note_error(err->status);
    ESP_LOGW(TAG, "No input reports found (%d)", err->status);
    drop(BLE_ERR_REM_USER_CONN_TERM);
  }
  return 0;
}

static int on_svc(uint16_t conn, const struct ble_gatt_error *err, const struct ble_gatt_svc *svc, void *arg);

static void discover_hid() {
  const ble_uuid16_t hid = BLE_UUID16_INIT(UUID_HID);
  if (ble_gattc_disc_svc_by_uuid(s_conn, &hid.u, on_svc, nullptr) != 0)
    drop(BLE_ERR_REM_USER_CONN_TERM);
}

// PnP ID, when present, must name Microsoft.
static int on_pnp(uint16_t conn, const struct ble_gatt_error *err, struct ble_gatt_attr *attr, void *arg) {
  if (err->status == 0 && attr != nullptr) {
    uint8_t v[7];
    if (OS_MBUF_PKTLEN(attr->om) >= sizeof(v) && os_mbuf_copydata(attr->om, 0, sizeof(v), v) == 0) {
      const uint16_t vendor = static_cast<uint16_t>(v[1] | (v[2] << 8));
      const bool ms = (v[0] == 2 && vendor == MS_USB_VENDOR) || (v[0] == 1 && vendor == MS_BT_COMPANY);
      s_pnp_vendor = ms ? 1 : 0;
    }
    return 0;
  }
  if (s_pnp_vendor == 0) {
    ESP_LOGW(TAG, "Not an Xbox controller; ignored for this run");
    if (s_nrejected < MAX_REJECTED)
      s_rejected[s_nrejected++] = s_try;
    portENTER_CRITICAL(&s_mux);
    s_stat.rejected++;
    portEXIT_CRITICAL(&s_mux);
    drop(BLE_ERR_REM_USER_CONN_TERM);
    return 0;
  }
  discover_hid();
  return 0;
}

static int on_svc(uint16_t conn, const struct ble_gatt_error *err, const struct ble_gatt_svc *svc, void *arg) {
  if (err->status == 0 && svc != nullptr) {
    s_svc_start = svc->start_handle;
    s_svc_end = svc->end_handle;
    return 0;
  }
  bb_mark(BB_DISC_SVC, err->status);
  if (err->status == BLE_HS_EDONE && s_svc_end != 0) {
    s_nchrs = 0;
    if (ble_gattc_disc_all_chrs(s_conn, s_svc_start, s_svc_end, on_chr, nullptr) != 0)
      drop(BLE_ERR_REM_USER_CONN_TERM);
  } else {
    note_error(err->status);
    ESP_LOGW(TAG, "No HID service (%d)", err->status);
    drop(BLE_ERR_REM_USER_CONN_TERM);
  }
  return 0;
}

static void on_report(uint16_t handle, struct os_mbuf *om) {
  uint8_t buf[64];
  const uint16_t len = OS_MBUF_PKTLEN(om);
  const uint16_t n = len < sizeof(buf) ? len : sizeof(buf);
  if (os_mbuf_copydata(om, 0, n, buf) != 0)
    return;
  if (s_report_handle != 0 && handle != s_report_handle)
    return;
  pd_pad_state_t st;
  XboxLayout layout;
  const bool ok = parse_xbox_report(buf, n, &st, &layout);
  if (ok && s_report_handle == 0)
    s_report_handle = handle;
  uint32_t count;
  portENTER_CRITICAL(&s_mux);
  count = ++s_stat.reports;
  s_stat.last_len = static_cast<uint8_t>(n);
  memcpy(s_stat.last, buf, n < sizeof(s_stat.last) ? n : sizeof(s_stat.last));
  if (ok) {
    s_state = st;
    s_stat.layout = layout;
  }
  portEXIT_CRITICAL(&s_mux);
  if (ok && pd_pad_active(&st))
    s_input_seq++;
  if (count <= LOGGED_REPORTS) {
    char hex[3 * 16 + 1] = {};
    for (int i = 0; i < n && i < 16; i++)
      snprintf(hex + i * 3, 4, "%02x ", buf[i]);
    ESP_LOGI(TAG, "Report %u: %u bytes, %s layout: %s", (unsigned) count, (unsigned) n,
             ok ? xbox_layout_name(layout) : "no", hex);
  }
}

static void note_gap(uint8_t type) {
  const uint32_t bit = 1u << (type & 31);
  if (s_gap_seen & bit)
    return;
  s_gap_seen |= bit;
  bb_gap_event(type);
}

static int gap_event(struct ble_gap_event *event, void *arg) {
  note_gap(event->type);
  switch (event->type) {
    case BLE_GAP_EVENT_DISC: {
      const auto &d = event->disc;
      if (s_adverts < BB_ADVERTS) {
        s_adverts++;
        bb_advert(d.addr.type, d.length_data);
      }
      const bool connectable = d.event_type == BLE_HCI_ADV_RPT_EVTYPE_ADV_IND ||
                               d.event_type == BLE_HCI_ADV_RPT_EVTYPE_DIR_IND ||
                               d.event_type == BLE_HCI_ADV_RPT_EVTYPE_SCAN_RSP;
      if (connectable && looks_like_pad(d)) {
        portENTER_CRITICAL(&s_mux);
        s_stat.matches++;
        portEXIT_CRITICAL(&s_mux);
        connect_to(d.addr);
      }
      return 0;
    }
    case BLE_GAP_EVENT_DISC_COMPLETE:
      if (s_link != PadLink::CONNECTING)
        start_scan();
      return 0;
    case BLE_GAP_EVENT_CONNECT:
      bb_mark(BB_CONNECT_RESULT, static_cast<uint16_t>(event->connect.status));
      if (event->connect.status != 0) {
        note_error(event->connect.status);
        s_skip = s_try;
        s_skip_until = now_ms() + SKIP_MS;
        start_scan();
        return 0;
      }
      s_conn = event->connect.conn_handle;
      s_svc_start = s_svc_end = 0;
      s_nchrs = 0;
      s_map_handle = 0;
      s_report_handle = 0;
      set_link(PadLink::PAIRING);
      ble_gattc_exchange_mtu(s_conn, nullptr, nullptr);
      if (ble_gap_security_initiate(s_conn) != 0)
        drop(BLE_ERR_REM_USER_CONN_TERM);
      return 0;
    case BLE_GAP_EVENT_ENC_CHANGE: {
      bb_mark(BB_SECURITY, static_cast<uint16_t>(event->enc_change.status));
      if (event->enc_change.status != 0) {
        portENTER_CRITICAL(&s_mux);
        s_stat.pair_failures++;
        s_stat.last_error = event->enc_change.status;
        portEXIT_CRITICAL(&s_mux);
        ESP_LOGW(TAG, "Pairing failed: %d", event->enc_change.status);
        drop(BLE_ERR_REM_USER_CONN_TERM);
        return 0;
      }
      struct ble_gap_conn_desc desc;
      if (ble_gap_conn_find(s_conn, &desc) == 0) {
        s_peer = desc.peer_id_addr;
        s_have_peer = true;
        portENTER_CRITICAL(&s_mux);
        snprintf(s_stat.peer, sizeof(s_stat.peer), "%02x:%02x:%02x:%02x:%02x:%02x", s_peer.val[5], s_peer.val[4],
                 s_peer.val[3], s_peer.val[2], s_peer.val[1], s_peer.val[0]);
        portEXIT_CRITICAL(&s_mux);
      }
      s_pnp_vendor = -1;
      const ble_uuid16_t pnp = BLE_UUID16_INIT(UUID_PNP_ID);
      if (ble_gattc_read_by_uuid(s_conn, 1, 0xFFFF, &pnp.u, on_pnp, nullptr) != 0)
        discover_hid();
      return 0;
    }
    case BLE_GAP_EVENT_REPEAT_PAIRING: {
      // Forget the old keys (RAM only) and pair again.
      struct ble_gap_conn_desc desc;
      if (ble_gap_conn_find(event->repeat_pairing.conn_handle, &desc) == 0)
        ble_store_util_delete_peer(&desc.peer_id_addr);
      return BLE_GAP_REPEAT_PAIRING_RETRY;
    }
    case BLE_GAP_EVENT_PASSKEY_ACTION: {
      // Just Works: accept a numeric comparison.
      if (event->passkey.params.action == BLE_SM_IOACT_NUMCMP) {
        struct ble_sm_io io {};
        io.action = BLE_SM_IOACT_NUMCMP;
        io.numcmp_accept = 1;
        ble_sm_inject_io(event->passkey.conn_handle, &io);
      }
      return 0;
    }
    case BLE_GAP_EVENT_NOTIFY_RX:
      if (event->notify_rx.om != nullptr)
        on_report(event->notify_rx.attr_handle, event->notify_rx.om);
      return 0;
    case BLE_GAP_EVENT_DISCONNECT: {
      const bool was = s_link == PadLink::CONNECTED;
      s_conn = BLE_HS_CONN_HANDLE_NONE;
      clear_state();
      portENTER_CRITICAL(&s_mux);
      if (was)
        s_stat.drops++;
      portEXIT_CRITICAL(&s_mux);
      // Set-up failed: back off from this device.
      if (!was) {
        s_skip = event->disconnect.conn.peer_ota_addr;
        s_skip_until = now_ms() + SKIP_MS;
      }
      bb_mark(BB_DISCONNECT, static_cast<uint16_t>(event->disconnect.reason));
      ESP_LOGI(TAG, "Controller disconnected (reason %d)", event->disconnect.reason);
      start_scan();
      return 0;
    }
    default:
      return 0;
  }
}

static void on_sync() {
  bb_mark(BB_HOST_SYNC);
  // New static random address per boot, kept on resets.
  if (!s_have_addr) {
    ble_addr_t a;
    if (ble_hs_id_gen_rnd(0, &a) != 0 || ble_hs_id_set_rnd(a.val) != 0) {
      set_link(PadLink::FAILED);
      return;
    }
    s_have_addr = true;
  }
  s_own_addr_type = BLE_OWN_ADDR_RANDOM;
  start_scan();
}

static void on_reset(int reason) {
  bb_mark(BB_HOST_RESET, static_cast<uint16_t>(reason));
  note_error(reason);
  clear_state();
  s_conn = BLE_HS_CONN_HANDLE_NONE;
  set_link(PadLink::STARTING);
}

static void on_retry(struct ble_npl_event *) {
  if (s_conn == BLE_HS_CONN_HANDLE_NONE && s_link != PadLink::CONNECTING && s_have_addr)
    start_scan();
}

// Host task: scanning on or off, after sync only.
static void on_scan_switch(struct ble_npl_event *) {
  const bool on = s_scan_on;
  bb_mark(BB_SCAN_SWITCH, on ? 1 : 0);
  if (!s_have_addr || !ble_hs_synced())
    return;
  if (!on) {
    if (ble_gap_disc_active())
      ble_gap_disc_cancel();
  } else if (s_conn == BLE_HS_CONN_HANDLE_NONE && s_link != PadLink::CONNECTING && !ble_gap_disc_active()) {
    start_scan();
  }
}

static void host_task(void *) {
  bb_mark(BB_HOST_TASK);
  nimble_port_run();
  // Only returns if the host is stopped.
  vTaskDelete(nullptr);
}

bool pad_ble_start() {
  if (s_link != PadLink::OFF)
    return s_link != PadLink::FAILED;
  set_link(PadLink::STARTING);
  // No classic Bluetooth on this chip; harmless.
  esp_bt_controller_mem_release(ESP_BT_MODE_CLASSIC_BT);
  s_stack = static_cast<StackType_t *>(heap_caps_malloc(HOST_STACK, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (s_stack == nullptr) {
    set_link(PadLink::FAILED);
    return false;
  }
  const esp_err_t err = nimble_port_init();
  bb_mark(BB_NIMBLE_INIT_DONE, static_cast<uint16_t>(err));
  if (err != ESP_OK) {
    bb_error(err);
    note_error(err);
    ESP_LOGE(TAG, "Bluetooth start failed: %d", err);
    heap_caps_free(s_stack);
    s_stack = nullptr;
    set_link(PadLink::FAILED);
    return false;
  }
  s_retry_ready = ble_npl_callout_init(&s_retry, nimble_port_get_dflt_eventq(), on_retry, nullptr) == 0;
  ble_npl_event_init(&s_scan_ev, on_scan_switch, nullptr);
  ble_hs_cfg.reset_cb = on_reset;
  ble_hs_cfg.sync_cb = on_sync;
  ble_hs_cfg.store_status_cb = ble_store_util_status_rr;
  ble_hs_cfg.sm_io_cap = BLE_HS_IO_NO_INPUT_OUTPUT;
  ble_hs_cfg.sm_bonding = 1;
  ble_hs_cfg.sm_mitm = 0;
  ble_hs_cfg.sm_sc = 1;
  ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
  ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
  ble_store_config_init();
  // Host stack in PSRAM: the host never touches flash.
  if (xTaskCreateStaticPinnedToCore(host_task, "nimble_host", HOST_STACK, nullptr, configMAX_PRIORITIES - 4,
                                    s_stack, &s_tcb, 0) == nullptr) {
    heap_caps_free(s_stack);
    s_stack = nullptr;
    set_link(PadLink::FAILED);
    return false;
  }
  s_host_up = true;
  ESP_LOGI(TAG, "Bluetooth started; internal heap %u, largest %u",
           (unsigned) heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
           (unsigned) heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
  return true;
}

PadLink pad_link() { return s_link; }

void pad_status(PadStatus *out) {
  portENTER_CRITICAL(&s_mux);
  *out = s_stat;
  portEXIT_CRITICAL(&s_mux);
}

void pad_snapshot(pd_pad_state_t *out) {
  portENTER_CRITICAL(&s_mux);
  *out = s_state;
  portEXIT_CRITICAL(&s_mux);
}

uint32_t pad_input_seq() { return s_input_seq; }

void pad_ble_set_scan(bool on) {
  s_scan_on = on;
  if (s_host_up)
    ble_npl_eventq_put(nimble_port_get_dflt_eventq(), &s_scan_ev);
}

bool pad_ble_scan_on() { return s_scan_on; }

}

extern "C" {
esp_err_t __real_esp_bt_controller_init(esp_bt_controller_config_t *cfg);
esp_err_t __real_esp_bt_controller_enable(esp_bt_mode_t mode);

// Breadcrumbs around nimble_port_init's controller calls.
esp_err_t __wrap_esp_bt_controller_init(esp_bt_controller_config_t *cfg) {
  arcade::bb_mark(arcade::BB_BT_CTRL_INIT);
  const esp_err_t err = __real_esp_bt_controller_init(cfg);
  arcade::bb_mark(arcade::BB_BT_CTRL_INIT_DONE, static_cast<uint16_t>(err));
  return err;
}

esp_err_t __wrap_esp_bt_controller_enable(esp_bt_mode_t mode) {
  arcade::bb_mark(arcade::BB_BT_CTRL_ENABLE);
  const esp_err_t err = __real_esp_bt_controller_enable(mode);
  arcade::bb_mark(arcade::BB_BT_CTRL_ENABLE_DONE, static_cast<uint16_t>(err));
  return err;
}
}

#endif
