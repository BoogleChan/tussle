#!/usr/bin/env python3
"""Cosmetics: a page for looking at how every fighter's textures were masked (docs/cosmetics-2026-12-22.md, "Looking at
the masks").

Each texture of each vanilla costume, with the outline of every place it was split into (runtime/cosmetics/places.*)
in the colour of the material the place went to (runtime/cosmetics/materials.*).

  python tools/cosmetics/mask_viewer.py <folder of the disc's files> <folder to write> [--serve]

It builds tools/cosmetics/mask_dump.cpp with g++, runs it, and writes index.html and one data file a costume. Open
index.html in a browser; with --serve the page is also served at http://127.0.0.1:8791 until Ctrl+C (for a preview
that can't read the files beside a page). The page
holds the disc's own pictures: write it to a folder that is never committed (validation/ is ignored).

SPDX-License-Identifier: GPL-2.0-or-later
"""
import base64
import json
import os
import struct
import subprocess
import sys
import tempfile
import zlib
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
PORT = os.path.normpath(os.path.join(HERE, "..", "..", "src", "port"))
FIGHTERS = ["Captain Falcon", "Donkey Kong", "Fox", "Mr. Game & Watch", "Kirby", "Bowser", "Link", "Luigi", "Mario", "Marth", "Mewtwo",
            "Ness", "Peach", "Pikachu", "Popo", "Jigglypuff", "Samus", "Yoshi", "Zelda", "Sheik", "Falco", "Young Link", "Dr. Mario",
            "Roy", "Pichu", "Ganondorf", "Nana"]
KINDS = ["Texture", "Plain color", "Vertex colors", "Flat"]


def png(width, height, rgba):
    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)
    rows = b"".join(b"\x00" + rgba[y * width * 4:(y + 1) * width * 4] for y in range(height))
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b"")


class Reader:
    def __init__(self, data):
        self.d, self.i = data, 0

    def u32(self):
        self.i += 4
        return struct.unpack_from("<I", self.d, self.i - 4)[0]

    def u8(self):
        self.i += 1
        return self.d[self.i - 1]

    def raw(self, n):
        self.i += n
        return self.d[self.i - n:self.i]

    def text(self):
        return self.raw(self.u32()).decode("utf-8")

    def rgb(self):
        return "#%02x%02x%02x" % tuple(self.raw(3))


def index(v):
    return -1 if v == 0xFFFFFFFF else v


def convert(path):
    r = Reader(open(path, "rb").read())
    out = {"subject": r.u32(), "costume": r.u32()}
    out["files"] = [r.text() for _ in range(r.u32())]
    out["materials"] = []
    for _ in range(r.u32()):
        m = {"name": r.text(), "kind": r.text(), "varies": r.u8(), "tones": []}
        for _ in range(r.u32()):
            t = {"colour": r.rgb(), "varies": r.u8(), "pixels": r.u32()}
            t["vanilla"] = [(lambda c, found: c if found else "")(r.rgb(), r.u8()) for _ in range(r.u32())]
            t["units"] = [[r.u32(), r.u32()] for _ in range(r.u32())]
            m["tones"].append(t)
        out["materials"].append(m)
    out["surfaces"] = []
    for _ in range(r.u32()):
        s = {"index": r.u32(), "name": r.text(), "kind": KINDS[r.u8()], "shine": r.u8(), "joint": r.u32(), "at": r.u32(), "pictures": []}
        for _ in range(r.u32()):
            w, h, fmt = r.u32(), r.u32(), r.u32()
            p = {"w": w, "h": h, "format": fmt, "png": base64.b64encode(png(w, h, r.raw(w * h * 4))).decode("ascii")}
            if r.u8():
                p["places"] = base64.b64encode(zlib.compress(r.raw(w * h), 9)).decode("ascii")
            s["pictures"].append(p)
        s["units"] = [{"colour": r.rgb(), "pixels": r.u32(), "material": index(r.u32()), "tone": index(r.u32())} for _ in range(r.u32())]
        out["surfaces"].append(s)
    return out


def main():
    if len([a for a in sys.argv if not a.startswith("--")]) < 3:
        print(__doc__)
        return 2
    disc, to = sys.argv[1], sys.argv[2]
    os.makedirs(os.path.join(to, "data"), exist_ok=True)
    with tempfile.TemporaryDirectory() as tmp:
        exe = os.path.join(tmp, "mask_dump.exe" if os.name == "nt" else "mask_dump")
        cosmetics = os.path.join(PORT, "runtime", "cosmetics")
        subprocess.check_call(["g++", "-w", "-std=c++17", "-O2", "-static", "-I" + cosmetics, "-I" + os.path.join(PORT, "third_party"),
                               os.path.join(HERE, "mask_dump.cpp")] + [os.path.join(cosmetics, f) for f in ("skin.cpp", "places.cpp", "materials.cpp")] + ["-o", exe])
        shares = [(0, 6), (7, 12), (13, 19), (20, 26)]   # side by side
        for p in [subprocess.Popen([exe, disc, tmp, str(a), str(b)], stdout=subprocess.DEVNULL) for a, b in shares]:
            if p.wait():
                return 1
        names = sorted(f for f in os.listdir(tmp) if f.endswith(".bin"))

        def one(name):
            data = convert(os.path.join(tmp, name))
            key = name[:-4]
            with open(os.path.join(to, "data", key + ".js"), "w", encoding="utf-8") as f:
                f.write("MASKS[%s]=%s;" % (json.dumps(key), json.dumps(data, separators=(",", ":"))))
            return {"key": key, "subject": data["subject"], "costume": data["costume"], "materials": len(data["materials"]),
                    "textures": sum(1 for s in data["surfaces"] if s["pictures"]),
                    "open": sum(1 for s in data["surfaces"] if not s["shine"] for u in s["units"] if u["material"] < 0)}
        with ThreadPoolExecutor(8) as pool:
            listing = list(pool.map(one, names))
    listing.sort(key=lambda c: (c["subject"], c["costume"]))
    page = open(os.path.join(HERE, "mask_viewer.html"), encoding="utf-8").read()
    page = page.replace("/*LISTING*/", "const LISTING=%s,FIGHTERS=%s;" % (json.dumps(listing), json.dumps(FIGHTERS)))
    with open(os.path.join(to, "index.html"), "w", encoding="utf-8") as f:
        f.write(page)
    print("%d costumes; open %s" % (len(listing), os.path.join(to, "index.html")))
    if "--serve" in sys.argv:
        import functools
        import http.server
        print("or http://127.0.0.1:8791 (Ctrl+C stops it)")
        handler = functools.partial(http.server.SimpleHTTPRequestHandler, directory=to)
        try:
            http.server.ThreadingHTTPServer(("127.0.0.1", 8791), handler).serve_forever()
        except KeyboardInterrupt:
            pass
    return 0


if __name__ == "__main__":
    sys.exit(main())
