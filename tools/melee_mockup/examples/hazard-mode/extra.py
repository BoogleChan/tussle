# The wire frames' grid (Fighting Wire Frames' PlBoNr.dat) and its board with the Smash emblem for the cards' backs; and an icon
# of the character select with nobody on it: what all 25 icons share, its rim and its name's strip.
import numpy as np


def extra(open_archive, add):
    a = open_archive("PlBoNr.dat")
    a.joint(a.joint_names()[0])
    out = {"grid": add(next(i for i in a.imgs if i["w"] == 128)["rgba"]), "back": add(next(i for i in a.imgs if i["w"] == 256)["rgba"])}
    a = open_archive("MnSlChr.usd")
    m = a.table("MnSelectChrDataTable", {"camera": 0, "models": {"m": 0x40}})["models"]["m"]
    icons = [j for j in m[:36] if len(j["d"]) == 2 and j["d"][1]["tex"] and a.imgs[j["d"][1]["tex"][0]["im"]]["rgba"].shape[:2] == (56, 64)]
    faces = np.stack([a.imgs[j["d"][1]["tex"][0]["im"]]["rgba"] for j in icons]).astype(int)
    rim = np.median(faces, 0)
    rim[41:54, 3:61] = np.array([rim[y, 3:61][rim[y, 3:61, :3].sum(1).argsort()[:12]].mean(0) for y in range(41, 54)])[:, None]
    rim[2:41, 2:62, 3] = 0
    out["rim"] = add(np.clip(rim, 0, 255))
    out["stripes"] = add(a.imgs[icons[0]["d"][0]["tex"][0]["im"]]["rgba"])
    return out
