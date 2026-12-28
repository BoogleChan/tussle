#!/usr/bin/env python3
"""The announcer's names in both languages, from your own disc, for the mockup to say: writes voices.js beside pack.js.
    python voices.py <iso> <mockup folder>
The game's own way: smash2.sem (a sound effect's script), nr_name.ssm (the sounds, DSP ADPCM), as menu_sounds.cpp reads them.
Never commit voices.js: it holds the disc's sound."""
# SPDX-License-Identifier: GPL-2.0-or-later
import base64, io, json, struct, sys, wave
from pathlib import Path
SAY = {"Jigglypuff": 15, "Bowser": 5, "Ice Climbers": 14}   # the fighter's number on the select (gm_80168C5C)
BANK = 0x33
be = lambda d, o: struct.unpack_from(">I", d, o)[0]

def disc(f):
    f.seek(0x424); off, size = struct.unpack(">II", f.read(8)); f.seek(off); t = f.read(size)
    n = be(t, 8); names = t[n * 12:]; out = {}; path = [(n, "")]
    for i in range(1, n):
        while i >= path[-1][0]: path.pop()
        a, o, l = struct.unpack_from(">III", t, i * 12); s = names[a & 0xFFFFFF:]; s = path[-1][1] + "/" + s[:s.index(0)].decode("latin1")
        if a >> 24: path.append((l, s))
        else: out[s] = (o, l)
    def read(name): f.seek(out[name][0]); return f.read(out[name][1])
    return read

def sound(sem, ssm, bank, index):
    banks = be(sem, 8); first = be(sem, 0x10 + 4 * (bank - 1)); at = 0x10 + 4 * banks + 4 * (first + index)
    pick = next(be(sem, c) & 0xFFFFFF for c in range(be(sem, at), be(sem, at + 4), 4) if sem[c] == 1) - be(ssm, 12)   # the scripts count all banks' sounds in one line
    e = 0x10
    for _ in range(pick): e += 8 + 0x40 * be(ssm, e)
    rate, p, base = be(ssm, e + 4), e + 8, 0x10 + be(ssm, 0)
    co = struct.unpack_from(">16h", ssm, p + 16); h1, h2 = struct.unpack_from(">2h", ssm, p + 52); pcm = []
    for a in range(be(ssm, p + 12), be(ssm, p + 8) + 1):
        if a & 15 < 2: continue
        head = ssm[base + (a >> 4) * 8]; b = ssm[base + (a >> 1)]; v = b & 15 if a & 1 else b >> 4; v -= 16 if v > 7 else 0; k = (head >> 4) & 7
        s = max(-32768, min(32767, ((v << (head & 15) << 11) + 1024 + co[k * 2] * h1 + co[k * 2 + 1] * h2) >> 11)); h2, h1 = h1, s; pcm.append(s)
    return pick, rate, pcm

def main():
    out = []
    with open(sys.argv[1], "rb") as f:
        read = disc(f); ids = {15: 510013, 5: 510016, 14: 510011}
        for name, kind in SAY.items():
            both = []
            for folder in ("/audio/", "/audio/us/"):
                pick, rate, pcm = sound(read(folder + "smash2.sem"), read(folder + "nr_name.ssm"), BANK, ids[kind] - BANK * 10000)
                w = io.BytesIO(); x = wave.open(w, "wb"); x.setnchannels(1); x.setsampwidth(2); x.setframerate(rate); x.writeframes(struct.pack(f"<{len(pcm)}h", *pcm)); x.close()
                print(name, folder, "sound", pick, rate, "Hz", round(len(pcm) / rate, 2), "s, peak", max(map(abs, pcm))); both.append("data:audio/wav;base64," + base64.b64encode(w.getvalue()).decode())
            out.append(both)
    (Path(sys.argv[2]) / "voices.js").write_text("const VOICES=" + json.dumps(out) + ";\n", encoding="utf-8")

main()
