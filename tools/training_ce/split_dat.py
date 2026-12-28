#!/usr/bin/env python3
"""Takes one of Training Mode CE's art files (a HAL sysdolphin archive, .dat) apart into what TM-CE made
itself and what it copied from Melee, so the file can be built again on the player's PC from their own disc
(build_dat.py) and nothing of Melee's is ever kept in this repository.

    python tools/training_ce/split_dat.py <tmce .dat> <out folder> <extracted disc folder> [more folders...]

The archive's data section is cut into objects: from one pointer target to the next (the archive's own
structs, display lists, vertex buffers, pictures). Each object is then either
  - found in one of Melee's files ("disc"): the output records the disc file, the offset and a SHA-1 of the
    bytes, and when its padding differs, TM-CE's bytes there ("patch"), or
  - TM-CE's own ("own"): its bytes go into own.bin.
Pointers are not compared and not kept in either: they are this file's layout, recorded in the manifest
with the root and reference symbols. Small objects (under 32 bytes) and ones with almost no data (fewer than
8 non-zero bytes outside pointers) are kept as own: they are structure (flags, counts), not art.

Writes <out>/manifest.json and <out>/own.bin. build_dat.py with the same disc gives back the input byte for
byte; this script runs it and stops if not.

General: works on any HSD archive made partly from Melee's files.
"""
import hashlib
import json
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import build_dat  # noqa: E402

SKIP = ('Pl', 'Ty', 'Ef', 'Sd', 'Ar', 'Nt', 'Vi', 'Mv', 'Ka')  # fighters, trophies, effects, sound, movies
ANCHOR = 16
# A copy may differ only in its last TAIL bytes (the alignment padding after it, which TM-CE's tool
# wrote anew), and in at most this share of its bytes. Anything else is TM-CE's own: generic shapes
# (a box's display list) look alike everywhere and must not be taken from an unrelated file.
TAIL = 16
MAX_EDIT = 0.25


def parse(b):
    fsize, dsize, nrel, nroot, nref = struct.unpack('>5I', b[:20])
    assert fsize == len(b), 'not an HSD archive'
    base = 0x20
    rel = base + dsize
    rels = [struct.unpack('>I', b[rel + i * 4:rel + i * 4 + 4])[0] for i in range(nrel)]
    st = rel + nrel * 4
    syms = [struct.unpack('>II', b[st + i * 8:st + i * 8 + 8]) for i in range(nroot + nref)]
    strs = st + (nroot + nref) * 8
    def name(o):
        return b[strs + o:b.index(b'\0', strs + o)].decode()
    roots = [[o, name(s)] for o, s in syms[:nroot]]
    refs = [[o, name(s)] for o, s in syms[nroot:]]
    data = b[base:base + dsize]
    return data, rels, roots, refs, b[:0x20], b[st:]


def main():
    src, out = sys.argv[1], sys.argv[2]
    disc_dirs = sys.argv[3:]
    b = open(src, 'rb').read()
    data, rels, roots, refs, header, tail = parse(b)
    dsize = len(data)
    relset = set(rels)
    ptr_at = lambda o: struct.unpack('>I', data[o:o + 4])[0]
    targets = sorted(set(ptr_at(r) for r in rels) | {o for o, _ in roots} | {0})
    targets = [t for t in targets if t < dsize]
    objs = [(t, (targets[i + 1] if i + 1 < len(targets) else dsize) - t) for i, t in enumerate(targets)]

    def masked(o, n):  # bytes with pointer words zeroed
        x = bytearray(data[o:o + n])
        for r in range(o - o % 4, o + n, 4):
            if r in relset:
                for k in range(4):
                    if o <= r + k < o + n:
                        x[r + k - o] = 0
        return bytes(x)

    # anchors: up to three pointer-free 16-byte windows per object, the most varied first
    anchors = {}
    info = []
    for i, (o, n) in enumerate(objs):
        m = masked(o, n)
        live = sum(1 for k in range(n) if m[k] and not any(r in relset for r in [o + k - (o + k) % 4]))
        ok = n >= 32 and live >= 8
        info.append({'masked': m, 'ok': ok, 'best': None})
        if not ok:
            continue
        wins = []
        for a in range(0, n - ANCHOR + 1, 4):
            if any((o + a + k) in relset for k in range(0, ANCHOR, 4)):
                continue
            w = m[a:a + ANCHOR]
            wins.append((-len(set(w)), a, w))
        wins.sort()
        for _, a, w in wins[:3]:
            if len(set(w)) >= 4:
                anchors.setdefault(w, []).append((i, a))

    files = []
    for d in disc_dirs:
        for f in sorted(os.listdir(d)):
            p = os.path.join(d, f)
            if os.path.isfile(p) and f.lower().endswith(('.dat', '.usd')) and not f.startswith(SKIP):
                files.append((f, p))
    seen_names = set()
    for f, p in files:
        if f in seen_names:
            continue
        seen_names.add(f)
        d = open(p, 'rb').read()
        tried = set()
        for x in range(0, len(d) - ANCHOR + 1, 4):
            hits = anchors.get(d[x:x + ANCHOR])
            if not hits:
                continue
            for i, a in hits:
                start = x - a
                o, n = objs[i]
                if start < 0x20 or start + n > len(d) or (i, start) in tried:
                    continue
                tried.add((i, start))
                m = info[i]['masked']
                cand = d[start:start + n]
                diff = [k for k in range(n) if m[k] != cand[k] and (o + k - (o + k) % 4) not in relset]
                live = n - sum(4 for r in range(o, o + n, 4) if r in relset)
                if diff and (diff[0] < n - TAIL or len(diff) > MAX_EDIT * live):
                    continue
                key = (len(diff), f.endswith('.usd'), f)   # fewest edits, then .dat before .usd
                if info[i]['best'] is None or key < info[i]['best'][0]:
                    info[i]['best'] = (key, f, start, diff)

    own = bytearray()
    out_objs = []
    stats = {'own': 0, 'disc': 0, 'edited': 0, 'own_bytes': 0, 'disc_bytes': 0, 'patch_bytes': 0}
    for i, (o, n) in enumerate(objs):
        best = info[i]['best']
        if best:
            _, f, start, diff = best
            d = open(next(p for g, p in files if g == f), 'rb').read()
            e = {'at': o, 'size': n, 'disc': f, 'from': start,
                 'sha1': hashlib.sha1(d[start:start + n]).hexdigest()}
            if diff:
                runs = []
                for k in diff:
                    if runs and runs[-1][0] + len(runs[-1][1]) // 2 == k:
                        runs[-1][1] += '%02x' % info[i]['masked'][k]
                    else:
                        runs.append([k, '%02x' % info[i]['masked'][k]])
                e['patch'] = runs
                stats['edited'] += 1
                stats['patch_bytes'] += len(diff)
            stats['disc'] += 1
            stats['disc_bytes'] += n
        else:
            e = {'at': o, 'size': n, 'own': len(own)}
            own += info[i]['masked']
            stats['own'] += 1
            stats['own_bytes'] += n
        out_objs.append(e)

    manifest = {
        'file': os.path.basename(src),
        'note': 'Made by tools/training_ce/split_dat.py. Built by build_dat.py from this and the player\'s disc.',
        'result_sha1': hashlib.sha1(b).hexdigest(),
        'header': header.hex(),
        'data_size': dsize,
        'objects': out_objs,
        'pointers': [[r, ptr_at(r)] for r in rels],
        'roots': roots,
        'refs': refs,
        'symbols': tail.hex(),
        'stats': stats,
    }
    os.makedirs(out, exist_ok=True)
    with open(os.path.join(out, 'manifest.json'), 'w', newline='\n') as fp:
        json.dump(manifest, fp, indent=0)
        fp.write('\n')
    with open(os.path.join(out, 'own.bin'), 'wb') as fp:
        fp.write(own)

    rebuilt = build_dat.build(out, disc_dirs)
    if rebuilt != b:
        sys.exit('split_dat: the rebuilt file differs from the input')
    print(f"{manifest['file']}: {len(objs)} objects; {stats['disc']} from the disc ({stats['disc_bytes']} B, "
          f"{stats['edited']} with other padding, {stats['patch_bytes']} B); {stats['own']} own "
          f"({stats['own_bytes']} B). Rebuilt byte for byte.")


if __name__ == '__main__':
    main()
