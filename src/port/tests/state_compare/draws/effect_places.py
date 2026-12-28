#!/usr/bin/env python3
"""Where every effect lands on the picture, the game's against the preview's.

effect_starts.py counts what starts; this looks at where it is drawn. It found that Fountain of Dreams' hit effects
were drawn with the reflection's camera: started in the right number, and nowhere to be seen.

  python effect_places.py <game.gxd> <prev.gxd> [all]

Both files are recordings of the same match and frames (record.sh, or GXD_FRAMES with the recorder). For each effect
picture (a texture drawn straight from particles) in the main picture: how many are drawn a frame on each side, the
share that is in view, and how far apart the middles of the two sides' drawings are on the screen (in 640x480 dots,
the middle one of all frames). Random spread moves the middle a little; a wrong camera or place moves it a lot.
`all` prints every picture, else only those that look wrong."""
import sys
import numpy as np
import gxd


def screen(d):
    """x, y (640x480) of each drawing's middle, and whether it is in view."""
    p, c = d['proj'], d['centre']
    z = np.where(np.abs(c[:, 2]) < 1e-6, -1e-6, c[:, 2])
    x = (p[:, 0] * c[:, 0] + p[:, 1] * z) / -z
    y = (p[:, 2] * c[:, 1] + p[:, 3] * z) / -z
    seen = (np.abs(x) < 1) & (np.abs(y) < 1) & (c[:, 2] < 0)
    return 320 + 320 * x, 240 - 240 * y, seen


def rows(game, prev):
    out = []
    sides = []
    for g in (game, prev):
        # A frame's own picture is the pass with the most drawings (its reflection, shadows and bubbles come before it;
        # Pokemon Stadium's screen copies it, and what follows the copy is a pass of its own).
        f = g['frame'] - g['frame'].min()
        count = np.zeros((int(f.max()) + 1, int(g['pass'].max()) + 1), int)
        np.add.at(count, (f, g['pass']), 1)
        main = g['pass'] == count.argmax(1)[f]
        d = g[main & (g['direct'] != 0)]
        x, y, seen = screen(d)
        sides.append((d, x, y, seen))
    frames = np.intersect1d(np.unique(game['frame']), np.unique(prev['frame']))
    pictures = np.union1d(*(np.unique(s[0]['tex'][:, 0]) for s in sides))
    for t in pictures[pictures != 0]:   # (drawn without a picture: the HUD's plain boxes)
        far, n, seen = [], [0, 0], [0, 0]
        at = []
        for k, (d, x, y, v) in enumerate(sides):
            m = (d['tex'][:, 0] == t) & np.isin(d['frame'], frames)
            n[k] = int(m.sum())
            seen[k] = int(v[m].sum())
            at.append((d['frame'][m], x[m], y[m]))
        for f in np.intersect1d(np.unique(at[0][0]), np.unique(at[1][0])):
            a, b = ((np.median(q[1][q[0] == f]), np.median(q[2][q[0] == f])) for q in at)
            far.append(float(np.hypot(a[0] - b[0], a[1] - b[1])))
        out.append((int(t), n, seen, len(far), float(np.median(far)) if far else float('nan')))
    return out


def main():
    game, prev = gxd.load(sys.argv[1]), gxd.load(sys.argv[2])
    every = 'all' in sys.argv[3:]
    print('picture   game  ours   in view game/ours   frames  apart')
    wrong = 0
    for t, n, seen, both, far in sorted(rows(game, prev), key=lambda r: -max(r[1])):
        share = [seen[k] / n[k] if n[k] else float('nan') for k in (0, 1)]
        few = min(n) < 8
        bad = not few and (far > 60 or abs(share[0] - share[1]) > 0.25 or min(n) < 0.6 * max(n))
        bad = bad or (max(n) >= 20 and min(n) == 0)
        wrong += bad
        if bad or every:
            print('%08x %5d %5d   %8.2f %8.2f   %6d  %6.1f%s' % (t, n[0], n[1], share[0], share[1], both, far, '  <--' if bad and every else ''))
    print('%d of the pictures look wrong' % wrong)


if __name__ == '__main__':
    main()
