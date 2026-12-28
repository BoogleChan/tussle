# The select's mode titles as single pictures (MnSlChr's menu, joint 0x24), and WAR / TENNIS made as mncharsel.c
# mu_name_label makes them: W is CAMERA's M upside down; T, N, I and S are STAMINA's.
import numpy as np


def extra(open_archive, add):
    a = open_archive("MnSlChr.usd")
    t = a.table("MnSelectChrDataTable", {"camera": 0, "models": {"m": 0x40}})
    draws = t["models"]["m"][0x24]["d"]
    out, px = {}, {}
    for kind, d in zip(("big", "mid", "low"), draws):
        for k, i in d["tex"][0]["tb"].items():
            n = kind + k.split(",")[0]
            px[n] = a.imgs[i]["rgba"]
            out[n] = add(px[n])
    for name, letters in (("war", [(0, 29, 16, 20, 1), (0, 14, 14, 37, 0), (0, 59, 13, 53, 0)]),
                          ("tennis", [(1, 13, 12, 4, 0), (0, 46, 12, 17, 0), (1, 61, 14, 30, 0), (1, 61, 14, 45, 0), (1, 54, 7, 60, 0), (1, 0, 14, 69, 0)])):
        src, q = (px["mid1"], px["mid2"]), np.zeros((24, 88, 4), np.uint8)
        for pic, at, w, to, how in letters:
            for y in range(3, 24):
                sy = 26 - y if how else y
                q[y, to:to + w] |= src[pic][sy, at:at + w]
        out[name] = add(q)
    return out
