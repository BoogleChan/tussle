# SPDX-License-Identifier: GPL-2.0-or-later
"""The words of the online settings for the lists' plates and the pages' titles, and the rows' names in Custom Rules' own letters, each letter
copied from the disc's words (examples/controllers-menu/extra.py does the plates and titles). The online list's other labels are Slippi's: taken
from the online-play mockup's pack beside this one, when it is there."""
import importlib.util
import json
import os
import re
import struct
import sys
import zlib
from base64 import b64decode
import numpy as np
HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, "..", "..") if os.path.basename(os.path.dirname(HERE)) == "mockups" else os.path.join(HERE, "..", "..", "..", "..")
sys.path.insert(0, os.path.join(ROOT, "tools"))
import hsd_inspect
_s = importlib.util.spec_from_file_location("cm", os.path.join(ROOT, "tools", "melee_mockup", "examples", "controllers-menu", "extra.py")); cm = importlib.util.module_from_spec(_s); _s.loader.exec_module(cm)
WORDS = ["Controllers", "Video", "Online", "Settings", "Delay", "Slippi", "CRTRecomp", "YouGame"]
cm.LABEL.update({"O": ("c", 3, "Options"), "D": ("c", 4, "Data"), "G": ("c", 15, "Gallery"), "m": ("c", 8, "Stadium"), "T": ("c", 2, "Trophies"), "R": ("c", 5, "RegularMatch")})
cm.TITLE.update({"O": ("m", 3, "Options"), "D": ("m", 4, "Data"), "m": ("t", 3, "Stadium"), "T": ("t", 4, "Training"), "R": ("t", 0, "RegularMatch"), "G": ("t", 8, "CustomRules")})
cm.PAIR["label"]["TR"] = 9; cm.PAIR["title"]["TR"] = 7   # "CRT Recomp": a space
plain = cm.glyph


def glyph(v, word, ch, t):   # G where there is none: C with a bar
    g, a, b = plain(v, word, "C" if ch == "G" and word == "CustomRules" else ch, t)
    if ch == "G" and word == "CustomRules":
        ys = np.nonzero((g > 120).any(1))[0]; y0, y1 = int(ys.min()), int(ys.max()); h = y1 - y0; g = g.copy()
        half = y0 + round(h * .56); lit = lambda y: np.nonzero(g[y, a:b + 1] > 120)[0]; foot = max(range(half, y1 - 2), key=lambda y: lit(y).max() if len(lit(y)) else 0); x0 = a + int(lit(foot).max())   # the C's lower end: its stem goes up from there, slanted, to a short arm
        for y in range(half, foot + 2):
            r = x0 + round((foot - y) * .27); n = 8 if y < half + 4 else 4; g[y, r - n + 1:r + 1] = 255; g[y, r + 1] = max(g[y, r + 1], 110); g[y, r - n] = max(g[y, r - n], 110)
    return g, a, b


def big_y(pics, kind):   # Y: V's arms, brought together at half the height, on T's stem
    t = cm.LABEL if kind == "label" else cm.TITLE; thr = 110 if kind == "label" else 70; one = lambda c: glyph(pics[t[c][0]][t[c][1]], t[c][2], c, thr)
    (v, a, b), (s, c, d) = one("V"), one("T"); rows = lambda g: np.nonzero((g > 120).any(1))[0]; v0, v1 = int(rows(v).min()), int(rows(v).max()); s1 = int(rows(s).max()); h = v1 - v0; join = v0 + round(h * .58)
    out = np.zeros((v.shape[0], v.shape[1] + 40), int); lean = 0 if kind == "label" else .27; mid = lambda g, y: float(np.mean(np.nonzero(g[y] > 120)[0]))
    for y in range(v0 - 1, join + 1):
        q = min(v1, round(v0 + (y - v0) / .58)); dx = round(((v1 - y) - (v1 - q)) * lean); out[y, 20:20 + v.shape[1]] = np.maximum(out[y, 20:20 + v.shape[1]], np.roll(v[max(0, q)], dx))
    at = mid(out, join - 1)
    for y in range(join - 1, v1 + 2):
        ref = s[s1 - 5]; w = np.nonzero(ref > 40)[0]; m = mid(s, s1 - 5); L = int(w.min()); n = int(w.max()) - L + 1; X = at - (y - join) * lean - (m - L); x = int(X); e = X - x; soft = np.pad(ref[L:L + n], (0, 1)) * (1 - e) + np.pad(ref[L:L + n], (1, 0)) * e; out[y, x:x + n + 1] = np.maximum(out[y, x:x + n + 1], (soft if y <= v1 else soft / 4).astype(int))
    xs = np.nonzero((out > 120).any(0))[0]; return out, int(xs.min()), int(xs.max())


def rule_letters():   # shim's table of Custom Rules' letters and the drawn ones it lacks (mnmainrule.c mu_rl_letters, mu_label_glyphs.h)
    c = open(os.path.join(ROOT, "src/sourceport/extern/melee/src/melee/mn/mnmainrule.c"), encoding="utf-8").read(); c = c[c.index("mu_rl_letters[] = {"):]; c = c[:c.index("};")]
    at = {m[0]: tuple(map(int, m[1:])) for m in re.findall(r"\{ '(.)', (\d+), (\d+), (\d+) \}", c)}
    h = open(os.path.join(ROOT, "src/sourceport/game/include/mu_label_glyphs.h"), encoding="utf-8").read(); own = {m[0]: (int(m[1]), int(m[2])) for m in re.findall(r"\{ '(.)', (\d+), (\d+) \}", h[:h.index("mu_label_glyphs_px")])}
    px = h[h.index("mu_label_glyphs_px[9168] = {"):]; px = [int(x, 0) for x in re.findall(r"0x[0-9A-Fa-f]+|\d+", px[px.index("{"):px.index("};")])]
    return at, own, px


def rule_word(pics, text):
    at, own, px = rule_letters(); cols = []
    for ch in text:
        if ch == " ": cols.append(np.zeros((16, 7), int)); continue
        if ch in at:
            i, _, which = at[ch]; v = pics[i][..., 0].astype(int); on = (v >= 128).any(0); runs = []; x = 0
            while x < v.shape[1]:
                if on[x]:
                    s = x
                    while x < v.shape[1] and on[x]: x += 1
                    runs.append((s, x))
                else: x += 1
            s, e = runs[which]; cols.append(v[:, s:e])
        else:
            o, w = own[ch]; b = (w + 1) // 2; cols.append(np.array([[(px[o + y * b + x // 2] >> (0 if x % 2 else 4) & 15) * 17 for x in range(w)] for y in range(16)])[:, 1:-1])
        cols.append(np.zeros((16, 2), int))
    wide = np.concatenate([np.zeros((16, 1), int)] + cols, 1); W = 152
    if wide.shape[1] > W:
        e = np.linspace(0, wide.shape[1], W + 1); wide = np.stack([wide[:, int(e[i]):max(int(e[i]) + 1, int(e[i + 1]))].mean(1) for i in range(W)], 1).astype(int)
    out = np.zeros((16, W), np.uint8); out[:, :wide.shape[1]] = wide; return np.repeat(out[..., None], 4, 2)


def slippi():   # Slippi's own labels and Online Play's title, from the online-play mockup
    f = os.path.join(ROOT, "mockups", "online-play", "pack.js")
    if not os.path.isfile(f): return {}
    b = zlib.decompress(b64decode(re.search(r'PACK\s*=\s*["\'`]([^"\'`]+)', open(f, encoding="utf-8").read())[1])); n = struct.unpack("<I", b[:4])[0]; d = json.loads(b[4:4 + n]); b = b[4 + n:]
    def pic(i): w, h, k, at = d["tex"][i]; v = np.frombuffer(b, np.uint8, w * h * k, at).reshape(h, w, k); return np.repeat(v, 4, 2) if k == 1 else v
    tb = d["scenes"]["menu"]["models"]["MenMainCursor_Top"][3]["d"][0]["tex"][0]["tb"]; out = {"slp" + k.split(",")[0]: pic(tb[k]) for k in tb if k.endswith(",0")}
    out["titleOnlinePlay"] = pic(d["w"]["title"]); out["labelLobby"] = pic(d["w"]["lobby"]); return out


def extra(open_archive, add):
    src = open_archive("MnMaAll.usd"); a = hsd_inspect.Archive.__new__(hsd_inspect.Archive); a.d, a.roots, a.relocs = src.d, src.roots, src.rel
    get = lambda m, j: [np.array(a.decode(p), np.uint8).reshape(p["h"], p["w"], 4) for p in a.anim_pictures(m, j)]
    pics = {"c": get("MenMainCursor_Top", 3), "t": get("MenMainPanel_Top", 85), "m": get("MenMainPanel_Top", 84)}; out = {}; kind = [None]
    def pick(v, word, ch, t):
        if ch == "Y": return big_y(pics, kind[0])
        return glyph(v, word, ch, t)
    cm.glyph = pick; cm.LABEL["Y"] = cm.LABEL["V"]; cm.TITLE["Y"] = cm.TITLE["V"]
    for w in WORDS:
        for k, W, H, t, gap in (("label", 176, 30, 110, 3), ("title", 168, 28, 70, 0)): kind[0] = k; out[k + w] = add(cm.compose(pics, k, w, W, H, t, gap))
    # "CRT Recomp" fills its tab from end to end: a little narrower
    v = np.array(cm.compose(pics, "title", "CRTRecomp", 168, 28, 70, 0)); W = v.shape[1]; n = round(W * .86); xs = np.linspace(0, W, n + 1); thin = np.stack([v[:, int(xs[i]):max(int(xs[i]) + 1, int(np.ceil(xs[i + 1])))].mean(1) for i in range(n)], 1); wide = np.zeros_like(v); wide[:, (W - n) // 2:(W - n) // 2 + n] = thin.astype(v.dtype); out["titleCRTRecomp"] = add(wide)
    rl = get("MenMainCursorRl_Top", 7)
    for w in ("Online delay", "Offline delay", "Auto delay", "Variable delay", "Early inputs", "Input suggestions"): out["rule" + w] = add(rule_word(rl, w))
    for k, v in slippi().items(): out[k] = add(v.copy())
    return out
