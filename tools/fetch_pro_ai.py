"""Fetch the one AI of Melee Unlocked's that ships with the game into src/port/third_party/pro_ai/bin/.

Phillip's presets (Settings: a CPU's name tag on the character select) play Melee Unlocked's models of pros. The game
downloads each when a preset needs it, except Mang0's for any opponent: that one is only inside Melee Unlocked's own
release archive, so ours brings it. This reads just that file (21 MB) out of the 184 MB archive on GitHub, with range
requests, and checks it against its SHA-256. The build copies it to Phillip/ beside melee_port.exe; without it that
preset plays Auto's Falco where Mang0 has no model for the opponent.

    py -3.12 tools/fetch_pro_ai.py [--from <the release archive, already here>]
"""
from __future__ import annotations

import argparse
import hashlib
import io
import re
import sys
import urllib.request
import zipfile
from pathlib import Path

ARCHIVE = "https://github.com/Hero88go/melee-unlocked/releases/download/v1.1.7/MeleeUnlocked-1.1.7-win64.zip"
NAME = "falco_d18_mang0_v1.onnx"
SHA256 = "a23192aa8aad28bca87ae01b1ee8555b90375962c53d7d1986d580c842a3de1d"
OUT = Path(__file__).resolve().parents[1] / "src/port/third_party/pro_ai/bin"


class Remote(io.RawIOBase):
    """A file on a server, read a piece at a time."""

    def __init__(self, url: str) -> None:
        self.url, self.at, self.got = url, 0, 0
        self.size = int(re.search(r"/(\d+)$", self._ask(0, 0)[1]).group(1))

    def _ask(self, first: int, last: int) -> tuple[bytes, str]:
        req = urllib.request.Request(self.url, headers={"User-Agent": "slippi-crt-recomp-build", "Range": f"bytes={first}-{last}"})
        with urllib.request.urlopen(req, timeout=60) as r:
            if r.status != 206:   # the whole archive would come
                raise SystemExit("the server doesn't send parts of a file; download the archive and use --from")
            return r.read(), r.headers["Content-Range"]

    def seekable(self) -> bool:
        return True

    def readable(self) -> bool:
        return True

    def tell(self) -> int:
        return self.at

    def seek(self, to: int, whence: int = 0) -> int:
        self.at = to + (0, self.at, self.size)[whence]
        return self.at

    def readinto(self, into) -> int:
        n = min(len(into), self.size - self.at)
        if n <= 0:
            return 0
        data = self._ask(self.at, self.at + n - 1)[0]
        into[:len(data)] = data
        self.at += len(data)
        self.got += len(data)
        return len(data)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--from", dest="archive", type=Path)
    ap.add_argument("--out", type=Path, default=OUT)
    args = ap.parse_args()
    source = args.archive.open("rb") if args.archive else io.BufferedReader(Remote(ARCHIVE), 4 << 20)
    with zipfile.ZipFile(source) as z:
        member = next((m for m in z.namelist() if m.endswith("/" + NAME) or m == NAME), None)
        if member is None:
            raise SystemExit(f"{NAME} is not in the archive")
        data = z.read(member)
    if hashlib.sha256(data).hexdigest() != SHA256:
        raise SystemExit(f"{NAME}: SHA-256 does not match")
    args.out.mkdir(parents=True, exist_ok=True)
    (args.out / NAME).write_bytes(data)
    print(f"{NAME}: {len(data) / 1e6:.1f} MB from Melee Unlocked")
    return 0


if __name__ == "__main__":
    sys.exit(main())
