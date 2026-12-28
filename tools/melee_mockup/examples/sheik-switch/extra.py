"""The words Tournament mode's PRESS START sign turns to (pack.py's "extra"). P, A, T and E are cut from the sign's own picture
(GmTou4p model 8, joint 4); D, C, U, I, N, V, J, O, L and F, which it has none of, are drawn on its grid: 11 high, 5-6 wide strokes.
The outline is made as the sign's: a dark pixel all round, then a half clear one. "ring" is the turning ring (joint 3) with its
words covered, and "ring INVITE" and the others are it with their own, in the same narrow serif capitals: 13 high, on the same two
pieces, reading clockwise."""
import numpy as np
from PIL import Image, ImageChops, ImageDraw

# the ring's letters: width, then shapes. r: a box, p: corners, e / x: an oval put in / taken out, within the box after it
STEM, FOOT = ("r", .8, 0, 3.5, 13), [("r", 0, 0, 4.3, 1.2), ("r", 0, 11.8, 4.3, 13)]
SERIF = {
    "I": (4.3, [STEM, *FOOT]),
    "L": (7.6, [STEM, *FOOT, ("r", 0, 11.8, 7.6, 13), ("p", 7.6, 8.8, 7.6, 13, 5.6, 13)]),
    "F": (7.6, [STEM, *FOOT, ("r", 0, 0, 7.6, 1.2), ("p", 7.6, 0, 7.6, 4, 5.6, 0), ("r", 3, 5.7, 5.8, 6.9), ("r", 5, 4.4, 6, 8.2)]),
    "E": (7.6, [STEM, *FOOT, ("r", 0, 0, 7.6, 1.2), ("p", 7.6, 0, 7.6, 4, 5.6, 0), ("r", 3, 5.7, 5.8, 6.9), ("r", 5, 4.4, 6, 8.2), ("r", 0, 11.8, 7.6, 13), ("p", 7.6, 9, 7.6, 13, 5.6, 13)]),
    "D": (8.2, [("e", -2.5, 0, 8.2, 13, 2, 0, 9, 13), ("x", -.5, 1.2, 5.5, 11.8, 3.5, 0, 9, 13), STEM, *FOOT]),
    "P": (7.8, [("e", -1.5, 0, 7.8, 7.6, 2.4, 0, 9, 8), ("x", .8, 1.2, 5.1, 6.4, 3.5, 0, 9, 8), STEM, *FOOT]),
    "O": (8, [("e", 0, 0, 8, 13, 0, 0, 9, 13), ("x", 2.7, 1.1, 5.3, 11.9, 0, 0, 9, 13)]),
    "C": (7.8, [("e", 0, 0, 8.2, 13, 0, 0, 7.6, 13), ("x", 2.7, 1.1, 6.6, 11.9, 0, 0, 9, 13), ("x", 4, 3, 12, 10.4, 5.2, 4.2, 9, 9), ("r", 6.5, .4, 7.7, 4.3)]),
    "U": (8.2, [("e", .8, 5, 7.2, 13, 0, 9, 9, 13), ("x", 3.5, 5, 5.9, 11.8, 0, 9, 9, 13), ("r", .8, 0, 3.5, 9), ("r", 5.9, 0, 7.2, 9), ("r", 0, 0, 4.3, 1.2), ("r", 5, 0, 8.2, 1.2)]),
    "N": (8.4, [("r", 1, 0, 2.2, 13), ("r", 6.2, 0, 7.4, 13), ("p", .4, 0, 3.4, 0, 7.4, 13, 5.6, 13), ("r", 0, 11.8, 3.2, 13), ("r", 5.2, 0, 8.4, 1.2), ("r", 0, 0, 2, 1.2)]),
    "V": (8.2, [("p", .8, 0, 3.8, 0, 5.3, 9, 4.5, 13, 3.7, 13), ("p", 6, 0, 7.4, 0, 4.7, 13, 3.9, 13), ("r", 0, 0, 4.4, 1.2), ("r", 5.2, 0, 8.2, 1.2)]),
    "A": (8.4, [("p", 3.6, 0, 4.6, 0, 7.6, 13, 4.7, 13, 3.2, 4), ("p", 3.6, 0, 4.4, 1, 2.2, 13, .9, 13), ("r", 2, 7.8, 5.4, 9), ("r", 0, 11.8, 3.2, 13), ("r", 4.2, 11.8, 8.4, 13)]),
    "T": (8, [("r", 2.7, 0, 5.3, 13), ("r", 0, 0, 8, 1.2), ("p", 0, 0, 0, 4, 1.8, 0), ("p", 8, 0, 8, 4, 6.2, 0), ("r", 1.6, 11.8, 6.4, 13)]),
    "J": (7, [("e", 0, 6, 5.8, 13, 0, 9, 9, 13), ("x", 1.5, 6, 3.2, 11.8, 0, 9, 9, 13), ("e", 0, 7.6, 2.6, 10.4, 0, 0, 9, 13), ("r", 3.1, 0, 5.8, 9.6), ("r", 2, 0, 7, 1.2)]),
}


def ring_letters(first, second, size, fine=12):
    """The two words' cover on a ring size x size, 0 to 1."""
    big = Image.new("L", (size * fine,) * 2)
    for word, middle in ((first, -56), (second, 56)):   # degrees clockwise from the right: the two pieces' middles
        gap = 2.6 if len(word) < 6 else 1.3
        at = -(sum(SERIF[c][0] + gap for c in word) - gap) / 2
        for c in word:
            w, shapes = SERIF[c]
            box = (int((w + 2) * fine), 15 * fine)
            g = Image.new("L", box)
            q = lambda v: [(k + 1) * fine for k in v]
            for kind, *v in shapes:
                if kind == "r": ImageDraw.Draw(g).rectangle(q(v), fill=255)
                elif kind == "p": ImageDraw.Draw(g).polygon(q(v), fill=255)
                else:
                    o, m = Image.new("L", box), Image.new("L", box)
                    ImageDraw.Draw(o).ellipse(q(v[:4]), fill=255); ImageDraw.Draw(m).rectangle(q(v[4:]), fill=255)
                    o = ImageChops.multiply(o, m)
                    g = ImageChops.lighter(g, o) if kind == "e" else ImageChops.subtract(g, o)
            turn = np.radians(middle) + (at + w / 2) / 39.6
            whole = Image.new("L", big.size)
            whole.paste(g, (big.size[0] // 2 - box[0] // 2, round(big.size[1] / 2 - 40 * fine - box[1] / 2)))   # upright at the top
            big = ImageChops.lighter(big, whole.rotate(-np.degrees(turn) - 90, Image.BICUBIC))
            at += w + gap
    return np.asarray(big.resize((size, size), Image.BOX)) / 255

DRAWN = {
    "D": "############..|#############.|######...#####|######....####|######....####|######....####|######....####|######....####|######...#####|#############.|############..",
    "C": "..############|.############.|######........|######........|#####.........|#####.........|#####.........|######........|######........|.#############|..###########.",
    "U": "#####....#####|#####....#####|#####....#####|#####....#####|#####....#####|#####....#####|#####....#####|#####....#####|######..######|.############.|..##########..",
    "I": "|".join(["######"] * 11),
    "N": "#####......####|######.....####|#######....####|########...####|#########..####|#########..####|####.##########|####..#########|####...########|####....#######|####.....######",
    "V": "#####.......#####|#####.......#####|.#####.....#####.|.#####.....#####.|..#####...#####..|..#####...#####..|...#####.#####...|...###########...|....#########....|....#########....|.....#######.....",
    "J": "......#####|......#####|......#####|......#####|......#####|......#####|......#####|#####.#####|###########|.#########.|..#######..",
    "O": "..#########..|.###########.|#####...#####|#####...#####|#####...#####|#####...#####|#####...#####|#####...#####|#####...#####|.###########.|..#########..",
    "L": "######......|######......|######......|######......|######......|######......|######......|######......|############|############|############",
    "F": "############|############|############|######......|###########.|###########.|###########.|######......|######......|######......|######......",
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
    def lettered(first, second):
        o, k = blank.copy(), ring_letters(first, second, w)
        a = o[..., 3].astype(float)
        o[..., 3] = np.where(body, np.round(a + (255 - a) * k), a).astype(np.uint8)
        return add(o)

    m = open_archive("MnMaAll.usd")   # the rumble screen's own caption, for the profile maker's Rumble page
    caption = m.imgs[m.joint("MenMainPanel_Top")[70]["d"][0]["tex"][0]["im"]]["rgba"]
    rings = {"INVITE": ("INVITE", "INVITE"), "BOTH": ("INVITE", "CPU"), "ADD": ("ADD", "CPU"), "CPU": ("CPU", "CPU"), "JOINED": ("JOINED", "JOINED"), "LEFT": ("LEFT", "LEFT")}
    says = {"ADD": ("ADD", "CPU"), "INVITE": ("INVITE",), "BOTH": ("INVITE", "CPU"), "CPU": ("CPU",), "JOINED": ("JOINED",), "LEFT": ("LEFT",)}
    return {"CONTROLLER": add(caption), **{k: add(words(*v)) for k, v in says.items()}, **{"ring " + k: lettered(*v) for k, v in rings.items()}}
