#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""The five line drawings in the window of Options > Video's list (drawing() in mockup.js), for the game: 116 x 80 pixels of 16
greys, as runs. They are ours; their frame, their row of icons and the letters on their plates come off the disc as the game runs
(shim/mu_video_words.c).

    python tools/melee_mockup/examples/video-menu/drawings.py <src/sourceport/game/include/mu_video_drawings.h>
"""
import sys
from math import pi, sin, cos
from PIL import Image, ImageDraw

X0, Y0, W, H, K = 6, 18, 116, 80, 12   # the window's place on the 128 x 104 picture; drawn K times as large
DIM = .42


class Art:
    def __init__(self): self.im = Image.new("F", (W, H), 0)

    def put(self, draw, v):   # one shape, over what is there
        m = Image.new("L", (W * K, H * K), 0)
        draw(ImageDraw.Draw(m), lambda x, y: ((x - X0) * K, (y - Y0) * K))
        m = m.resize((W, H), Image.BOX)
        p, q = self.im.load(), m.load()
        for y in range(H):
            for x in range(W):
                a = q[x, y] / 255 * abs(v)
                p[x, y] = p[x, y] * (1 - q[x, y] / 255) if v < 0 else a + p[x, y] * (1 - a)

    def poly(self, v, *pts): self.put(lambda d, at: d.polygon([at(*p) for p in pts], fill=255), v)

    def fill(self, x, y, w, h, v=1): self.poly(v, (x, y), (x + w, y), (x + w, y + h), (x, y + h))

    def line(self, pts, v=1, t=1, dash=None):
        def draw(d, at):
            for a, b in zip(pts, pts[1:]):
                n = ((b[0] - a[0]) ** 2 + (b[1] - a[1]) ** 2) ** .5 or 1
                ux, uy = (b[0] - a[0]) / n, (b[1] - a[1]) / n
                s = 0
                while s < n:
                    e = min(n, s + dash[0]) if dash else n
                    p, q = (a[0] + ux * s, a[1] + uy * s), (a[0] + ux * e, a[1] + uy * e)
                    ox, oy = -uy * t / 2, ux * t / 2
                    d.polygon([at(p[0] + ox, p[1] + oy), at(q[0] + ox, q[1] + oy), at(q[0] - ox, q[1] - oy), at(p[0] - ox, p[1] - oy)], fill=255)
                    s = e + (dash[1] if dash else 1)
        self.put(draw, v)

    def box(self, x, y, a, b, v=1, t=1, dash=None):
        if dash:
            x, y, a, b = x + .5, y + .5, a - 1, b - 1
            return self.line([(x, y), (x + a, y), (x + a, y + b), (x, y + b), (x, y)], v, t, dash)
        for r in ((x, y, a, t), (x, y + b - t, a, t), (x, y + t, t, b - 2 * t), (x + a - t, y + t, t, b - 2 * t)): self.fill(*r, v)

    def oval(self, x, y, rx, ry, v=1, t=1):
        self.put(lambda d, at: (d.ellipse(at(x - rx - t / 2, y - ry - t / 2) + at(x + rx + t / 2, y + ry + t / 2), fill=255),
                                d.ellipse(at(x - rx + t / 2, y - ry + t / 2) + at(x + rx - t / 2, y + ry - t / 2), fill=0)), v)

    def ring(self, x, y, r, v=1, t=1): self.oval(x, y, r, r, v, t)

    def clear(self, x, y, r): self.put(lambda d, at: d.ellipse(at(x - r, y - r) + at(x + r, y + r), fill=255), -1)

    def arrow(self, x, y, s, v=1):
        self.fill(x if s > 0 else x - 6, y - 1, 6, 3, v)
        self.poly(v, (x + 6 * s, y - 4.5), (x + 11 * s, y + .5), (x + 6 * s, y + 5.5))

    def plate(self, x, y, a, v=1): self.put(lambda d, at: d.rounded_rectangle(at(x, y) + tuple(q - 1 for q in at(x + a, y + 9)), 2 * K, fill=255), v)

    def gear(self, x, y, r, n, v=1):
        P = [(x + (r if i % 4 < 2 else r - 4) * cos(i / n / 2 * pi), y + (r if i % 4 < 2 else r - 4) * sin(i / n / 2 * pi)) for i in range(n * 4 + 1)]
        self.line(P, v, 1.5)
        self.ring(x, y, r * .55, v)
        self.ring(x, y, 3, v)


def screen(g):
    D = DIM
    g.box(11, 23, 44, 70, 1, 2); g.box(73, 23, 44, 70, D, 2)
    g.box(16, 34, 34, 24, 1, 2); g.fill(30, 58, 6, 4); g.fill(24, 62, 18, 2); g.box(20, 38, 15, 11); g.fill(20, 38, 15, 3); g.plate(20, 78, 26)
    g.box(78, 38, 34, 26, D, 2); g.box(82, 42, 19, 18, D); g.ring(107, 45, 2.5, D); g.ring(107, 53, 2.5, D)
    g.line([(88, 28), (94, 38), (101, 28)], D); g.plate(81, 78, 28, D)
    g.arrow(58, 42, 1); g.arrow(70, 74, -1)


def sync(g):
    g.gear(48, 43, 20, 12); g.gear(80, 48, 13, 8, DIM); g.box(10, 72, 108, 21, 1, 2)
    for i in range(5):
        g.poly(1, (16 + i * 21, 75), (22 + i * 21, 75), (19 + i * 21, 80)); g.fill(23 + i * 21, 84, 11, 5, DIM)
    g.fill(12, 81, 104, 1, DIM)


def shape(g):
    g.box(40, 32, 48, 42, 1, 2); g.box(44, 36, 40, 34, DIM); g.box(24, 32, 80, 42, DIM, 1, (3, 2))
    g.arrow(35, 52, -1); g.arrow(93, 52, 1); g.fill(28, 86, 72, 1); g.fill(63, 82, 3, 9)
    for i in range(7): g.fill(28 + i * 12, 84, 1, 5, DIM)


def picture(g):
    D = DIM
    g.oval(64, 54, 45, 17, D)
    for c in ((25, 46, 13), (103, 46, 13), (64, 60, 25)): g.clear(*c)
    g.ring(25, 46, 13, D); g.ring(103, 46, 13, D); g.ring(64, 60, 25, 1, 2)
    g.line([(x + .5, y + .5) for x, y in ((17, 53), (17, 49), (22, 49), (22, 45), (27, 45), (27, 41), (33, 41), (33, 53), (17, 53))], D)
    for i in range(4):
        for k in range(4):
            if (i + k) % 2: g.fill(95 + i * 4, 38 + k * 4, 4, 4, D)
    g.box(50, 54, 20, 20); g.box(53, 57, 14, 14); g.box(56, 60, 8, 8)
    g.line([(50.5, 54), (58.5, 46.5), (78, 46.5), (70, 54)]); g.line([(77.5, 46.5), (77.5, 66), (70, 73.5)])
    g.arrow(36, 90, -1); g.arrow(92, 90, 1)


def motion(g):
    g.box(9, 23, 110, 71, 1, 2); g.box(14, 28, 60, 46); g.fill(15, 52, 58, 2)
    for i in range(6): g.fill(15, 49 - i * 4, 58, 1, .5 - i * .075)
    g.plate(34, 80, 20); g.fill(79, 25, 1, 67, DIM)
    for i in range(6):
        x, y, a, v = 89 + i % 2 * 19, 36 + i // 2 * 22, -2.4 + i * .8, DIM if i else 1
        g.ring(x, y, 6, v); g.line([(x, y), (x + 5 * cos(a), y + 5 * sin(a))], v); g.fill(x - 5, y + 9, 11, 2, v)


def main():
    with open(sys.argv[1], "w", newline="\n") as f:
        f.write("/* Generated by tools/melee_mockup/examples/video-menu/drawings.py: don't edit. The line drawings in the window of Options >\n"
                " * Video's list, ours: %d by %d at %d, %d of the picture. A byte is a grey (high) and how many pixels less one (low). */\n"
                "#ifndef MU_VIDEO_DRAWINGS_H\n#define MU_VIDEO_DRAWINGS_H\nenum { MU_VD_X = %d, MU_VD_Y = %d, MU_VD_W = %d, MU_VD_H = %d };\n" % (W, H, X0, Y0, X0, Y0, W, H))
        for name in ("screen", "sync", "shape", "picture", "motion"):
            g = Art()
            globals()[name](g)
            px = [min(15, int(v * 15 + .5)) for p in [g.im.load()] for v in (p[x, y] for y in range(H) for x in range(W))]
            if len(sys.argv) > 2:
                im = Image.new("L", (W, H)); im.putdata([v * 17 for v in px]); im.resize((W * 4, H * 4), 0).save("%s/%s.png" % (sys.argv[2], name))
            out, i = [], 0
            while i < len(px):
                n = 1
                while n < 16 and i + n < len(px) and px[i + n] == px[i]: n += 1
                out.append(px[i] << 4 | n - 1)
                i += n
            f.write("static const unsigned char mu_vd_%s[] = {\n%s};\n" % (name, "".join("    " + " ".join("%d," % v for v in out[k:k + 28]) + "\n" for k in range(0, len(out), 28))))
        f.write("static const unsigned char* const mu_vd_all[5] = { mu_vd_screen, mu_vd_sync, mu_vd_shape, mu_vd_picture, mu_vd_motion };\n#endif\n")


main()
