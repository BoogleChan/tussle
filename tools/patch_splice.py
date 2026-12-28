#!/usr/bin/env python3
"""Replaces whole files' sections in a git diff (a .patch of many files) with newer diffs of those files, leaving
every other section byte for byte as it was. For a patch several people or agents edit: regenerate only your own
files' sections instead of the whole patch.

    python tools/patch_splice.py <patch> <out> <path>=<diff of that path> [...]

Make each <diff> with `git diff --binary <base> -- <path>` from the patched tree. Fails if a path has no section in
the patch (add a new file's section by hand). Example (this project, CLAUDE.md "crt-native.patch"):
    git -c safe.directory=* diff --binary 039c4bf -- src/melee/mn/mnmainrule.c > mnmainrule.diff
    python tools/patch_splice.py src/sourceport/patches/crt-native.patch new.patch src/melee/mn/mnmainrule.c=mnmainrule.diff
Then apply <out> to a clean checkout of <base> and compare with the tree before writing it over the patch.
"""
import re
import sys


def main(argv):
    if len(argv) < 4:
        print(__doc__)
        return 1
    data = open(argv[1], 'rb').read()
    parts = re.split(rb'(?m)^(?=diff --git )', data)
    head, sections = parts[0], parts[1:]
    repl = {}
    for arg in argv[3:]:
        path, diff = arg.split('=', 1)
        repl[path.encode()] = open(diff, 'rb').read()
    done, out = set(), [head]
    for sec in sections:
        m = re.match(rb'diff --git a/(\S+) b/', sec.split(b'\n', 1)[0])
        key = m.group(1) if m else None
        if key in repl:
            out.append(repl[key])
            done.add(key)
        else:
            out.append(sec)
    missing = set(repl) - done
    if missing:
        print('no section for', b', '.join(sorted(missing)).decode())
        return 1
    open(argv[2], 'wb').write(b''.join(out))
    print('sections', len(sections), 'replaced', len(done))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
