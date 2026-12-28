# SPDX-License-Identifier: GPL-2.0-or-later
"""The words "Controllers", "Ports", "Mapping", "Shortcuts", "Phob" (and "Video", which Options has now) for the lists' plates (MenMainCursor_Top joint 3) and
the pages' titles (MenMainPanel_Top joints 84, 85), each letter copied from the disc's own words."""
import os
import sys
from collections import deque
import numpy as np
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [os.path.join(HERE, "..", "..", "tools"), os.path.join(HERE, "..", "..", "..")]   # from mockups/, from examples/
import hsd_inspect
WORDS = ["Video", "Controllers", "Ports", "Mapping", "Shortcuts", "Phob"]
# letter: (list of pictures, which one, its word). i has two shapes, its dot and its stem
LABEL = {"S": ("c", 20, "Sound"), "o": ("c", 20, "Sound"), "u": ("c", 20, "Sound"), "n": ("c", 20, "Sound"), "d": ("c", 20, "Sound"), "r": ("c", 26, "Archives"), "c": ("c", 26, "Archives"), "h": ("c", 26, "Archives"),
         "i": ("c", 26, "Archives"), "e": ("c", 26, "Archives"), "a": ("c", 25, "Snapshots"), "p": ("c", 25, "Snapshots"), "t": ("c", 25, "Snapshots"), "g": ("c", 9, "Training"), "y": ("c", 15, "Gallery"), "P": ("c", 0, "1-PMXe"), "M": ("c", 10, "Melee"), "V": ("c", 1, "VS.Mode"),
         "C": ("c", 18, "Collection"), "l": ("c", 18, "Collection"), "s": ("c", 26, "Archives"), "B": ("c", 54, "BonusRecords")}
TITLE = {"S": ("t", 11, "Sound"), "o": ("t", 11, "Sound"), "u": ("t", 11, "Sound"), "n": ("t", 11, "Sound"), "d": ("t", 11, "Sound"), "r": ("t", 17, "Archives"), "c": ("t", 17, "Archives"), "h": ("t", 17, "Archives"),
         "i": ("t", 17, "Archives"), "e": ("t", 17, "Archives"), "a": ("t", 16, "Snapshots"), "p": ("t", 16, "Snapshots"), "t": ("t", 16, "Snapshots"), "g": ("t", 4, "Training"), "y": ("t", 9, "NameEntry"), "P": ("m", 0, "1-PMode"), "M": ("m", 0, "1-PMode"), "V": ("m", 1, "VS.Mode"),
         "C": ("t", 8, "CustomRules"), "l": ("t", 8, "CustomRules"), "s": ("t", 17, "Archives"), "B": ("m", 0, "1-PMode")}   # B: P with a second bowl, below
PAIR = {"label": {"Vi": -1, "Sy": -1}, "title": {"Vi": -5, "Sy": -3, "yn": -1, "Pi": -2}}


def shapes(a, t):   # the picture's connected shapes, left to right
    m, seen, out = a > t, np.zeros(a.shape, bool), []
    for x, y in sorted((x, y) for y, x in zip(*np.nonzero(m))):
        if seen[y, x]: continue
        q, k = deque([(y, x)]), np.zeros_like(m); seen[y, x] = True
        while q:
            cy, cx = q.popleft(); k[cy, cx] = True
            for ny in range(max(0, cy - 1), min(a.shape[0], cy + 2)):
                for nx in range(max(0, cx - 1), min(a.shape[1], cx + 2)):
                    if m[ny, nx] and not seen[ny, nx]: seen[ny, nx] = True; q.append((ny, nx))
        out.append(k)
    return out


def glyph(v, word, ch, t):   # one letter with its soft edge; its first and last column
    a = v[..., 0].astype(int); c = shapes(a, t); want = len(word) + word.count("i")
    if len(c) != want and word.index(ch): raise SystemExit(f"{word}: {len(c)} shapes, not {want}")
    at = word.index(ch) + word[:word.index(ch)].count("i"); k = np.zeros(a.shape, bool); rest = k.copy()
    for i, p in enumerate(c):
        if i == at or (ch == "i" and i == at + 1): k |= p
        else: rest |= p
    def grow(m, r):
        o = m.copy()
        for dy in range(-r, r + 1):
            for dx in range(-r, r + 1):
                if abs(dy) + abs(dx) < 2 * r: o |= np.roll(np.roll(m, dy, 0), dx, 1)
        return o
    d = grow(k, 1) | (grow(k, 2) & ~grow(rest, 2))
    g = np.where(d & ~rest, a, 0); xs = np.nonzero(k.any(0))[0]
    return g, int(xs.min()), int(xs.max())


def second_bowl(g):   # the titles have no B: P's bowl again, lower down, slid back along the slant
    ys = np.nonzero((g > 120).any(1))[0]; top, foot = int(ys.min()), int(ys.max()); down = round((foot - top) * .46); back = round(down * .3)
    low = np.zeros_like(g); part = g[top:foot + 1 - down]; low[top + down:foot + 1] = np.roll(part, -back, 1); return np.maximum(g, low)


def small_b(l, o):   # the disc's words have no b: an l with an o against it, sharing its stem
    (g, a, b), (q, c, d) = l, o; foot = lambda v: int(np.nonzero((v > 120).any(1))[0].max()); q = np.roll(q, foot(g) - foot(q), 0)
    rows = np.nonzero((q > 120).any(1))[0]; mid = (rows.min() + rows.max()) // 2; first = lambda v: int(np.nonzero(v[mid] > 120)[0].min())
    dx = first(g) - first(q); out = np.zeros((g.shape[0], max(g.shape[1], d + dx + 6)), int); out[:, :g.shape[1]] = g
    for x in range(c - 2, min(q.shape[1], d + 3)):
        if 0 <= x + dx < out.shape[1]: out[:, x + dx] = np.maximum(out[:, x + dx], q[:, x])
    return out, a, d + dx


def compose(pics, kind, word, W, H, t, gap):
    table = LABEL if kind == "label" else TITLE
    look = lambda ch: "P" if ch == "B" and kind == "title" else ch
    one = lambda ch: glyph(pics[table[ch][0]][table[ch][1]], table[ch][2], look(ch), t)
    L = [small_b(one("l"), one("o")) if ch == "b" else one(ch) for ch in word]
    if kind == "title": L = [(second_bowl(g), a, b) if ch == "B" else (g, a, b) for (g, a, b), ch in zip(L, word)]
    gaps = [gap + PAIR[kind].get(word[i:i + 2], 0) for i in range(len(word) - 1)] + [0]
    w = sum(b - a + 1 for _, a, b in L) + sum(gaps); wide = np.zeros((H, w + 24), int); x = 12
    base = lambda g: int(np.nonzero((g > 120).any(1))[0].max())
    line = base(L[0][0])
    for (g, a, b), q, ch in zip(L, gaps, word):
        dy = 0 if ch in "ypg" else line - base(g)
        for s in range(max(0, a - 3), min(g.shape[1], b + 4)): wide[:, x + s - a] = np.maximum(wide[:, x + s - a], np.roll(g[:, s], dy, 0))
        x += b - a + 1 + q
    if wide.shape[1] - 16 > W:   # too long for its plate: narrower, as the disc's own long names are
        n = W + 16; at = np.linspace(0, wide.shape[1] - 1, n); lo = at.astype(int); hi = np.minimum(lo + 1, wide.shape[1] - 1); f = at - lo; wide = (wide[:, lo] * (1 - f) + wide[:, hi] * f).round().astype(int)
    out = np.zeros((H, W), np.uint8); s = (W - wide.shape[1]) // 2; out[:, max(0, s):max(0, s) + min(W, wide.shape[1])] = wide[:, max(0, -s):max(0, -s) + W]
    return np.repeat(out[..., None], 4, 2)


def extra(open_archive, add):
    src = open_archive("MnMaAll.usd"); a = hsd_inspect.Archive.__new__(hsd_inspect.Archive)
    a.d, a.roots, a.relocs = src.d, src.roots, src.rel
    get = lambda m, j: [np.array(a.decode(p), np.uint8).reshape(p["h"], p["w"], 4) for p in a.anim_pictures(m, j)]
    pics = {"c": get("MenMainCursor_Top", 3), "t": get("MenMainPanel_Top", 85), "m": get("MenMainPanel_Top", 84)}
    out = {}
    for w in WORDS:
        out["label" + w] = add(compose(pics, "label", w, 176, 30, 110, 3)); out["title" + w] = add(compose(pics, "title", w, 168, 28, 70, 0))
    return out
