#!/usr/bin/env python3
# Pulse Arcade
# Copyright (C) 2026 Apollo Automation
# SPDX-License-Identifier: GPL-3.0-or-later
#
# This program is free software: you can redistribute it and/or modify it
# under the terms of the GNU General Public License as published by the Free
# Software Foundation, either version 3 of the License, or (at your option)
# any later version. See the LICENSE file at the top of this project.
"""Checks the built arcade image against the safety rules.

Usage: scripts/verify_build.py [--target NAME] [--pulse PULSE_OTA_BIN]
NAME is arcade-moonhub75 (default), arcade-doom-moonhub75 or
arcade-doom-ble-moonhub75 (the controller build).
Exit status is non-zero when any check fails.
"""

import argparse
import bisect
import glob
import hashlib
import os
import re
import shutil
import struct
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = OTA_BIN = ELF = SDKCONFIG = ""
GAME_TARGET = "arcade-doom-moonhub75"
PAD_TARGET = "arcade-doom-ble-moonhub75"
GAME_LIBS = {GAME_TARGET: "pulse_doom", PAD_TARGET: "pulse_doom_pad"}
# Our backend files may call libc directly.
BACKEND_FILES = ("pd_port", "pd_idf", "pd_pad", "pd_info")
WAD = os.path.join(ROOT, "gamedata", "pulse-e1m1-e1m6.wad")
WAD_SYMBOL = "_binary_pulse_e1m1_e1m6_wad_start"
FLASH_DROM = (0x3C000000, 0x3E000000)
# Game build: IWAD in flash, engine statics in PSRAM.
GAME_SDKCONFIG_RULES = {
    "CONFIG_SPIRAM_XIP_FROM_PSRAM": None,
    "CONFIG_SPIRAM_FETCH_INSTRUCTIONS": None,
    "CONFIG_SPIRAM_RODATA": None,
    "CONFIG_SPIRAM_ALLOW_BSS_SEG_EXTERNAL_MEMORY": "y",
    "CONFIG_SPIRAM_ALLOW_STACK_EXTERNAL_MEMORY": "y",
}
GAME_PSRAM_SYMBOLS = ["visplanes", "openings", "drawsegs", "vissprites", "viewangletox", "ticdata"]
# Libc calls the engine core must reach only through pd_libc.h.
CORE_FORBIDDEN_UNDEFINED = {"fopen", "exit", "system", "mkdir", "remove", "malloc", "calloc", "realloc", "free"}
# Controller build: NimBLE central only, bonds in RAM.
PAD_SDKCONFIG_RULES = {
    "CONFIG_BT_ENABLED": "y",
    "CONFIG_BT_NIMBLE_ENABLED": "y",
    "CONFIG_BT_BLUEDROID_ENABLED": None,
    "CONFIG_BT_NIMBLE_NVS_PERSIST": None,
    "CONFIG_BT_NIMBLE_ROLE_CENTRAL": "y",
    "CONFIG_BT_NIMBLE_ROLE_PERIPHERAL": None,
    "CONFIG_BT_NIMBLE_ROLE_BROADCASTER": None,
    "CONFIG_BT_NIMBLE_GATT_SERVER": None,
    "CONFIG_BT_NIMBLE_EXT_ADV": None,
    "CONFIG_BT_NIMBLE_MAX_CONNECTIONS": "1",
    "CONFIG_BT_NIMBLE_MEM_ALLOC_MODE_EXTERNAL": "y",
    "CONFIG_BT_CTRL_BLE_ADV": None,
    "CONFIG_ESP_COEX_SW_COEXIST_ENABLE": "y",
    "CONFIG_FREERTOS_TASK_CREATE_ALLOW_EXT_MEM": "y",
}
# NimBLE's NVS store and advertising must not be linked.
PAD_ABSENT_PATTERNS = [r"^ble_store_config_persist", r"^ble_store_nvs", r"^ble_nvs_", r"^ble_gap_adv_start$"]
# Engine info tables in PSRAM, their source copy in flash.
PAD_PSRAM_TABLES = ["states", "mobjinfo", "sprnames"]
PAD_FLASH_TABLES = ["pd_rom_states", "pd_rom_mobjinfo", "pd_rom_sprnames"]
SLOT_SIZE = 0x7C0000
# Images that carry a bootloader or otadata.
NOT_SHIPPED = ["firmware.factory.bin", "ota_data_initial.bin"]
IDF_VERSION = "v5.5.6"
# Black box: top 1 KB of RTC slow.
RTC_SLOW = (0x50000000, 0x50002000)
BB_AREA = 0x50001C00
IRAM = (0x40370000, 0x403E0000)
BB_IRAM_SYMBOLS = ["__wrap_panic_arch_fill_info", "__wrap_panic_soc_fill_info", "bb_capture"]
PAD_WRAPS = ["__wrap_esp_bt_controller_init", "__wrap_esp_bt_controller_enable"]
APP_DESC_MAGIC = 0xABCD5432
# Pulse launches only images whose app version starts so.
IMAGE_MARKER = "pulse-arcade"
TARGET_ROLES = {"arcade-moonhub75": "probe", GAME_TARGET: "game", PAD_TARGET: "pad"}
INIT_PY = os.path.join(ROOT, "components", "arcade", "__init__.py")
# Pulse's boot log; no arcade segment may load it.
PULSE_RTC_LOG = (0x50000000, 0x50000040)
PULSE_RTC_KEEP = "arcade_pulse_rtc_keep"

SDKCONFIG_RULES = {
    "CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE": None,
    "CONFIG_ESP_WIFI_NVS_ENABLED": None,
    "CONFIG_ESP_PHY_CALIBRATION_AND_DATA_STORAGE": None,
    "CONFIG_ESP_SYSTEM_PANIC_PRINT_REBOOT": "y",
    "CONFIG_ESP_INT_WDT": "y",
    "CONFIG_ESP_TASK_WDT_EN": "y",
    "CONFIG_ESP_TASK_WDT_PANIC": "y",
    "CONFIG_ESP_TASK_WDT_CHECK_IDLE_TASK_CPU0": "y",
    "CONFIG_ESP_TASK_WDT_CHECK_IDLE_TASK_CPU1": "y",
    "CONFIG_ESP_BROWNOUT_DET": "y",
    "CONFIG_ESPTOOLPY_FLASHMODE_DIO": "y",
    "CONFIG_ESPTOOLPY_FLASHFREQ_80M": "y",
    "CONFIG_ESPTOOLPY_FLASHSIZE_16MB": "y",
    "CONFIG_SPIRAM_MODE_OCT": "y",
}

# Symbols that must not be in the linked image.
ABSENT = [
    "esp_ota_mark_app_valid_cancel_rollback",
    "nvs_flash_erase",
    "nvs_flash_erase_partition",
    "nvs_flash_erase_partition_ptr",
    "esp_ota_begin",
]
ABSENT_PATTERNS = [r"safe_mode", r"SafeMode", r"captive", r"improv", r"WiFiComponent", r"OTAComponent"]
PRESENT = [
    "__wrap_app_main",
    "__wrap_nvs_open",
    "__wrap_nvs_flash_erase",
    "__wrap_esp_partition_write",
    "__wrap_esp_partition_erase_range",
    "__wrap_esp_partition_write_raw",
    "__wrap_panic_arch_fill_info",
    "__wrap_panic_soc_fill_info",
]
# Each writer may only be called from these functions.
CALLERS = {
    "esp_partition_write": {"__wrap_esp_partition_write"},
    "esp_partition_write_raw": {"__wrap_esp_partition_write_raw"},
    "esp_partition_erase_range": {"__wrap_esp_partition_erase_range"},
    "nvs_open": {"__wrap_nvs_open"},
    "esp_ota_set_boot_partition": {"__wrap_app_main", "_ZN6arcade16restart_to_pulseEPKc"},
}
# NVS writers: only ESPHome's refused preference sync.
NVS_WRITERS = re.compile(r"^(nvs_set_\w+|nvs_commit|nvs_erase_key|nvs_erase_all)$")
NVS_WRITER_CALLERS = {"_ZN7esphome5esp3216ESP32Preferences4syncEv"}

PREFS_SYNC = "_ZN7esphome5esp3216ESP32Preferences4syncEv"
PREFS_OPEN = "_ZN7esphome5esp3216ESP32Preferences4openEv"
WIFI_OSI = "g_wifi_osi_funcs"
# Writer referrers: calls, literals, data words.
REF_RULES = [
    (r"esp_partition_write", {"__wrap_esp_partition_write"}),
    (r"esp_partition_write_raw", {"__wrap_esp_partition_write_raw"}),
    (r"esp_partition_erase_range", {"__wrap_esp_partition_erase_range"}),
    (r"nvs_open", {"__wrap_nvs_open"}),
    (r"nvs_open_from_partition", set()),
    (r"esp_ota_set_boot_partition", {"__wrap_app_main", "_ZN6arcade16restart_to_pulseEPKc"}),
    (r"esp_ota_write\w*", set()),
    (r"nvs_set_\w+|nvs_commit|nvs_erase_key|nvs_erase_all", {PREFS_SYNC, WIFI_OSI}),
    (r"nvs_flash_init", {PREFS_OPEN}),
    (r"nvs_flash_init_partition", {"nvs_flash_init"}),
    (r"nvs_flash_init_partition_ptr", {"__wrap_app_main"}),
    (r"esp_flash_write", {"esp_partition_write", "esp_partition_write_raw"}),
    (r"esp_flash_write_encrypted", {"esp_partition_write"}),
    (r"esp_flash_erase_region", {"esp_partition_erase_range"}),
    (r"esp_flash_erase_chip|esp_flash_set_chip_write_protect", set()),
    (r"spi_flash_write\w*|spi_flash_erase\w*", set()),
    (r"spi_flash_chip_\w*(write|erase|program)\w*", {"esp_flash_chip_*"}),
    (r"spi_flash_hal_\w*(program|erase)\w*", {"esp_flash_default_host"}),
    (r"esp_rom_opiflash_(write|erase)\w*", {"rom_func$0"}),
    (r"esp_rom_spiflash_(write|erase)\w*|SPI_write_enable", {"s_flash_init_mxic"}),
    (r"SPIWrite|SPIEraseSector|SPIEraseBlock|SPIEraseChip|SPIEraseArea|dfu_flash_\w+", set()),
]
SHF_ALLOC, SHF_EXECINSTR, SHT_PROGBITS = 2, 4, 1

failures = []


def check(ok, what):
    print(("ok    " if ok else "FAIL  ") + what)
    if not ok:
        failures.append(what)


def tool(name):
    env = os.environ.get("XTENSA_BIN")
    if env:
        return os.path.join(env, name)
    found = shutil.which(name)
    if found:
        return found
    pats = [
        os.path.expanduser("~/Library/Caches/esphome/idf/tools/xtensa-esp-elf/*/xtensa-esp-elf/bin/" + name),
        os.path.expanduser("~/.cache/esphome/idf/tools/xtensa-esp-elf/*/xtensa-esp-elf/bin/" + name),
        os.path.expanduser("~/.espressif/tools/xtensa-esp-elf/*/xtensa-esp-elf/bin/" + name),
    ]
    for p in pats:
        hits = sorted(glob.glob(p))
        if hits:
            return hits[-1]
    sys.exit(f"cannot find {name}; set XTENSA_BIN to the toolchain's bin folder")


def header(path):
    b = open(path, "rb").read(24)
    return {
        "magic": b[0],
        "mode": b[2],
        "size": b[3] >> 4,
        "freq": b[3] & 0xF,
        "chip": struct.unpack_from("<H", b, 12)[0],
        "min_rev_full": struct.unpack_from("<H", b, 15)[0],
        "max_rev_full": struct.unpack_from("<H", b, 17)[0],
        "hash": b[23],
        "raw": b,
    }


def app_desc(path):
    b = open(path, "rb").read(0x20 + 0x100)
    d = b[0x20:]
    cstr = lambda raw: raw.split(b"\0", 1)[0].decode("ascii", "replace")
    return {
        "magic": struct.unpack_from("<I", d, 0)[0],
        "version_raw": d[16:48],
        "version": cstr(d[16:48]),
        "project": cstr(d[48:80]),
        "idf_ver": cstr(d[112:144]),
    }


def image_segments(path):
    """(load address, length) of each segment in the app image."""
    b = open(path, "rb").read()
    count, off, segs = b[1], 24, []
    for _ in range(count):
        addr, length = struct.unpack_from("<II", b, off)
        segs.append((addr, length))
        off += 8 + length
    return segs


def arcade_version():
    m = re.search(r'^ARCADE_VERSION = "([^"]+)"', open(INIT_PY).read(), re.M)
    return m.group(1) if m else ""


def marker_checks(target, desc):
    """App version is the marker Pulse's launch button wants."""
    want = f"{IMAGE_MARKER}-{TARGET_ROLES[target]} {arcade_version()}"
    check(desc["version_raw"].startswith(IMAGE_MARKER.encode()),
          f"app version '{desc['version']}' starts with '{IMAGE_MARKER}'")
    check(desc["version"] == want, f"app version is '{want}'")
    check(b"\0" in desc["version_raw"], "app version field is terminated")


def pulse_rtc_checks():
    """Pulse's boot log range is never loaded nor cleared."""
    lo, hi = PULSE_RTC_LOG
    over = lambda a, n: a < hi and a + n > lo
    segs = image_segments(OTA_BIN)
    hits = [f"0x{a:08x}+0x{n:x}" for a, n in segs if over(a, n)]
    check(not hits, f"no image segment loads 0x{lo:08x}-0x{hi - 1:08x}" + (f": {hits}" if hits else ""))
    rtc = [f"0x{a:08x}+0x{n:x}" for a, n in segs if RTC_SLOW[0] <= a < RTC_SLOW[1]]
    print(f"      RTC slow segments in the image: {rtc or 'none'}")
    data = open(ELF, "rb").read()
    bad = [f"{n} 0x{a:08x}+0x{sz:x}" for (n, t, f, a, off, sz) in elf_sections(data)
           if f & SHF_ALLOC and sz and over(a, sz) and n != ".rtc_noinit"]
    check(not bad, "only .rtc_noinit covers Pulse's boot log" + (f": {bad}" if bad else ""))
    keep = symbol_table(ELF).get(PULSE_RTC_KEEP, [])
    check(keep == [(lo, hi - lo)], f"{PULSE_RTC_KEEP} reserves 0x{lo:08x}-0x{hi - 1:08x} ({keep})")


def set_target(name):
    global BUILD, OTA_BIN, ELF, SDKCONFIG
    BUILD = os.path.join(ROOT, ".esphome", "build", name)
    OTA_BIN = os.path.join(BUILD, "build", "firmware.ota.bin")
    ELF = os.path.join(BUILD, "build", "firmware.elf")
    SDKCONFIG = os.path.join(BUILD, "sdkconfig.gameday")


def symbol_table(elf):
    out = subprocess.run([tool("xtensa-esp32s3-elf-nm"), "-S", elf], capture_output=True, text=True).stdout
    table = {}
    for line in out.splitlines():
        parts = line.split()
        if len(parts) == 4:
            table.setdefault(parts[3], []).append((int(parts[0], 16), int(parts[1], 16)))
        elif len(parts) == 3 and parts[1] in "AaDdBbTt":
            table.setdefault(parts[2], []).append((int(parts[0], 16), 0))
    return table


def elf_sections(data):
    shoff = struct.unpack_from("<I", data, 0x20)[0]
    shentsize, shnum, shstrndx = struct.unpack_from("<HHH", data, 0x2E)
    raw = [struct.unpack_from("<IIIIII", data, shoff + i * shentsize) for i in range(shnum)]
    strtab = raw[shstrndx][4]
    name = lambda n: data[strtab + n:data.index(b"\0", strtab + n)].decode()
    return [(name(n), t, f, a, o, sz) for (n, t, f, a, o, sz) in raw]


def reference_checks(dis):
    """Finds every referrer of each writer, direct or not."""
    data = open(ELF, "rb").read()
    secs = elf_sections(data)
    out = subprocess.run([tool("xtensa-esp32s3-elf-nm"), "-n", "-S", ELF], capture_output=True, text=True).stdout
    syms, addr_names = [], {}
    for line in out.splitlines():
        p = line.split()
        if len(p) == 4 or (len(p) == 3 and p[1] in "TtDdBbRrA"):
            a = int(p[0], 16)
            syms.append((a, p[-1]))
            addr_names.setdefault(a, set()).add(p[-1])
    syms.sort()
    starts = [a for a, _ in syms]

    def owner(a):
        i = bisect.bisect_right(starts, a) - 1
        return syms[i][1] if i >= 0 else "?"

    def word_at(a):
        for (_, t, f, sa, off, sz) in secs:
            if t == SHT_PROGBITS and sa <= a and a + 4 <= sa + sz:
                return struct.unpack_from("<I", data, off + a - sa)[0]
        return None

    rules = [(re.compile("^(" + pat + ")$"), allowed) for pat, allowed in REF_RULES]
    watch = {}
    for a, names in addr_names.items():
        for n in names:
            for i, (rx, _) in enumerate(rules):
                if rx.match(n):
                    watch.setdefault(a, set()).add((n, i))
    refs = {}

    def add(addr, who):
        for n, i in watch[addr]:
            refs.setdefault((n, i), set()).add(who)

    func = None
    for line in dis.splitlines():
        m = re.match(r"^[0-9a-f]+ <(.+)>:$", line)
        if m:
            func = m.group(1)
            continue
        m = re.search(r"\bl32r\s+a\d+, ([0-9a-f]+)", line)
        if m:
            w = word_at(int(m.group(1), 16))
            if w in watch:
                add(w, func)
            continue
        m = re.search(r"\bcall\w*\s+([0-9a-f]+) <", line)
        if m and int(m.group(1), 16) in watch:
            add(int(m.group(1), 16), func)
    osi = None
    for (name, t, f, sa, off, sz) in secs:
        if t != SHT_PROGBITS or not f & SHF_ALLOC or f & SHF_EXECINSTR or sa == 0:
            continue
        for j in range(0, sz - 3, 4):
            w = struct.unpack_from("<I", data, off + j)[0]
            if w in watch:
                add(w, owner(sa + j))
    for i, (rx, allowed) in enumerate(rules):
        hits = {n: who for (n, k), who in refs.items() if k == i}
        extra = sorted({f"{who} -> {n}" for n, whos in hits.items() for who in whos
                        if who not in allowed and not any(a.endswith("*") and who.startswith(a[:-1]) for a in allowed)})
        where = f"referenced only from {sorted(allowed)}" if allowed else "never referenced"
        check(not extra, f"{rx.pattern[2:-2]} {where}" + (f", also {extra[:6]}" if extra else ""))
    # The Wi-Fi OSI table must open NVS through the wrap.
    table = [a for a, n in syms if n == WIFI_OSI]
    wrap = [a for a, names in addr_names.items() if "__wrap_nvs_open" in names]
    real = [a for a, names in addr_names.items() if "nvs_open" in names]
    if table and wrap:
        start = table[0]
        end = next((a for a in starts if a > start), start + 0x400)
        words = {word_at(a) for a in range(start, end, 4)}
        check(wrap[0] in words and not (real and real[0] in words), f"{WIFI_OSI} opens NVS via __wrap_nvs_open")
    else:
        check(not table, f"{WIFI_OSI} and __wrap_nvs_open found")


def blackbox_checks():
    """The black box area is free in RTC slow memory; hooks in IRAM."""
    data = open(ELF, "rb").read()
    used = [(n, a, sz) for (n, t, f, a, off, sz) in elf_sections(data)
            if f & SHF_ALLOC and RTC_SLOW[0] <= a < RTC_SLOW[1]]
    top = max([a + sz for _, a, sz in used] + [RTC_SLOW[0]])
    check(top <= BB_AREA, f"RTC slow sections end at 0x{top:08x}, below the black box at 0x{BB_AREA:08x}")
    syms = symbol_table(ELF)
    for name in BB_IRAM_SYMBOLS:
        where = syms.get(name, [])
        check(bool(where) and all(IRAM[0] <= a < IRAM[1] for a, _ in where), f"{name} in IRAM")


def pad_checks(cfg, syms, names):
    for k, v in PAD_SDKCONFIG_RULES.items():
        check(cfg.get(k) == v, f"{k} {'unset' if v is None else '=' + v}")
    for name in PAD_WRAPS:
        check(name in names, f"{name} linked")
    for pat in PAD_ABSENT_PATTERNS:
        hits = sorted(n for n in names if re.search(pat, n))
        check(not hits, f"no {pat} symbols" + (f": {hits[:5]}" if hits else ""))
    ext = (syms["_ext_ram_bss_start"][0][0], syms["_ext_ram_bss_end"][0][0])
    for name in PAD_PSRAM_TABLES:
        where = syms.get(name, [])
        check(bool(where) and all(ext[0] <= a < ext[1] for a, _ in where), f"engine table {name} in PSRAM")
    for name in PAD_FLASH_TABLES:
        where = syms.get(name, [])
        check(bool(where) and all(FLASH_DROM[0] <= a < FLASH_DROM[1] for a, _ in where),
              f"{name} in flash rodata")


def game_checks(cfg, lib_name):
    for k, v in GAME_SDKCONFIG_RULES.items():
        check(cfg.get(k) == v, f"{k} {'unset' if v is None else '=' + v}")
    syms = symbol_table(ELF)
    wad = open(WAD, "rb").read()
    start = syms.get(WAD_SYMBOL, [(0, 0)])[0][0]
    end = syms.get(WAD_SYMBOL.replace("_start", "_end"), [(0, 0)])[0][0]
    check(FLASH_DROM[0] <= start < end, f"IWAD mapped from flash rodata at 0x{start:08x}")
    check(end - start == len(wad), f"embedded IWAD is {end - start} B, file {len(wad)} B")
    check(wad in open(OTA_BIN, "rb").read(), "IWAD bytes in the image match gamedata/ (sha256 "
          + hashlib.sha256(wad).hexdigest()[:16] + ")")
    ext = (syms["_ext_ram_bss_start"][0][0], syms["_ext_ram_bss_end"][0][0])
    for name in GAME_PSRAM_SYMBOLS:
        where = syms.get(name, [])
        ok = bool(where) and all(ext[0] <= a < ext[1] for a, _ in where)
        check(ok, f"engine array {name} in PSRAM .ext_ram.bss")
    lib = os.path.join(BUILD, "build", "esp-idf", lib_name, f"lib{lib_name}.a")
    und = subprocess.run([tool("xtensa-esp32s3-elf-nm"), "-u", "-A", lib], capture_output=True, text=True).stdout
    bad = sorted({ln.split()[-1] + " in " + ln.split(":")[1] for ln in und.splitlines()
                  if ln.split()[-1] in CORE_FORBIDDEN_UNDEFINED and not any(f in ln for f in BACKEND_FILES)})
    check(not bad, "engine core reaches libc file, exit and heap calls only via pd_libc.h"
          + (f": {bad}" if bad else ""))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--target", default="arcade-moonhub75", help="ESPHome build name")
    ap.add_argument("--pulse", help="Pulse firmware.ota.bin to compare headers with")
    args = ap.parse_args()
    set_target(args.target)
    game = args.target in GAME_LIBS
    pad = args.target == PAD_TARGET

    if not os.path.isfile(OTA_BIN):
        sys.exit(f"no {OTA_BIN}; run esphome compile {args.target}.yaml first")
    size = os.path.getsize(OTA_BIN)
    check(size < SLOT_SIZE, f"image {size} B is {100 * size / SLOT_SIZE:.1f}% of the 0x7C0000 slot")

    h = header(OTA_BIN)
    check(h["magic"] == 0xE9, "image magic 0xE9")
    check(h["chip"] == 9, "chip id 9 (ESP32-S3)")
    check(h["mode"] == 2, "flash mode DIO")
    check(h["size"] == 4, "flash size 16MB")
    check(h["freq"] == 0xF, "flash freq 80m")
    check(h["hash"] == 1, "SHA-256 appended")
    desc = app_desc(OTA_BIN)
    check(desc["magic"] == APP_DESC_MAGIC, "app description present")
    check(desc["idf_ver"] == IDF_VERSION, f"built with ESP-IDF {IDF_VERSION} (found {desc['idf_ver']})")
    marker_checks(args.target, desc)
    for name in NOT_SHIPPED:
        check(not os.path.exists(os.path.join(BUILD, "build", name)), f"no {name} next to the deliverable")
    if args.pulse:
        p = header(args.pulse)
        same = h["raw"][:4] == p["raw"][:4] and h["raw"][8:] == p["raw"][8:]
        check(same, "header bytes match Pulse apart from the entry point")

    cfg = {}
    for line in open(SDKCONFIG):
        m = re.match(r"^(CONFIG_\w+)=(.*)$", line.strip())
        if m:
            cfg[m.group(1)] = m.group(2)
    for k, v in SDKCONFIG_RULES.items():
        check(cfg.get(k) == v, f"{k} {'unset' if v is None else '=' + v}")
    # Wi-Fi INFO lines name the network.
    level = int(cfg.get("CONFIG_LOG_MAXIMUM_LEVEL", "99"))
    check(level <= 2, f"CONFIG_LOG_MAXIMUM_LEVEL {level} <= 2")
    if game:
        game_checks(cfg, GAME_LIBS[args.target])

    nm = subprocess.run([tool("xtensa-esp32s3-elf-nm"), ELF], capture_output=True, text=True).stdout
    names = {line.split()[-1] for line in nm.splitlines() if line.strip()}
    for s in ABSENT:
        check(s not in names, f"{s} not linked")
    demangled = subprocess.run([tool("xtensa-esp32s3-elf-nm"), "-C", ELF], capture_output=True, text=True).stdout
    for pat in ABSENT_PATTERNS:
        hits = [ln for ln in demangled.splitlines() if re.search(pat, ln) and " U " not in ln]
        hits = [ln for ln in hits if "g_wifi_improve" not in ln and "CAPTIVEPORTAL" not in ln]
        check(not hits, f"no {pat} code")
    for s in PRESENT:
        check(s in names, f"{s} linked")
    blackbox_checks()
    pulse_rtc_checks()
    if pad:
        pad_checks(cfg, symbol_table(ELF), names)

    dis = subprocess.run([tool("xtensa-esp32s3-elf-objdump"), "-d", ELF], capture_output=True, text=True).stdout
    func = None
    seen = {t: set() for t in CALLERS}
    nvs_callers = set()
    pd_info_callers = set()
    for line in dis.splitlines():
        m = re.match(r"^[0-9a-f]+ <(.+)>:$", line)
        if m:
            func = m.group(1)
            continue
        m = re.search(r"call\w*\s+[0-9a-f]+ <([^>+]+)>", line)
        if m and m.group(1) in seen:
            seen[m.group(1)].add(func)
        if m and NVS_WRITERS.match(m.group(1)):
            nvs_callers.add(func)
        if m and m.group(1) == "pd_info_load":
            pd_info_callers.add(func)
    reference_checks(dis)
    for t, allowed in CALLERS.items():
        extra = seen[t] - allowed
        check(not extra, f"{t} called only from {sorted(allowed)}" + (f", also {sorted(extra)}" if extra else ""))
    extra = nvs_callers - NVS_WRITER_CALLERS
    check(not extra, "direct NVS write calls only from ESPHome's refused preference sync"
          + (f", also {sorted(extra)}" if extra else ""))
    if pad:
        check(pd_info_callers == {"_ZN6arcade10doom_startERKNS_8DoomViewERKNS_10DoomConfigE"},
              f"info tables filled by doom_start ({sorted(pd_info_callers)})")

    strings = subprocess.run(["strings", "-a", OTA_BIN], capture_output=True, text=True).stdout.lower()
    for word in ("captive", "improv", "safe_mode", "safe mode"):
        check(word not in strings, f"no '{word}' text in the image")
    home = os.path.expanduser("~").lower()
    check(home not in strings and "/users/" not in strings, "no user paths in the image")

    print(f"\n{len(failures)} failed")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
