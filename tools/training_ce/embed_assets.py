#!/usr/bin/env python3
"""Turns Training CE's art source (src/sourceport/game/training_ce/assets/, split_dat.py's folders) and
Volleyball Mode's (src/sourceport/game/akaneia/assets/), and Smashketball's and Soccer's files (src/sourceport/game/remix/assets/), into the C++ header the port's builder reads
(src/port/runtime/host/training_ce_files.cpp). The build runs it; the output goes into the build folder and holds
only TM-CE's, Akaneia's and our own bytes and where Melee's are on the disc.

    python tools/training_ce/embed_assets.py <assets folder>... <out .h>

Each of FILES is looked for in the folders in turn: a split_dat.py folder, or a file with nothing of Melee's in it.
"""
import hashlib
import json
import os
import struct
import sys

FILES = ['eventMenu', 'lab', 'labCSS', 'wavedash', 'GrMVb', 'volley.ssm', 'GrSkb.dat', 'GrSoc.dat', 'hoops.ssm']


def bytes_literal(b):
    rows = []
    for i in range(0, len(b), 24):
        rows.append('  ' + ','.join(str(x) for x in b[i:i + 24]) + ',')
    return '\n'.join(rows) if rows else '  0,'


def array(name, b):
    """A byte table: (its C++, its address). A large one goes in as words, which a compiler takes far quicker."""
    if len(b) < 0x10000:
        return f'static const uint8_t {name}[] = {{\n{bytes_literal(b)}\n}};', name
    words = struct.unpack(f'<{(len(b) + 7) // 8}Q', b + bytes(-len(b) % 8))
    rows = ['  ' + ','.join(f'{w}u' if w < 1 << 31 else f'{w}ull' for w in words[i:i + 8]) + ',' for i in range(0, len(words), 8)]
    return f'static const uint64_t {name}[] = {{\n' + '\n'.join(rows) + '\n};', f'(const uint8_t*){name}'


def source(folders, name):
    """(manifest, own bytes) of one file."""
    for folder in folders:
        at = os.path.join(folder, name)
        if os.path.isdir(at):
            return json.load(open(os.path.join(at, 'manifest.json'))), open(os.path.join(at, 'own.bin'), 'rb').read()
        if os.path.isfile(at):
            b = open(at, 'rb').read()
            return {'file': name, 'header': b[:32].hex(), 'data_size': len(b) - 32, 'symbols': '', 'pointers': [],
                    'objects': [{'at': 0, 'size': len(b) - 32, 'own': 0}], 'result_sha1': hashlib.sha1(b).hexdigest()}, b[32:]
    sys.exit(f'{name} is in none of {folders}')


def main():
    folders, out = sys.argv[1:-1], sys.argv[-1]
    discs = []
    parts = ['// Made by tools/training_ce/embed_assets.py from the assets folders. Do not edit.',
             '#pragma once', '// Included by training_ce_files.cpp after training_ce_files.h.', 'namespace training_ce_gen {',
             'using namespace host_training_ce;']
    tables = []
    for name in FILES:
        m, own = source(folders, name)
        patch = bytearray()
        objs = []
        for e in m['objects']:
            if 'own' in e:
                objs.append(f"{{{e['at']},{e['size']},{e['own']},0,0,nullptr,0,0}}")
                continue
            if e['disc'] not in discs:
                discs.append(e['disc'])
            first = len(patch)
            runs = []
            for k, h in e.get('patch', []):
                runs.append((k, bytes.fromhex(h)))
            # patches: [u32 offset in object, u32 length, bytes]
            for k, b in runs:
                patch += k.to_bytes(4, 'little') + len(b).to_bytes(4, 'little') + b
            objs.append(f"{{{e['at']},{e['size']},-1,{discs.index(e['disc'])},{e['from']},\"{e['sha1']}\","
                        f"{first},{len(runs)}}}")
        ptrs = ','.join(f'{{{a},{v}}}' for a, v in m['pointers'])
        p = name.replace('.', '_') + '_'
        header, symbols = bytes.fromhex(m['header']), bytes.fromhex(m['symbols'])
        table, own_at = array(f'{p}own', own)
        parts.append(table)
        for what, b in (('patch', patch), ('header', header), ('symbols', symbols)):
            parts.append(array(p + what, bytes(b))[0])
        parts.append(f'static const Object {p}objects[] = {{\n  ' + ',\n  '.join(objs) + '\n};')
        parts.append(f'static const Pointer {p}pointers[] = {{{ptrs or "{0,0}"}}};')
        tables.append(f'  {{"{m["file"]}", {p}header, {len(header)}, {m["data_size"]}, {p}objects, {len(objs)}, '
                      f'{p}pointers, {len(m["pointers"])}, {p}symbols, {len(symbols)}, {own_at}, {len(own)}, '
                      f'{p}patch, {len(patch)}, "{m["result_sha1"]}"}}')
    parts.append('static const char* const kDiscFiles[] = {' + ','.join(f'"{d}"' for d in discs) + '};')
    parts.append('static const Archive kArchives[] = {\n' + ',\n'.join(tables) + '\n};')
    parts.append('}  // namespace training_ce_gen')
    os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
    text = '\n'.join(parts) + '\n'
    if not os.path.exists(out) or open(out).read() != text:
        open(out, 'w', newline='\n').write(text)


if __name__ == '__main__':
    main()
