#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Packs a mockup's page and its scripts into one HTML file that opens anywhere (a double click, the app's pane).

    python tools/melee_mockup/one_file.py mockups/my-menu        writes mockups/my-menu.html

The page's own scripts (pack.js, pics.js, ...) hold pictures from the disc, so the result is never committed.
"""
import re
import sys
from pathlib import Path


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    folder = Path(sys.argv[1]).resolve()

    def script(m):
        code = (folder / m.group(1)).read_text(encoding="utf-8")
        return "<script>\n" + re.sub(r"</(?=script)", r"<\\/", code, flags=re.I) + "\n</script>"

    page = re.sub(r'<script src="([^":]+)"></script>', script, (folder / "index.html").read_text(encoding="utf-8"))
    out = folder.with_suffix(".html")
    out.write_text(page, encoding="utf-8", newline="\n")
    print(f"{out} ({out.stat().st_size // 1024} KB)")


main()
