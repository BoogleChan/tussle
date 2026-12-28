#!/usr/bin/env python3
"""Where the console's functions are in the native game library: melee_game.confn, written beside it.

    python tools/console_functions.py <symbols.txt> <nm> <melee_game.dbg> <image base hex> <output file> <melee_game.dll>

A recording that Training Mode CE exported on a console holds the game's callbacks as console addresses (a fighter's
animation callback, an item's collision callback). The Lab's import needs the same functions here
(src/sourceport/game/training_ce/shim/mu_tmce_console.c, through MuHostApi::console_function).

The decomp's config/GALE01/symbols.txt names every console function and its address; the library's debug symbols
give the native address of the same names, functions private to one file included. A name that several native
functions carry is left out rather than guessed. Output: "# dll_size <bytes>", which ties the file to that build of
the library, then a line per function: "<console address hex> <image offset hex>", in address order.
"""
import collections
import os
import re
import subprocess
import sys

SYMBOL = re.compile(r'^(\S+) = \.\w+:0x([0-9A-Fa-f]+); // type:function')


def main():
    symbols, nm, dbg, base, out, dll = sys.argv[1:7]
    base = int(base, 16)
    native = collections.defaultdict(set)
    listing = subprocess.run([nm, dbg], capture_output=True, text=True, check=True).stdout
    for line in listing.splitlines():
        p = line.split()
        if len(p) == 3 and p[1] in 'tT':
            native[p[2]].add(int(p[0], 16))
    rows, console_names = [], collections.Counter()
    entries = []
    with open(symbols, encoding='utf-8', errors='replace') as f:
        for line in f:
            m = SYMBOL.match(line)
            if m:
                entries.append((m[1], int(m[2], 16)))
                console_names[m[1]] += 1
    for name, address in entries:
        places = native.get(name)
        if places and len(places) == 1 and console_names[name] == 1:
            offset = next(iter(places)) - base
            if offset > 0:
                rows.append((address, offset))
    if len(rows) < 10000:
        raise SystemExit('console_functions: only %d functions matched; the symbols are not this library\'s' % len(rows))
    rows.sort()
    with open(out, 'w', newline='\n') as f:
        f.write('# dll_size %d\n' % os.path.getsize(dll))
        f.writelines('%x %x\n' % r for r in rows)
    print('%s: %d of the console\'s %d functions' % (os.path.basename(out), len(rows), len(entries)))


if __name__ == '__main__':
    main()
