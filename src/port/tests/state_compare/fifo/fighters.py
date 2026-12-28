# fighters.py <rec.pkl> <prev.pkl> <off> <who>: the fighter's draws whose matrices differ, by mesh:
# frames off, the worst error, how many matrices it uses, which slots differ, and when.
import pickle, sys, collections
R = dict(pickle.load(open(sys.argv[1], "rb"))); P = dict(pickle.load(open(sys.argv[2], "rb"))); off = int(sys.argv[3]); who = int(sys.argv[4])
def merr(x, y):
    if x["m"].keys() != y["m"].keys(): return 99.0, None
    e = {i: max(abs(u - v) for u, v in zip(x["m"][i], y["m"][i])) for i in x["m"]}
    return max(e.values()), e
G = collections.defaultdict(list); total = collections.Counter()
for r, rd in sorted(R.items()):
    p = r - off
    if p not in P: continue
    byk = collections.defaultdict(list)
    for y in P[p]:
        if y["who"] == who: byk[y["key"]].append(y)
    used = set()
    for x in rd:
        c = [y for y in byk.get(x["key"], []) if id(y) not in used]
        if not c: continue
        y = min(c, key=lambda q: merr(x, q)[0]); used.add(id(y))
        e, per = merr(x, y)
        total[x["key"]] += 1
        if e >= 0.1:
            rot = max(max(abs(u - v) for k2, (u, v) in enumerate(zip(x["m"][i], y["m"][i])) if k2 % 4 != 3) for i in x["m"]) if per else 9
            G[x["key"]].append((r, e, rot, len(x["m"]), sorted(i for i in per if per[i] >= 0.1) if per else None))
print("mesh          frames-off/drawn  worst  worst-rot  matrices  slots-off  frames")
for k, v in sorted(G.items(), key=lambda kv: -len(kv[1]))[:30]:
    fr = sorted(set(t[0] for t in v))
    runs = []; s = fr[0]; prev = fr[0]
    for f in fr[1:] + [None]:
        if f is None or f != prev + 1: runs.append("%d-%d" % (s, prev) if s != prev else str(s)); s = f
        prev = f if f is not None else prev
    print("%s %5d/%-5d %7.3f %7.3f %6d  %-12s %s" % (k, len(v), total[k], max(t[1] for t in v), max(t[2] for t in v), v[0][3], str(v[0][4])[:12], ",".join(runs)[:70]))
