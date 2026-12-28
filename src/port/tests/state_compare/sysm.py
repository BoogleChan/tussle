# sysm.py <out dirs>: per fighter, the actions whose body pose is off beyond the first frames after a change
import sys, numpy as np, collections
from lib import *
for d in sys.argv[1:]:
    M = meta(d)
    for (s, fol), m in sorted(M.items()):
        try: z = dict(np.load(d + "/ft_%d_%d.npz" % (s, fol))); a = dict(np.load(d + "/fta_%d_%d.npz" % (s, fol)))
        except Exception as e: print(d[-6:], s, fol, "no data"); continue
        act, fr = z["action"], z["frames"]; K = m["kind"]
        la, lj, lt, since, ltj = a["la"], a["lj"], a["lt"], a["since"], a["ltj"]
        bad = (la > 3) | (lt > 0.05)
        late = bad & (since >= 8)
        tr = np.abs(a["top_ang"]) > 1
        print("\n## %s slot %d fol %d kind %d: %d frames; off %d (%.1f%%), of them past the first 8 frames of an action: %d; TopN turn %d" % (d[-6:], s, fol, K, len(fr), bad.sum(), 100 * bad.mean(), late.sum(), tr.sum()))
        rows = []
        for x in np.unique(act[late]):
            b = late & (act == x)
            rows.append((b.sum(), "   %-26s %5d of %5d  worst %6.1f deg %5.2f u  rot j %s pos j %s e.g. %d" % (aname(K, x), b.sum(), (act == x).sum(), la[b].max(), lt[b].max(), [(int(j), c) for j, c in collections.Counter(lj[b & (la > 3)]).most_common(2)], [(int(j), c) for j, c in collections.Counter(ltj[b & (lt > 0.05)]).most_common(2)], fr[b][0])))
        for _, r in sorted(rows, key=lambda t: -t[0])[:9]: print(r)
        rows = []
        for x in np.unique(act[tr]):
            b = tr & (act == x); rows.append((b.sum(), "   turn %-22s %5d of %5d worst %6.1f e.g. %d" % (aname(K, x), b.sum(), (act == x).sum(), np.abs(a["top_ang"][b]).max(), fr[b][0])))
        for _, r in sorted(rows, key=lambda t: -t[0])[:4]: print(r)
