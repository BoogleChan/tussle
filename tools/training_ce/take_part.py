#!/usr/bin/env python3
"""Takes a part of an HSD archive (.dat) out into an archive of its own: everything that can be reached from the given
places, under the names given.

    python tools/training_ce/take_part.py <in .dat> <out .dat> <name>=<offset in the data, hex> [more...]

Each object keeps its alignment to 32 bytes. An object runs from one pointer target to the next (split_dat.py's cut).
General: works on any HSD archive.
"""
import bisect
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from split_dat import parse  # noqa: E402

src, out = sys.argv[1], sys.argv[2]
want = [(n, int(o, 16)) for n, o in (a.split('=') for a in sys.argv[3:])]
data, rels, roots, _, _, _ = parse(open(src, 'rb').read())
at = lambda o: struct.unpack('>I', data[o:o + 4])[0]
rels.sort()
starts = sorted({at(r) for r in rels} | {o for o, _ in roots} | {o for _, o in want} | {0, len(data)})
def cut(o):
    i = bisect.bisect_right(starts, o) - 1
    return starts[i], starts[i + 1]

todo, taken = [o for _, o in want], {}
while todo:
    a, b = cut(todo.pop())
    if a in taken:
        continue
    taken[a] = b
    todo += [at(r) for r in rels[bisect.bisect_left(rels, a):bisect.bisect_left(rels, b)]]
new, body = {}, bytearray()
for a in sorted(taken):
    body += bytes((a - len(body)) % 32)
    new[a] = len(body)
    body += data[a:taken[a]]
body += bytes(-len(body) % 32)
place = lambda o: new[cut(o)[0]] + o - cut(o)[0]
fix = sorted(place(r) for r in rels if cut(r)[0] in taken)
for r in rels:
    if cut(r)[0] in taken:
        struct.pack_into('>I', body, place(r), place(at(r)))
names, syms = b'', b''
for n, o in want:
    syms += struct.pack('>II', place(o), len(names))
    names += n.encode() + b'\0'
rest = b''.join(struct.pack('>I', r) for r in fix) + syms + names
with open(out, 'wb') as f:
    f.write(struct.pack('>5I', 32 + len(body) + len(rest), len(body), len(fix), len(want), 0) + bytes(12) + bytes(body) + rest)
print(f'{os.path.basename(out)}: {len(taken)} objects, {32 + len(body) + len(rest)} bytes')
