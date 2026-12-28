"""Pictures made for the page (pack.py's "extra"): the sign's words and rings (examples/lobby-ports), our modes' names put together
from the select's own titles as mncharsel.c mu_name_make does, with IRONMAN added, and the tile of a hidden fighter: the stage
select's own for a stage not found yet (MnSlMap.usd, 64 x 56, the size of a fighter's icon), and the letters of the name on each fighter's icon by
themselves, to be drawn over the icon in the player's colour."""
import importlib.util, os
import numpy as np
import win_show   # tools/melee_mockup: the win on the doors

FLIP, MIRROR, OPEN, LINE, HALF = 1, 2, 4, 8, 16
CAMERA, STAMINA, GIANT, INVISIBLE, FIXED, TINY, SINGLE = range(7)
AFTER = [0, 1, 4, 6, 3, 5, 7]
NAMES = {   # picture, from x, width, to x, how, and for a line: its first row there and here
    "war": [(0, 29, 16, 20, FLIP), (0, 14, 14, 37, 0), (0, 59, 13, 53, 0)],
    "tennis": [(1, 13, 12, 4, 0), (0, 46, 12, 17, 0), (1, 61, 14, 30, 0), (1, 61, 14, 45, 0), (1, 54, 7, 60, 0), (1, 0, 14, 69, 0)],
    "tag": [(2, 69, 15, 17, 0), (2, 32, 16, 35, 0), (2, 4, 16, 54, 0)],
    "turbo": [(1, 14, 12, 8, 0), (0, 2, 6, 23, OPEN), (0, 2, 6, 29, OPEN | MIRROR), (0, 60, 12, 38, 0), (3, 55, 12, 53, 0), (0, 2, 6, 68, 0), (0, 2, 6, 74, MIRROR)],
    "volleyball": [(INVISIBLE, 19, 12, 4, HALF, 3, 0), (SINGLE, 58, 12, 18, LINE, 13, 0), (SINGLE, 53, 10, 32, LINE, 0, 0), (SINGLE, 53, 10, 44, LINE, 0, 0),
                   (SINGLE, 63, 12, 55, LINE, 0, 0), (TINY, 55, 13, 68, HALF, 3, 0), (SINGLE, 6, 12, 19, LINE, 13, 13), (FIXED, 18, 12, 33, LINE, 13, 13),
                   (SINGLE, 53, 10, 47, LINE, 0, 13), (SINGLE, 53, 10, 59, LINE, 0, 13)],
    "stadium": [(1, 0, 13, 1, 0), (1, 13, 12, 14, 0), (1, 26, 13, 26, 0), (3, 55, 4, 40, 0), (0, 6, 2, 44, 0), (0, 2, 6, 46, MIRROR), (1, 55, 6, 53, 0),
                (0, 2, 6, 60, OPEN), (0, 2, 6, 66, OPEN | MIRROR), (1, 40, 14, 73, 0)],
    "ironman": [(1, 55, 6, 0, 0), (0, 60, 12, 7, 0), (0, 2, 6, 20, 0), (0, 2, 6, 26, MIRROR), (1, 61, 13, 33, 0), (1, 40, 14, 47, 0), (1, 26, 13, 61, 0), (1, 61, 13, 75, 0)],
}


ICONS = {21: 0x04, 8: 0x10, 7: 0x11, 5: 0x12, 12: 0x13, 17: 0x14, 1: 0x15, 0: 0x16, 24: 0x06, 19: 0x08, 2: 0x17, 11: 0x18, 14: 0x19, 4: 0x1a, 16: 0x1b, 18: 0x1c,
         6: 0x1d, 20: 0x0a, 23: 0x0c, 13: 0x1e, 15: 0x1f, 10: 0x20, 3: 0x21, 9: 0x22, 22: 0x0e}   # portrait -> joint, as lineup.js JOINT
TWO_LINES = (14, 15, 3)


def letters(icons):
    """The grey letters under each fighter, white on nothing: what is not dark red in the name's strip and is not the frame, which every icon has."""
    every = np.stack([q[..., :3].astype(int) for q in icons.values()])
    edge = np.ones((56, 64), bool); edge[:50, 4:-4] = False
    frame = edge & (every.std(0).max(-1) < 12) & (every.mean(0).max(-1) > 90)
    out = {}
    for c, q in icons.items():
        rgb = q[..., :3].astype(int); m = (rgb.min(-1) > 45) & ~frame
        m[:36 if c in TWO_LINES else 42] = False; m[53:] = False; m[:, :2] = False; m[:, 62:] = False
        o = np.zeros((56, 64, 4), np.uint8); v = np.minimum(255, rgb.max(-1) * 255 // 214); o[..., :3] = 255
        o[m, :3] = v[m][:, None]; o[m, 3] = 255; out[c] = o
    return out


def title(src, letters):
    q = np.zeros((24, 88, 4), int)
    for pic, at, w, to, how, *rows in letters:
        s = src[pic]
        for x in range(w):
            if how & (LINE | HALF):
                row, down = rows
                for y in range(11):
                    a = row + (y * 2 if how & HALF else y)
                    b = a + 1 if how & HALF and a + 1 < 24 else a
                    q[down + y, to + x] |= (s[a, at + x].astype(int) + s[b, at + x] + 1) // 2
            else:
                for y in range(3, 24):
                    q[y, to + x] |= s[26 - y if how & FLIP else 12 if how & OPEN and y < 12 else y, at + (w - 1 - x if how & MIRROR else x)].astype(int)
    return q.astype(np.uint8)


def extra(open_archive, add):
    here = os.path.dirname(os.path.abspath(__file__))
    spec = importlib.util.spec_from_file_location("signs", os.path.join(here, "..", "lobby-ports", "extra.py"))
    signs = importlib.util.module_from_spec(spec); spec.loader.exec_module(signs)
    out = signs.extra(open_archive, add)
    a = open_archive("MnSlChr.usd")
    d = a.table("MnSelectChrDataTable", {"camera": 0, "models": {"m": 0x40}})["models"]["m"][0x24]["d"][1]["tex"][0]["tb"]
    src = [a.imgs[d["%d,0" % (k + 1)]]["rgba"] for k in AFTER]
    out.update({k: add(title(src, v)) for k, v in NAMES.items()})
    m = open_archive("MnSlMap.usd")
    for o in range(0x10, 0x80, 0x10): m.table("MnSelectStageDataTable", {"camera": 0, "models": {"m": o}})
    tile = next(q["rgba"] for q in m.imgs if q["rgba"].shape[:2] == (56, 64) and q["rgba"][20:36, 20:44, :3].max() < 80 and q["rgba"][10:46, 14:50, :3].std() > 8)
    tile, mario = tile.copy(), a.imgs[a.table("MnSelectChrDataTable", {"camera": 0, "models": {"m": 0x40}})["models"]["m"][0x10]["d"][1]["tex"][0]["im"]]["rgba"]
    edge = np.ones((56, 64), bool); edge[3:-3, 3:-3] = False   # in the fighters' own frame
    tile[edge] = mario[edge]
    out["hidden"] = add(tile)
    out.update(win_show.extra(open_archive, add))
    menu = a.table("MnSelectChrDataTable", {"camera": 0, "models": {"m": 0x40}})["models"]["m"]
    out.update({"name%d" % c: add(q) for c, q in letters({c: a.imgs[menu[j]["d"][1]["tex"][0]["im"]]["rgba"] for c, j in ICONS.items()}).items()})
    return out
