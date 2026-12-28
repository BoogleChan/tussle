#!/usr/bin/env python3
"""One matched pair in full: python show.py <folder/name> <frame> <game draw> <preview draw>  (compare_draws.py's examples)."""
import sys
import numpy as np
import gxd, tev
np.set_printoptions(precision=3, suppress=True, linewidth=200)
B = sys.argv[1]; G, P = gxd.load(B + ".game.gxd"), gxd.load(B + ".prev.gxd"); f, i, j = map(int, sys.argv[2:5])
x, y = G[G["frame"] == f][i], P[P["frame"] == f][j]
def hx(v): return " ".join("%08x" % int(q) for q in np.ravel(v))
for k in gxd.DRAW.names:
    a, b = x[k], y[k]
    if np.array_equal(a, b): continue
    if k == "stage":
        for w, d in (("game", x), ("ours", y)): print("  stages", w, [hx(s) for s in d[k][:(int(d["gen"]) >> 10 & 15) + 1]])
    elif np.asarray(a).dtype.kind == "f": print("  %s\n    game %s\n    ours %s" % (k, np.ravel(a), np.ravel(b)))
    else: print("  %-11s game %s | ours %s" % (k, hx(a), hx(b)))
print("  colour game\n%s\n  ours\n%s" % (tev.colour(x).round(1)[:3], tev.colour(y).round(1)[:3]))
