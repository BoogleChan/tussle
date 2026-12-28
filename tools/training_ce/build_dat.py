#!/usr/bin/env python3
"""Builds one of Training Mode CE's art files from its source data (split_dat.py's manifest.json and
own.bin) and the player's own Melee disc files. The reference for the port's builder, and split_dat.py's
proof that nothing was lost.

    python tools/training_ce/build_dat.py <source folder> <out .dat> <extracted disc folder> [more folders...]

Each object is TM-CE's own bytes or a range of a disc file (checked against its SHA-1, then TM-CE's edits
applied); then this file's pointers, symbols and header are written. Stops if a disc file is missing or
not the one the data was made from (Melee NTSC 1.02).

General: works for any archive split_dat.py took apart.
"""
import hashlib
import json
import os
import struct
import sys


def build(folder, disc_dirs):
    m = json.load(open(os.path.join(folder, 'manifest.json')))
    own = open(os.path.join(folder, 'own.bin'), 'rb').read()
    cache = {}

    def disc(name):
        if name not in cache:
            for d in disc_dirs:
                p = os.path.join(d, name)
                if os.path.isfile(p):
                    cache[name] = open(p, 'rb').read()
                    break
            else:
                raise SystemExit(f'build_dat: {name} is not in the disc folders')
        return cache[name]

    data = bytearray(m['data_size'])
    for e in m['objects']:
        at, n = e['at'], e['size']
        if 'own' in e:
            data[at:at + n] = own[e['own']:e['own'] + n]
            continue
        src = disc(e['disc'])[e['from']:e['from'] + n]
        if hashlib.sha1(src).hexdigest() != e['sha1']:
            raise SystemExit(f"build_dat: {e['disc']} at 0x{e['from']:X} is not the expected data (not NTSC 1.02?)")
        data[at:at + n] = src
        for k, hexbytes in e.get('patch', []):
            part = bytes.fromhex(hexbytes)
            data[at + k:at + k + len(part)] = part
    for at, value in m['pointers']:
        data[at:at + 4] = struct.pack('>I', value)
    rel = b''.join(struct.pack('>I', at) for at, _ in m['pointers'])
    out = bytes.fromhex(m['header']) + bytes(data) + rel + bytes.fromhex(m['symbols'])
    if hashlib.sha1(out).hexdigest() != m['result_sha1']:
        raise SystemExit(f"build_dat: {m['file']} came out different from TM-CE's")
    return out


if __name__ == '__main__':
    out = build(sys.argv[1], sys.argv[3:])
    open(sys.argv[2], 'wb').write(out)
    print(f'{sys.argv[2]}: {len(out)} bytes')
