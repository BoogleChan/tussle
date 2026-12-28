import sys, numpy as np, collections
from lib import *
d = sys.argv[1]; L = d.split("/")[-1]
nb, ob = Bin(d + "/native.bin"), Bin(d + "/ours.bin")
nat = collections.defaultdict(list); our = collections.defaultdict(list)
for r in nb.recs.get(4, []): nat[r[0]].append(r)
for r in ob.recs.get(4, []): our[r[0]].append(r)
frames = sorted(nat)
last = None; ch = []
for f in frames:
    sig = tuple((r[6], r[4]) for r in nat[f] if r[6] > 1)
    if sig != last: ch.append("%d:%s" % (f, [s[0] for s in sig])); last = sig
print("=== %s stage: native stage objects with joints (joint counts) change at: %s" % (L, " ".join(ch[:16])))
print("   ours: parts", [r[6] for r in our[frames[0]]])
# joint-by-joint, parts matched by joint count (first match)
res = collections.defaultdict(lambda: [0, 0, 0.0, 0.0, 0.0, None, collections.Counter(), 0, 0])
for f in frames:
    used = set()
    for o in our.get(f, []):
        m = [r for r in nat[f] if r[6] == o[6] + 1 and r[4] not in used]
        key = (o[1], o[6])
        if not m: res[key][7] += 1; continue
        n = m[0]; used.add(n[4])
        nfl, nf = nb.joints(n); ofl, of = ob.joints(o)
        if f == frames[0]: print("      native joint0 srt", np.round(nf[0, :10], 3), "flags %x" % nfl[0], "| native j1", np.round(nf[1, :10], 2), "| ours j0", np.round(of[0, :10], 2))
        nfl, nf = nfl[1:], nf[1:]
        ang = rot_angle_deg(local_rot(nfl, nf), euler_mtx(of[:, 0:3].astype(np.float64)))
        dt = np.abs(nf[:, 7:10] - of[:, 7:10]).max(1); ds = np.abs(nf[:, 4:7] - of[:, 4:7]).max(1); hid = ((nfl ^ ofl) & 0x10) != 0
        r = res[key]; r[0] += 1
        bad = (ang > 0.5) | (dt > 0.02) | (ds > 0.01)
        if bad.any() or hid.any():
            r[1] += 1; r[2] = max(r[2], float(ang.max())); r[3] = max(r[3], float(dt.max())); r[4] = max(r[4], float(ds.max()))
            if r[5] is None: r[5] = f
            for j in np.nonzero(bad)[0]: r[6][int(j)] += 1
            r[8] += int(hid.sum())
for key, r in sorted(res.items()):
    print("   our part %d (%d joints): compared %d frames, no native object of that size on %d; frames with a joint off: %d (max %.1f deg, trans %.3f, scale %.3f; first at %s; joints %s; hidden-flag diffs %d)" % (key[0], key[1], r[0], r[7], r[1], r[2], r[3], r[4], r[5], r[6].most_common(6), r[8]))
