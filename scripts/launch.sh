#!/bin/sh
# Pulse Arcade
# Copyright (C) 2026 Apollo Automation
# SPDX-License-Identifier: GPL-3.0-or-later
#
# This program is free software: you can redistribute it and/or modify it
# under the terms of the GNU General Public License as published by the Free
# Software Foundation, either version 3 of the License, or (at your option)
# any later version. See the LICENSE file at the top of this project.
# Usage: launch.sh <panel-ip> <pulse-firmware-dir> [probe|game|pad]
set -e
IP="$1"
PULSE_FW="$2"
case "${3:-pad}" in
  probe) T=arcade-moonhub75 ;;
  game) T=arcade-doom-moonhub75 ;;
  pad) T=arcade-doom-ble-moonhub75 ;;
  *) echo "target must be probe, game or pad" >&2; exit 2 ;;
esac
HERE="$(cd "$(dirname "$0")/.." && pwd)"
IMG="$HERE/.esphome/build/$T/build/firmware.ota.bin"
[ -f "$IMG" ] || { echo "build $T first" >&2; exit 1; }
cd "$PULSE_FW"
exec "${ESPHOME:-esphome}" upload gameday.yaml --device "$IP" --file "$IMG"
