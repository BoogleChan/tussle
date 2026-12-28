#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Lists what every attack of a Melee fighter hits with, frame by frame, from the player's own disc files: each hitbox's
damage, angle, growth, set and base knockback, element, size, and where it is as the fighter faces right.

    python tools/move_hits.py <folder with Pl??.dat, Pl??Nr.dat, Pl??AJ.dat, PlCo.dat> [Ca Ms ...] [--move AttackAirF]

A line is a stretch of frames with the same hitboxes; "reach" is the farthest a hitbox gets from the hips in it, and at
which frame. Frames count from 0, as the animation does. As a module: Fighter(folder, "Ca").windows("AttackAirF") and
.hits_at("AttackAirF", 14). The script's commands are the decomp's ftaction.c and lbcommand.c.
"""
import os, struct, sys
import math
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), 'melee_mockup'))
from hsd_archive import Archive

KINDS = "Mr Fx Ca Dk Kb Kp Lk Sk Ns Pe Pp Nn Pk Ss Ys Pr Mt Lg Ms Zd Cl Dr Fc Pc Gw Gn Fe Mh Ch Bo Gl Gk Sb".split()   # Ft_Kind
ELEMENT = "normal fire electric slash coin ice sleep 7 grounded cape inert 11 12 13".split()
WORDS = [5, 5, 1, 1, 1, 1, 1, 3, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 3, 1, 1, 1, 7, 4, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 3, 3, 2, 1, 4]

def mul(a, b): return [[sum(a[r][k] * b[k][c] for k in range(3)) + (a[r][3] if c == 3 else 0) for c in range(4)] for r in range(3)]
def srt(s, r, t):
    cx, cy, cz, sx, sy, sz = (*map(math.cos, r), *map(math.sin, r))
    return [[s[0]*cy*cz, s[1]*(sx*sy*cz - cx*sz), s[2]*(cx*sy*cz + sx*sz), t[0]], [s[0]*cy*sz, s[1]*(sx*sy*sz + cx*cz), s[2]*(cx*sy*sz - sx*cz), t[1]],
            [-s[0]*sy, s[1]*sx*cy, s[2]*cx*cy, t[2]]]
def at(m, v): return [m[r][0]*v[0] + m[r][1]*v[1] + m[r][2]*v[2] + m[r][3] for r in range(3)]

def value(keys, f):
    """A track at a frame, as sysdolphin's fobj.c reads it. keys: [frame, op, value, slope]."""
    pts, slope = [], 0.0   # (frame, value, slope in, slope out, op)
    for t, op, v, s in keys:
        if op == 5: 
            if pts: pts[-1][3] = s
            continue
        pts.append([t, v, s if op == 4 else 0.0, s if op == 4 else 0.0, op])
    if not pts: return 0.0
    if f <= pts[0][0]: return pts[0][1]
    for a, b in zip(pts, pts[1:]):
        if f < b[0]:
            d = b[0] - a[0]; u = f - a[0]
            if a[4] in (1, 6) or d <= 0: return a[1]
            if a[4] == 2: return a[1] + (b[1] - a[1]) * u / d
            x = u / d
            return a[1]*(2*x**3 - 3*x*x + 1) + b[1]*(3*x*x - 2*x**3) + (a[3]*(x**3 - 2*x*x + x) + b[2]*(x**3 - x*x)) * d
    return pts[-1][1]

class Fighter:
    def __init__(self, folder, code):
        self.code = code; read = lambda n: open(os.path.join(folder, n), 'rb').read()
        self.data = d = Archive(read('Pl%s.dat' % code)); self.root = list(d.roots.values())[0]; self.scale = d.f(d.u32(self.root) + 0x8C)
        c = Archive(read('Pl%sNr.dat' % code)); self.aj = read('Pl%sAJ.dat' % code); self.joints = []
        def walk(j, up):
            while j:
                me = len(self.joints); self.joints.append((up, c.v3(j + 20), c.v3(j + 32), c.v3(j + 44)))
                if not c.u32(j + 4) & 0x1000: walk(c.u32(j + 8), me)
                j = c.u32(j + 12)
        walk(next(v for k, v in c.roots.items() if k.endswith('_joint') and 'anim' not in k), -1)
        co = Archive(read('PlCo.dat')); top = list(co.roots.values())[0]; kind = KINDS.index(code)
        e = co.u32(co.u32(top + 0x14) + 4*kind); self.added = [co.d[co.u32(e) + 4*q] for q in range(co.u32(e + 4))] if e else []
        self.common = list(co.d[co.u32(co.u32(co.u32(top + 16) + 4*kind) + 4):][:54]); self.moves = {}; self.trees = {}
        table = d.u32(self.root + 0xC)
        for i in range(400):
            name = d.u32(table + 0x18*i)
            if table + 0x18*i in d.rel and name:
                n = bytes(d.d[name:name + 90]).split(b'\0')[0].decode('latin1')
                if n.endswith('_figatree') and '_ACTION_' in n: self.moves.setdefault(n.split('_ACTION_')[1][:-9], i)
        self.table = table
    def joint(self, part): return part - sum(q < part for q in self.added)
    def tree(self, i):
        if i not in self.trees:
            o, n = self.data.u32(self.table + 0x18*i + 4), self.data.u32(self.table + 0x18*i + 8); q = Archive(self.aj[o:o + n]); r = list(q.roots.values())[0]
            node, track, out = q.u32(r + 12), q.u32(r + 16), []
            while q.d[node] < 128:
                out.append([])
                for _ in range(q.d[node]):
                    size, start = struct.unpack_from('>Hh', q.d, track); out[-1].append((q.d[track + 4], q.fobj(q.u32(track + 8), size, q.d[track + 5], q.d[track + 6], start))); track += 12
                node += 1
            self.trees[i] = (q.f(r + 8), out)
        return self.trees[i]
    def pose(self, i, f, stay=True):   # every joint's matrix; stay: without the way the fighter goes
        tr = self.tree(i)[1]; m = []; root = srt([self.scale]*3, [0, math.pi/2, 0], [0, 0, 0])
        for k, (up, r, s, t) in enumerate(self.joints):
            r, s, t = list(r), list(s), list(t)
            for ty, keys in (tr[k] if k < len(tr) else []):
                v = value(keys, f)
                if 1 <= ty <= 3: r[ty - 1] = v
                elif 5 <= ty <= 7: t[ty - 5] = v
                elif 8 <= ty <= 10: s[ty - 8] = v
            m.append(mul(m[up] if up >= 0 else root, srt(s, r, t)))
        return m
    def script(self, i):
        """[(frame, {id: hitbox})]: from which frame on which hitboxes there are; then the action's end."""
        d = self.data; pc = d.u32(self.table + 0x18*i + 12); t = 0; now, out, stack = {}, [], []; end = self.tree(i)[0]; self.models = []   # (frame, model, variant): the parts it shows, -1 none
        def note():
            c = {k: dict(v) for k, v in now.items()}
            if out and out[-1][0] == t: out[-1] = (t, c)
            else: out.append((t, c))
        for _ in range(3000):
            if not pc or t > end: break
            w = d.u32(pc); op, v = w >> 26, w & 0x3FFFFFF
            if op == 0: break
            if op == 1: t += v; pc += 4
            elif op == 2: t = max(t, v); pc += 4
            elif op == 3: stack += [pc + 4, v]; pc += 4
            elif op == 4:
                stack[-1] -= 1
                if stack[-1] > 0: pc = stack[-2]
                else: del stack[-2:]; pc += 4
            elif op == 5: stack.append(pc + 8); pc = d.u32(pc + 4)
            elif op == 6: pc = stack.pop()
            elif op == 7: pc = d.u32(pc + 4)
            elif op == 8: break
            elif op == 9: pc += 4
            else:
                n = WORDS[op - 10]; e = [d.u32(pc + 4*k) for k in range(n)]; k = w >> 23 & 7; sg = lambda x: x - 65536 if x > 32767 else x
                if op == 11 and not e[3] >> 3 & 1:
                    p = w >> 11 & 255
                    now[k] = dict(group=w >> 20 & 7, part=self.common[p] if w >> 10 & 1 else p, dmg=w & 1023, r=(e[1] >> 16)/256, off=[sg(e[1] & 65535)/256, sg(e[2] >> 16)/256, sg(e[2] & 65535)/256],
                                  angle=e[3] >> 23, growth=e[3] >> 14 & 511, fixed=e[3] >> 5 & 511, base=e[4] >> 23, element=e[4] >> 18 & 31, shield=(e[4] >> 10 & 255) - (256 if e[4] >> 17 & 1 else 0), severity=e[4] >> 7 & 7, sound=e[4] >> 2 & 31); note()
                elif op == 12 and k in now: now[k]['dmg'] = w & 0x7FFFFF; note()
                elif op == 13 and k in now: now[k]['r'] = (w & 0x7FFFFF)/256; note()
                elif op == 15: now.pop(v, None); note()
                elif op == 16: now.clear(); note()
                elif op == 31: self.models.append((t, w >> 19 & 127, (w & 0x7FFFF) - (w >> 18 & 1) * 0x80000))
                pc += 4*n
        return out + [(end, {})]
    def windows(self, move):
        i = self.moves[move] if isinstance(move, str) else move; s = self.script(i)
        return [(a, b, h) for (a, h), (b, _) in zip(s, s[1:]) if h and b > a]
    def hits_at(self, move, f, hits=None):   # each hitbox with x, y, z as the fighter faces right, from where it stands
        i = self.moves[move] if isinstance(move, str) else move; m = self.pose(i, f)
        if hits is None: hits = next((h for a, b, h in self.windows(i) if a <= f < b), {})
        out = []; goes = self.data.u32(self.table + 0x18*i + 16) >> 31
        for k, h in sorted(hits.items()):
            j = self.joint(h['part'])
            if j < len(m):
                p = at(m[j], h['off'])
                if h['part'] == 0 and goes: p = [p[r] + m[self.joint(self.common[1])][r][3] - m[0][r][3] for r in range(3)]   # the game takes the way it goes out of the pose and moves the fighter by it
                out.append(dict(h, id=k, at=p))
        return out
    def reach(self, move, a, b, h):   # the farthest edge of a hitbox from the hips, over the frames
        i = self.moves[move] if isinstance(move, str) else move; best = (-1, a)
        for f in range(int(a), int(min(b, a + 30))):
            m = self.pose(i, f); hip = [r[3] for r in m[self.joint(self.common[4])]] if self.common[4] < 255 else [0, 6, 0]
            for q in self.hits_at(i, f, h): best = max(best, (round(math.hypot(q['at'][0] - hip[0], q['at'][1] - hip[1]) + q['r'], 1), f))
        return best

def main():
    a = sys.argv[1:]; only = a.pop(a.index('--move') + 1) if '--move' in a else None; a = [x for x in a if x != '--move']
    if not a: return print(__doc__)
    for code in a[1:] or [k for k in KINDS[:27] if k != 'Nn']:
        f = Fighter(a[0], code); print('==', code)
        for n, i in f.moves.items():
            if (only and only != n) or (not only and not n.startswith(('Attack', 'Special'))): continue
            for s, e, h in f.windows(i):
                r = f.reach(i, s, e, h); kinds = {}
                for k, q in h.items(): kinds.setdefault((q['dmg'], q['angle'], q['growth'], q['fixed'], q['base'], q['element']), []).append(q['r'])
                print('%-16s %3d  %3d-%-3d reach %5.1f at %-3d %s' % (n, i, s, e - 1, r[0], r[1], '; '.join('%d%% %d g%d%s b%d %s r%s' % (*k[:3], ' set%d' % k[3] if k[3] else '', k[4], ELEMENT[k[5]] if k[5] < 14 else k[5], '/'.join('%.1f' % x for x in v)) for k, v in kinds.items())))

if __name__ == '__main__': main()
