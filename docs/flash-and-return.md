# Loading an arcade build and getting back to Pulse

The steps are the same for every build; the probe is the example.

The probe goes into the panel's spare app slot over Wi-Fi, through Pulse's
own OTA service. Pulse stays in its slot untouched. The probe points the next
boot back at Pulse within the first second of running, so any restart returns
the panel to Pulse.

Replace `<panel-ip>` with the panel's address (Pulse shows it for 15 seconds
after a restart, and on its device page).

## Before

1. **No live game you care about.** The panel shows the probe, not scores,
   until it returns.
2. **Not between 3 and 5 AM if Install updates automatically is on.** An
   update that starts while you upload fights over the same slot.
3. **Note Pulse's version and settings** so you can compare afterwards:

   ```sh
   curl -s http://<panel-ip>/gameday/state > ~/pulse-before.json
   ```

   This page saves such files in your home folder, outside this project's
   folder: they describe your panel and network, so keep them out of the
   repository. Check `version`, `panels`, `rows` and `wiring` in it. Note the Brightness
   setting on the device page.
4. **Build the probe** with `scripts/build.sh` (see README). It refuses any
   ESPHome other than 2026.10.2, deletes `firmware.factory.bin` and
   `ota_data_initial.bin` (they carry a bootloader and boot records and must
   never be uploaded), and runs `scripts/verify_build.py`, which must end
   with `0 failed`.
5. **Confirm the panel's bootloader has app rollback.** Until the probe's
   first instruction runs, the only way back to Pulse is the bootloader's
   rollback (it marks the probe pending-verify on its first boot and aborts
   it on the next reset). OTA never replaces the bootloader, so it is
   whatever was flashed over USB. Check both:
   - the image the panel was flashed with over USB (the Apollo installer's
     image, or the Pulse build it came from) was built with
     `CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y` (in the `sdkconfig.gameday`
     that ESPHome writes into Pulse's build folder; Pulse's YAML leaves
     ESPHome's default `enable_ota_rollback: true`);
   - `esphome logs` on Pulse at boot does not say "Bootloader too old for
     OTA rollback" (this only proves a bootloader from ESP-IDF 5.2 or later,
     not the setting, so it is necessary but not enough).

   If either cannot be confirmed, do not load the probe.

## Load

`<pulse-checkout>` is a clone of github.com/ApolloAutomation/gameday-scoreboard-main
at the release the panel runs (its `main` branch or the matching `v*` tag).
From the Pulse checkout (Pulse's YAML supplies the OTA settings: port 3232,
no password), upload the probe image instead of Pulse's own:

```sh
cd <pulse-checkout>/firmware
esphome upload gameday.yaml --device <panel-ip> \
  --file <pulse-arcade>/.esphome/build/arcade-moonhub75/build/firmware.ota.bin
```

- `<pulse-arcade>` must be an absolute path, because the command runs
  from inside the Pulse checkout.
- Loading `gameday.yaml` fetches Pulse's remote packages and external
  components, so the computer needs internet access the first time, and the
  checkout must still build.
- Upload `firmware.ota.bin` only, never `firmware.factory.bin` or
  `gameday.bin` from another folder.
- For the game build, use
  `<pulse-arcade>/.esphome/build/arcade-doom-moonhub75/build/firmware.ota.bin`
  instead (about 5.1 MB, so the upload takes longer). Everything else on
  this page applies to it too; `docs/game.md` lists what differs.
- For the controller build, use
  `<pulse-arcade>/.esphome/build/arcade-doom-ble-moonhub75/build/firmware.ota.bin`
  (about 5.3 MB); pairing and its ways back are in `docs/controls.md`.

`scripts/launch.sh <panel-ip> <pulse-checkout>/firmware [probe|game|pad]`
runs the same `esphome upload` for a build in this folder (`pad`, the
controller build, if left out).

The arcade images use the MoonHub75 (Apollo M-1) pins only. Do not load
them on a scoreboard75 board.

Pulse checks the image (size, chip, SHA-256), writes it to the slot it is not
running from, points the boot at it and restarts. Never use
`--partition-table` or `--bootloader`.

## Watch

The probe keeps Pulse's hostname and usually gets the same address.

```sh
curl -s http://<panel-ip>/arcade/state
curl -s -o ~/frame.bmp http://<panel-ip>/arcade/frame.bmp
curl -s http://<panel-ip>/arcade/log
curl -s http://<panel-ip>/arcade/blackbox
```

In `/arcade/state`, expect:

| Field | Expected |
|---|---|
| `fw`, `version` | `pulse-arcade-probe`, `0.2.1`; `app_version` is the image's own app version, `pulse-arcade-probe 0.2.1` |
| `slot_running` / `slot_next` | two different slots (`app0`, `app1`) |
| `switch_back` | `ok` (the next boot is Pulse's slot) |
| `ota_state_running` | `pending_verify` (the probe never confirms itself) |
| `bootloader_rollback` | `true`. If it is `false` (state `new`), the bootloader has no rollback: return now and do not load the probe again until the bootloader is fixed over USB |
| `ota_state_next` | `undefined` (Pulse's entry, see below) |
| `layout` | same `cols`, `rows`, `wiring` as Pulse's `panels`, `rows`, `wiring` |
| `brightness` | Pulse's Brightness, held between 16 and 64 (Pulse's own power cap), or at most 32 when `power_guarded` is `true` |
| `power_guarded` | `true` when Pulse has recorded brownouts or capped its brightness |
| `max_runtime_s` | `1200`: the probe returns to Pulse by itself after 20 minutes |
| `guards.flash_writes_refused` | `0`; anything else means something tried to write flash and was stopped |
| `fps` | about 30 (probe; the game build reports its own in `game.fps`) |
| `fw` (game builds) | `pulse-arcade-game` (game) or `pulse-arcade-pad` (controller), with a `game` object; see `docs/game.md` |

If `slot_running` is `app0`, return to Pulse and upload Pulse's own image
once more (`esphome upload gameday.yaml --device <panel-ip>` from the Pulse
checkout, or the next Pulse update) so Pulse moves into `app0` before the
next probe run, and the probe lands in `app1`. A power cut at the wrong moment
(see the failure table) makes the bootloader fall back to `app0`, and that
should always be Pulse.

On the panel: white border, red top-left, green top-right, blue bottom-left,
yellow bottom-right, panel numbers 1-4 in reading order, "ARCADE" in the
middle and a magenta bar sweeping left to right. `frame.bmp` is what the
panel should show; a mismatch with the real panel points at the wiring.

### Serial log (optional)

A USB cable in the USB port of the panel's controller board (the board the
panels plug into) shows the full log, including the lines `/arcade/log`
leaves out; save a capture in your home folder too, not in this project. Opening the USB serial port resets the board
(`rst:0x15 (USB_UART_CHIP_RESET)`), so start the capture first, with Pulse
running, and load the image afterwards; opening the port during the arcade
run restarts the panel into Pulse.

## After a failed launch: the black box

If a launch returns to Pulse before it answers on the network, its own log
is gone, but its black box is not. Every launch of every arcade build
writes a small record into RTC slow memory, which keeps its contents
through software restarts, crashes and watchdog resets (not through a power
cut or a brownout). The next arcade launch moves that record to `previous`
before starting its own.

1. Do not unplug the panel after the failure: a power cut clears the black
   box.
2. Load the probe (the smallest image, quickest to start) as described
   above.
3. Save its black box:

   ```sh
   curl -s http://<panel-ip>/arcade/blackbox > ~/blackbox.json
   ```

4. Return to Pulse as usual.
5. Decode it on the computer that built the failed image:

   ```sh
   scripts/decode_backtrace.py ~/blackbox.json             # the failed launch
   scripts/decode_backtrace.py ~/blackbox.json --record current
   ```

   The script picks the right `firmware.elf` by the record's `elf_sha` (the
   first 8 hex digits of the ELF file's sha256, as ESP-IDF prints at boot)
   and runs `xtensa-esp32s3-elf-addr2line` from the ESP-IDF toolchain
   (`~/Library/Caches/esphome/idf/tools/xtensa-esp-elf/*/xtensa-esp-elf/bin/`
   on macOS, `~/.cache/esphome/idf/tools/...` on Linux, or
   `~/.espressif/tools/...`). If that build folder has been rebuilt
   since, rebuild the exact image first (README, "Build": pinned build
   time), or pass `--elf PATH`. Raw addresses work too:
   `scripts/decode_backtrace.py --elf PATH 0x42001234`.

What a record holds (`previous` is the failed launch, `current` the one
answering):

| Field | Meaning |
|---|---|
| `crc_ok` | `false`: the record was being written when the chip reset; the fields are still shown |
| `target` | `probe`, `game` or `ble` |
| `launch` | counts arcade launches since the last power cut |
| `elf_sha` | which build wrote it |
| `reason`, `why` | how the launch ended: `restart_to_pulse` with its reason text (for example `Bluetooth failed`), `game fatal` with the engine's message, one of the boot switch's own early restarts, or `panic` |
| `last_error` | the last error code recorded on the way (an `esp_err_t` or Bluetooth status) |
| `crumbs` | the last 32 steps reached, with milliseconds since start and a number: `app_main`, `boot_switched`, `nvs_read_only`, `setup_start`, `settings_read` (networks found), `frame_alloc`, `setup_end`, `display_ready`, `wifi_init` (error code), `wifi_start`, `wifi_connected`, `http_started`, `game_task`, `engine_ready`, `first_frame`; controller build: `bt_wait` (delay, s), `bt_start`, `bt_ctrl_init`, `bt_ctrl_init_done`, `bt_ctrl_enable`, `bt_ctrl_enable_done`, `nimble_init_done`, `host_task`, `host_sync`, `scan_start`, `gap_event` (each Bluetooth event type the first time it is seen), `advert` (the first 4 advertisements: address type times 256 plus data length), `connect_try`, `connect_result`, `security`, `disc_svc`, `disc_chr`, `disc_dsc`, `subscribed`, `pad_ready`, `disconnect`, `scan_switch`; and `restart`, `fatal` or `panic` last |
| `panic` | after a crash: `kind` (`exception`, `abort`, `interrupt_watchdog`, `task_watchdog`), the exception `cause`, `pc`, `excvaddr`, `a0`, the core, the task name, ESP-IDF's text for it and up to 6 backtrace addresses |

A record with no `restart`, `fatal` or `panic` at the end stopped without
passing any of them: a brownout, the RTC watchdog (the main loop stuck for
30 s) or a power cut. `current` and `previous` being `null` means nothing
was recorded since the power came on. The black box sits in the top 1 KB
of RTC slow memory (`0x50001C00`), which neither the arcade builds nor
Pulse use; it holds no network names, passwords or Bluetooth addresses.

## Return

Any of these:

- `curl -s http://<panel-ip>/arcade/back` (answers, then restarts half a
  second later)
- press and release the button on the panel's controller board, the board
  the panels plug into (the restart waits for the release, because the
  button pin also selects download mode at reset)
- unplug and plug in again
- wait: with no Wi-Fi for 90 s, or after 20 minutes in any case, the probe
  restarts by itself

Then check Pulse is back and unchanged:

```sh
curl -s http://<panel-ip>/gameday/state > ~/pulse-after.json
```

`version`, `panels`, `rows`, `wiring` and Brightness should match
`~/pulse-before.json`. Expected differences, which Pulse records about
itself and which do not come from the probe writing anything:

- Pulse's log says "OTA rollback detected ... rolled back from partition
  app1" (or `app0`): the probe's slot being retired.
- Pulse's boot log (`health.boots`, `health.start`) is kept: every arcade
  image leaves RTC slow memory `0x50000000`-`0x5000003F` alone (a
  never-initialised placeholder sits there, so the image's own RTC data
  starts at `0x50000040`).
- If the probe crashed or a watchdog reset it, Pulse's crash report and last
  trouble may list that reset.
- If the probe browned out the supply, Pulse counts it in its power log at
  its next start, and two in a row cap Pulse's brightness at 64 until
  cleared on the device page. The probe's 64 limit (32 once Pulse has seen
  brownouts) makes this unlikely.

### What the boot records look like

The boot choice lives in two `otadata` records. With Pulse in slot A at
sequence N (valid):

1. Upload: Pulse writes the probe's record {N+1 -> B, new}.
2. First boot of the probe: the bootloader marks it pending-verify.
3. The probe rewrites Pulse's record as {N+2 -> A, undefined}. The probe is
   built without app rollback, so the record is *undefined*, not *new*:
   the bootloader treats it as bootable and never turns it into
   pending-verify, so a crash of Pulse in its first minute cannot make both
   records unusable.
4. Next reset: the bootloader marks the probe's record aborted and boots A.
5. Pulse marks its record valid after a minute, as after any boot.

## Failure table

| What happens | What the panel does | Back on Pulse? |
|---|---|---|
| Upload fails (network, size, checksum) | Pulse keeps running | Already there |
| Probe crashes before the boot switch | Panic, restart; bootloader aborts the probe; the black box has `app_main` and the crash | Yes, automatically |
| Boot switch fails | Restarts at once; bootloader aborts the probe | Yes, automatically |
| NVS cannot be opened read-only | Restarts at once | Yes, automatically |
| ESPHome asks to erase NVS | Refused: restarts instead | Yes, automatically |
| No saved Wi-Fi, or a Wi-Fi reset is pending | Restarts after 10 s | Yes, automatically |
| Wi-Fi not connected within 90 s (or lost, or the address lost, for 90 s) | Restarts | Yes, automatically |
| Probe still running after 20 minutes | Restarts | Yes, automatically |
| Partition table is not two app slots plus otadata | Restarts at once; bootloader aborts the probe | Yes, automatically |
| Main loop stuck | Task watchdog after 5 s, RTC watchdog (system reset) after about 30 s, chip reset 5 s later if that fails | Yes, automatically |
| Interrupts stuck | Interrupt watchdog (800 ms) | Yes, automatically |
| Crash after the boot switch | Panic, restart | Yes, automatically |
| Brownout | Reset | Yes, if the supply recovers |
| Panel dark or wrong, `/arcade/state` answers | Probe running; check `layout`, `brightness`, `display_ready` | `GET /arcade/back` or the board's button |
| Game build: engine error, missing map, Quit chosen | Loop restarts at once; the game task restarts the chip after 2 s if the loop does not | Yes, automatically |
| Game build: game start-up over 20 s, or no frame for 10 s | Loop restarts; game task watchdog after 5 s; RTC watchdog after 30 s | Yes, automatically |
| Nothing answers and the panel is frozen for over a minute | A hang no watchdog caught | Unplug and plug in |
| Power cut in the first second, between erasing and rewriting Pulse's boot record | Neither record is usable, so the bootloader falls back to `app0`. If that is the probe, it runs again with no rollback left, switches again and returns after the usual limits | Yes if Pulse is in `app0`; otherwise after one more probe run |
| Power cut while Pulse marks itself valid, about a minute after it returns | Same as above: fallback to `app0` | Same as above |
| Pulse comes back asking for Wi-Fi setup or with other settings | Should not happen: the probe cannot write NVS | Open an issue on this project's GitHub page with both state files attached |
| Probe was flashed over USB instead of through Pulse | Its record is not pending-verify, so a failed boot switch loops | Needs USB |

The probe has no OTA service of its own. To load a newer probe build,
return to Pulse first and upload the new image the same way. Pulse's next own update writes over
the probe's slot, which is expected.
