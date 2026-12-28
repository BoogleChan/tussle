#!/usr/bin/env python3
"""What differs, by the preview's model, the pass it is drawn in and the lights used: python passes.py <name in r/> [what] [how many] [the model]"""
import collections, sys
import numpy as np
import gxd, compare_draws as c
def run(base, what, n=12, only=""):
    G, P = gxd.load(base + ".game.gxd"), gxd.load(base + ".prev.gxd"); cnt = collections.Counter(); ex = {}
    for f in np.intersect1d(np.unique(G["frame"]), np.unique(P["frame"])):
        g, p = G[G["frame"] == f], P[P["frame"] == f]; idx = collections.defaultdict(list)
        for i in range(len(g)):
            if not g["direct"][i]: idx[int(g["key"][i])].append(i)
        for j in range(len(p)):
            cand = [] if p["direct"][j] else [i for i in idx.get(int(p["key"][j]), []) if abs(g["centre"][i] - p["centre"][j]).max() < 0.5 and (g["proj"][i][6] != 0) == (p["proj"][j][6] != 0)]
            if not cand: continue
            i = min(cand, key=lambda i: abs(g["centre"][i] - p["centre"][j]).max())
            if only and c.who_name(int(p["who"][j])) != only: continue
            d = c.diffs(g[i], p[j])
            if what in d:
                show = {"lights": lambda x: c.lights(x), "texture": lambda x: ["%08x" % t for t in x["tex"][:x["tex_count"]]], "uv": lambda x: x["uv"][:x["tex_count"]].round(3).tolist(),
                        "colour": lambda x: ["%08x" % v for v in (*x["color"][1:], *x["konst"], x["amb"][0], x["mat"][0])]}.get(what, lambda x: "%x" % x[{"alphatest": "alpha"}.get(what, what if what in x.dtype.names else "blend")])
                k = (c.who_name(int(p["who"][j])), int(p["who"][j]) if what in ("texture", "uv", "colour", "zmode", "alphatest") else 0, "game pass %d of %d" % (g["pass"][i], g["pass"].max()), str(show(g[i])), str(show(p[j])))
                cnt[k] += 1; ex.setdefault(k, (int(f), i, j))
    for k, v in cnt.most_common(n): print("%5d %s %s\n      game %s\n      ours %s" % (v, k[:3], ex[k], k[3], k[4]))
if __name__ == "__main__": run(sys.argv[1], sys.argv[2], int(sys.argv[3]) if len(sys.argv) > 3 else 12, sys.argv[4] if len(sys.argv) > 4 else "")
