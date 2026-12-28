import sys, json, collections
from lib import *
d, name = sys.argv[1], sys.argv[2]; keys = sys.argv[3].split(",")
nj, oj = load_jsonl(d + "/native.jsonl"), load_jsonl(d + "/ours.jsonl"); M = meta(d); kinds = {s: m["kind"] for (s, f), m in M.items()}
for key in keys:
    runs = []; cur = None
    for f in sorted(nj):
        a, b = nj[f][name].get(key, 0), oj[f][name].get(key, 0)
        if a != b:
            if cur and f == cur[1] + 1: cur[1] = f; cur[2] += a; cur[3] += b
            else:
                cur = [f, f, a, b]; runs.append(cur)
    c = collections.Counter()
    for r in runs:
        acts = tuple(aname(kinds[x["s"]], x["a"]) for x in nj[r[0]]["ft"]); c[acts] += 1
    print("%s %s: %d runs where counts differ; first runs (start-end native/ours totals): %s" % (name, key, len(runs), " ".join("%d-%d(%d/%d)" % tuple(r) for r in runs[:10])))
    print("    fighters' actions when a run starts:", c.most_common(8))
