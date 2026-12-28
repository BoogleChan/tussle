"""The challenger screen's warning (NtAppro joint 11) with "GAME POINT" under it, in letters cut from its own second and
third lines; M and T, which it never wrote, in the same strokes."""
import numpy as np
from PIL import Image


def cells(a):
    on, out, start = a.max(0) > 100, [], None
    for x, v in enumerate(list(on) + [False]):
        if v and start is None: start = x
        if not v and start is not None: out.append((start, x)); start = None
    return out


def extra(open_archive, add):
    s = open_archive("NtAppro.usd")
    img = s.imgs[s.scene()["models"][0][11]["d"][0]["tex"][0]["im"]]["rgba"].copy()
    ink = img[..., 3].astype(int) if img[..., 3].min() < 200 else img[..., 0].astype(int)
    letters = {}
    for y0, y1, word in ((61, 74, "CHALLENGER"), (82, 95, "APPROACHING")):
        found = cells(ink[y0:y1])
        assert len(found) == len(word), (word, found)
        for (a, b), ch in zip(found, word): letters.setdefault(ch, ink[y0:y1, a:b])
    t = np.zeros((13, 13), int); t[0:3] = 255; t[:, 5:9] = 255
    m = np.zeros((13, 16), int); m[:, 0:4] = 255; m[:, 12:16] = 255
    for y in range(9):   # the two strokes to the middle, as its N's one
        x = 2 + y * .55
        for q in range(16):
            for p in (x, 11 - x + 2 - .5): m[y, q] = max(m[y, q], int(255 * max(0, min(1, 2.4 - abs(q - p - .3)))))
    letters.update(T=t, M=m)
    gap, text = 3, "GAME POINT"
    wide = sum(letters[c].shape[1] + gap if c != " " else 9 for c in text) - gap
    line = np.zeros((13, wide), int); x = 0
    for c in text:
        if c == " ": x += 9; continue
        g = letters[c]; line[:, x:x + g.shape[1]] = g; x += g.shape[1] + gap
    line = np.asarray(Image.fromarray(line.astype(np.uint8)).resize((156, 18), Image.BICUBIC)).astype(int); wide = 156   # as wide as the original's own line, clear of the sign
    out = img.copy(); out[58:] = 0
    y, x = 66, 2
    out[y:y + 18, x:x + wide, :3] = 255; out[y:y + 18, x:x + wide, 3] = line
    if img[..., 3].min() >= 200: out[..., :3] = np.where(np.arange(96)[:, None, None] >= 58, 0, out[..., :3]); out[y:y + 18, x:x + wide, :3] = line[..., None]; out[..., 3] = 255
    out[:58, :, :3] = 255 if img[..., 3].min() < 200 else out[:58, :, :3]
    return {"gamepoint": add(out.astype(np.uint8))}
