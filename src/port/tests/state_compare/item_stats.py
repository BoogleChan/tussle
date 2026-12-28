import sys, json, collections, numpy as np
sys.path.insert(0, sys.path[0]); from lib import *
for d in sys.argv[1:]:
    nb = Bin(d + "/native.bin"); nj = load_jsonl(d + "/native.jsonl")
    recs = {(r[0], r[4]): r for r in nb.recs.get(2, [])}
    S = collections.defaultdict(lambda: collections.Counter())
    R = collections.defaultdict(list)
    for f in sorted(nj):
        for it in nj[f]["it"]:
            k = (it["kind"], it["st"]); s = S[k]
            s["n"] += 1
            if it["fl"] & 0x1000: s["held part %d" % it["part"]] += 1
            if it["fl"] & 0x40: s["facingflag"] += 1
            s["anim %d" % it["anim"]] += 1
            r = recs.get((f, it["g"]))
            if r is None: s["nojoints"] += 1; continue
            fl, jf = nb.joints(r)
            if (fl & 0x10).all(): s["allhidden"] += 1
            w = jf[0, 10:].reshape(3, 4).astype(np.float64)
            if fl[0] & 0x40: continue
            sc = np.linalg.norm(w[:, :3], axis=0); Rm = w[:, :3] / np.maximum(sc, 1e-9)
            a = np.pi / 2 * it["facing"]
            Ry = np.array([[np.cos(a), 0, np.sin(a)], [0, 1, 0], [-np.sin(a), 0, np.cos(a)]])
            R[k].append((rot_angle_deg(Rm, Ry), float(sc.mean()) / max(it["scl"], 1e-6), float(np.linalg.norm(w[:2, 3] - np.array(it["pos"][:2]))), tuple(np.round(jf[0, 0:3], 3))))
    print("=====", d)
    for k in sorted(S):
        r = R[k]
        extra = ""
        if r:
            ang = np.array([x[0] for x in r]); scl = np.array([x[1] for x in r]); dp = np.array([x[2] for x in r])
            extra = "rootrot-vs-facing med %.1f max %.1f | scale/scl med %.3f | rootpos-itempos med %.2f max %.2f | rot0 %s" % (np.median(ang), ang.max(), np.median(scl), np.median(dp), dp.max(), r[len(r)//2][3])
        print(hex(k[0]), k[1], dict(S[k]), extra)
