#!/usr/bin/env python3
"""Native state out of a .mlstate: native.jsonl (a line a frame) and native.bin (joint records)."""
import sys, struct, json, numpy as np
sys.path.insert(0, sys.argv[3])
import state_log as S
log = S.StateLog(sys.argv[1]); out = sys.argv[2]
FLASH_GOBJ = int(sys.argv[4], 16) if len(sys.argv) > 4 else 0
CAM = 0x80452C68
jb = open(out + "/native.bin", "wb"); jl = open(out + "/native.jsonl", "w")
HDR = struct.Struct("<iBBBBIiI8f")
def be(b, fmt): return struct.unpack(">" + fmt, b)
def colanim(b):
    if b is None: return None
    idx = be(b[0x28:0x2C], "i")[0]; fl = b[0x7C]
    return {"id": idx, "t": be(b[0:4], "i")[0], "pri": be(b[4:8], "i")[0], "ptr": be(b[8:12], "I")[0], "fl": fl,
            "col": b[0x2C:0x30].hex(), "lit": b[0x50:0x54].hex(), "rx": round(be(b[0x74:0x78], "f")[0], 3), "ryz": round(be(b[0x78:0x7C], "f")[0], 3)}
def joints_rec(frame, typ, a, b, c, gid, label, extra, data):
    n = len(data) // 0x60
    arr = np.frombuffer(bytes(data), dtype=">u4").reshape(n, 24)[:, 1:].astype("<u4")
    ex = list(extra) + [0.0] * (8 - len(extra))
    jb.write(HDR.pack(frame, typ, a & 255, b & 255, c & 255, gid, label, n, *ex)); jb.write(arr.tobytes())
for frame, st in log.frames():
    line = {"f": frame}
    fgobj = {}
    fts = []
    for slot, fol, g, fp in S.fighters(st):
        u = st.blocks[(3, g)][1]
        f = lambda off, n=1: struct.unpack_from(">%df" % n, u, off)
        i = lambda off: struct.unpack_from(">i", u, off)[0]
        d = {"s": slot, "fol": fol, "kind": i(4), "a": i(0x10), "anim": i(0x14), "af": round(f(0x894)[0], 4), "rate": round(f(0x89C)[0], 4),
             "blend": [round(x, 4) for x in f(0x8A4, 2)], "pos": [round(x, 4) for x in f(0xB0, 3)], "facing": f(0x2C)[0], "sc": [round(x, 4) for x in f(0x34, 3)],
             "c1": colanim(u[0x408:0x488]), "c2": colanim(u[0x488:0x508]), "fl": bytes(u[0x2218:0x222C]).hex(),
             "hitlag": round(f(0x195C)[0], 3), "pct": round(f(0x1830)[0], 3), "item": struct.unpack_from(">I", u, 0x1974)[0],
             "acc": struct.unpack_from(">I", u, 0x20A0)[0], "x2100": u[0x2100], "g": g, "gnd": 1 if i(0xE0) == 0 else 0, "vic": 1 if struct.unpack_from(">I", u, 0x1A58)[0] else 0, "floor": i(0x83C), "hs": i(0x2340), "hsf": round(f(0x2340)[0], 3), "mv": [round(x, 4) for x in f(0x2340, 12)], "stick": [round(x, 4) for x in f(0x620, 2)], "gv": round(f(0xEC)[0], 4), "sv": [round(x, 4) for x in f(0x80, 2)], "kb": round(f(0x8C)[0], 4), "b6": (u[0x221C] >> 1) & 1, "pa": [struct.unpack_from(">bb", u, 0x8B0 + 0x14 * k + 0x10) for k in range(5)], "pat": [round(x, 3) for k in range(5) for x in f(0x8B0 + 0x14 * k + 4, 3)]}
        fts.append(d); fgobj[g] = (slot, fol)
        j = st.blocks.get((4, g))
        if j: joints_rec(frame, 1, slot, fol, d["kind"], g, d["a"], [d["af"], *f(0xB0, 3), d["facing"], f(0x38)[0], d["anim"], d["hitlag"]], j[1])
    line["ft"] = fts
    items = []; nef = 0; stage_i = 0; efs = []
    for (key, aux, data) in sorted(st.of_kind(2)):
        cls, pl = aux & 0xFFFF, (aux >> 16) & 0xFF
        j = st.blocks.get((4, key)); u = st.blocks.get((3, key))
        if key in fgobj: continue
        if cls == 6 and u:
            ub = u[1]
            kind, = struct.unpack_from(">i", ub, 0x10); msid, anim = struct.unpack_from(">ii", ub, 0x24)
            facing, _, spin, scl = struct.unpack_from(">4f", ub, 0x2C); vel = struct.unpack_from(">3f", ub, 0x40); pos = struct.unpack_from(">3f", ub, 0x4C)
            owner, = struct.unpack_from(">I", ub, 0x518)
            ow = fgobj.get(owner, (-1, 0))[0]
            items.append({"g": key, "kind": kind, "st": msid, "anim": anim, "pos": [round(x, 4) for x in pos], "vel": [round(x, 4) for x in vel], "facing": facing, "spin": round(spin, 4), "scl": round(scl, 4), "own": ow, "nj": len(j[1]) // 0x60 if j else 0})
            if j: joints_rec(frame, 2, kind, msid, ow, key, anim, [*pos, facing, scl, vel[0], vel[1], spin], j[1])
        elif cls == 8 and u and j:
            ub = u[1]
            parent, attach = struct.unpack_from(">II", ub, 8); params = struct.unpack_from(">3f", ub, 0x18); life, = struct.unpack_from(">H", ub, 0x24)
            ow = fgobj.get(parent, (-1, 0))[0]
            n = len(j[1]) // 0x60
            root = struct.unpack_from(">12f", j[1], 0x30); tr = struct.unpack_from(">3f", j[1], 0x24)
            efs.append({"g": key, "nj": n, "life": life, "own": ow, "att": 1 if attach else 0, "tr": [round(x, 3) for x in tr], "w": [round(root[3], 3), round(root[7], 3), round(root[11], 3)], "sf": ub[0x28]})
            joints_rec(frame, 3, ub[0x28], 1 if attach else 0, ow, key, life, params, j[1])
        elif cls == 3 and j:
            co = u[1][0x40:0xC0] if u else None
            ex = [1.0 if co and co[0x7C] & 0x80 else 0.0] + ([float(x) for x in co[0x2C:0x30]] if co else [0.0] * 4)
            joints_rec(frame, 4, stage_i, pl, struct.unpack_from(">i", u[1], 0x14)[0] if u else 255, key, len(j[1]) // 0x60, ex, j[1]); stage_i += 1
        elif j:
            joints_rec(frame, 5, cls & 255, pl, 0, key, len(j[1]) // 0x60, [], j[1])
    line["it"] = items; line["ef"] = efs
    pt = {}; gen = {}
    for key, aux, data in st.of_kind(5):
        k = "%d:%d" % (data[8], data[9]); pt[k] = pt.get(k, 0) + 1
    for key, aux, data in st.of_kind(6):
        k = "%d:%d:%d" % (data[0x18], data[0x1A], struct.unpack_from(">H", data, 0x16)[0]); gen[k] = gen.get(k, 0) + 1
    line["pt"] = pt; line["gen"] = gen
    cam = st.read(CAM + 0x14, 0x38)
    if cam: line["cam"] = [round(x, 5) for x in struct.unpack(">14f", cam)]
    q = st.read(CAM + 0xA4, 12)
    if q: line["quake"] = [round(x, 5) for x in struct.unpack(">3f", q)]
    if FLASH_GOBJ:
        g = st.u32(FLASH_GOBJ)
        u = st.blocks.get((3, g)) if g else None
        if u: line["flash"] = colanim(u[1][4:0x84])
    jl.write(json.dumps(line, separators=(",", ":")) + "\n")
jb.close(); jl.close()
