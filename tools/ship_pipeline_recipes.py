#!/usr/bin/env python3
"""Gathers the pipeline recipes players' sessions saved into the one file a release ships, so a first
session builds those pipelines before its first frame instead of hitching mid-match.

    python tools/ship_pipeline_recipes.py --out <release>/shadercache/shipped/recipes.bin <cache or file> [...]

Each input is a shader cache folder (every recipes.bin under it is read: Direct3D's at its top, Vulkan's
in vulkan-v1/, older builds' in their own folders, an earlier shipped/) or a recipes.bin. The output
keeps each recipe once, in input order, at most 16384, and the existing output is read first, so the
shipped file only grows. The format is the renderers' (src/port/runtime/gx/gx_state_recipes.h): u64
magic, u64 count, u64 hash of the records, then 1384-byte records of GX state (topology, vertex
components, the 256 BP registers, XF registers 0x1000-0x1057). They hold no pictures or code, only the
draw state shaders are generated from, so they fit every build of the renderer.

The output is made from play, never committed (like everything from the game); build.bat runs this
into the release folder.
"""
import argparse
import os
import struct
import sys

MAGIC = 0x3150535247505847
RECORD = 8 + 256 * 4 + 0x58 * 4
MAX = 16384
MASK = (1 << 64) - 1


def hash_bytes(data):
    """gx_texture.cpp hash_bytes."""
    h = 0xcbf29ce484222325
    n = len(data) - len(data) % 8
    for (v,) in struct.iter_unpack('<Q', data[:n]):
        h = ((h ^ v) * 0x100000001b3) & MASK
        h ^= h >> 29
    for b in data[n:]:
        h = ((h ^ b) * 0x100000001b3) & MASK
    return h


def read(path):
    try:
        data = open(path, 'rb').read()
    except OSError:
        return []
    if len(data) < 24:
        return []
    magic, count, digest = struct.unpack_from('<QQQ', data)
    body = data[24:24 + count * RECORD]
    if magic != MAGIC or count > MAX or len(body) != count * RECORD or hash_bytes(body) != digest:
        print('  skipped (not a recipe file, or damaged):', path)
        return []
    return [body[i:i + RECORD] for i in range(0, len(body), RECORD)]


def usable(r):
    """What every renderer's prewarm accepts: triangles or lines, texgen counts in range."""
    topology = struct.unpack_from('<I', r, 0)[0]
    xf = 8 + 256 * 4
    texgens = struct.unpack_from('<I', r, xf + 0x3F * 4)[0] & 15
    colors = struct.unpack_from('<I', r, xf + 9 * 4)[0] & 3
    return topology in (2, 3) and texgens <= 8 and colors <= 2


def inputs(paths):
    for p in paths:
        if os.path.isdir(p):
            for d, _, files in sorted(os.walk(p)):
                if 'recipes.bin' in files:
                    yield os.path.join(d, 'recipes.bin')
        else:
            yield p


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--out', required=True)
    ap.add_argument('sources', nargs='+')
    a = ap.parse_args()
    out, seen = [], set()
    out_real = os.path.normcase(os.path.realpath(a.out))
    files = [a.out] + [f for f in inputs(a.sources) if os.path.normcase(os.path.realpath(f)) != out_real]
    for f in files:
        rs = read(f)
        added = 0
        for r in rs:
            if len(out) < MAX and usable(r) and r not in seen:
                seen.add(r)
                out.append(r)
                added += 1
        if rs:
            print('  %-90s %5d recipes, %5d new' % (f, len(rs), added))
    if not out:
        print('no recipes found')
        return 1
    body = b''.join(out)
    os.makedirs(os.path.dirname(os.path.abspath(a.out)), exist_ok=True)
    tmp = a.out + '.new'
    with open(tmp, 'wb') as f:
        f.write(struct.pack('<QQQ', MAGIC, len(out), hash_bytes(body)) + body)
    os.replace(tmp, a.out)
    print('%s: %d recipes (%d KB)' % (a.out, len(out), (24 + len(body)) // 1024))
    return 0


if __name__ == '__main__':
    sys.exit(main())
