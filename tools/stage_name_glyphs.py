#!/usr/bin/env python3
"""Makes src/sourceport/game/include/mu_stage_glyphs.h: where the stage select's stage name plates keep each letter,
and the letters they have no picture of.

The stage select's name plate (MnSlMap's MnSelectStageDataTable+0x40, joint 2: thirty 224x56 I4 pictures in its
texture animation, one per stage) writes each stage in two lines: a small upright serif line on rows 0-16 (the
series: "Mushroom Kingdom") and a big condensed italic line on rows 17-55 ("Princess Peach's Castle"). The game
(shim/mu_letters.c) writes our own words in both lines from those letters, cut from the plates as it runs:

- A letter is a run of lit columns (a texel of 8 or more) in its line's rows. The italic line is straightened first:
  row y moves left by round(SLANT * (BASE - y)) columns, so its letters stand apart; the game leans the line back
  when it writes it.
- The plates' letters often touch, so a plate gives fewer runs than letters. This tool lines the runs up with each
  plate's known text (the widths each letter usually has), and keeps the letters that are a run of their own: the
  plate, how many runs it has (so another disc whose plates differ is noticed), and which run.
- The letters no plate has come from fonts fitted to the plates' own letters (height, width, weight): the small line
  from BIZ UDPMincho Medium, the big line from BIZ UDPGothic Bold (both Morisawa, SIL Open Font License 1.1,
  installed with Windows 10 and later, and on Google Fonts).

Run: python tools/stage_name_glyphs.py <MnSlMap.usd from the player's disc> [fonts folder]
Needs Pillow and numpy. The header holds the letters' places (numbers) and 4-bit font pictures, nothing from the disc.
"""
import os
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from hsd_inspect import Archive  # noqa: E402

OUT = os.path.join(HERE, '..', 'src', 'sourceport', 'game', 'include', 'mu_stage_glyphs.h')
LIT = 8
SS = 8
# The plates' texts, in the texture animation's order (NTSC 1.02; the last is RANDOM, no small line).
SMALL = ["Mushroom Kingdom", "Mushroom Kingdom", "DK Island", "DK Island", "Termina", "Hyrule", "Planet Zebes",
         "Planet Zebes", "Yoshi's Island", "Yoshi's Island", "Dream Land", "Dream Land", "Lylat System",
         "Lylat System", "Kanto", "Kanto Skies", "F-Zero Grand Prix", "F-Zero Grand Prix", "Eagleland", "Eagleland",
         "Mushroom", "Mushroom", "Infinite Glacier", "Superflat World", "Special Stages", "Special Stages",
         "Past Stages", "Past Stages", "Past Stages", ""]
BIG = ["Princess Peach's Castle", "Rainbow Cruise", "Kongo Jungle", "Jungle Japes", "Great Bay", "Temple",
       "Brinstar", "Brinstar Depths", "Yoshi's Story", "Yoshi's Island", "Fountain of Dreams", "Green Greens",
       "Corneria", "Venom", "Pok\u00e9mon Stadium", "Pok\u00e9 Floats", "Mute City", "Big Blue", "Onett", "Fourside",
       "Kingdom", "Kingdom II", "Icicle Mountain", "Flat Zone", "Battlefield", "Final Destination", "Dream Land",
       "Yoshi's Island", "Kongo Jungle", "RANDOM"]
# The lines: first row, rows, baseline row, slant (numerator, denominator), the font and how it was fitted.
LINES = {
    'small': dict(y0=0, h=17, base=13, sn=0, sd=10, texts=SMALL, font='BIZ-UDMinchoM.ttc', index=1),
    'big': dict(y0=17, h=39, base=33, sn=3, sd=10, texts=BIG, font='BIZ-UDGothicB.ttc', index=1),
}
CHARS = [chr(c) for c in range(0x21, 0x7F) if chr(c) not in '\\`']


def shift(y, line):
    """Columns row y (of the line) moves left when the line is straightened: the C code's rounding."""
    t = line['sn'] * (line['base'] - y)
    d = line['sd']
    return (t + d // 2) // d if t >= 0 else -((-t + d // 2) // d)


def runs(px, line):
    """Runs of lit columns of the straightened line: (start, end) in straightened columns (+32)."""
    h, w = px.shape
    lit = np.zeros(w + 64, bool)
    for y in range(h):
        for x in np.nonzero(px[y] >= LIT)[0]:
            lit[x - shift(y, line) + 32] = True
    out, x = [], 0
    while x < len(lit) and len(out) < 48:
        if lit[x]:
            s = x
            while x < len(lit) and lit[x]:
                x += 1
            out.append((s, x))
        else:
            x += 1
    return out


def cut(px, line, s, e):
    """The letter in straightened columns s-1 .. e (a soft column each side), upright."""
    h = px.shape[0]
    w = e - s + 2
    out = np.zeros((h, w), int)
    for y in range(h):
        for x in range(px.shape[1]):
            xx = x - shift(y, line) + 32
            if s - 1 <= xx <= e:
                out[y][xx - (s - 1)] = max(out[y][xx - (s - 1)], px[y][x])
    return out


def align(r, text, ew):
    """Splits text over the runs, each a run's letters, nearest the usual widths."""
    n, m = len(r), len(text)
    inf = float('inf')
    best = [[inf] * (m + 1) for _ in range(n + 1)]
    prev = [[0] * (m + 1) for _ in range(n + 1)]
    best[0][0] = 0
    for i in range(1, n + 1):
        w = r[i - 1][1] - r[i - 1][0]
        for j in range(i, m + 1):
            for k in range(i - 1, j):
                if best[i - 1][k] == inf:
                    continue
                v = best[i - 1][k] + (w - sum(ew.get(c, 12) for c in text[k:j])) ** 2 + (j - k - 1) * 4
                if v < best[i][j]:
                    best[i][j], prev[i][j] = v, k
    if best[n][m] == inf:
        return None
    out, j = [], m
    for i in range(n, 0, -1):
        k = prev[i][j]
        out.append((i - 1, text[k:j]))
        j = k
    return out[::-1]


def survey(pics, line):
    """Each letter's place: (picture, runs, which), the most usual width of its kind; and the letters themselves."""
    ew, got = {}, {}
    for _ in range(3):
        got = {}
        for i, p in enumerate(pics):
            band = p[line['y0']:line['y0'] + line['h']]
            r = runs(band, line)
            text = line['texts'][i].replace(' ', '')
            if not text or not r or len(r) > len(text):
                continue
            al = align(r, text, ew)
            for k, g in al or []:
                if len(g) == 1 and ord(g) < 0x7F:
                    got.setdefault(g, []).append((i, len(r), k, r[k][1] - r[k][0]))
        ew = {c: float(np.median([w for *_, w in v])) for c, v in got.items()}
    places = {}
    letters = {}
    for c, v in got.items():
        # Some plates lean more than others (Onett, Venom): a letter must stand upright once straightened.
        ok = []
        for i, n, k, w in v:
            band = pics[i][line['y0']:line['y0'] + line['h']]
            r = runs(band, line)
            a = cut(band, line, r[k][0], r[k][1])
            if line['sn'] == 0 or (abs(lean(a)) <= 0.08 and abs(lean(a, edge=True)) <= 0.12):
                ok.append((abs(w - ew[c]), i, n, k, a))
        if ok:
            _, i, n, k, a = min(ok, key=lambda t: (t[0], t[1]))
            places[c] = (i, n, k)
            letters[c] = a
    return places, letters


def lean(a, edge=False):
    """How far a letter's ink (its rows' centres, or with edge its left edge) moves right per row up."""
    ys, xs = [], []
    for y in range(a.shape[0]):
        row = a[y].astype(float)
        if row.sum() > 0:
            ys.append(y)
            xs.append(np.nonzero(row >= LIT)[0][0] if edge and (row >= LIT).any() else
                      (row * np.arange(len(row))).sum() / row.sum())
    if len(ys) < 4:
        return 0.0
    return -float(np.polyfit(ys, xs, 1)[0])


def measure(letters):
    """Cap height, x-height (rows with ink >= LIT), mean width, mean ink of upright letters."""
    def rows(a):
        ys = np.nonzero((a >= LIT).any(1))[0]
        return (ys[0], ys[-1]) if len(ys) else (0, 0)
    caps = [c for c in letters if c.isupper()]
    low = [c for c in letters if c in 'acemnorsuvwxz']
    cap = np.median([rows(letters[c])[1] - rows(letters[c])[0] + 1 for c in caps])
    xh = np.median([rows(letters[c])[1] - rows(letters[c])[0] + 1 for c in low]) if low else cap * 0.7
    width = np.mean([letters[c].shape[1] for c in letters if c.isalpha()])
    ink = np.mean([letters[c].sum() / max(1, letters[c].shape[1]) for c in letters if c.isalpha()])
    return cap, xh, width, ink


def render(fontfile, index, ch, size, sx, bold, line):
    font = ImageFont.truetype(fontfile, int(size * SS), index=index)
    h = line['h']
    im = Image.new('L', (96 * SS, h * SS), 0)
    ImageDraw.Draw(im).text((16 * SS, (line['base'] + 1) * SS), ch, font=font, fill=255, anchor='ls',
                            stroke_width=int(round(bold * SS)), stroke_fill=255)
    w = int(96 * sx)
    im = im.resize((w * SS, h * SS)).resize((w, h), Image.BOX)
    px = (np.array(im).astype(int) + 8) // 17
    cols = np.nonzero((px >= LIT).any(0))[0]
    if not len(cols):
        return np.zeros((h, 0), int)
    return px[:, max(0, cols[0] - 1):min(w, cols[-1] + 2)]


def fit(fontfile, index, letters, line):
    """Size, width scale and weight that give the plates' cap height, x-height, width and ink."""
    cap, xh, width, ink = measure(letters)
    some = {c: letters[c] for c in list(letters)[:14]}
    cap, xh, width, ink = measure(some)

    def err(size, sx, bold):
        c2, x2, w2, i2 = measure({c: render(fontfile, index, c, size, sx, bold, line) for c in some})
        return ((c2 - cap) / cap) ** 2 * 4 + ((x2 - xh) / xh) ** 2 * 4 + ((w2 - width) / width) ** 2 + \
            ((i2 - ink) / ink) ** 2
    # One at a time, a few rounds: the height (size), then the width, then the weight.
    size, sx, bold = line['h'] * 0.9, 0.85, 0.1
    for _ in range(3):
        size = min(np.arange(line['h'] * 0.5, line['h'] * 1.6, 0.5), key=lambda v: err(v, sx, bold))
        sx = min((0.6, 0.65, 0.7, 0.75, 0.8, 0.85, 0.9, 0.95, 1.0, 1.05, 1.1), key=lambda v: err(size, v, bold))
        bold = min((0.0, 0.1, 0.2, 0.3, 0.45, 0.6), key=lambda v: err(size, sx, v))
    return size, sx, bold


def table(name, rows_h, glyphs, out):
    data, items = [], []
    for ch, px in glyphs:
        w = px.shape[1]
        items.append((ch, len(data), w))
        for y in range(rows_h):
            for x in range(0, w, 2):
                a = px[y][x]
                b = px[y][x + 1] if x + 1 < w else 0
                data.append(int(a) << 4 | int(b))
    out.append('static const MuStageGlyph %s[%d] = {' % (name, len(items)))
    line = '   '
    for ch, at, w in items:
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


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    fonts = sys.argv[2] if len(sys.argv) > 2 else 'C:/Windows/Fonts'
    arc = Archive(sys.argv[1])
    pics = []
    for img in arc.anim_pictures('MnSelectStageDataTable+0x40', 2):
        pics.append(np.array([[c[0] // 17 for c in row] for row in arc.decode(img)]))
    if len(pics) != 30 or any(p.shape != (56, 224) for p in pics):
        print('not the NTSC stage name plates: %d pictures' % len(pics))
        return 1
    out = ['/* Made by tools/stage_name_glyphs.py from the stage select\'s name plates: do not edit. Where each plate',
           ' * keeps its letters (numbers only), and the letters no plate has, drawn from BIZ UDPMincho Medium (the',
           ' * small line) and BIZ UDPGothic Bold (the big line) (Copyright The BIZ UDMincho / BIZ UDGothic Project',
           ' * Authors, Morisawa Inc.; SIL Open Font License 1.1), fitted to the plates\' letters. Upright (the big',
           ' * line is leaned when written), two 4-bit texels a byte, the first high, rows padded to whole bytes. */',
           '#ifndef MU_STAGE_GLYPHS_H', '#define MU_STAGE_GLYPHS_H', '',
           'typedef struct { char ch; unsigned short at; unsigned char w; } MuStageGlyph;',
           'typedef struct { char ch; unsigned char image, count, which; } MuStageLetterAt;']
    for key, line in LINES.items():
        places, letters = survey(pics, line)
        size, sx, bold = fit(os.path.join(fonts, line['font']), line['index'], letters, line)
        print('%s: %d letters on the plates (%s); font size %.1f width %.2f weight %.2f' %
              (key, len(places), ''.join(sorted(places)), size, sx, bold))
        up = key.upper()
        out.append('')
        out.append('/* The %s line: rows %d-%d of a plate, baseline row %d, leaning %d/%d of a column a row. */' %
                   (key, line['y0'], line['y0'] + line['h'] - 1, line['y0'] + line['base'], line['sn'], line['sd']))
        out.append('enum { MU_STAGE_%s_Y0 = %d, MU_STAGE_%s_H = %d, MU_STAGE_%s_BASE = %d, MU_STAGE_%s_SN = %d, '
                   'MU_STAGE_%s_SD = %d };' % (up, line['y0'], up, line['h'], up, line['base'], up, line['sn'], up,
                                               line['sd']))
        out.append('static const MuStageLetterAt mu_stage_%s_at[%d] = {' % (key, len(places)))
        row = '   '
        for c in sorted(places):
            i, n, k = places[c]
            item = " { %s, %d, %d, %d }," % ("'\\''" if c == "'" else "'%s'" % c, i, n, k)
            if len(row) + len(item) > 116:
                out.append(row)
                row = '   '
            row += item
        out.append(row)
        out.append('};')
        glyphs = [(c, render(os.path.join(fonts, line['font']), line['index'], c, size, sx, bold, line))
                  for c in CHARS if c not in places]
        table('mu_stage_%s_glyphs' % key, line['h'], [g for g in glyphs if g[1].shape[1] > 0], out)
        # A preview of the line's letters, plates' then drawn, for checking (never commit it).
        if len(sys.argv) > 3:
            allc = [letters[c] for c in sorted(places)] + [g[1] for g in glyphs if g[1].shape[1] > 0]
            prev = np.zeros((line['h'], sum(a.shape[1] + 2 for a in allc)), int)
            x = 0
            for a in allc:
                prev[:, x:x + a.shape[1]] = a
                x += a.shape[1] + 2
            Image.fromarray((prev * 17).astype(np.uint8)).save(os.path.join(sys.argv[3], 'stage_%s.png' % key))
    out += ['', '#endif']
    with open(OUT, 'w', newline='\n') as f:
        f.write('\n'.join(out) + '\n')
    print('wrote', os.path.normpath(OUT))
    return 0


if __name__ == '__main__':
    sys.exit(main())
