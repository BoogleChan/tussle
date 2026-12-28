#!/usr/bin/env python3
"""Writes HSD archives (.dat) from scratch: the structs, meshes and pictures of a stage or a model of our own.

General: nothing here knows about a game mode. court_builder/courts.py uses it for Smashketball's and Soccer's courts.
tools/hsd_inspect.py reads what this writes.

    d = Dat()
    tex = d.texture(rgba_array, 'CMPR')                          # with its mipmaps
    mesh = Mesh(); mesh.quad(a, b, c, e, uvs, colors)
    j = d.joint(dobjs=[d.dobj(mesh, tex, flags)], children=[...])
    d.root('scene', j); d.save('x.dat')
"""
import struct

import numpy as np

# render modes (sysdolphin/baselib/mobj.h)
CONSTANT, VERTEX, DIFFUSE, SPECULAR, TEX0 = 1, 2, 4, 8, 16
SHADOW, NO_ZUPDATE, XLU = 1 << 26, 1 << 29, 1 << 30
# joints (jobj.h)
J_LIGHTING, J_OPA, J_XLU, J_TEXEDGE = 1 << 7, 1 << 18, 1 << 19, 1 << 20
CLAMP, REPEAT, MIRROR = 0, 1, 2
FMT = {'I4': 0, 'I8': 1, 'IA8': 3, 'RGB565': 4, 'RGB5A3': 5, 'RGBA8': 6, 'CMPR': 14}


class Obj:
    """Some bytes and the pointers in them: ptr[offset] = another Obj, or (Obj, offset in it)."""
    def __init__(self, data=b'', align=4):
        self.data, self.ptr, self.align, self.at = bytearray(data), {}, align, None

    def u32(self, *v): self.data += struct.pack('>%dI' % len(v), *[x & 0xffffffff for x in v]); return self
    def u16(self, *v): self.data += struct.pack('>%dH' % len(v), *[x & 0xffff for x in v]); return self
    def u8(self, *v): self.data += bytes(v); return self
    def f32(self, *v): self.data += struct.pack('>%df' % len(v), *v); return self

    def p(self, to):
        if to is not None:
            self.ptr[len(self.data)] = to
        return self.u32(0)


def _tiles(a, tw, th):
    """h x w x c -> tiles in GX order: n x th x tw x c."""
    h, w = a.shape[:2]
    H, W = -(-h // th) * th, -(-w // tw) * tw
    a = np.pad(a, ((0, H - h), (0, W - w)) + ((0, 0),) * (a.ndim - 2), 'edge')
    return a.reshape(H // th, th, W // tw, tw, -1).swapaxes(1, 2).reshape(-1, th, tw, a.shape[2])


def _565(c):
    c = np.clip(np.rint(c), 0, 255).astype(int)
    return (c[..., 0] >> 3) << 11 | (c[..., 1] >> 2) << 5 | c[..., 2] >> 3


def _from565(v):
    r, g, b = v >> 11, v >> 5 & 63, v & 31
    return np.stack([r << 3 | r >> 2, g << 2 | g >> 4, b << 3 | b >> 2], -1).astype(float)


def _cmpr(a):
    t = _tiles(a, 8, 8)                                                   # 8x8, each four 4x4
    b = t.reshape(-1, 2, 4, 2, 4, 4).swapaxes(2, 3).reshape(-1, 16, 4).astype(float)
    rgb, solid = b[..., :3], b[..., 3] >= 128
    w = solid[..., None].astype(float)
    n = np.maximum(w.sum(1), 1)
    mean = (rgb * w).sum(1) / n
    d = (rgb - mean[:, None]) * w
    cov = np.einsum('nki,nkj->nij', d, d)
    axis = np.ones((len(b), 3))
    for _ in range(8):
        axis = np.einsum('nij,nj->ni', cov, axis) + 1e-6
        axis /= np.linalg.norm(axis, axis=1, keepdims=True)
    s = np.einsum('nki,ni->nk', rgb - mean[:, None], axis)
    lo = np.where(solid, s, 1e9).min(1); hi = np.where(solid, s, -1e9).max(1)
    empty = ~solid.any(1); lo[empty] = hi[empty] = 0
    inset = (hi - lo) / 32
    c0, c1 = _565(mean + axis * (hi - inset)[:, None]), _565(mean + axis * (lo + inset)[:, None])
    cut = ~solid.all(1)
    big, small = np.maximum(c0, c1), np.minimum(c0, c1)
    same = (big == small) & ~cut                                          # four colours need the first to be larger
    small = np.where(same & (big > 0), big - 1, small); big = np.where(same & (big == 0), 1, big)
    c0, c1 = np.where(cut, small, big), np.where(cut, big, small)
    p0, p1 = _from565(c0), _from565(c1)
    four = np.stack([p0, p1, (2 * p0 + p1) / 3, (p0 + 2 * p1) / 3], 1)
    three = np.stack([p0, p1, (p0 + p1) / 2, np.full_like(p0, 1e6)], 1)
    pal = np.where(cut[:, None, None], three, four)
    ix = ((rgb[:, :, None] - pal[:, None]) ** 2).sum(-1).argmin(-1)
    ix[~solid] = 3
    bits = (ix.astype(np.uint64) << (np.arange(30, -2, -2, dtype=np.uint64))).sum(1)
    out = np.zeros(len(b), [('a', '>u2'), ('b', '>u2'), ('i', '>u4')])
    out['a'], out['b'], out['i'] = c0, c1, bits
    return out.tobytes()


def encode(a, fmt):
    a = np.asarray(a)
    if fmt == 'CMPR':
        return _cmpr(a)
    if fmt == 'I8':
        return _tiles(a[..., :1], 8, 4).astype(np.uint8).tobytes()
    if fmt == 'I4':
        t = (_tiles(a[..., :1], 8, 8).reshape(-1, 2).astype(int) + 8) // 17
        return (t[:, 0] << 4 | t[:, 1]).astype(np.uint8).tobytes()
    if fmt == 'IA8':
        t = _tiles(a[..., [3, 0]], 4, 4)
        return t.astype(np.uint8).tobytes()
    if fmt == 'RGB565':
        return _565(_tiles(a[..., :3], 4, 4)).astype('>u2').tobytes()
    if fmt == 'RGB5A3':
        t = _tiles(a, 4, 4).astype(int)
        full = 0x8000 | (t[..., 0] >> 3) << 10 | (t[..., 1] >> 3) << 5 | t[..., 2] >> 3
        part = (t[..., 3] >> 5) << 12 | (t[..., 0] >> 4) << 8 | (t[..., 1] >> 4) << 4 | t[..., 2] >> 4
        return np.where(t[..., 3] >= 0xe0, full, part).astype('>u2').tobytes()
    raise ValueError(fmt)


def _half(a):
    h, w = a.shape[:2]
    a = a.astype(float)
    k = a[..., 3:] / 255 + 1e-3
    p = np.concatenate([a[..., :3] * k, a[..., 3:], k], -1)
    if h > 1: p = (p[0::2] + p[1::2]) / 2
    if w > 1: p = (p[:, 0::2] + p[:, 1::2]) / 2
    return np.concatenate([p[..., :3] / p[..., 4:], p[..., 3:4]], -1)


class Mesh:
    """Triangles and quads with a texture place, a colour and a normal for every corner."""
    def __init__(self):
        self.v, self.t, self.c, self.n, self.q, self.r = [], [], [], [], [], []

    def add(self, pos, uv=(0, 0), col=(255, 255, 255, 255), nrm=(0, 0, 1)):
        self.v.append(pos); self.t.append(uv); self.n.append(nrm)
        self.c.append(tuple(int(max(0, min(255, round(x)))) for x in (tuple(col) + (255,))[:4]))
        return len(self.v) - 1

    def quad(self, p, uv, col=None, nrm=None):
        """p: four corners in turn. Seen from the side where they go clockwise."""
        col = col or [(255, 255, 255)] * 4
        nrm = nrm or [(0, 0, 1)] * 4
        self.q.append([self.add(p[i], uv[i], col[i], nrm[i]) for i in range(4)])

    def patch(self, p, uv, nu, nv, shade, normal=None):
        """A quad cut into nu x nv, each corner's colour from shade(position)."""
        P, U = [np.array(x, float) for x in p], [np.array(x, float) for x in uv]
        def at(c, s, t): return (c[0] * (1 - s) + c[1] * s) * (1 - t) + (c[3] * (1 - s) + c[2] * s) * t
        g = [[self.add(tuple(at(P, i / nu, k / nv)), tuple(at(U, i / nu, k / nv)), shade(at(P, i / nu, k / nv)),
                       normal or (0, 0, 1)) for i in range(nu + 1)] for k in range(nv + 1)]
        for k in range(nv):
            for i in range(nu):
                self.q.append([g[k][i], g[k][i + 1], g[k + 1][i + 1], g[k + 1][i]])

    def grid(self, rows, wrap=False):
        """rows of corner numbers: a sheet between them."""
        for a, b in zip(rows, rows[1:]):
            for i in range(len(a) - (0 if wrap else 1)):
                k = (i + 1) % len(a)
                self.q.append([a[i], a[k], b[k], b[i]])


class Dat:
    def __init__(self):
        self.roots, self.pics = [], {}

    def root(self, name, obj): self.roots.append((name, obj))

    def image(self, a, fmt, mips=True):
        a = np.asarray(a)
        if a.shape[2] == 3:
            a = np.concatenate([a, np.full(a.shape[:2] + (1,), 255, a.dtype)], -1)
        key = (a.tobytes(), a.shape, fmt, mips)
        if key in self.pics:
            return self.pics[key]
        h, w = a.shape[:2]
        body, n = encode(a, fmt), 0
        m = a
        while mips and min(m.shape[:2]) > 8:
            m = _half(m); n += 1
            body += encode(np.rint(m), fmt)
        self.pics[key] = o = Obj().p(Obj(body, 32)).u16(w, h).u32(FMT[fmt], 1 if n else 0).f32(0, n)
        o.levels = n
        return o

    def tobj(self, image, wrap=(REPEAT, REPEAT), color=4, alpha=0, trans=(0, 0), bias=0.0, unit=0):
        """color, alpha: 4 modulate, 5/4 replace (tobj.h TEX_COLORMAP_*, TEX_ALPHAMAP_*)."""
        o = Obj().p(None).p(None).u32(unit, 4 + unit).f32(0, 0, 0, 1, 1, 1, trans[0], trans[1], 0).u32(*wrap).u8(1, 1, 0, 0)
        o.u32(0x10 | color << 16 | alpha << 20).f32(1).u32(1).p(image).p(None)
        o.p(Obj().u32(5 if image.levels else 1).f32(bias).u8(0, 0, 0, 0).u32(0)).p(None)
        return o

    def dobj(self, mesh, tobj=None, mode=VERTEX, diffuse=(255, 255, 255), ambient=(127, 127, 127), alpha=1.0, shiny=50.0,
             specular=(255, 255, 255), pe=None, lit=False):
        """One material and its mesh. lit: normals in place of corner colours."""
        mat = Obj().u8(*ambient, 255).u8(*diffuse, 255).u8(*specular, 255).f32(alpha, shiny)
        mobj = Obj().p(None).u32(mode | (TEX0 if tobj else 0)).p(tobj).p(mat).p(None).p(Obj(bytes(pe)) if pe else None)
        o = Obj().p(None).p(None).p(mobj).p(self.pobj(mesh, tobj is not None, lit))
        o.mode = mode
        return o

    def pobj(self, m, uv, lit):
        v = np.array(m.v, float)
        top = max(np.abs(v).max(), 1e-3)
        frac = max(0, min(14, int(np.floor(np.log2(32767 / top)))))
        pos = Obj(np.rint(v * (1 << frac)).astype('>i2').tobytes(), 32)
        arr = [(9, 1, 3, frac, 6, pos)]
        if lit:
            arr.append((10, 0, 1, 6, 3, Obj(np.rint(np.array(m.n, float) * 64).astype(np.int8).tobytes(), 32)))
        else:
            arr.append((11, 1, 5, 0, 4, Obj(np.array(m.c, np.uint8).tobytes(), 32)))
        if uv:
            t = np.array(m.t, float)
            tf = max(0, min(14, int(np.floor(np.log2(32767 / max(np.abs(t).max(), 1e-3))))))
            arr.append((13, 1, 3, tf, 4, Obj(np.rint(t * (1 << tf)).astype('>i2').tobytes(), 32)))
        desc = Obj()
        for attr, cnt, typ, fr, stride, data in arr:
            desc.u32(attr, 3, cnt, typ).u8(fr, 0).u16(stride).p(data)
        desc.u32(255, 0, 0, 0, 0, 0)
        dl = bytearray()
        for op, faces in ((0x80, m.q), (0x90, m.r)):
            for at in range(0, len(faces), 8000):
                f = np.array(faces[at:at + 8000], '>u2').reshape(-1)
                dl += struct.pack('>BH', op, len(f)) + np.repeat(f, len(arr)).astype('>u2').tobytes()
        dl += bytes(-len(dl) % 32)
        return Obj().p(None).p(None).p(desc).u16(0, len(dl) // 32).p(Obj(dl, 32)).p(None)

    def joint(self, dobjs=(), children=(), pos=(0, 0, 0), rot=(0, 0, 0), scale=(1, 1, 1), flags=0):
        """A joint with its materials and the joints under it."""
        kind = 0
        for d in dobjs:
            m = d.mode & (XLU | NO_ZUPDATE)
            kind |= J_OPA if m == 0 else J_TEXEDGE if m == XLU else J_XLU
            if d.mode & (DIFFUSE | SPECULAR): kind |= J_LIGHTING
        for a, b in zip(dobjs, dobjs[1:]):
            a.ptr[4] = b
        below = 0
        for a, b in zip(children, children[1:]):
            a.ptr[12] = b
        for c in children:
            below |= c.kinds
        o = Obj().p(None).u32(flags | 8 | kind | (below << 10)).p(children[0] if children else None).p(None)
        o.p(dobjs[0] if dobjs else None).f32(*rot, *scale, *pos).p(None).p(None)
        o.kinds = (kind & (J_OPA | J_XLU | J_TEXEDGE)) | below
        return o

    def save(self, path):
        order, seen = [], set()
        todo = [o for _, o in reversed(self.roots)]
        while todo:
            o = todo.pop()
            if id(o) in seen:
                continue
            seen.add(id(o)); order.append(o)
            todo += [t[0] if isinstance(t, tuple) else t for _, t in sorted(o.ptr.items(), reverse=True)]
        order.sort(key=lambda o: -o.align)   # the pictures and vertices first, as the game's own files
        body = bytearray()
        for o in order:
            body += bytes(-len(body) % o.align)
            o.at = len(body)
            body += o.data
        body += bytes(-len(body) % 32)
        rel = []
        for o in order:
            for k, t in o.ptr.items():
                to = t[0].at + t[1] if isinstance(t, tuple) else t.at
                struct.pack_into('>I', body, o.at + k, to)
                rel.append(o.at + k)
        names, syms = bytearray(), bytearray()
        for n, o in self.roots:
            syms += struct.pack('>II', o.at, len(names)); names += n.encode() + b'\0'
        rel.sort()
        tail = struct.pack('>%dI' % len(rel), *rel) + syms + names
        head = struct.pack('>5I', 32 + len(body) + len(tail), len(body), len(rel), len(self.roots), 0) + b'001B' + bytes(8)
        open(path, 'wb').write(head + body + tail)
        return len(head) + len(body) + len(tail)
