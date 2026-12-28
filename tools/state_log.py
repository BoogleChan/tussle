#!/usr/bin/env python3
"""Reads the logging player's state log (melee_port_playback --state-log; runtime/hle/state_log.h).

    python state_log.py LOG summary                 frames, and what each holds
    python state_log.py LOG gobjs FRAME             every GObj at a frame (class, p_link, kind, user data)
    python state_log.py LOG read FRAME ADDR [LEN]   guest bytes at a frame (statics, GObjs, user data, particles...)
    python state_log.py LOG fighters [FROM [TO]]    each fighter's action, frame, position and colour animation
    python state_log.py LOG particles FRAME         every particle at a frame

As a library: StateLog(path).frames() yields (frame, State) with State.read(addr, n) and the blocks.
"""
import struct
import sys

KINDS = {1: "static", 2: "gobj", 3: "userdata", 4: "joints", 5: "particle", 6: "generator", 7: "appsrt", 8: "cobj", 9: "wobj", 10: "subject"}
# Blocks that are guest memory as it is, and where they start.
RAW_BASE = {1: lambda key, aux: key, 2: lambda key, aux: key, 3: lambda key, aux: aux, 5: lambda key, aux: key,
            6: lambda key, aux: key, 7: lambda key, aux: key, 8: lambda key, aux: key, 9: lambda key, aux: key,
            10: lambda key, aux: key}


class State:
    def __init__(self):
        self.blocks = {}   # (kind, key) -> [aux, bytearray]

    def read(self, addr, n=4):
        for (kind, key), (aux, data) in self.blocks.items():
            base_of = RAW_BASE.get(kind)
            if not base_of:
                continue
            base = base_of(key, aux)
            if base <= addr and addr + n <= base + len(data):
                return bytes(data[addr - base:addr - base + n])
        return None

    def u32(self, addr):
        b = self.read(addr, 4)
        return struct.unpack(">I", b)[0] if b else None

    def f32(self, addr):
        b = self.read(addr, 4)
        return struct.unpack(">f", b)[0] if b else None

    def of_kind(self, kind):
        return [(key, aux, data) for (k, key), (aux, data) in self.blocks.items() if k == kind]

    def joints(self, gobj):
        """[(jobj, flags, quat[4], scale[3], translate[3], matrix[12])] of a GObj's joint tree."""
        entry = self.blocks.get((4, gobj))
        if not entry:
            return []
        data = entry[1]
        out = []
        for i in range(0, len(data), 0x60):
            jobj, flags = struct.unpack_from(">II", data, i)
            srt = struct.unpack_from(">10f", data, i + 8)
            mtx = struct.unpack_from(">12f", data, i + 0x30)
            out.append((jobj, flags, srt[0:4], srt[4:7], srt[7:10], mtx))
        return out


class StateLog:
    def __init__(self, path):
        self.f = open(path, "rb")
        magic = self.f.read(8)
        if magic != b"MLSTATE1":
            raise ValueError("not a state log")
        n = struct.unpack("<I", self.f.read(4))[0]
        self.header = dict(line.split("=", 1) for line in self.f.read(n).decode("utf-8", "replace").splitlines() if "=" in line)
        self.start = self.f.tell()

    def frames(self):
        """(frame, State) per frame; the State is the same object, brought up to date each time."""
        self.f.seek(self.start)
        state = State()
        seen = set()
        frame = None
        rd = self.f.read
        while True:
            tag = rd(1)
            if not tag or tag == b"X":
                return
            if tag == b"F":
                frame = struct.unpack("<i", rd(4))[0]
                seen = set()
            elif tag == b"B":
                kind, key, aux, size = struct.unpack("<BIII", rd(13))
                entry = state.blocks.get((kind, key))
                if entry is None or len(entry[1]) != size:
                    entry = [aux, bytearray(size)]
                    state.blocks[(kind, key)] = entry
                entry[0] = aux
                data = entry[1]
                while True:
                    off = struct.unpack("<I", rd(4))[0]
                    if off == 0xFFFFFFFF:
                        break
                    length = struct.unpack("<I", rd(4))[0]
                    data[off:off + length] = rd(length)
                seen.add((kind, key))
            elif tag == b"E":
                for k in [k for k in state.blocks if k not in seen]:
                    del state.blocks[k]
                yield frame, state
            else:
                raise ValueError("bad record %r at %d" % (tag, self.f.tell() - 1))


PLAYER_SLOTS, SLOT_SIZE = 0x80453080, 0xE90


def fighters(state):
    """[(slot, follower, gobj, fighter)] from the player slots."""
    out = []
    for s in range(6):
        for k in range(2):
            g = state.u32(PLAYER_SLOTS + s * SLOT_SIZE + 0xB0 + 4 * k)
            if g and g >= 0x80000000:
                user = state.blocks.get((3, g))
                if user:
                    out.append((s, k, g, user[0]))
    return out


def main(argv):
    if len(argv) < 3:
        print(__doc__)
        return 2
    log = StateLog(argv[1])
    cmd = argv[2]
    if cmd == "summary":
        print("\n".join("%s: %s" % kv for kv in log.header.items()))
        first = last = None
        count = 0
        kinds = {}
        for frame, state in log.frames():
            first = frame if first is None else first
            last = frame
            count += 1
            if count == 1 or frame % 3600 == 0:
                for (k, _), _ in state.blocks.items():
                    kinds[k] = kinds.get(k, 0) + 1
                print("frame %d: %s" % (frame, ", ".join("%d %s" % (state_count, KINDS.get(k, k))
                                                          for k, state_count in sorted(
                                                              {k: sum(1 for (kk, _) in state.blocks if kk == k) for (k, _) in state.blocks}.items()))))
        print("%d frames, %s to %s" % (count, first, last))
        return 0
    if cmd in ("gobjs", "read", "particles"):
        want = int(argv[3], 0)
        for frame, state in log.frames():
            if frame != want:
                continue
            if cmd == "gobjs":
                for key, aux, data in sorted(state.of_kind(2)):
                    classifier, p_link, kind = aux & 0xFFFF, (aux >> 16) & 0xFF, aux >> 24
                    user = state.blocks.get((3, key))
                    nj = len(state.blocks.get((4, key), [0, b""])[1]) // 0x60
                    print("%08X class %3d p_link %2d kind %d user %s joints %d" % (key, classifier, p_link, kind,
                                                                                    "%08X" % user[0] if user else "-", nj))
            elif cmd == "read":
                addr = int(argv[4], 16)
                n = int(argv[5], 0) if len(argv) > 5 else 64
                b = state.read(addr, n)
                if b is None:
                    print("not in the log at that frame")
                    return 1
                for i in range(0, len(b), 16):
                    print("%08X  %s" % (addr + i, " ".join("%02X" % x for x in b[i:i + 16])))
            else:
                for key, aux, data in sorted(state.of_kind(5)):
                    kind, bank = struct.unpack_from(">IB", data, 4)
                    life = struct.unpack_from(">H", data, 0x2A)[0]
                    pos = struct.unpack_from(">3f", data, 0x40)
                    size = struct.unpack_from(">f", data, 0x4C)[0]
                    print("%08X link %2d kind %08X bank %2d life %4d size %6.2f pos %8.2f %8.2f %8.2f prim %s env %s" % (
                        key, aux, kind, bank, life, size, pos[0], pos[1], pos[2], data[0x12:0x16].hex(), data[0x16:0x1A].hex()))
            return 0
        print("frame %d is not in the log" % want)
        return 1
    if cmd == "fighters":
        lo = int(argv[3], 0) if len(argv) > 3 else -10 ** 9
        hi = int(argv[4], 0) if len(argv) > 4 else 10 ** 9
        for frame, state in log.frames():
            if frame < lo or frame > hi:
                continue
            for slot, follower, g, fp in fighters(state):
                action = state.u32(fp + 0x10)
                anim = state.f32(fp + 0x894)
                pos = [state.f32(fp + 0xB0 + 4 * i) for i in range(3)]
                facing = state.f32(fp + 0x2C)
                col = state.read(fp + 0x408, 8)
                print("%6d P%d%s action %3d anim %7.2f facing %+.0f pos %8.2f %8.2f %8.2f colanim %s" % (
                    frame, slot + 1, "b" if follower else " ", action, anim or 0, facing or 0, pos[0] or 0, pos[1] or 0,
                    pos[2] or 0, col.hex() if col else "-"))
        return 0
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv))
