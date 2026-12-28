import sys, numpy as np
sys.path.insert(0, sys.path[0]); from lib import *
d, kind, frame = sys.argv[1], int(sys.argv[2], 16), int(sys.argv[3])
nb, ob = Bin(d + "/native.bin"), Bin(d + "/ours.bin")
n = [r for r in nb.recs.get(2, []) if r[0] == frame and r[1] == kind]
o = [r for r in ob.recs.get(6, []) if r[0] == frame and r[5] == 100000 + kind]
np.set_printoptions(precision=3, suppress=True, linewidth=200)
for r in n:
    fl, f = nb.joints(r); print("native st", r[2], "n", len(fl))
    for i in range(len(fl)): print(" N%2d fl %08x rot %s scl %s tr %s wpos %s" % (i, fl[i], f[i,0:4], f[i,4:7], f[i,7:10], f[i,10:].reshape(3,4)[:,3]))
for r in o:
    fl, f = ob.joints(r); print("ours n", len(fl))
    for i in range(len(fl)): print(" O%2d fl %08x rot %s scl %s tr %s wpos %s" % (i, fl[i], f[i,0:4], f[i,4:7], f[i,7:10], f[i,10:].reshape(3,4)[:,3]))
