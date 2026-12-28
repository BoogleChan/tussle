#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""The disc's pictures the timeline mockup uses, as art.js. Run from the repository's root.

    python tools/melee_mockup/examples/replay-timeline-2/art.py <folder of extracted disc files> <out folder>

The output comes from the disc: never commit it. Needs NumPy and Pillow.
"""
import base64, io, json, os, struct, sys
sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", ".."))
from gx_textures import decode, size_of
from PIL import Image, ImageFilter
folder, out = sys.argv[1:3]


def picture(name, at):
    """The picture whose description is at `at` in the file's data (with the first palette kept beside it)."""
    b = open(os.path.join(folder, name), "rb").read()
    ds, nr = struct.unpack_from(">II", b, 4); d = b[32:32 + ds]
    u = lambda o: struct.unpack_from(">I", d, o)[0]
    a, w, h, fmt = struct.unpack_from(">IHHI", d, at); pal, palfmt = None, 0
    if fmt in (8, 9, 10):
        rel = struct.unpack_from(">%dI" % nr, b, 32 + ds); R = set(rel); t = None
        for q in rel:                                  # a texture: picture, palette
            if u(q) == at and q + 4 in R: t = u(q + 4); break
        for q in rel if t is None else ():             # an animated one: a table of pictures, a table of palettes
            if q + 4 not in R or u(q) not in R: continue
            for k in range(300):
                i, j = u(q) + 4 * k, u(q + 4) + 4 * k
                if i not in R or j not in R: break
                if u(i) == at: t = u(j); break
            if t is not None: break
        palfmt = u(t + 4); pal = d[u(t):u(t) + 2 * struct.unpack_from(">H", d, t + 12)[0]] + bytes(1024)
    return Image.fromarray(decode(fmt, d[a:a + size_of(fmt, w, h)], w, h, pal, palfmt)[:h, :w], "RGBA")


def tight(m, sides_only=False):
    x0, y0, x1, y1 = m.getchannel("A").point(lambda v: 255 if v > 24 else 0).getbbox()
    return m.crop((x0, 0, x1, m.height) if sides_only else (x0, y0, x1, y1))


def outlined(m, r=2):                                  # SDs, as the records' KOs is: white, with a black edge
    big = Image.new("RGBA", (m.width + 2 * r, m.height + 2 * r)); big.paste(m, (r, r))
    edge = big.getchannel("A").filter(ImageFilter.MaxFilter(2 * r + 1)); o = Image.new("RGBA", big.size, (0, 0, 0, 255)); o.putalpha(edge)
    return Image.alpha_composite(o, big)


HUD, CAM = "IfAll.usd", picture("IfVsCam.usd", 0x254)
art = {str(i): tight(picture(HUD, o), True) for i, o in enumerate((0x54, 0x12c4, 0x12dc, 0x12f4, 0x130c, 0x1324, 0x133c, 0x1354, 0x136c, 0x1384))}
art["%"] = tight(picture(HUD, 0x2b8), True)
kos = tight(picture("MnMaAll.usd", 0x17cd80)); art["KOs"] = kos
art["KO"] = kos.crop((0, 0, 49, kos.height))
sds = tight(picture("GmRst.usd", 0x6f48)); art["SD"] = outlined(sds.crop((0, 0, round(sds.width * .735), sds.height)))
art["Go"] = tight(picture(HUD, 0x64748)); art["Game"] = tight(picture(HUD, 0x76088))
art["Hits"] = tight(picture("GmTrain.usd", 0x22b0)); art["arrow"] = tight(picture(HUD, 0xd3654)).transpose(Image.FLIP_LEFT_RIGHT)
for k, box in {"updown": (0, 0, 20, 29), "dpad": (106, 0, 137, 30), "C": (0, 33, 20, 52), "A": (106, 31, 121, 48), "stick": (121, 29, 141, 50),
               "Y": (227, 0, 247, 23), "X": (227, 28, 246, 50), "B": (338, 31, 354, 50)}.items(): art["btn" + k] = tight(CAM.crop(box))
art["btnZ"] = tight(picture("IfVsCam.usd", 0x504).crop((0, 0, 72, 13)))
lr = picture("IfVsCam.usd", 0x3ac); art["btnL"] = tight(lr.crop((0, 0, 40, 15))); art["btnR"] = tight(lr.crop((40, 0, 80, 15)))
for k, o in {"spark": 0x116244, "shield": 0x134de0, "slash": 0x113da8, "dust": 0x114c04}.items(): art[k] = picture("EfCoData.dat", o)
art["fist"] = tight(picture("MnSlChr.usd", 0x10008))


def url(m):
    f = io.BytesIO(); m.save(f, "PNG"); return "data:image/png;base64," + base64.b64encode(f.getvalue()).decode()


open(os.path.join(out, "art.js"), "w").write("const ART=" + json.dumps({k: url(m) for k, m in art.items()}) + ";\n")
if len(sys.argv) > 3:                                  # a sheet, to look at
    s = Image.new("RGB", (1200, 420), (60, 70, 90)); x = y = 4; high = 0
    for k, m in art.items():
        m = m.resize((m.width * 2, m.height * 2)) if m.width < 130 else m
        if x + m.width > 1196: x, y, high = 4, y + high + 4, 0
        s.paste(m, (x, y), m); x += m.width + 6; high = max(high, m.height)
    s.save(sys.argv[3])
