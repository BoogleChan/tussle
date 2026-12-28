#!/usr/bin/env python3
"""Makes src/sourceport/game/include/mu_sound_glyphs.h: the block letters Melee's Sound screen has no picture of.

The screen's words (STEREO, MONO, SOUNDS, MUSIC) and Sound Test's (A, B, PLAY, FADE OUT) give most capitals; the
Options > Sound and Video pages of slippi-crt-recomp (shim/mu_menu_kit.c) also need V W X G H K Z J Q, the digits and signs. They are drawn
here from shapes measured on the disc's letters: 16 high, uprights 5 wide, level strokes 3.6. No font and nothing from
the disc is used. The same shapes as the agreed mockup's (tools/melee_mockup/examples/sound-menu/mockup.js, controllers-menu/mockup.js).

Run: python tools/sound_menu_glyphs.py   (needs numpy)
The header holds 4-bit pictures at twice that size, 32 high, two texels a byte, the first high.
"""
import os
import numpy as np

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'src', 'sourceport', 'game', 'include',
                   'mu_sound_glyphs.h')
SCALE, SS = 2, 8
V, H = 5, 3.6


def box(x, y, w, h, r=(0, 0, 0, 0)):   # r: top left, top right, bottom right, bottom left
    return ('box', x, y, w, h, tuple(r) if isinstance(r, (tuple, list)) else (r,) * 4)


def poly(*p):
    return ('poly', p)


def cut(x, y, w, h):
    return ('cut', x, y, w, h)


RING = [box(0, 0, V, 16, (2, 0, 0, 2)), box(11, 0, V, 16, (0, 2, 2, 0)), box(1, 0, 14, H), box(1, 12.4, 14, H)]
GLYPHS = {
    'V': (18, [poly((0, 0), (5.4, 0), (9, 11), (12.6, 0), (18, 0), (12, 16), (6, 16))]),
    'W': (25, [poly((0, 0), (5, 0), (7.5, 10.5), (10.4, 0), (14.6, 0), (17.5, 10.5), (20, 0), (25, 0), (20.4, 16),
                    (15.2, 16), (12.5, 6.8), (9.8, 16), (4.6, 16))]),
    'X': (18, [poly((0, 0), (6, 0), (18, 16), (12, 16)), poly((12, 0), (18, 0), (6, 16), (0, 16))]),
    'H': (16, [box(0, 0, V, 16), box(11, 0, V, 16), box(0, 6.2, 16, H)]),
    'G': (16, [box(0, 0, V, 16, (2, 0, 0, 2)), box(1, 0, 15, H, (2, 2, 0, 0)), box(1, 12.4, 15, H, (0, 0, 2, 2)),
               box(11, 7, V, 9, (0, 0, 2, 0)), box(8.4, 7, 7.6, 3.2)]),
    '0': (16, RING),
    '1': (9, [box(4, 0, V, 16), poly((0, 3.6), (4, 0), (4, 3.6))]),
    '2': (16, [box(0, 0, 16, H, (1, 2, 0, 0)), box(11, 0, V, 9.8, (0, 2, 2, 0)), box(0, 6.2, 16, H, (2, 0, 2, 0)),
               box(0, 6.2, V, 9.8, (2, 0, 0, 0)), box(0, 12.4, 16, H)]),
    '3': (16, [box(0, 0, 16, H, (1, 2, 0, 0)), box(11, 0, V, 16, (0, 2, 2, 0)), box(3, 6.2, 12, H),
               box(0, 12.4, 16, H, (0, 0, 2, 1))]),
    '4': (16, [box(0, 0, V, 9.8), box(10, 0, V, 16), box(0, 7.6, 16, H)]),
    '5': (16, [box(0, 0, 16, H), box(0, 0, V, 9.8), box(0, 6.2, 16, H, (0, 2, 0, 0)), box(11, 6.2, V, 9.8, (0, 2, 2, 0)),
               box(0, 12.4, 16, H, (0, 0, 2, 1))]),
    '6': (16, [box(0, 0, V, 16, (2, 0, 0, 2)), box(1, 0, 14, H), box(1, 6.2, 15, H, (0, 2, 0, 0)),
               box(11, 6.2, V, 9.8, (0, 2, 2, 0)), box(1, 12.4, 14, H)]),
    '7': (15, [box(0, 0, 15, H, (0, 1, 0, 0)), poly((10, 3), (15, 3), (9, 16), (4, 16))]),
    '8': (16, RING + [box(1, 6.2, 14, H)]),
    '9': (16, [box(11, 0, V, 16, (0, 2, 2, 0)), box(1, 12.4, 14, H), box(0, 6.2, 15, H, (0, 0, 0, 2)),
               box(0, 0, V, 9.8, (2, 0, 0, 2)), box(1, 0, 14, H)]),
    'K': (17, [box(0, 0, V, 16), poly((4, 8.6), (11, 0), (17, 0), (8.6, 10)), poly((6.4, 7), (10.4, 5.4), (17, 16), (11, 16))]),
    '.': (5, [box(0, 11.6, 4.6, 4.4)]),
    '-': (10, [box(0, 6.2, 10, H)]),
    '+': (13, [box(0, 6.2, 13, H), box(4.7, 1.6, H, 12.8)]),
    ':': (5, [box(0, 3, 4.6, 4.4), box(0, 10, 4.6, 4.4)]),
    'Z': (16, [box(0, 0, 16, H), box(0, 12.4, 16, H), poly((9.6, 3), (16, 3), (6.4, 13), (0, 13))]),
    'J': (15, [box(10, 0, V, 16, (0, 0, 2, 0)), box(0, 12.4, 14, H, (0, 0, 0, 2)), box(0, 10, V, 6, (0, 0, 0, 2))]),
    'Q': (18, RING + [poly((8, 9), (12, 9), (18, 16), (13, 16))]),
    '/': (11, [poly((6.4, 0), (11, 0), (4.6, 16), (0, 16))]),
    '\\': (11, [poly((0, 0), (4.6, 0), (11, 16), (6.4, 16))]),
    '[': (9, [box(0, 0, V, 16), box(0, 0, 9, H), box(0, 12.4, 9, H)]),
    ']': (9, [box(4, 0, V, 16), box(0, 0, 9, H), box(0, 12.4, 9, H)]),
    '=': (12, [box(0, 3, 12, H), box(0, 9.4, 12, H)]),
    ',': (6, [poly((1, 10), (6, 10), (6, 13), (3, 16), (0, 16), (1.4, 14))]),
    ';': (6, [box(1, 3, 4.6, 4.4), poly((1, 10), (6, 10), (6, 13), (3, 16), (0, 16), (1.4, 14))]),
    "'": (5, [poly((0, 0), (5, 0), (4, 7), (1, 7))]),
    '`': (7, [poly((0, 0), (4.6, 0), (7, 5), (4, 5))]),
    '%': (23, [box(0, 0, 10, 9, 1.6), cut(3.4, 2.8, 3.2, 3.4), box(13, 7, 10, 9, 1.6), cut(16.4, 9.8, 3.2, 3.4),
               poly((15.5, 0), (19.5, 0), (7.5, 16), (3.5, 16))]),
}


def draw(w, shapes):
    n = SCALE * SS
    y, x = np.mgrid[0:16 * n, 0:w * n]
    x, y = (x + .5) / n, (y + .5) / n
    lit = np.zeros(x.shape, bool)
    for s in shapes:
        if s[0] == 'poly':
            p, inside = s[1], np.zeros(x.shape, bool)
            for (x0, y0), (x1, y1) in zip(p, p[1:] + p[:1]):
                if y0 != y1:
                    inside ^= ((y0 > y) != (y1 > y)) & (x < x0 + (y - y0) * (x1 - x0) / (y1 - y0))
            lit |= inside
            continue
        _, bx, by, bw, bh = s[:5]
        inside = (x >= bx) & (x < bx + bw) & (y >= by) & (y < by + bh)
        if s[0] == 'cut':
            lit &= ~inside
            continue
        for r, cx, cy, sx, sy in zip(s[5], (bx, bx + bw, bx + bw, bx), (by, by, by + bh, by + bh), (1, -1, -1, 1), (1, 1, -1, -1)):
            if r:
                dx, dy = (cx + sx * r - x) * sx, (cy + sy * r - y) * sy
                inside &= ~((dx > 0) & (dy > 0) & (dx * dx + dy * dy > r * r))
        lit |= inside
    a = lit.reshape(16 * SCALE, SS, w * SCALE, SS).mean((1, 3))
    return np.rint(a * 15).astype(int)


def main():
    at, px = [], []
    for c, (w, shapes) in GLYPHS.items():
        g = draw(w, shapes)
        at.append("{ '%s', %d, %d }" % ({"'": "\\'", '\\': '\\\\'}.get(c, c), g.shape[1], len(px)))
        for row in g:
            for i in range(0, len(row), 2):
                px.append(int(row[i]) << 4 | (int(row[i + 1]) if i + 1 < len(row) else 0))
    with open(OUT, 'w', newline='\n') as f:
        f.write('/* Made by tools/sound_menu_glyphs.py: the block letters Melee\'s Sound screen lacks, drawn by us.\n'
                ' * 32 high, 4 bits a texel, the first of a byte high; at: the first byte of its picture. */\n'
                '#ifndef MU_SOUND_GLYPHS_H\n#define MU_SOUND_GLYPHS_H\n'
                'typedef struct { char c; unsigned char w; unsigned short at; } MuSoundGlyph;\n'
                'static const MuSoundGlyph mu_sound_glyphs[] = {\n    %s\n};\n' % ', '.join(at))
        f.write('static const unsigned char mu_sound_glyph_px[] = {\n')
        for i in range(0, len(px), 32):
            f.write('    ' + ','.join(str(v) for v in px[i:i + 32]) + ',\n')
        f.write('};\n#endif\n')
    print(os.path.normpath(OUT), len(GLYPHS), 'letters,', len(px), 'bytes')


main()
