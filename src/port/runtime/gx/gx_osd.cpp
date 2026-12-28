// The ping display (gx_osd.h): the pixel font (240p) first, then Melee's own. Register layouts as gx_core decodes them; the 2D setup is the launcher's Canvas's
// (app/launcher/canvas.cpp set_2d_state), cut to untextured squares.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "gx_osd.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>

#include "host.h"
#include "osd_misaki.h"   // kMisaki: Japanese and other glyphs, from the Misaki font (tools/bdf_glyphs.py)

namespace gx::osd {
namespace {

// ---- the font: 5x7 (small letters' tails one row lower), every printable ASCII character; anything else '?'.
// Rows 0-6 down to the baseline, row 7 below it (the tails of g j p q y); a glyph given 7 rows has none below.
struct Glyph { char c; const char* rows[8]; };
const Glyph kGlyphs[] = {
  {' ', {".....", ".....", ".....", ".....", ".....", ".....", "....."}},
  {'0', {".###.", "#...#", "#..##", "#.#.#", "##..#", "#...#", ".###."}},
  {'1', {"..#..", ".##..", "..#..", "..#..", "..#..", "..#..", ".###."}},
  {'2', {".###.", "#...#", "....#", "...#.", "..#..", ".#...", "#####"}},
  {'3', {"####.", "....#", "....#", ".###.", "....#", "....#", "####."}},
  {'4', {"...#.", "..##.", ".#.#.", "#..#.", "#####", "...#.", "...#."}},
  {'5', {"#####", "#....", "####.", "....#", "....#", "#...#", ".###."}},
  {'6', {"..##.", ".#...", "#....", "####.", "#...#", "#...#", ".###."}},
  {'7', {"#####", "....#", "...#.", "..#..", ".#...", ".#...", ".#..."}},
  {'8', {".###.", "#...#", "#...#", ".###.", "#...#", "#...#", ".###."}},
  {'9', {".###.", "#...#", "#...#", ".####", "....#", "...#.", ".##.."}},
  {'A', {".###.", "#...#", "#...#", "#####", "#...#", "#...#", "#...#"}},
  {'B', {"####.", "#...#", "#...#", "####.", "#...#", "#...#", "####."}},
  {'C', {".###.", "#...#", "#....", "#....", "#....", "#...#", ".###."}},
  {'D', {"####.", "#...#", "#...#", "#...#", "#...#", "#...#", "####."}},
  {'E', {"#####", "#....", "#....", "####.", "#....", "#....", "#####"}},
  {'F', {"#####", "#....", "#....", "####.", "#....", "#....", "#...."}},
  {'G', {".###.", "#...#", "#....", "#.###", "#...#", "#...#", ".####"}},
  {'H', {"#...#", "#...#", "#...#", "#####", "#...#", "#...#", "#...#"}},
  {'I', {".###.", "..#..", "..#..", "..#..", "..#..", "..#..", ".###."}},
  {'J', {"..###", "...#.", "...#.", "...#.", "...#.", "#..#.", ".##.."}},
  {'K', {"#...#", "#..#.", "#.#..", "##...", "#.#..", "#..#.", "#...#"}},
  {'L', {"#....", "#....", "#....", "#....", "#....", "#....", "#####"}},
  {'M', {"#...#", "##.##", "#.#.#", "#.#.#", "#...#", "#...#", "#...#"}},
  {'N', {"#...#", "#...#", "##..#", "#.#.#", "#..##", "#...#", "#...#"}},
  {'O', {".###.", "#...#", "#...#", "#...#", "#...#", "#...#", ".###."}},
  {'P', {"####.", "#...#", "#...#", "####.", "#....", "#....", "#...."}},
  {'Q', {".###.", "#...#", "#...#", "#...#", "#.#.#", "#..#.", ".##.#"}},
  {'R', {"####.", "#...#", "#...#", "####.", "#.#..", "#..#.", "#...#"}},
  {'S', {".####", "#....", "#....", ".###.", "....#", "....#", "####."}},
  {'T', {"#####", "..#..", "..#..", "..#..", "..#..", "..#..", "..#.."}},
  {'U', {"#...#", "#...#", "#...#", "#...#", "#...#", "#...#", ".###."}},
  {'V', {"#...#", "#...#", "#...#", "#...#", "#...#", ".#.#.", "..#.."}},
  {'W', {"#...#", "#...#", "#...#", "#.#.#", "#.#.#", "#.#.#", ".#.#."}},
  {'X', {"#...#", "#...#", ".#.#.", "..#..", ".#.#.", "#...#", "#...#"}},
  {'Y', {"#...#", "#...#", ".#.#.", "..#..", "..#..", "..#..", "..#.."}},
  {'Z', {"#####", "....#", "...#.", "..#..", ".#...", "#....", "#####"}},
  {'.', {".....", ".....", ".....", ".....", ".....", ".##..", ".##.."}},
  {',', {".....", ".....", ".....", ".....", ".##..", "..#..", ".#..."}},
  {'-', {".....", ".....", ".....", "#####", ".....", ".....", "....."}},
  {'_', {".....", ".....", ".....", ".....", ".....", ".....", "#####"}},
  {'!', {"..#..", "..#..", "..#..", "..#..", "..#..", ".....", "..#.."}},
  {'?', {".###.", "#...#", "....#", "...#.", "..#..", ".....", "..#.."}},
  {'#', {".#.#.", ".#.#.", "#####", ".#.#.", "#####", ".#.#.", ".#.#."}},
  {'\'', {"..#..", "..#..", ".#...", ".....", ".....", ".....", "....."}},
  {'/', {"....#", "....#", "...#.", "..#..", ".#...", "#....", "#...."}},
  {'&', {".##..", "#..#.", "#.#..", ".#...", "#.#.#", "#..#.", ".##.#"}},
  {'+', {".....", "..#..", "..#..", "#####", "..#..", "..#..", "....."}},
  {':', {".....", ".##..", ".##..", ".....", ".##..", ".##..", "....."}},
  {'(', {"...#.", "..#..", ".#...", ".#...", ".#...", "..#..", "...#."}},
  {')', {".#...", "..#..", "...#.", "...#.", "...#.", "..#..", ".#..."}},
  {'*', {".....", "..#..", "#.#.#", ".###.", "#.#.#", "..#..", "....."}},
  // Small letters: the body on rows 2-6, the tails of g j p q y on row 7.
  {'a', {".....", ".....", ".###.", "....#", ".####", "#...#", ".####", "....."}},
  {'b', {"#....", "#....", "#.##.", "##..#", "#...#", "#...#", "####.", "....."}},
  {'c', {".....", ".....", ".###.", "#....", "#....", "#...#", ".###.", "....."}},
  {'d', {"....#", "....#", ".##.#", "#..##", "#...#", "#...#", ".####", "....."}},
  {'e', {".....", ".....", ".###.", "#...#", "#####", "#....", ".###.", "....."}},
  {'f', {"..##.", ".#..#", ".#...", "###..", ".#...", ".#...", ".#...", "....."}},
  {'g', {".....", ".....", ".####", "#...#", "#...#", ".####", "....#", ".###."}},
  {'h', {"#....", "#....", "#.##.", "##..#", "#...#", "#...#", "#...#", "....."}},
  {'i', {"..#..", ".....", ".##..", "..#..", "..#..", "..#..", ".###.", "....."}},
  {'j', {"...#.", ".....", "..##.", "...#.", "...#.", "...#.", "#..#.", ".##.."}},
  {'k', {"#....", "#....", "#..#.", "#.#..", "##...", "#.#..", "#..#.", "....."}},
  {'l', {".##..", "..#..", "..#..", "..#..", "..#..", "..#..", ".###.", "....."}},
  {'m', {".....", ".....", "##.#.", "#.#.#", "#.#.#", "#.#.#", "#.#.#", "....."}},
  {'n', {".....", ".....", "#.##.", "##..#", "#...#", "#...#", "#...#", "....."}},
  {'o', {".....", ".....", ".###.", "#...#", "#...#", "#...#", ".###.", "....."}},
  {'p', {".....", ".....", "####.", "#...#", "#...#", "####.", "#....", "#...."}},
  {'q', {".....", ".....", ".####", "#...#", "#...#", ".####", "....#", "....#"}},
  {'r', {".....", ".....", "#.##.", "##..#", "#....", "#....", "#....", "....."}},
  {'s', {".....", ".....", ".###.", "#....", ".###.", "....#", "####.", "....."}},
  {'t', {".#...", ".#...", "###..", ".#...", ".#...", ".#..#", "..##.", "....."}},
  {'u', {".....", ".....", "#...#", "#...#", "#...#", "#..##", ".##.#", "....."}},
  {'v', {".....", ".....", "#...#", "#...#", "#...#", ".#.#.", "..#..", "....."}},
  {'w', {".....", ".....", "#...#", "#...#", "#.#.#", "#.#.#", ".#.#.", "....."}},
  {'x', {".....", ".....", "#...#", ".#.#.", "..#..", ".#.#.", "#...#", "....."}},
  {'y', {".....", ".....", "#...#", "#...#", "#...#", ".####", "....#", ".###."}},
  {'z', {".....", ".....", "#####", "...#.", "..#..", ".#...", "#####", "....."}},
  // The rest of ASCII's marks.
  {'"', {".#.#.", ".#.#.", ".#.#.", ".....", ".....", ".....", "....."}},
  {'$', {"..#..", ".####", "#.#..", ".###.", "..#.#", "####.", "..#.."}},
  {'%', {"##...", "##..#", "...#.", "..#..", ".#...", "#..##", "...##"}},
  {';', {".....", ".##..", ".##..", ".....", ".##..", "..#..", ".#..."}},
  {'<', {"...#.", "..#..", ".#...", "#....", ".#...", "..#..", "...#."}},
  {'=', {".....", ".....", "#####", ".....", "#####", ".....", "....."}},
  {'>', {".#...", "..#..", "...#.", "....#", "...#.", "..#..", ".#..."}},
  {'@', {".###.", "#...#", "#.###", "#.#.#", "#.###", "#....", ".###."}},
  {'[', {".###.", ".#...", ".#...", ".#...", ".#...", ".#...", ".###."}},
  {'\\', {"#....", "#....", ".#...", "..#..", "...#.", "....#", "....#"}},
  {']', {".###.", "...#.", "...#.", "...#.", "...#.", "...#.", ".###."}},
  {'^', {"..#..", ".#.#.", "#...#", ".....", ".....", ".....", "....."}},
  {'`', {".#...", "..#..", "...#.", ".....", ".....", ".....", "....."}},
  {'{', {"...#.", "..#..", "..#..", ".#...", "..#..", "..#..", "...#."}},
  {'|', {"..#..", "..#..", "..#..", "..#..", "..#..", "..#..", "..#.."}},
  {'}', {".#...", "..#..", "..#..", "...#.", "..#..", "..#..", ".#..."}},
  {'~', {".....", ".....", ".#...", "#.#.#", "...#.", ".....", "....."}},
};
const Glyph& glyph(char c) {
  for (const Glyph& g : kGlyphs) if (g.c == c) return g;
  for (const Glyph& g : kGlyphs) if (g.c == '?') return g;
  return kGlyphs[0];
}

// Kana, kanji and the rest past ASCII: Misaki's 8x8 glyphs (null: none).
const BdfGlyph8* misaki(uint32_t cp) {
  const BdfGlyph8* end = kMisaki + sizeof kMisaki / sizeof kMisaki[0];
  const BdfGlyph8* at = std::lower_bound(kMisaki, end, cp, [](const BdfGlyph8& g, uint32_t c) { return (g.code & 0x7FFFFFFFu) < c; });
  return at != end && (at->code & 0x7FFFFFFFu) == cp ? at : nullptr;
}
// How far a character moves the pen, in dots: our letters 6; Misaki's one dot more than the font's own 8 (4 for
// half-width katakana), since its glyphs fill their cells and the outline would close the font's one-dot gap.
int advance(uint32_t cp) {
  if (cp < 0x80) return 6;
  const BdfGlyph8* g = misaki(cp);
  return g && (g->code & 0x80000000u) ? 5 : 9;
}

// A name (UTF-8) as the font's characters: ASCII as it is; Latin-1's accented letters as their plain letter (é e,
// Ñ N, ß s); full-width ASCII (Japanese keyboards) as ASCII; kana, kanji and whatever else Misaki has as themselves;
// anything else '?'.
std::vector<uint32_t> font_text(const std::string& s) {
  static const char kLatin1[] = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsaaaaaaaceeeeiiiidnooooo/ouuuuyty";   // U+00C0..U+00FF
  std::vector<uint32_t> out;
  for (size_t i = 0; i < s.size();) {
    const uint8_t b = (uint8_t)s[i];
    uint32_t cp = b;
    int n = 1;
    if (b >= 0xF0) { cp = b & 0x07; n = 4; }
    else if (b >= 0xE0) { cp = b & 0x0F; n = 3; }
    else if (b >= 0xC0) { cp = b & 0x1F; n = 2; }
    else if (b >= 0x80) { out.push_back('?'); ++i; continue; }   // a stray continuation byte
    for (int k = 1; k < n; ++k) cp = i + k < s.size() ? (cp << 6) | ((uint8_t)s[i + k] & 0x3F) : '?';
    i += (size_t)n;
    uint32_t c = '?';
    if (cp >= 0x20 && cp < 0x7F) c = cp;
    else if (cp >= 0xC0 && cp <= 0xFF) c = (uint8_t)kLatin1[cp - 0xC0];
    else if (cp >= 0xFF01 && cp <= 0xFF5E) c = cp - 0xFEE0;
    else if (cp == 0x3000 || cp == 0xA0) c = ' ';
    else if (misaki(cp)) c = cp;
    out.push_back(c);
  }
  return out;
}

// ---- layout, in dots (each 2x2 of the 640x480 picture). The corner keeps clear of a CRT's usual overscan.
constexpr int kDot = 2;
constexpr int kLeft = 32, kTop = 24;             // picture pixels
constexpr int kAdvance = 6, kLineDots = 10;      // a letter and its gap; a line (with the row below it) and its gap
constexpr int kNameWidth = 96;                   // picture pixels: 8 of our letters; a longer name is narrowed to it, and
constexpr int kNameDots = 96;                    // cut at 16 letters (10 kanji), where a dot would be under a pixel wide
struct Rgba { uint8_t r, g, b, a; };
const Rgba kPort[4] = {{232, 64, 64, 255}, {80, 120, 255, 255}, {240, 200, 40, 255}, {64, 200, 88, 255}};
const Rgba kWhite = {255, 255, 255, 255}, kYellow = {255, 214, 64, 255}, kRed = {255, 72, 72, 255};
const Rgba kOutline = {0, 0, 0, 255};

// ---- the GX commands (as canvas.cpp writes them)
struct Writer {
  std::vector<uint8_t>& f;
  void u8(uint8_t v) { f.push_back(v); }
  void u16(uint16_t v) { u8((uint8_t)(v >> 8)); u8((uint8_t)v); }
  void u32(uint32_t v) { u8((uint8_t)(v >> 24)); u8((uint8_t)(v >> 16)); u8((uint8_t)(v >> 8)); u8((uint8_t)v); }
  void f32(float x) { uint32_t u; std::memcpy(&u, &x, 4); u32(u); }
  void bp(uint32_t reg, uint32_t value) { u8(0x61); u32((reg << 24) | (value & 0xFFFFFF)); }
  void cp(uint8_t reg, uint32_t value) { u8(0x08); u8(reg); u32(value); }
  void xf(uint16_t address, const uint32_t* v, int n) { u8(0x10); u16((uint16_t)(n - 1)); u16(address); for (int i = 0; i < n; ++i) u32(v[i]); }
  void xf1(uint16_t address, uint32_t v) { xf(address, &v, 1); }
  void xff(uint16_t address, const float* v, int n) {
    uint32_t w[16];
    std::memcpy(w, v, (size_t)n * 4);
    xf(address, w, n);
  }
};

void write_2d_state(Writer& w) {
  constexpr uint32_t kIdentityTexMtx = 60;
  // Vertex format 0: position xyz f32, colour 0 RGBA8, texture coordinate st f32 (unused), all direct.
  w.cp(0x50, (1u << 9) | (1u << 13));
  w.cp(0x60, 1u);
  w.cp(0x70, 1u | (4u << 1) | (1u << 13) | (5u << 14) | (1u << 21) | (4u << 22));
  w.cp(0x80, 0x80000000u);
  w.cp(0x90, 0);
  w.cp(0x30, kIdentityTexMtx << 6);
  w.cp(0x40, 0);
  w.xf1(0x1018, kIdentityTexMtx << 6);
  w.xf1(0x1019, 0);
  static const float identity[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
  w.xff(0x0000, identity, 12);
  w.xff(kIdentityTexMtx * 4, identity, 12);
  const float viewport[6] = {320.0f, -240.0f, 16777215.0f, 342.0f + 320.0f, 342.0f + 240.0f, 16777215.0f};
  w.xff(0x101A, viewport, 6);
  const float projection[6] = {2.0f / 640.0f, -1.0f, 2.0f / (0.0f - 480.0f), 1.0f, -1.0f, -1.0f};
  w.xff(0x1020, projection, 6);
  w.xf1(0x1026, 1);                                   // orthographic
  w.xf1(0x1009, 1);                                   // one colour channel
  w.xf1(0x100A, 0xFFFFFFFFu); w.xf1(0x100B, 0xFFFFFFFFu);
  w.xf1(0x100C, 0xFFFFFFFFu); w.xf1(0x100D, 0xFFFFFFFFu);
  w.xf1(0x100E, 1); w.xf1(0x100F, 0);                 // colour and alpha from the vertex, no lighting
  w.xf1(0x1010, 1); w.xf1(0x1011, 0);
  w.xf1(0x1012, 0);
  w.xf1(0x103F, 1);
  w.xf1(0x1040, 5u << 7);
  w.xf1(0x1050, 61);
  w.bp(0x00, 1u | (1u << 4));                         // 1 texgen, 1 colour channel, 1 TEV stage, no culling
  w.bp(0x20, 342u | (342u << 12));                    // scissor: the whole 640x480
  w.bp(0x21, (342u + 479u) | ((342u + 639u) << 12));
  w.bp(0x59, (342u >> 1) | ((342u >> 1) << 10));
  w.bp(0x40, 0);                                      // no depth test or update
  w.bp(0x41, 1u | (1u << 3) | (5u << 5) | (4u << 8)); // blended, colour written, alpha not
  w.bp(0x42, 0);
  w.bp(0xF3, (7u << 16) | (7u << 19));                // alpha test always passes
  w.bp(0xF1, 0);                                      // no fog
  w.bp(0x10, 0);
  w.bp(0x27, 0);
  for (uint32_t i = 0; i < 8; ++i) w.bp(0xF6 + i, (i & 1) ? (2u | (3u << 2)) : (0u | (1u << 2)));
  constexpr uint32_t kClamp = 1u << 19;
  w.bp(0xC0, 10u | (15u << 4) | (15u << 8) | (15u << 12) | kClamp);   // rasc
  w.bp(0xC1, (5u << 4) | (7u << 7) | (7u << 10) | (7u << 13) | kClamp); // rasa
  w.bp(0x28, 0);                                      // no texture on stage 0, colour channel 0
}

// The lines as a grid of picture pixels across and dots down (240p has 640 across but only whole lines down, so a
// name can be narrowed but not lowered): a colour index each (0 none, 1 outline, 2.. the colours list).
std::vector<uint8_t> build(const std::vector<PingLine>& lines) {
  std::vector<uint8_t> out;
  if (lines.empty()) return out;
  // Names narrowed to kNameWidth and cut at kNameDots (whole characters), the ping column after the widest.
  std::vector<std::vector<uint32_t>> names;
  std::vector<float> squeeze;   // each name's dot width
  int name_w = 0;
  for (const PingLine& l : lines) {
    std::vector<uint32_t> text = font_text(l.name), cut;
    int w = 0;
    for (uint32_t c : text) {
      if (w + advance(c) > kNameDots) break;
      w += advance(c);
      cut.push_back(c);
    }
    names.push_back(std::move(cut));
    squeeze.push_back(w * kDot > kNameWidth ? (float)kNameWidth / (float)w : (float)kDot);
    name_w = std::max(name_w, std::min(w * kDot, kNameWidth));
  }
  // "P2 Name       123MS": port, name, ping right-aligned in 3 digits.
  constexpr int kStep = kAdvance * kDot;
  const int ping_x = 3 * kStep + (name_w ? name_w + kStep : 0);
  const int W = ping_x + 5 * kStep + kDot, H = (int)lines.size() * kLineDots + 1;   // +1: the outline's far side
  constexpr int kEdge = kDot;   // the outline across
  const int stride = W + 2 * kEdge;
  std::vector<uint8_t> dots((size_t)stride * (H + 2), 0);
  std::vector<Rgba> colours = {kOutline, kOutline};
  auto colour_index = [&](Rgba c) {
    for (size_t i = 2; i < colours.size(); ++i)
      if (colours[i].r == c.r && colours[i].g == c.g && colours[i].b == c.b) return (uint8_t)i;
    colours.push_back(c);
    return (uint8_t)(colours.size() - 1);
  };
  auto at = [&](int x, int y) -> uint8_t& { return dots[(size_t)(y + 1) * stride + (x + kEdge)]; };
  // One character at x of line `row`, its dots `dw` wide (never under a pixel); returns its advance.
  auto put = [&](float from, int row, uint32_t ch, Rgba c, float dw = (float)kDot) {
    const int x0 = (int)std::lround(from);
    const auto dot = [&](int x, int y, uint8_t ci) {
      const int a = x0 + (int)std::lround((float)x * dw), b = std::max(a + 1, x0 + (int)std::lround((float)(x + 1) * dw));
      for (int px = a; px < b && px < W; ++px) at(px, y) = ci;
    };
    const uint8_t ci = colour_index(c);
    const int y0 = row * kLineDots;
    if (ch < 0x80) {
      const Glyph& g = glyph((char)ch);
      for (int y = 0; y < 8; ++y)
        for (int x = 0; x < 5 && g.rows[y]; ++x)
          if (g.rows[y][x] == '#') dot(x, y0 + y, ci);
      return kAdvance * dw;
    }
    const BdfGlyph8* g = misaki(ch);
    if (!g) return advance(ch) * dw;   // font_text keeps only characters Misaki has
    for (int y = 0; y < 8; ++y) {
      const uint8_t bits = (uint8_t)(g->rows >> (56 - 8 * y));
      for (int x = 0; x < 8; ++x)
        if (bits & (0x80 >> x)) dot(x, y0 + y, ci);
    }
    return advance(ch) * dw;
  };
  for (size_t r = 0; r < lines.size(); ++r) {
    const PingLine& l = lines[r];
    const Rgba pc = l.color >= 0 ? Rgba{(uint8_t)(l.color >> 16), (uint8_t)(l.color >> 8), (uint8_t)l.color, 255} : kPort[l.port & 3];
    float x = 0;
    x += put(x, (int)r, 'P', pc);
    x += put(x, (int)r, (uint32_t)('1' + (l.port & 3)), pc);
    x += kStep;
    for (uint32_t c : names[r]) x += put(x, (int)r, c, kWhite, squeeze[r]);
    x = (float)ping_x;
    const Rgba pingc = l.ping_ms >= 200 ? kRed : l.ping_ms >= 100 ? kYellow : kWhite;
    char num[8];
    if (l.ping_ms <= 0) std::strcpy(num, " --");
    else std::snprintf(num, sizeof num, "%3d", std::min(l.ping_ms, 999));
    for (int i = 0; i < 3; ++i) x += put(x, (int)r, (uint8_t)num[i], pingc);
    x += put(x, (int)r, 'M', pingc);
    put(x, (int)r, 'S', pingc);
  }
  // The outline: a solid shape under the letters, every dot touching a letter's dot (eight ways) or on one, so it
  // breaks into few rectangles; the letters are drawn on it.
  std::vector<uint8_t> under((size_t)stride * (H + 2), 0);
  for (int y = -1; y <= H; ++y)
    for (int x = -kEdge; x < W + kEdge; ++x)
      for (int dy = -1; dy <= 1; ++dy)
        for (int dx = -kEdge; dx <= kEdge; ++dx) {
          const int nx = x + dx, ny = y + dy;
          if (nx >= -kEdge && ny >= -1 && nx < W + kEdge && ny <= H && at(nx, ny) > 1) under[(size_t)(y + 1) * stride + (x + kEdge)] = 1;
        }
  // Rectangles: each row's runs of one colour, merged down the rows while a run below matches one above exactly.
  Writer w{out};
  write_2d_state(w);
  struct Quad { int x0, y0, x1, y1; uint8_t c; };
  std::vector<Quad> quads;
  for (int pass = 0; pass < 2; ++pass) {
    std::vector<size_t> open;   // quads ending on the row above
    for (int y = -1; y <= H; ++y) {
      std::vector<size_t> now;
      for (int x = -kEdge; x < W + kEdge;) {
        const uint8_t c = pass == 0 ? under[(size_t)(y + 1) * stride + (x + kEdge)] : (at(x, y) > 1 ? at(x, y) : 0);
        if (!c) { ++x; continue; }
        int e = x;
        while (e + 1 < W + kEdge && (pass == 0 ? under[(size_t)(y + 1) * stride + (e + 1 + kEdge)] : at(e + 1, y)) == c) ++e;
        size_t q = quads.size();
        for (size_t o : open)
          if (quads[o].x0 == x && quads[o].x1 == e + 1 && quads[o].c == c) { q = o; break; }
        if (q == quads.size()) quads.push_back({x, y, e + 1, y + 1, c});
        else quads[q].y1 = y + 1;
        now.push_back(q);
        x = e + 1;
      }
      open.swap(now);
    }
  }
  if (quads.empty()) return {};
  const size_t n = std::min<size_t>(quads.size() * 4, 0xFFFC);
  w.u8(0x80);   // GX_QUADS, vertex format 0
  w.u16((uint16_t)n);
  for (size_t i = 0; i < n / 4; ++i) {
    const Quad& q = quads[i];
    const float x0 = (float)(kLeft + q.x0), x1 = (float)(kLeft + q.x1);
    const float y0 = (float)(kTop + q.y0 * kDot), y1 = (float)(kTop + q.y1 * kDot);
    const float xs[4] = {x0, x1, x1, x0}, ys[4] = {y0, y0, y1, y1};
    const Rgba& c = colours[q.c];
    for (int k = 0; k < 4; ++k) {
      w.f32(xs[k]); w.f32(ys[k]); w.f32(-0.5f);
      w.u8(c.r); w.u8(c.g); w.u8(c.b); w.u8(c.a);
      w.f32(0); w.f32(0);
    }
  }
  return out;
}

// ---- Melee's text font: main.dol's 287 glyphs, 32x32 cells of 4-bit coverage, read from the player's disc at
// start (load_font). Characters it lacks (all but 23 kanji, \ and `) are drawn from the dot fonts above.
struct MeleeFont {
  bool ok = false;
  uint8_t codes[576], sjis[576], margins[576];   // which glyph each entry is; its Shift-JIS; blank columns left, right
  std::vector<uint8_t> pixels;                   // I4, 8x8 tiles, 512 bytes a glyph
} g_font;

uint16_t be16(const uint8_t* p) { return (uint16_t)(p[0] << 8 | p[1]); }

uint16_t sjis_of(uint32_t c) {
  if (c >= '0' && c <= '9') return (uint16_t)(0x824F + (c - '0'));
  if (c >= 'A' && c <= 'Z') return (uint16_t)(0x8260 + (c - 'A'));
  if (c >= 'a' && c <= 'z') return (uint16_t)(0x8281 + (c - 'a'));
  if (c >= 0x3041 && c <= 0x3093) return (uint16_t)(0x829F + (c - 0x3041));                        // hiragana
  if (c >= 0x30A1 && c <= 0x30F6) { const uint32_t k = 0x8340 + (c - 0x30A1); return (uint16_t)(k >= 0x837F ? k + 1 : k); }   // katakana
  static const struct { uint16_t c, sjis; } kOther[] = {
      {',', 0x8143}, {'.', 0x8144}, {':', 0x8146}, {';', 0x8147}, {'?', 0x8148}, {'!', 0x8149}, {'^', 0x814F}, {'_', 0x8151},
      {'/', 0x815E}, {'~', 0x8160}, {'|', 0x8162}, {'\'', 0x8166}, {'"', 0x8168}, {'(', 0x8169}, {')', 0x816A}, {'[', 0x816D},
      {']', 0x816E}, {'{', 0x816F}, {'}', 0x8170}, {'+', 0x817B}, {'-', 0x817C}, {'=', 0x8181}, {'<', 0x8183}, {'>', 0x8184},
      {'$', 0x8190}, {'%', 0x8193}, {'#', 0x8194}, {'&', 0x8195}, {'*', 0x8196}, {'@', 0x8197},
      {0x3001, 0x8141}, {0x3002, 0x8142}, {0x30FB, 0x8145}, {0x30FC, 0x815B},
      {0x6271, 0x88B5}, {0x62BC, 0x899F}, {0x8ECD, 0x8C52}, {0x6E90, 0x8CB9}, {0x500B, 0x8CC2}, {0x8FBC, 0x8D9E},
      {0x6307, 0x8E77}, {0x793A, 0x8EA6}, {0x53D6, 0x8EE6}, {0x66F8, 0x8F91}, {0x8A73, 0x8FDA}, {0x4EBA, 0x906C},
      {0x751F, 0x90B6}, {0x8AAC, 0x90E0}, {0x4F53, 0x91CC}, {0x56E3, 0x9263}, {0x96FB, 0x9364}, {0x8AAD, 0x93C7},
      {0x767A, 0x94AD}, {0x629C, 0x94B2}, {0x9589, 0x95C2}, {0x672C, 0x967B}, {0x660E, 0x96BE}};
  for (const auto& o : kOther) if (o.c == c) return o.sjis;
  return 0;
}

int melee_glyph(uint32_t c) {
  const uint16_t want = sjis_of(c);
  if (!want) return -1;
  for (int i = 0; i < 288; ++i) {
    if (be16(g_font.sjis + i * 2) != want) continue;
    const int g = be16(g_font.codes + i * 2) - 0x2000;
    return g >= 0 && g < 287 ? g : -1;
  }
  return -1;
}

// One character as a 32x32 cell of coverage, where its ink's cell starts from the pen, and how far it moves the pen
// (as HSD_SisLib lays text out: the margins off each side, one column kept).
struct Cell { uint8_t a[32][32]; float left, step; bool ink; };
Cell cell_of(uint32_t c) {
  Cell r{};
  if (c == ' ') { r.step = 16; return r; }
  if (const int g = melee_glyph(c); g >= 0) {
    const uint8_t* p = &g_font.pixels[(size_t)g * 512];
    for (int y = 0; y < 32; ++y)
      for (int x = 0; x < 32; ++x) {
        const uint8_t v = p[(y / 8 * 4 + x / 8) * 32 + (y % 8) * 4 + (x % 8) / 2];
        r.a[y][x] = (uint8_t)(((x & 1) ? v & 15 : v >> 4) * 17);
      }
    const int l = g_font.margins[g * 2], e = g_font.margins[g * 2 + 1];
    r.left = (float)(1 - l); r.step = (float)(34 - l - e); r.ink = true;
    return r;
  }
  // The dot fonts, each dot 3.5 of the cell's 32.
  uint64_t rows = 0;
  if (c < 0x80) {
    const Glyph& g = glyph((char)c);
    for (int y = 0; y < 8; ++y)
      for (int x = 0; x < 5 && g.rows[y]; ++x)
        if (g.rows[y][x] == '#') rows |= 1ull << (63 - 8 * y - x);
    r.step = 21;
  } else {
    const BdfGlyph8* g = misaki(c);
    if (!g) { r.step = 16; return r; }
    rows = g->rows;
    r.step = (g->code & 0x80000000u) ? 17.0f : 31.0f;
  }
  for (int y = 0; y < 28; ++y)
    for (int x = 0; x < 28; ++x)
      if (rows >> (63 - 8 * (y * 2 / 7) - x * 2 / 7) & 1) r.a[y + 2][x + 2] = 255;
  r.ink = true;
  return r;
}

float text_width(const std::vector<uint32_t>& text, float k) {
  float w = 0;
  for (uint32_t c : text) w += cell_of(c).step * k;
  return w;
}

// Coverage picture of one line, and each pixel's colour; then the picture GX and the renderers take.
struct LineArt {
  int w, h;
  std::vector<uint8_t> cover;
  std::vector<Rgba> colour;
  LineArt(int w_, int h_) : w(w_), h(h_), cover((size_t)w_ * h_, 0), colour((size_t)w_ * h_, kWhite) {}

  // Text with its cells' top at y, `size` pixels a cell down and `size` x `squeeze` across.
  void text(const std::vector<uint32_t>& s, float x, float y, float size, float squeeze, Rgba c) {
    const float ky = 32.0f / size, kx = ky / squeeze;   // cell units a pixel
    const int nx = std::clamp((int)std::ceil(kx), 1, 6), ny = std::clamp((int)std::ceil(ky), 1, 6);
    for (uint32_t ch : s) {
      const Cell g = cell_of(ch);
      const float x0 = x + g.left / kx;
      x += g.step / kx;
      if (!g.ink) continue;
      const int px0 = std::max(0, (int)std::floor(x0)), px1 = std::min(w - 1, (int)std::ceil(x0 + 32.0f / kx));
      const int py0 = std::max(0, (int)std::floor(y)), py1 = std::min(h - 1, (int)std::ceil(y + size));
      for (int py = py0; py <= py1; ++py)
        for (int px = px0; px <= px1; ++px) {
          float sum = 0;
          for (int sy = 0; sy < ny; ++sy)
            for (int sx = 0; sx < nx; ++sx) {
              const float u = ((float)px + ((float)sx + 0.5f) / (float)nx - x0) * kx - 0.5f;
              const float v = ((float)py + ((float)sy + 0.5f) / (float)ny - y) * ky - 0.5f;
              const int iu = (int)std::floor(u), iv = (int)std::floor(v);
              const float fu = u - (float)iu, fv = v - (float)iv;
              auto at = [&](int cx, int cy) { return cx < 0 || cy < 0 || cx > 31 || cy > 31 ? 0.0f : (float)g.a[cy][cx]; };
              sum += (at(iu, iv) * (1 - fu) + at(iu + 1, iv) * fu) * (1 - fv) + (at(iu, iv + 1) * (1 - fu) + at(iu + 1, iv + 1) * fu) * fv;
            }
          const uint8_t a = (uint8_t)std::lround(sum / (float)(nx * ny));
          uint8_t& d = cover[(size_t)py * w + px];
          if (a > d) { d = a; colour[(size_t)py * w + px] = c; }
        }
    }
  }

  // GX's RGBA8 (4x4 tiles: alpha and red, then green and blue). outline > 0: a black edge that many pixels wide and
  // nothing behind; 0: opaque on black, for the black bar.
  std::shared_ptr<const TextureSnapshot> finish(float outline) const {
    std::vector<uint8_t> alpha;
    if (outline > 0) {
      alpha = cover;
      const int n = (int)std::ceil(outline);
      for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
          const uint8_t a = cover[(size_t)y * w + x];
          if (!a) continue;
          for (int dy = -n; dy <= n; ++dy)
            for (int dx = -n; dx <= n; ++dx) {
              if ((float)(dx * dx + dy * dy) > outline * outline + 0.5f || x + dx < 0 || y + dy < 0 || x + dx >= w || y + dy >= h) continue;
              uint8_t& d = alpha[(size_t)(y + dy) * w + (x + dx)];
              d = std::max(d, a);
            }
        }
    }
    auto s = std::make_shared<TextureSnapshot>();
    s->image.assign((size_t)w * h * 4, 0);
    for (int y = 0; y < h; ++y)
      for (int x = 0; x < w; ++x) {
        const size_t i = (size_t)y * w + x;
        const int m = cover[i], a = outline > 0 ? alpha[i] : 255;
        const auto lit = [&](uint8_t v) { return (uint8_t)(a ? (v * m + a / 2) / a : 0); };
        uint8_t* tile = &s->image[((size_t)(y / 4) * (w / 4) + x / 4) * 64];
        const int at = ((y & 3) * 4 + (x & 3)) * 2;
        tile[at] = (uint8_t)a; tile[at + 1] = lit(colour[i].r);
        tile[32 + at] = lit(colour[i].g); tile[33 + at] = lit(colour[i].b);
      }
    s->hash = hash_bytes(s->image.data(), s->image.size());
    return s;
  }
};

int up4(float v) { return ((int)std::ceil(v) + 3) & ~3; }

Rgba port_colour(const PingLine& l) {
  return l.color >= 0 ? Rgba{(uint8_t)(l.color >> 16), (uint8_t)(l.color >> 8), (uint8_t)l.color, 255} : kPort[l.port & 3];
}
Rgba ping_colour(int ms) { return ms >= 200 ? kRed : ms >= 100 ? kYellow : kWhite; }
std::vector<uint32_t> port_text(const PingLine& l) { return {'P', (uint32_t)('1' + (l.port & 3))}; }
std::vector<uint32_t> ping_text(const PingLine& l) { return font_text(l.ping_ms <= 0 ? "--ms" : std::to_string(std::min(l.ping_ms, 999)) + "ms"); }

// ---- where the lines go (mockups/ping-display, agreed 2026-12-21)
// Over the game, in 640x480 picture pixels: "P2 Name  42ms", the ping column after the widest name.
constexpr float kCell = 13, kLineStep = 14, kTextTop = 22, kNameX = 54 - 32, kNameMax = 74, kPingRoom = 45;
constexpr int kMargin = 4;   // round a line's picture, for the outline
// In the black bar, two rows a player: port and ping, then the name. Sizes from the window's height and the bar's
// width; 0 when the bar is too narrow to read them in.
float bar_cell(int bar_w, int window_h) {
  const float unit = (float)window_h / 480.0f, h = std::min(kCell * unit, (float)bar_w * 0.17f);
  return h >= 9.0f * unit && h >= 10.0f ? h : 0.0f;
}

// The pictures. A player's port and name stay the same all match, so the ping is a picture of its own: a new ping
// draws a few digits and nothing else. Pictures made before are kept, and a call makes at most one new one (well
// under half a millisecond for a ping at 3x); until its turn comes, a place shows what it showed before.
struct Made { std::string key; std::shared_ptr<const TextureSnapshot> texels; uint64_t used; };
std::vector<Made> g_made;
uint64_t g_made_clock = 0;
constexpr size_t kMadeKept = 96;

struct Pictures {
  const std::vector<LinePicture>& before;
  std::vector<LinePicture> now;
  size_t places = 0;
  bool complete = true, made_one = false;

  // `key`: everything the picture depends on besides its place. draw(LineArt&) draws it.
  template <class Draw> void add(LinePicture p, const std::string& key, float outline, Draw&& draw) {
    const size_t place = places++;
    const std::string full = key + "/" + std::to_string(p.texture_w) + "x" + std::to_string(p.texture_h);
    p.place = (int)place;
    for (Made& m : g_made)
      if (m.key == full) { m.used = ++g_made_clock; p.texels = m.texels; break; }
    if (!p.texels && !made_one) {
      LineArt art(p.texture_w, p.texture_h);
      draw(art);
      p.texels = art.finish(outline);
      made_one = true;
      if (g_made.size() >= kMadeKept)
        g_made.erase(std::min_element(g_made.begin(), g_made.end(), [](const Made& a, const Made& b) { return a.used < b.used; }));
      g_made.push_back({full, p.texels, ++g_made_clock});
    }
    if (!p.texels) {
      complete = false;
      for (const LinePicture& b : before)
        if (b.place == p.place && b.texture_w == p.texture_w && b.texture_h == p.texture_h) p.texels = b.texels;
      if (!p.texels) return;
    }
    now.push_back(std::move(p));
  }
};

std::string colour_key(Rgba c) { return std::to_string(c.r << 16 | c.g << 8 | c.b); }

bool build_over_game(const std::vector<PingLine>& lines, int scale, std::vector<LinePicture>& pictures) {
  static const std::vector<uint32_t> kWidestPing = {'9', '9', '9', 'm', 's'};
  std::vector<std::vector<uint32_t>> names;
  float widest = 0;
  for (const PingLine& l : lines) {
    names.push_back(font_text(l.name));
    widest = std::max(widest, std::min(kNameMax, text_width(names.back(), kCell / 32)));
  }
  const float s = (float)scale, y = kMargin * s, edge = std::max(1.0f, kCell * s / 18);
  const float right = kNameX + widest + kPingRoom, ping_w = text_width(kWidestPing, kCell / 32);
  Pictures out{pictures, {}};
  for (size_t i = 0; i < lines.size(); ++i) {
    const PingLine& l = lines[i];
    LinePicture p;
    p.x = kLeft - kMargin; p.y = (int)(kTextTop + kLineStep * (float)i) - kMargin;
    p.w = up4(kNameX + widest + 2 * kMargin); p.h = up4(kCell + 2 * kMargin);
    p.texture_w = p.w * scale; p.texture_h = p.h * scale;
    const Rgba pc = port_colour(l), c = ping_colour(l.ping_ms);
    out.add(p, "over " + std::to_string(l.port) + " " + colour_key(pc) + " " + l.name, edge, [&](LineArt& art) {
      const float w = text_width(names[i], kCell / 32);
      art.text(port_text(l), kMargin * s, y, kCell * s, 1, pc);
      art.text(names[i], (kMargin + kNameX) * s, y, kCell * s, w > kNameMax ? kNameMax / w : 1.0f, kWhite);
    });
    p.w = up4(ping_w + 2 * kMargin);
    p.x = kLeft + (int)std::lround(right) + kMargin - p.w;
    p.texture_w = p.w * scale;
    out.add(p, "over ping " + std::to_string(l.ping_ms), edge, [&](LineArt& art) {
      const auto ping = ping_text(l);
      art.text(ping, (float)art.w - kMargin * s - text_width(ping, kCell * s / 32), y, kCell * s, 1, c);
    });
  }
  pictures = std::move(out.now);
  return out.complete;
}

bool build_bar(const std::vector<PingLine>& lines, int bar_w, int window_h, std::vector<LinePicture>& pictures) {
  static const std::vector<uint32_t> kWidestPing = {'9', '9', '9', 'm', 's'};
  const float cell = bar_cell(bar_w, window_h), pad = (float)bar_w * 0.09f;
  if (cell <= 0) { pictures.clear(); return true; }
  // Side by side and one under the other, never overlapping: they are opaque.
  const int w = bar_w & ~3, ping_w = std::min(w - 4, up4(pad + text_width(kWidestPing, cell / 32) + 1)), row = up4(cell * 1.04f);
  const std::string size = " " + std::to_string(bar_w) + " " + std::to_string(window_h) + " ";
  Pictures out{pictures, {}};
  for (size_t i = 0; i < lines.size(); ++i) {
    const PingLine& l = lines[i];
    const Rgba pc = port_colour(l), c = ping_colour(l.ping_ms);
    LinePicture p;
    p.y = (int)((float)window_h * 0.05f) + (int)i * std::max(2 * row, (int)std::lround(cell * 2.4f));
    p.w = p.texture_w = w - ping_w; p.h = p.texture_h = row;
    out.add(p, "bar port" + size + std::to_string(l.port) + " " + colour_key(pc), 0,
            [&](LineArt& art) { art.text(port_text(l), pad, 0, cell, 1, pc); });
    p.x = w - ping_w; p.w = p.texture_w = ping_w;
    out.add(p, "bar ping" + size + std::to_string(l.ping_ms), 0, [&](LineArt& art) {
      const auto ping = ping_text(l);
      art.text(ping, (float)art.w - pad - text_width(ping, cell / 32), 0, cell, 1, c);
    });
    p.x = 0; p.y += row; p.w = p.texture_w = w;
    out.add(p, "bar name" + size + l.name, 0, [&](LineArt& art) {
      const auto name = font_text(l.name);
      const float room = (float)w - 2 * pad, name_w = text_width(name, cell / 32);
      art.text(name, pad, 0, cell, name_w > room ? room / name_w : 1.0f, kWhite);
    });
  }
  pictures = std::move(out.now);
  return out.complete;
}

// The commands that draw the line pictures over the game: one textured square each. Their texture addresses name the
// pictures (line_texels), not memory.
constexpr uint32_t kTextureAddress = 0x1FFFFE00u;
void write_picture_state(Writer& w) {
  w.bp(0xC0, 15u | (10u << 4) | (8u << 8) | (15u << 12) | (1u << 19));       // texc * rasc
  w.bp(0xC1, (7u << 4) | (5u << 7) | (4u << 10) | (7u << 13) | (1u << 19));  // texa * rasa
  w.bp(0x28, 1u << 6);                                                      // texture 0, coordinate 0, colour channel 0
  w.bp(0x80, (1u << 4) | (4u << 5));                                        // clamped, linear, no mips
  w.bp(0x84, 0);
}
void write_picture(Writer& w, const LinePicture& p, uint32_t address) {
  w.bp(0x88, (uint32_t)(p.texture_w - 1) | ((uint32_t)(p.texture_h - 1) << 10) | (6u << 20));
  w.bp(0x94, address >> 5);
  w.bp(0x30, (uint32_t)(p.texture_w - 1));
  w.bp(0x31, (uint32_t)(p.texture_h - 1));
}
std::vector<uint8_t> commands_for(const std::vector<LinePicture>& pictures) {
  std::vector<uint8_t> out;
  if (pictures.empty()) return out;
  Writer w{out};
  write_2d_state(w);
  write_picture_state(w);
  for (size_t i = 0; i < pictures.size(); ++i) {
    const LinePicture& p = pictures[i];
    write_picture(w, p, kTextureAddress + (uint32_t)i * 32);
    w.u8(0x80);
    w.u16(4);
    for (int k = 0; k < 4; ++k) {
      const bool r = k == 1 || k == 2, b = k >= 2;
      w.f32((float)(p.x + (r ? p.w : 0))); w.f32((float)(p.y + (b ? p.h : 0))); w.f32(-0.5f);
      w.u32(0xFFFFFFFFu);
      w.f32(r ? 1.0f : 0.0f); w.f32(b ? 1.0f : 0.0f);
    }
  }
  return out;
}

// The window as last presented (set_window).
std::atomic<int> g_window_bar{0}, g_window_h{0}, g_scale{1};

// ---- the notice (show_notice; agreed in mockups/replay-timeline.html): the Spectate window's box without its tab
// (lobby_screen.cpp window_draw), as small as the delay text it lies over. In 640x480 picture pixels.
constexpr float kNoticeX0 = 536, kNoticeX1 = 616, kNoticeY0 = 440, kNoticeY1 = 460;
constexpr float kNoticeCell = 10.4f, kNoticeTop = 444.7f - kNoticeY0;
constexpr double kNoticeOpen = 10.0 / 60.0, kNoticeHold = 90.0 / 60.0;
constexpr uint32_t kNoticeAddress = kTextureAddress + 14 * 32;   // past the lines' pictures, before texture_of's
struct Notice {
  std::string words;
  double until = -1e9, last = 0;   // stays until; the last frame's time
  float open = 0;                  // 0 closed, 1 open
  int scale = 0;                   // of the picture of the words
  LinePicture picture;
} g_notice;

void quads(Writer& w, const std::vector<std::array<float, 4>>& boxes, Rgba c, float k) {
  constexpr float mx = (kNoticeX0 + kNoticeX1) * 0.5f, my = (kNoticeY0 + kNoticeY1) * 0.5f;
  w.u8(0x80);
  w.u16((uint16_t)(boxes.size() * 4));
  for (const auto& b : boxes)
    for (int i = 0; i < 4; ++i) {
      const bool r = i == 1 || i == 2, d = i >= 2;
      w.f32(mx + (b[r ? 2 : 0] - mx) * k); w.f32(my + (b[d ? 3 : 1] - my) * k); w.f32(-0.5f);
      w.u8(c.r); w.u8(c.g); w.u8(c.b); w.u8(c.a);
      w.f32(r ? 1.0f : 0.0f); w.f32(d ? 1.0f : 0.0f);
    }
}
// A frame `t` wide just inside these edges.
std::vector<std::array<float, 4>> edges(float x0, float y0, float x1, float y1, float t) {
  return {{x0, y0, x1, y0 + t}, {x0, y1 - t, x1, y1}, {x0, y0 + t, x0 + t, y1 - t}, {x1 - t, y0 + t, x1, y1 - t}};
}

// Adds the notice's commands to `out`; under the lock, once a frame.
void add_notice(std::vector<uint8_t>& out) {
  Notice& n = g_notice;
  if (n.words.empty()) return;
  const double now = host::now_seconds(), dt = std::clamp(now - n.last, 0.0, 0.1);
  n.last = now;
  n.open = std::clamp(n.open + (float)((now < n.until ? dt : -dt) / kNoticeOpen), 0.0f, 1.0f);
  if (n.open <= 0 && now >= n.until) { n.words.clear(); n.picture.texels.reset(); return; }
  const float k = n.open * n.open * (3 - 2 * n.open);
  if (k <= 0) return;
  const int scale = g_scale;
  if (!n.picture.texels || n.scale != scale) {
    n.scale = scale;
    n.picture.texture_w = (int)(kNoticeX1 - kNoticeX0) * scale;
    n.picture.texture_h = (int)(kNoticeY1 - kNoticeY0) * scale;
    LineArt art(n.picture.texture_w, n.picture.texture_h);
    const auto words = font_text(n.words);
    const float s = (float)scale, room = (float)art.w - 10 * s, wide = text_width(words, kNoticeCell * s / 32);
    const float squeeze = wide > room ? room / wide : 1.0f;
    art.text(words, ((float)art.w - wide * squeeze) * 0.5f, kNoticeTop * s, kNoticeCell * s, squeeze, kWhite);
    n.picture.texels = art.finish(0.01f);   // the letters alone, no edge round them
  }
  constexpr float bx0 = kNoticeX0 + 4, bx1 = kNoticeX1 - 4, by1 = kNoticeY1 - 3.4f, by0 = by1 - 13;
  Writer w{out};
  write_2d_state(w);
  quads(w, edges(kNoticeX0, kNoticeY0, kNoticeX1, kNoticeY1, 1.4f), {158, 158, 163, 191}, k);
  quads(w, edges(bx0 - 1, by0 - 1, bx1 + 1, by1 + 1, 1), {133, 133, 138, 191}, k);
  quads(w, {{bx0, by0, bx1, by1}}, {5, 5, 10, 217}, k);
  write_picture_state(w);
  write_picture(w, n.picture, kNoticeAddress);
  quads(w, {{kNoticeX0, kNoticeY0, kNoticeX1, kNoticeY1}}, kWhite, k);
}

// ---- the song's name (show_song; agreed in mockups/cosmetics-audio/, drawNow). In 640x480 picture pixels.
constexpr float kSongRight = 626, kSongY0 = 30, kSongY1 = 68, kSongSlide = 260;
constexpr float kSongLabel = 9, kSongCell = 18, kSongWidest = 300;
constexpr double kSongIn = 24.0 / 60.0, kSongOut = 230.0 / 60.0, kSongEnd = 254.0 / 60.0;
constexpr uint32_t kSongAddress = kTextureAddress - 32;   // before the lines' pictures
struct SongName {
  std::string name;
  double start = -1e9;
  float w = 0;      // the band's width
  int scale = 0;    // the window's, when the picture was made
  int made = 1;     // the picture's own: the window's, or less where that would pass a texture's 1024
  LinePicture picture;
} g_song;

// Squares with a colour at each side (left, right), moved `dx` to the right.
void band(Writer& w, float x0, float y0, float x1, float y1, Rgba left, Rgba right, float dx) {
  w.u8(0x80);
  w.u16(4);
  for (int i = 0; i < 4; ++i) {
    const bool r = i == 1 || i == 2, d = i >= 2;
    const Rgba c = r ? right : left;
    w.f32((r ? x1 : x0) + dx); w.f32(d ? y1 : y0); w.f32(-0.5f);
    w.u8(c.r); w.u8(c.g); w.u8(c.b); w.u8(c.a);
    w.f32(r ? 1.0f : 0.0f); w.f32(d ? 1.0f : 0.0f);
  }
}

// Adds the song name's commands to `out`; under the lock, once a frame.
void add_song(std::vector<uint8_t>& out) {
  SongName& n = g_song;
  if (n.name.empty()) return;
  const double t = host::now_seconds() - n.start;
  if (t < 0 || t >= kSongEnd) { n.name.clear(); n.picture.texels.reset(); return; }
  // How far out it is: 1 off the screen, 0 in place.
  const float k = t < kSongIn ? 1 - (float)std::sqrt(t / kSongIn) : t > kSongOut ? std::min(1.0f, (float)(((t - kSongOut) / (kSongEnd - kSongOut)) * ((t - kSongOut) / (kSongEnd - kSongOut)))) : 0.0f;
  const int scale = g_scale;
  if (!n.picture.texels || n.scale != scale) {
    const auto name = font_text(n.name), label = font_text("MUSIC");
    const float wide = text_width(name, kSongCell / 32), squeeze = wide > kSongWidest ? kSongWidest / wide : 1.0f;
    n.w = std::max(wide * squeeze, 60.0f) + 20 + 30;
    n.scale = scale;
    n.made = std::clamp((int)(1024 / (n.w + 4)), 1, scale);
    n.picture.texture_w = up4(n.w * (float)n.made);
    n.picture.texture_h = up4((kSongY1 - kSongY0) * (float)n.made);
    LineArt art(n.picture.texture_w, n.picture.texture_h);
    const float s = (float)n.made, right = (float)art.w - 8 * s;
    art.text(label, right - text_width(label, kSongLabel * s / 32), 3 * s, kSongLabel * s, 1.0f, {255, 214, 90, 255});
    art.text(name, right - wide * squeeze * s, 14 * s, kSongCell * s, squeeze, kWhite);
    n.picture.texels = art.finish(1.0f * s);
  }
  const float dx = k * kSongSlide, x1 = kSongRight, x0 = x1 - (float)n.picture.texture_w / (float)n.made;
  const uint8_t a = (uint8_t)std::lround(255 * (1 - 0.4f * k)), dark = (uint8_t)std::lround(199 * (1 - 0.4f * k));
  const float fade = x0 + (x1 - x0) * 0.25f;
  Writer w{out};
  write_2d_state(w);
  band(w, x0, kSongY0, fade, kSongY1, {8, 8, 24, 0}, {8, 8, 24, dark}, dx);
  band(w, fade, kSongY0, x1, kSongY1, {8, 8, 24, dark}, {8, 8, 24, dark}, dx);
  band(w, x1 - n.w + 26, 66, x1, 67.5f, {255, 214, 90, a}, {255, 214, 90, a}, dx);
  write_picture_state(w);
  write_picture(w, n.picture, kSongAddress);
  band(w, x0, kSongY0, x1, kSongY0 + (float)n.picture.texture_h / (float)n.made, {255, 255, 255, a}, {255, 255, 255, a}, dx);
}

std::mutex g_mutex;
std::vector<PingLine> g_lines;
uint64_t g_version = 1;                    // of g_lines
double g_updated = -1e9;
// What was made last, and from what.
std::vector<uint8_t> g_commands;
std::vector<LinePicture> g_over, g_bar;
uint64_t g_commands_version = 0, g_bar_version = 0;
int g_commands_scale = -1, g_bar_w = 0, g_bar_h = 0;
// The output (set_output).
std::atomic<bool> g_console{false}, g_low_lines{false};

bool same(const std::vector<PingLine>& a, const std::vector<PingLine>& b) {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); ++i)
    if (a[i].port != b[i].port || a[i].name != b[i].name || a[i].ping_ms != b[i].ping_ms || a[i].color != b[i].color) return false;
  return true;
}

bool shown() { return !g_lines.empty() && host::now_seconds() - g_updated <= 1.0; }   // under the lock

}  // namespace

void load_font() {
  std::lock_guard<std::mutex> lock(g_mutex);
  MeleeFont f;
  f.pixels.resize(287 * 512);
  if (!host::dol_data_read(0x8040C680u, f.codes, 576) || !host::dol_data_read(0x8040C8C0u, f.sjis, 576) ||
      !host::dol_data_read(0x8040CB00u, f.margins, 576) || !host::dol_data_read(0x8040CD40u, f.pixels.data(), (uint32_t)f.pixels.size())) return;
  g_font = std::move(f);
  // A disc whose main.dol is not the retail one can hold other data here: every letter and digit must have ink.
  for (const char* c = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789"; *c; ++c) {
    const int g = melee_glyph((uint8_t)*c);
    int ink = 0;
    for (int i = 0; g >= 0 && i < 512; ++i) ink += (g_font.pixels[(size_t)g * 512 + i] >> 4) > 4;
    if (ink < 8) { host::log("ping display: no text font in this disc's main.dol; using the pixel font"); return; }
  }
  g_font.ok = true;
  ++g_version;
}

void set_output(bool console, bool low_lines) { g_console = console; g_low_lines = low_lines; }

void set_window(int bar_w, int window_h, int scale) {
  g_window_bar = bar_w; g_window_h = window_h; g_scale = std::clamp(scale, 1, 4);
}

void set_ping_lines(const std::vector<PingLine>& lines) {
  const double now = host::now_seconds();
  std::lock_guard<std::mutex> lock(g_mutex);
  g_updated = now;
  if (same(lines, g_lines)) return;
  g_lines = lines;
  ++g_version;
}

bool in_bar() {
  std::lock_guard<std::mutex> lock(g_mutex);
  return shown() && g_font.ok && !g_console && bar_cell(g_window_bar, g_window_h) > 0;
}

std::vector<LinePicture> bar_lines(int bar_w, int window_h) {
  std::lock_guard<std::mutex> lock(g_mutex);
  if (!shown() || !g_font.ok || g_console) return {};
  if (g_bar_version != g_version || g_bar_w != bar_w || g_bar_h != window_h) {
    if (g_bar_w != bar_w || g_bar_h != window_h) g_bar.clear();   // places from another size
    g_bar_version = build_bar(g_lines, bar_w, window_h, g_bar) ? g_version : 0;   // 0: the rest next frame
    g_bar_w = bar_w; g_bar_h = window_h;
  }
  return g_bar;
}

void show_notice(const std::string& words) {
  const double now = host::now_seconds();
  std::lock_guard<std::mutex> lock(g_mutex);
  if (g_notice.words.empty()) g_notice.last = now;   // closed until now
  if (g_notice.words != words) g_notice.picture.texels.reset();
  g_notice.words = words;
  g_notice.until = now + kNoticeOpen + kNoticeHold;
}

void show_song(const std::string& name) {
  const double now = host::now_seconds();
  std::lock_guard<std::mutex> lock(g_mutex);
  g_song.name = name;
  g_song.start = now;
  g_song.picture.texels.reset();
}

static bool line_commands(std::vector<uint8_t>& out) {
  if (!shown()) return false;
  // The pixel font where there are fewer than 480 lines to draw in.
  const int window_h = g_window_h;
  const bool dots = !g_font.ok || g_low_lines || (!g_console && window_h > 0 && window_h < 480);
  const int scale = dots ? 0 : g_scale.load();
  if (g_commands_version != g_version || g_commands_scale != scale) {
    if (dots || scale != g_commands_scale) g_over.clear();
    const bool complete = dots || build_over_game(g_lines, scale, g_over);
    g_commands = dots ? build(g_lines) : commands_for(g_over);
    g_commands_version = complete ? g_version : 0;   // 0: the rest next frame
    g_commands_scale = scale;
  }
  if (g_commands.empty()) return false;
  out = g_commands;
  return true;
}

bool take_commands(std::vector<uint8_t>& out, bool lines) {
  std::lock_guard<std::mutex> lock(g_mutex);
  if (!lines || !line_commands(out)) out.clear();
  add_notice(out);
  add_song(out);
  return !out.empty();
}

std::shared_ptr<const TextureSnapshot> line_texels(uint32_t address) {
  std::lock_guard<std::mutex> lock(g_mutex);
  if (address == kNoticeAddress) return g_notice.picture.texels;
  if (address == kSongAddress) return g_song.picture.texels;
  const uint32_t i = (address - kTextureAddress) >> 5;
  return address >= kTextureAddress && i < g_over.size() ? g_over[i].texels : nullptr;
}

}  // namespace gx::osd
