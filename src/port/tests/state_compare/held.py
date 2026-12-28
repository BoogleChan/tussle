# held.py <out dirs>: is an item held (the fighter's item_gobj) <-> how far it is from its owner's hold joint
import sys, json, numpy as np, collections
from lib import *
for d in sys.argv[1:]:
    M = meta(d); nb = Bin(d + "/native.bin")
    nat = {(r[0], r[1], r[2]): r for r in nb.recs[1]}
    st = collections.defaultdict(lambda: [0, 0, [], []])
    for l in open(d + "/native.jsonl"):
        j = json.loads(l)
        held = {x["item"]: x for x in j["ft"] if x["item"]}
        for it in j.get("it", []):
            key = (it["kind"], it["st"])
            h = it["g"] in held
            o = it["own"]
            dist = None
            r = nat.get((j["f"], o, 0)) if o >= 0 else None
            if r is not None and (o, 0) in M:
                fl, f = nb.joints(r); hj = M[(o, 0)]["hold"]
                if hj < len(fl):
                    w = f[hj, 10:22].reshape(3, 4)[:, 3]
                    dist = float(np.hypot(w[0] - it["pos"][0], w[1] - it["pos"][1]))
            s = st[key]; s[0 if h else 1] += 1
            if dist is not None: s[2 if h else 3].append(dist)
    print(d[-6:])
    for k in sorted(st):
        s = st[k]
        print("  kind %3d state %2d: held %5d not %5d | held dist max %s | not-held dist min %s" % (k[0], k[1], s[0], s[1], "%.2f" % max(s[2]) if s[2] else "-", "%.2f" % min(s[3]) if s[3] else "-"))
