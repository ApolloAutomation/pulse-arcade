#!/usr/bin/env python3
# Pulse Arcade
# Copyright (C) 2026 Apollo Automation
# SPDX-License-Identifier: GPL-3.0-or-later
#
# This program is free software: you can redistribute it and/or modify it
# under the terms of the GNU General Public License as published by the Free
# Software Foundation, either version 3 of the License, or (at your option)
# any later version. See the LICENSE file at the top of this project.
"""Pins the build time ESPHome embeds, so a rebuild can match an image.

Usage: scripts/pin_build_time.py TARGET EPOCH
Run after one compile of TARGET, then compile again. ESPHome keeps the
pinned time while the configuration is unchanged.
"""

import json
import os
import re
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    target, epoch = sys.argv[1], int(sys.argv[2])
    build = os.path.join(ROOT, ".esphome", "build", target)
    info = os.path.join(build, "build_info.json")
    cpp = os.path.join(build, "src", "esphome", "core", "build_info_data.cpp")
    if not (os.path.isfile(info) and os.path.isfile(cpp)):
        sys.exit(f"compile {target} once first")
    stamp = time.strftime("%Y-%m-%d %H:%M:%S %z", time.localtime(epoch))
    data = json.load(open(info))
    data["build_time"] = epoch
    data["build_time_str"] = stamp
    with open(info, "w") as f:
        f.write(json.dumps(data, indent=2) + "\n")
    src = open(cpp).read()
    src = re.sub(r"ESPHOME_BUILD_TIME = \d+;", f"ESPHOME_BUILD_TIME = {epoch};", src)
    src = re.sub(r'"\d{4}-\d\d-\d\d \d\d:\d\d:\d\d [-+]\d{4}"', f'"{stamp}"', src)
    with open(cpp, "w") as f:
        f.write(src)
    print(f"{target}: build time pinned to {epoch} ({stamp}); compile again")


if __name__ == "__main__":
    main()
