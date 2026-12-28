import sys, numpy as np, collections
from lib import *
d = sys.argv[1]; L = d.split("/")[-1]
nb, ob = Bin(d + "/native.bin"), Bin(d + "/ours.bin")
nat = collections.defaultdict(dict); our = collections.defaultdict(dict)
for r in nb.recs.get(4, []):
    if r[6] > 1: nat[r[0]][r[3]] = r          # by map group
for r in ob.recs.get(4, []): our[r[0]][r[3]] = r
res = collections.defaultdict(lambda: collections.Counter()); ex = {}
for f in sorted(nat):
    for g in set(nat[f]) | set(our[f]):
        n = nat[f].get(g); o = our[f].get(g); c = res[g]
        if n is None:
            if o[2]: c["shown by the preview, not there in the game"] += 1; ex.setdefault((g, "extra"), f)
            continue
        nfl, nf = nb.joints(n); nfl, nf = nfl[1:], nf[1:]
        nhid = bool(nfl[0] & 0x10) or bool((nfl[-1] & 0x10) and g == 3)
        if o is None or not o[2]:
            if not nhid: c["there in the game, not shown by the preview"] += 1; ex.setdefault((g, "missing"), f)
            else: c["hidden in both"] += 1
            continue
        if nhid: c["hidden in the game, shown by the preview"] += 1; ex.setdefault((g, "hid"), f); continue
        c["shown by both"] += 1
        ofl, of = ob.joints(o)
        if len(ofl) != len(nfl): c["joint count differs"] += 1; continue
        ang = rot_angle_deg(local_rot(nfl, nf), euler_mtx(of[:, 0:3].astype(np.float64)))
        dt = np.abs(nf[1:, 7:10] - of[1:, 7:10]).max() if len(nfl) > 1 else 0; ds = np.abs(nf[1:, 4:7] - of[1:, 4:7]).max() if len(nfl) > 1 else 0
        if ang.max() > 0.05 or dt > 0.01 or ds > 0.005: c["a joint off"] += 1; ex.setdefault((g, "joint"), (f, round(float(ang.max()), 2), int(ang.argmax())))
        if (((nfl ^ ofl) & 0x10) != 0).any(): c["hidden flag differs"] += 1; ex.setdefault((g, "hflag"), f)
        no = (n[7][0] > 0, tuple(int(x) for x in n[7][1:5]) if n[7][0] > 0 else None); oo = (o[7][0] > 0, tuple(int(x) for x in o[7][1:5]) if o[7][0] > 0 else None)
        if no != oo: c["overlay differs"] += 1; ex.setdefault((g, "overlay"), (f, no, oo))
        elif no[0]: c["overlay same"] += 1
print("=== %s stage by map group" % L)
for g in sorted(res): print("  group %d: %s %s" % (g, dict(res[g]), {k[1]: v for k, v in ex.items() if k[0] == g}))
