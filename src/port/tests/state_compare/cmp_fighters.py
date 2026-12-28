import sys, os, numpy as np, collections
from lib import *
d = sys.argv[1]
import os, glob
ob = Bin(d + "/ours.bin")
if not os.path.exists(d + "/native.bin"):
    # Re-run against the native side kept in the ft_*.npz of an earlier run (the native .bin is not kept: disk space).
    our = {(r[0], r[1], r[2]): r for r in ob.recs[1]}
    for p in sorted(glob.glob(d + "/ft_*_*.npz")):
        s = tuple(int(x) for x in p[:-4].split("_")[-2:]); z = dict(np.load(p))
        keep = np.array([(int(f), s[0], s[1]) in our and our[(int(f), s[0], s[1])][6] == z["nf"].shape[1] for f in z["frames"]], bool)
        for k in ("frames", "nfl", "nf", "action", "af"): z[k] = z[k][keep]
        F, o0 = z["nf"].shape[:2]; ofl = np.empty((F, o0), np.uint32); of = np.empty((F, o0, 22), np.float32)
        for i, f in enumerate(z["frames"]): ofl[i], of[i] = ob.joints(our[(int(f), s[0], s[1])])
        z["ofl"], z["of"] = ofl, of
        print("slot", s, "frames", F, "(native from the earlier run)", "dropped", int((~keep).sum()))
        if (~keep).sum() > 50:
            # A probe run cut short (a full disk): never save the native side over with fewer frames.
            print("INCOMPLETE: ours.bin is missing frames; ft npz left as it was"); sys.exit(1)
        np.savez_compressed(p[:-4] + ".tmp.npz", **z); os.replace(p[:-4] + ".tmp.npz", p)
    sys.exit(0)
nb = Bin(d + "/native.bin")
EXTRA = extra_bones()
nj, oj = load_jsonl(d + "/native.jsonl"), load_jsonl(d + "/ours.jsonl")
nat = {(r[0], r[1], r[2]): r for r in nb.recs[1]}
our = {(r[0], r[1], r[2]): r for r in ob.recs[1]}
print("native fighter records", len(nat), "ours", len(our))
only_n = [k for k in nat if k not in our]; only_o = [k for k in our if k not in nat]
print("native only:", len(only_n), "ours only:", len(only_o))
# native-only: by action and whether the game hides it
c = collections.Counter()
for k in only_n:
    ft = [x for x in nj[k[0]]["ft"] if x["s"] == k[1] and x["fol"] == k[2]][0]
    c[(ft["a"], bytes.fromhex(ft["fl"])[6] >> 7)] += 1
print("native-only by (action, invisible):", sorted(c.items()))
slots = sorted({(k[1], k[2]) for k in nat})
for s in slots:
    keys = sorted(k for k in nat if k in our and (k[1], k[2]) == s)
    if not keys: print("slot", s, "not in ours"); continue
    n0 = nat[keys[0]][6]; o0 = our[keys[0]][6]; kind = nat[keys[0]][3]
    # The bones the game adds inside the skeleton (Link's shield bone, Kirby's hat bones) are left out.
    extra = EXTRA.get(kind, [])
    def keep_of(n):
        if n == o0: return None
        drop = [b for b in extra if b < n]
        if len(drop) != n - o0: return False   # (Kirby with a hat: which of its bones are there is not known; left out)
        return np.array([j for j in range(n) if j not in drop]) if n - len(drop) == o0 else False
    keys = [k for k in keys if keep_of(nat[k][6]) is not False and our[k][6] == o0]
    print("slot", s, "frames", len(keys), "joints native", n0, "ours", o0, "extra bones", extra)
    if not keys: continue
    F = len(keys)
    nfl = np.empty((F, o0), np.uint32); nf = np.empty((F, o0, 22), np.float32); ofl = np.empty_like(nfl); of = np.empty_like(nf)
    for i, k in enumerate(keys):
        a, b = nb.joints(nat[k]); keep = keep_of(nat[k][6])
        if keep is not None: a, b = a[keep], b[keep]
        nfl[i], nf[i] = a, b; ofl[i], of[i] = ob.joints(our[k])
    np.savez_compressed(d + "/ft_%d_%d.tmp.npz" % s, frames=np.array([k[0] for k in keys]), nfl=nfl, nf=nf, ofl=ofl, of=of,
             action=np.array([nat[k][5] for k in keys]), af=np.array([nat[k][7][0] for k in keys]))
    os.replace(d + "/ft_%d_%d.tmp.npz" % s, d + "/ft_%d_%d.npz" % s)
