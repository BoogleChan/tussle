# gxdraws_key.py: walks a .dff (the game's recording, or the preview's after inline_dl.py) and
# lists each frame's draws keyed by their own bytes (the display list's indices: the same mesh
# gives the same bytes on both sides, as both run the disc's display lists), with what each is
# drawn with: the position matrices its vertices use (XF memory, rows of 4), the projection, the
# TEV colour registers and konsts, the material colours, and a hash of each bound texture's data.
import struct, sys, hashlib, pickle
sys.path.insert(0, "/tmp/wk/gxdump")
import gxdump as gx

def f32(w): return struct.unpack(">f", struct.pack(">I", w & 0xFFFFFFFF))[0]

def frames(path, first=0, last=None):
    rec = gx.Recording(path)
    st = gx.State(rec)
    mem = bytearray(64 << 20)
    xf = [f32(w) for w in rec.xfmem] + [0.0] * max(0, 0x1000 - len(rec.xfmem))
    xfreg = {}
    texcache = {}
    out = []
    for fi, (data, ups) in enumerate(rec.frames):
        for u in ups:
            b = rec.update_bytes(u); a = u[1] & 0x03FFFFFF; mem[a:a + len(b)] = b
        texcache.clear()
        draws = []
        copies = 0
        tevreg = [0] * 8
        pos, n = 0, len(data)
        while pos < n:
            op = data[pos]
            if op == 0x00 or op in (0x44, 0x48): pos += 1
            elif op == 0x08:
                st.load_cp(data[pos + 1], struct.unpack_from(">I", data, pos + 2)[0]); pos += 6
            elif op == 0x10:
                c2 = struct.unpack_from(">I", data, pos + 1)[0]; addr = c2 & 0xFFFF; cnt = ((c2 >> 16) & 0xF) + 1
                words = struct.unpack_from(">%dI" % cnt, data, pos + 5)
                for i, w in enumerate(words):
                    a = addr + i
                    if a < 0x1000: xf[a] = f32(w)
                    else: xfreg[a] = w
                st.load_xf(addr, list(words)); pos += 5 + 4 * cnt
            elif op in (0x20, 0x28, 0x30, 0x38):
                v = struct.unpack_from(">I", data, pos + 1)[0]
                idx, cnt, dst = v >> 16, ((v >> 12) & 0xF) + 1, v & 0xFFF
                arr = 12 + (op - 0x20) // 8
                base = (st.cp[0xA0 + arr] & 0x03FFFFFF) + idx * (st.cp[0xB0 + arr] & 0xFF)
                for i in range(cnt): xf[dst + i] = f32(struct.unpack_from(">I", mem, base + 4 * i)[0])
                pos += 5
            elif op == 0x40: raise SystemExit("CALL_DL: run inline_dl.py first")
            elif op == 0x61:
                bv = (data[pos + 2] << 16) | (data[pos + 3] << 8) | data[pos + 4]
                if data[pos + 1] == 0x52 and not (bv >> 14) & 1: copies += 1   # an EFB copy into a texture
                if 0xE0 <= data[pos + 1] <= 0xE7 and not (bv >> 23) & 1: tevreg[data[pos + 1] - 0xE0] = bv   # a colour register (not a konst)
                st.load_bp(data[pos + 1], bv); pos += 5
            elif 0x80 <= op <= 0xBF:
                vat = op & 7; count = struct.unpack_from(">H", data, pos + 1)[0]
                vs = gx.vertex_size(st.cp, vat)
                body = bytes(data[pos:pos + 3 + count * vs])
                if fi >= first and (last is None or fi <= last):
                    draws.append(describe(st, body, vat, count, vs, xf, mem, texcache))
                    draws[-1]["pass"] = copies
                    draws[-1]["tevreg"] = tuple(tevreg)
                    draws[-1]["tev"] = (st.bp[0x00], tuple(st.bp[0xC0:0xE0]), tuple(st.bp[0x28:0x30]), tuple(st.bp[0xF6:0xFE]), st.bp[0xF3])
                    draws[-1]["prim"] = (op & 0x78) >> 3   # 0 quads 2 tris 3 strip 4 fan 5 lines 6 linestrip 7 points
                pos += 3 + count * vs
            else: raise SystemExit("unknown 0x%02x" % op)
        if fi >= first and (last is None or fi <= last): out.append((fi, draws))
        if last is not None and fi >= last: break
    return out

def describe(st, body, vat, count, vs, xf, mem, texcache):
    cp, bp = st.cp, st.bp
    lo = cp[0x50]
    mats = set()
    if lo & 1:
        for k in range(count): mats.add(body[3 + k * vs] & 0x3F)
    else: mats.add(cp[0x30] & 0x3F)
    m = {i: tuple(round(v, 4) for v in xf[i * 4:i * 4 + 12]) for i in mats}
    # texture data of the maps the TEV stages use
    tex = []
    nst = gx.bits(bp[0x00], 10, 4) + 1
    used = set()
    for s in range(nst):
        o = bp[0x28 + s // 2]; sh = 12 if s & 1 else 0
        if gx.bits(o, sh + 6, 1): used.add(gx.bits(o, sh, 3))
    for t in sorted(used):
        r0 = bp[(0x88 if t < 4 else 0xA8) + (t & 3)]; img = bp[(0x94 if t < 4 else 0xB4) + (t & 3)]
        a = (img & 0xFFFFFF) << 5; w = gx.bits(r0, 0, 10) + 1; h = gx.bits(r0, 10, 10) + 1; fmt = gx.bits(r0, 20, 4)
        k = (a, w, h, fmt)
        if k not in texcache:
            bpp = {0: 4, 1: 8, 2: 8, 3: 16, 4: 16, 5: 16, 6: 32, 8: 4, 9: 8, 10: 16, 14: 4}.get(fmt, 8)
            size = ((w + 7) // 8 * 8) * ((h + 7) // 8 * 8) * bpp // 8
            texcache[k] = hashlib.md5(bytes(mem[a & 0x03FFFFFF:(a & 0x03FFFFFF) + size])).hexdigest()[:10]
        tex.append((t, w, h, fmt, texcache[k]))
    # Direct float positions (particles, pictures): the quad's centre in view space (through its matrix).
    centre = None
    lo_ = cp[0x50]; g0 = cp[0x70 + vat]
    if gx.bits(lo_, 9, 2) == 1 and gx.bits(g0, 1, 3) == 4 and gx.bits(g0, 0, 1) == 1 and count:
        off = (1 if lo_ & 1 else 0) + sum(1 for i in range(8) if lo_ & (2 << i))
        mi = (body[3] & 0x3F) if lo_ & 1 else (cp[0x30] & 0x3F)
        M = xf[mi * 4:mi * 4 + 12]
        sx = sy = sz = 0.0
        for k in range(count):
            px, py, pz = struct.unpack_from(">fff", body, 3 + k * vs + off)
            sx += M[0] * px + M[1] * py + M[2] * pz + M[3]
            sy += M[4] * px + M[5] * py + M[6] * pz + M[7]
            sz += M[8] * px + M[9] * py + M[10] * pz + M[11]
        centre = (round(sx / count, 3), round(sy / count, 3), round(sz / count, 3))
    regs = tuple(bp[0xE0:0xE8]) + tuple(st.konst)
    return {"key": hashlib.md5(body).hexdigest()[:12], "n": count, "m": m, "regs": regs,
            "proj": tuple(round(f32(w), 5) for w in st.xf[0x20:0x27]), "tex": tex,
            "mat": tuple(st.xf[0x0A:0x0E]), "blend": bp[0x41], "z": bp[0x40], "who": bp[0xFF], "centre": centre}

if __name__ == "__main__":
    path, first, last, outp = sys.argv[1], int(sys.argv[2]), int(sys.argv[3]), sys.argv[4]
    r = frames(path, first, last)
    pickle.dump(r, open(outp, "wb"))
    print(outp, [(fi, len(d)) for fi, d in r][:5])
