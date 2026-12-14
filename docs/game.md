# The game build

`arcade-doom-moonhub75.yaml` is the probe plus a first-person shooter
engine (doomgeneric, a Chocolate Doom port) playing Freedoom data. It keeps
every safety rule of the probe: the same boot switch before ESPHome starts,
read-only NVS, the same linker guards, Wi-Fi from Pulse's saved networks
with RAM-only storage, the same watchdogs and time limits, and the same way
back. Load it and return exactly as `flash-and-return.md` describes, with
the game's image path below.

## What runs

After the boot switch and settings read, the panel starts dark. Once the
display driver is up, the arcade sets Pulse's brightness, starts Wi-Fi and
starts the game task. The engine runs its attract loop on its own: title
screen, then Freedoom's demo on E1M6, then the credits page, and so on.

| Thing | Value |
|---|---|
| Engine picture | 320x200, 8-bit palette, low detail (160 columns doubled), status bar shown (the TALL view, and CROP on a square panel, have the engine draw a full-height view without it) |
| Picture and view | chosen for the panel layout unless the YAML says otherwise: `FILL` on a 2x2, `CROP` on every other layout, `NATURAL` everywhere; see "Views per panel layout" below |
| Scaling | area filter: each panel pixel is the average of the source area it covers, in linear light (except ORIGINAL) |
| Gamma | engine level 2, kept on on purpose (without it the panel is far too dark), then the picture setting's own tone curve |
| Sound | none |
| Engine heap | 4 MB in PSRAM (`zone_mb`, 2 to 6) |
| Game task | 48 KB stack in PSRAM, core 1, same priority as ESPHome's loop |
| Game data | `gamedata/pulse-e1m1-e1m6.wad`, 4.0 MB, read in place from flash |

Set `game: autoplay: true` in the YAML to run a scripted walk through E1M1
instead of the demos (it walks, turns away from walls, opens doors and
fires). The demos are the default; the scripted walk is for watching the
engine without anyone playing.

In the game build, reaching a map that is not in the game data (finishing
E1M1 asks for E1M2; the controller build loops instead), choosing Quit in the menu, saving a game (there is nowhere to
write it, so the engine stops with an error), or any engine error ends the
run: the panel restarts into Pulse. Loading a game finds no saves and does
nothing.

## Picture

An LED panel is not a monitor. Each colour of each LED is lit in bit
planes, one per bit of the colour code, each for a time in proportion to
its weight. To keep the refresh rate up on long chains, the driver shows
the lowest few planes only once per refresh instead of repeating them.
Earlier versions also lit those planes for as long as the next one up, so
they all weighed the same: on a 2x2, 3x1 or 4x1 panel a colour had only 34
brightness steps and the darkest was about 3% of full white (where a
monitor shows 0.2% to 1%). Dark greys came out either black or a fairly
bright grey, with black speckles, and the picture looked washed out.

This version carries its own copy of the panel driver
(`third_party/esp-hub75/`) that lights each of those planes for half as
long as the one above it, so every plane has its true weight. The refresh
rate is the same. On every layout a colour now has 174 steps (all the
steps the driver's brightness table has), and the darkest is about 0.4% of
full white (L* about 3.5 instead of 20). The arcade works out the exact
light of every step at start, from the layout Pulse saved and the
brightness it runs at, with the same arithmetic the driver uses, and builds
the picture tables for that.

The picture setting builds its colour tables for the panel: it knows the
driver's steps for this layout and brightness and picks, for every colour,
the step that looks closest to what a monitor would show. Only shades
darker than about 40% of the first step go to black (the very darkest
codes). The tone curve works on each colour's brightness only, so browns
stay brown instead of turning red or olive. Tables are rebuilt only when
the setting or the game's palette changes, so this costs nothing per pixel.

The settings below are in the order Y steps through them, best first.

| Picture | What it does |
|---|---|
| `NATURAL` | panel-aware steps tuned to look like the game on a monitor: same overall brightness, real blacks, a little extra contrast and colour; the default |
| `PUNCHY` | darker and harder than `NATURAL`: more contrast and gamma, more shades to black |
| `VIVID` | `PUNCHY` with much stronger colour, light sharpening, highlights eased |
| `DEEP` | darker mid-tones, light sharpening, highlights eased |
| `SHARP+DEEP` | about `DEEP`'s tone with stronger sharpening and a narrower scaling filter for crisper edges |
| `ORIGINAL` | the earlier picture, for comparison: colours as the game sends them, averaged as stored |

Sharpening only steepens soft edges and never goes past the brightest or
darkest pixel next to it, so there are no light or dark halos around the
status bar's numbers. No setting dithers; `dither=1` over Wi-Fi turns a
2x2 dither between the panel's steps on, which can show as a fine texture.

## Views per panel layout

The engine draws a 320x200 frame whose pixels are 1.2 times taller than
wide (it is meant to be shown at 4:3): a 3D view 168 rows tall with the
status bar below it, or, at the engine's largest screen size, a 3D view
200 rows tall and no status bar. Each view maps that frame onto the panel
differently:

| View | 2x2 (128x128) | 1x1 (64x64) | 2x1 (128x64) | 3x1 (192x64) | 4x1 (256x64) |
|---|---|---|---|---|---|
| `LETTERBOX` | 128x96, 4:3, black rows above and below | 64x48, as 2x2 | whole panel, source rows 33-166 | 85x64 at 4:3 in the middle | 85x64 in the middle |
| `FILL` | the whole frame on the whole panel, a third taller than 4:3 | as 2x2 | the whole frame, squashed to half height | squashed more | squashed most |
| `TALL` | no status bar: the full-height view on the whole panel, a third taller than true | as 2x2 | the middle 100 rows of that view, same stretch | the middle 67 rows | the middle 50 rows |
| `CROP` | no status bar, true shape: the middle 240 of 320 columns of the full-height view | as 2x2 | true shape, full width: the middle 133 rows of the 3D view | full width, middle 89 rows | full width, middle 67 rows |

`CROP` keeps circles round and the horizon in the middle of the panel on
every layout: on wide panels it takes the full width of the 3D view and
cuts rows above and below the horizon to the panel's shape; on square
panels it takes the full height and cuts the sides. `TALL` keeps a third
more height than true; `FILL` keeps the status bar but stretches. `LETTERBOX`
has the true shape of the whole frame with black bars.

The views are chosen at start from the panel layout:

| Layout | Panel | View | Picture | Why |
|---|---|---|---|---|
| 2x2 | 128x128 | `FILL` | `NATURAL` | enough pixels for the whole frame and the status bar |
| 1x1 | 64x64 | `CROP` | `NATURAL` | every pixel goes to the scene: the status bar is unreadable at this size; true shape, the weapon in full, the scene bigger than in `TALL` |
| 2x1 | 128x64 | `CROP` | `NATURAL` | true shape at full width, horizon centred, top of the weapon in view |
| 3x1 | 192x64 | `CROP` | `NATURAL` | as 2x1; the band around the horizon is narrower, so the weapon is below the picture |
| 4x1 | 256x64 | `CROP` | `NATURAL` | as 3x1 |

`NATURAL` is the default on every layout: it is built from each layout's own
brightness steps (above), and the host comparison (`make -C host
run-picture`) showed no layout where another setting looked closer to the
game.

Title pages, the level tally, the finale and the menu are whole 320x200
pictures, not views of the game. In `CROP` and `TALL` they are shown whole
at 4:3 (with black bars) rather than cropped or stretched: 128x96 on a 2x2,
64x48 on a 1x1, 85x64 in the middle of 2x1, 3x1 and 4x1 panels. `FILL` and
`LETTERBOX` show them as they show the game.

### Menus on each panel layout

While the game's menu is open, the panel leaves the view (and X and Y) as
they were and shows only the part of the screen the menu is drawn on, as
large as it fits, with black around it: the menu's items, the skull that
marks the selection and, when it costs little, the title above them. The
title is either shown whole or left out, never cut. Source pixels stay
square (a menu looks a little flatter than on a monitor) and are never
enlarged more than twice. At full size each game pixel is one panel pixel,
exactly; smaller sizes use the narrow filter, which keeps letters crisper
than the plain average. When a list does not fit at a readable size (about
three quarters of full size), the panel fits its width and shows only
whole rows around the selection, moving as the selection moves; the rest
of the panel stays black rather than showing part of a row. The title
then shows only at the top of the list, and only if it costs at most 15%
of the rows shown. Opening, closing or scrolling a menu redraws the whole panel.
The help pages (Read This) and the title, tally and finale pages are shown
as before.

The size the menu text is shown at, with full size = one panel pixel per
game pixel (the menu's big letters are 15 game pixels tall). "Whole" means
every row and the title; "items whole" means every row with the title
left out; "N rows" means the list scrolls, N whole rows at a time, with the
title left out:

| Menu | 2x2 (128x128) | 1x1 (64x64) | 2x1 (128x64) | 3x1 (192x64) | 4x1 (256x64) |
|---|---|---|---|---|---|
| Main | 94%, items whole | 47%, items whole | 94%, three or four rows | full size, three or four rows | full size, three or four rows |
| Options | 58%, whole | 28%, whole | 58%, six rows | 86%, four rows | full size, three or four rows |
| Sound volume | 70%, whole | 34%, whole | 70%, items whole | 88%, items whole | 88%, items whole |
| Episode | 59%, whole | 30%, whole | 59%, whole | 88%, items whole | 88%, items whole |
| Skill | 55%, whole | 27%, whole | 55%, items whole | 81%, four rows | full size, three rows |
| Load and save | 53%, whole | 27%, whole | 53%, items whole | 81%, four rows | full size, three rows |
| Quit question | 58% | 28% | 58% | 88% | full size |

Easy to read: everything at 80% or more, and the main menu at 94%. Readable
up close: 53% to 70% (letters 8 to 10 panel rows tall). Not readable: the
1x1 except, just, the main menu; the help pages on every layout; the
question boxes' own small text below full size. In the controller build the
questions also show as a plain line at the top of the panel, on every
layout, while the controller is connected: **QUIT GAME?**, **END GAME?** or
**NIGHTMARE?** with **Y=YES B=NO**, or **PRESS A** for a message that only
needs a key. **CONTROLLER LOST**, the pairing prompts and a picture or view
name after Y or X take that line's place while they show. The game build
has no such line.

To choose differently, set `picture` and `view` under `game:` in the YAML:
`AUTO` (the default) is the table above, one name applies to every layout,
and a map sets layouts one by one, the rest staying `AUTO`:

```yaml
    picture: AUTO
    view: {1x1: TALL, 2x2: CROP}
```

### Small and wide panels

- The status bar's numbers and the game's own messages (top left:
  "picked up a clip" and so on) are drawn by the game for a 320x200
  screen and shrunk to the panel. On a 2x2 they are hard to read; on a 1x1
  and on 2x1, 3x1 and 4x1 panels (64 rows) the messages cannot be read at
  all. In `CROP` the messages are mostly outside the picture. The menu is
  enlarged instead; see "Menus on each panel layout" above.
- Nothing needs the menu. In the controller build any button starts a new
  game from the title or demo, holding View or Share for 2 seconds goes
  back to Pulse, and Y answers the menu's quit question. In the game build,
  over Wi-Fi: `escape`, then `enter` three times (new game, episode,
  skill) starts a game; `/arcade/back` or the button on the panel's
  controller board (the board the panels plug into) goes back.
- On 3x1 and 4x1 panels the weapon is below the `CROP` picture (only the
  band around the horizon fits a 3:1 or 4:1 panel at the true shape); X
  switches to `FILL` to see it and the status bar.

In the controller build, Y and X change the picture and view while you play
(`docs/controls.md`). In both game builds they can be changed over Wi-Fi:

```sh
curl -s 'http://<panel-ip>/arcade/picture?preset=DEEP&view=crop'
curl -s 'http://<panel-ip>/arcade/picture?gamma=130&black=10&sharp=40'
curl -s 'http://<panel-ip>/arcade/picture'      # the current values
```

Any subset of `preset` (a name; write `SHARP%2BDEEP` or `sharp-deep`),
`view`, `gamma` (x100, 50 to 300), `black` (0 to 64: colour codes up to
this go black), `contrast` (x100, 50 to 200), `sat` (colour, x100, 0 to
250), `sharp` (0 to 100), `rolloff` (highlights, 0 to 100), `linear`,
`led` and `dither` (0 or 1), `resample` (`area` or `sharp`) and `detail`
(1: the game draws all 320 columns, slower). `preset` resets the other
values first; changing any of them after shows `CUSTOM`. The answer and
`/arcade/state` (`picture`) give the values in use, plus `panel_low_planes`
(the bit planes the driver shows once per refresh, each lit for a shorter
time), `panel_levels` (the light levels each colour has, black included),
`panel_brightness` (the brightness the picture tables were built for) and
`render_us` (time per frame for the picture). Nothing is saved.

Brightness stays Pulse's saved setting, at most 64: a frame of the game
lights far more of the panel than Pulse's screens. The number of steps is
the same at any brightness; on a 4x1 at brightness 16 the darkest step is
lit for only about 0.1 microsecond per refresh, which some panels may show
a little unevenly.

## The controller build

`arcade-doom-ble-moonhub75.yaml` adds an Xbox Wireless Controller over
Bluetooth LE; `docs/controls.md` covers pairing, the controls and the ways
back to Pulse. What else differs from the game build:

- **Bluetooth.** ESP-IDF's NimBLE host as a central only: it scans, makes
  one connection, pairs with LE Secure Connections ("just works"), finds
  the HID service and subscribes to its input reports. Pairing keys stay in
  RAM (NimBLE's NVS store is compiled out) and the panel uses a new random
  address each start. Wi-Fi and Bluetooth share the radio (software
  coexistence). The host runs on core 0 with its stack in PSRAM; the game
  stays on core 1. Bluetooth starts 8 s after the first frame
  (`bluetooth_delay`), once Wi-Fi and the web routes are up.
- **Level loop.** Leaving the first map leads to the second and leaving the
  second leads back to the first, instead of ending the run on a missing
  map. Any button or trigger on the title or demo starts a new game.
- **Run time.** Back to Pulse after 10 minutes without controller input once
  one has connected, or after 20 minutes if none ever does; 3 hours is the
  backstop. If Bluetooth cannot start, back to Pulse after 10 seconds.
  `docs/controls.md` lists every way back.
- **Prompts** on black bands at the top of the panel (pairing,
  connected, lost, picture and view names) and the quit bar at the bottom;
  `docs/controls.md`, "Prompts on each panel layout".
- **Panel output.** Only pixels that changed since the last frame are sent
  to the panel (about 60% of the panel while moving, a few percent when
  still), plus 4 whole rows per frame in turn so a lost write heals within
  about 3 seconds. The downscaler filters each source row once and then
  combines rows, from packed colour tables rebuilt only when the palette
  changes.
- **Memory.** The engine's two big tables (monster states and monster info,
  40 KB) live in PSRAM, filled at start from a copy in flash, which leaves
  more internal RAM than the game build has even with Bluetooth running.
  Fewer Wi-Fi buffers. `play_mode` can switch Wi-Fi off during play.
- **HTTP.** `/arcade/state` gains `game.pad`, `game.blit_us` and
  `game.px_frame` (see `docs/controls.md`). `/arcade/key` still works;
  `/arcade/pad?ble=0|1` stops and starts Bluetooth scanning.

Build it with `scripts/build.sh pad`; the image is
`.esphome/build/arcade-doom-ble-moonhub75/build/firmware.ota.bin`, about
5.3 MB.

## HTTP

The probe's routes stay. `/arcade/state` gains a `game` object (values
made up for illustration):

```json
"game": {"engine": "doom", "started": true, "state": "demo", "tics": 4410,
         "ticks": 4380, "frames": 4381, "frames_skipped": 0, "fps": 24.6,
         "map": "E1M6", "demo": true, "autoplay": false, "zone_mb": 4,
         "stack_free": 30120, "keys_queued": 0, "keys_dropped": 0,
         "fatal": "", "fatal_code": 0}
```

| Field | Meaning |
|---|---|
| `state` | `init` (starting), `title` (title, credits and help pages), `demo` (a demo or the scripted run), `level` (someone playing, intermission, finale) |
| `tics` | game time in 1/35 s |
| `fps` | frames drawn on the panel per second, last full second |
| `frames_skipped` | frames not drawn because a `frame.bmp` copy held the frame |
| `stack_free` | the game task's lowest free stack so far, bytes |
| `fatal` | why the game stopped, just before the restart into Pulse |

`/arcade/frame.bmp` returns the game's current panel image as it is sent to
the panel, after the picture setting. These are panel codes, so on a
monitor it looks much darker and redder than the panel does.
`/arcade/frame.bmp?emitted=1` converts each code to the light the panel
gives off, which is the closer view of what the glass shows. `/arcade/frame.bmp?raw=1` waits for
the next frame and returns it before the picture setting: the game's own
colours, in the current view.

`GET /arcade/key?k=<name>&d=<1|0>` presses (`d=1`) or releases (`d=0`) a
key. Names: `fire`, `use`, `up`, `down`, `left`, `right`, `enter`,
`escape`, `strafe_left`, `strafe_right`, `strafe` (hold to strafe with
left and right), `run`, `map`, `yes`, `no` and the weapons `1` to `7`. The
answer is `{"queued":true}`, or `{"queued":false}` when the 64-entry queue
is full or the engine is still starting; a bad name or value gets 400.
Pressing any key during the title or a demo opens the menu, as on a PC.

```sh
curl -s 'http://<panel-ip>/arcade/key?k=escape&d=1'
curl -s 'http://<panel-ip>/arcade/key?k=escape&d=0'
```

A key pressed with `d=1` stays held until a `d=0` for it arrives or the
run ends.

## Watchdogs in the game build

- The game task feeds the task watchdog after every frame, and yields one
  tick per frame so core 1's idle task (which the task watchdog also
  checks) runs.
- The RTC watchdog (30 s) is fed by the game task after every frame, and
  only while ESPHome's loop has run in the last 5 s. During engine
  start-up, and only for its first 20 s, the loop feeds it instead.
- The loop restarts into Pulse if the game reports a fatal error, has not
  started within 20 s, or has not finished a frame for 10 s.
- The game task never writes flash, so its stack can live in PSRAM. When
  the engine stops, the task records why and waits; the loop restarts into
  Pulse within a few milliseconds, and after 2 s the task restarts the chip
  itself.

## Building

```sh
ESPHOME=/path/to/esphome-2026.10.2/bin/esphome scripts/build.sh game
ESPHOME=/path/to/esphome-2026.10.2/bin/esphome scripts/build.sh probe
```

`build.sh game` compiles `arcade-doom-moonhub75.yaml`, deletes the images
that carry a bootloader, runs `scripts/verify_build.py --target
arcade-doom-moonhub75` and the host tests. On top of the probe's checks the
verify script confirms that PSRAM code execution is off, the IWAD in the
image is byte-for-byte `gamedata/pulse-e1m1-e1m6.wad` and sits in flash,
the engine's large arrays are in PSRAM, and no engine file calls `fopen`,
`exit`, `system`, `mkdir`, `remove` or the heap directly.

The deliverable is
`.esphome/build/arcade-doom-moonhub75/build/firmware.ota.bin`, about
5.1 MB of the 7.75 MB slot. Upload it as in `flash-and-return.md`; it takes
longer than the probe because of its size.

Why `execute_from_psram: false` here: with it on, the chip copies all code
and read-only data, the 4 MB game data included, into PSRAM at start, which
would leave too little for the engine. With it off, code and the game data
are read from flash through the cache.

## Host build

`host/` builds the same engine sources and the same backend
(`engine/pd_port.c`, `engine/pd_scale.h`) with the system compiler. It maps
the WAD file read-only, as the panel does, runs headless on a virtual clock
and writes panel-sized PNG frames.

```sh
make -C host run           # attract loop, 12 frames at 128x128 (+ 320x200)
make -C host run-sizes     # 128x128, 128x64, 64x64, 192x64 and 256x64
make -C host run-autoplay  # the scripted mode
make -C host check-exits   # menu quit and save reach the restart hook
make -C host run-pad       # controller build, scripted controller
make -C host check-pad-start  # title presses as a page changes, trigger start (2x2 and 1x1)
make -C host check-pad-yes    # Y answers the menu's quit question (2x2 and 1x1)
make -C host check-pad-size   # Screen Size slider after a view change
make -C host run-picture      # every picture and view, per layout
make -C host run-menu         # each menu in the menu view, per layout
```

`run-picture` writes the same in-game frame (and, for the views that need
it, the next one, drawn full height without the status bar) through every
picture and view, for every layout, to `host/out/picture/<size>/`
(`128x128`, `64x64`, `128x64`, `192x64`, `256x64`), and a second scene,
the first room standing still, to `host/out/picture/<size>/scene2/`:
`<picture>-<view>.png` is what the panel is sent, `<picture>-<view>-emitted.png`
an estimate of the light the panel gives off, from the driver's colour
table and bit-plane timing, shown relative to the panel's white.
`contact.png` and `contact-emitted.png` put them side by side,
`default.png` and `default-emitted.png` are the layout's default picture
and view, `prompts-emitted.png` shows that default under each controller
prompt (waiting, pairing, connected, lost, a picture and a view name, the
quit bar, no Bluetooth), and
`picture-run.txt` lists the time per frame on the host and, as emitted,
the average light, average lightness, the lightness step between
neighbouring pixels and the number of distinct steps used. The emitted
images leave out the LEDs' own colours, the gaps between them, glare and
how bright the room is: they show how the settings compare, not exactly
what the glass looks like.

`run-menu` opens the main, options, sound, episode, skill and load menus,
the help page and the quit question with the scripted controller
(`host/pad_menu_script.txt`) on every layout and writes what the panel is
sent to `host/out/menu/<size>/`, with all of them side by side in
`host/out/menu/sheet-<size>.png`. Its log gives each menu's box and the
source rectangle and size chosen; every such line must match
`host/expected/menu-<size>.txt`, or the run fails.

`run-pad` drives the controller build's engine and panel output from
`host/pad_script.txt` (a tic, the buttons held and the stick and trigger
values from then on, the link state shown, and `exit` to finish the map):
pairing prompts on the title, a new game from a button, walking, turning,
firing, aiming with the right stick, sidestepping with the left, weapon change,
picture and view changes with Y and X, the quit
bar, the menu, both level exits and a dropped link. The run keeps a copy
of what the panel would show, built only from the changed runs and refresh
rows the panel receives, writes the PNGs from it and stops with an error if
it ever differs from the frame. `host/out/pad-run.txt` logs the state, map,
player health, position and the share of panel pixels rewritten.

Frames go to `host/out/`, named with the frame number, game tic, state and
size. `host/out/*-run.txt` lists state changes and the timing. The host
frame rate is only a sanity number for the engine; it says nothing about
the panel.

## Licences

The game build is distributed under the GNU General Public License,
version 3 or later (`LICENSE`). Its parts:

- doomgeneric and the Chocolate Doom code in it: GPL-2.0-or-later (sha1.c
  GPL-3.0-or-later), used here under GPL-3.0-or-later. Details and the list of left-out files in
  `third_party/README.md`.
- Freedoom game data: BSD-3-Clause; the full notice is in
  `gamedata/README.md` and `README.md`.
- ESPHome: GPLv3 (parts MIT). ESP-IDF: Apache-2.0. esp-hub75 0.3.5: MIT,
  carried modified in `third_party/esp-hub75/` (changes listed in its
  `README.md`).
  The full licence texts are in `LICENSES/`.
- Apollo Automation Pulse files the settings code follows: MIT; notice in
  `README.md`.

Each release of this project carries the image, its `sdkconfig` and its
SHA-256; the source is the release tag. See "Source for the firmware
images" in `README.md`.

"DOOM" is a registered trademark of id Software LLC, a ZeniMax Media
company. Pulse Arcade is not affiliated with, endorsed or sponsored by id
Software, ZeniMax Media, Microsoft or the Freedoom project. It contains no
id Software game data: it runs the doomgeneric engine (GPL) with Freedoom
game data (BSD-3-Clause). doomgeneric is the upstream project's name.
