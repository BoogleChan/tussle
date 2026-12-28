#!/usr/bin/env python3
"""Meshes the game draws that the preview never does, and that can be seen (their box is in the picture):
python missing.py <name in r/, without .game.gxd> [how many]"""
import collections, itertools, sys
import numpy as np
import gxd
def seen(x):
    b, p = x["box"], x["proj"]
    if (b[3:] - b[:3]).max() < 1e-4 or abs(b[2] + 64) < 0.01: return False   # the console's dummy triangles; the match display
    pts = np.array(list(itertools.product((b[0], b[3]), (b[1], b[4]), (b[2], b[5]))))
    if p[6]: return False
    w = -pts[:, 2]; 
    if (w <= 0).all(): return False
    w = np.maximum(w, 1e-3); u, v = (p[0] * pts[:, 0] + p[1] * pts[:, 2]) / w, (p[2] * pts[:, 1] + p[3] * pts[:, 2]) / w
    return not ((u < -1).all() or (u > 1).all() or (v < -1).all() or (v > 1).all())
def run(base):
    G, P = gxd.load(base + ".game.gxd"), gxd.load(base + ".prev.gxd"); have = set(P["key"][P["direct"] == 0].tolist()); n = collections.Counter(); ex = {}; hid = 0
    for i in np.nonzero(np.isin(G["frame"], np.unique(P["frame"])) & (G["direct"] == 0) & (G["proj"][:, 6] == 0))[0]:
        x = G[i]
        if int(x["key"]) in have: continue
        if not seen(x): hid += 1; continue
        k = int(x["key"]); n[k] += 1
        if k not in ex:
            j = int(i - np.nonzero(G["frame"] == x["frame"])[0][0]); ex[k] = (int(x["frame"]), j, int(x["pass"]), int(x["count"]), x["centre"].round(1).tolist(), "tex %08x %dx%d" % (x["tex"][0], x["tex_size"][0] >> 16, x["tex_size"][0] & 0xFFFF) if x["tex_count"] else "no tex", "amb %08x col %08x blend %x alpha %x" % (x["amb"][0], x["color"][1], x["blend"], x["alpha"]))
    return n, ex, hid
if __name__ == "__main__":
    n, ex, hid = run(sys.argv[1]); print(len(n), "meshes,", sum(n.values()), "draws;", hid, "more out of the picture")
    for k, v in sorted(n.items(), key=lambda e: ex[e[0]][:2])[:int(sys.argv[2]) if len(sys.argv) > 2 else 40]: print(v, *ex[k])
