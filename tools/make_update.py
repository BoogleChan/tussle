"""Make a release the port's own updater can read (src/port/runtime/online/updater.h).

    python tools/make_update.py list <folder>    before zipping: writes files.json, the names of what the release holds
    python tools/make_update.py release <zip>    after zipping: writes update.json beside the zip

A GitHub release then needs two files attached: the zip and update.json. The updater reads update.json from the newest
release (drafts and pre-releases are left alone), compares each file's SHA-256 with the player's, and downloads only
the changed files' own bytes out of the zip. The version and build number are read from melee_port.exe itself, so they
can't disagree with it.
"""
from __future__ import annotations

import hashlib
import json
import struct
import sys
import zipfile
from pathlib import Path

PROGRAM = "melee_port.exe"


def version_of(exe: bytes) -> tuple[str, int]:
    """The file version Windows shows: 0.9.201.37 is version 0.9.201, build 37."""
    at = exe.find(struct.pack("<II", 0xFEEF04BD, 0x00010000))
    if at < 0:
        raise SystemExit(f"{PROGRAM} has no version in it")
    high, low = struct.unpack_from("<II", exe, at + 8)
    return f"{high >> 16}.{high & 0xFFFF}.{low >> 16}", low & 0xFFFF


def make_list(folder: Path) -> None:
    files = sorted(p.relative_to(folder).as_posix() for p in folder.rglob("*") if p.is_file() and p.name != "files.json")
    (folder / "files.json").write_text(json.dumps({"files": files + ["files.json"]}, indent=1), encoding="utf-8")
    print(f"files.json: {len(files) + 1} files")


def make_release(zip_path: Path) -> None:
    files, version, build, listed = [], "", 0, None
    with zipfile.ZipFile(zip_path) as z, open(zip_path, "rb") as raw:
        for e in z.infolist():
            name = e.filename.replace("\\", "/")   # Compress-Archive writes '\'
            if name.endswith("/"):
                continue
            path = name.split("/", 1)[1]   # without the folder at the zip's top
            if e.compress_type not in (zipfile.ZIP_STORED, zipfile.ZIP_DEFLATED) or e.flag_bits & 1:
                raise SystemExit(f"{path}: packed in a way the updater can't read")
            raw.seek(e.header_offset)
            head = raw.read(30)
            if head[:4] != b"PK\3\4":
                raise SystemExit(f"{path}: broken zip")
            name_size, extra_size = struct.unpack_from("<HH", head, 26)
            data = z.read(e)
            if path == PROGRAM:
                version, build = version_of(data)
            if path == "files.json":
                listed = set(json.loads(data)["files"])
            files.append({"path": path, "sha256": hashlib.sha256(data).hexdigest(), "size": len(data),
                          "at": e.header_offset + 30 + name_size + extra_size, "packed": e.compress_size,
                          "deflated": e.compress_type == zipfile.ZIP_DEFLATED})
    if not build:
        raise SystemExit(f"{PROGRAM} is missing or its build has no number: build it with build.bat")
    if listed != {f["path"] for f in files}:
        raise SystemExit("files.json does not match the zip: run 'make_update.py list' on the folder before zipping")
    out = zip_path.with_name("update.json")
    out.write_text(json.dumps({"format": 1, "version": version, "build": build, "zip": zip_path.name, "files": files}, indent=1),
                   encoding="utf-8")
    print(f"{out}: version {version} (build {build}), {len(files)} files")


if __name__ == "__main__":
    if len(sys.argv) != 3 or sys.argv[1] not in ("list", "release"):
        raise SystemExit(__doc__)
    (make_list if sys.argv[1] == "list" else make_release)(Path(sys.argv[2]))
