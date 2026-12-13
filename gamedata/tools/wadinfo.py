# Pulse Arcade
# Copyright (C) 2026 Apollo Automation
# SPDX-License-Identifier: GPL-3.0-or-later
#
# This program is free software: you can redistribute it and/or modify it
# under the terms of the GNU General Public License as published by the Free
# Software Foundation, either version 3 of the License, or (at your option)
# any later version. See the LICENSE file at the top of this project.
import struct, sys, collections
def read_wad(path):
    d = open(path, 'rb').read()
    ident, n, off = struct.unpack_from('<4sii', d, 0)
    lumps = []
    for i in range(n):
        pos, size, name = struct.unpack_from('<ii8s', d, off + 16 * i)
        lumps.append((name.rstrip(b'\0').decode('latin1').upper(), d[pos:pos + size]))
    return ident, lumps
if __name__ == '__main__':
    ident, lumps = read_wad(sys.argv[1])
    print(ident, len(lumps))
    cat = collections.Counter(); sec = None
    for name, data in lumps:
        if name.endswith('_START'): sec = name; continue
        if name.endswith('_END'): sec = None; continue
        if sec: k = sec
        elif name.startswith('D_'): k = 'music'
        elif name.startswith(('DS', 'DP')): k = 'sound'
        elif len(name) == 4 and name[0] == 'E' and name[2] == 'M' or name.startswith('MAP'): k = 'maphdr'
        elif name in ('THINGS','LINEDEFS','SIDEDEFS','VERTEXES','SEGS','SSECTORS','NODES','SECTORS','REJECT','BLOCKMAP'): k = 'mapdata'
        else: k = 'other'
        cat[k] += len(data)
    for k, v in cat.most_common(): print(f'{k:10} {v:>10}')
    for name, data in lumps:
        if name.startswith('DEMO'):
            print(name, len(data), 'ver', data[0], 'skill', data[1], 'ep', data[2], 'map', data[3])
