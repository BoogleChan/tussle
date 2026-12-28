#!/usr/bin/env python3
"""Makes src/sourceport/game/include/mu_label_glyphs.h: the letters Melee's rules screens have no picture of.
(Two sets: the labels' mixed case, and the values' narrower capitals.)

Melee's rules labels (MnMaAll's MenMainCursorRl_Top, 152x16 I4: "Rules", "Time Limit", "Friendly Fire", ...) give
the letters - D F H I L P R S T a c d e f g h i k l m n o p r s t u w y. Our rows need others (b, v, x, B, C, O, W,
digits ...). Those are drawn here from BIZ UDPGothic Bold (Morisawa, SIL Open Font License 1.1; installed with
Windows 10 and later, and on Google Fonts), the free member of the UD Shin Go family whose letters are closest to
Melee's. Its size, width and weight were fitted to the disc's own letters (cap height to "H", x-height to "o", the
mean width and ink of each group: tools/label_glyphs.py --fit with the disc's MnMaAll.usd). The game keeps every
letter the disc has and takes only the rest from this table (mnmainrule.c, mu_rl_compose).

Run: python tools/label_glyphs.py [path to BIZ-UDGothicB.ttc]   (default C:/Windows/Fonts/BIZ-UDGothicB.ttc)
Needs Pillow. The header holds 4-bit pictures, not the font.
"""
import os
import sys

from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, '..', 'src', 'sourceport', 'game', 'include', 'mu_label_glyphs.h')
FONT = sys.argv[1] if len(sys.argv) > 1 else 'C:/Windows/Fonts/BIZ-UDGothicB.ttc'
INDEX = 1            # the proportional face, BIZ UDPGothic
H = 16               # the labels' height
BASE = 15            # the disc's baseline: "H" fills rows 1-14
SS = 8               # supersampling
# Fitted to the disc's letters (capitals and digits; small letters): size in pixels, width scale, extra weight.
CAPS = (17.5, 1.05, 0.2)
LOWER = (16.5, 1.05, 0.2)
# The values' capitals (MenMainCursorRl01/03/05_Top: TIME STOCK COIN BONUS, ON OFF AUTO, LOSER RANDOM ORDERED TURNS)
# are narrower: fitted the same way to them.
VALUE = (17.5, 0.9, 0.2)
CHARS = [chr(c) for c in range(0x21, 0x7F) if chr(c) not in '\\`']
VALUE_CHARS = [chr(c) for c in range(0x21, 0x61) if chr(c) not in '\\`']


def render(ch, fit=None):
    size, sx, bold = fit or (LOWER if ch.islower() else CAPS)
    font = ImageFont.truetype(FONT, int(size * SS), index=INDEX)
    im = Image.new('L', (64 * SS, H * SS), 0)
    ImageDraw.Draw(im).text((8 * SS, BASE * SS), ch, font=font, fill=255, anchor='ls',
                            stroke_width=int(round(bold * SS)), stroke_fill=255)
    w = int(64 * sx)
    im = im.resize((w * SS, H * SS)).resize((w, H), Image.BOX)
    px = [[(im.getpixel((x, y)) + 8) // 17 for x in range(w)] for y in range(H)]
    cols = [x for x in range(w) if any(px[y][x] >= 8 for y in range(H))]
    if not cols:
        return 0, []
    s, e = max(0, cols[0] - 1), min(w, cols[-1] + 2)   # the ink, with its soft edge
    return e - s, [[px[y][x] for x in range(s, e)] for y in range(H)]


def table(name, chars, fit, out):
    glyphs = []
    data = []
    for ch in chars:
        w, px = render(ch, fit)
        glyphs.append((ch, len(data), w))
        for y in range(H):
            row = px[y] if px else []
            for x in range(0, w, 2):
                a = row[x]
                b = row[x + 1] if x + 1 < w else 0
                data.append(a << 4 | b)
    out.append('static const MuLabelGlyph %s[%d] = {' % (name, len(glyphs)))
    line = '   '
    for ch, at, w in glyphs:
        item = " { %s, %d, %d }," % ("'\\''" if ch == "'" else "'%s'" % ch, at, w)
        if len(line) + len(item) > 116:
            out.append(line)
            line = '   '
        line += item
    out.append(line)
    out.append('};')
    out.append('static const unsigned char %s_px[%d] = {' % (name, len(data)))
    for i in range(0, len(data), 24):
        out.append('    ' + ' '.join('0x%02X,' % v for v in data[i:i + 24]))
    out.append('};')
    return len(glyphs), len(data)


def main():
    out = []
    out.append('/* Made by tools/label_glyphs.py: do not edit. The letters Melee\'s rules labels and values have no picture of,')
    out.append(' * drawn from BIZ UDPGothic Bold (Copyright 2022 The BIZ UDGothic Project Authors, Morisawa Inc.; SIL Open Font')
    out.append(' * License 1.1) at the disc letters\' size and weight. 16 rows each, two 4-bit texels a byte, the first high;')
    out.append(' * rows padded to whole bytes. The game uses a letter here only when the disc has none. */')
    out.append('#ifndef MU_LABEL_GLYPHS_H')
    out.append('#define MU_LABEL_GLYPHS_H')
    out.append('')
    out.append('typedef struct { char ch; unsigned short at; unsigned char w; } MuLabelGlyph;')
    out.append('enum { MU_LABEL_GLYPH_H = %d };' % H)
    out.append('/* The labels\' letters (rules rows\' names). */')
    n1 = table('mu_label_glyphs', CHARS, None, out)
    out.append('/* The values\' capitals (narrower). */')
    n2 = table('mu_value_glyphs', VALUE_CHARS, VALUE, out)
    out.append('')
    out.append('#endif')
    with open(OUT, 'w', newline='\n') as f:
        f.write('\n'.join(out) + '\n')
    print('wrote', os.path.normpath(OUT), n1, n2)


if __name__ == '__main__':
    main()
