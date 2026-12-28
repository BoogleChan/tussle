// Cosmetics, module png_file: see png_file.h.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "png_file.h"

#include <cstdlib>
#include <cstring>

namespace cosmetics {
namespace {

struct Bits {
  const uint8_t* p;
  size_t size, at = 0;
  uint32_t hold = 0;
  int count = 0;
  bool over = false;
  int get(int n) {
    while (count < n) {
      if (at >= size) { over = true; return 0; }
      hold |= (uint32_t)p[at++] << count;
      count += 8;
    }
    const int v = (int)(hold & ((1u << n) - 1));
    hold >>= n;
    count -= n;
    return v;
  }
};

// A canonical Huffman code, read a bit at a time (RFC 1951, 3.2.2).
struct Huffman {
  uint16_t count[16] = {0}, symbol[288] = {0};
  bool make(const uint8_t* lengths, int n) {
    std::memset(count, 0, sizeof count);
    for (int i = 0; i < n; ++i) ++count[lengths[i]];
    count[0] = 0;
    int left = 1;
    for (int len = 1; len < 16; ++len) { left = left * 2 - count[len]; if (left < 0) return false; }
    uint16_t offs[16];
    offs[1] = 0;
    for (int len = 1; len < 15; ++len) offs[len + 1] = (uint16_t)(offs[len] + count[len]);
    for (int i = 0; i < n; ++i) if (lengths[i]) symbol[offs[lengths[i]]++] = (uint16_t)i;
    return true;
  }
  int decode(Bits& b) const {
    int code = 0, first = 0, index = 0;
    for (int len = 1; len < 16; ++len) {
      code |= b.get(1);
      if (b.over) return -1;
      const int n = count[len];
      if (code - n < first) return symbol[index + (code - first)];
      index += n;
      first += n;
      first <<= 1;
      code <<= 1;
    }
    return -1;
  }
};

constexpr uint16_t kLenBase[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
constexpr uint8_t kLenExtra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
constexpr uint16_t kDistBase[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
constexpr uint8_t kDistExtra[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

bool block(Bits& b, const Huffman& lit, const Huffman& dist, size_t most, std::vector<uint8_t>& out) {
  for (;;) {
    const int s = lit.decode(b);
    if (s < 0) return false;
    if (s < 256) { if (out.size() >= most) return false; out.push_back((uint8_t)s); continue; }
    if (s == 256) return true;
    if (s > 285) return false;
    const int len = kLenBase[s - 257] + b.get(kLenExtra[s - 257]);
    const int d = dist.decode(b);
    if (d < 0 || d > 29) return false;
    const size_t back = (size_t)kDistBase[d] + (size_t)b.get(kDistExtra[d]);
    if (b.over || back > out.size() || out.size() + (size_t)len > most) return false;
    for (int i = 0; i < len; ++i) out.push_back(out[out.size() - back]);
  }
}

bool inflate(const uint8_t* data, size_t size, size_t most, std::vector<uint8_t>& out) {
  Bits b{data, size};
  for (;;) {
    const int last = b.get(1), type = b.get(2);
    if (b.over) return false;
    if (type == 0) {
      b.hold = 0; b.count = 0;
      if (b.at + 4 > size) return false;
      const size_t len = data[b.at] | (size_t)data[b.at + 1] << 8, inv = data[b.at + 2] | (size_t)data[b.at + 3] << 8;
      b.at += 4;
      if ((len ^ inv) != 0xFFFF || b.at + len > size || out.size() + len > most) return false;
      out.insert(out.end(), data + b.at, data + b.at + len);
      b.at += len;
    } else if (type == 1) {
      uint8_t l[288], d[30];
      for (int i = 0; i < 288; ++i) l[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
      std::memset(d, 5, sizeof d);
      Huffman lit, dist;
      if (!lit.make(l, 288) || !dist.make(d, 30) || !block(b, lit, dist, most, out)) return false;
    } else if (type == 2) {
      const int nlit = b.get(5) + 257, ndist = b.get(5) + 1, ncode = b.get(4) + 4;
      if (b.over || nlit > 286 || ndist > 30) return false;
      static constexpr uint8_t kOrder[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
      uint8_t lengths[320] = {0}, code[19] = {0};
      for (int i = 0; i < ncode; ++i) code[kOrder[i]] = (uint8_t)b.get(3);
      Huffman lens;
      if (b.over || !lens.make(code, 19)) return false;
      for (int i = 0; i < nlit + ndist;) {
        const int s = lens.decode(b);
        if (s < 0) return false;
        if (s < 16) { lengths[i++] = (uint8_t)s; continue; }
        int rep = 0;
        uint8_t v = 0;
        if (s == 16) { if (!i) return false; v = lengths[i - 1]; rep = 3 + b.get(2); }
        else if (s == 17) rep = 3 + b.get(3);
        else rep = 11 + b.get(7);
        if (b.over || i + rep > nlit + ndist) return false;
        while (rep--) lengths[i++] = v;
      }
      Huffman lit, dist;
      if (!lengths[256] || !lit.make(lengths, nlit) || !dist.make(lengths + nlit, ndist) || !block(b, lit, dist, most, out)) return false;
    } else return false;
    if (last) return true;
  }
}

uint32_t be32(const uint8_t* p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
bool no(std::string* why, const char* what) { if (why) *why = what; return false; }

}  // namespace

bool inflate_zlib(const uint8_t* data, size_t size, size_t most, std::vector<uint8_t>& out) {
  out.clear();
  if (size < 6 || (data[0] & 15) != 8 || ((data[0] << 8 | data[1]) % 31) != 0 || (data[1] & 0x20)) return false;
  return inflate(data + 2, size - 2, most, out);
}

bool read_png(const uint8_t* data, size_t size, PngPicture& out, std::string* why) {
  out = PngPicture();
  static const uint8_t kSign[8] = {0x89, 'P', 'N', 'G', 13, 10, 26, 10};
  if (size < 8 + 25 || std::memcmp(data, kSign, 8)) return no(why, "not a PNG picture");
  uint32_t w = 0, h = 0;
  int depth = 0, type = 0;
  std::vector<uint8_t> packed, palette, clear;
  bool head = false, end = false;
  for (size_t at = 8; at + 12 <= size && !end;) {
    const uint32_t len = be32(data + at);
    const uint8_t* name = data + at + 4;
    const uint8_t* body = data + at + 8;
    if (len > size || at + 12 + (size_t)len > size) return no(why, "the picture is cut short");
    if (!std::memcmp(name, "IHDR", 4)) {
      if (len != 13 || head) return no(why, "the picture's header is wrong");
      w = be32(body); h = be32(body + 4); depth = body[8]; type = body[9];
      if (!w || !h || w > (uint32_t)kPngSideMost || h > (uint32_t)kPngSideMost) return no(why, "the picture is too large");
      if (body[10] || body[11] || body[12]) return no(why, "the picture is of a kind not read here (interlaced)");
      const bool ok = (type == 0 && (depth == 1 || depth == 2 || depth == 4 || depth == 8 || depth == 16)) || ((type == 2 || type == 4 || type == 6) && (depth == 8 || depth == 16)) ||
                      (type == 3 && (depth == 1 || depth == 2 || depth == 4 || depth == 8));
      if (!ok) return no(why, "the picture's header is wrong");
      head = true;
    } else if (!head) return no(why, "the picture's header is missing");
    else if (!std::memcmp(name, "PLTE", 4)) { if (len % 3 || len > 768) return no(why, "the picture's palette is wrong"); palette.assign(body, body + len); }
    else if (!std::memcmp(name, "tRNS", 4)) { if (len > 256) return no(why, "the picture's palette is wrong"); clear.assign(body, body + len); }
    else if (!std::memcmp(name, "IDAT", 4)) { if (packed.size() + len > 64u * 1024 * 1024) return no(why, "the picture is too large"); packed.insert(packed.end(), body, body + len); }
    else if (!std::memcmp(name, "IEND", 4)) end = true;
    at += 12 + (size_t)len;
  }
  if (!head || packed.empty()) return no(why, "the picture is cut short");
  if (type == 3 && palette.empty()) return no(why, "the picture's palette is missing");
  const int channels = type == 0 ? 1 : type == 2 ? 3 : type == 3 ? 1 : type == 4 ? 2 : 4;
  const size_t bpp = (size_t)(channels * depth + 7) / 8, row = ((size_t)w * channels * depth + 7) / 8, total = (row + 1) * h;
  std::vector<uint8_t> raw;
  if (!inflate_zlib(packed.data(), packed.size(), total, raw) || raw.size() != total) return no(why, "the picture's data is broken");
  // Each row: a filter byte, then the row, undone from the row above and the pixel to the left (RFC 2083, 6).
  std::vector<uint8_t> above(row, 0);
  for (uint32_t y = 0; y < h; ++y) {
    uint8_t* r = raw.data() + (row + 1) * y + 1;
    const int filter = r[-1];
    if (filter > 4) return no(why, "the picture's data is broken");
    for (size_t i = 0; i < row; ++i) {
      const int a = i >= bpp ? r[i - bpp] : 0, b = above[i], c = i >= bpp ? above[i - bpp] : 0;
      int add = 0;
      if (filter == 1) add = a;
      else if (filter == 2) add = b;
      else if (filter == 3) add = (a + b) / 2;
      else if (filter == 4) { const int p = a + b - c, pa = std::abs(p - a), pb = std::abs(p - b), pc = std::abs(p - c); add = pa <= pb && pa <= pc ? a : pb <= pc ? b : c; }
      r[i] = (uint8_t)(r[i] + add);
    }
    std::memcpy(above.data(), r, row);
  }
  out.width = (int)w; out.height = (int)h;
  out.rgba.resize((size_t)w * h * 4);
  const int step = depth == 16 ? 2 : 1;   // the high byte of a 16-bit sample
  for (uint32_t y = 0; y < h; ++y) {
    const uint8_t* r = raw.data() + (row + 1) * y + 1;
    uint8_t* o = out.rgba.data() + (size_t)y * w * 4;
    for (uint32_t x = 0; x < w; ++x, o += 4) {
      if (type == 3 || (type == 0 && depth < 8)) {
        const int v = depth == 8 ? r[x] : (r[(x * (uint32_t)depth) >> 3] >> (8 - depth - (int)((x * (uint32_t)depth) & 7))) & ((1 << depth) - 1);
        if (type == 3) {
          if ((size_t)v * 3 + 2 >= palette.size() + 0 && (size_t)v * 3 + 3 > palette.size()) return no(why, "the picture names a color its palette hasn't got");
          o[0] = palette[(size_t)v * 3]; o[1] = palette[(size_t)v * 3 + 1]; o[2] = palette[(size_t)v * 3 + 2];
          o[3] = (size_t)v < clear.size() ? clear[(size_t)v] : 255;
        } else { o[0] = o[1] = o[2] = (uint8_t)(v * 255 / ((1 << depth) - 1)); o[3] = 255; }
        continue;
      }
      const uint8_t* p = r + (size_t)x * channels * step;
      if (type == 0) { o[0] = o[1] = o[2] = p[0]; o[3] = 255; }
      else if (type == 2) { o[0] = p[0]; o[1] = p[step]; o[2] = p[2 * step]; o[3] = 255; }
      else if (type == 4) { o[0] = o[1] = o[2] = p[0]; o[3] = p[step]; }
      else { o[0] = p[0]; o[1] = p[step]; o[2] = p[2 * step]; o[3] = p[3 * step]; }
    }
  }
  return true;
}

}  // namespace cosmetics
