#!/usr/bin/env python3
"""Builds Smashketball's and Soccer's courts (GrSkb.dat, GrSoc.dat): Smash Remix's shapes, sizes and layout, with models,
pictures and light of our own.

    python tools/court_builder/courts.py <out folder>

Remix's numbers are in its own units, 30 to one of Melee's (its Dream Land is 2318 to the platform's edge, Melee's Dream
Land N64 77.27): N() turns them. The game's side (what each model and joint is, what the numbers below must agree with):
src/sourceport/game/shim/mu_hoops.h. Needs numpy and Pillow, and Windows' Impact and Arial Black for the signs.
"""
import math
import os
import struct
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import pictures as P  # noqa: E402
from hsd_write import (CLAMP, CONSTANT, DIFFUSE, MIRROR, NO_ZUPDATE, REPEAT, SHADOW, SPECULAR, TEX0, VERTEX, XLU,  # noqa: E402
                       Dat, Mesh, Obj)

U = 1 / 30.0
def N(*v): return tuple(x * U for x in v) if len(v) > 1 else v[0] * U


CUT = (0x31, 0x70, 0x70, 0, 1, 4, 5, 15, 3, 6, 0, 6)       # drawn where the picture is solid, and only there in depth
RIM_Y = N(1335.15 - 165) - .95                             # the ring's middle
RIM_X, RIM_R = N((3504 + 4261) / 2), N(378)
BALL_R = 3.57
MIRRORED = (MIRROR, MIRROR)


def shade(c, k): return tuple(x * k for x in c)
def lerp(a, b, t): return tuple(x + (y - x) * t for x, y in zip(a, b))


class Court:
    def __init__(self, soccer):
        self.soccer, self.d = soccer, Dat()
        d = self.d
        self.t_pad = d.image(P.pad(None), 'CMPR')
        self.t_metal = d.image(P.metal(), 'CMPR', False)
        self.t_fence = d.image(P.fence(), 'CMPR')

    def tex(self, im, **k): return self.d.tobj(im, **k)

    # ---- shapes ----

    def post(self, m, x, y0, y1, z, r, n=12, axis='y', tint=(255, 255, 255)):
        """A round post; the picture of a lit cylinder is laid over it as seen from the front."""
        rows = []
        for h in (y0, y1):
            row = []
            for i in range(n):
                a = 2 * math.pi * i / n
                c, s = math.cos(a), math.sin(a)
                p = (x + c * r, h, z + s * r) if axis == 'y' else (h, x + c * r, z + s * r)
                row.append(m.add(p, (c * .49 + .5, .5), shade(tint, .75 + .25 * max(s, 0))))
            rows.append(row)
        m.grid(rows, True)

    # ---- the arena around ----

    def arena(self):
        d = self.d
        inner = [(-19500, -1500), (-15608, -9795), (-6419, -17596), (6419, -17596), (15608, -9795), (19500, -1500)]
        outer = [(-22900, -1900), (-18446, -11057), (-7644, -20931), (7644, -20931), (18446, -11057), (22900, -1900)]
        inner = [N(*p) for p in inner]; outer = [N(*p) for p in outer]
        y0, y1 = N(-498), N(2581)
        rows = 9
        steps, sides, wall, dome = Mesh(), Mesh(), Mesh(), Mesh()
        cards = [Mesh(), Mesh()]
        def at(i, t): return tuple(np.array(inner[i]) * (1 - t) + np.array(outer[i]) * t)
        rise = (y1 - y0) / rows
        for k in range(rows):
            u = [0.37 * k + (.5 if k & 1 else 0)] * 2
            for i in range(5):
                a, b, a2, b2 = at(i, k / rows), at(i + 1, k / rows), at(i, (k + 1) / rows), at(i + 1, (k + 1) / rows)
                y = y0 + k * rise
                light = 1 - .55 * k / rows
                steps.quad([(a[0], y + rise, a[1]), (b[0], y + rise, b[1]), (b[0], y, b[1]), (a[0], y, a[1])], [(0, 0)] * 4,
                           [shade((34, 38, 92), light)] * 2 + [shade((16, 18, 48), light)] * 2)
                steps.quad([(a2[0], y + rise, a2[1]), (b2[0], y + rise, b2[1]), (b[0], y + rise, b[1]), (a[0], y + rise, a[1])], [(0, 0)] * 4,
                           [shade((20, 22, 58), light)] * 2 + [shade((46, 52, 118), light)] * 2)
                run = math.hypot(b[0] - a[0], b[1] - a[1]) / 118
                u0, u1 = u[0], u[0] + run
                u[0] = u1
                g = (light * 235,) * 3
                h = 15.6
                f = .42                                                      # a little in front of the step behind
                qa, qb = lerp(a, a2, f), lerp(b, b2, f)
                yy = y + rise - 1.6
                cards[k & 1].quad([(qa[0], yy + h, qa[1]), (qb[0], yy + h, qb[1]), (qb[0], yy, qb[1]), (qa[0], yy, qa[1])],
                                  [(u0, 0), (u1, 0), (u1, 1), (u0, 1)], [g] * 2 + [shade(g, .55)] * 2)
        run = 0
        for i in range(5):
            a, b = inner[i], inner[i + 1]
            L = math.hypot(b[0] - a[0], b[1] - a[1])
            n = max(2, round(L / 37.6))
            for q in range(n):
                p, r = lerp(a, b, q / n), lerp(a, b, (q + 1) / n)
                c = [(255, 255, 255)] * 2 + [(150, 152, 176)] * 2
                sides.quad([(p[0], y0, p[1]), (r[0], y0, r[1]), (r[0], N(-1626), r[1]), (p[0], N(-1626), p[1])], [(0, 0), (1, 0), (1, 1), (0, 1)], c)
            deep = [(N(-1626), 205), (N(-4876), 120), (N(-9750), 40), (N(-13500), 0)]
            for (ya, ca), (yb, cb) in zip(deep, deep[1:]):
                s = 1 / 62
                wall.quad([(a[0], ya, a[1]), (b[0], ya, b[1]), (b[0], yb, b[1]), (a[0], yb, a[1])],
                          [(run * s, -ya * s), ((run + L) * s, -ya * s), ((run + L) * s, -yb * s), (run * s, -yb * s)], [(ca,) * 3] * 2 + [(cb,) * 3] * 2)
            run += L
        ring = [(-1000, 40), (-900, -420), (-380, -830), (380, -830), (900, -420), (1000, 40)]
        top, mid, low = (6, 7, 18), (30, 34, 86), (5, 5, 12)
        for a, b in zip(ring, ring[1:]):
            for ya, yb, ca, cb in ((520, 80, top, mid), (80, -60, mid, (12, 13, 34)), (-60, -560, low, low)):
                dome.quad([(a[0], ya, a[1]), (b[0], ya, b[1]), (b[0], yb, b[1]), (a[0], yb, a[1])], [(0, 0)] * 4, [ca] * 2 + [cb] * 2)
        lamps = Mesh()
        for i in range(12):
            x = -412 + 75 * i
            y = 232 - abs(x) * .06
            s = 27
            lamps.quad([(x - s, y + s, -640), (x + s, y + s, -640), (x + s, y - s, -640), (x - s, y - s, -640)], [(0, 0), (1, 0), (1, 1), (0, 1)],
                       [(255, 250, 226)] * 4)
        stripe = (40, 90, 210) if self.soccer else (200, 30, 34)
        j = d.joint([d.dobj(dome), d.dobj(steps), d.dobj(wall, self.tex(self.t_fence)),
                     d.dobj(sides, self.tex(d.image(P.pad((238, 240, 246), stripe=stripe), 'CMPR'))),
                     d.dobj(lamps, self.tex(d.image(P.flood(), 'IA8', False), color=4, alpha=3), VERTEX | XLU | NO_ZUPDATE)])
        people = [d.joint([d.dobj(cards[k], self.tex(d.image(P.crowd(k + (3 if self.soccer else 1)), 'CMPR'), wrap=(REPEAT, CLAMP), color=4, alpha=3),
                                  VERTEX | XLU, pe=CUT)]) for k in (0, 1)]
        return j, d.joint(children=people)

    # ---- the floor and what holds it ----

    def floor(self):
        d, sc = self.d, self.soccer
        X, y = N(3521 if sc else 3525), N(3.5)
        zb, zf = (N(-2484), N(2511)) if sc else (N(-1851), N(1871))
        ix, ib, i_f = (N(2861), N(-1806), N(1832)) if sc else (N(2770), N(-1346), N(1365))
        low = N(-364)
        def light(p): return shade((255, 253, 246), 1.0 - .20 * (p[0] / X) ** 2 - .16 * ((p[2] - zf * .2) / zf) ** 2)
        play, plain, sign, edge, under = Mesh(), Mesh(), [Mesh(), Mesh()], Mesh(), Mesh()
        play.patch([(-ix, y, ib), (ix, y, ib), (ix, y, i_f), (-ix, y, i_f)], [(-1, -1), (1, -1), (1, 1), (-1, 1)], 12, 6, light)
        for za, zi in ((zb, ib), (zf, i_f)):
            plain.patch([(-X, y, za), (X, y, za), (ix, y, zi), (-ix, y, zi)], [(0, .1), (1, .1), (1, .3), (0, .3)], 10, 1, light)
        # SMASH reads from the front to the back on the left, REMIX from the back to the front on the right
        sign[0].patch([(-X, y, zf), (-X, y, zb), (-ix, y, ib), (-ix, y, i_f)], [(0, 0), (1, 0), (1, 1), (0, 1)], 4, 2, light)
        sign[1].patch([(X, y, zb), (X, y, zf), (ix, y, i_f), (ix, y, ib)], [(0, 0), (1, 0), (1, 1), (0, 1)], 4, 2, light)
        n, nz = 17, 9
        def band(a, b, count, k):
            edge.patch([(a[0], y, a[1]), (b[0], y, b[1]), (b[0], low, b[1]), (a[0], low, a[1])], [(0, 0), (count, 0), (count, 1), (0, 1)],
                       count, 1, lambda p: (255 * k,) * 3)
        band((-X, zf), (X, zf), n, 1.0); band((X, zf), (X, zb), nz, .62); band((-X, zb), (-X, zf), nz, .62); band((X, zb), (-X, zb), n, .5)
        under.quad([(-X, low, zf), (X, low, zf), (X, low, zb), (-X, low, zb)], [(0, 0)] * 4, [(54, 50, 74)] * 2 + [(14, 12, 24)] * 2)
        shaft = Mesh()
        rows = []
        for r, h in ((36, low), (31, low - 3), (25, low - 6), (22.2, low - 10), (21, low - 16), (21, -150), (21, -290)):
            k = max(0, min(1, (h + 330) / 300))
            rows.append([shaft.add((math.cos(a) * r, h, math.sin(a) * r), (math.cos(a) * .49 + .5, .5), shade((255, 255, 255), k * (.6 + .4 * max(0, math.sin(a)))))
                         for a in [2 * math.pi * i / 24 for i in range(24)]])
        shaft.grid(rows, True)
        pic = P.soccer_floor() if sc else P.basketball_floor()
        w = P.words('SMASH', 256, 64, 50), P.words('REMIX', 256, 64, 50)
        purple = d.image(np.full((8, 8, 3), P.PURPLE, np.uint8), 'CMPR', False)
        return d.joint([d.dobj(play, self.tex(d.image(pic, 'CMPR'), wrap=MIRRORED, bias=-.6), VERTEX | SHADOW),
                        d.dobj(plain, self.tex(purple), VERTEX | SHADOW),
                        d.dobj(sign[0], self.tex(d.image(w[0], 'CMPR'), wrap=(CLAMP, CLAMP)), VERTEX | SHADOW),
                        d.dobj(sign[1], self.tex(d.image(w[1], 'CMPR'), wrap=(CLAMP, CLAMP)), VERTEX | SHADOW),
                        d.dobj(edge, self.tex(d.image(P.lamps(), 'CMPR'))), d.dobj(under), d.dobj(shaft, self.tex(self.t_metal, wrap=(CLAMP, CLAMP)))])

    # ---- the walls the ball meets: an outline in the picture's plane, given depth ----

    def outline(self, pts, z0, z1, far, color, dark, sign, tile=34.0):
        """pts: the outline from its first to its last point; the solid part is on the side of `far`, a y (or ('x', x)).
        The front face at z1 and the inner side between z0 and z1."""
        m = Mesh()
        def uv(p): return (p[0] / tile, -p[1] / tile)
        def col(p):
            t = max(0, min(1, (p[1] + 150) / 260))
            return lerp(dark, color, t ** .8)
        for a, b in zip(pts, pts[1:]):
            L = math.hypot(b[0] - a[0], b[1] - a[1])
            nx, ny = (b[1] - a[1]) / L, -(b[0] - a[0]) / L
            k = .50 + .22 * max(0, ny * sign) + .10 * abs(nx)
            n = max(1, round(L / 30))
            m.patch([(a[0], a[1], z0), (b[0], b[1], z0), (b[0], b[1], z1), (a[0], a[1], z1)], [(0, 0), (L / tile, 0), (L / tile, (z1 - z0) / tile), (0, (z1 - z0) / tile)],
                    n, 2, lambda p: shade(col(p), k * (.55 + .45 * (p[2] - z0) / (z1 - z0))))
            fa, fb = ((far[1], a[1]), (far[1], b[1])) if isinstance(far, tuple) else ((a[0], far), (b[0], far))
            if math.hypot(fa[0] - fb[0], fa[1] - fb[1]) + math.hypot(a[0] - fa[0], a[1] - fa[1]) < .5:
                continue
            q = [(a[0], a[1], z1), (b[0], b[1], z1), (fb[0], fb[1], z1), (fa[0], fa[1], z1)]
            deep = max(1, round(max(math.hypot(a[0] - fa[0], a[1] - fa[1]), math.hypot(b[0] - fb[0], b[1] - fb[1])) / 34))
            m.patch(q, [uv(p) for p in q], n, deep, col)
        return m

    def walls_ball(self):
        d = self.d
        z0, z1, X = N(-579), N(579), N(4328)
        red, reddark, pur, purdark = (226, 26, 28), (96, 6, 10), (74, 54, 168), (14, 9, 34)
        dobjs = []
        for s in (-1, 1):
            far = ('x', s * 360)
            up = [(s * X, N(3380)), (s * X, N(-81))]; dn = [(s * X, N(-81)), (s * X, -330)]
            dobjs += [d.dobj(self.outline(up, z0, z1, far, red, reddark, 1), self.tex(self.t_pad)),
                      d.dobj(self.outline(dn, z0, z1, far, pur, purdark, 1), self.tex(self.t_pad))]
        dobjs.append(d.dobj(self.outline([(-360, N(3380)), (-X, N(3380)), (0, N(3380)), (X, N(3380)), (360, N(3380))], z0, z1, 420, (58, 58, 70), (40, 40, 50), -1), self.tex(self.t_pad)))
        return d.joint(dobjs)

    def walls_soccer(self):
        d = self.d
        z0, z1 = N(-464), N(471)
        green, dark, roof = (86, 176, 44), (10, 40, 8), (56, 56, 68)
        dobjs = []
        for s in (-1, 1):
            low = [N(s * x, y) for x, y in ((3521, -4461 * 2.2), (3521, 659), (3723, 781), (9402, 781), (13500, 781))]
            up = [N(s * x, y) for x, y in ((13500, 1717), (4207, 1717), (4005, 1842), (4005, 2662), (2046, 3388))]
            top = [N(s * x, y) for x, y in ((2046, 3388), (397, 3388), (221, 3522), (221, 7798))]
            dobjs += [d.dobj(self.outline(low[1:], z0, z1, -330, green, dark, 1), self.tex(self.t_pad)),
                      d.dobj(self.outline(low[:2], z0, z1, ('x', s * N(3522)), green, dark, 1), self.tex(self.t_pad)),
                      d.dobj(self.outline(up, z0, z1, N(3389), (104, 196, 56), (40, 110, 24), -1), self.tex(self.t_pad)),
                      d.dobj(self.outline(top, z0, z1, 420, roof, roof, -1), self.tex(self.t_pad))]
            m = Mesh(); q = [(s * N(2046), N(3389), z1), (s * 450, N(3389), z1), (s * 450, 420, z1), (s * N(2046), 420, z1)]
            m.patch(q, [(p[0] / 34, -p[1] / 34) for p in q], 8, 6, lambda p: roof)
            dobjs.append(d.dobj(m, self.tex(self.t_pad)))
        return d.joint(dobjs)

    # ---- the hoops: 1 the left board and ring, 2 its net, 3 and 4 the right's ----

    def hoops(self):
        d, js = self.d, []
        board = d.image(P.backboard(), 'RGB5A3'); net = d.image(P.netting(), 'IA8')
        for s in (-1, 1):
            b, ring, arm, n = Mesh(), Mesh(), Mesh(), Mesh()
            x, y0, y1, z = s * 142.7, N(1335.15 - 630), N(1335.15 + 776), N(1047)
            b.quad([(x, y1, -z), (x, y1, z), (x, y0, z), (x, y0, -z)], [(0, 0), (1, 0), (1, 1), (0, 1)], [(205, 206, 214), (255, 255, 255), (250, 250, 252), (196, 198, 208)])
            segs, tube, r = 32, 8, .95
            rows = []
            for i in range(segs):
                a = 2 * math.pi * i / segs
                row = []
                for k in range(tube):
                    t = 2 * math.pi * k / tube
                    nx, ny, nz = math.cos(a) * math.cos(t), math.sin(t), math.sin(a) * math.cos(t)
                    lit = .42 + .50 * max(0, ny * .8 + nz * .6) + .10 * abs(ny)
                    spec = max(0, ny * .75 + nz * .66) ** 14
                    c = tuple(min(255, q * lit + 200 * spec) for q in (246, 72, 24))
                    row.append(ring.add((s * RIM_X + (RIM_R + r * math.cos(t)) * math.cos(a), RIM_Y + r * math.sin(t), (RIM_R + r * math.cos(t)) * math.sin(a)), (0, 0), c))
                rows.append(row)
            ring.grid(rows + rows[:1], True)
            xa, xb = s * (RIM_X + RIM_R - .5), s * 143.2
            for ya, yb, zz, c0, c1 in ((RIM_Y + .9, RIM_Y - 3.2, 3.4, (236, 66, 24), (140, 26, 10)),):
                arm.quad([(xa, ya, zz), (xb, ya, zz), (xb, yb, zz), (xa, ya - 1.8, zz)], [(0, 0)] * 4, [c0, c0, c1, c1])
                arm.quad([(xa, ya, -zz), (xb, ya, -zz), (xb, ya, zz), (xa, ya, zz)], [(0, 0)] * 4, [(250, 96, 44)] * 4)
                arm.quad([(xa, ya - 1.8, -zz), (xb, yb, -zz), (xb, yb, zz), (xa, ya - 1.8, zz)], [(0, 0)] * 4, [c1] * 4)
            prof = ((12.1, -.6), (10.6, -4.6), (9.2, -8.6), (8.1, -12.8), (7.5, -17.2))
            rows = []
            for k, (rr, h) in enumerate(prof):
                rows.append([n.add((math.cos(2 * math.pi * i / 20) * rr, h, math.sin(2 * math.pi * i / 20) * rr), (i / 20 * 6, k * .5),
                                   shade((255, 255, 255), .74 + .26 * max(0, math.sin(2 * math.pi * i / 20)))) for i in range(21)])
            n.grid(rows)
            js += [d.joint([d.dobj(ring), d.dobj(arm), d.dobj(b, self.tex(board, wrap=(CLAMP, CLAMP), color=4, alpha=3), VERTEX | XLU, pe=CUT)]),
                   d.joint([d.dobj(n, self.tex(net, color=4, alpha=3), VERTEX | XLU, pe=CUT)], pos=(s * RIM_X, RIM_Y, 0))]
        return d.joint(children=js)

    # ---- the goals: 1 the left's posts, 2 its nets, 3 and 4 the right's ----

    def goals(self):
        d, js = self.d, []
        net = d.image(P.netting(square=True, thick=.06), 'IA8')
        z0, z1, y0, y1 = N(-464), N(471), N(781), N(1717)
        for s in (-1, 1):
            posts, n = Mesh(), Mesh()
            x = s * N(4253)
            for z in (z0 + 1.3, z1 - 1.3): self.post(posts, x, y0, y1, z, 1.55)
            m = Mesh()
            for (a, b, k) in ((z0 + 1.3, z1 - 1.3, 1),):
                rows = []
                for zz in (a, b):
                    rows.append([posts.add((x + math.cos(2 * math.pi * i / 12) * 1.55, y1 - 1.55 + math.sin(2 * math.pi * i / 12) * 1.55, zz),
                                           (math.sin(2 * math.pi * i / 12) * -.49 + .5, .5), (255, 255, 255)) for i in range(12)])
                posts.grid(rows, True)
            xb = s * N(9402)
            for z, k in ((z0, .62), (z1, .95)):
                run = abs(xb - x) / 7.8
                n.patch([(x, y1, z), (xb, y1, z), (xb, y0, z), (x, y0, z)], [(0, 0), (run, 0), (run, 4), (0, 4)], 6, 1, lambda p: (255 * k,) * 3)
            js += [d.joint([d.dobj(posts, self.tex(self.t_metal, wrap=(CLAMP, CLAMP)))]),
                   d.joint([d.dobj(n, self.tex(net, color=4, alpha=3), VERTEX | XLU | NO_ZUPDATE)])]
        return d.joint(children=js)

    # ---- the board: 1 the body, 2 to 5 the clock's digits, 6 and 7 the left side's score, 8 and 9 the right's ----

    def board(self):
        d, sc = self.d, self.soccer
        col = (74, 54, 168) if sc else (206, 24, 28)
        face, box, pole = Mesh(), Mesh(), Mesh()
        X, y0, y1 = N(1252), N(1348), N(2937)
        zt, zl = (N(-5200),) * 2 if sc else (N(-4167), N(-4351))
        face.quad([(-X, y1, zt), (X, y1, zt), (X, y0, zl), (-X, y0, zl)], [(0, 0), (1, 0), (1, 1), (0, 1)], [(255, 255, 255)] * 4)
        if sc:
            top = low = [(X, zt), (X, N(-5551)), (-X, N(-5551)), (-X, zt)]
            for x in (-948, 948): self.post(pole, N(x), N(-498), y0 + 1, N(-5330), 4.2)
        else:
            top = [N(*p) for p in ((1252, -4167), (1593, -4462), (1593, -6769), (1298, -7043), (-1298, -7043), (-1593, -6769), (-1593, -4462), (-1252, -4167))]
            low = [N(*p) for p in ((1252, -4351), (1424, -4462), (1424, -6769), (1205, -6861), (-1205, -6861), (-1424, -6769), (-1424, -4462), (-1252, -4351))]
            self.post(pole, 0, y1 - 1, 420, N(-5600), 8.2, 16)
        for i in range(len(top) - 1):
            a, b, c, e = top[i], top[i + 1], low[i + 1], low[i]
            k = .82 if i in (0, len(top) - 2) else .55
            box.quad([(a[0], y1, a[1]), (b[0], y1, b[1]), (c[0], y0, c[1]), (e[0], y0, e[1])], [(0, 0), (1, 0), (1, 1), (0, 1)],
                     [shade(col, k)] * 2 + [shade(col, k * .55)] * 2)
        for ring, y, k in ((top, y1, .9), (low, y0, .30)):
            n = len(ring)
            for i in range(n // 2 - 1):
                box.quad([(ring[i][0], y, ring[i][1]), (ring[i + 1][0], y, ring[i + 1][1]), (ring[n - 2 - i][0], y, ring[n - 2 - i][1]), (ring[n - 1 - i][0], y, ring[n - 1 - i][1])],
                         [(.2, .2)] * 4, [shade(col, k)] * 4)
        body = d.joint([d.dobj(box, self.tex(self.t_pad)), d.dobj(pole, self.tex(self.t_metal, wrap=(CLAMP, CLAMP))),
                        d.dobj(face, self.tex(d.image(P.scoreboard(col), 'CMPR'), wrap=(CLAMP, CLAMP)))])
        lean = math.atan2(zt - zl, y1 - y0)
        led = d.image(P.digits(), 'I8')
        js = [body]
        for u, v, gold in ((17.2, 24.4, 1), (25.4, 24.4, 1), (38.6, 24.4, 1), (46.8, 24.4, 1),
                           (10.2, 51.8, 0), (18.6, 51.8, 0), (45.4, 51.8, 0), (53.8, 51.8, 0)):
            m = Mesh(); w, h = 4.55, 6.85
            m.quad([(-w, h, 0), (w, h, 0), (w, -h, 0), (-w, -h, 0)], [(0, 0), (1 / 16, 0), (1 / 16, .75), (0, .75)])
            y = y1 - v / 64 * (y1 - y0)
            js.append(d.joint([d.dobj(m, self.tex(led, wrap=(CLAMP, CLAMP), color=4), CONSTANT, diffuse=(255, 206, 40) if gold else (255, 255, 255))],
                              pos=((u / 64 * 2 - 1) * X, y, zl + (zt - zl) * (y - y0) / (y1 - y0) + .5), rot=(lean, 0, 0)))
        return d.joint(children=js)

    # ---- the barrel, its mouth down, around the middle ----

    def barrel(self):
        d, m = self.d, Mesh()
        prof = [(8.3, 12), (9.2, 8), (9.95, 3), (9.95, -3), (9.2, -8), (8.3, -12)]
        def c(a, k): return shade((255, 255, 255), (.46 + .54 * max(0, math.sin(a) * .85 + math.cos(a) * -.35)) * k)
        rows = []
        for r, h in prof:
            rows.append([m.add((math.cos(a) * r, h, math.sin(a) * r), (.5 - a / (2 * math.pi), .5 - h / 24), c(a, 1)) for a in [2 * math.pi * i / 20 for i in range(21)]])
        m.grid(rows)
        top, dark = Mesh(), Mesh()
        for y, mesh, col in ((11.2, top, (150, 88, 44)), (-10.5, dark, (10, 6, 6))):
            q = [mesh.add((math.cos(2 * math.pi * i / 20) * 8.4, y, math.sin(2 * math.pi * i / 20) * 8.4), (0, 0), col) for i in range(20)]
            mid = mesh.add((0, y, 0), (0, 0), col)
            mesh.r += [[mid, q[i], q[(i + 1) % 20]] for i in range(20)]
        return d.joint(children=[d.joint([d.dobj(m, self.tex(d.image(P.barrel(), 'CMPR'), wrap=(REPEAT, CLAMP))), d.dobj(top), d.dobj(dark)])])

    # ---- the ball: an item. Its picture turns with joint 1 ----

    def ball(self):
        d, m = self.d, Mesh()
        nu, nv = 24, 14
        rows = []
        for k in range(nv + 1):
            ph = math.pi * k / nv
            row = []
            for i in range(nu + 1):
                th = 2 * math.pi * i / nu
                n = (math.sin(ph) * math.cos(th), math.cos(ph), math.sin(ph) * math.sin(th))
                row.append(m.add(tuple(x * BALL_R for x in n), (i / nu, k / nv), nrm=n))
            rows.append(row)
        m.grid(rows)
        pic = d.image(P.soccer_ball() if self.soccer else P.basketball(), 'CMPR')
        mesh = d.dobj(m, self.tex(pic, wrap=(REPEAT, CLAMP)), DIFFUSE | SPECULAR, ambient=(190, 190, 200), specular=(110, 110, 116), shiny=24, lit=True)
        root = d.joint(children=[d.joint([mesh])])
        attr = Obj().u32(0xB1580000).f32(0, 0, 0, .055, 3, .5, 1, 1, -1, -1, 1, 0, 0, 1, 1, BALL_R, BALL_R, BALL_R, BALL_R, .5, 1, .4, 1, 1)
        attr.u32(0x421, 0x442, 0xDB, 540000, 0xDC, 540000, 0x12F, 540000)
        hurt = Obj().u32(1).p(Obj().u32(0).f32(0, 0, 0, 0, 0, 0, BALL_R * 1.15))
        states = Obj().u32(*[0] * 32)
        model = Obj().p(root).u32(2, 0).u8(0, 0, 0, 0)
        return Obj().p(attr).p(None).p(hurt).p(states).p(model).p(None)

    # ---- where things meet ----

    def lines(self):
        """The runs of solid edges, each with the solid part on its right, in Remix's units."""
        if self.soccer:
            r = [[(-9402, 781), (-3723, 781), (-3521, 659), (-3521, 3), (3521, 3), (3521, 659), (3723, 781), (9402, 781)],
                 [(9402, 1717), (4207, 1717), (4005, 1842), (4005, 2662), (2046, 3388), (397, 3388), (221, 3522), (221, 7798)]]
            r.append([(-x, y) for x, y in reversed(r[1])])
            return r
        out = [[(-3525, 4), (0, 4), (3525, 4), (3525, -365), (660, -365), (660, -8446)], [(-660, -8446), (-660, -365), (-3525, -365), (-3525, 4)],
               [(4328, -8446), (4328, 3380), (0, 3382), (-4328, 3380), (-4328, -8446)]]
        by = 1335.15
        for s in (-1, 1):
            rim = [(3452, -226), (3505, -165), (3558, -226), (3505, -288)]
            back = [(4246, -165), (4305, -134), (4328, -319), (4246, -288)]
            for p in (rim, back):
                p = [(s * x, y + by) for x, y in p]
                if s < 0: p.reverse()
                out.append(p + p[:1])
            p = [(4327, 961 + by), (4284, 726 + by), (4284, -626 + by), (4327, -961 + by)]
            p = [(s * x, y) for x, y in p]
            if s > 0: p.reverse()
            out.append(p)
        return out

    def collision(self):
        V, L, key = [], [], {}
        def vert(p):
            if p not in key: key[p] = len(V); V.append(p)
            return key[p]
        runs = []
        for run in self.lines():
            run = [N(*p) for p in run]
            ids = []
            for a, b in zip(run, run[1:]):
                dx, dy = b[0] - a[0], b[1] - a[1]
                kind = (0 if dx > 0 else 1) if abs(dx) * 1.2 > abs(dy) else (2 if dy < 0 else 3)
                ids.append(len(L)); L.append([a, b, kind, -1, -1])
            for i, j in zip(ids, ids[1:]): L[i][4], L[j][3] = j, i
            if run[0] == run[-1]: L[ids[0]][3], L[ids[-1]][4] = ids[-1], ids[0]
        if not self.soccer:                                               # the floor's outline closes at its left edge
            last = [i for i, l in enumerate(L) if l[2] == 2 and abs(l[1][0] + N(3525)) < 1e-6]
            first = [i for i, l in enumerate(L) if l[2] == 0 and abs(l[0][0] + N(3525)) < 1e-6 and l[0][1] > 0]
            wall = [i for i, l in enumerate(L) if l[2] == 3 and abs(l[1][0] + N(3525)) < 1e-6]
            for i in first:
                for j in wall + last: L[i][3], L[j][4] = j, i
        order = sorted(range(len(L)), key=lambda i: (L[i][2], i)); new = {o: n for n, o in enumerate(order)}
        new[-1] = -1
        lines, count = Obj(), [0] * 4
        for o in order:
            a, b, kind, p, n = L[o]
            count[kind] += 1
            low = 0
            if kind == 0 and not self.soccer and abs(abs(a[1]) - N(4)) < 1e-6: low = 0x200   # the platform's edges are ledges
            lines.u16(vert(a), vert(b), new[p], new[n], -1, -1, 1 << kind, low)
        verts = Obj(align=4)
        for p in V: verts.f32(*p)
        start = [sum(count[:k]) for k in range(4)]
        ranges = [x for k in range(4) for x in (start[k], count[k])] + [len(L), 0]
        xs, ys = [p[0] for p in V], [p[1] for p in V]
        joints = Obj().u16(*ranges).f32(min(xs) - 8, min(ys) - 8, max(xs) + 8, max(ys) + 8).u16(0, len(V))
        return Obj().p(verts).u32(len(V)).p(lines).u32(len(L)).u16(*ranges).p(joints).u32(1, 0)

    def save(self, path):
        d, sc = self.d, self.soccer
        y = N(5)
        cam = (178, 130, -80) if not sc else (178, 122, -50)      # the sides: past the hoops and goals, with room for a CRT's overscan
        points = [(0, (0, 26, 0), None), (149, (-cam[0], cam[1], 0), None), (150, (cam[0], cam[2], 0), None),
                  (151, (-200 if sc else -272, 200 if sc else 270, 0), None), (152, (200 if sc else 272, -157, 0), None),
                  (0, N(-3042, 5) + (0,), None), (1, N(3042, 5) + (0,), None), (2, N(-1615, 5) + (0,), None), (3, N(1615, 5) + (0,), None),
                  (4, (-30, 56, 0), None), (5, (30, 56, 0), None), (6, (-60, 56, 0), None), (7, (60, 56, 0), None)]
        points[0] = (148, (0, 26, 0), None)
        # where the game's items may fall, when the room has them on
        points += [(0x7F + i, (x, 48, 0), None) for i, x in enumerate((-96, -64, -32, 0, 32, 64, 96))]
        kids = [d.joint(pos=p) for _, p, _ in points]
        root = d.joint(children=kids)
        ids = Obj()
        for i, (kind, _, _) in enumerate(points): ids.u16(i + 1, kind)
        arena, people = self.arena()
        models = [arena, people, self.floor(), self.walls_soccer() if sc else self.walls_ball(), self.goals() if sc else self.hoops(), self.board()]
        if not sc: models.append(self.barrel())
        gobjs = Obj()
        for j in [root] + models: gobjs.p(j).u32(*[0] * 12)
        d.root('map_head', Obj().p(Obj().p(root).p(ids).u32(len(points))).u32(1).p(gobjs).u32(len(models) + 1).u32(*[0] * 8))
        d.root('coll_data', self.collision())
        song = Obj()
        for st in (0x1C, 0xEC):
            song.u32(st, 0x3A, -1, 0x3A, -1, 1).u16(100, *[1] * 37)
        g = Obj().f32(1).u16(192, 0).u32(0x1E0000, 0x53, 1000, -10).f32(.05, .15, 1, 1, 1).u32(60, 40, 100, 200)
        g.f32(14, 45, 72, 72).u32(0).f32(0, 90, 620, 30, -10, 0)
        g.u16(100, 160, 60, 40, 0, 30, 6, 20, 8, 3, 8, 7, 5, 13, 8, 9, 5, 11, 8, 20, 16, 10, 16, 10, 10, 18, 12, 7, 5, 6, 15, 6, 8, 7, 10, 40)
        g.p(song).u32(2).u32(*[0x0A0B1CFF] * 9, 0)
        d.root('grGroundParam', g)
        ball = self.ball()
        d.root('itemdata', Obj().p(Obj().u32(5001).p(ball)).u32(0))
        d.root('ball', ball)
        def light(flags, color, pos=None):
            return Obj().p(None).p(None).u32(flags).u32(color).p(Obj().p(None).f32(*pos).p(None) if pos else None).p(None).p(Obj().f32(16) if pos else None).p(None)
        a, b, c = light(0x40000, 0x9A9AA6FF), light(0xD0000, 0xFFFCF0FF, (.22, 1.0, .42)), light(0xD0000, 0x9098C0FF, (-.9, .35, .5))
        a.ptr[4] = b; b.ptr[4] = c
        d.root('map_plit', Obj().p(Obj().p(a).p(None)).u32(0, 0))
        d.root('ALDYakuAll', Obj().u32(0, 0))
        d.root('yakumono_param', Obj().u32(0, 0))
        d.root('quake_model_set', self.quake())
        return d.save(path)

    def quake(self):
        """The camera's shakes: a joint, and how it moves for each of the four: on and on, small, medium, large."""
        def shake(frames, size, turn, sideways):
            def track(kind, phase, k):
                b = bytearray([2 | (min(frames, 8) - 1) << 4])          # a run of straight lines, 8 to an opcode
                for f in range(frames):
                    if f and f % 8 == 0: b.append(2 | (min(frames - f, 8) - 1) << 4)
                    fade = 1 if turn else (1 - f / (frames - 1)) ** 2
                    b += struct.pack('<f', size * k * fade * math.sin(f * 2.4 + phase)) + b'\x01'
                return Obj(b, align=4), kind
            tracks, nxt = [track(6, 1.2, 1.0)] + ([track(5, 0, .8)] if sideways else []), None
            for data, kind in tracks:
                nxt = Obj().p(nxt).u32(len(data.data), 0).u8(kind, 0, 0, 0).p(data)
            return Obj().p(None).p(None).p(Obj().u32(0).f32(frames).p(nxt).u32(0)).p(None).u32(0)
        anims = Obj()
        for a in ((16, .35, True, False), (24, 1.1, False, False), (30, 2.4, False, True), (40, 4.6, False, True)): anims.p(shake(*a))
        return Obj().p(self.d.joint()).p(anims)


if __name__ == '__main__':
    out = sys.argv[1]
    for name, sc in (('GrSkb.dat', False), ('GrSoc.dat', True)):
        print(name, Court(sc).save(os.path.join(out, name)), 'bytes')
