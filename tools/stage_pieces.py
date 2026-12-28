#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Lists what a Melee stage file is made of: its map objects (joints, KB of shape, KB of pictures) and its collision
joints (their box, their lines by kind). For finding a stage's parts and how heavy each is.

    python tools/stage_pieces.py <GrXx.dat> [more files]        e.g. old-build/model_files/GrNPo.dat

The numbers are the decomp's: a map object is Ground_GetStageGObj's id, a collision joint is mplib.c's joint id.
Each picture is counted once per object. Boxes are the file's units (the game multiplies by Ground_801C0498()).
Vertex arrays aren't counted. The files come from the player's own disc. Needs NumPy (melee_mockup/hsd_archive.py).
"""
import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), 'melee_mockup'))
from hsd_archive import Archive
from gx_textures import size_of

def model(a, root):
    seen, st, joints, mesh, pics = set(), [root], 0, 0, {}
    while st:
        o = st.pop()
        if not o or o in seen: continue
        seen.add(o); joints += 1; fl = a.u32(o + 4)
        st += [a.u32(o + 8), a.u32(o + 12)]
        if fl & 0x4020: continue   # particles, a spline: no shapes
        d = a.u32(o + 16)
        while d:
            m = a.u32(d + 8); t = a.u32(m + 8) if m else 0
            while t:
                im = a.u32(t + 0x4c)
                if im: pics[a.u32(im)] = size_of(a.u32(im + 8), a.u16(im + 4), a.u16(im + 6))
                t = a.u32(t + 4)
            p = a.u32(d + 12)
            while p:
                mesh += a.u16(p + 14) * 32; p = a.u32(p + 4)
            d = a.u32(d + 4)
    return joints, mesh / 1024, sum(pics.values()) / 1024

def main(files):
    for f in files:
        a = Archive(open(f, 'rb').read()); print(os.path.basename(f))
        h = a.roots.get('map_head')
        if h is not None:
            table, n = a.u32(h + 8), a.u32(h + 12)
            for i in range(n):
                j = a.u32(table + i * 0x34)
                if j and j != 0xFFFFFFFF: print('  object %2d: %3d joints, %6.1f KB of shape, %7.1f KB of pictures' % ((i,) + model(a, j)))
                else: print('  object %2d: made by code, or in another file' % i)
        c = a.roots.get('coll_data')
        if c is None: continue
        joints = a.u32(c + 0x24)
        for i in range(a.u32(c + 0x28)):
            o = joints + i * 0x28
            box = [round(a.f(o + 0x14 + 4 * k), 1) for k in range(4)]
            lines = [a.u16(o + 2 + 4 * k) for k in range(5)]
            print('  collision %2d: x %s to %s, y %s to %s; lines: %d floor, %d ceiling, %d right wall, %d left wall, %d turning'
                  % (i, box[0], box[2], box[1], box[3], *lines))

if __name__ == '__main__':
    main(sys.argv[1:]) if len(sys.argv) > 1 else print(__doc__)
