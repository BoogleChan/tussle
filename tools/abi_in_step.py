#!/usr/bin/env python3
"""Project-specific. Tells build.bat when the headers both programs share changed while it was building.

melee_port.exe and melee_game.dll are built one after the other and only work as a pair. An edit to
src/port/runtime/abi between the two leaves a program and a library that refuse each other at start
(2026-12-23: the program had host API version 67, the library 68).

    python tools/abi_in_step.py save <file>    before the program is built
    python tools/abi_in_step.py check <file>   after the library is built: exit code 1 when they changed

SPDX-License-Identifier: GPL-3.0-or-later
"""
import hashlib
import pathlib
import sys

ABI = pathlib.Path(__file__).resolve().parent.parent / "src" / "port" / "runtime" / "abi"


def now():
    return "".join(f"{hashlib.sha256(p.read_bytes()).hexdigest()} {p.name}\n" for p in sorted(ABI.glob("*.h")))


def main():
    if len(sys.argv) != 3 or sys.argv[1] not in ("save", "check"):
        print(__doc__, file=sys.stderr)
        return 2
    file = pathlib.Path(sys.argv[2])
    if sys.argv[1] == "save":
        file.write_text(now(), encoding="utf-8")
        return 0
    was, new = set(file.read_text(encoding="utf-8").splitlines()), set(now().splitlines())
    changed = sorted({line.split(" ", 1)[1] for line in was ^ new})
    if changed:
        print("Changed while the build ran: " + ", ".join(changed))
    return 1 if changed else 0


if __name__ == "__main__":
    sys.exit(main())
