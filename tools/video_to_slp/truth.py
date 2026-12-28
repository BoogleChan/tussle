"""The inputs a replay really has, for checking the engine and for judging what was found. Never given to the search.
python truth.py GAME.slp OUT.truth"""
import struct, sys
from slp import parse, f
if __name__ == '__main__':
    r = parse(sys.argv[1]); info = r['info']
    ports = [i for i in range(4) if info[0x61 + 0x24 * i] != 3]
    last = max(k[0] for k in r['post'])
    with open(sys.argv[2], 'wb') as o:
        for fr in range(-123, last + 1):
            for p in ports:
                b = r['pre'].get((fr, p, 0))
                if b is None: o.write(bytes(8)); continue
                x = struct.unpack('b', b[0x3A:0x3B])[0]; y, cx, cy = struct.unpack('3b', b[0x3F:0x42])
                t = max(0, min(140, round(max(f(b, 0x32), f(b, 0x36)) * 140)))
                o.write(struct.pack('<4bBxH', x, y, cx, cy, t, struct.unpack('>H', b[0x30:0x32])[0]))
