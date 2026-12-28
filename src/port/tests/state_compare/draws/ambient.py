#!/usr/bin/env python3
"""Effects missing, extra or out of place, by picture: python ambient.py <name, without .game.gxd> [all]

compare_draws.py can't pair particles one by one (the game places them at random), so it can't tell a missing effect
from another roll of the dice. This counts them instead. For each picture that particles are drawn with, in the match's
own camera: the share of frames it is seen in, how many a frame, and the middle and spread of where it is in the world.
A stage's own effects are there all the time, so one that is never started stands out at once. `***` marks a picture
whose share or number differs a lot; without `all` only those, seen in at least 2% of the frames, are listed."""
import sys
import numpy as np
import gxd

def world(a):
    """Not the world itself (neither side writes its camera down): the place in the camera's view, which both share."""
    return a["centre"]
def main_view(a):   # drawn in perspective on a large part of the picture (not the shadows', nor Fountain of Dreams' mirror)
    return (a["direct"] == 1) & (a["proj"][:, 6] == 0) & (np.abs(a["view"][:, 2]) > 200)
def load(path, frames=None):
    m = np.memmap(path, gxd.DRAW, "r"); return m
def run(base, every):
    G, P = load(base + ".game.gxd"), load(base + ".prev.gxd")
    F = np.intersect1d(np.unique(G["frame"]), np.unique(P["frame"])); n = len(F)
    G, P = [np.asarray(a[np.nonzero(np.isin(a["frame"], F) & main_view(a))[0]]) for a in (G, P)]
    key = lambda a: np.where(a["tex_count"] > 0, a["tex"][:, 0], 0); kg, kp = key(G), key(P); rows = []
    for k in set(kg.tolist()) | set(kp.tolist()):
        g, p = G[kg == k], P[kp == k]; a = []
        for d in (g, p): a.append((len(np.unique(d["frame"])) / n, len(d) / n, np.median(d["centre"], 0) if len(d) else None, d["centre"].std(0) if len(d) else None))
        s = (g if len(g) else p)[0]["tex_size"][0]; odd = max(a[0][0], a[1][0]) >= 0.02 and (abs(a[0][0] - a[1][0]) > 0.12 or not 0.6 < (a[0][1] + 0.03) / (a[1][1] + 0.03) < 1.67)
        rows.append((-max(a[0][0], a[1][0]), k, s, a, odd))
    print("%s: %d frames, particles a frame: game %.1f, preview %.1f" % (base.replace("\\", "/").split("/")[-1], n, len(G) / n, len(P) / n)); t = lambda v: "-" if v is None else "%.0f,%.0f,%.0f" % tuple(v)
    for _, k, s, a, odd in sorted(rows, key=lambda r: r[:2]):
        if odd or every: print("%s %08x %3dx%-3d | game %3.0f%% of frames %6.2f a frame at %-14s +- %-10s | preview %3.0f%% %6.2f at %-14s +- %s" % ("***" if odd else "   ", k, s >> 16, s & 0xFFFF, a[0][0] * 100, a[0][1], t(a[0][2]), t(a[0][3]), a[1][0] * 100, a[1][1], t(a[1][2]), t(a[1][3])))
if __name__ == "__main__": run(sys.argv[1], "all" in sys.argv[2:])
