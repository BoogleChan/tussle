"""A replay with the inputs that were found in place of its own. python make_slp.py ORIGINAL.slp DUMP OUT.slp
DUMP: check.exe's VSLP_DUMP. The results stay the original's, so that a player that checks a replay (melee_port) compares
the game played from the found inputs with the real match."""
import struct, sys
d = bytearray(open(sys.argv[1], 'rb').read()); D = open(sys.argv[2], 'rb').read()
REC = 4 + 2 * (24 + 8); n = len(D) // REC
at = d.index(b'raw[$U#l') + 8; size = struct.unpack('>I', d[at:at + 4])[0]; p = at + 4; end = p + size
assert d[p] == 0x35
sizes = {0x35: d[p + 1]}
for i in range((d[p + 1] - 1) // 3): sizes[d[p + 2 + 3 * i]] = struct.unpack('>H', d[p + 3 + 3 * i:p + 5 + 3 * i])[0]
ports = None; changed = 0
while p < end:
    c = d[p]; e = p + 1
    if c == 0x36: ports = [i for i in range(4) if d[e + 4 + 0x61 + 0x24 * i] != 3]
    if c in (0x3A, 0x37):
        f = struct.unpack('>i', d[e:e + 4])[0] + 123
        if 0 <= f < n:
            r = D[f * REC:(f + 1) * REC]; seed = struct.unpack('<I', r[:4])[0]
            if c == 0x3A: d[e + 4:e + 8] = struct.pack('>I', seed)
            elif not d[e + 5]:
                k = ports.index(d[e + 4]); q = r[4 + 32 * k:36 + 32 * k]
                x, y, cx, cy, t, b = struct.unpack('<5fI', q[:24]); rx, ry, rcx, rcy, rt, _, rb = struct.unpack('<4bBBH', q[24:32])
                d[e + 6:e + 10] = struct.pack('>I', seed)
                d[e + 0x18:e + 0x2C] = struct.pack('>5f', x, y, cx, cy, t)
                d[e + 0x2C:e + 0x30] = struct.pack('>I', b); d[e + 0x30:e + 0x32] = struct.pack('>H', rb)
                d[e + 0x32:e + 0x3A] = struct.pack('>2f', 1.0 if rb & 0x40 else rt / 140, 1.0 if rb & 0x20 else 0.0)
                d[e + 0x3A] = rx & 255
                d[e + 0x3F:e + 0x42] = bytes([ry & 255, rcx & 255, rcy & 255]); changed += 1
    p = e + sizes[c]
open(sys.argv[3], 'wb').write(d); print(changed, 'player-frames of inputs replaced')
