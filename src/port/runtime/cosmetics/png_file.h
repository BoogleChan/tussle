// Cosmetics, module png_file: a PNG picture into RGBA, for the portraits and stock icons SSBM Nucleus shows for its
// costumes (nucleus.h). Written from the PNG and DEFLATE specifications (RFC 2083, RFC 1951); no library.
// The bytes are another party's: every length is checked, the picture's size is capped, and nothing is read or
// written outside its buffers. Greyscale, color, palette, with or without alpha, 1 to 16 bits; not interlaced ones.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace cosmetics {

struct PngPicture {
  int width = 0, height = 0;
  std::vector<uint8_t> rgba;          // four bytes a pixel, rows from the top
};
constexpr int kPngSideMost = 2048;
// False (with `why`) for anything that is not a whole, sound PNG of a kind read here.
bool read_png(const uint8_t* data, size_t size, PngPicture& out, std::string* why = nullptr);
// DEFLATE inside a zlib wrapper, to at most `most` bytes. False when the stream is broken or longer.
bool inflate_zlib(const uint8_t* data, size_t size, size_t most, std::vector<uint8_t>& out);

}  // namespace cosmetics
