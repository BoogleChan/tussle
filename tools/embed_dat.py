#!/usr/bin/env python3
"""Turns an HSD archive's source (training_ce/split_dat.py's folder: manifest.json, own.bin) into a C array, for art
that is all our own or a mod's: nothing in it may come from Melee's disc (such a file has to be built on the player's
PC, as Training CE's are; this script stops at one).

    python tools/embed_dat.py <out .h> <source folder> [more folders...]

Each folder becomes `static const unsigned char dat_<folder name>[]`. General: works on any such archive.
"""
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), 'training_ce'))
import build_dat  # noqa: E402

out = ['/* Made by tools/embed_dat.py. Do not edit. */']
for folder in sys.argv[2:]:
    b = build_dat.build(folder, [])   # no disc folders: a piece from the disc stops it
    out.append('static const unsigned char dat_%s[%d] = {' % (os.path.basename(os.path.normpath(folder)), len(b)))
    out += ['    ' + ', '.join(str(x) for x in b[i:i + 24]) + ',' for i in range(0, len(b), 24)]
    out.append('};')
os.makedirs(os.path.dirname(os.path.abspath(sys.argv[1])), exist_ok=True)
with open(sys.argv[1], 'w', newline='\n') as f:
    f.write('\n'.join(out) + '\n')
