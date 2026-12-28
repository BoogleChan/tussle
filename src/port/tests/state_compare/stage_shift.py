#!/usr/bin/env python3
"""stage_shift.py <out dir> ...: for each map group of a stage whose joints differ from the game's, how many frames
apart the two run (the shift that fits best), and which joints are still off at that shift. After export_native.py
and the probe, like cmp_stage2.py."""
import sys, numpy as np, collections
from lib import *
for d in sys.argv[1:]:
    nb, ob = Bin(d + "/native.bin"), Bin(d + "/ours.bin")
    nat = collections.defaultdict(dict); our = collections.defaultdict(dict)
    for r in nb.recs.get(4, []):
        if r[6] > 1: nat[r[3]][r[0]] = r
    for r in ob.recs.get(4, []): our[r[3]][r[0]] = r
    print("===", d.split("/")[-1])
    for g in sorted(set(nat) & set(our)):
        fr = sorted(set(nat[g]) & set(our[g]))
        if len(fr) < 100 or nat[g][fr[0]][6] != our[g][fr[0]][6] + 1: continue
        pick = fr[60:-60:max(1, len(fr) // 80)]
        def off(f, k):
            if f + k not in our[g]: return None
            nfl, nf = nb.joints(nat[g][f]); ofl, of = ob.joints(our[g][f + k]); nfl, nf = nfl[1:], nf[1:]
            a = rot_angle_deg(local_rot(nfl, nf), euler_mtx(of[:, 0:3].astype(np.float64)))
            return np.maximum(a / 0.05, np.maximum(np.abs(nf[:, 7:10] - of[:, 7:10]).max(1) / 0.01 * (np.arange(len(nfl)) > 0), np.abs(nf[:, 4:7] - of[:, 4:7]).max(1) / 0.005 * (np.arange(len(nfl)) > 0)))
        best = None
        for k in range(-3, 4):
            v = [off(f, k) for f in pick]; v = [x for x in v if x is not None]
            bad = np.array(v) > 1.0
            s = (bad.any(1).mean(), k, collections.Counter(np.nonzero(bad)[1].tolist()).most_common(6))
            if best is None or s[0] < best[0]: best = s
            if k == 0: zero = s
        print("  group %d: off on %.0f%% of frames as it is %s; best %+d frames: %.0f%% %s" % (g, zero[0] * 100, zero[2], best[1], best[0] * 100, best[2]))
