#!/usr/bin/env python3
"""BDF bitmap font -> C++ header of 8x8 glyphs (general).

Turns the glyphs of a BDF font whose characters fit an 8x8 cell (Misaki, k8x12's narrow forms cut to 8 rows, any
8-pixel font) into a sorted table a program can search: each entry is the character's Unicode code point, its
advance (with the high bit of the code word set for a half-width glyph of 4) and its 8 rows as one 64-bit word
(row 0 in the top byte, bit 7 of a row the leftmost dot). Rows run from the font's ascent down: with a cell of 8
and a descent of 1, rows 0-6 sit on the baseline and row 7 is below it.

Run: python tools/bdf_glyphs.py <font.bdf> <out.h> [--name kGlyphs] [--min 0x80] [--skip 0xFF01-0xFF5E]
  --min   the lowest code point kept (0x80: leave ASCII to the program's own letters)
  --skip  ranges left out (repeatable), e.g. full-width ASCII the program draws with its own letters
The ping display's table: python tools/bdf_glyphs.py misaki_gothic_2nd.bdf src/port/runtime/gx/osd_misaki.h
  --name kMisaki --min 0x80 --skip 0xFF01-0xFF5E  (Misaki: https://littlelimit.net/misaki.htm, free to use,
  copy and redistribute with or without changes; credited in NOTICE).
"""
import argparse
import re
import sys


def parse_range(s):
    a, _, b = s.partition('-')
    return int(a, 0), int(b or a, 0)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('bdf')
    ap.add_argument('out')
    ap.add_argument('--name', default='kGlyphs')
    ap.add_argument('--min', type=lambda s: int(s, 0), default=0x80)
    ap.add_argument('--skip', type=parse_range, action='append', default=[])
    a = ap.parse_args()

    text = open(a.bdf, encoding='latin-1').read()
    m = re.search(r'FONTBOUNDINGBOX (\d+) (\d+) (-?\d+) (-?\d+)', text)
    cell_h, cell_yoff = int(m.group(2)), int(m.group(4))
    if cell_h > 8:
        sys.exit('only fonts of 8 rows or fewer')
    ascent = cell_h + cell_yoff   # rows above the baseline
    copyright_line = (re.search(r'COPYRIGHT "([^"]*)"', text) or [None, ''])[1]
    font_name = (re.search(r'^FONT (.*)$', text, re.M) or [None, ''])[1]

    glyphs = []
    for chunk in text.split('STARTCHAR')[1:]:
        enc = int(re.search(r'ENCODING (-?\d+)', chunk).group(1))
        if enc < a.min or any(lo <= enc <= hi for lo, hi in a.skip):
            continue
        dwidth = int(re.search(r'DWIDTH (\d+)', chunk).group(1))
        w, h, xo, yo = map(int, re.search(r'BBX (-?\d+) (-?\d+) (-?\d+) (-?\d+)', chunk).group(1, 2, 3, 4))
        bits = chunk.split('BITMAP', 1)[1].split('ENDCHAR', 1)[0].split()
        rows = [0] * 8
        for j, hexrow in enumerate(bits[:h]):
            v = int(hexrow, 16)
            nbits = len(hexrow) * 4
            row = ascent - 1 - (yo + h - 1 - j)   # the glyph's row j, counted from the cell's top
            if not 0 <= row < 8:
                continue
            for x in range(w):
                if v >> (nbits - 1 - x) & 1:
                    col = xo + x
                    if 0 <= col < 8:
                        rows[row] |= 0x80 >> col
        word = 0
        for r in rows:
            word = word << 8 | r
        if dwidth not in (4, 8):
            continue
        glyphs.append((enc, dwidth, word))
    glyphs.sort()

    with open(a.out, 'w', encoding='utf-8', newline='\n') as f:
        f.write('// Made by tools/bdf_glyphs.py from %s (%s). Do not edit.\n' % (font_name, copyright_line))
        f.write('// Each entry: code point (high bit set: half width, an advance of 4; else 8), then rows 0-7 as one word\n')
        f.write('// (row 0 the top byte, bit 7 the leftmost dot; rows 0-6 down to the baseline, row 7 below it).\n')
        f.write('#pragma once\n#include <cstdint>\n\n')
        f.write('#ifndef BDF_GLYPH8_DEFINED\n#define BDF_GLYPH8_DEFINED\nstruct BdfGlyph8 { uint32_t code; uint64_t rows; };\n#endif\n')
        f.write('static const BdfGlyph8 %s[%d] = {\n' % (a.name, len(glyphs)))
        line = ''
        for enc, dw, word in glyphs:
            item = '{0x%X,0x%XULL},' % (enc | (0x80000000 if dw == 4 else 0), word)
            if len(line) + len(item) > 118:
                f.write(line + '\n')
                line = ''
            line += item
        if line:
            f.write(line + '\n')
        f.write('};\n')
    print('%d glyphs -> %s' % (len(glyphs), a.out))


if __name__ == '__main__':
    main()
