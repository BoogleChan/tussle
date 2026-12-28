#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Training CE's event menu's recorded examples (src/port/app/source/event_clips/*.clip) as the header
app/source/event_clip_files.cpp includes. The build runs it.

    python tools/event_clips/embed_clips.py <folder> <out .h>
"""
import glob, os, struct, sys

folder, out = sys.argv[1:]
parts, rows = ['// Made by tools/event_clips/embed_clips.py. Do not edit.\n'], []
for path in sorted(glob.glob(os.path.join(folder, '*.clip'))):
    name = os.path.splitext(os.path.basename(path))[0]
    b = open(path, 'rb').read()
    words = struct.unpack('<%dQ' % ((len(b) + 7) // 8), b + bytes(-len(b) % 8))   # words: a compiler takes them far quicker
    parts.append('static const uint64_t clip_%s[] = {\n%s};\n' % (name, ''.join(
        '  ' + ','.join('%dull' % w for w in words[i:i + 8]) + ',\n' for i in range(0, len(words), 8))))
    rows.append('  {"%s", (const uint8_t*)clip_%s, %d},\n' % (name, name, len(b)))
if not rows:
    sys.exit('no clips in ' + folder)
parts.append('static const ClipFile kClips[] = {\n%s};\n' % ''.join(rows))
os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
open(out, 'w', encoding='utf-8', newline='\n').write(''.join(parts))
