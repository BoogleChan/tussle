"""Pictures the lobby makes from the disc's: words the game never wrote, in letters cut from words it did
(pack.py's "extra": extra(open_archive, add) -> {name: picture number})."""
import numpy as np


def cells(img, lo):   # a word picture's letters, split at its empty columns
    on, out, start = img[..., 0].max(0) > lo, [], None
    for x, v in enumerate(list(on) + [False]):
        if v and start is None: start = x
        if not v and start is not None: out.append((start, x)); start = None
    return out


def extra(open_archive, add):
    a = open_archive("GmTou4p.usd")
    flips = a.scene()["models"][5][1]["d"][0]["tex"][0]["tb"]
    words = {len(cells(i, 40)): i for i in (a.imgs[v]["rgba"] for k, v in sorted(flips.items()))}
    letters = {}
    for img, word in ((words[16], "TOURNAMENTBATTLE"), (words[8], "LOSEROUT"), (words[9], "WINNEROUT")):
        for (x0, x1), ch in zip(cells(img, 40), word): letters.setdefault(ch, img[:, max(0, x0 - 1):x1 + 1])

    def title(word, pitch=14.4):
        o = np.zeros((12, 256, 4), np.uint8)
        x = 128 - pitch * len(word) / 2
        for ch in word:
            if ch != " ":
                g = letters[ch]
                p = int(round(x + (pitch - g.shape[1]) / 2))
                o[:, p:p + g.shape[1]] = np.maximum(o[:, p:p + g.shape[1]], g)
            x += pitch
        return o

    b = open_archive("GmTou2p.usd")   # the blue message window with its own words covered
    blue = b.imgs[b.scene()["models"][1][1]["d"][0]["tex"][0]["im"]]["rgba"].copy()
    blue[6:98, 6:218] = blue[50, 12]
    m = open_archive("MnMaAll.usd")   # the rumble screen's own caption
    word = m.imgs[m.joint("MenMainPanel_Top")[70]["d"][0]["tex"][0]["im"]]["rgba"]
    return {"CONTROLLER": add(word), "NEW ROOM": add(title("NEW ROOM")), "TOURNAMENT BATTLE": add(words[16]),
            "WINNERS": add(title("WINNERS")), "LOSERS": add(title("LOSERS")), "TOURNAMENT": add(title("TOURNAMENT")), "ENTER ROOM": add(title("ENTER ROOM")), "blue": add(blue)}
