import sys, numpy as np, collections, json
from lib import *
LOGS = ["Game_20261118T205233", "Game_20261118T092811", "Game_20261119T122847", "Game_20261119T141813"]
agg = collections.defaultdict(lambda: [0, 0, 0.0, 0.0, []])
held = collections.Counter(); heldbad = collections.Counter(); tot = 0
for L in LOGS:
    d = "out/" + L; M = meta(d)
    item = {}
    for l in open(d + "/native.jsonl"):
        j = json.loads(l)
        for x in j["ft"]: item[(j["f"], x["s"])] = x["item"]
    for (s, fol), m in sorted(M.items()):
        z = np.load(d + "/ft_%d_0.npz" % s); A = np.load(d + "/fta_%d_0.npz" % s)
        fr, act = z["frames"], z["action"]; K = m["kind"]; tot += len(fr)
        hand = set()
        # the hand that holds: the hold joint's parent and everything under that
        hp = m["parents"][m["hold"]]
        for j in range(len(m["parents"])):
            p = j
            while p >= 0:
                if p == hp: hand.add(j); break
                p = m["parents"][p]
        ears = set(range(42, 50)) if K == 1 else set()
        hb = [j for j in A["body"] if j in hand]; body = [j for j in A["body"] if j not in hand and j not in ears and j > 2]
        has = np.array([item.get((f, s), 0) != 0 for f in fr])
        ha = A["ang"][:, hb].max(1) if hb else np.zeros(len(fr))
        held[(L, s)] = int(has.sum()); heldbad[(L, s)] = (int(((ha > 5) & has).sum()), int(((ha > 5) & ~has).sum()))
        ang = A["ang"][:, body]; la = ang.max(1); lj = np.array(body)[ang.argmax(1)]; lt = A["dt"][:, body].max(1)
        bad = (la > 3) | (lt > 0.05); F = len(fr); i = 0
        while i < F:
            if bad[i]:
                j = i
                while j + 1 < F and bad[j + 1] and fr[j + 1] == fr[j] + 1: j += 1
                key = (K, (aname(K, act[i - 1]) if i and A["since"][i] < 3 else "(mid)") + " -> " + aname(K, act[i]))
                a = agg[key]; a[0] += j - i + 1; a[1] += 1; a[2] = max(a[2], float(la[i:j + 1].max())); a[3] = max(a[3], float(lt[i:j + 1].max()))
                if len(a[4]) < 2: a[4].append("%s:%d j%d" % (L[-6:], fr[i], lj[i + int(np.argmax(la[i:j + 1]))]))
                i = j + 1
            else: i += 1
print("fighter-frames compared:", tot)
print("item held (native) frames and hand joints off >5deg while held / while not:", {k: (held[k], heldbad[k]) for k in held})
n = int(sys.argv[1]) if len(sys.argv) > 1 else 45
print("body joints (not hand, not Fox's ears, not TransN/XRotN): rotation >3deg or translation >0.05, by transition")
for (K, key), a in sorted(agg.items(), key=lambda x: -x[1][0])[:n]:
    print("  k%-2d %4d fr %3d eps  max %5.0fdeg tr %.2f  %-44s %s" % (K, a[0], a[1], a[2], a[3], key, " ".join(a[4])))
print("total frames in such episodes:", sum(a[0] for a in agg.values()), "episodes", sum(a[1] for a in agg.values()))
