# SPDX-License-Identifier: GPL-2.0-or-later
"""GameCube (GX) pictures to RGBA arrays: I4 I8 IA4 IA8 RGB565 RGB5A3 RGBA8 C4 C8 CMPR, as the console expands them.

    from gx_textures import decode, SIZE
    rgba = decode(fmt, data, width, height, palette_bytes, palette_fmt)     # (height, width, 4) uint8

A module, not a program (pack.py and hsd_archive.py use it). The decoders are wiikit's (tools/wiitex), copied so this
folder works alone. Needs NumPy.
"""
import numpy as np

TILE = {0: (8, 8), 1: (8, 4), 2: (8, 4), 3: (4, 4), 4: (4, 4), 5: (4, 4), 6: (4, 4), 8: (8, 8), 9: (8, 4), 10: (4, 4), 14: (8, 8)}
BPP = {0: 4, 1: 8, 2: 8, 3: 16, 4: 16, 5: 16, 6: 32, 8: 4, 9: 8, 10: 16, 14: 4}


def _c5(v):  # 5 bits to 8, as the console expands them
    return (v << 3) | (v >> 2)

def _c6(v):
    return (v << 2) | (v >> 4)

def _c4(v):
    return (v << 4) | v

def _c3(v):
    return (v << 5) | (v << 2) | (v >> 1)

def _untile(t):
    ty, tx, th, tw = t.shape[:4]
    rest = t.shape[4:]
    return t.swapaxes(1, 2).reshape((ty * th, tx * tw) + rest)

def decode_i4(data, w, h):
    b = np.frombuffer(data, np.uint8, w * h // 2).astype(np.int32).reshape(h // 8, w // 8, 8, 4)
    g = np.stack([b >> 4, b & 15], axis=-1).reshape(h // 8, w // 8, 8, 8)
    g = _untile(_c4(g)).astype(np.uint8)
    return np.dstack([g, g, g, g])

def decode_i8(data, w, h):
    g = _untile(np.frombuffer(data, np.uint8, w * h).reshape(h // 4, w // 8, 4, 8))
    return np.dstack([g, g, g, g])                      # the console puts it in alpha too

def decode_ia4(data, w, h):
    v = _untile(np.frombuffer(data, np.uint8, w * h).astype(np.int32).reshape(h // 4, w // 8, 4, 8))
    g = _c4(v & 15).astype(np.uint8)
    return np.dstack([g, g, g, _c4(v >> 4).astype(np.uint8)])

def decode_ia8(data, w, h):
    v = _untile(np.frombuffer(data, np.uint8, w * h * 2).reshape(h // 4, w // 4, 4, 4, 2))
    return np.dstack([v[..., 1], v[..., 1], v[..., 1], v[..., 0]])

def decode_rgb565(data, w, h):
    v = _untile(np.frombuffer(data, '>u2', w * h).astype(np.int32).reshape(h // 4, w // 4, 4, 4))
    return np.dstack([_c5((v >> 11) & 31), _c6((v >> 5) & 63), _c5(v & 31), np.full_like(v, 255)]).astype(np.uint8)

def decode_rgb5a3(data, w, h):
    v = np.frombuffer(data, '>u2', w * h).astype(np.int32).reshape(h // 4, w // 4, 4, 4)
    v = _untile(v)
    top = (v & 0x8000) != 0
    r = np.where(top, _c5((v >> 10) & 31), _c4((v >> 8) & 15))
    g = np.where(top, _c5((v >> 5) & 31), _c4((v >> 4) & 15))
    b = np.where(top, _c5(v & 31), _c4(v & 15))
    a = np.where(top, 255, _c3((v >> 12) & 7))
    return np.dstack([r, g, b, a]).astype(np.uint8)

def decode_rgba8(data, w, h):
    b = np.frombuffer(data, np.uint8, w * h * 4).reshape(-1, 64)
    ar = b[:, :32].reshape(-1, 16, 2)
    gb = b[:, 32:].reshape(-1, 16, 2)
    px = np.stack([ar[..., 1], gb[..., 0], gb[..., 1], ar[..., 0]], axis=-1)
    return _untile(px.reshape(h // 4, w // 4, 4, 4, 4))

def _from565(v):
    return np.stack([_c5((v >> 11) & 31), _c6((v >> 5) & 63), _c5(v & 31)], axis=-1).astype(np.int32)

def _palette(c0, c1):
    """The four colours (and which are transparent) the console makes from
    two RGB565 values, per block. c0, c1: (N,) ints."""
    a, b = _from565(c0), _from565(c1)
    four = c0 > c1
    p2 = np.where(four[:, None], (b * 3 + a * 5) >> 3, (a + b) >> 1)
    p3 = np.where(four[:, None], (a * 3 + b * 5) >> 3, (a + b) >> 1)
    pal = np.stack([a, b, p2, p3], axis=1)                     # (N, 4, 3)
    clear = np.zeros((len(c0), 4), bool)
    clear[:, 3] = ~four
    return pal, clear

def decode_cmpr(data, w, h):
    rec = np.frombuffer(data, dtype=[('c0', '>u2'), ('c1', '>u2'), ('l', 'u1', 4)], count=w * h // 16)
    rec = rec.reshape(h // 8, w // 8, 2, 2).swapaxes(1, 2).reshape(-1)  # back to row-major blocks
    c0 = rec['c0'].astype(np.int32); c1 = rec['c1'].astype(np.int32)
    pal, pclear = _palette(c0, c1)
    lines = rec['l'].astype(np.int32)                                    # (N, 4)
    idx = (lines[:, :, None] >> np.array([6, 4, 2, 0])) & 3              # (N, 4 rows, 4 cols)
    idx = idx.reshape(-1, 16)
    rgb = np.take_along_axis(pal, idx[..., None], axis=1)
    alpha = np.where(np.take_along_axis(pclear, idx, axis=1), 0, 255)
    px = np.concatenate([rgb, alpha[..., None]], axis=2).astype(np.uint8)
    return _untile(px.reshape(h // 4, w // 4, 4, 4, 4))

def pal_decode(raw, fmt):
    v = np.frombuffer(raw, ">u2").astype(np.int32)
    out = np.zeros((len(v), 4), np.uint8)
    if fmt == 0:  # IA8: alpha byte, then grey
        a, g = v >> 8, v & 255
        out[:, 0] = out[:, 1] = out[:, 2] = g
        out[:, 3] = a
    elif fmt == 1:  # RGB565
        out[:, 0] = _c5(v >> 11)
        out[:, 1] = _c6((v >> 5) & 63)
        out[:, 2] = _c5(v & 31)
        out[:, 3] = 255
    else:  # RGB5A3
        hi = (v & 0x8000) != 0
        out[:, 0] = np.where(hi, _c5((v >> 10) & 31), _c4((v >> 8) & 15))
        out[:, 1] = np.where(hi, _c5((v >> 5) & 31), _c4((v >> 4) & 15))
        out[:, 2] = np.where(hi, _c5(v & 31), _c4(v & 15))
        out[:, 3] = np.where(hi, 255, _c3((v >> 12) & 7))
    return out

DECODE = {0: decode_i4, 1: decode_i8, 2: decode_ia4, 3: decode_ia8, 4: decode_rgb565, 5: decode_rgb5a3, 6: decode_rgba8, 14: decode_cmpr}

def padded(fmt, w, h):
    tw, th = TILE[fmt]
    return (w + tw - 1) // tw * tw, (h + th - 1) // th * th

def size_of(fmt, w, h):
    pw, ph = padded(fmt, w, h)
    return pw * ph * BPP[fmt] // 8

def decode(fmt, data, w, h, pal=None, palfmt=0):
    pw, ph = padded(fmt, w, h)
    if fmt in DECODE:
        rgba = np.asarray(DECODE[fmt](data, pw, ph))
    else:   # C4, C8: indices into a palette
        if fmt == 8:
            b = np.frombuffer(data, np.uint8, pw * ph // 2).reshape(ph // 8, pw // 8, 8, 4)
            idx = np.stack([b >> 4, b & 15], -1).reshape(ph // 8, pw // 8, 8, 8)
        elif fmt == 9:
            idx = np.frombuffer(data, np.uint8, pw * ph).reshape(ph // 4, pw // 8, 4, 8)
        else:
            raise ValueError("C14X2 pictures are not handled")
        idx = _untile(idx).astype(np.int32)
        colours = pal_decode(pal, palfmt)
        if idx.max() >= len(colours):
            colours = np.concatenate([colours, np.zeros((idx.max() + 1 - len(colours), 4), np.uint8)])
        rgba = colours[idx]
    return np.ascontiguousarray(rgba[:h, :w]).astype(np.uint8)
