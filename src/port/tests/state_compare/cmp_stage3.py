#!/usr/bin/env python3
"""cmp_stage3.py <out dir> [step]: every map group of the stage against the game's, every `step`-th frame: is it there in both,
its joints' own rotation, size and place, its hidden flags, and where its joints with meshes end up in the world.
A joint on a path has the path's point as its own place in the game (jobj.c), so those are judged in the world.
Reads only the stage's records (type 4), so it is quick. After export_native.py and the probe."""
import sys, numpy as np, collections, mmap
from lib import HDR, rot_angle_deg, euler_mtx, local_rot
def stage_recs(path):
    out = collections.defaultdict(list); f = open(path, "rb"); m = mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ); off = 0; size = len(m)
    while off < size:
        frame, typ, a, b, c, gid, label, n, *extra = HDR.unpack_from(m, off)
        if typ == 4 and n: out[(frame, c)].append((a, b, gid, n, extra, off + HDR.size))
        off += HDR.size + n * 92
    return m, out
def joints(m, rec):
    w = np.frombuffer(m, dtype="<u4", count=rec[3] * 23, offset=rec[5]).reshape(rec[3], 23)
    return w[:, 0], w[:, 1:].view("<f4")
d = sys.argv[1]; step = int(sys.argv[2]) if len(sys.argv) > 2 else 5
nm, nat = stage_recs(d + "/native.bin"); om, our = stage_recs(d + "/ours.bin")
res = collections.defaultdict(collections.Counter); ex = {}; worst = collections.defaultdict(float); which = collections.defaultdict(collections.Counter)
frames = sorted({k[0] for k in nat}); last = {k[0] for k in our}
for f in frames[::step]:
    if f not in last: continue
    for g in {k[1] for k in nat if k[0] == f} | {k[1] for k in our if k[0] == f} if False else range(-1, 256):
        N = [r for r in nat.get((f, g), []) if r[3] > 1]; U = [r for r in our.get((f, g), []) if r[1]]
        if not N and not U: continue
        c = res[g]
        N2 = [r for r in N if not joints(nm, r)[0][1] & 0x10]
        if len(N2) != len(U):
            k = "game shows %d, preview %d" % (len(N2), len(U)); c[k] += 1; ex.setdefault((g, k), f)
        for r in N2:
            same = [u for u in U if u[3] == r[3] - 1]
            if not same: continue
            nfl, nf = joints(nm, r); ofl, of = joints(om, same[0]); nfl, nf = nfl[1:], nf[1:]
            c["compared"] += 1
            ang = rot_angle_deg(local_rot(nfl, nf), euler_mtx(of[:, 0:3].astype(np.float64)))
            bad = (ang > 0.05) | (np.abs(nf[:, 4:7] - of[:, 4:7]).max(1) > 0.005 * (1 + 1e3 * (np.arange(len(nfl)) == 0)))
            tr = np.abs(nf[:, 7:10] - of[:, 7:10]).max(1); tr[0] = 0
            ws = np.abs(nf[:, [13, 17, 21]] - of[:, [13, 17, 21]]).max(1); known = (np.abs(nf[:, 10:22]).max(1) > 0) & ((nfl & 0x40) == 0)
            path = known & (ws < 0.02) & (tr > 0.01)
            bad |= (tr > 0.01) & ~path; bad |= known & (ws > 0.02)
            if bad.any():
                c["a joint off"] += 1; ex.setdefault((g, "a joint off"), f); worst[g] = max(worst[g], float(ws[known].max()) if known.any() else 0)
                for j in np.nonzero(bad)[0]: which[g][int(j)] += 1
            if ((nfl ^ ofl) & 0x10).any(): c["hidden flag differs"] += 1; ex.setdefault((g, "hidden flag differs"), f)
print("===", d.split("/")[-1])
for g in sorted(res): print("  group %d: %s first %s%s" % (g, dict(res[g]), {k[1]: v for k, v in ex.items() if k[0] == g}, " worst %.3f joints %s" % (worst[g], which[g].most_common(5)) if which[g] else ""))
