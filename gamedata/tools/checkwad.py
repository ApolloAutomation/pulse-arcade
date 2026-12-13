# Pulse Arcade
# Copyright (C) 2026 Apollo Automation
# SPDX-License-Identifier: GPL-3.0-or-later
#
# This program is free software: you can redistribute it and/or modify it
# under the terms of the GNU General Public License as published by the Free
# Software Foundation, either version 3 of the License, or (at your option)
# any later version. See the LICENSE file at the top of this project.
"""Check a WAD against the lookups doomgeneric makes.

usage: checkwad.py WAD ENGINE_SRC_DIR
"""
import glob
import os
import re
import struct
import sys

sys.path.insert(0, os.path.dirname(__file__))
from wadinfo import read_wad  # noqa: E402
from trimwad import MAPLUMPS, name8, parse_engine, parse_textures  # noqa: E402

wad, src = sys.argv[1], sys.argv[2]
ident, lumps = read_wad(wad)
names = [n for n, _ in lumps]
have = set(names)
probs = []

pn = dict(lumps)['PNAMES']
pnames = [name8(pn[4 + 8 * i:12 + 8 * i]) for i in range(struct.unpack_from('<i', pn)[0])]
for p in pnames:
    if p not in have:
        probs.append(f'patch {p} in PNAMES missing')
texs = parse_textures(dict(lumps)['TEXTURE1'])
tnames = {t[0] for t in texs}
for t in texs:
    for ox, oy, p, *_ in t[2]:
        if not 0 <= p < len(pnames):
            probs.append(f'texture {t[0]} bad patch index {p}')

fs, fe = names.index('F_START'), names.index('F_END')
flats = set(names[fs + 1:fe])
ss, se = names.index('S_START'), names.index('S_END')
sprites = {n[:4] for n in names[ss + 1:se]}

maps = [n for n in names if re.fullmatch(r'E\dM\d', n)]
for m in maps:
    i = names.index(m)
    sub = dict(lumps[i + 1:i + 1 + len(MAPLUMPS)])
    sd = sub['SIDEDEFS']
    for o in range(0, len(sd), 30):
        for k in range(3):
            t = name8(sd[o + 4 + 8 * k:o + 12 + 8 * k])
            if t != '-' and t not in tnames:
                probs.append(f'{m} texture {t} missing')
    sec = sub['SECTORS']
    for o in range(0, len(sec), 26):
        for f in (name8(sec[o + 4:o + 12]), name8(sec[o + 12:o + 20])):
            if f not in flats:
                probs.append(f'{m} flat {f} missing')

states, mobjs, switches, anims = parse_engine(src)
episode = 1 if 'E3M1' not in have and 'E4M1' not in have else 2
for a, b, ep in switches:
    if int(ep) <= episode:
        for t in (a.upper(), b.upper()):
            if t not in tnames:
                probs.append(f'switch texture {t} missing')
flat_list = names[fs + 1:fe]
tex_list = [t[0] for t in texs]
# animdefs list the end name first, then the start name.
for istex, end, start in anims:
    end, start = end.upper(), start.upper()
    order = tex_list if istex == 'true' else flat_list
    if start in order and (end not in order or order.index(end) < order.index(start)):
        probs.append(f'anim {start}-{end} end missing')

# Literal lump names in lookup calls.
calls = r'(?:W_CacheLumpName|W_GetNumForName|R_TextureNumForName|R_FlatNumForName)'
lits = set()
for f in glob.glob(f'{src}/*.c'):
    if re.search(r'(sdl|allegro|win|xlib|soso|linuxvt|emscripten|gus|opl|mus2mid)', os.path.basename(f)):
        continue
    for m in re.finditer(calls + r'\s*\(\s*(?:DEH_String\s*\()?\s*"([^"%]+)"', open(f, encoding='latin1').read()):
        lits.add((m.group(1).upper(), os.path.basename(f)))
missing_lits = sorted((n, f) for n, f in lits if n not in have and n not in tnames and n not in flats)

print(ident, len(lumps), 'lumps', os.path.getsize(wad), 'bytes; maps', maps, 'episode-rule', episode)
print('demos', [(n, d[0], d[2], d[3]) for n, d in lumps if n.startswith('DEMO')])
print('problems', probs or 'none')
print('literal lookups not in wad', missing_lits or 'none')
