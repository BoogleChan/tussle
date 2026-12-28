import json, sys, collections, numpy as np
from lib import *
from nudge import ftdata_x50, CODE
STEP, MAX = 0.1, 1.4
SELF_OFF = lambda a: a <= 0x0D or 322 <= a <= 324
NO_PUSH = lambda a: 233 <= a <= 235 or 254 <= a <= 263 or a in (12, 13)
CAPT = lambda a: 223 <= a <= 228
THROWN = lambda a: 239 <= a <= 243
def sim(L, V):
    d = "out/" + L; nj, oj = load_jsonl(d + "/native.jsonl"), load_jsonl(d + "/ours.jsonl")
    M = meta(d); kinds = {s: m["kind"] for (s, f), m in M.items()}; box = {s: ftdata_x50(CODE[k])[1] for s, k in kinds.items()}
    Z = {s: dict(np.load(d + "/ft_%d_0.npz" % s)) for s in kinds}; idx = {s: {int(f): i for i, f in enumerate(Z[s]["frames"])} for s in kinds}
    hold = {s: M[(s, 0)]["parts"][0x34] for s in kinds}
    def jz(s, f):
        i = idx[s].get(f)
        return None if i is None else float(Z[s]["of"][i][hold[s], 10:].reshape(3, 4)[2, 3])
    z = {s: 0.0 for s in kinds}; res = collections.Counter(); bad = collections.Counter(); ex = []
    frames = sorted(oj); prev = {x["s"]: x for x in oj[frames[0]]["ft"]}
    for f in frames[1:]:
        cur = {x["s"]: x for x in oj[f]["ft"]}; n = {x["s"]: x for x in nj[f]["ft"]}
        newz = {}
        for s in kinds:
            if s not in cur or s not in prev: newz[s] = 0.0; continue
            me = prev[s]; a = cur[s]["a"]; pa = me["a"]; zz = z[s]
            if a <= 0x0B or THROWN(a) or (cur[s]["air"] and not CAPT(a)): newz[s] = 0.0; continue
            hl = {0: me["hitlag"] > 0, 1: cur[s]["hitlag"] > 0, 2: me["hitlag"] > 0 and cur[s]["hitlag"] > 0, 3: me["hitlag"] > 1}[V.get("hl", 0)]
            if hl: newz[s] = zz; continue
            nud = 0.0
            if not SELF_OFF(pa) and not me["air"]:
                if not NO_PUSH(pa):
                    for t in kinds:
                        if t == s or t not in prev: continue
                        ot = prev[t]; ta = ot["a"]
                        vic = ta in (213, 215, 216, 217) or 223 <= ta <= 232 or THROWN(ta) or (219 <= ta <= 222 and THROWN(pa))
                        if ta <= 0x0B or ot["air"] or vic: continue
                        if abs(ot["pos"][1] - me["pos"][1]) > V.get("dy", 1.0): continue
                        dd = me["pos"][0] - ot["pos"][0]
                        if abs(dd) < box[s] + box[t]:
                            dz = zz - z[t]
                            if dz: nud += STEP if dz > 0 else -STEP
                            elif dd: nud += STEP if dd > 0 else -STEP
                            else: nud += STEP if s > t else -STEP
                if not nud and zz: nud = STEP if zz < 0 else -STEP
                if (nud > 0 and zz < 0 and zz + nud >= 0) or (nud < 0 and zz > 0 and zz + nud <= 0): nud = -zz
                if zz + nud > MAX: nud = MAX - zz
                elif zz + nud < -MAX: nud = -MAX - zz
            base = zz
            if CAPT(a) and (CAPT(pa) or a == 223):
                g = [t for t in kinds if t != s and t in cur and 212 <= cur[t]["a"] <= 218]
                if g and jz(g[0], f) is not None: base = jz(g[0], f) + z[g[0]] * 0
            newz[s] = base + nud
        z.update(newz)
        for s in kinds:
            if s not in n: continue
            nz = n[s]["pos"][2]; a = n[s]["a"]
            if a <= 0x0B: continue
            if abs(nz - z[s]) > 0.02:
                res["off"] += 1; bad[aname(kinds[s], a)] += 1
                if len(ex) < 8: ex.append((f, s, a, round(nz, 3), round(z[s], 3)))
                if V.get("resync", 1): z[s] = nz
            else: res["ok" if abs(nz) > 0.01 else "ok0"] += 1
        prev = cur
    return res, bad, ex
if __name__ == "__main__":
    for L in sys.argv[1:]:
        for hl in (2,):
            r, bad, ex = sim(L, {"resync": 0, "hl": hl}); print(L[-6:], "hl", hl, "without resync:", dict(r), bad.most_common(9), ex[:8])
