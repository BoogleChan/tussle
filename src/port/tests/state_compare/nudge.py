import struct, json, sys, os, itertools, collections
from lib import *
MF = os.path.expanduser("~/mnt/slippi-crt-recomp/model_files/")
def ftdata_x50(code):
    b = open(MF + "Pl%s.dat" % code, "rb").read()
    fs, ds, nrel, nroot, nref = struct.unpack(">5I", b[:20]); rt = 0x20 + ds + nrel * 4
    ft = struct.unpack(">I", b[rt:rt + 4])[0]
    p = struct.unpack(">I", b[0x20 + ft + 0x50:0x20 + ft + 0x54])[0]
    return struct.unpack(">2f", b[0x20 + p:0x20 + p + 8])
def plco(off, n=1):
    b = open(MF + "PlCo.dat", "rb").read()
    fs, ds, nrel, nroot, nref = struct.unpack(">5I", b[:20]); rt = 0x20 + ds + nrel * 4
    root = struct.unpack(">I", b[rt:rt + 4])[0]
    return struct.unpack(">%df" % n, b[0x20 + root + off:0x20 + root + off + 4 * n])
CODE = {1: "Fx", 9: "Pe", 18: "Ms"}
if __name__ == "__main__":
    print("x450..x460:", plco(0x450, 5), {k: ftdata_x50(v) for k, v in CODE.items()})
