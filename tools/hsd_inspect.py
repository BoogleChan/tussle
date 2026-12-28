#!/usr/bin/env python3
"""Looks inside a HAL sysdolphin archive (.dat/.usd: Melee's models, menus, stages), without the game.

    python tools/hsd_inspect.py roots   <archive>                    the public symbols (models: X_joint, ...)
    python tools/hsd_inspect.py tree    <archive> <model>            the model's joints, by the game's index (the one
                                                                     lb_8001204C and HSD_JObjLoadJoint order use):
                                                                     flags, translation, rotation, scale, bounds of
                                                                     its shapes in the model's space, and pictures
    python tools/hsd_inspect.py dump    <archive> <model> <joint> <out.png> [--anim]
                                                                     the joint's pictures side by side (--anim: the
                                                                     texture animation's table, else the materials')
    python tools/hsd_inspect.py sheet   <archive> <out.png> [max size]
                                                                     every picture in the archive, each once, on one
                                                                     sheet, numbered, with a list printed (its
                                                                     ImageDesc's offset, size, format): to find an
                                                                     element by eye (found from the archive's
                                                                     pointers: any ImageDesc another struct points
                                                                     at, models or tables alike)

<model> is a symbol without its suffix: MenMainCursorRl_Top for MenMainCursorRl_Top_joint. A model held in a data
table instead (a StaticModelDesc: joint, animjoint, matanim_joint, shapeanim_joint) is SYMBOL+offset, for example
MnSelectStageDataTable+0x40 for the stage select's stage name model (the table's struct in the decomp gives offsets). The archive comes from
the player's own disc (never commit what this writes). Picture formats: I4, I8, IA4, IA8, RGB565, RGB5A3, RGBA8,
and CI4/CI8 with their palette. Bounds take each joint's scale and translation but not its rotation (noted when a
joint has one). Needs Pillow for dump. Layouts follow the decomp's sysdolphin/baselib headers.
"""
import struct
import sys


class Archive:
    def __init__(self, path):
        f = open(path, 'rb').read()
        be = lambda o: struct.unpack('>I', f[o:o + 4])[0]
        dsize, nrel, nroot, nref = be(4), be(8), be(12), be(16)
        self.d = f[0x20:0x20 + dsize]
        o = 0x20 + dsize + nrel * 4
        self.relocs = set(be(0x20 + dsize + k * 4) for k in range(nrel))   # where the data holds a pointer
        st = o + (nroot + nref) * 8
        self.roots = {}
        for i in range(nroot):
            off, n = be(o + i * 8), be(o + i * 8 + 4)
            self.roots[f[st + n:f.index(b'\0', st + n)].decode()] = off

    def u32(self, o): return struct.unpack('>I', self.d[o:o + 4])[0]
    def u16(self, o): return struct.unpack('>H', self.d[o:o + 2])[0]
    def f32(self, o): return struct.unpack('>f', self.d[o:o + 4])[0]

    # JObjDesc: 0 name, 4 flags, 8 child, C next, 10 dobj, 14 rot[3], 20 scale[3], 2C trans[3]
    def model(self, model):
        """(joint, matanim_joint) addresses of a model: X for X_joint / X_matanim_joint, or SYMBOL+offset for a
        StaticModelDesc inside a table."""
        if '+' in model:
            sym, off = model.split('+', 1)
            at = self.roots[sym] + int(off, 0)
            return self.u32(at), self.u32(at + 8)
        return self.roots[model + '_joint'], self.roots.get(model + '_matanim_joint', 0)

    def joints(self, model):
        out = []

        def walk(j, parent, depth):
            if not j:
                return
            me = len(out)
            out.append({'addr': j, 'index': me, 'parent': parent, 'depth': depth, 'flags': self.u32(j + 4),
                        'rot': [self.f32(j + 0x14 + 4 * k) for k in range(3)],
                        'scale': [self.f32(j + 0x20 + 4 * k) for k in range(3)],
                        'trans': [self.f32(j + 0x2C + 4 * k) for k in range(3)]})
            walk(self.u32(j + 8), me, depth + 1)
            walk(self.u32(j + 0xC), parent, depth)
        walk(self.model(model)[0], -1, 0)
        return out

    def dobjs(self, joint):
        # JOBJ_INSTANCE (0x1000) and particle/spline joints keep something else in +0x10.
        if joint['flags'] & 0x4020 or joint['flags'] & 0x1000:
            return []
        out, dobj = [], self.u32(joint['addr'] + 0x10)
        while dobj:
            out.append(dobj)
            dobj = self.u32(dobj + 4)
        return out

    # DObjDesc: 4 next, 8 mobj, C pobj. MObjDesc: 8 tobj. TObjDesc: 4 next, 0x1C scale[3], 0x4C imagedesc, 0x50 tlut.
    def pictures(self, joint):
        out = []
        for dobj in self.dobjs(joint):
            m = self.u32(dobj + 8)
            t = self.u32(m + 8) if m else 0
            while t:
                im = self.u32(t + 0x4C)
                if im:
                    out.append(self.image(im, self.u32(t + 0x50)))
                t = self.u32(t + 4)
        return out

    def anim_pictures(self, model, index):
        """The texture animation's table of joint <index> (MatAnimJoint: 0 child, 4 next, 8 matanim; MatAnim: 0 next,
        8 texanim; TexAnim: 0 next, C imagetbl, 10 tluttbl, 14 n images, 16 n tluts)."""
        out, count = [], [0]

        def walk(j):
            if not j:
                return
            me = count[0]
            count[0] += 1
            ma = self.u32(j + 8)
            while ma:
                ta = self.u32(ma + 8)
                while ta:
                    if me == index:
                        tbl, n = self.u32(ta + 0xC), self.u16(ta + 0x14)
                        tl, nt = self.u32(ta + 0x10), self.u16(ta + 0x16)
                        for k in range(n):
                            tlut = self.u32(tl + 4 * min(k, nt - 1)) if nt else 0
                            out.append(self.image(self.u32(tbl + 4 * k), tlut))
                    ta = self.u32(ta)
                ma = self.u32(ma)
            walk(self.u32(j))
            walk(self.u32(j + 4))
        walk(self.model(model)[1])
        return out

    # ImageDesc: 0 data, 4 width, 6 height, 8 format. TlutDesc: 0 data, 4 format, 8 lutnum?, C count.
    def image(self, im, tlut=0):
        return {'data': self.u32(im), 'w': self.u16(im + 4), 'h': self.u16(im + 6), 'fmt': self.u32(im + 8),
                'tlut': tlut}

    def bounds(self, joints, joint):
        """The shapes' positions (attribute 9) in the model's space: x0, x1, y0, y1, or None."""
        sx = sy = 1.0
        tx = ty = 0.0
        chain, j = [], joint
        while j is not None:
            chain.append(j)
            j = joints[j['parent']] if j['parent'] >= 0 else None
        for j in reversed(chain):
            tx, ty = tx + sx * j['trans'][0], ty + sy * j['trans'][1]
            sx, sy = sx * j['scale'][0], sy * j['scale'][1]
        xs, ys = [], []
        for dobj in self.dobjs(joint):
            p = self.u32(dobj + 0xC)
            while p:
                for x, y in self.pobj_points(p):
                    xs.append(tx + sx * x)
                    ys.append(ty + sy * y)
                p = self.u32(p + 4)
        return (min(xs), max(xs), min(ys), max(ys)) if xs else None

    # PObjDesc: 4 next, 8 vtxdesc list, E display list's 32-byte blocks, 10 display list.
    # VtxDesc (0x18): 0 attr, 4 type (0 none, 1 direct, 2 index8, 3 index16), 8 cnt, C comp type, 10 frac, 12 stride,
    # 14 base.
    def pobj_points(self, p):
        attrs, v = [], self.u32(p + 8)
        while self.u32(v) != 0xFF:
            attrs.append((self.u32(v), self.u32(v + 4), self.u32(v + 8), self.u32(v + 12), self.d[v + 16],
                          self.u16(v + 18), self.u32(v + 20)))
            v += 0x18
        q, end, pts = self.u32(p + 0x10), self.u32(p + 0x10) + self.u16(p + 0xE) * 32, []
        sizes = {0: 1, 1: 1, 2: 2, 3: 2, 4: 4}
        while q < end and self.d[q] != 0:
            count = self.u16(q + 1)
            q += 3
            for _ in range(count):
                for attr, typ, cnt, ctype, frac, stride, base in attrs:
                    if typ == 2:
                        idx = self.d[q]
                        q += 1
                    elif typ == 3:
                        idx = self.u16(q)
                        q += 2
                    else:
                        idx = None   # direct data: not used by Melee's menu models
                    if attr == 9 and idx is not None:
                        a = base + idx * stride
                        n = 3 if cnt == 1 else 2
                        vals = []
                        for k in range(n):
                            if ctype == 4:
                                vals.append(self.f32(a + 4 * k))
                            else:
                                sz = sizes[ctype]
                                raw = self.d[a + sz * k:a + sz * k + sz]
                                signed = ctype in (1, 3)
                                vals.append(int.from_bytes(raw, 'big', signed=signed) / (1 << frac))
                        pts.append((vals[0], vals[1]))
        return pts

    def decode(self, img):
        """RGBA rows of a picture."""
        d, w, h, fmt = self.d, img['w'], img['h'], img['fmt']
        bw, bh, bits = {0: (8, 8, 4), 1: (8, 4, 8), 2: (8, 4, 8), 3: (4, 4, 16), 4: (4, 4, 16), 5: (4, 4, 16),
                        6: (4, 4, 32), 8: (8, 8, 4), 9: (8, 4, 8)}[fmt]
        pal = []
        if fmt in (8, 9) and img['tlut']:
            t = img['tlut']
            pdata, pfmt, pn = self.u32(t), self.u32(t + 4), self.u16(t + 0xC)
            for k in range(pn):
                pal.append(self.c16(self.u16(pdata + 2 * k), {0: 'IA8', 1: 'RGB565', 2: 'RGB5A3'}.get(pfmt, 'RGB5A3')))
        px = [[(0, 0, 0, 0)] * w for _ in range(h)]
        o = img['data']
        for ty in range(0, h, bh):
            for tx in range(0, w, bw):
                if fmt == 6:   # RGBA8: AR block then GB block
                    ar, gb = d[o:o + 32], d[o + 32:o + 64]
                    for i in range(16):
                        y, x = ty + i // 4, tx + i % 4
                        if y < h and x < w:
                            px[y][x] = (ar[2 * i + 1], gb[2 * i], gb[2 * i + 1], ar[2 * i])
                    o += 64
                    continue
                for y in range(bh):
                    for x in range(bw):
                        if bits == 4:
                            b = d[o + (y * bw + x) // 2]
                            v = b >> 4 if x % 2 == 0 else b & 15
                        elif bits == 8:
                            v = d[o + y * bw + x]
                        else:
                            v = struct.unpack('>H', d[o + 2 * (y * bw + x):o + 2 * (y * bw + x) + 2])[0]
                        if fmt == 0:
                            c = (v * 17,) * 3 + (255,)
                        elif fmt == 1:
                            c = (v,) * 3 + (255,)
                        elif fmt == 2:
                            c = ((v & 15) * 17,) * 3 + ((v >> 4) * 17,)
                        elif fmt == 3:
                            c = (v & 255,) * 3 + (v >> 8,)
                        elif fmt in (8, 9):
                            c = pal[v] if v < len(pal) else (255, 0, 255, 255)
                        else:
                            c = self.c16(v, 'RGB565' if fmt == 4 else 'RGB5A3')
                        if ty + y < h and tx + x < w:
                            px[ty + y][tx + x] = c
                o += bw * bh * bits // 8
        return px

    @staticmethod
    def c16(v, kind):
        if kind == 'IA8':
            return (v & 255,) * 3 + (v >> 8,)
        if kind == 'RGB565':
            return ((v >> 11) * 255 // 31, (v >> 5 & 63) * 255 // 63, (v & 31) * 255 // 31, 255)
        if v & 0x8000:
            return ((v >> 10 & 31) * 255 // 31, (v >> 5 & 31) * 255 // 31, (v & 31) * 255 // 31, 255)
        return ((v >> 8 & 15) * 17, (v >> 4 & 15) * 17, (v & 15) * 17, (v >> 12) * 255 // 7)


FORMATS = {0: 'I4', 1: 'I8', 2: 'IA4', 3: 'IA8', 4: 'RGB565', 5: 'RGB5A3', 6: 'RGBA8', 8: 'CI4', 9: 'CI8'}


def main(argv):
    if len(argv) < 3:
        print(__doc__)
        return 1
    cmd, a = argv[1], Archive(argv[2])
    if cmd == 'roots':
        for name in sorted(a.roots):
            print(name)
    elif cmd == 'tree':
        model = argv[3]
        joints = a.joints(model)
        for j in joints:
            b = a.bounds(joints, j)
            pics = a.pictures(j)
            anim = a.anim_pictures(model, j['index'])
            line = '%s%d flags %08X t(%.2f %.2f %.2f) s(%.2f %.2f)' % (
                '  ' * j['depth'], j['index'], j['flags'], *j['trans'], j['scale'][0], j['scale'][1])
            if any(abs(r) > 1e-4 for r in j['rot']):
                line += ' rot(%.2f %.2f %.2f)' % tuple(j['rot'])
            if b:
                line += ' bounds x %.2f..%.2f y %.2f..%.2f' % b
            for p in pics:
                line += ' pic %dx%d %s' % (p['w'], p['h'], FORMATS.get(p['fmt'], p['fmt']))
            if anim:
                line += ' texanim %d (%dx%d %s)' % (len(anim), anim[0]['w'], anim[0]['h'],
                                                    FORMATS.get(anim[0]['fmt'], anim[0]['fmt']))
            print(line)
    elif cmd == 'dump':
        from PIL import Image
        model, index, out = argv[3], int(argv[4]), argv[5]
        joints = a.joints(model)
        pics = a.anim_pictures(model, index) if '--anim' in argv else a.pictures(joints[index])
        if not pics:
            print('no pictures')
            return 1
        rows = [a.decode(p) for p in pics]
        w = sum(len(r[0]) + 2 for r in rows)
        h = max(len(r) for r in rows)
        sheet = Image.new('RGBA', (w, h), (40, 40, 40, 255))
        x0 = 0
        for r in rows:
            for y, row in enumerate(r):
                for x, c in enumerate(row):
                    sheet.putpixel((x0 + x, y), c)
            x0 += len(r[0]) + 2
        sheet.save(out)
        print('wrote', out, len(pics), 'pictures')
    elif cmd == 'sheet':
        from PIL import Image, ImageDraw
        out = argv[3]
        biggest = int(argv[4]) if len(argv) > 4 else 256
        seen, items = set(), []
        targets = sorted(set(a.u32(r) for r in a.relocs if r + 4 <= len(a.d)))
        tluts = {}
        for r in a.relocs:   # a TObj: imagedesc at 0x4C, tlut at 0x50
            if r + 8 <= len(a.d) and r - 0x4C >= 0 and (r + 4) in a.relocs:
                tluts[a.u32(r)] = a.u32(r + 4)
        for t in targets:
            if t not in a.relocs or t + 0x18 > len(a.d):
                continue   # an ImageDesc starts with its data pointer
            w, h, fmt = a.u16(t + 4), a.u16(t + 6), a.u32(t + 8)
            data = a.u32(t)
            if not (0 < w <= 1024 and 0 < h <= 1024) or fmt not in FORMATS or data in seen:
                continue
            if w > biggest or h > biggest or data + w * h // 2 > len(a.d):
                continue
            seen.add(data)
            p = a.image(t, tluts.get(t, 0))
            items.append(('desc 0x%X %dx%d %s' % (t, w, h, FORMATS[fmt]), p))
        cols, cell = 8, biggest + 4
        rows = (len(items) + cols - 1) // cols
        sheet = Image.new('RGBA', (cols * cell, rows * (cell + 12)), (40, 40, 40, 255))
        draw = ImageDraw.Draw(sheet)
        for n, (label, p) in enumerate(items):
            x0, y0 = (n % cols) * cell, (n // cols) * (cell + 12)
            try:
                px = a.decode(p)
            except Exception:
                continue
            for y, row in enumerate(px):
                for x, c in enumerate(row):
                    sheet.putpixel((x0 + x, y0 + 12 + y), c)
            draw.text((x0, y0), str(n), fill=(255, 255, 0, 255))
            print(n, label)
        sheet.save(out)
        print('wrote', out, len(items), 'pictures')
    else:
        print(__doc__)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
