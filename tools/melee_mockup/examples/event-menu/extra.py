# SPDX-License-Identifier: GPL-2.0-or-later
"""The tabs' words in the menu titles' own letters (cut from the disc as it is packed), and the Egg."""
import os, sys, tempfile
from collections import deque
import numpy as np
from PIL import Image, ImageDraw
HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = HERE
while not os.path.isdir(os.path.join(ROOT, "tools", "training_ce")): ROOT = os.path.dirname(ROOT)
sys.path[:0] = [os.path.join(ROOT, "tools"), os.path.join(ROOT, "tools", "training_ce")]
import hsd_inspect

# a letter: which joint's title pictures, which picture, which of its shapes from the left
FROM = {"M": (85, 1, [5]), "o": (85, 11, [1]), "v": (85, 17, [6]), "e": (85, 10, [5]), "m": (85, 10, [2]), "n": (85, 11, [3]), "t": (85, 3, [1]),
        "A": (85, 17, [0]), "a": (85, 5, [2]), "c": (85, 17, [2]), "k": (82, 5, [5]), "D": (84, 4, [0]), "s": (85, 15, [3]), "E": (85, 15, [0]),
        "p": (85, 16, [3]), "i": (85, 3, [4, 5]), "g": (85, 5, [9]), "b": (85, 10, [3]), "C": (85, 8, [0]), "h": (85, 17, [3]), "r": (85, 17, [1])}
WORDS = {"lab": "Lab", "move": "Movement", "attack": "Attack", "defense": "Defense", "chars": "Characters", "mini": "Minigames"}
LEAN = .33   # the letters' slant: across per pixel up


def letters(files):   # each letter: its pixels, and where they are: (joint, picture, its first column), or None for our own
    path = os.path.join(tempfile.mkdtemp(), "MnMaAll.usd")
    with open(path, "wb") as f: f.write(files.get("MnMaAll.usd"))
    arc = next(c for c in vars(hsd_inspect).values() if isinstance(c, type))(path)
    pics = {j: arc.anim_pictures("MenMainPanel_Top", j) for j in (82, 84, 85)}
    def letter(j, i, want):
        p = pics[j][i]; a = np.array(arc.decode(p), np.uint8).reshape(p["h"], p["w"], 4)[..., 0].astype(int); m = a > 70; seen = np.zeros_like(m); parts = []
        for x, y in sorted((x, y) for y, x in zip(*np.nonzero(m))):
            if seen[y, x]: continue
            q, k = deque([(y, x)]), np.zeros_like(m); seen[y, x] = 1
            while q:
                cy, cx = q.popleft(); k[cy, cx] = 1
                for ny in range(max(0, cy - 1), min(m.shape[0], cy + 2)):
                    for nx in range(max(0, cx - 1), min(m.shape[1], cx + 2)):
                        if m[ny, nx] and not seen[ny, nx]: seen[ny, nx] = 1; q.append((ny, nx))
            parts.append(k)
        k = sum(parts[n] for n in want) > 0; other = (sum(parts) > 0) & ~k; d = k.copy()
        for dy in (-1, 0, 1):
            for dx in (-1, 0, 1): d |= np.roll(np.roll(k, dy, 0), dx, 1)
        v = np.where(d & ~other, a, 0); xs = np.nonzero(v.any(0))[0]
        return v[:, xs[0]:xs[-1] + 1], (j, i, int(xs[0]))
    G = {c: letter(*w) for c, w in FROM.items()}
    e = G["E"][0]; ys = np.nonzero((e > 70).any(1))[0]; foot, top = ys[-1], ys[0]; L = e.copy()   # L: the E without its upper arms
    for y in range(28):
        if y > foot - 5: continue
        x = np.nonzero(e[foot - 7] > 70)[0]; edge = x[0] + 5.6 + (foot - 7 - y) * LEAN; run = np.arange(e.shape[1])
        L[y] = np.where(run < edge, e[y], np.where(run < edge + 1, e[y] * (edge + 1 - run), 0))
    G["L"] = L, G["E"][1]
    up, w, u = foot - top + 1, 5.6, 8   # f: drawn (no title has one): a stem as thick as the t's, its bar where the t has it, leaning as the letters do
    im = Image.new("L", (16 * u, 28 * u)); d = ImageDraw.Draw(im); at = lambda x, y: ((x + 1 + (up - y) * LEAN) * u, (top + y) * u)
    d.polygon([at(3, up), at(3, 5), at(3.4, 2.4), at(5, .6), at(7.4, 0), at(10.4, 0), at(10.4, 3.6), at(9.4, 3.6), at(8.6, 4.4), at(3 + w, 5.6), at(3 + w, up)], 255)
    d.polygon([at(.6, 6.6), at(10.6, 6.6), at(10.6, 10), at(.6, 10)], 255)
    G["f"] = np.array(im.resize((16, 28), Image.BOX)).astype(int), None
    return G


PLACES = {}
def places(key): return PLACES[key]   # where each letter of a word starts, once words() has run


def words(files):
    G, out = letters(files), {}
    for key, word in WORDS.items():
        im, x = np.zeros((28, 260), int), 2.0
        prev = None
        PLACES[key] = []
        for c in word:
            g = G[c][0]
            if prev is not None:   # the nearest two rows' edges come within 2 pixels
                gap = min((np.nonzero(prev[1][y] > 70)[0][-1] * -1 + np.nonzero(g[y] > 70)[0][0]) for y in range(28) if (prev[1][y] > 70).any() and (g[y] > 70).any())
                x = prev[0] - gap + 3
            x = int(max(0, x)); im[:, x:x + g.shape[1]] = np.maximum(im[:, x:x + g.shape[1]], g); prev = (x, g); PLACES[key].append(x)
        xs = np.nonzero(im.any(0))[0]; im = im[:, :xs[-1] + 2]
        out[key] = im
    return out


def extra(archive, add):
    files, pack, out = archive.__self__, add.__self__, {}
    for k, im in words(files).items(): out["tab_" + k] = add(np.dstack([im.astype(np.uint8)] * 4))
    A = files.archive("ItCo.dat"); m = A.tree(A.u32(A.u32(A.u32(A.u32(A.roots["itPublicData"] + 4) + 4 * 3) + 16)))   # the Egg (It_Kind_Egg)
    for j in m:
        for q in j["d"]:
            for t in q["tex"]: t["im"] = add(A.imgs[t["im"]]["rgba"]) if t["im"] >= 0 else -1; t.pop("tb", None)
    pack.js.setdefault("items", {})["egg"] = {"model": m, "scale": 1}
    return out
