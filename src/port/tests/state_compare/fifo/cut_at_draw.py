# cut_at_draw.py <in.dff> <out.dff> <frame> <n>: frame <frame> ending after its first n draws. (From cut_at_copy.py.)
# cut_at_copy.py <in.dff> <out.dff> <frame>: the .dff with frame <frame> ending before its first copy into a
# texture (what was drawn for that picture: Fountain of Dreams' reflection), for gxrender. Otherwise as
# inline_dl.py <in.dff> <out.dff>: a .dff the replay preview wrote (probe.cpp, DFF=) with its display
# lists put inline, as Dolphin's FIFO recorder does (it records what the GPU read, not CALL_DL), so
# wiikit's tools (tools/gxdump, tools/gxrecord) read every draw. Uses gxdump's file reader and
# vertex sizes.
import struct, sys
sys.path.insert(0, "/tmp/wk/gxdump")
import gxdump as gx

def walk(data, cp, mem, out):
    pos, n = 0, len(data)
    while pos < n:
        op = data[pos]
        if op == 0x00 or op in (0x44, 0x48): out += data[pos:pos + 1]; pos += 1
        elif op == 0x08:
            reg = data[pos + 1]; val = struct.unpack_from(">I", data, pos + 2)[0]; cp[reg] = val
            out += data[pos:pos + 6]; pos += 6
        elif op == 0x10:
            cnt = ((struct.unpack_from(">I", data, pos + 1)[0] >> 16) & 0xF) + 1
            out += data[pos:pos + 5 + 4 * cnt]; pos += 5 + 4 * cnt
        elif op in (0x20, 0x28, 0x30, 0x38) or op == 0x61: out += data[pos:pos + 5]; pos += 5
        elif op == 0x40:
            a, size = struct.unpack_from(">II", data, pos + 1)
            a &= 0x03FFFFFF
            if walk(bytes(mem[a:a + size]), cp, mem, out): return True
            pos += 9
        elif 0x80 <= op <= 0xBF:
            count = struct.unpack_from(">H", data, pos + 1)[0]
            vs = gx.vertex_size(cp, op & 7)
            out += data[pos:pos + 3 + count * vs]; pos += 3 + count * vs
            if CUT[0]:
                LEFT[0] -= 1
                if LEFT[0] <= 0: CUT[0] = False; return True
        else:
            raise SystemExit("unknown command 0x%02x at %d" % (op, pos))

rec = gx.Recording(sys.argv[1])
mem = bytearray(rec.mem1 + 64)
cp = list(rec.cp) + [0] * max(0, 256 - len(rec.cp))
frames = []
CUT = [False]
LEFT = [int(sys.argv[4])]
target = int(sys.argv[3])
for fi, (data, ups) in enumerate(rec.frames):
    CUT[0] = fi == target
    for u in ups:
        b = rec.update_bytes(u); mem[u[1]:u[1] + len(b)] = b
    out = bytearray(); walk(data, cp, mem, out)
    frames.append((bytes(out), [(u[1], rec.update_bytes(u)) for u in ups]))

# write: header, the same register blocks, frames
raw = rec.raw
h = list(gx.HEADER.unpack_from(raw, 0))
body = bytearray()
def at(nbytes):
    p = 128 + len(body); body.extend(b"\0" * nbytes); return p
bp_off = at(4 * len(rec.bp)); body[bp_off - 128:bp_off - 128 + 4 * len(rec.bp)] = struct.pack("<%dI" % len(rec.bp), *rec.bp)
cp_off = at(4 * len(rec.cp)); body[cp_off - 128:cp_off - 128 + 4 * len(rec.cp)] = struct.pack("<%dI" % len(rec.cp), *rec.cp)
xf_off = at(4 * len(rec.xfmem)); body[xf_off - 128:xf_off - 128 + 4 * len(rec.xfmem)] = struct.pack("<%dI" % len(rec.xfmem), *rec.xfmem)
xr_off = at(4 * len(rec.xfregs)); body[xr_off - 128:xr_off - 128 + 4 * len(rec.xfregs)] = struct.pack("<%dI" % len(rec.xfregs), *rec.xfregs)
fr_off = at(64 * len(frames))
for i, (data, ups) in enumerate(frames):
    d = at(len(data)); body[d - 128:d - 128 + len(data)] = data
    uo = at(24 * len(ups))
    for j, (addr, b) in enumerate(ups):
        bo = at(len(b)); body[bo - 128:bo - 128 + len(b)] = b
        gx.MEMUPD.pack_into(body, uo - 128 + 24 * j, 0, addr, bo, len(b), 1)
    gx.FRAME.pack_into(body, fr_off - 128 + 64 * i, d, len(data), 0, len(data), uo, len(ups))
(fid, ver, minl, _, nbp, _, ncp, _, nxf, _, nxr, _, nfr, flags, toff, tsz, m1, m2, gid) = h
hdr = gx.HEADER.pack(fid, ver, minl, bp_off, len(rec.bp), cp_off, len(rec.cp), xf_off, len(rec.xfmem), xr_off, len(rec.xfregs), fr_off, len(frames), flags, 0, 0, m1, m2, gid)
open(sys.argv[2], "wb").write(hdr + bytes(body))
print("wrote", sys.argv[2], len(frames), "frames")
