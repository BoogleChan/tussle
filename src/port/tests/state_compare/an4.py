import sys, numpy as np, collections
from lib import *
d = sys.argv[1]; M = meta(d); VERB = len(sys.argv) > 2
tot = collections.OrderedDict()
for (s, fol), m in sorted(M.items()):
    try: z = np.load(d + "/ft_%d_%d.npz" % (s, fol))
    except Exception: continue
    fr, nfl, nf, ofl, of, act, af = [z[k] for k in ("frames", "nfl", "nf", "ofl", "of", "action", "af")]
    F, J = nfl.shape
    dyn = set(sum(m["dyn"], [])); par = m["parents"]
    skip = set(dyn) | {m["hold"], m["shield"]}
    under = set()
    for j in range(J):
        p = j
        while p >= 0:
            if p in skip: under.add(j); break
            p = par[p]
    body = np.array([j for j in range(1, J) if j not in under])
    Rn, Ro = local_rot(nfl, nf), euler_mtx(of[..., 0:3].astype(np.float64))
    ang = rot_angle_deg(Rn, Ro)
    dt = np.linalg.norm(nf[..., 7:10] - of[..., 7:10], axis=-1); ds = np.abs(nf[..., 4:7] - of[..., 4:7]).max(-1)
    top_ang = ang[:, 0]; top_xy = np.linalg.norm(nf[:, 0, 7:9] - of[:, 0, 7:9], axis=-1); top_z = nf[:, 0, 9] - of[:, 0, 9]; top_s = ds[:, 0]
    la = ang[:, body].max(1); lj = body[ang[:, body].argmax(1)]
    lt = dt[:, body].max(1); ltj = body[dt[:, body].argmax(1)]; ls = ds[:, body].max(1)
    since = np.zeros(F, int)
    for i in range(1, F):
        since[i] = since[i - 1] + 1 if (act[i] == act[i - 1] and fr[i] == fr[i - 1] + 1 and af[i] >= af[i - 1] - 1e-3) else 0
    K = m["kind"]
    print("\n=== %s slot %d kind %d: %d frames" % (d.split("/")[-1], s, K, F))
    def table(name, mask, mag, jn=None, n=14):
        print("-- %s: %d frames (%.2f%%)" % (name, mask.sum(), 100 * mask.mean()))
        tot[(s, name)] = int(mask.sum())
        rows = []
        for a in np.unique(act[mask]):
            b = mask & (act == a)
            js = [(int(j), c) for j, c in collections.Counter(jn[b]).most_common(3)] if jn is not None else ""
            rows.append((b.sum(), "   %-24s %5d of %5d (first8 %4d) worst %7.2f  %s e.g. %d" % (aname(K, a), b.sum(), (act == a).sum(), (b & (since < 8)).sum(), mag[b].max(), js, fr[b][np.argmax(mag[b])])))
        for _, r in sorted(rows, key=lambda x: -x[0])[:n]: print(r)
    table("TopN depth (z) differs > 0.01", np.abs(top_z) > 0.01, np.abs(top_z), n=6)
    table("TopN x/y differs > 0.01", top_xy > 0.01, top_xy)
    table("TopN rotation differs > 1 deg", top_ang > 1, top_ang)
    table("TopN scale differs > 0.005", top_s > 0.005, top_s)
    table("body joint rotation off > 3 deg", la > 3, la, lj, n=60 if VERB else 25)
    table("body joint rotation off 0.5..3 deg", (la > 0.5) & (la <= 3), la, lj, n=10)
    table("body joint translation off > 0.05", lt > 0.05, lt, ltj, n=25)
    table("body joint scale off > 0.01", ls > 0.01, ls, body[ds[:, body].argmax(1)])
    hs = np.abs(nf[:, m["hold"], 4:7] - of[:, m["hold"], 4:7]).max(-1); ha = ang[:, m["hold"]]
    table("item-hold joint %d scale differs" % m["hold"], hs > 0.005, hs, n=3)
    table("item-hold joint %d rotation differs > 3 deg" % m["hold"], ha > 3, ha, n=12)
    sj = m["shield"]
    table("shield joint %d scale/pos differs" % sj, (ds[:, sj] > 0.01) | (dt[:, sj] > 0.05), np.maximum(ds[:, sj], dt[:, sj]), n=6)
    if dyn:
        for ch in m["dyn"]:
            c = np.array(ch[:-1]); a = ang[:, c].max(1)
            print("-- dynamic chain %s: off >5 deg %d frames (%.1f%%), >15 deg %d (%.1f%%), >30 deg %d; mean %.1f" % (ch, (a > 5).sum(), 100 * (a > 5).mean(), (a > 15).sum(), 100 * (a > 15).mean(), (a > 30).sum(), a.mean()))
    hid = ((nfl ^ ofl) & 0x10) != 0
    print("-- hidden-flag differences: %d joint-frames" % hid.sum(), collections.Counter(np.nonzero(hid)[1]).most_common(8) if hid.any() else "")
    if hid.any():
        hf = hid.any(1); print("   by action:", [(aname(K, a), c) for a, c in collections.Counter(act[hf]).most_common(10)], "e.g. frame", fr[hf][0])
    np.savez(d + "/fta_%d_%d.npz" % (s, fol), ang=ang.astype(np.float32), dt=dt.astype(np.float32), ds=ds, since=since, la=la, lj=lj, lt=lt, ltj=ltj, top_z=top_z, top_ang=top_ang, body=body)
