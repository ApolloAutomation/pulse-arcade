#!/usr/bin/env python3
# Pulse Arcade
# Copyright (C) 2026 Apollo Automation
# SPDX-License-Identifier: GPL-3.0-or-later
#
# This program is free software: you can redistribute it and/or modify it
# under the terms of the GNU General Public License as published by the Free
# Software Foundation, either version 3 of the License, or (at your option)
# any later version. See the LICENSE file at the top of this project.
"""Turns black box addresses into function names.

Usage:
  curl -s http://<panel-ip>/arcade/blackbox > bb.json
  scripts/decode_backtrace.py bb.json            # the previous launch
  scripts/decode_backtrace.py bb.json --record current
  scripts/decode_backtrace.py --elf PATH 0x42001234 0x4037abcd

The ELF is picked by the record's elf_sha (the first 8 hex digits of the
sha256 of firmware.elf) among this project's three build folders; --elf
overrides that. Addresses only decode against the exact build that ran.
"""

import argparse
import glob
import hashlib
import json
import os
import shutil
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TARGETS = ["arcade-moonhub75", "arcade-doom-moonhub75", "arcade-doom-ble-moonhub75"]
ADDR2LINE = "xtensa-esp32s3-elf-addr2line"


def addr2line():
    env = os.environ.get("XTENSA_BIN")
    if env:
        return os.path.join(env, ADDR2LINE)
    found = shutil.which(ADDR2LINE)
    if found:
        return found
    pats = [
        "~/Library/Caches/esphome/idf/tools/xtensa-esp-elf/*/xtensa-esp-elf/bin/",
        "~/.cache/esphome/idf/tools/xtensa-esp-elf/*/xtensa-esp-elf/bin/",
        "~/.espressif/tools/xtensa-esp-elf/*/xtensa-esp-elf/bin/",
        "~/.platformio/packages/toolchain-xtensa-esp-elf/bin/",
        "~/.platformio/packages/toolchain-xtensa-esp32s3/bin/",
    ]
    for p in pats:
        hits = sorted(glob.glob(os.path.expanduser(p) + ADDR2LINE))
        if hits:
            return hits[-1]
    sys.exit(f"cannot find {ADDR2LINE}; set XTENSA_BIN to the toolchain's bin folder or pass --addr2line")


def elf_for(sha):
    found = []
    for t in TARGETS:
        elf = os.path.join(ROOT, ".esphome", "build", t, "build", "firmware.elf")
        if os.path.isfile(elf):
            digest = hashlib.sha256(open(elf, "rb").read()).hexdigest()
            found.append((t, digest[:8]))
            if digest.startswith(sha.lower()):
                return elf, t
    known = ", ".join(f"{t} {d}" for t, d in found) or "none built"
    sys.exit(f"no build here has ELF sha {sha} (have: {known}); rebuild that image or pass --elf")


def decode(tool, elf, addrs):
    if not addrs:
        return
    out = subprocess.run([tool, "-pfiaC", "-e", elf] + addrs, capture_output=True, text=True)
    sys.stdout.write(out.stdout)
    if out.returncode != 0:
        sys.stderr.write(out.stderr)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("input", nargs="?", help="saved /arcade/blackbox JSON, or - for stdin")
    ap.add_argument("addresses", nargs="*", help="raw addresses instead of a JSON file")
    ap.add_argument("--record", choices=["previous", "current"], default="previous")
    ap.add_argument("--elf", help="firmware.elf of the build that ran")
    ap.add_argument("--addr2line", help="path to " + ADDR2LINE)
    args = ap.parse_args()
    tool = args.addr2line or addr2line()

    if args.input and args.input.startswith("0x"):
        if not args.elf:
            sys.exit("raw addresses need --elf")
        decode(tool, args.elf, [args.input] + args.addresses)
        return
    if not args.input:
        sys.exit(__doc__)
    text = sys.stdin.read() if args.input == "-" else open(args.input).read()
    rec = json.loads(text).get(args.record)
    if rec is None:
        sys.exit(f"no {args.record} record")
    elf, target = (args.elf, "given") if args.elf else elf_for(rec["elf_sha"])
    print(f"{args.record}: {rec['target']} launch {rec['launch']}, ELF {rec['elf_sha']} ({target}), "
          f"crc {'ok' if rec['crc_ok'] else 'BAD'}")
    print(f"ended by: {rec['reason']} {rec['why']!r}, last error {rec['last_error']}, last at {rec['last_ms']} ms")
    for c in rec["crumbs"]:
        print(f"  {c['ms']:>8} ms  {c['stage']:<22} {c['arg']}")
    p = rec.get("panic")
    if not p:
        print("no panic recorded")
        return
    print(f"panic: {p['kind']} cause {p['cause']} ({p['what']}) on core {p['core']} in task {p['task']!r}, "
          f"excvaddr {p['excvaddr']}")
    decode(tool, elf, [p["pc"], p["a0"]] + p["backtrace"])


if __name__ == "__main__":
    main()
