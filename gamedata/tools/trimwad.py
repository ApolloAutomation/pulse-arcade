# Pulse Arcade
# Copyright (C) 2026 Apollo Automation
# SPDX-License-Identifier: GPL-3.0-or-later
#
# This program is free software: you can redistribute it and/or modify it
# under the terms of the GNU General Public License as published by the Free
# Software Foundation, either version 3 of the License, or (at your option)
# any later version. See the LICENSE file at the top of this project.
"""Build a trimmed Freedoom IWAD for doomgeneric (Chocolate Doom rules).

usage: trimwad.py SRC.wad ENGINE_SRC_DIR OUT.wad MAP [MAP ...]
"""
import re
import struct
import sys

sys.path.insert(0, __import__('os').path.dirname(__file__))
from wadinfo import read_wad  # noqa: E402

MAPLUMPS = ('THINGS', 'LINEDEFS', 'SIDEDEFS', 'VERTEXES', 'SEGS', 'SSECTORS',
            'NODES', 'SECTORS', 'REJECT', 'BLOCKMAP')
# Flats the engine looks up by name outside maps.
FIXED_FLATS = {'F_SKY1', 'FLOOR7_2', 'FLOOR4_8'}
FIXED_TEXTURES = {'SKY1'}
DROP_OTHER = {'GENMIDI', 'DMXGUS', 'DMXGUSC', 'DEHACKED', 'WIMAP1',
              'WIMAP2', 'VICTORY2', 'PFUB1', 'PFUB2', 'ENDPIC', 'BOSSBACK'}
WEAPON_SPRITES = {'PUNG', 'PISG', 'PISF', 'SHTG', 'SHTF', 'SHT2', 'CHGG',
                  'CHGF', 'MISG', 'MISF', 'SAWG', 'PLSG', 'PLSF', 'BFGG',
                  'BFGF'}
# Mobjs spawned by code, not by map things.
DYNAMIC_MOBJS = {'MT_PLAYER', 'MT_PUFF', 'MT_BLOOD', 'MT_TFOG', 'MT_IFOG',
                 'MT_ROCKET', 'MT_PLASMA', 'MT_BFG', 'MT_EXTRABFG',
                 'MT_TROOPSHOT', 'MT_HEADSHOT', 'MT_BRUISERSHOT', 'MT_SKULL',
                 'MT_TRACER', 'MT_SMOKE', 'MT_FATSHOT', 'MT_ARACHPLAZ',
                 'MT_SPAWNSHOT', 'MT_SPAWNFIRE', 'MT_FIRE', 'MT_CLIP',
                 'MT_SHOTGUN', 'MT_CHAINGUN'}


def name8(b):
    return b.rstrip(b'\0').decode('latin1').upper()


def parse_engine(src):
    info = open(f'{src}/info.c', encoding='latin1').read()
    states = {}
    for m in re.finditer(r'\{SPR_(\w+),\d+,-?\d+,\{\w+\},(S_\w+),[^}]*\},\s*//\s*(S_\w+)', info):
        states[m.group(3)] = (m.group(1), m.group(2))
    mobjs = {}
    for m in re.finditer(r'\{\s*//\s*(MT_\w+)(.*?)\n\s*\}', info, re.S):
        body = m.group(2)
        ed = re.search(r'(-?\d+),\s*//\s*doomednum', body)
        sts = re.findall(r'(S_\w+),\s*//\s*\w*state', body)
        sts += re.findall(r'(S_\w+)\s*//\s*raisestate', body)
        mobjs[m.group(1)] = (int(ed.group(1)), sts)
    sw = open(f'{src}/p_switch.c', encoding='latin1').read()
    switches = re.findall(r'\{\s*"(\w+)",\s*"(\w+)",\s*(\d)\s*\}', sw)
    sp = open(f'{src}/p_spec.c', encoding='latin1').read()
    anims = re.findall(r'\{\s*(false|true),\s*"(\w+)",\s*"(\w+)",\s*\d+\s*\}', sp)
    return states, mobjs, switches, anims


def sprite_closure(states, start):
    seen, out, todo = set(), set(), list(start)
    while todo:
        s = todo.pop()
        if s in seen or s not in states:
            continue
        seen.add(s)
        spr, nxt = states[s]
        out.add(spr)
        todo.append(nxt)
    return out


def parse_textures(lump):
    n = struct.unpack_from('<i', lump, 0)[0]
    offs = struct.unpack_from(f'<{n}i', lump, 4)
    out = []
    for o in offs:
        name, masked, w, h, coldir, pc = struct.unpack_from('<8siHHiH', lump, o)
        patches = [struct.unpack_from('<hhhhh', lump, o + 22 + 10 * i)
                   for i in range(pc)]
        out.append((name8(name), lump[o:o + 22], patches))
    return out


def build_textures(texs, remap):
    blobs = []
    for _, head, patches in texs:
        b = bytearray(head)
        for ox, oy, p, st, cm in patches:
            b += struct.pack('<hhhhh', ox, oy, remap[p], st, cm)
        blobs.append(bytes(b))
    off = 4 + 4 * len(blobs)
    offs = []
    for b in blobs:
        offs.append(off)
        off += len(b)
    return struct.pack(f'<i{len(blobs)}i', len(blobs), *offs) + b''.join(blobs)


def section(lumps, start_names, end_names):
    """Index range strictly inside the outer markers."""
    s = next(i for i, (n, _) in enumerate(lumps) if n in start_names)
    e = max(i for i, (n, _) in enumerate(lumps) if n in end_names)
    return s, e


def main():
    src, engine, out, maps = sys.argv[1], sys.argv[2], sys.argv[3], [m.upper() for m in sys.argv[4:]]
    _, lumps = read_wad(src)
    names = [n for n, _ in lumps]
    idx = {}
    for i, n in enumerate(names):
        idx.setdefault(n, i)
    states, mobjs, switches, anims = parse_engine(engine)

    used_tex, used_flat, thing_types = set(FIXED_TEXTURES), set(FIXED_FLATS), set()
    mapdata = {}
    for m in maps:
        i = names.index(m)
        sub = dict(lumps[i + 1:i + 1 + len(MAPLUMPS)])
        mapdata[m] = [(m, lumps[i][1])] + [(k, sub[k]) for k in MAPLUMPS]
        sd = sub['SIDEDEFS']
        for o in range(0, len(sd), 30):
            for k in range(3):
                used_tex.add(name8(sd[o + 4 + 8 * k:o + 12 + 8 * k]))
        se = sub['SECTORS']
        for o in range(0, len(se), 26):
            used_flat.add(name8(se[o + 4:o + 12]))
            used_flat.add(name8(se[o + 12:o + 20]))
        th = sub['THINGS']
        for o in range(0, len(th), 10):
            thing_types.add(struct.unpack_from('<h', th, o + 6)[0])
    used_tex.discard('-')

    # Shareware mode: only episode 1 switches are looked up.
    for a, b, ep in switches:
        if int(ep) <= 1:
            used_tex |= {a.upper(), b.upper()}

    tex1 = parse_textures(lumps[idx['TEXTURE1']][1])
    tex2 = parse_textures(lumps[idx['TEXTURE2']][1]) if 'TEXTURE2' in idx else []
    alltex = tex1 + tex2
    tnames = [t[0] for t in alltex]
    fs, fe = section(lumps, {'F_START', 'FF_START'}, {'F_END', 'FF_END'})
    flat_order = [n for n, d in lumps[fs + 1:fe] if d]
    # animdefs list the end name first, then the start name.
    for istex, end, start in anims:
        end, start = end.upper(), start.upper()
        order = tnames if istex == 'true' else flat_order
        if start not in order or end not in order:
            continue
        rng = order[order.index(start):order.index(end) + 1]
        pool = used_tex if istex == 'true' else used_flat
        if pool & set(rng):
            pool |= set(rng)

    missing_tex = used_tex - set(tnames)
    if missing_tex:
        sys.exit(f'textures missing in source: {sorted(missing_tex)}')
    # Index 0 is the engine's "no texture"; always keep it.
    keep_tex = [t for i, t in enumerate(alltex) if i == 0 or t[0] in used_tex]

    pn = lumps[idx['PNAMES']][1]
    pcount = struct.unpack_from('<i', pn, 0)[0]
    pnames = [name8(pn[4 + 8 * i:12 + 8 * i]) for i in range(pcount)]
    used_p = sorted({p[2] for t in keep_tex for p in t[2]})
    remap = {old: new for new, old in enumerate(used_p)}
    new_pnames = struct.pack('<i', len(used_p)) + b''.join(
        pnames[p].encode('latin1').ljust(8, b'\0') for p in used_p)
    keep_patch_names = {pnames[p] for p in used_p}

    mobj_types = set(DYNAMIC_MOBJS)
    for mt, (ed, _) in mobjs.items():
        if ed in thing_types:
            mobj_types.add(mt)
    start = [s for mt in mobj_types for s in mobjs[mt][1]]
    start += [s for s, (spr, _) in states.items() if spr in WEAPON_SPRITES]
    keep_spr = sprite_closure(states, start)

    ss, se_ = section(lumps, {'S_START', 'SS_START'}, {'S_END', 'SS_END'})
    ps, pe = section(lumps, {'P_START', 'PP_START'}, {'P_END', 'PP_END'})

    outl = []
    mapnames = {n for n in names if re.fullmatch(r'E\dM\d|MAP\d\d', n)}
    i = 0
    demo1 = lumps[idx['DEMO1']][1]
    while i < len(lumps):
        n, d = lumps[i]
        if n in mapnames:
            if n in maps:
                outl += mapdata[n]
            i += 1 + len(MAPLUMPS)
            continue
        if i == fs:
            outl.append(('F_START', b''))
            outl += [(m, dd) for m, dd in lumps[fs + 1:fe] if dd and m in used_flat]
            outl.append(('F_END', b''))
            i = fe + 1
            continue
        if i == ss:
            outl.append(('S_START', b''))
            outl += [(m, dd) for m, dd in lumps[ss + 1:se_] if dd and m[:4] in keep_spr]
            outl.append(('S_END', b''))
            i = se_ + 1
            continue
        if i == ps:
            outl.append(('P_START', b''))
            outl += [(m, dd) for m, dd in lumps[ps + 1:pe] if dd and m in keep_patch_names]
            outl.append(('P_END', b''))
            i = pe + 1
            continue
        i += 1
        if n.startswith('D_'):
            outl.append((n, b''))  # stub: S_ChangeMusic needs the name
        elif n.startswith(('DS', 'DP')) or n in DROP_OTHER:
            continue
        elif re.fullmatch(r'WILV[1-3]\d|WIA[12]\d+|END\d', n):
            continue  # later episodes only
        elif n in ('DEMO2', 'DEMO3', 'DEMO4'):
            # Ultimate rules cycle four demos; all replay DEMO1.
            outl.append((n, demo1))
        elif n == 'TEXTURE1':
            outl.append((n, build_textures(keep_tex, remap)))
        elif n == 'TEXTURE2':
            continue
        elif n == 'PNAMES':
            outl.append((n, new_pnames))
        else:
            outl.append((n, d))

    # Write, sharing storage for identical lumps.
    body, dirs, pos_of = bytearray(), [], {}
    for n, d in outl:
        key = bytes(d)
        if d and key in pos_of:
            pos = pos_of[key]
        else:
            pos = 12 + len(body)
            if d:
                pos_of[key] = pos
            body += d
            while len(body) % 4:
                body += b'\0'
        dirs.append(struct.pack('<ii8s', pos if d else 0, len(d), n.encode('latin1')))
    with open(out, 'wb') as f:
        f.write(struct.pack('<4sii', b'IWAD', len(dirs), 12 + len(body)))
        f.write(body)
        f.write(b''.join(dirs))
    print(f'maps {maps} things {sorted(thing_types)}')
    print(f'textures {len(keep_tex)}/{len(alltex)} patches {len(used_p)}/{pcount} '
          f'flats {sum(1 for n in used_flat if n in flat_order)}/{len(flat_order)} '
          f'sprites {sorted(keep_spr)}')
    print(f'lumps {len(dirs)} bytes {12 + len(body) + 16 * len(dirs)}')


if __name__ == '__main__':
    main()
