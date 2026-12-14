# Pulse Arcade

## What it is

A separate firmware that turns an Apollo M-1 scoreboard into a small arcade
for one session: a first-person shooter engine (doomgeneric) playing the
free Freedoom maps, optionally with an Xbox Wireless Controller. It is
written over Wi-Fi into the panel's spare app slot while Apollo Automation
Pulse, the scoreboard firmware, stays untouched in the other slot. It runs
once: the first thing it does on every boot is point the next boot back at
Pulse, so any restart (power cut, crash, watchdog, the button on the panel's
controller board, `GET /arcade/back`) returns the panel to Pulse with its
settings as they were.

## What you need

- An Apollo M-1 (MoonHub75 controller board) running Apollo Automation
  Pulse, whose bootloader was built with app rollback. `docs/flash-and-return.md`,
  "Before", says how to check.
- A computer with ESPHome 2026.10.2 and a clone of Pulse,
  github.com/ApolloAutomation/gameday-scoreboard-main, at the release the
  panel runs. Pulse's own YAML does the upload.
- For the controller build, an Xbox Wireless Controller on firmware that
  supports Bluetooth LE; `docs/controls.md` lists the models.

## Starting it

Released Apollo Automation Pulse firmware has no arcade button yet. Build an
image (below) and load it from a computer as `docs/flash-and-return.md`
describes; the same page covers getting back to Pulse.

## Known limits

- Apollo M-1 (MoonHub75 pins) only. Do not load it on a scoreboard75 board.
- No sound, two maps (E1M1 and E1M6), and no saved games: saving a game
  ends the run.
- Only Xbox Wireless Controllers over Bluetooth LE. The panel never
  remembers a controller, so it pairs again at every launch.
- Wi-Fi must join within 90 seconds, or the panel goes back to Pulse.
- The darkest shades are lit for very short times (down to about 0.1
  microsecond per refresh on a 4x1 at brightness 16, 0.4 at 64), so on some
  panels the darkest steps may look uneven or slightly coloured.
- A run lasts at most 20 minutes (probe and game builds) or 3 hours
  (controller build, which also returns after 10 minutes without input).
  `docs/controls.md`, "Getting back to Pulse", lists every way back.

## How it works

Three build targets share one component and one safety design:

| Target | YAML | What it shows | Image |
|---|---|---|---|
| Probe | `arcade-moonhub75.yaml` | a test pattern | about 0.76 MB |
| Game | `arcade-doom-moonhub75.yaml` | a first-person shooter engine (doomgeneric) running Freedoom's attract loop, with keys over HTTP | about 5.1 MB |
| Controller | `arcade-doom-ble-moonhub75.yaml` | the game, played with an Xbox Wireless Controller over Bluetooth LE | about 5.3 MB |

The game build is described in `docs/game.md`, the controller build in
`docs/controls.md`. What all three do, in order:

1. Before ESPHome's own `app_main` runs (linker wrap of `app_main`), calls
   `esp_ota_set_boot_partition(esp_ota_get_next_update_partition(NULL))` and
   checks the result; on any failure it restarts at once, and the bootloader's
   rollback (the arcade is still pending verification) boots Pulse.
2. Opens NVS on a read-only copy of the `nvs` partition entry, so neither it
   nor the NVS library can write or repair anything there.
3. Reads Pulse's panel layout, brightness and saved Wi-Fi networks read-only
   and applies the layout to the HUB75 driver before the display starts.
4. Joins Wi-Fi with Pulse's saved networks (most recent first, then ESPHome's
   single saved slot) using the Wi-Fi driver directly, with RAM-only storage.
5. Probe: draws a test pattern: white border, red/green/blue/yellow corners
   (top-left, top-right, bottom-left, bottom-right), panel numbers, "ARCADE"
   and a moving magenta bar. Game: starts Wi-Fi once the display is up, then
   the game task, which draws the engine's frames scaled to the panel.
6. Serves `GET /` (a list of the routes), `GET /arcade/state`, `GET /arcade/frame.bmp`, `GET /arcade/log`,
   `GET /arcade/blackbox` and `GET /arcade/back` on port 80; the game build
   adds `GET /arcade/key?k=<name>&d=<0|1>` and `GET /arcade/picture`
   (picture and view, see `docs/game.md`), the controller build
   `GET /arcade/pad?ble=<0|1>`.
7. Restarts into Pulse if Wi-Fi is not up within 90 s (or is lost, or loses
   its address, for 90 s), after 20 minutes in any case, if the main loop
   stops for about 30 s (RTC watchdog) or 5 s (task watchdog), or when the
   button on the panel's controller board is released. The game build also restarts when the engine
   stops or errors, has not started in 20 s, or has not drawn a frame for
   10 s; there the game task feeds the RTC watchdog, and only while the
   main loop runs too.
   The controller build replaces the 20-minute limit with input rules
   (10 minutes idle, 20 minutes with no controller, 3 hours at most) and
   adds holding the controller's View button, starts Bluetooth 8 s after
   the game's first frame, and restarts within a minute if Bluetooth cannot
   start; see `docs/controls.md`.
8. Drives the panel at Pulse's saved Brightness, but never above 64 (Pulse's
   own power cap), and never above 32 once Pulse has recorded brownouts, so a
   weak supply is unlikely to brown out and make Pulse cap itself.

Every launch also keeps a black box (a few hundred bytes in RTC memory that
survive the restart into Pulse): the start-up steps it reached, why it
restarted and, after a crash, the crash address and backtrace. The next
launch of any of the three builds shows it at `GET /arcade/blackbox`; see
`docs/flash-and-return.md`, "After a failed launch".

See `docs/flash-and-return.md` for loading it onto a panel and getting back.

## Layout

| Path | What |
|---|---|
| `arcade-moonhub75.yaml` | probe config (MoonHub75 / M-1 pins) |
| `arcade-doom-moonhub75.yaml` | game config: the probe plus `game:` and `execute_from_psram: false` |
| `arcade-doom-ble-moonhub75.yaml` | controller config: the game plus `arcade_pad:` |
| `components/arcade/` | the external component: `boot_guard.cpp` (one-shot boot, linker guards), `arcade.cpp` (settings, Wi-Fi, display, HTTP), `blackbox.cpp` (black box writer and crash hook; record layout in `bb_record.h`), `doom_game.cpp` (game task, frame output, game guards; game build only), `doom_picture.cpp` (picture and view settings, their HTTP route; both game builds), plain C++ headers shared with the tests |
| `engine/` | our engine backend, shared by the panel and the host: `pd_port.c` (platform calls, mapped WAD, keys, scripted mode, screen size), `pd_scale.h` (area-filter downscaler), `pd_picture.h` (the picture path: panel model, tone tables, views, scaler, sharpening, presets), `pd_keys.h` (key queue), `pd_libc.h` (libc redirects), `doomgeneric.h`, `core_sources.txt`; controller build: `pd_pad.h` (controller mapping, timers), `pd_pad.c` (keys and turning into the engine, level loop, new game), `pd_info.c` (flash copy of the info tables) |
| `components/arcade_pad/` | the controller build: `pad_ble.cpp` (NimBLE central, HID over GATT), `arcade_pad.cpp` (Bluetooth start, play mode, quit hold, run-time rules), `doom_game_pad.cpp` (its game glue, replacing `arcade/doom_game.cpp`), host-testable headers for the report parser, prompts and panel output |
| `idf_components/pulse_doom/` | ESP-IDF component: engine core + backend, the embedded WAD, PSRAM placement of the engine's statics and heap |
| `idf_components/pulse_doom_pad/` | the same for the controller build, plus `engine/pd_pad.c` and the info tables in PSRAM |
| `third_party/doomgeneric/` | the engine core, vendored unmodified; see `third_party/README.md` |
| `third_party/esp-hub75/` | the HUB75 panel driver (esp-hub75 0.3.5, MIT), modified so the dark bit planes are binary-weighted; see `third_party/README.md` |
| `gamedata/` | the trimmed Freedoom WAD, its build script and Freedoom's licence |
| `host/` | host build of the engine and backend, writes frames as PNG (`make -C host run`; `make -C host run-pad` for the controller build) |
| `scripts/build.sh` | compile a target, verify, run host tests |
| `scripts/launch.sh` | upload a built image to a panel through a Pulse checkout: `scripts/launch.sh <panel-ip> <pulse-checkout>/firmware [probe\|game\|pad]` (`pad` if left out) |
| `scripts/pin_build_time.py` | pin the build time ESPHome embeds, to rebuild an image byte for byte |
| `scripts/verify_build.py` | checks the image header, sdkconfig and linked symbols against the safety rules |
| `scripts/decode_backtrace.py` | turns the black box's crash addresses into function names |
| `tests/` | host tests (`make -C tests`) |
| `docs/flash-and-return.md` | loading, watching, returning, failure table |
| `docs/game.md` | the game build: what runs, HTTP, watchdogs, building, host run, licences |
| `docs/controls.md` | the controller build: pairing, controls, ways back, play mode |

## Build

Use the same ESPHome as Pulse (2026.10.2, ESP-IDF 5.5.6); a different IDF can
change the NVS format. `scripts/build.sh` refuses any other ESPHome version
and `verify_build.py` checks the IDF version in the image.

`requirements.txt` pins that version:

```sh
python3 -m venv .venv && .venv/bin/pip install -r requirements.txt
export ESPHOME=.venv/bin/esphome
export PULSE_DIR=/path/to/gameday-scoreboard-main   # a clone of Pulse
scripts/build.sh probe \
  --pulse /path/to/pulse/firmware.ota.bin   # optional header comparison
scripts/build.sh game
scripts/build.sh pad
```

`build.sh` ends with the host tests, which need `PULSE_DIR`: a clone of
github.com/ApolloAutomation/gameday-scoreboard-main. The tests read three of
its headers (`guard.h`, `layouts.h`, `network_list.h`). They also read the
patched HUB75 driver in `third_party/esp-hub75/`, which every build uses in
place of the copy ESPHome would download (see `third_party/README.md`).

Or step by step:

```sh
$ESPHOME compile arcade-doom-moonhub75.yaml
python3 scripts/verify_build.py --target arcade-doom-moonhub75
make -C tests PULSE_DIR=/path/to/gameday-scoreboard-main
make -C host run       # engine on the host, frames in host/out/
```

The deliverable is the app image only:
`.esphome/build/arcade-moonhub75/build/firmware.ota.bin` (probe),
`.esphome/build/arcade-doom-moonhub75/build/firmware.ota.bin` (game) or
`.esphome/build/arcade-doom-ble-moonhub75/build/firmware.ota.bin`
(controller).

ESPHome embeds the time of the first compile of a build folder in the
image. To rebuild an image byte for byte in a fresh folder, compile once,
pin the time with `scripts/pin_build_time.py TARGET EPOCH`, and compile
again with the build time of the image you want to match. Compare the
SHA-256 of the two `firmware.ota.bin` files to confirm.

Never flash a bootloader or partition table from this project.

### Version and image marker

The arcade's version is `ARCADE_VERSION` in `components/arcade/__init__.py`
(0.2.1), the one place it is set. The component writes it into each
image's app description (`CONFIG_APP_PROJECT_VER`) as
`pulse-arcade-<target> <version>`: `pulse-arcade-probe 0.2.1`,
`pulse-arcade-game 0.2.1` or `pulse-arcade-pad 0.2.1`. A Pulse build that
offers an arcade launch only boots a spare-slot image whose version starts
with `pulse-arcade`. `/arcade/state` reports the same as `fw` and `version`,
plus `app_version` read back from the running image, and
`verify_build.py` fails an image whose version field is anything else.

To regenerate the game data from the Freedoom release, run
`gamedata/build_wad.sh` (details in `gamedata/README.md`). `build.sh` deletes the
`firmware.factory.bin` and `ota_data_initial.bin` that ESPHome writes next to
it, and the verify script fails if they are there.

Before the first load on a panel, confirm its bootloader was built with app
rollback; see `docs/flash-and-return.md`, "Before".

## Safety design

- **One-shot boot.** `-Wl,--wrap=app_main` puts the boot switch ahead of
  everything ESPHome does, including opening NVS and `arch_init()`.
- **Never marks an image valid.** `CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE` is
  off in this app, ESPHome's `arch_init()` call is compiled out
  (`USE_OTA_ROLLBACK` defined) and the function is wrapped to a no-op as well;
  the verify script checks it is not linked at all. No `ota` or `safe_mode`.
- **Never writes Pulse's settings.** NVS is mounted read-only, every
  `nvs_open` is forced to `NVS_READONLY`, `nvs_flash_erase*` restarts instead
  of erasing, and `esp_partition_write/erase` refuse every partition except
  `otadata`. Wi-Fi NVS and PHY calibration storage are compiled out. No
  `wifi`, `captive_portal`, `improv`, `api`, restoring entities or globals:
  the component allows only an explicit list of top-level blocks (and only
  `gpio` binary sensors) and refuses to build otherwise. `/arcade/log` leaves
  out ESP-IDF's own lines, which can name the network.
- **Controller build.** NimBLE's NVS persistence is compiled out, so
  pairing keys stay in RAM, and the verify script checks that no NimBLE
  store or advertising code is linked. A fresh random Bluetooth address each
  start. The same linker guards, watchdogs and restarts apply.
- **Every reference checked.** For all three builds the verify script finds
  every reference to an NVS or flash writer, as a call, a literal-pool load
  or a pointer in data, and fails on any referrer outside a fixed list:
  the guard wraps, ESPHome's refused preference sync, the Wi-Fi driver's
  function table (which must open NVS through the read-only wrap) and the
  flash driver's own tables.
- **Watchdogs.** Panic reboots, task watchdog (5 s, idle tasks watched),
  interrupt watchdog, brownout detector, plus the RTC watchdog armed for 30 s
  (system reset, then a chip reset 5 s later) and fed by the main loop.
- **Partition table.** The boot switch restarts unless the table has exactly
  two app slots, no factory app and an otadata partition.
- **Pulse's boot log.** Pulse keeps a boot log in RTC slow memory at
  `0x50000000`-`0x5000003F`. Each arcade image puts a never-initialised
  64-byte placeholder there (`.rtc_noinit`, neither loaded by the
  bootloader nor cleared at start), so its own RTC data (32 bytes of
  ESP-IDF's sleep code) starts at `0x50000040`. The verify script checks
  that no segment of the image and no other section covers that range.
- **Black box.** Kept at a fixed address in RTC slow memory
  (`0x50001C00`-`0x50001FFF`) that no build of this project nor Pulse
  places anything in (the verify script checks this project's side). It
  is not flash and not NVS, holds no network names or passwords, and is
  lost on a power cut.

## License

Copyright (C) 2026 Apollo Automation.

Pulse Arcade is free software: you can redistribute it and modify it under
the terms of the GNU General Public License, version 3 or (at your option)
any later version. The combined firmware image is licensed the same way. See
`LICENSE` for the full text.

The images link Espressif's precompiled Wi-Fi, PHY and Bluetooth libraries
from ESP-IDF 5.5.6 (Apache-2.0, distributed by Espressif as binaries).

For the files Apollo Automation holds the copyright to: as an additional
permission under GNU GPL version 3 section 7, you may link this program with
the Espressif ESP-IDF precompiled libraries.

## Source for the firmware images

Every prebuilt image is published as a release of this repository,
github.com/ApolloAutomation/pulse-arcade. The source for an image is the tag
of the same version: this tree, including `third_party/` and `gamedata/`. It
builds with ESPHome 2026.10.2 (ESP-IDF 5.5.6, the modified esp-hub75 0.3.5 in
`third_party/esp-hub75/`) as described
under Build, and each release also carries the generated sdkconfig and the
image SHA-256. The source stays available for at least three years after the
last release of that version.

## Third-party notices

The full licence texts these notices refer to are in `LICENSES/`;
`LICENSES/README.md` says which file covers which project. Every release
image comes with that folder, or a link to it.

- **ESPHome** (C++ runtime and code generation): GPLv3, with parts under the
  MIT license. https://esphome.io
- **ESP-IDF** 5.5.6 and its components (FreeRTOS kernel: MIT; lwIP:
  BSD-3-Clause; wpa_supplicant: BSD; Mbed TLS: Apache-2.0; newlib:
  BSD-style), including Espressif's precompiled Wi-Fi, PHY and Bluetooth
  libraries: Apache-2.0, Copyright Espressif Systems (Shanghai) Co. Ltd.
  Texts: `LICENSES/Apache-2.0.txt`, `LICENSES/MIT-FreeRTOS.txt`,
  `LICENSES/BSD-lwIP.txt`,
  `LICENSES/BSD-wpa_supplicant.txt`, `LICENSES/newlib.txt`.
- **NimBLE** (Apache Mynewt NimBLE Bluetooth LE host, shipped in ESP-IDF
  5.5.6 under `components/bt/host/nimble`) and Espressif's Bluetooth LE
  controller library: Apache-2.0. Controller build only. Its NOTICE is
  `LICENSES/NOTICE-NimBLE.txt`.
- **esp-hub75** driver 0.3.5 (github.com/esphome-libs/esp-hub75, commit
  `a3347e92`; esphome/esp-hub75 on the ESP Component Registry): MIT,
  Copyright (c) 2025 Stuart Parmenter. **Modified**: a copy is carried in
  `third_party/esp-hub75/` with its `LICENSE`, and every build uses it in
  place of the registry copy ESPHome's `hub75` display platform would
  fetch. Apollo Automation's changes (2026, same MIT licence) give the bit
  planes the driver shows once shorter output-enable windows, halved per
  plane, so every plane is binary-weighted; evaluate its brightness curve
  in exact integers; and add `include/hub75_oe_weights.h`, which the driver
  and `engine/pd_picture.h` both use. The full list is at the end of
  `third_party/esp-hub75/README.md`. `engine/pd_picture.h` also follows
  the driver's CIE 1931 table and its choice of how many planes are shown
  once, under the same MIT licence. Text: `LICENSES/MIT-esp-hub75.txt`.
- **Apollo Automation Pulse**: the settings key names, struct layouts, layout
  validity rule, wiring-to-driver mapping and the configuration access pattern
  follow Pulse's `saved_networks` and `panel_layout` components. MIT License,
  Copyright (c) 2026 Brandon Harvey, Copyright (c) 2026 Apollo Automation.
  The power-log key and brownout cap follow Pulse's `gameday` power guard.
  The host tests include Pulse's `network_list.h`, `layouts.h` and
  `guard.h` from a Pulse checkout at build time.

  > Permission is hereby granted, free of charge, to any person obtaining a
  > copy of this software and associated documentation files (the
  > "Software"), to deal in the Software without restriction, including
  > without limitation the rights to use, copy, modify, merge, publish,
  > distribute, sublicense, and/or sell copies of the Software, and to permit
  > persons to whom the Software is furnished to do so, subject to the
  > following conditions: The above copyright notice and this permission
  > notice shall be included in all copies or substantial portions of the
  > Software. THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
  > EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
  > MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN
  > NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM,
  > DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR
  > OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE
  > USE OR OTHER DEALINGS IN THE SOFTWARE.

- **doomgeneric** (Chocolate Doom based engine core), vendored in
  `third_party/doomgeneric/`: GPL-2.0-or-later (sha1.c GPL-3.0-or-later);
  used here under version 3 or later. Copyright (C) 1993-1996 Id Software,
  Inc.; Copyright (C) 2005-2014 Simon Howard; Copyright (C) 1998-2001 Free
  Software Foundation, Inc. (sha1.c, from GnuPG); and the other holders
  named in the file headers. Upstream https://github.com/ozkl/doomgeneric at
  commit `e257a095`. Our backend in `engine/` replaces the upstream platform
  glue and is GPL-3.0-or-later.
- **Freedoom** game data (`gamedata/pulse-e1m1-e1m6.wad`, trimmed from
  Freedoom 0.13.0 `freedoom1.wad`): BSD 3-clause licence.

  > Copyright © 2001-2024
  > Contributors to the Freedoom project.  All rights reserved.
  >
  > Redistribution and use in source and binary forms, with or without
  > modification, are permitted provided that the following conditions are
  > met:
  >
  >   * Redistributions of source code must retain the above copyright
  >     notice, this list of conditions and the following disclaimer.
  >   * Redistributions in binary form must reproduce the above copyright
  >     notice, this list of conditions and the following disclaimer in the
  >     documentation and/or other materials provided with the distribution.
  >   * Neither the name of the Freedoom project nor the names of its
  >     contributors may be used to endorse or promote products derived from
  >     this software without specific prior written permission.
  >
  > THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS
  > IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED
  > TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A
  > PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER
  > OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
  > EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
  > PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
  > PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF
  > LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING
  > NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
  > SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
  >
  > For a list of contributors to the Freedoom project, see the file
  > CREDITS.

  The CREDITS file is `gamedata/CREDITS.freedoom.txt`.

## Trademark

"DOOM" is a registered trademark of id Software LLC, a ZeniMax Media
company. Pulse Arcade is not affiliated with, endorsed or sponsored by id
Software, ZeniMax Media, Microsoft or the Freedoom project. It contains no
id Software game data: it runs the doomgeneric engine (GPL) with Freedoom
game data (BSD-3-Clause). doomgeneric is the upstream project's name.
