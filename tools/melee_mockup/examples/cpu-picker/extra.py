# "Phillip" for the door's panel, in the lettering of its own CPU Level: P and l are that picture's, i and p Handicap's,
# h is Handicap's n with its d's stem (MnSlChr's menu, joint 0x3E, draw 1).
import numpy as np


def extra(open_archive, add):
    a = open_archive("MnSlChr.usd")
    t = a.table("MnSelectChrDataTable", {"camera": 0, "models": {"m": 0x40}})["models"]["m"][0x3e]["d"][1]["tex"][0]
    hand, cpu = (a.imgs[t["tb"][k]]["rgba"] for k in ("0,0", "1,0"))
    out, x = np.zeros((16, 88, 4), np.uint8), 0
    h = hand[:, 25:33].copy()
    h[:12, :3] = np.maximum(h[:12, :3], hand[:12, 42:45])
    for q, gap in ((cpu[:, 13:23], 2), (h, 3), (hand[:, 49:52], 3), (cpu[:, 84:88], 2), (cpu[:, 84:88], 2), (hand[:, 49:52], 3), (hand[:, 79:88], 0)):
        out[:, x:x + q.shape[1]] = q
        x += q.shape[1] + gap
    return {"phillip": add(out)}
