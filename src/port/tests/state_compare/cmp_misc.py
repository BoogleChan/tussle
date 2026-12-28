import sys, json, collections, numpy as np
from lib import *
d = sys.argv[1]; L = d.split("/")[-1]
nj, oj = load_jsonl(d + "/native.jsonl"), load_jsonl(d + "/ours.jsonl")
M = meta(d); kinds = {s: m["kind"] for (s, f), m in M.items()}
frames = sorted(set(nj) & set(oj)); print("=== %s: native frames %d..%d (%d), ours %d..%d (%d), common %d" % (L, min(nj), max(nj), len(nj), min(oj), max(oj), len(oj), len(frames)))
# 1 scalars / visibility
sc = collections.Counter(); vis = collections.Counter(); ex = {}
col = collections.Counter(); colex = {}; colact = collections.Counter(); nff = 0
def nat_show(c):
    return (bool(c["fl"] & 0x80), c["col"] if c["fl"] & 0x80 else None, bool(c["fl"] & 0x40), c["lit"] if c["fl"] & 0x40 else None)
def our_show(c):
    return (bool(c["con"]), c["col"] if c["con"] else None, bool(c["lon"]), c["lit"] if c["lon"] else None)
for f in frames:
    n, o = nj[f], oj[f]
    om = {(x["s"], x["fol"]): x for x in o["ft"]}
    for x in n["ft"]:
        y = om.get((x["s"], x["fol"]))
        if not y: sc["native fighter with no replay frame"] += 1; continue
        nff += 1
        if x["a"] != y["a"]: sc["action differs"] += 1; ex.setdefault("action", (f, x["a"], y["a"]))
        if abs(x["af"] - y["af"]) > 1e-3: sc["action frame differs"] += 1; ex.setdefault("af", (f, x["a"], x["af"], y["af"]))
        if abs(x["pos"][0] - y["pos"][0]) > 1e-3 or abs(x["pos"][1] - y["pos"][1]) > 1e-3: sc["position differs"] += 1; ex.setdefault("pos", (f, x["pos"], y["pos"]))
        if y["anim"] >= 0 and x["anim"] != y["anim"]: sc["anim id differs"] += 1
        ninv = bytes.fromhex(x["fl"])[6] >> 7
        vis[(ninv, y["shown"])] += 1
        if ninv == y["shown"]: ex.setdefault("vis%d%d" % (ninv, y["shown"]), (f, x["s"], x["a"]))
        if not y["shown"] or ninv: continue
        for k in ("c1", "c2"):
            a, b = nat_show(x[k]), our_show(y[k])
            if a != b:
                kind = "colour" if (a[0], a[1]) != (b[0], b[1]) else "light"
                key = (k, kind, x[k]["id"] if (a[0] or a[2]) else 0, y[k]["id"] if (b[0] or b[2]) else 0)
                col[key] += 1; colex.setdefault(key, (f, x["s"], aname(kinds[x["s"]], x["a"]), a, b)); colact[(k, aname(kinds[x["s"]], x["a"]))] += 1
print("fighter-frames:", nff, "| scalar mismatches:", dict(sc), {k: v for k, v in ex.items() if not k.startswith("vis")})
print("visibility (native invisible, ours shown):", dict(vis), {k: v for k, v in ex.items() if k.startswith("vis")})
tc = sum(col.values()); print("colour overlay mismatches (shown fighters): %d overlay-frames; by (overlay, what, native id, our id):" % tc)
for k, v in col.most_common(16): print("   %5d %s e.g. %s" % (v, k, colex[k]))
print("   by action:", colact.most_common(14))
# flash
fl = collections.Counter(); flex = {}
for f in frames:
    n = nj[f].get("flash"); o = oj[f].get("flash")
    non = bool(n and n["fl"] & 0x80 and int(n["col"][6:], 16) > 0); oon = bool(o and int(o[6:], 16) > 0)
    if non != oon: fl["on/off differs"] += 1; flex.setdefault("onoff", (f, n, o))
    elif non and n["col"] != o: fl["colour differs"] += 1; flex.setdefault("col", (f, n["col"], o))
    elif non: fl["same"] += 1
print("screen flash:", dict(fl), flex)
# camera
cd = []
for f in frames:
    n = nj[f].get("cam"); o = oj[f]["cam"]
    if not n: continue
    cd.append((max(abs(n[0] - o[0]), abs(n[1] - o[1]), abs(n[2] - o[2]), abs(n[6] - o[3]), abs(n[7] - o[4]), abs(n[8] - o[5])), abs(n[12] - o[6]), f))
cd = np.array(cd)
print("camera (before shakes): max eye/interest difference %.4f at frame %d; frames off >0.01: %d, >0.1: %d, >1: %d; fov off >0.01: %d" % (cd[:, 0].max(), cd[cd[:, 0].argmax(), 2], (cd[:, 0] > 0.01).sum(), (cd[:, 0] > 0.1).sum(), (cd[:, 0] > 1).sum(), (cd[:, 1] > 0.01).sum()))
bad = cd[cd[:, 0] > 0.1][:, 2]
if len(bad): print("   frames off >0.1: first %d last %d; runs start at %s" % (bad[0], bad[-1], [int(b) for i, b in enumerate(bad) if i == 0 or b != bad[i - 1] + 1][:12]))
# particles and generators
for name in ("pt", "gen"):
    tn = collections.Counter(); to = collections.Counter(); pres = collections.Counter()
    for f in frames:
        a, b = nj[f][name], oj[f][name]
        for k, v in a.items(): tn[k] += v
        for k, v in b.items(): to[k] += v
        for k in set(a) | set(b):
            if (k in a) != (k in b): pres[k] += 1
    print("%s: native total %d, ours %d (%.1f%%)" % ("particle-frames by bank:texgroup" if name == "pt" else "generator-frames by bank:texgroup:type", sum(tn.values()), sum(to.values()), 100.0 * sum(to.values()) / max(1, sum(tn.values()))))
    rows = sorted(set(tn) | set(to), key=lambda k: -abs(tn[k] - to[k]))
    print("   " + " | ".join("%s nat %d ours %d (present-mismatch %d fr)" % (k, tn[k], to[k], pres[k]) for k in rows[:14] if abs(tn[k] - to[k]) > max(20, 0.03 * tn[k])))
json.dump({"frames": [int(f) for f in frames]}, open(d + "/misc.json", "w"))
