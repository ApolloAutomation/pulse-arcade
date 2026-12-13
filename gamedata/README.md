# Game data

`pulse-e1m1-e1m6.wad` is a trimmed copy of `freedoom1.wad` from Freedoom
0.13.0 (Phase 1): maps E1M1 and E1M6 and only what they, the menus, the
title and intermission screens and the attract demos need. The firmware
embeds it in flash and reads it in place.

| | |
|---|---|
| Size | 4,043,080 bytes, 1,259 lumps |
| SHA-256 | `819a8eac6982333f726ee341574d42d5f4a7d131f1e296ca7565d03d4209c4aa` |
| Lump list | `pulse-e1m1-e1m6.wad.lumps.txt` |

What the trimming keeps and drops:

- Maps E1M1 and E1M6, unchanged. Freedoom's DEMO1 plays on E1M6.
- Textures and flats the maps use, the episode 1 switch textures, whole
  animation ranges (animated flats and walls cycle through every frame),
  the sky and the screen-border and finale flats. TEXTURE1 is rebuilt with
  TEXTURE2 merged in, PNAMES to match.
- Sprites reachable from the things in the maps, projectiles, effects and
  all weapons.
- Music names stay as empty lumps (the engine looks them up); sounds are
  dropped, since the build has no sound.
- DEMO2, DEMO3 and DEMO4 point at DEMO1's bytes: the engine runs with
  "Ultimate" rules, which cycle four demos.

In the game build, maps that are not in the file end a run: finishing E1M1
asks for E1M2, the engine stops, and the panel restarts into Pulse. The
controller build sends you to the other map instead.

## Rebuild it

```sh
gamedata/build_wad.sh                          # downloads the release zip
gamedata/build_wad.sh /path/freedoom-0.13.0.zip  # or use a local copy
```

The script checks the zip against the SHA-256 in Freedoom's signed
CHECKSUM file, extracts `freedoom1.wad`, runs `tools/trimwad.py` with the
engine sources in `third_party/doomgeneric/doomgeneric` (it reads `info.c`,
`p_switch.c` and `p_spec.c` to know what the engine looks up), rewrites the
lump list, checks the result with `tools/checkwad.py` and prints the new
SHA-256. The output is byte-for-byte reproducible. Needs `python3`, `curl`,
`unzip` and `shasum`.

To change the maps, edit `MAPS` in the script and update `OUT` to match,
then the WAD name in `idf_components/pulse_doom/CMakeLists.txt`,
`idf_components/pulse_doom_pad/CMakeLists.txt` and `host/Makefile`, the
`_binary_..._wad_start` and `_end` symbol names in
`idf_components/pulse_doom/pd_idf.c`, and `WAD` and `WAD_SYMBOL` in
`scripts/verify_build.py`. For the controller build's level loop, also set
`PD_PAD_MAP_FIRST` and `PD_PAD_MAP_SECOND` in `engine/pd_pad.h`. Run
`make -C host run` afterwards: the engine names any lump it cannot find.

## Licence

Freedoom is under the BSD 3-clause licence below (also in
`COPYING.freedoom.txt`; contributors in `CREDITS.freedoom.txt`). The trimming scripts in `tools/` are part of this
project (GPL-3.0-or-later).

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

Freedoom's CREDITS file is `CREDITS.freedoom.txt` here.
