import numpy as np, json, collections
from lib import *
LOGS = ["Game_20261118T205233", "Game_20261118T092811", "Game_20261119T122847", "Game_20261119T141813"]
tn = 0; tnf = 0; zf = 0; zn = 0; hand = [0, 0]; thr = []; vis = collections.Counter(); tot = 0
for L in LOGS:
    d = "out/" + L; M = meta(d); nj = load_jsonl(d + "/native.jsonl"); oj = load_jsonl(d + "/ours.jsonl")
    for f in nj:
        om = {x["s"]: x for x in oj[f]["ft"]}
        for x in nj[f]["ft"]: vis[(bytes.fromhex(x["fl"])[6] >> 7, om[x["s"]]["shown"])] += 1
    for (s, fol), m in sorted(M.items()):
        z = dict(np.load(d + "/ft_%d_0.npz" % s)); A = dict(np.load(d + "/fta_%d_0.npz" % s)); act = z["action"]; tot += len(act)
        dt1 = np.linalg.norm(z["nf"][:, 1, 7:10] - z["of"][:, 1, 7:10], axis=1); tn += int((dt1 > 0.05).sum())
        tz = np.abs(A["top_z"]); zf += int((tz > 0.01).sum()); zn += int((np.abs(z["nf"][:, 0, 9]) > 0.01).sum())
        k = np.isin(act, [239, 240, 241, 242, 243])
        if k.any():
            wn = z["nf"][k][:, 4, 10:].reshape(-1, 3, 4)[:, :, 3]; wo = z["of"][k][:, 4, 10:].reshape(-1, 3, 4)[:, :, 3]; clean = (z["nfl"][k][:, 4] & 0x40) == 0
            thr += list(np.linalg.norm(wn - wo, axis=1)[clean])
        item = {f: x["item"] for f in nj for x in nj[f]["ft"] if x["s"] == s}
        has = np.array([item[int(f)] != 0 for f in z["frames"]])
        hp = m["parents"][m["hold"]]; hj = [j for j in range(len(m["parents"])) if j == m["hold"] or m["parents"][j] == hp or j == hp]
        a = A["ang"][:, [j for j in hj if j < A["ang"].shape[1]]].max(1); hand[0] += int(has.sum()); hand[1] += int(((a > 5) & has).sum())
thr = np.array(thr)
print("fighter-frames compared:", tot)
print("TransN translation off > 0.05:", tn)
print("thrown frames: hips' world position off median %.3f, max %.2f, over 0.5: %d of %d" % (np.median(thr), thr.max(), (thr > 0.5).sum(), len(thr)))
print("depth: frames where the game is off 0: %d; frames where ours differs from the game by > 0.01: %d" % (zn, zf))
print("hand: holds an item on %d frames; hold joint or fingers off > 5 deg on %d" % (hand[0], hand[1]))
print("visibility (game invisible, preview shows):", dict(vis))
