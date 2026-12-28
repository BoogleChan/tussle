#!/usr/bin/env python3
"""The real game's draws against the preview's, frame by frame (files written through gx_draws.h).

    python compare_draws.py <game.gxd> <preview.gxd> [--json out.json] [--frames]

A mesh is matched by its own bytes (both sides run the disc's display lists); particles and pictures, whose vertices
are made as they are drawn, by texture, vertex count and nearest place. For each of the preview's models: draws in the
right place, off, or made only by one side; and which of colours, textures, blending and lights differ."""
import collections, json, sys
import numpy as np
import gxd, tev

def who_name(w):
    if w == 0xFFFFFF: return "unlabelled model"
    if w == 0xFFFFFE: return "particles and pictures"
    if w >= 600000: return "shadow"
    if w >= 500000: return "stage"
    if w >= 400000: return "fighter"
    if w >= 300000: return "platform"
    if w >= 200000: return "fighter item"
    if w >= 100000: return "item kind %d" % (w - 100000)
    return "effect %d" % w if w else "the preview's own"

ALWAYS = 0x3F0000
def blend(b):   # on, subtract, factors, colour written
    b = int(b)
    return (b & 1, b >> 11 & 1, b >> 5 & 63 if b & 1 and not b >> 11 & 1 else 0, b >> 3 & 1)
def lights(d):   # the lights in use: colour and direction, whatever their numbers
    out = []
    for i in range(8):
        if d["light_mask"] >> i & 1 and d["light_color"][i] >> 8:
            p = d["light_pos"][i]; n = float(np.sqrt((p * p).sum())) or 1.0
            near = n < 100000 and i in [j for c in (0,) for j in range(8) if (int(d["chan"][c]) >> 2 & 15 | (int(d["chan"][c]) >> 11 & 15) << 4) >> j & 1]
            att = tuple(round(float(v), 5) + 0.0 for v in d["light_att"][i][3:]) if d["chan"][0] >> 9 & 1 and near else ()   # a near light: its place and falloff
            out.append((int(d["light_color"][i]) >> 8, *(round(float(v), 1) + 0.0 for v in p), *att) if near else (int(d["light_color"][i]) >> 8, *(round(float(v) / n, 2) + 0.0 for v in p)))
    return sorted(out)
def same_lights(a, b):   # to within a rounding (colours to 2 levels, near lights to 1 unit)
    b = list(b)
    for l in a:
        for k, m in enumerate(b):
            if len(l) == len(m) and all(abs((l[0] >> s & 255) - (m[0] >> s & 255)) <= 2 for s in (0, 8, 16)) and max(abs(u - v) for u, v in zip(l[1:4], m[1:4])) <= (1 if len(l) > 4 else 0.021) and all(abs(u - v) <= 1e-3 for u, v in zip(l[4:], m[4:])):
                del b[k]; break
        else: return False
    return not b
def diffs(x, y):
    """What differs between two matched draws besides their place."""
    d = []
    if int(x["tex_count"]) != int(y["tex_count"]) or any(int(a) != int(b) and 1 not in (int(a), int(b)) for a, b in zip(x["tex"], y["tex"])): d.append("texture")
    for t in range(min(4, int(x["tex_count"]))):   # where on the texture (whole repeats aside)
        for u in sorted(range(min(4, int(y["tex_count"]))), key=lambda u: u != t):   # (its own number first: one picture can be there twice)
            if x["tex"][t] == y["tex"][u] > 3:
                e = np.abs(x["uv"][t] - y["uv"][u]); e = np.abs(e - np.round(e)) if x["tex_mode"][t] & 15 else e
                if e.max() > 0.01 and "uv" not in d: d.append("uv")
                if (x["tex_mode"][t] ^ y["tex_mode"][u]) & 15 and "wrap" not in d: d.append("wrap")
                break
    a, b = tev.colour(x), tev.colour(y)   # the picture's colour for the same made-up inputs
    if a is not None and b is not None:
        e = np.abs(a - b)
        if e.max() <= 4 and "texture" in d: d.remove("texture")   # one that shows nowhere
        if e[:, :3].max() > 4: d.append("colour")
        if e[:, 3].max() > 4 and ((x["blend"] | y["blend"]) & 1 or x["alpha"] != ALWAYS): d.append("alpha")
    if blend(x["blend"]) != blend(y["blend"]): d.append("blend")
    if (x["zmode"] ^ y["zmode"]) & 0x1F: d.append("zmode")
    if x["fog"] != y["fog"]: d.append("fog")
    if x["alpha"] != y["alpha"]: d.append("alphatest")
    if not same_lights(lights(x), lights(y)): d.append("lights")
    return d

def place(a):   # box and centre in one row a draw, and whether it is flat (orthographic)
    return np.concatenate([a["box"], a["centre"]], 1), a["proj"][:, 6] != 0

def compare(G, P):
    per = collections.defaultdict(collections.Counter); worst = {}; ex = {}; miss = collections.Counter(); miss_ex = {}; extra = collections.Counter(); extra_ex = {}
    frames = []
    size = G["box"][:, 3:] - G["box"][:, :3]
    number = np.zeros(len(G), int)   # each draw's number in its frame, as show.py counts them
    for f in np.unique(G["frame"]): m = G["frame"] == f; number[m] = np.arange(m.sum())
    real = (size.max(1) >= 1e-4) | (G["direct"] == 1); G, number = G[real], number[real]   # without the zero-sized dummies the engine sends between matrix loads
    for f in np.intersect1d(np.unique(G["frame"]), np.unique(P["frame"])):
        g, p, no = G[G["frame"] == f], P[P["frame"] == f], number[G["frame"] == f]
        gp, go = place(g); pp, po = place(p)
        by = collections.defaultdict(list)
        for j in range(len(p)):
            by[(1, int(p["tex"][j][0]), int(p["count"][j]), int(p["prim"][j])) if p["direct"][j] else (0, int(p["key"][j]))].append(j)
        used = np.zeros(len(p), bool); pairs = []; count = collections.Counter()
        groups = collections.defaultdict(list)
        for i in range(len(g)):
            groups[(1, int(g["tex"][i][0]), int(g["count"][i]), int(g["prim"][i])) if g["direct"][i] else (0, int(g["key"][i]))].append(i)
        for k, gi in groups.items():
            pj = by.get(k, [])
            if pj:
                c = np.abs(gp[gi][:, None] - pp[pj][None]).max(2) + 1e6 * (go[gi][:, None] != po[pj][None])
                # Drawn more than once in one place (Fountain of Dreams' reflection, Mr. Game & Watch's passes): the last with the last.
                cc = c - 1e-6 * np.arange(len(gi))[:, None] - 1e-7 * np.arange(len(pj))[None]
                for _ in range(min(len(gi), len(pj))):   # nearest pairs first
                    a, b = np.unravel_index(cc.argmin(), cc.shape)
                    if cc[a, b] >= 1e6: break
                    pairs.append((gi[a], pj[b], float(c[a, b]))); cc[a, :] = 2e6; cc[:, b] = 2e6
        got = np.zeros(len(g), bool)
        for i, j, e in pairs:
            got[i] = used[j] = True
            w = who_name(int(p["who"][j])); size = max(1.0, float(np.abs(gp[i]).max()))
            cls = "ok" if e < 0.02 or e < size * 2e-5 else "off<0.1" if e < 0.1 else "off<1" if e < 1 else "off>=1"
            per[w][cls] += 1; count[cls] += 1
            if e > worst.get(w, (0,))[0]: worst[w] = (e, int(f), "%08x" % int(g["key"][i]))
            for d in diffs(g[i], p[j]) if w != "shadow" else ():
                per[w][d] += 1; ex.setdefault((w, d), (int(f), int(no[i]), int(j)))
        for i in np.nonzero(~got)[0]:
            k = ("flat" if go[i] else "3d", "direct" if g["direct"][i] else "mesh", "%08x" % int(g["tex"][i][0]) if g["tex_count"][i] else "none", "%dx%d" % (g["tex_size"][i][0] >> 16, g["tex_size"][i][0] & 0xFFFF))
            miss[k] += 1; miss_ex.setdefault(k, (int(f), int(no[i]), int(g["count"][i])))
        for j in np.nonzero(~used)[0]:
            k = (who_name(int(p["who"][j])), "flat" if po[j] else "3d", "%08x" % int(p["tex"][j][0]) if p["tex_count"][j] else "none")
            extra[k] += 1; extra_ex.setdefault(k, (int(f), int(j), int(p["count"][j])))
        frames.append((int(f), len(g), len(p), len(pairs), count["ok"]))
    return per, worst, ex, miss, miss_ex, extra, extra_ex, frames

FIELDS = ["ok", "off<0.1", "off<1", "off>=1"]
if __name__ == "__main__":
    G, P = gxd.load(sys.argv[1]), gxd.load(sys.argv[2])
    per, worst, ex, miss, miss_ex, extra, extra_ex, frames = compare(G, P)
    if "--json" in sys.argv:
        json.dump({"per": {w: dict(c) for w, c in per.items()}, "worst": worst, "examples": [[*k, *v] for k, v in ex.items()],
                   "game only": [[*k, n, *miss_ex[k]] for k, n in miss.items()], "preview only": [[*k, n, *extra_ex[k]] for k, n in extra.items()],
                   "frames": frames}, open(sys.argv[sys.argv.index("--json") + 1], "w"))
    print("%-26s" % "preview model" + "".join("%9s" % c for c in FIELDS) + "   worst       differs in")
    for w in sorted(per, key=lambda w: -sum(per[w][c] for c in FIELDS)):
        c = per[w]
        print("%-26s" % w[:26] + "".join("%9d" % c[k] for k in FIELDS) + "   %-10.3f " % worst.get(w, (0,))[0] + ", ".join("%s %d" % (k, v) for k, v in c.most_common() if k not in FIELDS))
    print("\nonly the game draws (3d):"); [print("  %6d" % n, *k, miss_ex[k]) for k, n in miss.most_common(40) if k[0] == "3d"]
    print("\nonly the game draws (flat): %d draws, %d textures" % (sum(n for k, n in miss.items() if k[0] == "flat"), sum(k[0] == "flat" for k in miss)))
    print("\nonly the preview draws:"); [print("  %6d" % n, *k, extra_ex[k]) for k, n in extra.most_common(30)]
    print("\nexamples (frame, game draw, preview draw):"); [print("  ", *k, v) for k, v in list(ex.items())[:60]]
    if "--frames" in sys.argv: [print(*f) for f in frames]
