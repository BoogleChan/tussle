import sys, json, collections, numpy as np
from lib import *
d = sys.argv[1]; L = d.split("/")[-1]
nb, ob = Bin(d + "/native.bin"), Bin(d + "/ours.bin")
nj, oj = load_jsonl(d + "/native.jsonl"), load_jsonl(d + "/ours.jsonl")
NI = collections.defaultdict(list); OD = collections.defaultdict(list)
for r in nb.recs.get(2, []): NI[r[0]].append(r)
for r in ob.recs.get(6, []):
    if r[5] >= 100000: OD[r[0]].append(r)
def our_kinds(label):
    if label < 200000: return label - 100000
    return label   # a character's article
# native kinds seen
st = collections.defaultdict(lambda: collections.Counter()); ex = {}
D = collections.defaultdict(lambda: {"pos": [], "ang": [], "scl": [], "jang": [], "hid": 0, "n": 0})
for f in sorted(nj):
    nat = NI.get(f, []); our = OD.get(f, []); used = set()
    for it in nj[f]["it"]:
        if it["nj"] == 0: st[it["kind"]]["frames without a model (native)"] += 1
    for n in nat:
        kind, state = n[1], n[2]
        nfl, nf = nb.joints(n)
        s = st[kind]; s["native frames"] += 1
        allhid = bool((nfl & 0x10).all())
        if allhid: s["native all joints hidden"] += 1
        wn = nf[0, 10:].reshape(3, 4).astype(np.float64); clean = not (nfl[0] & 0x40)
        npos = wn[:, 3] if clean else np.array(n[7][0:3])
        best = None
        for i, o in enumerate(our):
            if i in used: continue
            lab = o[5]
            if lab >= 300000: continue
            if lab < 200000 and lab - 100000 != kind: continue
            if lab >= 200000 and (kind < 0x2B or len(ob.joints(o)[0]) != len(nfl)): continue
            dist = float(np.linalg.norm(np.array(o[7][0:3]) - npos))
            if best is None or dist < best[0]: best = (dist, i)
        same_kind = sum(1 for m in nat if m[1] == kind)
        if best is None or (best[0] > 8 and (clean or same_kind > 1)):
            if not allhid: s["shown by the game, not drawn by the preview"] += 1; ex.setdefault((kind, "missing"), (f, state))
            continue
        used.add(best[1]); o = our[best[1]]
        if allhid: s["hidden in the game, drawn by the preview"] += 1; ex.setdefault((kind, "extra"), (f, state)); continue
        s["drawn by both"] += 1
        ofl, of = ob.joints(o); wo = of[0, 10:].reshape(3, 4).astype(np.float64)
        key = (kind, state); e = D[key]; e["n"] += 1
        if clean:
            sn = np.linalg.norm(wn[:, :3], axis=0); so = np.linalg.norm(wo[:, :3], axis=0)
            Rn = wn[:, :3] / np.maximum(sn, 1e-9); Ro = wo[:, :3] / np.maximum(so, 1e-9)
            e["pos"].append(best[0]); e["ang"].append(float(rot_angle_deg(Rn, Ro))); e["scl"].append(float((so / np.maximum(sn, 1e-9)).mean()))
            if (best[0] > 0.3 or e["ang"][-1] > 5 or abs(e["scl"][-1] - 1) > 0.03): ex.setdefault((key, "root"), (f, round(best[0], 2), round(e["ang"][-1], 1), round(e["scl"][-1], 3)))
        if len(nfl) == len(ofl) and len(nfl) > 1:
            a = rot_angle_deg(local_rot(nfl[1:], nf[1:]), euler_mtx(of[1:, :3].astype(np.float64)))
            dsc = np.abs(nf[1:, 4:7] - of[1:, 4:7]).max(); dtr = np.abs(nf[1:, 7:10] - of[1:, 7:10]).max()
            e["jang"].append(max(float(a.max()), 50 * float(dsc), 50 * float(dtr)))
            e["hid"] += int((((nfl ^ ofl) & 0x10) != 0).any())
        elif len(nfl) != len(ofl): s["joint count differs (native %d, ours %d)" % (len(nfl), len(ofl))] += 1
    for i, o in enumerate(our):
        if i not in used and o[5] < 300000: st[our_kinds(o[5])]["drawn by the preview with no game item near"] += 1; ex.setdefault((our_kinds(o[5]), "ours only"), (f,))
print("=== %s items" % L)
for kind in sorted(st): print("  item kind %s: %s" % (kind, dict(st[kind])), {k[1]: v for k, v in ex.items() if k[0] == kind})
print("  where both draw it, by (kind, state): frames, root off (pos >0.3 | turn >5deg | size >3%), joints off (>5deg or 0.1 units), hidden-flag differs")
for key in sorted(D):
    e = D[key]; p = np.array(e["pos"]); a = np.array(e["ang"]); sc = np.array(e["scl"]); ja = np.array(e["jang"])
    if not e["n"]: continue
    print("   %s: %5d fr | root pos>0.3: %4d (max %.2f) turn>5: %4d (max %.0f) size: %4d (median ratio %.3f) | joints off %4d (max %.0f) | hidden %d | e.g. %s" % (key, e["n"], (p > 0.3).sum(), p.max() if len(p) else 0, (a > 5).sum(), a.max() if len(a) else 0, (np.abs(sc - 1) > 0.03).sum(), np.median(sc) if len(sc) else 1, (ja > 5).sum() if len(ja) else 0, ja.max() if len(ja) else 0, e["hid"], ex.get((key, "root"))))
