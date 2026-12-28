# trans.py: pose-off frames in the first frames after an action change, by (action before -> action), over all logs
import glob, numpy as np, collections
from lib import *
tot = collections.Counter(); runs = collections.Counter(); ex = {}; allruns = collections.Counter()
for d in sorted(glob.glob("out/Game_*")):
    try: M = meta(d)
    except Exception: continue
    for (s, fol), m in M.items():
        try: z = dict(np.load(d + "/ft_%d_%d.npz" % (s, fol))); a = dict(np.load(d + "/fta_%d_%d.npz" % (s, fol)))
        except Exception: continue
        act, fr, since, la = z["action"], z["frames"], a["since"], a["la"]
        K = m["kind"]
        gen = lambda x: aname(K, x) if x < 341 else "own"
        i = 0; n = len(fr)
        while i < n:
            if since[i] == 0 and i > 0 and fr[i] == fr[i - 1] + 1:
                j = i
                while j + 1 < n and since[j + 1] > 0 and since[j + 1] < 12: j += 1
                key = (gen(act[i - 1]), gen(act[i]))
                bad = int((la[i:j + 1] > 3).sum())
                allruns[key] += 1
                if bad: tot[key] += bad; runs[key] += 1; ex.setdefault(key, (d[-6:], s, int(fr[i]), float(la[i:j + 1].max())))
                i = j + 1
            else: i += 1
print("total off frames in first 12:", sum(tot.values()))
for k, v in tot.most_common(45): print("%5d frames in %4d of %4d changes  %-22s -> %-22s e.g. %s" % (v, runs[k], allruns[k], k[0], k[1], ex[k]))
