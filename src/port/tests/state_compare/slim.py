# slim.py <bin> <out> : keep only the fighter joint records (type 1) of a state .bin, so twelve logs fit on disk.
import sys, struct
from lib import HDR
src = open(sys.argv[1], "rb").read(); out = open(sys.argv[2], "wb"); off = 0; n1 = 0
while off < len(src):
    frame, typ, a, b, c, gid, label, n, *extra = HDR.unpack_from(src, off)
    end = off + HDR.size + n * 92
    if typ == 1: out.write(src[off:end]); n1 += 1
    off = end
print("kept", n1)
