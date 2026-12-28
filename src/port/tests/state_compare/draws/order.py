#!/usr/bin/env python3
"""The order a frame is drawn in, the game's and the preview's, as runs of the preview's model names and passes
(o solid, e cut-out: blended with depth written, x see-through): python order.py <name in r/> [frame]"""
import collections, sys
import numpy as np
import gxd, compare_draws as c
def kind(d): return "o" if not d["blend"] & 1 else "e" if d["zmode"] >> 4 & 1 else "x"
def run(base, f=None):
    G, P = gxd.load(base + ".game.gxd"), gxd.load(base + ".prev.gxd"); fs = np.intersect1d(np.unique(G["frame"]), np.unique(P["frame"])); f = int(f) if f else int(fs[len(fs) // 2])
    g, p = G[G["frame"] == f], P[P["frame"] == f]; names = {}
    for x in p: names[(int(x["key"]) if not x["direct"] else ("t", int(x["tex"][0])))] = c.who_name(int(x["who"])) + ("%d" % (int(x["who"]) % 100000) if 500000 <= x["who"] < 600000 else "")
    for label, a in (("game", g), ("preview", p)):
        out = []; 
        for x in a:
            if x["pass"] != a["pass"].max() or x["proj"][6]: continue
            n = names.get(int(x["key"]) if not x["direct"] else ("t", int(x["tex"][0])))
            if n is None or not x["direct"] and (x["box"][3:] - x["box"][:3]).max() < 1e-4: continue
            k = (kind(x), n)
            if out and out[-1][0] == k: out[-1][1] += 1
            else: out.append([k, 1])
        print(label, f, " | ".join("%s %s %d" % (*k, n) for k, n in out)[:1900])
if __name__ == "__main__": run(*sys.argv[1:])
