#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""What differs between a fighter's costumes besides colour, read from the disc's files (Pl<xx><costume>.dat).

    python tools/costume_audit.py <folder of extracted disc files> [Ca Fx ...]        (all fighters when none are named)
    python tools/costume_audit.py <folder> --skin [Ca Fx ...]                         what a skin can recolour

The first compares every costume's skeleton with the neutral one's: joints added or missing, and joints whose bind pose
(translation, rotation, scale) or flags differ. The game's animation code puts a costume's bind pose back on every joint
as a motion starts (ftAnim_8006FA58), so a joint a motion has no track for stands where the COSTUME has it: a different
number there moves hurtboxes, hitboxes and the ECB.

--skin lists each costume's materials and pictures: how many, which formats, how many bytes.

Needs NumPy (tools/melee_mockup's readers). Reads only; prints only.
"""
import os
import sys
import struct
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), 'melee_mockup'))
from hsd_archive import Archive   # noqa: E402
from gx_textures import size_of   # noqa: E402

FORMATS = {0: 'I4', 1: 'I8', 2: 'IA4', 3: 'IA8', 4: 'RGB565', 5: 'RGB5A3', 6: 'RGBA8', 8: 'CI4', 9: 'CI8', 10: 'CI14', 14: 'CMPR'}
SUFFIX = ['Nr', 'Re', 'Bu', 'Gr', 'Wh', 'Ye', 'Bk', 'Or', 'La', 'Pi', 'Aq', 'Gy']


def joints(a, at):
    out = []

    def walk(j, parent):
        while j:
            me = len(out)
            out.append({'at': j, 'parent': parent, 'flags': a.u32(j + 4), 'r': a.v3(j + 0x14), 's': a.v3(j + 0x20),
                        't': a.v3(j + 0x2C)})
            if not a.u32(j + 4) & 0x1000:
                walk(a.u32(j + 8), me)
            j = a.u32(j + 12)
    walk(at, -1)
    return out


def root(a):
    names = [n for n in a.roots if n.endswith('_joint') and 'matanim' not in n and 'shapeanim' not in n]
    return names[0], a.roots[names[0]]


def meshes(a, js):
    for i, j in enumerate(js):
        if j['flags'] & 0x5020:
            continue
        d = a.u32(j['at'] + 0x10)
        while d:
            yield i, d
            d = a.u32(d + 4)


def costumes(folder, code):
    for s in SUFFIX:
        for ext in ('.usd', '.dat'):
            p = os.path.join(folder, 'Pl%s%s%s' % (code, s, ext))
            if os.path.exists(p):
                yield s, p
                break


def fighters(folder):
    return sorted({f[2:4] for f in os.listdir(folder) if f.startswith('Pl') and f[4:7] == 'Nr.'})


def main(argv):
    skin = '--skin' in argv
    argv = [x for x in argv if x != '--skin']
    if len(argv) < 2:
        print(__doc__)
        return 1
    folder = argv[1]
    for code in argv[2:] or fighters(folder):
        base = None
        for s, path in costumes(folder, code):
            a = Archive(open(path, 'rb').read())
            name, at = root(a)
            js = joints(a, at)
            ms = list(meshes(a, js))
            if skin:
                mats, imgs, fmts = 0, {}, {}
                for _, d in ms:
                    m = a.u32(d + 8)
                    mats += 1
                    t = a.u32(m + 8) if m else 0
                    while t:
                        im = a.u32(t + 0x4C)
                        if im:
                            w, h, f = a.u16(im + 4), a.u16(im + 6), a.u32(im + 8)
                            imgs[a.u32(im)] = (w, h, f, size_of(f, w, h))
                        t = a.u32(t + 4)
                for w, h, f, n in imgs.values():
                    fmts[FORMATS.get(f, f)] = fmts.get(FORMATS.get(f, f), 0) + 1
                print('%s%s: %d joints, %d meshes, %d pictures %s, %d KB' % (
                    code, s, len(js), len(ms), len(imgs), fmts, sum(v[3] for v in imgs.values()) // 1024))
                continue
            if base is None:
                base, bms = js, ms
                print('%s: neutral has %d joints, %d meshes' % (code, len(js), len(ms)))
                continue
            line = []
            if len(js) != len(base):
                line.append('%d joints instead of %d' % (len(js), len(base)))
            if len(ms) != len(bms):
                line.append('%d meshes instead of %d' % (len(ms), len(bms)))
            moved = []
            if [j['parent'] for j in js] != [j['parent'] for j in base]:
                line.append('tree differs')
            else:
                for i, (x, y) in enumerate(zip(base, js)):
                    d = {k: max(abs(p - q) for p, q in zip(x[k], y[k])) for k in 'rst'}
                    if d['t'] > 1e-4 or d['r'] > 1e-4 or d['s'] > 1e-4:
                        moved.append((i, d, x, y))
            if moved:
                line.append('%d joints differ: ' % len(moved) + ', '.join(
                    '%d(%s)' % (i, ' '.join('%s %.4g' % (k, v) for k, v in d.items() if v > 1e-4)) for i, d, _, _ in moved[:14]))
            print('  %s: %s' % (s, '; '.join(line) or 'same skeleton'))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
