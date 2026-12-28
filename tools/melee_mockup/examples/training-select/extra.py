"""The words Tournament mode's PRESS START sign turns to (pack.py's "extra"). P, A, T and E are cut from the sign's own picture
(GmTou4p model 8, joint 4); D, C, U, I, N and V, which it has none of, are drawn on its grid: 11 high, 5-6 wide strokes.
The outline is made as the sign's: a dark pixel all round, then a half clear one. "ring" is the turning ring (joint 3) with its
words covered."""
import numpy as np

DRAWN = {
    "D": "############..|#############.|######...#####|######....####|######....####|######....####|######....####|######....####|######...#####|#############.|############..",
    "C": "..############|.############.|######........|######........|#####.........|#####.........|#####.........|######........|######........|.#############|..###########.",
    "U": "#####....#####|#####....#####|#####....#####|#####....#####|#####....#####|#####....#####|#####....#####|#####....#####|######..######|.############.|..##########..",
    "I": "|".join(["######"] * 11),
    "N": "#####......####|######.....####|#######....####|########...####|#########..####|#########..####|####.##########|####..#########|####...########|####....#######|####.....######",
    "V": "#####.......#####|#####.......#####|.#####.....#####.|.#####.....#####.|..#####...#####..|..#####...#####..|...#####.#####...|...###########...|....#########....|....#########....|.....#######.....",
}


def extra(open_archive, add):
    a = open_archive("GmTou4p.usd")
    m = a.scene()["models"][8]
    sign, ring = (a.imgs[m[j]["d"][0]["tex"][0]["im"]]["rgba"] for j in (4, 3))
    lit = sign[..., 0] > 128
    glyphs = {k: np.array([[c == "#" for c in r] for r in v.split("|")]) for k, v in DRAWN.items()}
    top, low = lit[2:13], lit[19:30]
    glyphs.update(P=top[:, 4:18], E=top[:, 34:47], T=low[:, 18:32].copy(), A=low[:, 30:47].copy())
    glyphs["T"][3:, 11:] = False   # its neighbours' corners
    glyphs["A"][:4, :3] = False

    def line(o, word, y):
        w = sum(8 if c == " " else glyphs[c].shape[1] + 1 for c in word) - 1
        x = (80 - w) // 2
        for c in word:
            if c != " ":
                g = glyphs[c]
                o[y:y + 11, x:x + g.shape[1]] |= g
                x += g.shape[1] + 1
            else: x += 8

    def grow(q, corners):
        p = np.pad(q, 1)
        n = lambda dy, dx: p[1 + dy:p.shape[0] - 1 + dy, 1 + dx:p.shape[1] - 1 + dx]
        o = q | n(0, 1) | n(0, -1) | n(1, 0) | n(-1, 0)
        return o | n(1, 1) | n(1, -1) | n(-1, 1) | n(-1, -1) if corners else o

    def words(*lines):
        on = np.zeros((32, 80), bool)
        for y, word in zip((2, 19) if len(lines) == 2 else (10,), lines): line(on, word, y)
        dark = grow(on, True)
        o = np.zeros((32, 80, 4), np.uint8)
        o[..., :3] = np.where(on, 255, 68)[..., None]
        o[..., 3] = np.where(dark, 255, np.where(grow(dark, False), 136, 0))
        return o

    # the ring: every pixel well inside its three pieces gets the piece's own grey
    h, w = ring.shape[:2]
    y, x = np.mgrid[:h, :w]
    dx, dy = x - (w - 1) / 2, y - (h - 1) / 2
    r = np.hypot(dx, dy)
    body = (r > 32.8) & (r < 47.2) & (dx > -20)
    solid = ring[..., 3] > 60
    edge = ~solid
    for _ in range(2): edge = grow(edge, False)
    body &= ~edge
    blank = ring.copy()
    blank[body] = ring[h // 2, int((w - 1) / 2 - 40)]
    return {"ADD": add(words("ADD", "CPU")), "INVITE": add(words("INVITE")), "BOTH": add(words("INVITE", "CPU")), "ring": add(blank)}
