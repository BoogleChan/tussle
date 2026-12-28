#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Lists how a packed scene's joints move: every keyframed turn, place and size, frame by frame.

    python tools/melee_mockup/motions.py <folder with pack.js> [model ...]

Read this before animating anything in a mockup, and play the curves themselves (HSD.ev) instead of making some up.
A line: model joint what  from-to:value>value. No mark: straight. ~: soft, on a curve. |: jumps at the end.
"""
import base64, json, os, re, struct, sys, zlib

WHAT = {1: "turn x", 2: "turn y", 3: "turn z", 5: "place x", 6: "place y", 7: "place z", 8: "size x", 9: "size y", 10: "size z"}
MARK = {1: "|", 2: "", 3: "~", 4: "~", 6: "|"}


def scenes(folder):
    text = open(os.path.join(folder, "pack.js"), encoding="utf-8").read()
    raw = zlib.decompress(base64.b64decode(re.search(r"PACK\s*=\s*[\"']([^\"']+)", text).group(1)))
    return json.loads(raw[4:4 + struct.unpack("<I", raw[:4])[0]])["scenes"]


def main(args):
    if not args:
        sys.exit(__doc__)
    for key, scene in scenes(args[0]).items():
        models = scene["models"]   # a list of models (the match display's) goes by its scene and number
        for name, joints in (models.items() if isinstance(models, dict) else ((f"{key} {n}", m) for n, m in enumerate(models))):
            if args[1:] and not any(a in name for a in args[1:]):
                continue
            for i, joint in enumerate(joints):
                for track in (joint.get("an") or {}).get("tr", []):
                    keys = [k for k in track["k"] if k[1] != 5]
                    moves = [f"{a[0]:g}-{b[0]:g}:{a[2]:.4g}>{b[2]:.4g}{MARK.get(a[1], '?')}" for a, b in zip(keys, keys[1:]) if abs(a[2] - b[2]) > 1e-4]
                    if track["t"] in WHAT and moves:
                        print(name, i, WHAT[track["t"]], " ".join(moves))


if __name__ == "__main__":
    main(sys.argv[1:])
