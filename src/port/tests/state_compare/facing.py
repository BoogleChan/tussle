# facing.py: where the replay's facing flips inside an action, does the model follow at once or keep the action's first?
import sys, glob, json, numpy as np, collections
from lib import *
res = collections.defaultdict(lambda: [0, 0, 0, None])
for d in sorted(glob.glob("out/Game_*")):
    try: M = meta(d)
    except Exception: continue
    fac = collections.defaultdict(dict)
    for l in open(d + "/native.jsonl"):
        j = json.loads(l)
        for x in j["ft"]: fac[(x["s"], x["fol"])][j["f"]] = (x["facing"], x["gnd"])
    for (s, fol), m in M.items():
        try: z = dict(np.load(d + "/ft_%d_%d.npz" % (s, fol)))
        except Exception: continue
        fr, act, af, ry = z["frames"], z["action"], z["af"], z["nf"][:, 0, 1]
        K = m["kind"]; start = None
        for i in range(len(fr)):
            fg = fac[(s, fol)].get(int(fr[i]))
            if fg is None: continue
            f, gnd = fg
            new = i == 0 or act[i] != act[i - 1] or fr[i] != fr[i - 1] + 1 or af[i] < af[i - 1] - 1e-3
            if new: start = f
            if f != start:
                yaw = ry[i]; r = res[(K if act[i] >= 341 else -1, int(act[i]), "ground" if gnd else "air")]
                if abs(abs(yaw) - 1.5708) > 0.02: r[2] += 1
                elif (yaw > 0) == (f > 0): r[0] += 1
                else: r[1] += 1
                if r[3] is None: r[3] = (d[-6:], int(fr[i]))
print("action: follows now / keeps the start's / in between")
for k in sorted(res): print("  %-44s %5d %5d %5d   e.g. %s" % (("kind %d " % k[0] if k[0] >= 0 else "") + aname(max(k[0], 0), k[1]) + " " + k[2], *res[k]))
