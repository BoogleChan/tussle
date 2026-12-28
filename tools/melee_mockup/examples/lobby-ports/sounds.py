"""The select's own sounds for the page: sounds.js from smash2.sem and main.ssm (extracted from the disc), decoded as the launcher's
menu_sounds.cpp does. python sounds.py <folder with both> <out sounds.js>. The result holds the game's sounds: never committed."""
import base64, struct, sys
from pathlib import Path
import wave, io
WANT = {"back": 0, "forward": 1, "move": 2, "error": 3, "take": 0xB7, "put": 0xB8, "open": 0xB9, "shut": 0xBA}
sem, ssm = ((Path(sys.argv[1]) / n).read_bytes() for n in ("smash2.sem", "main.ssm"))
u = lambda b, o: struct.unpack_from(">I", b, o)[0]
scripts, at, entries, o = 0x10 + 4 * u(sem, 8), 0x10 + u(ssm, 0), [], 0x10
while o + 8 <= at and len(entries) < u(ssm, 8):
    entries.append(o); o += 8 + 0x40 * u(ssm, o)
out = []
for name, sfx in WANT.items():
    sound, vol = None, 1
    for c in range(u(sem, scripts + 4 * sfx), u(sem, scripts + 4 * sfx + 4), 4):
        op, arg = sem[c], u(sem, c) & 0xFFFFFF
        if op == 1 and sound is None: sound = arg
        elif op == 6: vol = min(1, arg / 255)
        elif op == 0xE: break
    e = entries[sound]; p = e + 8
    end, cur = u(ssm, p + 8), u(ssm, p + 12)
    co = struct.unpack_from(">16h", ssm, p + 16); h1, h2 = struct.unpack_from(">2h", ssm, p + 52)
    pcm = []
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
    print(name, sound, u(ssm, e + 4), len(pcm), max(map(abs, pcm)))
Path(sys.argv[2]).write_text("const SOUNDS={" + ",".join(out) + "};\n")
