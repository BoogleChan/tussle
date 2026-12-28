import sys, json, collections, numpy as np
from lib import *
d = sys.argv[1]; L = d.split("/")[-1]; N = int(sys.argv[2]) if len(sys.argv) > 2 else 14
nj, oj = load_jsonl(d + "/native.jsonl"), load_jsonl(d + "/ours.jsonl")
M = meta(d); kinds = {s: m["kind"] for (s, f), m in M.items()}
ob = Bin(d + "/ours.bin"); gn = {}
for r in ob.recs.get(6, []): gn.setdefault(r[5], r[6])
def acts(f): return {x["s"]: aname(kinds[x["s"]], x["a"]) for x in nj[f]["ft"]}
nat_inst = {}; our_inst = {}   # native by gobj-run, ours by (gfx, par, first frame)
okeys = {}
tn = to = tm = 0
for f in sorted(nj):
    ne = nj[f]["ef"]; oe = [e for e in oj[f]["ef"]]
    used = set()
    # ours instance keys: follow by (gfx, par, t - frame)
    ok = [(e["gfx"], e["par"], round(f - e["t"])) for e in oe]
    for e in ne:
        key = (e["g"], f - 0)   # resolved below by continuity
        inst = nat_inst.get(e["g"])
        if inst is None or inst["last"] != f - 1:
            inst = {"first": f, "last": f, "nj": e["nj"], "own": e["own"], "life": e["life"], "matched": 0, "frames": 0, "gfx": collections.Counter(), "pos": e["w"], "id": len(nat_inst)}
            nat_inst[e["g"]] = inst; nat_inst[("done", len(nat_inst), e["g"], f)] = inst
        inst["last"] = f; inst["frames"] += 1; tn += 1
        best = None
        for i, o in enumerate(oe):
            if i in used or gn.get(o["gfx"]) != e["nj"]: continue
            dist = np.hypot(o["pos"][0] - e["w"][0], o["pos"][1] - e["w"][1])
            if o["att"] >= 0 or e["att"]: dist = min(dist, 6.0) if (o["par"] >= 0) else dist
            if dist <= 6.0 and (best is None or dist < best[0]): best = (dist, i)
        if best: used.add(best[1]); inst["matched"] += 1; inst["gfx"][oe[best[1]]["gfx"]] += 1; tm += 1
    for i, o in enumerate(oe):
        to += 1
        k = ok[i]; inst = our_inst.setdefault(k, {"first": f, "frames": 0, "matched": 0, "gfx": o["gfx"], "par": o["par"]})
        inst["frames"] += 1; inst["matched"] += i in used
insts = [v for k, v in nat_inst.items() if isinstance(k, tuple)]
print("=== %s effect models: native %d instances / %d model-frames; ours %d instances / %d model-frames; matched model-frames %d (%.1f%% of native, %.1f%% of ours)" % (L, len(insts), tn, len(our_inst), to, tm, 100.0 * tm / max(1, tn), 100.0 * tm / max(1, to)))
miss = collections.defaultdict(lambda: [0, 0, []]); 
for v in insts:
    if v["matched"] >= 0.5 * v["frames"]: continue
    a = acts(v["first"])
    key = (v["nj"], v["life"], "own:" + (a.get(v["own"], "?") if v["own"] >= 0 else "none"))
    m = miss[key]; m[0] += 1; m[1] += v["frames"] - v["matched"]; m[2].append(v["first"])
print("-- native effect models the preview does not show (joints, lifetime, owner's action when it appears): %d instances, %d model-frames" % (sum(m[0] for m in miss.values()), sum(m[1] for m in miss.values())))
for k, m in sorted(miss.items(), key=lambda x: -x[1][1])[:N]: print("   %4d fr %3d inst  nj %-3d life %-4d %-34s frames %s  (our gfx with that joint count: %s)" % (m[1], m[0], k[0], k[1], k[2], m[2][:4], [g for g, n in gn.items() if n == k[0] and g < 100000][:6]))
extra = collections.defaultdict(lambda: [0, 0, []])
for k, v in our_inst.items():
    if v["matched"] >= 0.5 * v["frames"]: continue
    a = acts(v["first"]) if v["first"] in nj else {}
    par = v["par"]; pa = "none"
    if par >= 0:
        slots = sorted(kinds); pa = a.get(slots[par] if par < len(slots) else -1, "?")
    e = extra[(v["gfx"], "own:" + pa)]; e[0] += 1; e[1] += v["frames"] - v["matched"]; e[2].append(v["first"])
print("-- effect models the preview shows that the game does not: %d instances, %d model-frames" % (sum(m[0] for m in extra.values()), sum(m[1] for m in extra.values())))
for k, m in sorted(extra.items(), key=lambda x: -x[1][1])[:N]: print("   %4d fr %3d inst  gfx %-5d (%s joints) %-34s frames %s" % (m[1], m[0], k[0], gn.get(k[0]), k[1], m[2][:4]))
