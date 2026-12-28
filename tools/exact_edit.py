#!/usr/bin/env python3
"""Exact text replacements in a file, each of which must match exactly once, keeping the file's line endings (CRLF
or LF) and encoding. Safer than sed for multi-line C edits in files other people also edit: a replacement that no
longer matches (someone changed those lines) stops the whole edit and writes nothing.

As a module:
    from exact_edit import edit
    edit('src/x.c', [(old_text, new_text), ...])        # old_text written with \\n line ends
From the shell (one replacement, from two files holding the old and new text):
    python tools/exact_edit.py <file> <old.txt> <new.txt>
"""
import sys


def edit(path, pairs):
    raw = open(path, 'rb').read().decode('utf-8')
    crlf = '\r\n' in raw
    s = raw.replace('\r\n', '\n')
    for old, new in pairs:
        old, new = old.replace('\r\n', '\n'), new.replace('\r\n', '\n')
        n = s.count(old)
        if n != 1:
            raise SystemExit('%s: found %d times (must be once): %r' % (path, n, old[:80]))
        s = s.replace(old, new)
    if crlf:
        s = s.replace('\n', '\r\n')
    open(path, 'wb').write(s.encode('utf-8'))


if __name__ == '__main__':
    if len(sys.argv) != 4:
        print(__doc__)
        sys.exit(1)
    edit(sys.argv[1], [(open(sys.argv[2], encoding='utf-8').read(), open(sys.argv[3], encoding='utf-8').read())])
    print('edited', sys.argv[1])
