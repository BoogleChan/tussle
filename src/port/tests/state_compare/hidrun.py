import sys, numpy as np, collections
sys.path.insert(0, sys.path[0]); from lib import *
d, kind, st = sys.argv[1], int(sys.argv[2], 16), int(sys.argv[3])
nb = Bin(d + "/native.bin")
runs = collections.defaultdict(list)
for r in nb.recs.get(2, []):
    if r[1] != kind or r[2] != st: continue
    fl, f = nb.joints(r)
    runs[r[4]].append((r[0], int((fl & 0x10).all()), ''.join('H' if x & 0x10 else '.' for x in fl)))
for g, v in list(runs.items())[:8]:
    v.sort(); f0 = v[0][0]
    s = ''.join(str(h) for _, h, _ in v)
    print(hex(g), 'from', f0, 'len', len(v), s[:120], v[0][2], v[-1][2])
