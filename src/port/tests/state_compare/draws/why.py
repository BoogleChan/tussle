#!/usr/bin/env python3
"""Groups one kind of difference by model and mesh, with an example for show.py:
python why.py <folder/name> <what: colour|texture|zmode|uv|wrap|alpha|blend|lights|place> [rows]"""
import collections, sys
import numpy as np
import gxd, compare_draws as c
def main(base, what, rows=12):
    G, P = gxd.load(base + ".game.gxd"), gxd.load(base + ".prev.gxd"); cnt = collections.Counter(); ex = {}; worst = {}
    for f in np.intersect1d(np.unique(G["frame"]), np.unique(P["frame"])):
        g, p = G[G["frame"] == f], P[P["frame"] == f]; idx = collections.defaultdict(list)
        for i in range(len(g)):
            if not g["direct"][i]: idx[int(g["key"][i])].append(i)
        gb, pb = np.concatenate([g["box"], g["centre"]], 1), np.concatenate([p["box"], p["centre"]], 1)
        for j in range(len(p)):
            who = c.who_name(int(p["who"][j]))
            if p["direct"][j] or who == "shadow": continue
            ca = idx.get(int(p["key"][j]))
            if not ca: continue
            d = np.abs(gb[ca] - pb[j]).max(1); k = len(d) - 1 - int(np.argmin(d[::-1])); i = ca[k]
            if what == "place":
                if d[k] < .1: continue
            elif d[k] > 1 or what not in c.diffs(g[i], p[j]): continue
            n = who + (str(int(p["who"][j]) - 500000) if 500000 <= p["who"][j] < 600000 else str(int(p["who"][j])) if 400000 <= p["who"][j] < 500000 else "")
            key = (n, "%08x" % (int(p["key"][j]) & 0xffffffff)); cnt[key] += 1; worst[key] = max(worst.get(key, 0), float(d[k])); ex.setdefault(key, []).append((int(f), i, j))
    for k, n in cnt.most_common(rows): print("%5d %-22s %s  place %.3f  frames %d..%d  %s" % (n, *k, worst[k], ex[k][0][0], ex[k][-1][0], ex[k][len(ex[k]) // 2]))
if __name__ == "__main__": main(sys.argv[1], sys.argv[2], int(sys.argv[3]) if len(sys.argv) > 3 else 12)
