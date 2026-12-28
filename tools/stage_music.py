#!/usr/bin/env python3
"""The songs each stage file names: its rows of StageParam (the decomp's gr/types.h), read from the disc's Gr*.dat files.

    python tools/stage_music.py <folder of the disc's files> [--header]

Each row: the StKind it is for, the main and alternate song (numbers into lb/lbaudio_ax.static.h's hps_files), the two
songs other modes use, the rule that picks the alternate and its chance. --header prints the table as C++ for
src/port/runtime/cosmetics_audio/stage_songs.h.
"""
import glob, os, struct, sys

def rows(path):
    d = open(path, 'rb').read()
    size, data, relocs, roots, refs = struct.unpack('>5I', d[:20])
    base = 0x20
    root_at = base + data + relocs * 4
    strings = root_at + (roots + refs) * 8
    out = []
    for i in range(roots):
        off, name = struct.unpack('>II', d[root_at + i * 8: root_at + i * 8 + 8])
        s = d[strings + name: d.index(b'\0', strings + name)].decode('ascii', 'replace')
        if s != 'grGroundParam':
            continue
        p = base + off
        params, count = struct.unpack('>Ii', d[p + 0xB0: p + 0xB8])
        for k in range(count):
            r = base + params + k * 0x64
            stkind, main, alt, c, e = struct.unpack('>iiiii', d[r: r + 20])
            rule, chance = struct.unpack('>hh', d[r + 0x14: r + 0x18])
            out.append((stkind, main, alt, c, e, rule, chance))
    return out

def main():
    folder = sys.argv[1]
    header = '--header' in sys.argv
    for path in sorted(glob.glob(os.path.join(folder, 'Gr*.dat'))):
        try:
            for r in rows(path):
                name = os.path.basename(path)
                if header:
                    print('    {"%s", %d, %d, %d, %d, %d},' % (name, r[0], r[1], r[2], r[5], r[6]))
                else:
                    print('%-10s stkind %3d  main %3d  alt %3d  other %3d %3d  rule %d  chance %d' % ((name,) + r))
        except Exception as e:
            print('%s: %s' % (os.path.basename(path), e), file=sys.stderr)

if __name__ == '__main__':
    main()
