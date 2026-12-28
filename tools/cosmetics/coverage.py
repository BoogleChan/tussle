#!/usr/bin/env python3
"""Cosmetics: what a skin can't reach on each fighter's model (docs/cosmetics-2026-12-22.md, "What a skin doesn't
reach").

Every fighter, in every vanilla costume, is given one colour its costume hasn't on everything the editor lets a player
colour, and drawn from six sides; a pixel that kept another hue was not reached. Once with every texture's every place
set, once with the materials' tones only. The page lists what was left, by surface, with the pictures.

  python tools/cosmetics/coverage.py <folder of the disc's files> <main.dol> <folder to write> [--neutral] [--serve]

--neutral: each fighter's first costume only (a minute; all of them take about five). It builds
src/port/tests/cosmetics/coverage/coverage_render.cpp and the launcher's model code with g++ (into
build-cosmetics-coverage/ at the top, never committed; a few minutes the first time) and runs it. Open
index.html in a browser; with --serve the page is also at http://127.0.0.1:8793 until Ctrl+C. The pictures are the
disc's own models: write to a folder that is never committed (validation/ is ignored).

SPDX-License-Identifier: GPL-2.0-or-later
"""
import json
import os
import struct
import subprocess
import sys
import zlib
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))
FIGHTERS = ["Captain Falcon", "Donkey Kong", "Fox", "Mr. Game & Watch", "Kirby", "Bowser", "Link", "Luigi", "Mario", "Marth", "Mewtwo",
            "Ness", "Peach", "Pikachu", "Popo", "Jigglypuff", "Samus", "Yoshi", "Zelda", "Sheik", "Falco", "Young Link", "Dr. Mario",
            "Roy", "Pichu", "Ganondorf", "Nana"]
KINDS = ("was", "all", "allmark", "mat", "matmark")
BACKSLASH = chr(92)
# What the program is made of: the launcher's model code with the menu check's stand-ins for the game (tests/hit_effects/
# stub), as tests/launcher_menu/build_check.sh compiles it.
SOURCES = ["tests/cosmetics/coverage/coverage_render.cpp", "tests/hit_effects/gxmini.cpp", "runtime/gx/gx_texture.cpp", "runtime/cosmetics/skin.cpp",
           "runtime/cosmetics/places.cpp", "runtime/cosmetics/materials.cpp", "app/launcher/canvas.cpp", "app/launcher/hsd_model.cpp",
           "app/launcher/hsd_anim.cpp", "app/launcher/fighter_model.cpp", "app/launcher/fighter_dynamics.cpp", "app/launcher/menu_art.cpp"]
# What the portrait studio's check adds (tests/cosmetics/portrait_studio_test.cpp).
STUDIO = ["app/launcher/portrait_studio.cpp", "app/launcher/soft_gx.cpp", "runtime/cosmetics/portrait_pose.cpp", "runtime/cosmetics/pictures.cpp",
          "runtime/cosmetics/match.cpp", "runtime/cosmetics/nucleus.cpp", "runtime/cosmetics/downloads.cpp", "runtime/cosmetics/file_check.cpp", "runtime/cosmetics/store.cpp", "runtime/cosmetics/sheik_portrait.cpp"]
FLAGS = ["-std=c++17", "-O1", "-w", "-Itests/hit_effects/stub", "-Itests/hit_effects", "-include", "cstddef", "-Iapp", "-Iapp/launcher", "-Iruntime/hle",
         "-Iruntime/gx", "-Iruntime/cosmetics", "-Ithird_party"]


def build(main=None, more=()):
    """The program, compiled again where a source or a file it includes is newer than its object. `main`: another
    program on the same model code (tools/cosmetics/icon_labels.py's icon_render.cpp), with `more` sources."""
    port = os.path.join(ROOT, "src", "port")
    out = os.path.join(ROOT, "build-cosmetics-coverage")
    os.makedirs(out, exist_ok=True)

    def stale(obj):
        dep = obj[:-2] + ".d"
        if not (os.path.exists(obj) and os.path.exists(dep)):
            return True
        made = os.path.getmtime(obj)
        names = open(dep).read().replace(BACKSLASH + "\n", " ").split(": ", 1)[-1].split()
        for name in names:
            path = name if os.path.isabs(name) else os.path.join(port, name)
            if not os.path.exists(path) or os.path.getmtime(path) > made:
                return True
        return False

    def one(source):
        obj = os.path.join(out, source.replace("/", "_") + ".o")
        if stale(obj):
            subprocess.check_call(["g++"] + FLAGS + ["-MMD", "-MF", obj[:-2] + ".d", "-c", source, "-o", obj], cwd=port)
        return obj
    with ThreadPoolExecutor(max(2, (os.cpu_count() or 4) - 2)) as pool:
        objects = list(pool.map(one, ([main] + SOURCES[1:] + list(more)) if main else SOURCES))
    name = os.path.splitext(os.path.basename(main or SOURCES[0]))[0]
    exe = os.path.join(out, name + ".exe" if os.name == "nt" else name)
    if not os.path.exists(exe) or any(os.path.getmtime(o) > os.path.getmtime(exe) for o in objects):
        subprocess.check_call(["g++"] + objects + ["-o", exe] + (["-static"] if os.name == "nt" else []))
    return exe


def png(path_ppm, path_png):
    data = open(path_ppm, "rb").read()
    head = data.split(b"\n", 3)
    width, height = (int(v) for v in head[1].split())
    rgb = head[3]

    def chunk(tag, body):
        return struct.pack(">I", len(body)) + tag + body + struct.pack(">I", zlib.crc32(tag + body) & 0xFFFFFFFF)
    rows = b"".join(b"\x00" + rgb[y * width * 3:(y + 1) * width * 3] for y in range(height))
    with open(path_png, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(rows, 6)) + chunk(b"IEND", b""))


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    if len(args) < 3:
        print(__doc__)
        return 2
    disc, dol, to = args[:3]
    neutral = "--neutral" in sys.argv
    os.makedirs(os.path.join(to, "pictures"), exist_ok=True)
    exe = build()
    work = os.path.join(to, "work")
    os.makedirs(work, exist_ok=True)

    def fighter(subject):
        r = subprocess.run([exe, disc, dol, work, str(subject), "0" if neutral else "all", "small"], stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True)
        return r.stdout
    with ThreadPoolExecutor(max(2, (os.cpu_count() or 4) - 2)) as pool:
        for text in pool.map(fighter, range(27)):
            sys.stdout.write(text)
    costumes = []
    for name in sorted(f for f in os.listdir(work) if f.endswith(".json")):
        data = json.load(open(os.path.join(work, name)))
        data["groups"] = [g for g in data["groups"] if g["shown"]]
        data["left"] = [sum(g["left"][k] for g in data["groups"]) for k in (0, 1)]
        data["same"] = [sum(g["same"][k] for g in data["groups"]) for k in (0, 1)]
        costumes.append(data)
    costumes.sort(key=lambda c: (c["subject"], c["costume"]))

    def pictures(c):
        for look in c["looks"]:
            for kind in KINDS:
                src = os.path.join(work, "%s_%s_%s.ppm" % (c["file"], look, kind))
                if os.path.exists(src):
                    png(src, os.path.join(to, "pictures", "%s_%s_%s.png" % (c["file"], look, kind)))
                    os.remove(src)
    with ThreadPoolExecutor(8) as pool:
        list(pool.map(pictures, costumes))
    for name in os.listdir(work):
        os.remove(os.path.join(work, name))
    os.rmdir(work)
    page = open(os.path.join(HERE, "coverage.html"), encoding="utf-8").read()
    page = page.replace("/*DATA*/", "const COSTUMES=%s,FIGHTERS=%s;" % (json.dumps(costumes, separators=(",", ":")), json.dumps(FIGHTERS)))
    with open(os.path.join(to, "index.html"), "w", encoding="utf-8") as f:
        f.write(page)
    worst = sorted(costumes, key=lambda c: -c["left"][0])[:5]
    print("%d costumes; most left with everything set: %s" % (len(costumes), ", ".join("%s %d" % (c["file"], c["left"][0]) for c in worst)))
    print("open %s" % os.path.join(to, "index.html"))
    if "--serve" in sys.argv:
        import functools
        import http.server
        print("or http://127.0.0.1:8793 (Ctrl+C stops it)")
        handler = functools.partial(http.server.SimpleHTTPRequestHandler, directory=to)
        try:
            http.server.ThreadingHTTPServer(("127.0.0.1", 8793), handler).serve_forever()
        except KeyboardInterrupt:
            pass
    return 0


if __name__ == "__main__":
    sys.exit(main())
