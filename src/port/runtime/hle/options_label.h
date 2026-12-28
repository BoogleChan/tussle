// Plate labels for the port's rows in Melee's menus ("Port Settings" in Options, "Replay" in Data),
// put together from the letters of the
// game's own plate labels (MnMaAll's MenMainCursor_Top: one 176x30 IA4 picture per entry, white
// letters with a black outline). Each letter is cut from a label of the user's disc (the few no label
// has are drawn to match: options_label_glyphs.h) and laid out again, then the line is narrowed to fit the plate the way the game's long
// labels are ("Screen Display").
//
// Header-only and free of the host, so tests/options_label_test.cpp can run it on MnMaAll.usd.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "options_label_glyphs.h"

namespace options_label {

constexpr int kWidth = 176, kHeight = 30;   // every plate label (and the IA4 picture written back)

struct Picture {
  int w = 0, h = 0;
  std::vector<uint8_t> i, a;   // intensity and alpha, 0-255, row by row
  bool empty() const { return w == 0 || h == 0; }
};

// GX IA4: 8x4 texel tiles, one byte a texel, alpha in the high nibble.
inline Picture decode_ia4(const uint8_t* p, int w, int h) {
  Picture out;
  out.w = w; out.h = h;
  out.i.assign((size_t)w * h, 0); out.a.assign((size_t)w * h, 0);
  for (int ty = 0; ty < h; ty += 4)
    for (int tx = 0; tx < w; tx += 8)
      for (int y = 0; y < 4; ++y)
        for (int x = 0; x < 8; ++x, ++p) {
          if (ty + y >= h || tx + x >= w) continue;
          const size_t k = (size_t)(ty + y) * w + (tx + x);
          out.a[k] = (uint8_t)((*p >> 4) * 17);
          out.i[k] = (uint8_t)((*p & 15) * 17);
        }
  return out;
}

inline std::vector<uint8_t> encode_ia4(const Picture& pic) {
  std::vector<uint8_t> out;
  out.reserve((size_t)((pic.w + 7) / 8 * 8) * ((pic.h + 3) / 4 * 4));
  for (int ty = 0; ty < pic.h; ty += 4)
    for (int tx = 0; tx < pic.w; tx += 8)
      for (int y = 0; y < 4; ++y)
        for (int x = 0; x < 8; ++x) {
          uint8_t b = 0;
          if (ty + y < pic.h && tx + x < pic.w) {
            const size_t k = (size_t)(ty + y) * pic.w + (tx + x);
            b = (uint8_t)(((pic.a[k] + 8) / 17) << 4 | ((pic.i[k] + 8) / 17));
          }
          out.push_back(b);
        }
  return out;
}

// The letters' white fills, left to right: runs of columns with a bright, opaque texel. The outlines
// of neighbouring letters touch, their fills never do.
inline std::vector<std::pair<int, int>> fill_runs(const Picture& p) {
  std::vector<std::pair<int, int>> runs;
  auto lit = [&](int x) {
    for (int y = 0; y < p.h; ++y) {
      const size_t k = (size_t)y * p.w + x;
      if (p.i[k] >= 136 && p.a[k] >= 136) return true;
    }
    return false;
  };
  for (int x = 0; x < p.w;) {
    if (!lit(x)) { ++x; continue; }
    const int s = x;
    while (x < p.w && lit(x)) ++x;
    runs.push_back({s, x});
  }
  return runs;
}

// One letter of a label, alone: the white of fill run [s, e) with its soft edge, and the black outline made
// again around it (the labels' own outlines run into the neighbours'): solid to a little over 2 texels from
// the white, gone at 3, as the game's are. kCutEdge columns of room on each side.
constexpr int kCutEdge = 4;
inline Picture cut_letter(const Picture& p, int s, int e) {
  Picture out;
  out.w = e - s + 2 * kCutEdge; out.h = p.h;
  out.i.assign((size_t)out.w * out.h, 0); out.a.assign((size_t)out.w * out.h, 0);
  auto lit = [&](int x, int y) {
    if (x < s || x >= e || y < 0 || y >= p.h) return false;
    const size_t k = (size_t)y * p.w + x;
    return p.i[k] >= 136 && p.a[k] >= 136;
  };
  for (int y = 0; y < p.h; ++y)
    for (int x = std::max(0, s - 1); x < std::min(p.w, e + 1); ++x) {
      bool ours = false;   // the letter's white, or a soft texel touching it
      for (int dy = -1; dy <= 1 && !ours; ++dy)
        for (int dx = -1; dx <= 1 && !ours; ++dx) ours = lit(x + dx, y + dy);
      if (ours) out.i[(size_t)y * out.w + x - s + kCutEdge] = (uint8_t)(p.i[(size_t)y * p.w + x] * p.a[(size_t)y * p.w + x] / 255);
    }
  for (int y = 0; y < out.h; ++y)
    for (int x = 0; x < out.w; ++x) {
      float best = 0;
      for (int dy = -3; dy <= 3; ++dy)
        for (int dx = -3; dx <= 3; ++dx) {
          if (y + dy < 0 || y + dy >= out.h || x + dx < 0 || x + dx >= out.w) continue;
          const int i = out.i[(size_t)(y + dy) * out.w + x + dx];
          if (i) best = std::max(best, (3.0f - (std::sqrt((float)(dx * dx + dy * dy)) + 1.0f - i / 255.0f)) / 0.76f);
        }
      out.a[(size_t)y * out.w + x] = (uint8_t)(std::min(1.0f, best) * 255.0f + 0.5f);
    }
  return out;
}

// Where each letter comes from in NTSC 1.02's MenMainCursor_Top texture animation (image index,
// then which fill run of that label), with how many runs the label must have, so another disc
// whose pictures differ is noticed instead of cut wrongly. `base`: the row that label's letters stand
// on (labels with a tail in them sit a row higher). Only labels the game did not squeeze are used; the
// letters no such label has (B F H J K Q U W X Y Z, f j k q w x z, digits but 1, marks) are drawn to
// match (options_label_glyphs.h, tools/plate_label_glyphs.py).
struct Source { char letter; int image; int runs; int run; int base; };
inline const std::vector<Source>& sources() {
  static const std::vector<Source> s = {
      {'A', 26, 8, 0, 24},   // "Archives"
      {'C', 18, 10, 0, 24},  // "Collection"
      {'D', 4, 4, 0, 24},    // "Data"
      {'E', 24, 9, 0, 24},   // "Erase Data"
      {'G', 15, 7, 0, 23},   // "Gallery"
      {'I', 10, 5, 2, 24},   // "Melee": the same upright as its l
      {'L', 16, 7, 0, 23},   // "Lottery"
      {'M', 10, 5, 0, 24},   // "Melee"
      {'N', 14, 9, 0, 23},   // "Name Entry"
      {'O', 3, 7, 0, 23},    // "Options"
      {'P', 0, 6, 2, 24},    // "1-P Mode"
      {'R', 19, 6, 0, 24},   // "Rumble"
      {'S', 20, 5, 0, 24},   // "Sound"
      {'T', 9, 8, 0, 23},    // "Training"
      {'V', 1, 7, 0, 24},    // "VS. Mode"
      {'a', 9, 8, 2, 23},    // "Training"
      {'b', 19, 6, 3, 24},   // "Rumble"
      {'c', 18, 10, 5, 24},  // "Collection"
      {'d', 31, 9, 1, 24},   // "Adventure"
      {'e', 2, 8, 6, 23},    // "Trophies"
      {'g', 9, 8, 7, 23},    // "Training"
      {'h', 2, 8, 4, 23},    // "Trophies"
      {'i', 3, 7, 3, 23},    // "Options"
      {'l', 19, 6, 4, 24},   // "Rumble"
      {'m', 19, 6, 2, 24},   // "Rumble"
      {'n', 3, 7, 5, 23},    // "Options"
      {'o', 3, 7, 4, 23},    // "Options"
      {'p', 3, 7, 1, 23},    // "Options"
      {'r', 2, 8, 1, 23},    // "Trophies"
      {'s', 3, 7, 6, 23},    // "Options"
      {'t', 3, 7, 2, 23},    // "Options"
      {'u', 20, 5, 2, 24},   // "Sound"
      {'v', 31, 9, 2, 24},   // "Adventure"
      {'y', 15, 7, 6, 23},   // "Gallery"
      {'1', 0, 6, 0, 24},    // "1-P Mode"
      {'.', 1, 7, 2, 24},    // "VS. Mode"
      {'-', 32, 8, 3, 24},   // "All-Star"
  };
  return s;
}

// `label(n)`: image n of the plate labels, decoded (empty when it cannot be read). False, with the
// reason, when a letter is missing.
inline bool compose(const std::string& text, const std::function<Picture(int)>& label, Picture& out, std::string* why) {
  constexpr int kGap = 2, kSpace = 9, kEdge = 4, kMaxWidth = 170, kWide = 768;
  std::vector<Picture> cache(64);
  std::vector<std::vector<std::pair<int, int>>> runs(64);
  Picture wide;
  wide.w = kWide; wide.h = kHeight;
  wide.i.assign((size_t)kWide * kHeight, 0); wide.a.assign((size_t)kWide * kHeight, 0);
  // The line stands a row higher when a letter has a tail, as the game's do ("Options", "Sound").
  const int line = text.find_first_of("gjpqy,()/") != std::string::npos ? 23 : 24;
  int pen = kEdge;
  bool first = true, last_upright = false;
  auto put = [&](int dx, int y, uint8_t i, uint8_t a) {
    if (dx < 0 || dx >= kWide || y < 0 || y >= kHeight || !a) return;
    const size_t to = (size_t)y * kWide + dx;
    if (wide.i[to] >= 136 && i < wide.i[to]) return;   // a letter's fill wins over the next one's outline
    if (wide.a[to] > a && i <= wide.i[to]) return;
    wide.i[to] = i; wide.a[to] = a;
  };
  // Whether a letter's side is an upright (lit for most of its height in the outermost column or the next).
  auto upright = [](const Picture& p, int s, int e, bool right) {
    int most = 0, tall = 0;
    for (int y = 0; y < p.h; ++y) {
      bool any = false;
      for (int x = s; x < e && !any; ++x) any = p.i[(size_t)y * p.w + x] >= 136 && p.a[(size_t)y * p.w + x] >= 136;
      tall += any;
    }
    const int x = right ? e - 1 : s;
    for (int y = 0; y < p.h; ++y) most += p.i[(size_t)y * p.w + x] >= 136 && p.a[(size_t)y * p.w + x] >= 136;
    return tall > 0 && most * 5 >= tall * 3;
  };
  // The game's spacing: 3 between two uprights, 2 between an upright and a curve, 1 between two curves.
  auto space_before = [&](bool left_upright) {
    if (!first) pen += kGap - 1 + (last_upright ? 1 : 0) + (left_upright ? 1 : 0);
    first = false;
  };
  for (char ch : text) {
    if (ch == ' ') { pen += kSpace; continue; }
    const Source* src = nullptr;
    for (const Source& s : sources()) if (s.letter == ch) src = &s;
    if (!src) {
      const Drawn* drawn = nullptr;
      for (const Drawn& d : kDrawn) if (d.letter == ch) drawn = &d;
      if (!drawn) { if (why) *why = std::string("no source for '") + ch + "'"; return false; }
      Picture p;
      p.w = drawn->w; p.h = kHeight;
      p.i.resize((size_t)p.w * p.h); p.a.resize((size_t)p.w * p.h);
      for (size_t k = 0; k < p.i.size(); ++k) {
        p.a[k] = (uint8_t)((kDrawnPixels[drawn->at + k] >> 4) * 17);
        p.i[k] = (uint8_t)((kDrawnPixels[drawn->at + k] & 15) * 17);
      }
      const int s = drawn->first, e = s + drawn->fill;
      space_before(upright(p, s, e, false));
      last_upright = upright(p, s, e, true);
      if (pen + drawn->fill + 2 * kEdge >= kWide) { if (why) *why = "too long"; return false; }
      for (int y = 0; y < kHeight; ++y)
        for (int x = 0; x < p.w; ++x) put(pen + x - s, y + line - kDrawnBase, p.i[(size_t)y * p.w + x], p.a[(size_t)y * p.w + x]);
      pen += drawn->fill;
      continue;
    }
    Picture& p = cache[(size_t)src->image];
    if (p.empty()) {
      p = label(src->image);
      if (p.w != kWidth || p.h != kHeight) { if (why) *why = "label " + std::to_string(src->image) + " is not 176x30"; return false; }
      runs[(size_t)src->image] = fill_runs(p);
    }
    const auto& r = runs[(size_t)src->image];
    if ((int)r.size() != src->runs) {
      if (why) *why = "label " + std::to_string(src->image) + " has " + std::to_string(r.size()) + " letters, not " + std::to_string(src->runs);
      return false;
    }
    const int s = r[(size_t)src->run].first, e = r[(size_t)src->run].second;
    space_before(upright(p, s, e, false));
    last_upright = upright(p, s, e, true);
    if (pen + (e - s) + 2 * kEdge >= kWide) { if (why) *why = "too long"; return false; }
    const Picture one = cut_letter(p, s, e);
    for (int y = 0; y < kHeight; ++y)
      for (int x = 0; x < one.w; ++x)
        put(pen + x - kCutEdge, y + line - src->base, one.i[(size_t)y * one.w + x], one.a[(size_t)y * one.w + x]);
    pen += e - s;
  }
  const int used = pen + kEdge;
  // Narrowed to fit, as a box filter over the wide line, and centred.
  const float scale = std::min(1.0f, (float)kMaxWidth / (float)used);
  const int outw = (int)(used * scale + 0.5f), x0 = (kWidth - outw) / 2;
  out = Picture{};
  out.w = kWidth; out.h = kHeight;
  out.i.assign((size_t)kWidth * kHeight, 0); out.a.assign((size_t)kWidth * kHeight, 0);
  for (int y = 0; y < kHeight; ++y)
    for (int ox = 0; ox < outw; ++ox) {
      const float a0 = ox / scale, a1 = (ox + 1) / scale;
      float si = 0, sa = 0, n = 0;
      for (int xs = (int)a0; xs < a1 && xs < kWide; ++xs) {
        const float w = std::min(a1, (float)xs + 1) - std::max(a0, (float)xs);
        const size_t k = (size_t)y * kWide + xs;
        si += wide.i[k] * wide.a[k] * w; sa += wide.a[k] * w; n += w;
      }
      const size_t k = (size_t)y * kWidth + x0 + ox;
      out.i[k] = (uint8_t)(sa > 0 ? std::min(255.0f, si / sa + 0.5f) : 0);
      out.a[k] = (uint8_t)(n > 0 ? std::min(255.0f, sa / n + 0.5f) : 0);
    }
  return true;
}

// The description line in the game's SIS text: `header` and `tail` are taken from one of the game's
// own Options descriptions (its colour, size and line end); the characters are its menu font's
// codes (0-9, A-Z, a-z in order from 0x00; space is an opcode of its own; ',' 0xE6, '.' 0xE7,
// '?' 0xEB, '!' 0xEC, ''' 0xF3, '-' 0xFC, as the game's own lines use them; it has no ':').
inline bool encode_sis(const std::string& text, const std::vector<uint8_t>& header, const std::vector<uint8_t>& tail,
                       std::vector<uint8_t>& out) {
  out = header;
  for (char ch : text) {
    int code = -1;
    if (ch >= '0' && ch <= '9') code = ch - '0';
    else if (ch >= 'A' && ch <= 'Z') code = 0x0A + (ch - 'A');
    else if (ch >= 'a' && ch <= 'z') code = 0x24 + (ch - 'a');
    else if (ch == ',') code = 0xE6;
    else if (ch == '.') code = 0xE7;
    else if (ch == '?') code = 0xEB;
    else if (ch == '!') code = 0xEC;
    else if (ch == '\'') code = 0xF3;
    else if (ch == '-') code = 0xFC;
    if (ch == ' ') { out.push_back(0x1A); continue; }
    if (code < 0) return false;
    out.push_back(0x20);
    out.push_back((uint8_t)code);
  }
  out.insert(out.end(), tail.begin(), tail.end());
  return true;
}

// Splits one of the game's one-line descriptions into what comes before its first character and
// what follows its last one (through the 0x00 that ends it). False when it does not look like one.
inline bool split_sis(const uint8_t* s, size_t max, std::vector<uint8_t>& header, std::vector<uint8_t>& tail) {
  size_t first = 0;
  while (first < max && s[first] != 0x20) ++first;
  if (first == 0 || first >= max || s[first - 1] != 0x18) return false;
  size_t k = first;
  while (k + 1 < max && (s[k] == 0x20 || s[k] == 0x1A)) k += s[k] == 0x20 ? 2 : 1;
  size_t end = k;
  while (end < max && s[end] != 0x00) ++end;
  if (end >= max || end - k > 8) return false;
  header.assign(s, s + first);
  tail.assign(s + k, s + end + 1);
  return true;
}

}  // namespace options_label
