# Playing with an Xbox controller

The controller build (`arcade-doom-ble-moonhub75.yaml`) is the game build
plus an Xbox Wireless Controller over Bluetooth LE. Load it and get back to
Pulse exactly as `flash-and-return.md` describes, with this image:
`.esphome/build/arcade-doom-ble-moonhub75/build/firmware.ota.bin`.

## Which controllers

- Xbox Wireless Controller for Xbox Series X|S (model 1914), and the Xbox
  One controller with Bluetooth (model 1708) or the Elite Series 2, **on
  firmware that supports Bluetooth LE** (version 5 or later).
- The panel's chip speaks Bluetooth LE only. A controller on older firmware
  uses Bluetooth Classic and will never appear. Update it first with the
  Xbox Accessories app on Windows or an Xbox console (Settings, Devices &
  connections, Accessories, the controller, Firmware version).
- Other gamepads are not supported. A Bluetooth gamepad that says it was
  made by another company is ignored for the rest of the run.

## Pairing, at every launch

Every time you load the controller build, hold the controller's pair
button; the panel never remembers a controller after a restart. It keeps
the pairing in memory only (it never writes to its flash storage) and uses
a new Bluetooth address each time it starts, so the controller sees a new
device at every launch.

1. Load the controller build. The panel shows the title screen, and about
   8 seconds later **HOLD PAIR BUTTON** and, below it, **ON CONTROLLER**
   (on one 64x64 panel the shorter **HOLD PAIR** / **ON PAD**; see
   "Prompts on each panel layout").
2. Turn the controller on with the Xbox button.
3. Every launch: hold the small pair button on the top edge, next to the
   USB port, until the Xbox logo flashes fast (about 3 seconds), then let
   go.
4. The second line changes to **PAIRING**, then the panel shows
   **CONTROLLER CONNECTED** for 2 seconds. The Xbox logo stays lit.
5. Press any button, or pull a trigger, to start a new game on the first
   map.

If pairing fails, the panel waits 5 seconds before trying that controller
again; hold the pair button again if the logo has stopped flashing.

Pairing with the panel can replace the controller's earlier Bluetooth
pairing, for example with a phone or a PC. Pair it there again afterwards;
its pairing with an Xbox console is not affected.

If the link drops (the controller sleeps, its batteries run out, or it goes
out of range) the panel shows **CONTROLLER LOST** and keeps looking for it.
Press the Xbox button to wake it; it reconnects by itself during the same
run. After a restart, pair again.

## Controls

| Control | In the game | In the menus |
|---|---|---|
| Left stick up / down | walk forward / back; the further, the faster (full push runs) | (nothing) |
| Left stick left / right | step sideways; near full push it runs | (nothing) |
| Right stick left / right | turn, to aim: slow near the centre, fast at full push | (nothing) |
| Right stick up / down | (nothing) | (nothing) |
| Right trigger | fire | (nothing) |
| A | use: open doors, press switches | select |
| B | (nothing) | back / close the menu; answers no |
| Y | next picture setting (see below) | answers yes |
| X | next view (see below) | (nothing) |
| LB / RB | previous / next weapon | (nothing) |
| Menu (three lines) | open the game menu | close the menu |
| D-pad | walk and turn, like the arrow keys | move the selection |
| View (two squares) or Share, held 2 s | back to Pulse | back to Pulse |
| Left trigger, stick clicks, Xbox | (nothing) | (nothing) |

- On the title screen or while the demo plays, any button or either
  trigger starts a new game on the first map at the middle skill. The
  press or trigger pull that starts the game does nothing else.
- The left stick moves you; the right stick only aims. The right stick
  never steps sideways, and its up and down do nothing (the game has no
  looking up or down).
- The left stick has a dead zone of about a fifth of its travel, the right
  stick about a seventh, so resting sticks do nothing. Walking speed
  follows how far the left stick is pushed. Stepping sideways starts at
  about 40% of the way and runs from about 85%; the game only has walking
  and running speeds for that, not anything in between.
- Turning follows a curve: the first part of the right stick's travel turns
  slowly for fine aim (about 15 degrees a second a quarter of the way
  past the dead zone), and
  full push turns at 240 degrees a second. Both are set in the YAML (below).
- Holding View or Share shows **HOLD TO QUIT** and a bar at the bottom of
  the panel; let go before the bar is full to keep playing. Share counts
  because on some Xbox One controllers the View position reports as Share.
- While the menu is open the panel shows it enlarged with black around
  it. On 64-row panels long lists show a few whole rows around the
  selection and move as it moves. Each question also shows in plain words
  at the top (**QUIT GAME?** **Y=YES B=NO**) while the controller is
  connected; **CONTROLLER LOST**, pairing and a picture or view name show
  instead while they are due. `docs/game.md`, "Menus on each panel
  layout", says how large and how many rows on each layout. The view you
  play in is kept for when the menu closes.
- Yes/No questions in the menu: Y answers yes, B answers no. Answering yes
  to quitting ends the run and restarts into Pulse. Saving a game ends the
  run, as in the game build.

The two maps in the game data take turns: finishing the first map leads to
the second, and finishing the second leads back to the first.

## Picture and view, from the controller

While you play (not in the menu, and not while View or Share is held), **Y** steps through the picture settings
and **X** through the views. The new name shows at the top of the panel for
1.5 seconds, and the whole panel is redrawn. Both start at every launch
from the choice for the panel layout: `NATURAL` everywhere, `FILL` on a
2x2 and `CROP` on 1x1, 2x1, 3x1 and 4x1 panels, unless the YAML's
`picture` and `view` say otherwise; nothing is saved. `docs/game.md`,
"Picture" and "Views per panel layout", says what each one does.

- Y: NATURAL, PUNCHY, VIVID, DEEP, SHARP+DEEP, ORIGINAL, then NATURAL again.
- X: LETTERBOX, FILL, TALL, CROP, then LETTERBOX again. TALL and CROP hide
  the status bar (health, ammo); FILL and LETTERBOX keep it.

## Prompts on each panel layout

The prompts are white (and amber for the second line) on a black band at
the top of the panel, just wider than the text; the quit bar is at the
bottom. In views that fill the panel the band covers the top rows of the
picture, usually ceiling or sky, and only while the message stands:

| Prompt | Shown | 2x2, 2x1 | 3x1, 4x1 | 1x1 |
|---|---|---|---|---|
| waiting for a controller | until one pairs | two lines, 16 rows | one line, 8 rows | **HOLD PAIR** / **ON PAD**, 16 rows |
| pairing | while pairing | two lines | one line | **HOLD PAIR** / **PAIRING** |
| connected | 2 s | one line | one line | **CONNECTED** |
| lost | until it reconnects | one line | one line | **PAD LOST** |
| picture or view name | 1.5 s after Y or X | one line | one line | one line |
| quit bar | while View or Share is held | **HOLD TO QUIT** and the bar, bottom 14 rows | same | **QUIT** and the bar |

On a 2x2 in `LETTERBOX` the prompts sit in the black rows above the
picture. Before a controller has connected, the panel shows the title and
demo, so the pairing prompt covers no play.

## Control settings

Under `arcade_pad:` in `arcade-doom-ble-moonhub75.yaml`:

| Option | Default | What it does |
|---|---|---|
| `left_stick_strafe` | `true` | Left stick left / right steps sideways. `false`: it does nothing (turn with the right stick or the d-pad). |
| `aim_speed` | `240` | Right stick turn at full push, degrees per second (60 to 720). |
| `aim_curve` | `2.0` | Response curve, 1.0 to 3.0: 1.0 turns in proportion to the push; higher values turn slower near the centre for fine aim and keep the same top speed. |
| `idle_timeout` | `10min` | Back to Pulse after this long without controller input, once one has connected (1 to 30 min). |
| `no_controller_timeout` | `20min` | Back to Pulse if no controller connects within this long of the start (2 to 60 min). |
| `quit_hold` | `2s` | How long View or Share must be held to go back to Pulse (1 to 5 s). |
| `bluetooth_delay` | `8s` | When Bluetooth starts, after the game's first frame (0 to 120 s); see "When Bluetooth starts". |
| `play_mode` | `false` | `true`: Wi-Fi and the web routes stop during play; see "Play mode". |
| `play_mode_after` | `120s` | Wi-Fi stays up at least this long after the start (30 s to 10 min). |
| `controller_in_flash` | `false` | `true`: the Bluetooth controller's code runs from flash, which frees about 20 KB of internal memory but is slower. |

## Getting back to Pulse

Any of these restarts the panel into Pulse:

- hold View or Share for 2 seconds;
- answer yes to Quit Game in the menu;
- press and release the button on the panel's controller board (the board
  the panels plug into, not the Xbox controller);
- unplug the panel;
- leave the controller untouched for 10 minutes once it has connected;
- no controller connects within 20 minutes of the start;
- `GET /arcade/back`, while Wi-Fi is on;
- Bluetooth cannot start: the panel shows **NO BLUETOOTH** for 10 seconds
  (or Bluetooth is still not ready a minute after it started);
- 3 hours in any case (a backstop);
- the 90-second Wi-Fi rule, while Wi-Fi is on (see play mode below).

## When Bluetooth starts

Bluetooth starts `bluetooth_delay` (8 s by default, 0 to 120 s) after the
game draws its first frame, under `arcade_pad:` in the YAML. By then Wi-Fi
has usually joined and `/arcade/state`, `/arcade/log` and
`/arcade/blackbox` answer, so a problem in Bluetooth's first seconds can
be watched. The pairing prompt appears when Bluetooth starts; pairing
works from then on.

For experiments, while Wi-Fi is on:

```sh
curl -s 'http://<panel-ip>/arcade/pad?ble=0'   # stop scanning
curl -s 'http://<panel-ip>/arcade/pad?ble=1'   # scan again; starts Bluetooth now if still waiting
```

The answer is `{"scan":false,"bt_started":true}` or similar. Stopping the
scan does not drop a connected controller, and the 20-minute no-controller
rule still runs.

## Play mode (optional)

`play_mode: true` under `arcade_pad:` in the YAML turns Wi-Fi and the web
routes off once a controller is connected and has been used, but never in
the first `play_mode_after` (120 s by default). That frees memory for
Bluetooth. From then on the controller rules above (and the watchdogs) are
the guard instead of the Wi-Fi rule, and `/arcade/state` no longer
answers. It is off by default so the run can be watched over Wi-Fi. While
Wi-Fi is up, `/arcade/state` shows the mode in `game.pad.mode`: `wifi`,
`stopping_wifi` or `play`.

## What `/arcade/state` shows

`game.pad` (values made up for illustration):

```json
"pad": {"mode": "wifi", "play_in_s": 0, "link": "connected", "ever": true,
        "layout": "ble", "reports": 5120, "connects": 1, "drops": 0,
        "pair_fail": 0, "rejected": 0, "err": 0, "peer": "aa:bb:cc:dd:ee:ff", "idle_s": 3,
        "new_games": 1, "level_loops": 0, "heap_play": [0, 0],
        "bt_started": true, "scan": true,
        "last": "00800080008000800000000000000000"}
```

| Field | Meaning |
|---|---|
| `link` | `starting`, `scanning`, `connecting`, `pairing`, `connected`, `lost` (looking again after a drop) or `failed` (Bluetooth could not start) |
| `layout` | which report layout the controller sends: `ble` (firmware 5 and later) or `legacy` |
| `reports` | input reports received |
| `pair_fail`, `err` | failed pairings and the last Bluetooth error code |
| `rejected` | gamepads ignored because they are not made by Microsoft |
| `idle_s` | seconds since the last input (or since the start, before a controller) |
| `level_loops` | level exits sent to the other map |
| `heap_play` | internal memory free before and after play mode started |
| `bt_started` | Bluetooth has started (it waits `bluetooth_delay` after the first frame) |
| `scan` | scanning is allowed; `false` after `/arcade/pad?ble=0` |
| `last` | the last raw report, for checking the layout |

`game.blit_us` is the time the panel output takes per frame and
`game.px_frame` the panel pixels rewritten per frame (16,384 is the whole
2x2 panel).
