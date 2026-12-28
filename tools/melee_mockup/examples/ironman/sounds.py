"""The select's sounds (examples/lobby-ports/sounds.py) and the announcer's fighter names (nr_name.ssm; gm_1601.c's table) for the page.
    python sounds.py <extracted disc folder with smash2.sem, main.ssm and nr_name.ssm> <out sounds.js>
The result holds the game's sounds: never committed."""
import base64, io, struct, sys, wave
from pathlib import Path
WANT = {"back": 0, "forward": 1, "move": 2, "error": 3, "take": 0xB7, "put": 0xB8, "open": 0xB9, "shut": 0xBA, "warn": 0xBC, "gone": 0xBE, "cheer": 0x144}
CALLS = [0x30, 0x31, 0x35, 0x3A, 0x3F, 0x40, 0x42, 0x44, 0x45, 0x46, 0x48, 0x4A, 0x4B, 0x4D, 0x3B, 0x3D, 0x4E, 0x4F, 0x51, 0x34, 0x43, 0x32, 0x3C, 0x4C, 0x36]   # by the portraits' order (no Sheik)
root = Path(sys.argv[1])
u = lambda b, o: struct.unpack_from(">I", b, o)[0]
sem = next(root.rglob("smash2.sem")).read_bytes()
banks = []
for name in ("main.ssm", "nr_name.ssm"):
    b = next(root.rglob(name)).read_bytes(); entries, o = [], 0x10
    while len(entries) < u(b, 8): entries.append(o); o += 8 + 0x40 * u(b, o)
    banks.append((1476 if name[0] == "n" else 0, entries, b))   # smash2.sem counts the names from 1476
groups = u(sem, 8); scripts = 0x10 + 4 * groups
WANT.update({"name%d" % c: u(sem, 0x10 + 4 * 50) + n - 0x30 for c, n in enumerate(CALLS)})   # 0x7C830: the announcer's first
out = []
for name, sfx in WANT.items():
    sound, vol = None, 1
    for c in range(u(sem, scripts + 4 * sfx), u(sem, scripts + 4 * sfx + 4), 4):
        op, arg = sem[c], u(sem, c) & 0xFFFFFF
        if op == 1 and sound is None: sound = arg
        elif op == 6: vol = min(1, (arg & 255) / 255)
        elif op == 0xE: break
    base, entries, ssm = next(q for q in banks if q[0] <= sound < q[0] + len(q[1]))
    at, e = 0x10 + u(ssm, 0), entries[sound - base]; p = e + 8
    end, cur = u(ssm, p + 8), u(ssm, p + 12)
    co = struct.unpack_from(">16h", ssm, p + 16); h1, h2 = struct.unpack_from(">2h", ssm, p + 52); pcm = []
    while cur <= end:
        if cur % 16 == 0: head = ssm[at + cur // 2]; cur += 2; continue
        if cur % 16 == 2 and not pcm: head = ssm[at + (cur - 2) // 2]
        b = ssm[at + cur // 2]; n = b >> 4 if cur % 2 == 0 else b & 15
        n = n - 16 if n > 7 else n; k = head >> 4 & 7
        v = max(-32768, min(32767, ((n << (head & 15)) * 2048 + 1024 + co[2 * k] * h1 + co[2 * k + 1] * h2) >> 11))
        pcm.append(int(v * vol)); h2, h1 = h1, v; cur += 1
    f = io.BytesIO()
    with wave.open(f, "wb") as w: w.setnchannels(1); w.setsampwidth(2); w.setframerate(u(ssm, e + 4)); w.writeframes(struct.pack(f"<{len(pcm)}h", *pcm))
    out.append(f'"{name}":"{base64.b64encode(f.getvalue()).decode()}"')
    print(name, sound, u(ssm, e + 4), "%.2f s" % (len(pcm) / u(ssm, e + 4)), "peak", max(map(abs, pcm)))
Path(sys.argv[2]).write_text("const SOUNDS={" + ",".join(out) + "};\n")
