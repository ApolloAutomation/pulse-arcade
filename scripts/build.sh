#!/bin/sh
# Pulse Arcade
# Copyright (C) 2026 Apollo Automation
# SPDX-License-Identifier: GPL-3.0-or-later
#
# This program is free software: you can redistribute it and/or modify it
# under the terms of the GNU General Public License as published by the Free
# Software Foundation, either version 3 of the License, or (at your option)
# any later version. See the LICENSE file at the top of this project.
# Builds one target, checks the image, runs host tests.
# Usage: scripts/build.sh [probe|game|pad] [--pulse PULSE_OTA_BIN]
set -e
cd "$(dirname "$0")/.."
ESPHOME="${ESPHOME:-esphome}"
TARGET=arcade-moonhub75
case "${1:-}" in
  probe) shift ;;
  game|doom) TARGET=arcade-doom-moonhub75; shift ;;
  pad|ble) TARGET=arcade-doom-ble-moonhub75; shift ;;
  ""|-*) ;;
  *) echo "target must be probe, game or pad" >&2; exit 2 ;;
esac
# Pulse's NVS format: ESPHome 2026.10.2, IDF 5.5.6.
"$ESPHOME" version | grep -qx 'Version: 2026.10.2' || {
  echo "need ESPHome 2026.10.2, found: $("$ESPHOME" version)" >&2
  exit 1
}
"$ESPHOME" compile "$TARGET.yaml"
# Images with a bootloader must never be uploaded.
OUT=".esphome/build/$TARGET/build"
rm -f "$OUT/firmware.factory.bin" "$OUT/ota_data_initial.bin"
python3 scripts/verify_build.py --target "$TARGET" "$@"
make -C tests
ls -l "$OUT/firmware.ota.bin"
