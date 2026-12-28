#!/usr/bin/env python3
"""General. Makes ninja recompile objects whose header list was lost.

ninja learns which headers a file includes from the compiler. When that list is lost, its record holds 0 files, and
a changed header never recompiles the object again: it stays from an old build, silently. (2026-12-22: mu_entry.c kept
host API version 62 while mu_host.h said 64, and the game refused to start.) A compiled file always lists at least
itself, so 0 is always wrong. This deletes those objects, and the next build makes them again.

    python tools/ninja_missing_deps.py <build folder> [--ninja <ninja.exe>] [--dry-run]

Run it before the build, never while one is running in that folder. SPDX-License-Identifier: GPL-3.0-or-later
"""
import argparse
import pathlib
import re
import subprocess
import sys


def main():
    a = argparse.ArgumentParser()
    a.add_argument("build", type=pathlib.Path)
    a.add_argument("--ninja", default="ninja")
    a.add_argument("--dry-run", action="store_true")
    o = a.parse_args()
    if not (o.build / ".ninja_deps").is_file():
        return 0   # nothing built yet
    r = subprocess.run([o.ninja, "-C", str(o.build), "-t", "deps"], capture_output=True, text=True, errors="replace")
    if r.returncode:
        print("ninja_missing_deps: " + (r.stderr or r.stdout).strip(), file=sys.stderr)
        return 1
    root = o.build.resolve()
    for name in re.findall(r"^(.+\.(?:obj|o)): #deps 0,", r.stdout, re.M):
        path = (root / name).resolve()
        if root not in path.parents or not path.is_file():
            continue
        print(f"ninja_missing_deps: {name} has no header list; it will be compiled again")
        if not o.dry_run:
            path.unlink()
    return 0


if __name__ == "__main__":
    sys.exit(main())
