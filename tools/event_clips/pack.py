#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Packs a recorded event (record.py's raw file) into the clip Training CE's event menu plays (app/launcher/event_clip.cpp
reads it, and says how it is laid out).

    pack.py <raw> <out.clip> <from> <to> [zoom [x [y]]] [--player N] [--before N]

Only the frames shown are kept, and --before of them (default 40) for the camera, dust and capes to settle; they are
numbered from Slippi's first frame, -123, as a match's.
"""
import argparse, struct

FIRST = -123
POLE, LAVA = 0x50, 0x51   # the recorder's own: a pole of Slalom's, the lava's height
KEEP = {0x36, 0x37, 0x38, 0x3A, 0x3B, 0x3C, POLE, LAVA}


def events(data):
    at = 0
    while at + 3 <= len(data):
        n = data[at + 1] << 8 | data[at + 2]
        yield data[at], bytearray(data[at + 3:at + 3 + n])
        at += 3 + n


def pack(raw, start, end, zoom=1.0, x=.5, y=.5, player=0, before=40):
    sizes, out, last, first = {}, bytearray(), {}, max(FIRST, start - before)
    kept = []
    for command, p in events(raw):
        sizes[command] = len(p)
        if command not in KEEP:
            continue
        if command == 0x36:
            if any(c == 0x36 for c, _ in kept):
                break
        else:
            frame = struct.unpack('>i', p[:4])[0]
            if frame < first or frame > end:
                continue
            struct.pack_into('>i', p, 0, frame - first + FIRST)
            if command == 0x3C:
                struct.pack_into('>i', p, 4, frame - first + FIRST)
        kept.append((command, p))
    table = b''.join(struct.pack('>BH', c, n) for c, n in sorted(sizes.items()) if c in KEEP)
    out += b'EVC1' + struct.pack('>B2i3f', player, start - first + FIRST, end - first + FIRST, zoom, x, y)
    out += bytes([0x35, len(table) + 1]) + table
    for command, p in kept:
        who = p[4] << 1 | p[5] if command in (0x37, 0x38) else 0
        if command == 0x3B:
            who = p[0x24]   # the item's own number: its low byte
        if command == POLE:
            who = p[5]   # its place: a pole's own
        old = last.get((command, who), bytearray(len(p)))
        mask, changed = bytearray((len(p) + 7) // 8), bytearray()
        for i, v in enumerate(p):
            if v != old[i]:
                mask[i >> 3] |= 1 << (i & 7)
                changed.append(v)
        out += bytes([command, who]) + mask + changed
        last[command, who] = p
    return bytes(out + b'\0')


if __name__ == '__main__':
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument('raw'); a.add_argument('out'); a.add_argument('start', type=int); a.add_argument('end', type=int)
    a.add_argument('view', type=float, nargs='*')
    a.add_argument('--player', type=int, default=0); a.add_argument('--before', type=int, default=40)
    a = a.parse_args()
    clip = pack(open(a.raw, 'rb').read(), a.start, a.end, *a.view, player=a.player, before=a.before)
    open(a.out, 'wb').write(clip)
    print('%s: %d frames, %d bytes' % (a.out, a.end - a.start + 1, len(clip)))
