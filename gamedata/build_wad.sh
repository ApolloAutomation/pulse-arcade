#!/bin/sh
# Pulse Arcade
# Copyright (C) 2026 Apollo Automation
# SPDX-License-Identifier: GPL-3.0-or-later
#
# This program is free software: you can redistribute it and/or modify it
# under the terms of the GNU General Public License as published by the Free
# Software Foundation, either version 3 of the License, or (at your option)
# any later version. See the LICENSE file at the top of this project.
# Rebuilds gamedata/pulse-e1m1-e1m6.wad from the Freedoom 0.13.0 release.
# Usage: gamedata/build_wad.sh [freedoom-0.13.0.zip]
# Without an argument it downloads the release zip.
set -eu
cd "$(dirname "$0")"
ZIP_URL=https://github.com/freedoom/freedoom/releases/download/v0.13.0/freedoom-0.13.0.zip
# From the release's signed CHECKSUM file.
ZIP_SHA256=3f9b264f3e3ce503b4fb7f6bdcb1f419d93c7b546f4df3e874dd878db9688f59
MAPS="E1M1 E1M6"
OUT=pulse-e1m1-e1m6.wad
ENGINE=../third_party/doomgeneric/doomgeneric

WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
if [ $# -ge 1 ]; then
  cp "$1" "$WORK/freedoom.zip"
else
  curl -fsSL -o "$WORK/freedoom.zip" "$ZIP_URL"
fi
echo "$ZIP_SHA256  $WORK/freedoom.zip" | shasum -a 256 -c -
unzip -q -j "$WORK/freedoom.zip" 'freedoom-0.13.0/freedoom1.wad' 'freedoom-0.13.0/COPYING.txt' \
  'freedoom-0.13.0/CREDITS.txt' -d "$WORK"

python3 -I tools/trimwad.py "$WORK/freedoom1.wad" "$ENGINE" "$OUT" $MAPS
python3 -I tools/wadinfo.py "$OUT" > "$OUT.lumps.txt"
python3 -I - "$OUT" >> "$OUT.lumps.txt" <<'EOF'
import struct, sys
d = open(sys.argv[1], 'rb').read()
_, n, off = struct.unpack_from('<4sii', d, 0)
for i in range(n):
    pos, size, name = struct.unpack_from('<ii8s', d, off + 16 * i)
    print(f"{i:5} {name.rstrip(b'\0').decode('latin1'):8} {size}")
EOF
cp "$WORK/COPYING.txt" COPYING.freedoom.txt
cp "$WORK/CREDITS.txt" CREDITS.freedoom.txt
python3 -I tools/checkwad.py "$OUT" "$ENGINE"
shasum -a 256 "$OUT"
