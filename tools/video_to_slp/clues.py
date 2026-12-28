"""A replay's clues without its inputs: what the search is allowed to see. python clues.py GAME.slp OUT.clues CODES_HEX

Per frame and player: action, place, facing, percent, stocks, and how far into the action the pose is (the search uses it
only for attacks and specials, and only to within a frame and a half, about what a video shows). Also the match's setup and its first random seed.
The inputs, the other seeds, speeds and shields stay behind."""
import struct, sys
from slp import parse
r = parse(sys.argv[1]); info = r['info']
ports = [i for i in range(4) if info[0x61 + 0x24 * i] != 3]
assert len(ports) == 2, 'two players only'
last = max(k[0] for k in r['post'])
with open(sys.argv[2], 'wb') as o:
    o.write(b'CLUE' + info + struct.pack('<IIBBBxii', r['rseed'], int(sys.argv[3], 16), r['start'][0x1A1 - 1] if len(r['start']) > 0x1A1 else 0, ports[0], ports[1], -123, last))
    for fr in range(-123, last + 1):
        for p in ports:
            b = r['post'].get((fr, p, 0))
            if b is None: o.write(bytes(24)); continue
            x, y, face, pct = struct.unpack('>ffff', b[9:25])
            o.write(struct.pack('<BBHfffff', 1, b[0x20], struct.unpack('>H', b[7:9])[0], x, y, face, pct, struct.unpack('>f', b[0x21:0x25])[0]))
print(last)
