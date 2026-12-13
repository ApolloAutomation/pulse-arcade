# Third-party code

## doomgeneric

- Upstream: https://github.com/ozkl/doomgeneric
- Commit: `e257a09527062bfb986b6e5e0780839b6cbd5b71` (2026-10-11)
- Licence: GNU General Public License, version 2 or (at your option) any
  later version, as the engine file headers say, with one exception below.
  `LICENSE` here is the upstream copy of the GPLv2 text. This project uses the engine under the
  "any later version" option, as part of a GPL-3.0-or-later whole. One
  compiled file, sha1.c (from GnuPG, Copyright (C) 1998-2001 Free Software
  Foundation, Inc.), is GPL-3.0-or-later, so the engine as a whole can only
  be used under GPLv3 or later.
- Copyright holders named in the file headers include Id Software, Inc.
  (1993-1996), Simon Howard (2005-2014), Raven Software (1993-2008),
  Free Software Foundation, Inc. (1998-2001, sha1.c), Andrey Budko,
  David Flater and Ben Ryves. Every header is kept as it was.

`doomgeneric/doomgeneric/` holds the Chocolate Doom based engine core,
unmodified. Left out on purpose:

| Upstream file | Why it is left out |
|---|---|
| `doomgeneric.c`, `doomgeneric.h` | Small platform glue without a licence header. Replaced by our own `engine/pd_port.c` and `engine/doomgeneric.h` (GPL-3.0-or-later), which declare the same interface names. |
| `doomgeneric_*.c` | Platform backends for desktop systems (SDL, X11, Windows, Allegro, emscripten, ...). Our backend is `engine/pd_port.c`. |
| `dummy.c`, `doom.h` | Headerless stubs. `engine/pd_port.c` defines the two variables and the empty function `dummy.c` provided; `doom.h` was not included anywhere. |
| `Makefile*`, `*.vcxproj*`, `*.sln`, `screenshots/` | Upstream build files and images. |

Not every vendored file is compiled. `engine/core_sources.txt` lists the 77
core files both builds compile; `w_file_stdc.c`, the sound and music
backends (`i_sdl*`, `i_allegro*`), `gusconf.c`, `mus2mid.c` and `icon.c`
are kept but unused. The build compiles without `FEATURE_SOUND`, so
sound and music are stubs. Three kept files carry no header of their own
(`config.h`, a generated settings header that is compiled; `mus2mid.h` and
`icon.c`, unused); they come from the same upstream tree and its GPL
licence.

No engine file is patched. Two engine files are built differently in the
controller build only (`idf_components/pulse_doom_pad/`, `host/Makefile`):

- `i_input.c` is compiled with `-DDG_GetKey=pd_pad_get_key`, so key events
  pass through `engine/pd_pad.c` first (controller keys, then the usual key
  queue, then one mouse-style turning and walking event per game tic).
- `info.c` is compiled a second time inside `engine/pd_info.c` with its
  three tables renamed (`states`, `mobjinfo`, `sprnames` become
  `pd_rom_*`). The linker places that copy in flash and the engine's own
  tables in PSRAM, which starts zeroed; `pd_info_load()` copies them over
  before the engine starts.

`engine/pd_pad.c` also sets the engine's `key_prevweapon`/`key_nextweapon`
bindings, sends the player to the other map in the game data when a map is
finished (it rewrites `wminfo.next` during the intermission), and starts a
new game with `G_DeferedInitNew` when a button is pressed on the title.

Engine behaviour on this platform comes from:

- `engine/pd_libc.h`, force-included into every core file: `fopen` opens
  only the embedded IWAD (read-only, via `fmemopen`), `mkdir`, `remove` and
  `system` do nothing, and `exit` ends in the platform's fatal hook. On the
  panel, `malloc` and friends allocate from PSRAM.
- `engine/pd_port.c`: the `DG_*` functions, the read-only memory-mapped WAD
  file class (the core looks it up as `stdc_wad_file`), the key queue and
  the scripted attract mode.
- Command-line style arguments: `-iwad freedoom1.wad -mb 4 -gameversion
  ultimate -nogui`, plus `-warp 1 1 -skill 1` for the scripted mode.

To update: replace `doomgeneric/doomgeneric/` with the new upstream files,
delete the left-out files above, record the commit here, then run
`make -C host run` and look at the frames before building the firmware.

## NimBLE and the Bluetooth controller (controller build)

- The NimBLE host and Espressif's Bluetooth LE controller library, as
  shipped in ESP-IDF 5.5.6 (`components/bt`). Apache License 2.0. Not
  vendored here; ESP-IDF provides them at build time. Our HID host
  (`components/arcade_pad/pad_ble.cpp`) only calls the NimBLE API.
- Configured as a central only (no advertising, one connection), with
  NVS persistence off so bonds stay in RAM.

## Xbox controller report layout (knowledge only, no code)

`components/arcade_pad/xbox_report.h` is written from the report field
layout as documented in SDL's HIDAPI Xbox One driver,
`src/joystick/hidapi/SDL_hidapi_xboxone.c` (https://github.com/libsdl-org/SDL,
main branch read on 2026-12-13, zlib licence): the Bluetooth state report
(ID 1) carries the four sticks as 16-bit values centred on 0x8000, the two
triggers as 10-bit values, the hat switch 1 to 8 clockwise from up, then
button bytes whose bits differ between the 16-byte report of early Xbox One
S firmware (A, B, X, Y, LB, RB, View, Menu, then LS, RS) and the 17-byte
report of firmware 5.x (A 0x01, B 0x02, X 0x08, Y 0x10, LB 0x40, RB 0x80,
then View 0x04, Menu 0x08, Xbox 0x10, LS 0x20, RS 0x40, then Share). Over
GATT the report ID is not sent, so the panel sees 15 and 16 bytes. No SDL
code is copied; no GPL-2.0-only source (Linux hid-microsoft, xpadneo) was
used.
