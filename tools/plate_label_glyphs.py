#!/usr/bin/env python3
"""Makes src/port/runtime/hle/options_label_glyphs.h: the letters Melee's menu plate labels have no picture of.

The plate labels (MnMaAll's MenMainCursor_Top, 176x30 IA4: "Trophies", "Event Match", ...) hold most of the
alphabet, and options_label.h cuts those letters from the player's disc. The rest are drawn here as shapes, to
the measurements of the disc's own letters. Nothing in the output is copied from the disc or from a font.

What the shapes follow (pixels; y 0 is the top of a capital, 21 the baseline):
  - capitals 21 high, small letters 14.5, tails 3.5 below the baseline;
  - uprights 5 wide (small letters 4.5), bars 2 high: curves are an elliptical pen of that size, so they go from
    thick at the sides to thin at the top and bottom as the disc's O, S and e do;
  - strokes leaning right are thin where the disc's are (M, x, y);
  - a black outline 2 px wide, round at the corners.
CHECK holds the same construction of letters the disc does have, to compare with it (--check, with the disc's
MnMaAll.usd: prints how far each is from the disc's picture).

Run: python tools/plate_label_glyphs.py [--check MnMaAll.usd] [--sheet out.png]      Needs Pillow and numpy.
"""
import argparse
import math
import os
import struct

import numpy as np
from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, '..', 'src', 'port', 'runtime', 'hle', 'options_label_glyphs.h')
SS = 16          # supersampling
H = 30           # the labels' height
BASE = 23        # the baseline's row (the row above it is a letter's last)
TOP = BASE - 20  # a capital's first row
PAD = 4.5        # room left of the letter: half a pixel in, for the soft sides the disc's uprights have
OUTLINE = 2.0
CAP = (2.5, 1.05)      # the pen of capitals and digits: half its width, half its height
LOW = (2.3, 1.0)       # and of small letters


class Shape:
    def __init__(self, w):
        self.w = int(math.ceil(w) + 2 * PAD)
        self.m = np.zeros((H * SS, self.w * SS), bool)

    def _xy(self, p):
        return ((p[0] + PAD) * SS, (p[1] + TOP) * SS)

    def _mask(self, draw):
        im = Image.new('1', (self.w * SS, H * SS), 0)
        draw(ImageDraw.Draw(im))
        return np.asarray(im)

    def poly(self, *pts):
        q = [self._xy(p) for p in pts]
        # ImageDraw fills through the last pixel: pull the right and bottom edges in by one.
        cx = sum(p[0] for p in q) / len(q)
        cy = sum(p[1] for p in q) / len(q)
        q = [(x - (1 if x > cx else 0), y - (1 if y > cy else 0)) for x, y in q]
        self.m |= self._mask(lambda d: d.polygon(q, fill=1))
        return self

    def box(self, x0, y0, x1, y1):
        return self.poly((x0, y0), (x1, y0), (x1, y1), (x0, y1))

    def pen(self, path, pen, clip=None):
        """The pen along a path; clip = (x0, y0, x1, y1) cuts its ends square."""
        rx, ry = pen[0] * SS, pen[1] * SS

        def draw(d):
            for a, b in zip(path, path[1:]):
                n = max(1, int(math.dist(a, b) * SS / 2))
                for k in range(n + 1):
                    x, y = self._xy((a[0] + (b[0] - a[0]) * k / n, a[1] + (b[1] - a[1]) * k / n))
                    d.ellipse((x - rx, y - ry, x + rx - 1, y + ry - 1), fill=1)
        m = self._mask(draw).copy()
        if clip:
            yy, xx = np.mgrid[0:H * SS, 0:self.w * SS]
            x0, y0 = self._xy(clip[:2])
            x1, y1 = self._xy(clip[2:])
            m &= (xx >= x0) & (xx < x1) & (yy >= y0) & (yy < y1)
        self.m |= m
        return self

    def keep(self, f):
        """Only where f(x, y) >= 0."""
        yy, xx = np.mgrid[0:H * SS, 0:self.w * SS]
        self.m &= f((xx + .5) / SS - PAD, (yy + .5) / SS - TOP) >= 0
        return self

    def add(self, other):
        self.m |= other.m
        return self

    def turned(self, w, h=21.0):
        """Turned half round inside w x h (6 -> 9)."""
        s = Shape(self.w - 2 * PAD)
        yy, xx = np.nonzero(self.m)
        nx = np.round((w + 2 * PAD) * SS - 1 - xx).astype(int)
        ny = np.round((h + 2 * TOP) * SS - 1 - yy).astype(int)
        ok = (nx >= 0) & (nx < s.w * SS) & (ny >= 0) & (ny < H * SS)
        s.m[ny[ok], nx[ok]] = True
        return s

    def picture(self):
        """(intensity, alpha, first fill column, fill width) at the labels' size."""
        r = int(OUTLINE * SS)
        out = np.zeros_like(self.m)
        m = self.m
        for dy in range(-r, r + 1):
            half = int(math.sqrt(r * r - dy * dy))
            row = np.zeros_like(m)
            if dy >= 0:
                row[dy:] = m[:m.shape[0] - dy]
            else:
                row[:dy] = m[-dy:]
            c = np.cumsum(np.pad(row.astype(np.int32), ((0, 0), (half + 1, half))), 1)
            out |= (c[:, 2 * half + 1:] - c[:, :c.shape[1] - 2 * half - 1]) > 0
        box = lambda a: a.reshape(H, SS, self.w, SS).mean((1, 3))
        fill, alpha = box(m), box(out)
        i = np.where(alpha > 0, np.minimum(1, fill / np.maximum(alpha, 1e-6)), 0)
        i4, a4 = np.round(i * 15).astype(int), np.round(alpha * 15).astype(int)
        lit = np.nonzero(((i4 >= 8) & (a4 >= 8)).any(0))[0]
        return i4, a4, int(lit[0]), int(lit[-1] + 1 - lit[0])


def arc(cx, cy, a, b, t0, t1, n=2.25):
    """Part of an oval, a little squarer than an ellipse as the disc's are. Degrees: 0 right, 90 down."""
    pts = []
    k = max(8, int(abs(t1 - t0) / 3))
    for j in range(k + 1):
        t = math.radians(t0 + (t1 - t0) * j / k)
        c, s = math.cos(t), math.sin(t)
        pts.append((cx + a * math.copysign(abs(c) ** (2 / n), c), cy + b * math.copysign(abs(s) ** (2 / n), s)))
    return pts


def bez(p0, p1, p2, p3, k=24):
    return [tuple((1 - t) ** 3 * p0[j] + 3 * (1 - t) ** 2 * t * p1[j] + 3 * (1 - t) * t * t * p2[j] + t ** 3 * p3[j]
                  for j in (0, 1)) for t in (i / k for i in range(k + 1))]


def oval(s, x0, y0, x1, y1, pen, n=2.25):
    return s.pen(arc((x0 + x1) / 2, (y0 + y1) / 2, (x1 - x0) / 2 - pen[0], (y1 - y0) / 2 - pen[1], 0, 360, n), pen)


ALL = 99
B = 21.0         # baseline
X = 6.5          # top of a small letter


def capitals():
    g = {}
    g['B'] = (Shape(17.6).box(0, 0, 5, B)
              .pen([(1, 1)] + arc(9.3, 5.5, 4.6, 4.5, 270, 450) + [(1, 10)], (2.5, 1), (0, 0, ALL, B))
              .pen([(1, 10)] + arc(9.5, 15, 5.6, 5, 270, 450) + [(1, 20)], (2.5, 1), (0, 0, ALL, B)))
    g['F'] = Shape(14.5).box(0, 0, 5, B).box(0, 0, 14.5, 2).box(0, 9.5, 13.5, 11.5)
    g['H'] = Shape(18).box(0, 0, 5, B).box(13, 0, 18, B).box(4, 9.5, 14, 11.5)
    g['J'] = Shape(13).pen([(10.5, -2), (10.5, 13.5)] + arc(6.5, 14, 4, 5.95, 0, 180), CAP, (0, 0, ALL, B + .2)) \
        .keep(lambda x, y: np.where((x < 6) & (y < 14.0), -1, 1))
    g['K'] = Shape(19)
    g['K'].poly((13.0, 0), (17.6, 0), (4.5, 14.4), (4.5, 9.6))
    leg = Shape(19).poly((4.6, 5.5), (10.4, 5.5), (19, B), (13.0, B)).keep(lambda x, y: (x - 13.0) * 9.6 + y * 8.5)
    g['K'].add(leg).box(0, 0, 5, B)
    g['Q'] = oval(Shape(21.6), 0, 0, 20.8, B, (2.6, 1.05)).poly((10.2, 13.6), (15.0, 13.6), (21.6, 21.6), (16.2, 21.6))
    g['U'] = Shape(18).pen([(2.5, -2), (2.5, 13)] + arc(9, 13.2, 6.5, 6.75, 180, 0) + [(15.5, 13), (15.5, -2)],
                           CAP, (0, 0, ALL, B + .2))
    g['W'] = Shape(27).poly((0, 0), (5.3, 0), (10.4, B), (5.2, B)).poly((11.6, 0), (15.2, 0), (10.2, B), (6.9, B)) \
        .poly((11.6, 0), (16.8, 0), (21.8, B), (16.6, B)).poly((22.7, 0), (27, 0), (21.6, B), (17.6, B))
    g['X'] = Shape(19).poly((.4, 0), (6.7, 0), (19, B), (12.7, B)).poly((14, 0), (18, 0), (4.1, B), (0, B))
    g['Y'] = Shape(18.4).poly((0, 0), (5.7, 0), (11.6, 12.6), (6.6, 12.6)).poly((13.6, 0), (18.4, 0), (11.6, 12.6), (7.6, 12.6)) \
        .box(6.6, 12.2, 11.6, B)
    g['Z'] = Shape(16.4).box(.8, 0, 16, 2).box(0, 19, 16.4, B).poly((9.7, 1.5), (16, 1.5), (6.4, 19.5), (0, 19.5))
    return g


def smalls():
    g = {}
    g['f'] = Shape(11.4).pen([(5, 23), (5, 5)] + bez((5, 5), (5, 2.2), (6.8, 1), (9.8, 1)) + [(13, 1.1)], LOW,
                             (0, 0, 11.4, B)).box(0, X, 10.4, 8.4)
    g['j'] = Shape(7.6).box(3, 0, 7.5, 4.7).pen([(5.25, 3), (5.25, 20)] + bez((5.25, 20), (5.25, 22.8), (3.6, 23.9), (.8, 23.9))
                                                + [(-3, 23.9)], (2.25, 1), (0, X, ALL, ALL))
    g['k'] = Shape(15).poly((9.6, X), (13.4, X), (4, 16.8), (4, 12.7))
    leg = Shape(15).poly((3.8, 9.5), (9.2, 9.5), (15.2, B), (9.8, B)).keep(lambda x, y: (x - 9.6) * 6.2 + (y - X) * 5.6)
    g['k'].add(leg).box(0, 0, 4.5, B)
    g['q'] = oval(Shape(14.6), 0, 6.2, 13.6, 21.2, (2.4, .95)).box(10.1, X, 14.6, 24.5)
    g['w'] = Shape(22).poly((0, X), (5, X), (9, B), (4.4, B)).poly((9.4, X), (12.5, X), (8.8, B), (5.6, B)) \
        .poly((9.4, X), (13.9, X), (17.9, B), (13.5, B)).poly((18, X), (21.8, X), (17.7, B), (14, B))
    g['x'] = Shape(14.8).poly((0, X), (5.7, X), (14.8, B), (9.1, B)).poly((10.3, X), (13.7, X), (3.7, B), (.3, B))
    g['z'] = Shape(13).box(.5, X, 12.6, 8.4).box(0, 19.1, 13, B).poly((6.8, 8), (12.6, 8), (6, 19.5), (0, 19.5))
    return g


def digits():
    g = {}
    g['0'] = oval(Shape(16.4), 0, 0, 16.4, B, CAP)
    g['2'] = Shape(15.6).pen(arc(7.8, 6.4, 5, 5.35, 180, 372) + bez((12.7, 7.6), (12.2, 11.2), (5.4, 13.8), (2.9, 20)), CAP,
                             (0, 0, ALL, B)).box(.4, 19, 15.4, B).keep(lambda x, y: np.where((x < 5.4) & (y > 6.6) & (y < 11), -1, 1))
    top = arc(7.6, 5.55, 4.7, 4.5, 180, 450) + [(5.4, 10.05)]
    low = [(5.4, 10.05)] + arc(7.6, 15.0, 5.5, 4.95, 270, 540)
    cut = lambda x, y: np.where((x < 5.6) & (y > 6.0) & (y < 15.0), -1, 1)
    g['3'] = Shape(15.8).pen(top, CAP).pen(low, CAP).keep(cut)
    g['4'] = Shape(16.6).box(8.8, 0, 13.8, B).box(0, 14.6, 16.6, 16.6).poly((8.8, 0), (11.4, 0), (3.2, 14.8), (0, 14.8))
    g['5'] = Shape(15.8).box(2.6, 0, 14.4, 2).poly((2.6, 0), (5.2, 0), (4.6, 11.4), (1.6, 11.4)) \
        .pen(arc(7.6, 13.9, 5.6, 6.05, 214, 540), CAP, (0, 7, ALL, ALL)) \
        .keep(lambda x, y: np.where((x < 5.6) & (y > 11.4) & (y < 15.0), -1, 1))
    g['6'] = oval(Shape(16.2), 0, 7.8, 16.2, B, CAP) \
        .pen([(2.5, 14)] + bez((2.5, 14), (2.0, 5.5), (4.8, 1.05), (8.8, 1.05)) + arc(8.8, 5.4, 4.5, 4.35, 270, 360), CAP) \
        .keep(lambda x, y: np.where((x > 9.5) & (y > 5.4) & (y < 7.7), -1, 1))
    g['7'] = Shape(15.4).box(0, 0, 15.4, 2).poly((10.4, 1.5), (15.4, 1.5), (9.8, B), (4.4, B))
    g['8'] = oval(oval(Shape(16.4), .9, 0, 15.5, 10.9, CAP), 0, 9.0, 16.4, B, CAP)
    g['9'] = g['6'].turned(16.2)
    return g


def marks():
    g = {}
    g['!'] = Shape(5).poly((0, 0), (5, 0), (3.9, 14), (1.1, 14)).box(0, 16, 5, B)
    g['?'] = Shape(14.4).pen(arc(7.2, 5.9, 4.7, 4.85, 180, 380) + bez((11.6, 7.8), (10.6, 10.0), (7.4, 10.4), (7.2, 14)), CAP,
                             (0, 0, ALL, 14)).box(4.7, 16, 9.7, B) \
        .keep(lambda x, y: np.where((x < 4.7) & (y > 6.4), -1, 1))
    g[','] = Shape(5).box(0, 16, 5, B).poly((2.4, B - .1), (5, B - .1), (2.2, 24.6), (.2, 24.6))
    g["'"] = Shape(4.6).poly((0, 0), (4.6, 0), (3.6, 7), (1, 7))
    g[':'] = Shape(5).box(0, 7.5, 5, 12.5).box(0, 16, 5, B)
    g['/'] = Shape(10).poly((6.9, -.5), (10, -.5), (3.1, 22.5), (0, 22.5))
    g['('] = Shape(7.4).pen(arc(9.4, 10.75, 7.1, 13.0, 118, 242, 2.0), (2.0, .8), (0, -1, ALL, 23.5))
    g[')'] = Shape(7.4).pen(arc(-2.0, 10.75, 7.1, 13.0, -62, 62, 2.0), (2.0, .8), (0, -1, ALL, 23.5))
    g['+'] = Shape(14).box(0, 10.6, 14, 13.1).box(5.2, 5.6, 8.8, 18.1)
    return g


def check_shapes():
    """Letters the disc has, built the same way: (letter, image, fill run, that image's baseline row)."""
    g = {}
    g['O', 3, 0, 23] = oval(Shape(20.8), 0, 0, 20.8, B, (2.6, 1.05))
    g['D', 4, 0, 24] = Shape(19).box(0, 0, 5, B).pen([(1, 1)] + arc(8.8, 10.5, 7.7, 9.5, 270, 450) + [(1, 20)], (2.5, 1), (0, 0, ALL, B))
    g['E', 24, 0, 24] = Shape(14.5).box(0, 0, 5, B).box(0, 0, 14.5, 2).box(0, 9.5, 13.9, 11.5).box(0, 19, 14.9, B)
    g['V', 1, 0, 24] = Shape(20).poly((0, 0), (5.7, 0), (12, B), (6, B)).poly((14, 0), (19.7, 0), (13.7, B), (7.7, B))
    g['u', 20, 2, 24] = Shape(14).pen([(2.25, 3), (2.25, 16)] + arc(7, 16, 4.75, 4.1, 180, 90) + bez((7, 20.1), (9.5, 20.1), (11, 18), (11.6, 16)),
                                      (2.25, 1), (0, X, ALL, ALL)).box(9.5, X, 14, B)
    g['p', 3, 1, 23] = oval(Shape(14.6), 1, 6.2, 14.6, 21.2, (2.4, .95)).box(0, X, 4.5, 24.5)
    g['v', 26, 5, 24] = Shape(15).poly((0, X), (5, X), (9.6, B), (5, B)).poly((9.8, X), (14.6, X), (9.9, B), (5.4, B))
    g['t', 14, 6, 23] = Shape(10.7).pen([(5.2, -3), (5.2, 17)] + bez((5.2, 17), (5.2, 19.4), (6.5, 20.1), (8.4, 20.1)) + [(12, 19.8)], (2.25, 1),
                                        (0, 1.4, 10.6, ALL)).box(0, X, 10.6, 8.4)
    return g


def disc_labels(path):
    f = open(path, 'rb').read()
    _, ds, nr, nroot, nref = struct.unpack('>5I', f[:20])
    d = f[32:32 + ds]
    u = lambda o: struct.unpack('>I', d[o:o + 4])[0]
    h = lambda o: struct.unpack('>H', d[o:o + 2])[0]
    o = 32 + ds + nr * 4
    st = o + (nroot + nref) * 8
    roots = {}
    for i in range(nroot + nref):
        a, b = struct.unpack('>2I', f[o + i * 8:o + i * 8 + 8])
        roots[f[st + b:f.index(b'\0', st + b)].decode()] = a
    stack, order = [roots['MenMainCursor_Top_matanim_joint']], []
    while stack and len(order) < 64:
        j = stack.pop()
        if j:
            order.append(j)
            stack += [u(j + 4), u(j)]
    ta = u(u(order[3] + 8) + 8)
    out = {}
    for i in range(h(ta + 0x14)):
        q = u(u(ta + 12) + 4 * i)
        if (h(q + 4), h(q + 6), u(q + 8)) != (176, 30, 2):
            continue
        a = np.frombuffer(d, np.uint8, 176 * 32, u(q)).reshape(8, 22, 4, 8).transpose(0, 2, 1, 3).reshape(32, 176)[:30]
        out[i] = (a & 15, a >> 4)
    return out


def fill_runs(i, a):
    lit = ((i >= 8) & (a >= 8)).any(0)
    e = np.flatnonzero(np.diff(np.concatenate(([0], lit.astype(int), [0]))))
    return list(zip(e[::2], e[1::2]))


def emit(glyphs):
    out = ['// Made by tools/plate_label_glyphs.py: do not edit. The letters Melee\'s plate labels have no picture of, drawn as',
           '// shapes to the measurements of the ones they have (nothing copied from the disc or a font). 30 rows each, a texel a',
           '// byte as in the labels: alpha high, intensity low. The disc\'s own letters are used wherever there is one.',
           '// SPDX-License-Identifier: GPL-2.0-or-later',
           '#pragma once', '#include <cstdint>', '', 'namespace options_label {',
           '// The picture starts at `at` and is `w` wide; its white fill is `fill` wide from column `first`.',
           'struct Drawn { char letter; uint16_t at; uint8_t w, first, fill; };',
           'constexpr int kDrawnBase = %d;   // the row a capital ends on' % BASE]
    rows, data = [], []
    for ch, s in glyphs.items():
        i, a, first, fill = s.picture()
        cols = np.flatnonzero((a > 0).any(0))
        x0, x1 = cols[0], cols[-1] + 1
        rows.append("{'%s', %d, %d, %d, %d}," % ("\\'" if ch == "'" else ch, len(data), x1 - x0, first - x0, fill))
        data += [int(v) for v in (a[:, x0:x1] << 4 | i[:, x0:x1]).flatten()]
    out.append('inline constexpr Drawn kDrawn[%d] = {' % len(rows))
    for k in range(0, len(rows), 5):
        out.append('    ' + ' '.join(rows[k:k + 5]))
    out += ['};', 'inline constexpr uint8_t kDrawnPixels[%d] = {' % len(data)]
    for k in range(0, len(data), 28):
        out.append('    ' + ''.join('%d,' % v for v in data[k:k + 28]))
    out += ['};', '}  // namespace options_label', '']
    with open(OUT, 'w', newline='\n') as f:
        f.write('\n'.join(out))
    print('%d letters, %d bytes -> %s' % (len(rows), len(data), os.path.normpath(OUT)))


def shades(i, a):
    a = a / 15.0
    return np.stack([i * 17 * a + c * (1 - a) for c in (40, 40, 90)], -1)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--check')
    ap.add_argument('--sheet')
    args = ap.parse_args()
    glyphs = {**capitals(), **smalls(), **digits(), **marks()}
    emit(glyphs)
    lines = [[s.picture()[:2] for s in group().values()] for group in (capitals, smalls, digits, marks)]
    if args.check:
        labels = disc_labels(args.check)
        ours, disc = [], []
        for (ch, image, run, base), s in check_shapes().items():
            i, a, first, fill = s.picture()
            I, A = labels[image]
            x0, x1 = fill_runs(I, A)[run]
            up = base - BASE
            best = None
            for sh in (-1, 0, 1):
                w = max(fill, x1 - x0) + 2
                x = i[:H - up, first - 1:first - 1 + w]
                y = I[up:, x0 - 1 + sh:x0 - 1 + sh + w]
                n = min(x.shape[1], y.shape[1])
                e = np.abs(x[:, :n] - y[:, :n]).sum() / y.sum()
                best = e if best is None else min(best, e)
            print('%s: ours %d wide, the disc %d; %.0f%% of its ink differs' % (ch, fill, x1 - x0, best * 100))
            ours.append((i, a))
            disc.append((np.roll(I, -up, 0)[:, x0 - 3:x1 + 3], np.roll(A, -up, 0)[:, x0 - 3:x1 + 3]))
        lines += [ours, disc]
    if args.sheet:
        strips = [np.concatenate([shades(*p) for p in l], 1) for l in lines]
        w = max(s.shape[1] for s in strips)
        im = np.concatenate([np.pad(s, ((0, 2), (0, w - s.shape[1]), (0, 0))) for s in strips])
        Image.fromarray(im.astype('uint8')).resize((w * 4, im.shape[0] * 4), 0).save(args.sheet)


if __name__ == '__main__':
    main()
