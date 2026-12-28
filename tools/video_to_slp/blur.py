"""Clues as a video would give them, from exact ones. python blur.py IN.clues OUT.clues [round=0.5] [every=2] [hide=LENGTH,EVERY] [shift=1] [seed=1]

round  places rounded to a grid this wide (the search then takes any place within half of it)
noise  places moved at random by up to this much, instead of or on top of the grid
every  only one frame in so many is seen (2: a 30 fps video)
hide   LENGTH frames in a row not seen, a stretch beginning every EVERY frames
shift  each change of action seen up to this many frames early or late
The percent is always cut to a whole number, as the game shows it. An unseen frame keeps the last seen one's values, marked 2."""
import random, struct, sys
o = dict(a.split('=') for a in sys.argv[3:]); d = open(sys.argv[1], 'rb').read(); H = 4 + 0x138 + 20
grid = float(o.get('round', 0)); noise = float(o.get('noise', 0)); every = int(o.get('every', 1)); shift = int(o.get('shift', 0))
length, apart = map(int, o.get('hide', '0,1000000').split(',')); rnd = random.Random(int(o.get('seed', 1)))
C = [list(c) for c in struct.iter_unpack('<BBHfffff', d[H:])]; n = len(C) // 2
true = [c[2] for c in C]
if shift:
    for k in (0, 1):
        i = 1; last = 0
        while i < n:
            if true[2 * i + k] != true[2 * i - 2 + k]:
                at = max(last + 1, min(n - 1, i + rnd.randint(-shift, shift))); last = at
                a, b = true[2 * i - 2 + k], true[2 * i + k]
                for j in range(at, i): C[2 * j + k][2] = b
                for j in range(i, at): C[2 * j + k][2] = a
            i += 1
out = bytearray(b'BLUR' + d[4:H] + struct.pack('<fi', grid / 2 + noise, shift)); hidden = 0
for i in range(n):
    seen = i < 124 or (i % every == 0 and not (i % apart < length))
    for k in (0, 1):
        c = C[2 * i + k]
        for m in (3, 4):
            c[m] += rnd.uniform(-noise, noise)
            if grid: c[m] = round(c[m] / grid) * grid
        c[6] = float(int(c[6]))
        if not seen: c = was[k][:]; c[0] = 2; hidden += 1
        else: was = [None, None] if i == 0 and k == 0 else was; was[k] = c
        out += struct.pack('<BBHfffff', *c)
open(sys.argv[2], 'wb').write(out); print(n, 'frames,', hidden // 2, 'not seen')
