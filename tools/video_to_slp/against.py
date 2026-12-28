"""Found inputs beside the true ones. python against.py CLUES FOUND TRUTH [first last]. Without a range: the totals."""
import struct, sys, math
C = open(sys.argv[1], 'rb').read()[4 + 0x138 + 20:]
rd = lambda p: list(struct.iter_unpack('<4bBxH', open(p, 'rb').read()))
F, T = rd(sys.argv[2]), rd(sys.argv[3])
clue = lambda i: struct.unpack_from('<BBHfffff', C, 24 * i)
if len(sys.argv) > 4:
    for fr in range(int(sys.argv[4]), int(sys.argv[5]) + 1):
        for k in (0, 1):
            i = (fr + 123) * 2 + k; c = clue(i); s = lambda v: '[%d,%d %d,%d %d %x]' % v
            print('%5d P%d %3d %9.4f %9.4f %+d %6.2f  found %-26s true %s' % (fr, k + 1, c[2], c[3], c[4], c[5], c[6], s(F[i]) if i < len(F) else '-', s(T[i])))
else:
    n = min(len(F), len(T)); same = near = press = pressed = 0
    zone = lambda x, y: 0 if math.hypot(x, y) < 23 else 1 + round(math.atan2(y, x) / (math.pi / 4)) % 8
    for a, b in zip(F[:n], T[:n]):
        same += zone(a[0], a[1]) == zone(b[0], b[1]); near += (a[5] & 0xF70) == (b[5] & 0xF70)
    print('%d player-frames: the stick in the same eighth %.1f%%, the same buttons %.1f%%' % (n, 100 * same / n, 100 * near / n))
