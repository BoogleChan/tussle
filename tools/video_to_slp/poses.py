"""How far into its animation each fighter is, the game from found inputs against the real match (for working on the search).
python poses.py ORIGINAL.slp RESULTS FROM TO"""
import struct, sys
from slp import parse
r = parse(sys.argv[1]); R = open(sys.argv[2], 'rb').read()
ports = [i for i in range(4) if r['info'][0x61 + 0x24 * i] != 3]
for f in range(int(sys.argv[3]), int(sys.argv[4]) + 1):
    o = []
    for k, p in enumerate(ports):
        b = r['post'][(f, p, 0)]; v = struct.unpack_from('<BxHBxxx6f', R, 68 * (f + 122) + 32 * k); a = struct.unpack('>f', b[0x21:0x25])[0]
        o.append('%4d anim %.3f true %.3f %s' % (v[1], v[8], a, '' if abs(v[8] - a) < 1e-4 or a != a else '***'))
    print(f, ' | '.join(o))
