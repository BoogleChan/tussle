#!/usr/bin/env python3
"""Items only, out of a .mlstate: items.jsonl (a line a frame: each item's kind, state, anim, place, owner,
hold part xDC4 and flags xDC8) and items.bin (their joint records, type 2, as export_native.py writes them).
    python3 export_items.py <log.mlstate> <out dir> <game/tools> [first frame] [last frame]"""
import sys, struct, json, numpy as np
sys.path.insert(0, sys.argv[3])
import state_log as S
log = S.StateLog(sys.argv[1]); out = sys.argv[2]
lo = int(sys.argv[4]) if len(sys.argv) > 4 else -10**9; hi = int(sys.argv[5]) if len(sys.argv) > 5 else 10**9
jb = open(out + "/native.bin", "wb"); jl = open(out + "/native.jsonl", "w")
HDR = struct.Struct("<iBBBBIiI8f")
def joints_rec(frame, typ, a, b, c, gid, label, extra, data):
    n = len(data) // 0x60
    arr = np.frombuffer(bytes(data), dtype=">u4").reshape(n, 24)[:, 1:].astype("<u4")
    ex = list(extra) + [0.0] * (8 - len(extra))
    jb.write(HDR.pack(frame, typ, a & 255, b & 255, c & 255, gid, label, n, *ex)); jb.write(arr.tobytes())
for frame, st in log.frames():
    if frame < lo: continue
    if frame > hi: break
    fgobj = {g: (slot, fol) for slot, fol, g, fp in S.fighters(st)}
    items = []
    for (key, aux, data) in sorted(st.of_kind(2)):
        cls = aux & 0xFFFF
        if key in fgobj or cls != 6: continue
        j = st.blocks.get((4, key)); u = st.blocks.get((3, key))
        if not u: continue
        ub = u[1]
        kind, = struct.unpack_from(">i", ub, 0x10); msid, anim = struct.unpack_from(">ii", ub, 0x24)
        facing, _, spin, scl = struct.unpack_from(">4f", ub, 0x2C); vel = struct.unpack_from(">3f", ub, 0x40); pos = struct.unpack_from(">3f", ub, 0x4C)
        owner, = struct.unpack_from(">I", ub, 0x518)
        ow = fgobj.get(owner, (-1, 0))[0]
        dc4, dc8 = struct.unpack_from(">iI", ub, 0xDC4)
        af, = struct.unpack_from(">f", ub, 0x5CC)
        items.append({"g": key, "kind": kind, "st": msid, "anim": anim, "af": round(af, 3), "pos": [round(x, 4) for x in pos], "vel": [round(x, 4) for x in vel],
                      "facing": facing, "spin": round(spin, 4), "scl": round(scl, 4), "own": ow, "part": dc4, "fl": dc8, "nj": len(j[1]) // 0x60 if j else 0})
        if j: joints_rec(frame, 2, kind, msid, ow, key, anim, [*pos, facing, scl, vel[0], vel[1], spin], j[1])
    jl.write(json.dumps({"f": frame, "it": items}) + "\n")
