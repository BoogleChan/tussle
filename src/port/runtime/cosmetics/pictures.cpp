// Cosmetics, module pictures (pictures.h).
// SPDX-License-Identifier: GPL-2.0-or-later
#include "pictures.h"
#include "colour_groups.h"
#include "places.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <map>

namespace cosmetics {
namespace {
using namespace groups;

constexpr uint8_t kNone = 255;

// ---- finding a picture: the texture animation all of them hang on, a frame each
float f32(const DatFile& f, uint32_t at) { const uint32_t w = f.u32(at); float v; std::memcpy(&v, &w, 4); return std::isfinite(v) ? v : 0.0f; }

// A step track's value at `frame` (HSD_FObjInterpretAnim with constant keys, which is all these have): {opcode and count,
// value, wait}... The value's format is in `frac`: 0x20 s16, 0x40 u16, 0x60 s8, 0x80 u8, with the shift's bits below; 0 float.
bool track_value(const DatFile& f, uint32_t fobj, int type, float frame, int* out) {
  for (int guard = 0; guard < 32; ++guard) {
    const uint32_t length = f.u32(fobj + 4);
    const uint8_t* h = f.bytes(fobj + 0xC, 2);
    uint32_t data = 0;
    if (h && h[0] == type && f.pointer(fobj + 0x10, &data)) {
      const uint8_t* b = f.bytes(data, length);
      if (!b) return false;
      const int kind = h[1] >> 5, shift = h[1] & 31;
      float t = f32(f, fobj + 8);
      uint32_t i = 0;
      bool have = false;
      float value = 0;
      while (i < length) {
        const int op = b[i] & 15;
        int n = b[i] >> 4 & 7, sh = 3;
        while (b[i] & 0x80) { if (++i >= length) return have; n |= (b[i] & 0x7F) << sh; sh += 7; }
        ++i;
        ++n;
        if (op != 1 && op != 6) return false;           // not steps: not a table of pictures
        for (int k = 0; k < n; ++k) {
          float v = 0;
          if (kind == 0) { if (i + 4 > length) return have; const uint32_t w = (uint32_t)b[i + 3] << 24 | (uint32_t)b[i + 2] << 16 | (uint32_t)b[i + 1] << 8 | b[i]; std::memcpy(&v, &w, 4); i += 4; }
          else if (kind == 1 || kind == 2) { if (i + 2 > length) return have; const uint16_t w = (uint16_t)(b[i] | b[i + 1] << 8); v = kind == 1 ? (float)(int16_t)w : (float)w; i += 2; }
          else { if (i >= length) return have; v = kind == 3 ? (float)(int8_t)b[i] : (float)b[i]; ++i; }
          v /= (float)(1 << shift);
          if (t <= frame || !have) { value = v; have = true; }
          uint32_t wait = 0;
          for (int s = 0; i < length; s += 7) { wait |= (uint32_t)(b[i] & 0x7F) << s; if (!(b[i++] & 0x80)) break; }
          t += (float)wait;
          if (t > frame) { *out = (int)value; return true; }
        }
      }
      *out = (int)value;
      return have;
    }
    if (!f.pointer(fobj, &fobj)) break;
  }
  return false;
}

struct Limits { float apart, light; size_t colours; int least; size_t parts; int outline; };
// An icon is 24x24 in 16 colours, a portrait 136x188 in 256.
constexpr Limits kLimits[] = {{25.0f, 0.15f, 8, 5, 12, 40}, {24.0f, 0.15f, 9, 90, 20, 26}};

// What each pixel of a stock icon is the picture of (tools/cosmetics/icon_labels.py: the vanilla costumes compared, and
// a table made by looking). `costume` -1: every costume of the fighter, their icons are drawn alike. `letters`:
// "A=Hat;B=Skin". A row's character: a letter, '.' for what no skin changes, ' ' for a clear pixel.
struct IconMap { int8_t subject, costume; const char* letters; const char* rows[24]; };
constexpr IconMap kIconMaps[] = {
#include "icon_labels.inc"
  {-1, 0, "", {}},
};
constexpr float kLikeEnough = 60.0f;                    // further than this from everything: as on the disc
constexpr size_t kIconParts = 20;

// The same for a portrait, 136 by 188: each row as runs, "12A3B" twelve of A and three of B.
struct PortraitMap { int8_t subject, costume; const char* letters; const char* rows[188]; };
const PortraitMap kPortraitMaps[] = {
#include "portrait_labels.inc"
  {-1, 0, "", {}},
};

// What each pixel of a character's picture in a costume shows, if it is labelled and the picture is the one the labels
// were made for (the same pixels clear; a portrait's soft edge may differ by a few). `letters`: the legend. Nana's
// pictures are Popo's, of his costume: not hers to follow.
bool labels_of(const Bitmap& b, Which which, int character, int costume, std::vector<char>& out, const char** letters) {
  const int n = b.width * b.height;
  if (character == 26) return false;
  for (int round = 0; round < 2; ++round) {
    if (which == Which::Stock) {
      if (b.width != 24 || b.height != 24) return false;
      for (const IconMap& m : kIconMaps) {
        if (m.subject != character || m.costume != (round ? -1 : costume)) continue;
        out.resize((size_t)n);
        for (int i = 0; i < n; ++i) out[(size_t)i] = m.rows[i / 24][i % 24];
        *letters = m.letters;
        break;
      }
    } else {
      if (b.width != 136 || b.height != 188) return false;
      for (const PortraitMap& m : kPortraitMaps) {
        if (m.subject != character || m.costume != (round ? -1 : costume)) continue;
        out.assign((size_t)n, ' ');
        for (int y = 0; y < 188; ++y) {
          int x = 0;
          for (const char* p = m.rows[y]; p && *p;) {
            int count = 0;
            while (*p >= '0' && *p <= '9') count = count * 10 + (*p++ - '0');
            if (!*p) break;
            for (; count > 0 && x < 136; --count) out[(size_t)(y * 136 + x++)] = *p;
            ++p;
          }
        }
        *letters = m.letters;
        break;
      }
    }
    if (out.empty()) continue;
    int apart = 0;
    for (int i = 0; i < n; ++i) apart += (b.rgba[(size_t)i * 4 + 3] >= 128) != (out[(size_t)i] != ' ');
    if (apart <= (which == Which::Stock ? 0 : n / 100)) return true;
    out.clear();
  }
  return false;
}

}  // namespace

const char* picture_file(Which w) { return w == Which::Stock ? "IfAll" : "MnSlChr"; }

Bitmap read_bitmap(const DatFile& f, Which w, int character, int costume) {
  Bitmap out;
  if (costume < 0 || costume > 7 || character < 0 || character > 26) return out;
  int hud = character;                                  // gm_80168B34, mnCharSel_8025D5AC
  if (character == 26) hud = 14;
  else if (character == 19) hud = w == Which::Stock ? 25 : 18;
  else if (character > 19) hud = character - 1;
  const float frame = (float)(hud + costume * 30);
  const uint32_t width = w == Which::Stock ? 24 : 136, height = w == Which::Stock ? 24 : 188;
  // HSD_TexAnim: next, id, aobj, images, palettes, how many of each. The first with a table of such pictures: every other
  // one of the file is the same pictures for another place on the screen.
  for (uint32_t at : f.pointers()) {
    if (at < 0xC) continue;
    const uint32_t ta = at - 0xC;
    const uint32_t n = f.u16(ta + 0x14);
    uint32_t aobj = 0, fobj = 0, images = 0, palettes = 0, desc = 0, texels = 0;
    if (n < 60 || n > 1024 || !f.pointer(ta + 8, &aobj) || !f.pointer(ta + 0xC, &images) || !f.pointer(images, &desc) || !f.pointer(aobj + 8, &fobj)) continue;
    if (f.u16(desc + 4) != width || f.u16(desc + 6) != height) continue;
    int i = 0, p = 0;
    if (!track_value(f, fobj, 1, frame, &i) || i < 0 || i >= (int)n || !f.pointer(images + 4 * (uint32_t)i, &desc)) continue;
    Picture pic;
    if (!f.pointer(desc, &texels)) continue;
    pic.at = texels; pic.width = f.u16(desc + 4); pic.height = f.u16(desc + 6); pic.format = f.u32(desc + 8);
    if (pic.width != width || pic.height != height) continue;   // this fighter has none in this costume: a blank
    pic.bytes = picture_bytes(pic.width, pic.height, pic.format);
    Palette pal;
    const Palette* use = nullptr;
    if (pic.format >= 8 && pic.format <= 10) {
      const uint32_t np = f.u16(ta + 0x16);
      uint32_t t = 0;
      if (!f.pointer(ta + 0x10, &palettes) || !track_value(f, fobj, 10, frame, &p) || p < 0 || p >= (int)np || !f.pointer(palettes + 4 * (uint32_t)p, &t) || !f.pointer(t, &pal.at)) continue;
      pal.format = f.u32(t + 4);
      pal.entries = f.u16(t + 0xC);
      use = &pal;
    }
    if (!f.bytes(pic.at, pic.bytes)) continue;
    out.width = (int)width; out.height = (int)height;
    out.rgba = decode(f, pic, use);
    return out;
  }
  return out;
}

PictureMap split(Bitmap b, Which which) {
  PictureMap m;
  m.bitmap = std::move(b);
  const int w = m.bitmap.width, h = m.bitmap.height, n = w * h;
  const Limits& lim = kLimits[(int)which];
  m.part.assign((size_t)n, kNone);
  if (!m.bitmap) return m;
  const std::vector<uint8_t>& px = m.bitmap.rgba;
  auto colour = [&](int i, float* c) { for (int k = 0; k < 3; ++k) c[k] = (float)px[(size_t)i * 4 + (size_t)k]; };
  // What is nearly black is a colour of its own: a moustache, a visor, and the outline, which is thin and belongs to
  // nobody (below).
  std::vector<uint8_t> in((size_t)n, 0);
  for (int i = 0; i < n; ++i) {
    if (px[(size_t)i * 4 + 3] < 128) continue;
    float c[3];
    colour(i, c);
    in[(size_t)i] = lum(c) < (float)lim.outline && std::max({c[0], c[1], c[2]}) < (float)lim.outline * 1.7f ? 2 : 1;
  }
  std::map<uint32_t, double> counted;
  for (int i = 0; i < n; ++i) {
    if (in[(size_t)i] != 1) continue;
    // Six bits, four of a portrait's many: near enough to group, and few enough to compare each with each.
    const uint8_t mask = which == Which::Stock ? 0xFC : 0xF0;
    const uint8_t half = which == Which::Stock ? 2 : 8;
    counted[(uint32_t)((px[(size_t)i * 4] & mask) | half) << 16 | (uint32_t)((px[(size_t)i * 4 + 1] & mask) | half) << 8 | (uint32_t)((px[(size_t)i * 4 + 2] & mask) | half)] += 1;
  }
  std::vector<Cluster> cl = clusters(counted, lim.apart, lim.light, lim.colours);
  const uint8_t dark = (uint8_t)cl.size();
  cl.push_back({{12, 12, 12}, 0});
  std::vector<uint8_t> label((size_t)n, kNone);
  std::map<uint32_t, uint8_t> known;
  for (int i = 0; i < n; ++i) {
    if (!in[(size_t)i]) continue;
    if (in[(size_t)i] == 2) { label[(size_t)i] = dark; continue; }
    const uint32_t key = (uint32_t)px[(size_t)i * 4] << 16 | (uint32_t)px[(size_t)i * 4 + 1] << 8 | px[(size_t)i * 4 + 2];
    auto it = known.find(key);
    if (it == known.end()) {
      float c[3], best = 1e9f;
      colour(i, c);
      uint8_t k = 0;
      for (size_t j = 0; j < dark; ++j) { const float d = unlike(cl[j].c, c, lim.light); if (d < best) { best = d; k = (uint8_t)j; } }
      it = known.emplace(key, k).first;
    }
    label[(size_t)i] = it->second;
  }
  // The picture's rim, where the drawing darkens toward its edge: not a colour of its own. An icon's is a pixel wide.
  if (which == Which::Stock) {
    auto clear = [&](int x, int y) { return x < 0 || y < 0 || x >= w || y >= h || px[(size_t)(y * w + x) * 4 + 3] < 128; };
    const std::vector<uint8_t> was = label;
    for (int i = 0; i < n; ++i) {
      if (was[(size_t)i] == kNone) continue;
      const int x = i % w, y = i / w;
      if (!clear(x - 1, y) && !clear(x + 1, y) && !clear(x, y - 1) && !clear(x, y + 1)) continue;
      float c[3];
      colour(i, c);
      // Clearly darker than what is further in: that one's shade there.
      float best = 1e9f;
      int to = -1;
      for (int dy = -1; dy <= 1; ++dy)
        for (int dx = -1; dx <= 1; ++dx) {
          const int nx = x + dx, ny = y + dy;
          if ((!dx && !dy) || clear(nx, ny)) continue;
          if (clear(nx - 1, ny) || clear(nx + 1, ny) || clear(nx, ny - 1) || clear(nx, ny + 1)) continue;
          const uint8_t l = was[(size_t)(ny * w + nx)];
          float d[3];
          colour(ny * w + nx, d);
          if (l == dark || lum(c) > 0.62f * lum(d)) continue;
          const float e = unlike(c, d, 0.05f) + (dx && dy ? 6.0f : 0.0f);
          if (e < best) { best = e; to = l; }
        }
      if (to >= 0) label[(size_t)i] = (uint8_t)to;
    }
  }
  // Each colour's places: pixels that touch (corners too, in an icon). Small ones go to the neighbour they touch the most;
  // what no large one touches joins the largest place of its colour.
  std::vector<int> area((size_t)n, -1);
  struct Place { int label, pixels; std::vector<int> at; };
  auto find = [&] {
    std::vector<Place> places;
    std::fill(area.begin(), area.end(), -1);
    std::vector<int> stack;
    for (int s = 0; s < n; ++s) {
      if (label[(size_t)s] == kNone || area[(size_t)s] >= 0) continue;
      Place p{label[(size_t)s], 0, {}};
      const int id = (int)places.size();
      stack.assign(1, s);
      area[(size_t)s] = id;
      while (!stack.empty()) {
        const int i = stack.back();
        stack.pop_back();
        p.at.push_back(i);
        const int x = i % w, y = i / w;
        for (int dy = -1; dy <= 1; ++dy)
          for (int dx = -1; dx <= 1; ++dx) {
            const int nx = x + dx, ny = y + dy, k = ny * w + nx;
            if ((!dx && !dy) || nx < 0 || ny < 0 || nx >= w || ny >= h || area[(size_t)k] >= 0 || label[(size_t)k] != p.label) continue;
            if (dx && dy && which == Which::Portrait) continue;
            area[(size_t)k] = id;
            stack.push_back(k);
          }
      }
      p.pixels = (int)p.at.size();
      places.push_back(std::move(p));
    }
    return places;
  };
  // A dark place is one of the fighter's own when it is thick; else it is the outline or a crease.
  auto thick = [&](const Place& p) {
    const int need = which == Which::Stock ? 1 : 3;     // so many pixels around its middle
    int middles = 0;
    for (int i : p.at) {
      const int x = i % w, y = i / w;
      bool all = true;
      for (int dy = -need; dy <= need && all; ++dy)
        for (int dx = -need; dx <= need && all; ++dx) { const int nx = x + dx, ny = y + dy; all = nx >= 0 && ny >= 0 && nx < w && ny < h && label[(size_t)(ny * w + nx)] == dark; }
      middles += all;
    }
    return middles > (which == Which::Stock ? 0 : 8);
  };
  std::vector<Place> places = find();
  auto drop_thin = [&] {
    bool any = false;
    for (const Place& p : places) if (p.label == dark && (p.pixels < lim.least || !thick(p))) { any = true; for (int i : p.at) label[(size_t)i] = kNone; }
    if (any) places = find();
  };
  drop_thin();
  for (int round = 0; round < 6; ++round) {
    bool moved = false;
    std::vector<int> order(places.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = (int)i;
    std::stable_sort(order.begin(), order.end(), [&](int a, int b2) { return places[(size_t)a].pixels < places[(size_t)b2].pixels; });
    for (int o : order) {
      Place& p = places[(size_t)o];
      if (p.pixels >= lim.least || p.label < 0) continue;
      std::map<int, float> beside;                      // a neighbour's label: how much it touches, more when alike
      for (int i : p.at) {
        const int x = i % w, y = i / w;
        static constexpr int d[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
        for (const auto& s : d) {
          const int nx = x + s[0], ny = y + s[1];
          if (nx < 0 || ny < 0 || nx >= w || ny >= h) continue;
          const uint8_t l = label[(size_t)(ny * w + nx)];
          if (l != kNone && l != p.label) beside[l] += 1.0f / (12.0f + unlike(cl[l].c, cl[(size_t)p.label].c, lim.light));
        }
      }
      if (beside.empty()) continue;
      int to = -1;
      float top = 0;
      for (const auto& e : beside) if (e.second > top) { top = e.second; to = e.first; }
      for (int i : p.at) label[(size_t)i] = (uint8_t)to;
      p.label = -1;
      moved = true;
    }
    places = find();
    if (!moved) break;
  }
  std::vector<int> order(places.size());
  for (size_t i = 0; i < order.size(); ++i) order[i] = (int)i;
  std::stable_sort(order.begin(), order.end(), [&](int a, int b2) { return places[(size_t)a].pixels > places[(size_t)b2].pixels; });
  std::vector<int> part_of(places.size(), -1), first((size_t)256, -1);
  int made = 0;
  for (int o : order) {
    const Place& p = places[(size_t)o];
    if (p.pixels < lim.least || made >= (int)lim.parts) {   // too small on its own: with the largest of its colour
      part_of[(size_t)o] = first[(size_t)p.label];
      continue;
    }
    part_of[(size_t)o] = made;
    if (first[(size_t)p.label] < 0) first[(size_t)p.label] = made;
    ++made;
  }
  m.parts.resize((size_t)made);
  std::vector<std::array<double, 4>> sum((size_t)made, std::array<double, 4>{});
  for (PicturePart& p : m.parts) { p.x0 = w; p.y0 = h; p.x1 = p.y1 = -1; }
  for (int i = 0; i < n; ++i) {
    if (area[(size_t)i] < 0 || part_of[(size_t)area[(size_t)i]] < 0) continue;
    const int k = part_of[(size_t)area[(size_t)i]];
    m.part[(size_t)i] = (uint8_t)k;
    PicturePart& p = m.parts[(size_t)k];
    ++p.pixels;
    p.x0 = std::min(p.x0, i % w); p.x1 = std::max(p.x1, i % w + 1); p.y0 = std::min(p.y0, i / w); p.y1 = std::max(p.y1, i / w + 1);
    float c[3];
    colour(i, c);
    const double weight = 0.25 + lum(c) / 255.0;        // its lit colour, not the average with its shadows
    for (int j = 0; j < 3; ++j) sum[(size_t)k][(size_t)j] += c[j] * weight;
    sum[(size_t)k][3] += weight;
  }
  for (int k = 0; k < made; ++k) {
    PicturePart& p = m.parts[(size_t)k];
    if (sum[(size_t)k][3] > 0) p.colour = {to8((float)(sum[(size_t)k][0] / sum[(size_t)k][3])), to8((float)(sum[(size_t)k][1] / sum[(size_t)k][3])), to8((float)(sum[(size_t)k][2] / sum[(size_t)k][3]))};
  }
  // The pixel furthest inside each part: grown inward a ring at a time.
  std::vector<uint8_t> depth((size_t)n, 0);
  for (int ring = 1; ring < 40; ++ring) {
    bool any = false;
    for (int i = 0; i < n; ++i) {
      if (m.part[(size_t)i] == kNone || depth[(size_t)i] != ring - 1) continue;
      const int x = i % w, y = i / w;
      bool inside = true;
      static constexpr int d[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
      for (const auto& s : d) {
        const int nx = x + s[0], ny = y + s[1];
        if (nx < 0 || ny < 0 || nx >= w || ny >= h || m.part[(size_t)(ny * w + nx)] != m.part[(size_t)i] || depth[(size_t)(ny * w + nx)] < ring - 1) inside = false;
      }
      if (inside && ring > 1) { depth[(size_t)i] = (uint8_t)ring; any = true; }
      else if (ring == 1) { depth[(size_t)i] = 1; any = true; }
    }
    if (!any) break;
  }
  std::vector<int> deepest((size_t)made, -1);
  for (int i = 0; i < n; ++i)
    if (m.part[(size_t)i] != kNone && depth[(size_t)i] > deepest[m.part[(size_t)i]]) {
      deepest[m.part[(size_t)i]] = depth[(size_t)i];
      m.parts[m.part[(size_t)i]].x = i % w; m.parts[m.part[(size_t)i]].y = i / w;
    }
  return m;
}

PictureMap split(Bitmap b, Which which, int character, int costume) {
  std::vector<char> label;
  const char* letters = "";
  if (!b || !labels_of(b, which, character, costume, label, &letters)) return split(std::move(b), which);
  const Limits& lim = kLimits[(int)which];
  PictureMap m;
  m.bitmap = std::move(b);
  const int w = m.bitmap.width, h = m.bitmap.height, n = w * h;
  m.part.assign((size_t)n, kNone);
  const std::vector<uint8_t>& px = m.bitmap.rgba;
  // Each letter's name.
  std::map<char, std::string> names;
  for (const char* p = letters; *p;) {
    const char* end = std::strchr(p, ';');
    const size_t len = end ? (size_t)(end - p) : std::strlen(p);
    if (len > 2 && p[1] == '=') names[p[0]] = std::string(p + 2, len - 2);
    p += len + (end ? 1 : 0);
  }
  // A material's pixels by colour: its red and the white drawn on it are two of the material's colours, a colour's
  // lighter and darker shades are one.
  struct Made { char letter; Cluster c; std::vector<int> at; };
  std::vector<Made> made;
  for (const auto& name : names) {
    // (A portrait's many colours are counted four bits a channel, as split() counts them.)
    const uint8_t mask = which == Which::Stock ? 0xFF : 0xF0, half = which == Which::Stock ? 0 : 8;
    std::map<uint32_t, double> counted;
    for (int i = 0; i < n; ++i)
      if (label[(size_t)i] == name.first && m.bitmap.rgba[(size_t)i * 4 + 3] >= 128)
        counted[(uint32_t)((px[(size_t)i * 4] & mask) | half) << 16 | (uint32_t)((px[(size_t)i * 4 + 1] & mask) | half) << 8 | (uint32_t)((px[(size_t)i * 4 + 2] & mask) | half)] += 1;
    if (counted.empty()) continue;
    const size_t first = made.size();
    for (const Cluster& c : clusters(counted, lim.apart, lim.light, 4)) made.push_back({name.first, c, {}});
    for (int i = 0; i < n; ++i) {
      if (label[(size_t)i] != name.first || m.bitmap.rgba[(size_t)i * 4 + 3] < 128) continue;
      const float c[3] = {(float)px[(size_t)i * 4], (float)px[(size_t)i * 4 + 1], (float)px[(size_t)i * 4 + 2]};
      size_t to = first;
      float best = 1e9f;
      for (size_t k = first; k < made.size(); ++k) { const float d = unlike(made[k].c.c, c, lim.light); if (d < best) { best = d; to = k; } }
      made[to].at.push_back(i);
    }
  }
  made.erase(std::remove_if(made.begin(), made.end(), [](const Made& p) { return p.at.empty(); }), made.end());
  std::stable_sort(made.begin(), made.end(), [](const Made& a, const Made& b2) { return a.at.size() > b2.at.size(); });
  // Too many: the smallest go to the largest of their material.
  while (made.size() > kIconParts) {
    Made last = std::move(made.back());
    made.pop_back();
    for (Made& p : made) if (p.letter == last.letter) { p.at.insert(p.at.end(), last.at.begin(), last.at.end()); break; }
  }
  for (size_t k = 0; k < made.size(); ++k) {
    PicturePart p;
    p.material = names[made[k].letter];
    p.pixels = (int)made[k].at.size();
    p.x0 = w; p.y0 = h; p.x1 = p.y1 = -1;
    double sum[4] = {0, 0, 0, 0}, cx = 0, cy = 0;
    for (int i : made[k].at) {
      m.part[(size_t)i] = (uint8_t)k;
      p.x0 = std::min(p.x0, i % w); p.x1 = std::max(p.x1, i % w + 1); p.y0 = std::min(p.y0, i / w); p.y1 = std::max(p.y1, i / w + 1);
      const float c[3] = {(float)px[(size_t)i * 4], (float)px[(size_t)i * 4 + 1], (float)px[(size_t)i * 4 + 2]};
      const double weight = 0.25 + lum(c) / 255.0;      // its lit colour, not the average with its shadows
      for (int j = 0; j < 3; ++j) sum[j] += c[j] * weight;
      sum[3] += weight;
      cx += i % w; cy += i / w;
    }
    p.colour = {to8((float)(sum[0] / sum[3])), to8((float)(sum[1] / sum[3])), to8((float)(sum[2] / sum[3]))};
    // The pixel of it nearest its middle: what a saved colour names it by.
    cx /= p.pixels; cy /= p.pixels;
    double near = 1e18;
    for (int i : made[k].at) { const double d = (i % w - cx) * (i % w - cx) + (i / w - cy) * (i / w - cy); if (d < near) { near = d; p.x = i % w; p.y = i / w; } }
    m.parts.push_back(std::move(p));
  }
  return m;
}

std::vector<SkinColour> skin_colours(const DatFile& f, const std::vector<Part>& parts, const Skin& skin) {
  std::vector<SkinColour> out;
  for (const Part& p : parts) {
    if (p.kind != Part::Costume && p.kind != Part::Headgear) continue;
    for (const Surface& s : p.surfaces) {
      if (s.shine) continue;
      const std::vector<Change>* edit = edit_for(skin, p, s);
      const Recolour rc(edit ? *edit : std::vector<Change>{});
      std::vector<Rgb> found = colours_of(f, s), now;
      double size = 0;
      for (const Picture& q : s.pictures) size += q.width * q.height;
      if (s.pictures.size() > 1) size /= (double)s.pictures.size();
      if (size <= 0) size = 1024;
      std::vector<double> much;
      if (const std::vector<Place>* places = places_for(skin, p, s)) {   // recoloured by places: each is a colour of its own
        const std::shared_ptr<const PlaceMap> map = places_of(f, s);
        const std::vector<Rgb> to = place_colours(*map, places, edit);
        found.clear();
        for (size_t i = 0; i < map->places.size(); ++i) { found.push_back(map->places[i].colour); now.push_back(to[i]); much.push_back((double)map->places[i].pixels / (double)std::max<size_t>(1, s.pictures.size())); }
      }
      for (size_t i = 0; i < found.size(); ++i) {
        const double w = much.empty() ? size / (double)(i + 1) / (double)(i + 1) : much[i];
        const Rgb to = now.empty() ? rc(found[i]) : now[i];
        SkinColour* same = nullptr;
        for (SkinColour& c : out) {
          const float a[3] = {(float)c.from.r, (float)c.from.g, (float)c.from.b}, b[3] = {(float)found[i].r, (float)found[i].g, (float)found[i].b};
          const float a2[3] = {(float)c.to.r, (float)c.to.g, (float)c.to.b}, b2[3] = {(float)to.r, (float)to.g, (float)to.b};
          if (unlike(a, b, 0.6f) < 9.0f && unlike(a2, b2, 0.6f) < 12.0f) { same = &c; break; }
        }
        if (same) { same->weight += w; continue; }
        out.push_back({found[i], to, w});
      }
    }
  }
  std::stable_sort(out.begin(), out.end(), [](const SkinColour& a, const SkinColour& b) { return a.weight > b.weight; });
  return out;
}

const PartColour* part_colour(const PictureMap& m, Which w, const Skin& skin, int part) {
  for (const PartColour& c : skin.pictures)
    if (c.portrait == (w == Which::Portrait) && c.x < m.bitmap.width && c.y < m.bitmap.height && m.part[(size_t)(c.y * m.bitmap.width + c.x)] == part) return &c;
  return nullptr;
}
void set_part_colour(const PictureMap& m, Which w, Skin& skin, int part, const PartColour* c) {
  if (part < 0 || part >= (int)m.parts.size()) return;
  while (const PartColour* old = part_colour(m, w, skin, part)) skin.pictures.erase(skin.pictures.begin() + (old - skin.pictures.data()));
  if (!c) return;
  PartColour put = *c;
  put.portrait = w == Which::Portrait;
  put.x = m.parts[(size_t)part].x; put.y = m.parts[(size_t)part].y;
  skin.pictures.push_back(put);
}

std::vector<SkinColour> tone_colours(const DatFile& f, const Part& part, const Materials& ms, const Skin& skin) {
  std::vector<SkinColour> out;
  for (const Material& mat : ms.list) {
    if (mat.name == "Far model") continue;
    for (const Material::Tone& t : mat.tones) {
      if (t.units.empty() || t.units[0].surface < 0 || t.units[0].surface >= (int)part.surfaces.size()) continue;
      const Material::Unit& u = t.units[0];             // its largest: the colour the editor shows for it
      const Surface& s = part.surfaces[(size_t)u.surface];
      const std::vector<Change>* edit = edit_for(skin, part, s);
      SkinColour c;
      c.from = u.was;
      if (u.place >= 0) {
        const std::shared_ptr<const PlaceMap> map = places_of(f, s);
        const std::vector<Rgb> now = place_colours(*map, places_for(skin, part, s), edit);
        c.to = u.place < (int)now.size() ? now[(size_t)u.place] : u.was;
      } else c.to = Recolour(edit ? *edit : std::vector<Change>{})(u.was);
      c.weight = t.pixels;
      c.material = mat.name;
      c.varies = t.varies;
      c.vanilla = t.vanilla;
      c.found = t.found;
      out.push_back(std::move(c));
    }
  }
  return out;
}

Vanilla read_vanilla(const DatFile& f, Which w, int character, int costume) {
  Vanilla v;
  v.subject = character; v.which = costume;
  const int n = costumes_of(character == 26 ? 14 : character);
  for (int k = 0; k < n; ++k) v.pictures.push_back(read_bitmap(f, w, character, k));
  return v;
}

namespace {
// How unlike a drawn part and a thing of the model are as the same thing: a drawing has the thing's hue, lighter where the
// light falls and darker in its shade, so the hue's direction counts and how strong or light it is counts little. Between
// two greys only the light is left to tell.
float drawn_unlike(const float* a, const float* b) {
  const float la = lum(a), lb = lum(b);
  float dot = 0, na = 0, nb = 0;
  for (int k = 0; k < 3; ++k) { dot += (a[k] - la) * (b[k] - lb); na += (a[k] - la) * (a[k] - la); nb += (b[k] - lb) * (b[k] - lb); }
  na = std::sqrt(na); nb = std::sqrt(nb);
  const float light = std::abs(la - lb);
  constexpr float kHued = 26.0f;
  if (na >= kHued && nb >= kHued) return 110.0f * (1.0f - dot / (na * nb)) + 0.08f * light;
  if (na < kHued && nb < kHued) return 0.3f * light + 0.3f * std::abs(na - nb);
  return 30.0f + 0.5f * std::abs(na - nb) + 0.08f * light;   // one has a hue, the other is grey
}

// What a drawn part of a material becomes when the material's colour does. `main`: the colour of the largest part drawn
// in that colour of the material, which becomes the new colour itself (an icon's hair is the lit brown of a dark brown
// texture: it is the hair's colour all the same). The others keep their light beside it: as much lighter or darker than
// the new colour as they were than the main part, never past what the colour can be, and as much whiter as they were
// paler (the shine on a cap).
Rgb drawn_colour(Rgb from, Rgb to, Rgb own, Rgb main) {
  if (from == to) return own;
  if (own == main) return to;
  const float t[3] = {(float)to.r, (float)to.g, (float)to.b}, o[3] = {(float)own.r, (float)own.g, (float)own.b}, f[3] = {(float)main.r, (float)main.g, (float)main.b};
  const auto strong = [](const float* c) { const float hi = std::max({c[0], c[1], c[2]}), lo = std::min({c[0], c[1], c[2]}); return hi > 0 ? (hi - lo) / hi : 0.0f; };
  const float most = std::max({t[0], t[1], t[2], 1.0f});
  const float ratio = std::clamp((lum(o) + 12.0f) / (lum(f) + 12.0f), 0.15f, 255.0f / most);
  const float sf = strong(f), so = strong(o);
  const float white = sf > 0.15f ? std::clamp((sf - so) / sf, 0.0f, 1.0f) * std::clamp((lum(o) - lum(f)) / 60.0f, 0.0f, 1.0f) : std::clamp((lum(o) - lum(f) * ratio) / 255.0f, 0.0f, 1.0f);
  Rgb out;
  uint8_t* c[3] = {&out.r, &out.g, &out.b};
  for (int k = 0; k < 3; ++k) { const float v = std::min(255.0f, t[k] * ratio); *c[k] = to8(v + (255.0f - v) * white); }
  return out;
}

// A labelled part's colour among its material's (pictures.h): the one it is most like here, and in the fighter's other
// vanilla costumes where the icon is drawn alike. -1: the costume has no such material.
int match_material(const PictureMap& m, size_t p, const std::vector<SkinColour>& colours, const Vanilla* v) {
  const Rgb own = m.parts[p].colour;
  const float a[3] = {(float)own.r, (float)own.g, (float)own.b};
  const size_t n = v ? v->pictures.size() : 0, which = v ? (size_t)v->which : 0;
  // Its colour in each other costume.
  std::vector<float> seen(n * 3, 0);
  std::vector<bool> has(n, false);
  for (size_t k = 0; k < n; ++k) {
    const Bitmap& b = v->pictures[k];
    if (k == which || b.width != m.bitmap.width || b.height != m.bitmap.height) continue;
    double sum[4] = {0, 0, 0, 0};
    bool alike = true;
    for (size_t i = 0; i < m.part.size() && alike; ++i) {
      alike = (b.rgba[i * 4 + 3] >= 128) == (m.bitmap.rgba[i * 4 + 3] >= 128);
      if (m.part[i] != p) continue;
      const float c[3] = {(float)b.rgba[i * 4], (float)b.rgba[i * 4 + 1], (float)b.rgba[i * 4 + 2]};
      const double weight = 0.25 + lum(c) / 255.0;
      for (size_t j = 0; j < 3; ++j) sum[j] += c[j] * weight;
      sum[3] += weight;
    }
    if (!alike || sum[3] <= 0) continue;
    for (size_t j = 0; j < 3; ++j) seen[k * 3 + j] = (float)(sum[j] / sum[3]);
    has[k] = true;
  }
  int match = -1;
  float best = 1e9f;
  for (size_t k = 0; k < colours.size(); ++k) {
    const SkinColour& c = colours[k];
    if (c.material != m.parts[p].material) continue;
    const float b[3] = {(float)c.from.r, (float)c.from.g, (float)c.from.b};
    const float here = 0.6f * drawn_unlike(a, b) + 0.4f * unlike(a, b, 0.22f);
    float sum = 0;
    int both = 0;
    for (size_t j = 0; j < n && j < c.vanilla.size() && j < c.found.size(); ++j) {
      if (!has[j] || !c.found[j]) continue;
      const float t[3] = {(float)c.vanilla[j].r, (float)c.vanilla[j].g, (float)c.vanilla[j].b};
      sum += drawn_unlike(&seen[j * 3], t);
      ++both;
    }
    const float d = both ? 0.7f * here + 0.3f * sum / (float)both : here;
    if (d < best) { best = d; match = (int)k; }
  }
  return match;
}
}  // namespace

std::vector<PartLook> looks(const PictureMap& m, Which w, const Skin& skin, const std::vector<SkinColour>& colours, const Vanilla* vanilla) {
  std::vector<PartLook> out(m.parts.size());
  // A labelled part's colour of its material, and the main part of each such colour: the one drawn in the colour
  // itself. That is the largest of those about as strong as the strongest (the outline is its dark, the shine its pale;
  // a few pixels are no main part). Of a grey or white thing, where strength says nothing, simply the largest.
  std::vector<int> toned(m.parts.size(), -1), main_of(colours.size(), -1), strongest(colours.size(), 0), all(colours.size(), 0);
  const auto strength = [&](size_t i) { const Rgb c = m.parts[i].colour; return std::max({c.r, c.g, c.b}) - std::min({c.r, c.g, c.b}); };
  for (size_t i = 0; i < m.parts.size(); ++i) {
    if (m.parts[i].material.empty()) continue;
    toned[i] = match_material(m, i, colours, vanilla && (size_t)vanilla->which < vanilla->pictures.size() ? vanilla : nullptr);
    if (toned[i] >= 0) all[(size_t)toned[i]] += m.parts[i].pixels;
  }
  // (Of the parts that are a tenth of the colour's pixels or more, and of its hue: an eye's dot in a white skin is not
  // it, nor a brown thing that was taken for white fur.)
  std::vector<float> off(m.parts.size(), 0), nearest(colours.size(), 1e9f);
  const auto large = [&](size_t i) { return m.parts[i].pixels * 10 >= all[(size_t)toned[i]]; };
  for (size_t i = 0; i < m.parts.size(); ++i) {
    if (toned[i] < 0 || !large(i)) continue;
    const Rgb c = m.parts[i].colour, f = colours[(size_t)toned[i]].from;
    const float a[3] = {(float)c.r, (float)c.g, (float)c.b}, b[3] = {(float)f.r, (float)f.g, (float)f.b};
    off[i] = drawn_unlike(a, b);
    nearest[(size_t)toned[i]] = std::min(nearest[(size_t)toned[i]], off[i]);
  }
  const auto of_it = [&](size_t i) { return large(i) && off[i] <= nearest[(size_t)toned[i]] + 25.0f; };
  for (size_t i = 0; i < m.parts.size(); ++i)
    if (toned[i] >= 0 && of_it(i)) strongest[(size_t)toned[i]] = std::max(strongest[(size_t)toned[i]], strength(i));
  for (size_t i = 0; i < m.parts.size(); ++i)             // the parts are the largest first
    if (toned[i] >= 0 && main_of[(size_t)toned[i]] < 0 && of_it(i) && (strongest[(size_t)toned[i]] < 60 || strength(i) * 10 >= strongest[(size_t)toned[i]] * 7)) main_of[(size_t)toned[i]] = (int)i;
  auto through = [](const SkinColour& c, Rgb p) { return Recolour({{c.from, c.to}})(p); };
  double most = 1;
  for (const SkinColour& c : colours) most = std::max(most, c.weight);
  for (size_t i = 0; i < out.size(); ++i) {
    PartLook& l = out[i];
    const Rgb own = m.parts[i].colour;
    l.to = own;
    const PartColour* saved = part_colour(m, w, skin, (int)i);
    if (saved && !saved->like) { l.from = PartLook::Own; l.to = saved->colour; continue; }
    if (!saved && toned[i] >= 0) {
      l.match = toned[i];
      l.from = PartLook::Matched;
      l.to = drawn_colour(colours[(size_t)l.match].from, colours[(size_t)l.match].to, own, m.parts[main_of[(size_t)l.match] >= 0 ? (size_t)main_of[(size_t)l.match] : i].colour);
      continue;
    }
    const Rgb want = saved ? saved->colour : own;       // a picked one is named by its colour on the disc
    const float a[3] = {(float)want.r, (float)want.g, (float)want.b};
    float best = 1e9f;
    for (size_t k = 0; k < colours.size(); ++k) {
      const float b[3] = {(float)colours[k].from.r, (float)colours[k].from.g, (float)colours[k].from.b};
      float d = unlike(a, b, saved ? 0.6f : 0.22f);
      if (!saved && lum(a) < 30.0f && lum(b) > 90.0f) continue;            // a black part is no shadow of a light one
      if (!saved) {
        d += 7.0f * (1.0f - (float)std::sqrt(colours[k].weight / most));   // of two alike, the one there is more of
        if (colours[k].from != colours[k].to) d *= 0.95f;                  // and the one the player changed
      }
      if (d < best) { best = d; l.match = (int)k; }
    }
    if (saved ? l.match < 0 : best > 60.0f) { l.match = -1; continue; }
    l.from = saved ? PartLook::Picked : PartLook::Matched;
    // Picked: its colour, whatever the part was. Matched: the change that colour went through, for the part's own shade.
    l.to = saved ? colours[(size_t)l.match].to : through(colours[(size_t)l.match], own);
  }
  return out;
}

bool changes(const PictureMap& m, const std::vector<PartLook>& l) {
  for (size_t i = 0; i < l.size() && i < m.parts.size(); ++i) if (l[i].to != m.parts[i].colour) return true;
  return false;
}

Bitmap paint(const PictureMap& m, const std::vector<PartLook>& l) {
  Bitmap out = m.bitmap;
  std::vector<Recolour> rc;
  for (size_t i = 0; i < m.parts.size(); ++i) rc.emplace_back(std::vector<Change>{{m.parts[i].colour, i < l.size() ? l[i].to : m.parts[i].colour}});
  for (size_t i = 0; i < m.part.size(); ++i) {
    if (m.part[i] == kNone) continue;
    uint8_t* p = &out.rgba[i * 4];
    const Rgb c = rc[m.part[i]]({p[0], p[1], p[2]});
    p[0] = c.r; p[1] = c.g; p[2] = c.b;
  }
  return out;
}

std::vector<uint8_t> direct_texels(const Bitmap& b) {
  std::vector<uint8_t> out;
  if (!b) return out;
  const int tw = (b.width + 3) / 4, th = (b.height + 3) / 4;
  out.assign((size_t)tw * (size_t)th * 32, 0);
  for (int y = 0; y < b.height; ++y)
    for (int x = 0; x < b.width; ++x) {
      const uint8_t* p = &b.rgba[((size_t)y * (size_t)b.width + (size_t)x) * 4];
      const uint16_t v = p[3] >= 240 ? (uint16_t)(0x8000 | (p[0] * 31 + 127) / 255 << 10 | (p[1] * 31 + 127) / 255 << 5 | (p[2] * 31 + 127) / 255)
                                     : (uint16_t)(p[3] * 7 / 252 << 12 | (p[0] + 8) / 17 << 8 | (p[1] + 8) / 17 << 4 | (p[2] + 8) / 17);
      uint8_t* q = &out[((size_t)(y / 4) * (size_t)tw + (size_t)(x / 4)) * 32 + (size_t)((y & 3) * 4 + (x & 3)) * 2];
      q[0] = (uint8_t)(v >> 8); q[1] = (uint8_t)v;
    }
  return out;
}

}  // namespace cosmetics
