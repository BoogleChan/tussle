#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""The mockup's plate labels and page titles (extra.py) for the game: where each letter is in the disc's own pictures and where it goes, as
examples/controllers-menu/words.py does it, and our own strokes for the two letters no word has: the stem of Y (its arms are V's) and the bar
of the titles' G (C's). shim/mu_online_settings_words.c puts them together as the game runs. No pixel of the disc's is written here.

    python tools/melee_mockup/examples/online-settings/words.py <MnMaAll.usd> <src/sourceport/game/include/mu_online_settings_words.h>
"""
import sys
import numpy as np
import extra
import hsd_inspect

cm = extra.cm
SETS = {"c": (0, "MenMainCursor_Top", 3), "t": (1, "MenMainPanel_Top", 85), "m": (2, "MenMainPanel_Top", 84)}
WORDS = ["Online", "Settings", "Delay", "Slippi", "CRTRecomp", "YouGame"]
MARGIN = 20   # extra.big_y's


def main():
    a = next(c for c in vars(hsd_inspect).values() if isinstance(c, type))(sys.argv[1])
    raw = {k: a.anim_pictures(m, j) for k, (_, m, j) in SETS.items()}
    kept = {}

    def get(k, i):
        if (k, i) not in kept: kept[k, i] = np.array(a.decode(raw[k][i]), np.uint8).reshape(raw[k][i]["h"], raw[k][i]["w"], 4)
        return kept[k, i]
    used, out = [], []

    def pic(k, i):
        if (k, i) not in used: used.append((k, i))
        return used.index((k, i))
    lit = lambda g: np.nonzero((g > 120).any(1))[0]

    def letter(table, ch, t, H):   # its runs (picture, x, y, length, to x, to y), our own pixels, its first and last column, its foot
        get2 = lambda c, how=extra.glyph: how(get(*table[c][:2]), table[c][2], c, t)
        rows, own = [], []

        def copy(g, a_, b, to, src=None):   # each lit pixel of g at to(y): (row it comes from is y)
            for y in range(H):
                on = [s for s in range(max(0, a_ - 3), min(g.shape[1], b + 4)) if g[y, s]]
                while on:
                    n = 1
                    while n < len(on) and on[n] == on[0] + n: n += 1
                    rows.append((src, on[0], y, n, *to(on[0], y))); on = on[n:]
        if ch != "Y":
            g, a_, b = get2(ch); g0 = get2(ch, extra.plain)[0] if not (ch == "G" and table[ch][2] == "CustomRules") else extra.plain(get(*table[ch][:2]), table[ch][2], "C", t)[0]
            copy(g0, a_, b, lambda x, y: (x, y), pic(*table[ch][:2])); own = [(x, y, int(g[y, x]) // 17) for y, x in zip(*np.nonzero(g != g0))]
            return rows, own, a_, b, int(lit(g).max())
        kind = "label" if table is cm.LABEL else "title"; pics = {k: {i: get(k, i) for i in {v[1] for v in table.values() if v[0] == k}} for k in "ctm"}
        g, a_, b = extra.big_y(pics, kind); (v, va, vb), (s, _, _) = get2("V"), get2("T"); v0, v1 = int(lit(v).min()), int(lit(v).max()); s1 = int(lit(s).max()); join = v0 + round((v1 - v0) * .58); lean = 0 if kind == "label" else .27
        for y in range(v0 - 1, join + 1):
            q = min(v1, round(v0 + (y - v0) / .58)); dx = round(((v1 - y) - (v1 - q)) * lean); on = [x for x in range(v.shape[1]) if v[max(0, q), x]]
            while on:
                n = 1
                while n < len(on) and on[n] == on[0] + n: n += 1
                rows.append((pic(*table["V"][:2]), on[0], max(0, q), n, MARGIN + on[0] + dx, y)); on = on[n:]
        half = float(s[s1 - 5].sum()) / 255 / 2; arms = np.zeros_like(g)
        for p, x, q, n, X, y in rows: arms[y, X:X + n] = np.maximum(arms[y, X:X + n], v[q, x:x + n])
        at = float(np.mean(np.nonzero(arms[join - 1] > 120)[0]))   # the stem goes down from the middle of what the arms have come to
        for y in range(join - 1, v1 + 2):
            mid = at - (y - join) * lean + .5
            for x in range(int(mid - half) - 1, int(mid + half) + 2):
                c = max(0., min(x + 1, mid + half) - max(x, mid - half)) * (1 if y <= v1 else .25); n = round(c * 15)
                if n > arms[y, x] // 17: own.append((x, y, n))
        return rows, own, a_, b, int(lit(g).max())

    def word(kind, w, W, H, t, gap):
        table = cm.LABEL if kind == "label" else cm.TITLE
        L = [letter(table, ch, t, H) for ch in w]
        gaps = [gap + cm.PAIR[kind].get(w[i:i + 2], 0) for i in range(len(w) - 1)] + [0]
        line, x, rows, own, wide = L[0][4], 12, [], [], sum(b - a_ + 1 for _, _, a_, b, _ in L) + sum(gaps) + 24
        for (r, o, a_, b, foot), q, ch in zip(L, gaps, w):
            dy = 0 if ch in "ypg" else line - foot
            for p, sx, sy, n, X, Y in r:
                if 0 <= Y + dy < H: rows.append((p, sx, sy, n, x + X - a_, Y + dy))
            own += [(x + X - a_, Y + dy, v) for X, Y, v in o if 0 <= Y + dy < H]; x += b - a_ + 1 + q
        if max(max(r) for r in rows) > 255 or min(min(r) for r in rows) < 0: raise SystemExit("too wide for a byte: " + w)
        px = np.zeros((H, wide), int)   # as the game will do it, against the mockup's own picture
        for p, sx, sy, n, dx, dy in rows: px[dy, dx:dx + n] = np.maximum(px[dy, dx:dx + n], get(*used[p])[sy, sx:sx + n, 0])
        for dx, dy, v in own: px[dy, dx] = max(px[dy, dx], v * 17)
        n = W + 16 if wide - 16 > W else wide
        if kind == "title" and w == "CRTRecomp": n = round(n * .86)
        fit = n; at = np.linspace(0, wide - 1, n); lo = at.astype(int); hi = np.minimum(lo + 1, wide - 1); f = at - lo; px = px[:, lo] * (1 - f) + px[:, hi] * f
        s = (W - px.shape[1]) // 2; mine = np.zeros((H, W)); mine[:, max(0, s):max(0, s) + min(W, px.shape[1])] = px[:, max(0, -s):max(0, -s) + W]
        want = theirs[kind + w][..., 0].astype(int)
        off = np.abs(mine - want); print(kind, w, "wide", wide, "fit", fit, "own", len(own), "off by", int(off.max()), "in", int((off > 40).sum()))
        return wide, fit, rows, own
    theirs = {}
    src = type("A", (), {"d": a.d, "roots": a.roots, "rel": a.relocs})(); keep = []
    made = extra.extra(lambda name: src, lambda v: (keep.append(np.array(v)), len(keep) - 1)[1])   # the mockup's own pictures
    theirs.update({k: keep[i] for k, i in made.items()})
    for kind, W, H, t, gap in (("label", 176, 30, 110, 3), ("title", 168, 28, 70, 0)):
        for w in WORDS: out.append(("mu_osw_%s_%s" % (kind, w.lower()), *word(kind, w, W, H, t, gap)))

    def digest(k, i):
        h = 2166136261
        for v in get(k, i)[..., 0].reshape(-1): h = ((h ^ (int(v) // 17)) * 16777619) & 0xFFFFFFFF
        return h
    with open(sys.argv[2], "w", newline="\n") as f:
        f.write("/* Generated by tools/melee_mockup/examples/online-settings/words.py: don't edit. The online settings' words, for the lists' plates and\n"
                " * the pages' titles: where each letter is in the disc's own pictures (which list, which picture, its hash) and where it goes, on a\n"
                " * line `wide` pixels long, drawn `fit` long; own: our strokes for Y's stem and the titles' G. No pixel of the disc's is here. */\n"
                "#ifndef MU_ONLINE_SETTINGS_WORDS_H\n#define MU_ONLINE_SETTINGS_WORDS_H\n")
        f.write("static const struct { unsigned char list, at; unsigned int hash; } mu_osw_pics[] = {\n" + "".join("    { %d, %d, 0x%08Xu },\n" % (SETS[k][0], i, digest(k, i)) for k, i in used) + "};\n")
        for name, _, _, rows, own in out:
            f.write("static const MuWordRun %s[] = {\n%s};\n" % (name, "".join("    " + " ".join("{ %d, %d, %d, %d, %d, %d }," % r for r in rows[i:i + 5]) + "\n" for i in range(0, len(rows), 5))))
            if own: f.write("static const unsigned char %s_own[][3] = {\n%s};\n" % (name, "".join("    " + " ".join("{ %d, %d, %d }," % r for r in own[i:i + 9]) + "\n" for i in range(0, len(own), 9))))
        f.write("static const struct { const MuWordRun* at; int n; const unsigned char (*own)[3]; int n_own, wide, fit; } mu_osw_words[] = {   /* the labels, then the titles */\n")
        for n, w, fit, _, own in out: f.write("    { %s, sizeof %s / sizeof %s[0], %s, %d, %d },\n" % (n, n, n, "%s_own, sizeof %s_own / sizeof %s_own[0]" % (n, n, n) if own else "0, 0", w, fit))
        f.write("};\n#endif\n")


main()
