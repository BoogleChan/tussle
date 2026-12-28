"""Every field a replay keeps of a frame, the game played from found inputs against the real match.
python judge.py ORIGINAL.slp RESULTS (check.exe's VSLP_RESULTS)"""
import struct, sys
from slp import parse
r = parse(sys.argv[1]); R = open(sys.argv[2], 'rb').read()
ports = [i for i in range(4) if r['info'][0x61 + 0x24 * i] != 3]
names = ['action', 'x', 'y', 'facing', 'percent', 'shield', 'stocks', 'anim frame']; bad = dict.fromkeys(names, 0); worst = 0; any_ = n = other = 0
for i in range(len(R) // 68):
    for k, p in enumerate(ports):
        b = r['post'].get((i - 122, p, 0))
        if b is None: continue
        there, act, stocks, x, y, face, pct, shield, anim = struct.unpack_from('<BxHBxxx6f', R, 68 * i + 32 * k)
        w = (struct.unpack('>H', b[7:9])[0], *struct.unpack('>5f', b[9:29]), b[0x20], struct.unpack('>f', b[0x21:0x25])[0])
        g = (act, x, y, face, pct, shield, stocks, anim); n += 1
        d = [m for m, u, v in zip(names, g, w) if u != v and not (u != u and v != v)]
        for m in d: bad[m] += 1
        any_ += bool(d); worst = max(worst, abs(shield - w[5]))
print(n, 'player-frames,', any_, 'with any difference:', {k: v for k, v in bad.items() if v}, '; the shield at most %.2f of 60 off' % worst)
