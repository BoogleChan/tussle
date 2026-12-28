// Cosmetics, module places (places.h).
// SPDX-License-Identifier: GPL-2.0-or-later
#include "places.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <map>
#include <mutex>

#include "colour_groups.h"

namespace cosmetics {
namespace {
using namespace groups;

enum : uint32_t { RGB565 = 4, RGB5A3 = 5, RGBA8 = 6, CI4 = 8, CI8 = 9, CMPR = 14 };
constexpr uint8_t kNone = 255;
constexpr float kApart = 25.0f, kLight = 0.15f, kDark = 26.0f;   
constexpr double kBlush = 9, kSoft = 26, kHue = 34, kStrong = 40, kGloss = 13, kGlossIn = 22, kTinted = 25, kPlain = 22, kOneHue = 0.95, kFade = 0.45, kStroke = 1.2, kDeep = 45, kFadeDeep = 0.36, kFadeInk = 0.3, kFadeIn = 0.7, kGreys = 130, kFaint = 16, kNearHue = 0.9, kPale = 2.5;   // much darker (a brow on skin): only a slow fade                          // a border this soft (RGB), these hues this near: one cloth
constexpr float kScrap = 0.025f;                                     // of the picture: a scrap; so many of a colour are one
constexpr int kScraps = 5;
constexpr float kDetail = 38.0f;                                      // a small thing this unlike in hue the place it lies in is drawn there: a stitch, a rivet
constexpr size_t kGroups = 9, kCompared = 170;

bool indexed(uint32_t f) { return f == CI4 || f == CI8; }

// A picture's palette: an animation's pictures share one or have one each, in the same order (all the disc's do).
const Palette* palette_of(const Surface& s, size_t picture) {
  return s.palettes.empty() ? nullptr : &s.palettes[s.palettes.size() == 1 ? 0 : picture];
}

// A shine is how light falls on the whole, in greys: nothing is drawn in it.
bool can(const Surface& s) {
  if (s.kind != Surface::Texture || s.by_colour || s.shine || s.pictures.empty() || s.pictures.size() > 250) return false;
  for (const Picture& p : s.pictures) {
    if (p.format != RGB565 && p.format != RGB5A3 && p.format != RGBA8 && p.format != CI4 && p.format != CI8 && p.format != CMPR) return false;
    if ((p.format == CI4 || p.format == CI8) && (s.palettes.empty() || s.palettes[0].format == 0)) return false;
  }
  // Places need entries of their own in the palette; the smallest have none to spare.
  if (s.palettes.size() > 1 && s.palettes.size() != s.pictures.size()) return false;
  for (size_t i = 0; i < s.pictures.size(); ++i)        // (one of a picture that isn't indexed is not looked at: Donkey Kong's eyes)
    if (indexed(s.pictures[i].format) && palette_of(s, i)->entries <= 16) return false;
  return true;
}

struct Region { int sheet, group; std::vector<int> at; int place = -1; uint32_t groups = 0; };   // groups: every one it holds, a bit each

// The connected pixels of each group.
std::vector<Region> regions(const std::vector<uint8_t>& group, int w, int h, int sheet, std::vector<int>& of) {
  std::vector<Region> out;
  of.assign(group.size(), -1);
  std::vector<int> stack;
  for (int s = 0; s < w * h; ++s) {
    if (group[(size_t)s] == kNone || of[(size_t)s] >= 0) continue;
    Region r;
    r.sheet = sheet; r.group = group[(size_t)s];
    of[(size_t)s] = (int)out.size();
    stack.assign(1, s);
    while (!stack.empty()) {
      const int i = stack.back(), x = i % w, y = i / w;
      stack.pop_back();
      r.at.push_back(i);
      const int beside[4] = {x > 0 ? i - 1 : -1, x + 1 < w ? i + 1 : -1, y > 0 ? i - w : -1, y + 1 < h ? i + w : -1};
      for (int k : beside) if (k >= 0 && of[(size_t)k] < 0 && group[(size_t)k] == r.group) { of[(size_t)k] = (int)out.size(); stack.push_back(k); }
    }
    out.push_back(std::move(r));
  }
  return out;
}

// Nowhere two pixels wide and high.
bool line(const Region& r, const std::vector<int>& of, int w, int h) {
  for (int i : r.at) {
    const int x = i % w, y = i / w, id = of[(size_t)i];
    if (x + 1 < w && y + 1 < h && of[(size_t)i + 1] == id && of[(size_t)(i + w)] == id && of[(size_t)(i + w) + 1] == id) return false;
  }
  return true;
}

// One cloth's light and shade are two colours but one thing: where two regions meet, one fades into the other. A thing
// drawn on another has an edge. So regions whose border is no sharper than the cloth's own grain are joined, softest first.
void join_shades(std::vector<Region>& v, const std::vector<int>& of, const std::vector<uint8_t>& px, int w, int h) {
  const size_t n = v.size();
  struct Border { double step = 0; int n = 0; };
  std::map<std::pair<int, int>, Border> borders;
  std::vector<Border> grain(n);
  std::vector<std::array<double, 3>> sum(n, std::array<double, 3>{});
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      const int i = y * w + x, a = of[(size_t)i];
      if (a < 0) continue;
      for (int j = 0; j < 3; ++j) sum[(size_t)a][(size_t)j] += px[(size_t)i * 4 + (size_t)j];
      for (int down = 0; down < 2; ++down) {
        const int d = down ? w : 1, at = down ? y : x, end = down ? h : w;
        if (at + 1 >= end) continue;
        const int b = of[(size_t)(i + d)];
        if (b < 0) continue;
        // Across it: from a pixel before to a pixel after, as an edge is drawn over two or three.
        const int from = at > 0 && of[(size_t)(i - d)] >= 0 ? i - d : i, to = at + 2 < end && of[(size_t)(i + 2 * d)] >= 0 ? i + 2 * d : i + d;
        double e = 0;
        for (int j = 0; j < 3; ++j) { const double q = (double)px[(size_t)from * 4 + (size_t)j] - px[(size_t)to * 4 + (size_t)j]; e += q * q; }
        Border& t = a == b ? grain[(size_t)a] : borders[{std::min(a, b), std::max(a, b)}];
        t.step += std::sqrt(e); ++t.n;
      }
    }
  std::vector<int> root(n);
  for (size_t i = 0; i < n; ++i) root[i] = (int)i;
  const auto top = [&](int i) { while (root[(size_t)i] != i) i = root[(size_t)i]; return i; };
  std::vector<double> size(n), around(n, 0);            // around: how long its borders with all others are
  for (size_t i = 0; i < n; ++i) size[i] = (double)v[i].at.size();
  for (const auto& e : borders) { around[(size_t)e.first.first] += e.second.n; around[(size_t)e.first.second] += e.second.n; }
  while (true) {
    double best = 1;
    std::pair<int, int> at{-1, -1};
    for (const auto& e : borders) {
      const size_t a = (size_t)e.first.first, b = (size_t)e.first.second;
      const double step = e.second.step / e.second.n;
      const double own = (grain[a].step + grain[b].step) / std::max(1, grain[a].n + grain[b].n);
      float ca[3], cb[3];
      for (size_t j = 0; j < 3; ++j) { ca[j] = (float)(sum[a][j] / size[a]); cb[j] = (float)(sum[b][j] / size[b]); }
      // Nearly black: a pupil in its iris, a line. No grain to hide in.
      const bool ink = std::min(lum(ca), lum(cb)) < kDark && std::max(lum(ca), lum(cb)) > kDark;
      // Of one strong hue, one only lighter: a gloss on gold, the bright side of a cap. Its edge may be twice as sharp.
      const auto strong = [](const float* c) { return std::max({c[0], c[1], c[2]}) - std::min({c[0], c[1], c[2]}); };
      // A gloss is paler too: then it is the lighter one, and all but inside the other.
      const size_t pale = lum(ca) > lum(cb) ? a : b;
      const bool inside = std::abs(lum(ca) - lum(cb)) > 15 && around[pale] > 0 && e.second.n > 0.8 * around[pale];
      const bool gloss = !ink && std::min(strong(ca), strong(cb)) > kStrong && unlike(ca, cb, 0) < (inside ? kGlossIn : kGloss);
      const double sharp = step / ((gloss ? 2.0 : 1.0) * (kSoft + (ink ? 0.0 : 1.6 * std::min(own, 25.0)))), hue = unlike(ca, cb, 0) / kHue;
      double much = std::max(sharp, hue);
      // A gradient: the step across the border is a small part of how far apart the two are, where a drawn edge crosses
      // all of it in a pixel or two. Of one hue (or both without one), it is one thing lit from a side.
      double apart = 0, dot = 0, na = 0, nb = 0;
      for (size_t j = 0; j < 3; ++j) {
        const double x = ca[j] - lum(ca), y = cb[j] - lum(cb), q = (double)ca[j] - cb[j];
        apart += q * q; dot += x * y; na += x * x; nb += y * y;
      }
      apart = std::sqrt(apart);
      // (Nearly black with a hue, or beside a grey, may be a gradient too, if it fades in slowly: the back of a mouth, under
      // a nose's shine. A black without a hue in a colour is a pupil in its iris.)
      const bool one_hue = std::min(strong(ca), strong(cb)) > kTinted ? dot > kOneHue * std::sqrt(na * nb) : std::max(strong(ca), strong(cb)) < kPlain;
      // A stroke (an eyebrow on its skin) is drawn soft too: thin for its length, it is a thing of its own.
      const size_t less = size[a] < size[b] ? a : b;
      const bool stroke = size[less] < kStroke * around[less];
      if (!stroke && one_hue && apart > 1 && step < (ink ? kFadeInk : inside ? kFadeIn : std::abs(lum(ca) - lum(cb)) > kDeep ? kFadeDeep : kFade) * apart) much = std::min(much, 0.5 + 0.4 * step / apart);
      if (much < best) { best = much; at = e.first; }
    }
    if (at.first < 0) break;
    const int a = at.first, b = at.second;
    root[(size_t)b] = a;
    for (size_t j = 0; j < 3; ++j) sum[(size_t)a][j] += sum[(size_t)b][j];
    if (size[(size_t)b] > size[(size_t)a]) v[(size_t)a].group = v[(size_t)b].group;
    size[(size_t)a] += size[(size_t)b];
    around[(size_t)a] += around[(size_t)b] - 2.0 * borders[at].n;
    grain[(size_t)a].step += grain[(size_t)b].step; grain[(size_t)a].n += grain[(size_t)b].n;
    v[(size_t)a].groups |= v[(size_t)b].groups;
    borders.erase(at);
    std::vector<std::pair<std::pair<int, int>, Border>> moved;
    for (auto it = borders.begin(); it != borders.end();) {
      if (it->first.first != b && it->first.second != b) { ++it; continue; }
      const int o = it->first.first == b ? it->first.second : it->first.first;
      moved.push_back({{std::min(a, o), std::max(a, o)}, it->second});
      it = borders.erase(it);
    }
    for (const auto& e : moved) { Border& t = borders[e.first]; t.step += e.second.step; t.n += e.second.n; }
  }
  std::vector<Region> out;
  std::vector<int> to(n, -1);
  for (size_t i = 0; i < n; ++i) if (root[i] == (int)i) { to[i] = (int)out.size(); out.push_back(v[i]); }
  for (size_t i = 0; i < n; ++i) if (root[i] != (int)i) { Region& r = out[(size_t)to[(size_t)top((int)i)]]; r.at.insert(r.at.end(), v[i].at.begin(), v[i].at.end()); }
  v = std::move(out);
}

// A blush fades into its cheek as a shade does, but it is as light and of another hue: a compact patch, on skin that is
// otherwise one flat colour. It becomes a region of group `group`.
void find_blush(std::vector<Region>& v, const std::vector<uint8_t>& px, int w, int h, int least, int group) {
  const size_t regions_n = v.size();
  for (size_t r = 0; r < regions_n; ++r) {
    if (v[r].at.size() < (size_t)(w * h) / 4) continue;
    std::map<uint32_t, int> counted;                    // its commonest colour
    for (int i : v[r].at) ++counted[(uint32_t)(px[(size_t)i * 4] & 0xF8) << 16 | (uint32_t)(px[(size_t)i * 4 + 1] & 0xF8) << 8 | (px[(size_t)i * 4 + 2] & 0xF8)];
    uint32_t key = 0;
    int most = 0;
    for (const auto& e : counted) if (e.second > most) { most = e.second; key = e.first; }
    const float skin[3] = {(float)(key >> 16 & 255) + 4, (float)(key >> 8 & 255) + 4, (float)(key & 255) + 4};
    if (lum(skin) < 110) continue;
    std::vector<uint8_t> other((size_t)(w * h), kNone);
    size_t flat = 0;
    for (int i : v[r].at) {
      const float c[3] = {(float)px[(size_t)i * 4], (float)px[(size_t)i * 4 + 1], (float)px[(size_t)i * 4 + 2]};
      const float hue = unlike(c, skin, 0), pink = (c[0] - c[1]) - (skin[0] - skin[1]);
      flat += hue < 6;
      if (hue > kBlush && pink > 12 && std::abs(lum(c) - lum(skin)) < 70) other[(size_t)i] = 0;
    }
    if (flat * 2 < v[r].at.size()) continue;
    std::vector<int> of;
    std::vector<uint8_t> taken((size_t)(w * h), 0);
    Region blush;
    blush.sheet = v[r].sheet; blush.group = group; blush.groups = 1u << group;
    for (const Region& q : regions(other, w, h, 0, of)) {
      int x0 = w, y0 = h, x1 = 0, y1 = 0;
      for (int i : q.at) { x0 = std::min(x0, i % w); x1 = std::max(x1, i % w + 1); y0 = std::min(y0, i / w); y1 = std::max(y1, i / w + 1); }
      if ((int)q.at.size() < least || (int)q.at.size() > w * h / 6 || (int)q.at.size() * 2 < (x1 - x0) * (y1 - y0)) continue;
      for (int i : q.at) { taken[(size_t)i] = 1; blush.at.push_back(i); }
    }
    if (blush.at.empty()) continue;
    v[r].at.erase(std::remove_if(v[r].at.begin(), v[r].at.end(), [&](int i) { return taken[(size_t)i] != 0; }), v[r].at.end());
    v.push_back(std::move(blush));
    return;
  }
}

// The same thing drawn again and again is one: teeth, buttons, stripes, two eyes. Of one colour, and about as large and of
// about the same shape as another of them; an eyebrow and a pupil are both black, but are not each other's like. Scraps
// of one colour (the lights on a gold ornament) are one too, when there are many.
void join_repeats(std::vector<Region>& v, const std::vector<uint8_t>& px, int w, int h) {
  struct Look { float c[3] = {0, 0, 0}; float wide = 0, high = 0, n = 0; };
  std::vector<Look> looks;
  std::map<int, int> scraps;
  const float whole = (float)(w * h);
  for (const Region& r : v) {
    Look l;
    int x0 = w, y0 = h, x1 = 0, y1 = 0;
    for (int i : r.at) {
      for (size_t j = 0; j < 3; ++j) l.c[j] += (float)px[(size_t)i * 4 + j];
      x0 = std::min(x0, i % w); x1 = std::max(x1, i % w + 1); y0 = std::min(y0, i / w); y1 = std::max(y1, i / w + 1);
    }
    l.n = (float)r.at.size();
    for (float& q : l.c) q /= l.n;
    l.wide = (float)(x1 - x0); l.high = (float)(y1 - y0);
    scraps[r.group] += l.n < whole * kScrap;
    looks.push_back(l);
  }
  std::vector<int> root(v.size());
  for (size_t i = 0; i < v.size(); ++i) root[i] = (int)i;
  const auto top = [&](int i) { while (root[(size_t)i] != i) i = root[(size_t)i]; return i; };
  const auto near = [](float a, float b, float most) { return std::max(a, b) <= most * std::min(a, b) + 1.5f; };
  for (size_t a = 0; a < v.size(); ++a)
    for (size_t b = a + 1; b < v.size(); ++b) {
      const Look &x = looks[a], &y = looks[b];
      const bool same = v[a].group == v[b].group;
      const float off = unlike(x.c, y.c, 0.3f);
      const bool scrap = same && scraps[v[a].group] >= kScraps && std::max(x.n, y.n) < whole * kScrap;
      const auto shape = [&](float wide, float high) { return near(x.wide, y.wide, wide) && near(x.high, y.high, high); };
      const bool solid = near(x.n * 100 / (x.wide * x.high), y.n * 100 / (y.wide * y.high), 1.5f);
      const bool like = std::max(x.n, y.n) < whole * 0.16f && near(x.n, y.n, 2.4f) && solid && off < (same ? 24.0f : 18.0f) &&
                        (shape(1.7f, 1.7f) || shape(2.3f, 1.15f) || shape(1.15f, 2.3f));   // or two of a row that are one piece
      const bool twin = std::max(x.n, y.n) < whole * 0.3f && near(x.n, y.n, 1.2f) && shape(1.12f, 1.12f) && solid && off < 12;   // large: only its double
      if (scrap || like || twin) root[(size_t)top((int)b)] = top((int)a);
    }
  std::vector<Region> out;
  std::vector<int> to(v.size(), -1);
  for (size_t i = 0; i < v.size(); ++i) {
    int& at = to[(size_t)top((int)i)];
    if (at < 0) { at = (int)out.size(); out.push_back(std::move(v[i])); continue; }
    Region& r = out[(size_t)at];
    r.at.insert(r.at.end(), v[i].at.begin(), v[i].at.end());
    r.groups |= v[i].groups;
  }
  v = std::move(out);
}

// The fewest pixels a place has. CMPR's four by four pixels share two colours: a speck in them has none to be given.
int least_of(uint32_t format, int w, int h) { return std::max(format == CMPR ? 10 : 4, w * h / 250); }

PlaceMap split(const DatFile& f, const Surface& s) {
  PlaceMap m;
  std::vector<std::vector<uint8_t>> px;
  for (const Picture& p : s.pictures) {
    px.push_back(decode(f, p, palette_of(s, px.size())));
    PlaceMap::Sheet sh;
    sh.width = (int)p.width; sh.height = (int)p.height;
    sh.place.assign((size_t)(sh.width * sh.height), kNone);
    m.sheets.push_back(std::move(sh));
  }
  const auto colour = [&](size_t k, int i, float* c) { for (int j = 0; j < 3; ++j) c[j] = (float)px[k][(size_t)i * 4 + (size_t)j]; };
  // What no mesh shows (Surface::drawn) is as good as clear: nothing drawn there, whatever the picture has.
  const auto shown = [&](size_t k, size_t i) {
    if (!s.drawn) return true;
    const Picture &p0 = s.pictures[0], &p = s.pictures[k];
    const size_t at = p.width == p0.width && p.height == p0.height ? i : (i / p.width * p0.height / p.height) * p0.width + i % p.width * p0.width / p.width;
    return at >= s.drawn->size() || (*s.drawn)[at] != 0;
  };
  const auto dark = [](const float* c) { return lum(c) < kDark && std::max({c[0], c[1], c[2]}) < kDark * 1.7f; };
  // The colours all its pictures are drawn in. What is nearly black is one of its own.
  std::map<uint32_t, double> counted;
  for (size_t k = 0; k < px.size(); ++k)
    for (size_t i = 0; i * 4 < px[k].size(); ++i) {
      const uint8_t* p = &px[k][i * 4];
      const float c[3] = {(float)p[0], (float)p[1], (float)p[2]};
      if (p[3] >= 128 && shown(k, i) && !dark(c)) counted[(uint32_t)((p[0] & 0xF0) | 8) << 16 | (uint32_t)((p[1] & 0xF0) | 8) << 8 | (uint32_t)((p[2] & 0xF0) | 8)] += 1;
    }
  if (counted.size() > kCompared) {                     // each is compared with each: the ones there is most of
    std::vector<std::pair<double, uint32_t>> by;
    for (const auto& e : counted) by.push_back({e.second, e.first});
    std::stable_sort(by.begin(), by.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    for (size_t i = kCompared; i < by.size(); ++i) counted.erase(by[i].second);
  }
  std::vector<Cluster> cl = clusters(counted, kApart, kLight, kGroups);
  const uint8_t black = (uint8_t)cl.size();
  cl.push_back({{12, 12, 12}, 0});
  cl.push_back({{255, 120, 150}, 0});                   // a blush (find_blush)
  std::vector<std::vector<uint8_t>> group(px.size());
  std::map<uint32_t, uint8_t> known;
  for (size_t k = 0; k < px.size(); ++k) {
    group[k].assign(px[k].size() / 4, kNone);
    for (size_t i = 0; i < group[k].size(); ++i) {
      const uint8_t* p = &px[k][i * 4];
      if (p[3] < 128 || !shown(k, i)) continue;
      const uint32_t key = (uint32_t)p[0] << 16 | (uint32_t)p[1] << 8 | p[2];
      auto it = known.find(key);
      if (it == known.end()) {
        float c[3], best = 1e9f;
        colour(k, (int)i, c);
        uint8_t g = black;
        if (!dark(c)) for (size_t j = 0; j < black; ++j) { const float d = unlike(cl[j].c, c, kLight); if (d < best) { best = d; g = (uint8_t)j; } }
        it = known.emplace(key, g).first;
      }
      group[k][i] = it->second;
    }
  }
  // Each picture's regions; a small one is part of what it touches the most.
  std::vector<Region> all;
  for (size_t k = 0; k < px.size(); ++k) {
    const int w = m.sheets[k].width, h = m.sheets[k].height, least = least_of(s.pictures[k].format, w, h);
    std::vector<int> of;
    std::vector<Region> here;
    for (int round = 0; round < 6; ++round) {
      here = regions(group[k], w, h, (int)k, of);
      std::vector<int> order(here.size());
      for (size_t i = 0; i < order.size(); ++i) order[i] = (int)i;
      std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return here[(size_t)a].at.size() < here[(size_t)b].at.size(); });
      bool moved = false;
      for (int o : order) {
        const Region& r = here[(size_t)o];
        // A line a pixel wide is an edge's blend, and CMPR has no colour to spare for it.
        if ((int)r.at.size() >= least && !(s.pictures[k].format == CMPR && line(r, of, w, h))) continue;
        std::map<int, float> beside;
        for (int i : r.at) {
          const int x = i % w, y = i / w, next[4] = {x > 0 ? i - 1 : -1, x + 1 < w ? i + 1 : -1, y > 0 ? i - w : -1, y + 1 < h ? i + w : -1};
          for (int n : next) if (n >= 0 && group[k][(size_t)n] != kNone && group[k][(size_t)n] != r.group) beside[group[k][(size_t)n]] += 1.0f / (12.0f + unlike(cl[group[k][(size_t)n]].c, cl[(size_t)r.group].c, kLight));
        }
        int to = -1;
        float top = 0;
        for (const auto& e : beside) if (e.second > top) { top = e.second; to = e.first; }
        if (to < 0) continue;
        for (int i : r.at) group[k][(size_t)i] = (uint8_t)to;
        moved = true;
      }
      if (!moved) break;
    }
    here = regions(group[k], w, h, (int)k, of);
    if (here.size() > 400) {                            // noise, a lawn: one thing
      size_t top = 0;
      for (size_t i = 0; i < here.size(); ++i) if (here[i].at.size() > here[top].at.size()) top = i;
      for (uint8_t& g : group[k]) if (g != kNone) g = (uint8_t)here[top].group;
      here = regions(group[k], w, h, (int)k, of);
    }
    for (Region& r : here) r.groups = 1u << r.group;
    join_shades(here, of, px[k], w, h);
    find_blush(here, px[k], w, h, least, black + 1);
    join_repeats(here, px[k], w, h);
    all.insert(all.end(), std::make_move_iterator(here.begin()), std::make_move_iterator(here.end()));
  }
  // Into places, the largest first; the first picture's before the others', which go with what they lie over.
  std::vector<int> order(all.size());
  for (size_t i = 0; i < order.size(); ++i) order[i] = (int)i;
  std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
    const Region &x = all[(size_t)a], &y = all[(size_t)b];
    return x.sheet != y.sheet ? x.sheet < y.sheet : x.at.size() > y.at.size();
  });
  std::vector<int> group_of;
  std::vector<uint32_t> groups_of;
  for (int o : order) {
    Region& r = all[(size_t)o];
    PlaceMap::Sheet& sh = m.sheets[(size_t)r.sheet];
    const int least = least_of(s.pictures[(size_t)r.sheet].format, sh.width, sh.height);
    if (r.sheet > 0) {
      std::map<int, int> over;
      for (int i : r.at)
        for (int k = 0; k < r.sheet; ++k) {
          const PlaceMap::Sheet& b = m.sheets[(size_t)k];
          const uint8_t p = b.place[(size_t)((i / sh.width) * b.height / sh.height * b.width + (i % sh.width) * b.width / sh.width)];
          if (p != kNone && (groups_of[p] & r.groups)) ++over[p];
        }
      int top = 0;
      for (const auto& e : over) if (e.second > top) { top = e.second; r.place = e.first; }
    }
    if (r.place < 0 && ((int)r.at.size() < least || group_of.size() >= kPlacesMax)) {   // none of its own: with its colour's, else the most alike
      float best = 1e9f;
      for (size_t p = 0; p < group_of.size(); ++p) {
        const float d = (groups_of[p] & 1u << r.group) ? -1.0f : unlike(cl[(size_t)group_of[p]].c, cl[(size_t)r.group].c, kLight);
        if (d < best) { best = d; r.place = (int)p; }
      }
    }
    if (r.place < 0) { r.place = (int)group_of.size(); group_of.push_back(r.group); groups_of.push_back(0); }
    groups_of[(size_t)r.place] |= r.groups;
    for (int i : r.at) sh.place[(size_t)i] = (uint8_t)r.place;
  }
  // Stitches and rivets. Small things of another hue lying well inside a place (a thread's gold on denim, studs on
  // leather) were taken into it, each too small to be a place. Together they are something drawn: when a place holds
  // enough of them they are a place of their own. Not its lighter and darker shades (another hue is asked for), not ink,
  // and not the blends along its edge with another place (two pixels in from any other place). Not in a picture that
  // animates: an eye's lashes and gleams are its own places or its shading already.
  std::vector<size_t> details;
  if (s.pictures.size() == 1) {
    const size_t places_n = group_of.size();
    std::vector<std::array<double, 4>> mean(places_n, std::array<double, 4>{});
    for (size_t k = 0; k < m.sheets.size(); ++k)
      for (size_t i = 0; i < m.sheets[k].place.size(); ++i) {
        const uint8_t p = m.sheets[k].place[i];
        if (p == kNone || px[k][i * 4 + 3] < 128) continue;
        for (size_t j = 0; j < 3; ++j) mean[p][j] += px[k][i * 4 + j];
        mean[p][3] += 1;
      }
    struct Bits { size_t sheet; std::vector<int> at; };
    std::vector<std::vector<Bits>> found(places_n);
    std::vector<int> much(places_n, 0);
    for (size_t k = 0; k < m.sheets.size(); ++k) {
      const PlaceMap::Sheet& sh = m.sheets[k];
      const int w = sh.width, h = sh.height, least = least_of(s.pictures[k].format, w, h);
      std::vector<uint8_t> odd((size_t)(w * h), kNone);  // each such pixel: the place it lies in
      for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
          const int i = y * w + x;
          const uint8_t p = sh.place[(size_t)i];
          if (p == kNone || px[k][(size_t)i * 4 + 3] < 128 || mean[p][3] < 1) continue;
          float c[3], own[3];
          colour(k, i, c);
          for (size_t j = 0; j < 3; ++j) own[j] = (float)(mean[p][j] / mean[p][3]);
          if (dark(c) || unlike(c, own, 0) <= kDetail) continue;
          bool inside = true;
          for (int dy = -2; dy <= 2 && inside; ++dy)
            for (int dx = -2; dx <= 2 && inside; ++dx) {
              const int nx = x + dx, ny = y + dy;
              if (nx < 0 || ny < 0 || nx >= w || ny >= h) continue;
              const uint8_t q = sh.place[(size_t)(ny * w + nx)];
              inside = q == kNone || q == p;
            }
          if (inside) odd[(size_t)i] = p;
        }
      std::vector<int> of;
      for (Region& bit : regions(odd, w, h, (int)k, of)) {
        bool thin = true;                                // no three by three of it anywhere: a line, a dot
        for (int i : bit.at) {
          const int x = i % w, y = i / w;
          if (x < 1 || y < 1 || x + 1 >= w || y + 1 >= h) continue;
          bool solid = true;
          for (int d = 0; d < 9 && solid; ++d) solid = of[(size_t)(i + (d / 3 - 1) * w + d % 3 - 1)] == of[(size_t)i];
          if (solid) { thin = false; break; }
        }
        if (!(thin || (int)bit.at.size() < least) || (int)bit.at.size() * 40 > w * h) continue;
        much[(size_t)bit.group] += (int)bit.at.size();
        found[(size_t)bit.group].push_back({k, std::move(bit.at)});
      }
    }
    const int area = m.sheets.empty() ? 0 : m.sheets[0].width * m.sheets[0].height, enough = std::max(24, area / 600);
    for (size_t p = 0; p < places_n && group_of.size() < kPlacesMax; ++p) {
      if (much[p] < enough || ((int)found[p].size() < 3 && much[p] * 2 < enough * 5)) continue;
      const uint8_t q = (uint8_t)group_of.size();
      details.push_back(q);
      group_of.push_back(group_of[p]);
      groups_of.push_back(groups_of[p]);
      for (const Bits& b : found[p]) for (int i : b.at) m.sheets[b.sheet].place[(size_t)i] = q;
    }
  }
  // The clear pixels beside a place are its own: the console blends them in at the edge.
  for (PlaceMap::Sheet& sh : m.sheets) {
    std::vector<int> edge;
    for (int i = 0; i < (int)sh.place.size(); ++i) if (sh.place[(size_t)i] != kNone) edge.push_back(i);
    if (edge.size() == sh.place.size()) continue;
    for (size_t q = 0; q < edge.size(); ++q) {
      const int i = edge[q], x = i % sh.width, y = i / sh.width, next[4] = {x > 0 ? i - 1 : -1, x + 1 < sh.width ? i + 1 : -1, y > 0 ? i - sh.width : -1, y + 1 < sh.height ? i + sh.width : -1};
      for (int n : next) if (n >= 0 && sh.place[(size_t)n] == kNone) { sh.place[(size_t)n] = sh.place[(size_t)i]; edge.push_back(n); }
    }
  }
  // Their colours (lit, not the average with the shadows), and a pixel deep inside each.
  m.places.resize(group_of.size());
  for (size_t q : details) m.places[q].detail = true;
  std::vector<std::array<double, 4>> sum(group_of.size(), std::array<double, 4>{});
  std::vector<int> deepest(group_of.size(), 0);
  for (size_t k = 0; k < m.sheets.size(); ++k) {
    const PlaceMap::Sheet& sh = m.sheets[k];
    const int w = sh.width, h = sh.height;
    std::vector<uint16_t> deep(sh.place.size(), 0);     // to the nearest other place: down and right, then up and left
    const auto same = [&](int i, int n) { return n >= 0 && sh.place[(size_t)n] == sh.place[(size_t)i]; };
    for (int i = 0; i < w * h; ++i) deep[(size_t)i] = (uint16_t)(1 + std::min(i % w && same(i, i - 1) ? deep[(size_t)i - 1] : 0, i >= w && same(i, i - w) ? deep[(size_t)(i - w)] : 0));
    for (int i = w * h - 1; i >= 0; --i) deep[(size_t)i] = std::min<uint16_t>(deep[(size_t)i], (uint16_t)(1 + std::min((i + 1) % w && same(i, i + 1) ? deep[(size_t)i + 1] : 0, i + w < w * h && same(i, i + w) ? deep[(size_t)(i + w)] : 0)));
    for (int i = 0; i < w * h; ++i) {
      const uint8_t p = sh.place[(size_t)i];
      if (p == kNone || px[k][(size_t)i * 4 + 3] < 128 || !shown(k, (size_t)i)) continue;
      PlaceMap::Spot& spot = m.places[p];
      ++spot.pixels;
      float c[3];
      colour(k, i, c);
      const double weight = 0.25 + lum(c) / 255.0;
      for (int j = 0; j < 3; ++j) sum[p][(size_t)j] += c[j] * weight;
      sum[p][3] += weight;
      if (deep[(size_t)i] > deepest[p] && (deepest[p] == 0 || spot.picture == (int)k)) { deepest[p] = deep[(size_t)i]; spot.picture = (int)k; spot.x = i % w; spot.y = i / w; }
    }
  }
  for (size_t p = 0; p < m.places.size(); ++p)
    if (sum[p][3] > 0) m.places[p].colour = {to8((float)(sum[p][0] / sum[p][3])), to8((float)(sum[p][1] / sum[p][3])), to8((float)(sum[p][2] / sum[p][3]))};
  return m;
}

// Nothing is drawn on it: every place is the largest one's hue, lighter or darker (a cap's red and its shadow), or all are
// greys not far apart. Then it is one thing, whatever edges its light has. An outline or a pupil (nearly black, without
// a hue) is something drawn, and so is a grey on a colour.
bool one_colour(const PlaceMap& m) {
  if (m.places.size() < 2) return false;
  const auto rgb = [](Rgb c, float* o) { o[0] = c.r; o[1] = c.g; o[2] = c.b; };
  const auto strong = [](const float* c) { return std::max({c[0], c[1], c[2]}) - std::min({c[0], c[1], c[2]}); };
  float a[3];
  rgb(m.places[0].colour, a);
  const float la = lum(a), sa = strong(a);
  for (size_t p = 1; p < m.places.size(); ++p) {
    float b[3];
    rgb(m.places[p].colour, b);
    const float lb = lum(b), sb = strong(b);
    if (sa <= kTinted) {                                // greys, or nearly
      if (sb > kTinted + 8 || std::abs(la - lb) > kGreys || (std::min(la, lb) < kDark && std::max(la, lb) > 2 * kDark)) return false;
      continue;
    }
    if (sb < kFaint) return false;                      // a grey, a black, a white on the colour
    double dot = 0, na = 0, nb = 0;
    for (size_t j = 0; j < 3; ++j) { dot += (a[j] - la) * (b[j] - lb); na += (a[j] - la) * (a[j] - la); nb += (b[j] - lb) * (b[j] - lb); }
    if (dot < kNearHue * std::sqrt(na * nb)) return false;
    // As strong for its light: teeth in a mouth, white laces on a red shoe are pale beside it, and drawn.
    const float ta = sa / (la + 40), tb = sb / (lb + 40);
    if (std::max(ta, tb) > kPale * std::min(ta, tb)) return false;
  }
  return true;
}

PlaceMap make(const DatFile& f, const Surface& s) {
  PlaceMap m = split(f, s);
  if (!one_colour(m)) return m;
  PlaceMap::Spot all = m.places[0];
  all.pixels = 0;
  for (const PlaceMap::Spot& q : m.places) all.pixels += q.pixels;
  for (PlaceMap::Sheet& sh : m.sheets) for (uint8_t& q : sh.place) if (q != kNone) q = 0;
  m.places.assign(1, all);
  return m;
}

// ---------------------------------------------------------------- writing
uint16_t be16(const uint8_t* p) { return (uint16_t)(p[0] << 8 | p[1]); }
void put16(uint8_t* p, uint16_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
Rgb from565(uint16_t v) { const int r = v >> 11, g = v >> 5 & 63, b = v & 31; return {(uint8_t)(r << 3 | r >> 2), (uint8_t)(g << 2 | g >> 4), (uint8_t)(b << 3 | b >> 2)}; }
uint16_t to565(Rgb c) { return (uint16_t)((c.r * 31 + 127) / 255 << 11 | (c.g * 63 + 127) / 255 << 5 | (c.b * 31 + 127) / 255); }
uint16_t recoloured(uint16_t v, bool with_clear, Recolour& rc) {   // a 16-bit texel or palette entry
  if (!with_clear) return rc.rgb565(v);
  if (v & 0x8000) {
    const int r = v >> 10 & 31, g = v >> 5 & 31, b = v & 31;
    const Rgb was{(uint8_t)(r << 3 | r >> 2), (uint8_t)(g << 3 | g >> 2), (uint8_t)(b << 3 | b >> 2)}, c = rc(was);
    return c == was ? v : (uint16_t)(0x8000 | (c.r * 31 + 127) / 255 << 10 | (c.g * 31 + 127) / 255 << 5 | (c.b * 31 + 127) / 255);
  }
  const Rgb was{(uint8_t)((v >> 8 & 15) * 17), (uint8_t)((v >> 4 & 15) * 17), (uint8_t)((v & 15) * 17)}, c = rc(was);
  return c == was ? v : (uint16_t)((v & 0x7000) | (c.r + 8) / 17 << 8 | (c.g + 8) / 17 << 4 | (c.b + 8) / 17);
}

// Four by four pixels as CMPR has them, from what they should be: every two of its colours tried as the ends.
void pack(uint8_t* b, const Rgb* want, const bool* clear, bool four) {
  int best = 1 << 30;
  uint8_t out[8] = {};
  std::vector<uint16_t> ends;
  for (int i = 0; i < 16; ++i) if (!clear[i]) { const uint16_t v = to565(want[i]); if (std::find(ends.begin(), ends.end(), v) == ends.end()) ends.push_back(v); }
  if (ends.empty()) return;
  for (size_t p = 0; p < ends.size(); ++p)
    for (size_t q = p; q < ends.size(); ++q) {
      const uint16_t hi = std::max(ends[p], ends[q]), lo = std::min(ends[p], ends[q]), c0 = four ? hi : lo, c1 = four ? lo : hi;
      const bool is_four = c0 > c1;
      const Rgb x = from565(c0), y = from565(c1);
      const auto mix = [&](int m, int n, int d) { return Rgb{(uint8_t)((x.r * m + y.r * n) / d), (uint8_t)((x.g * m + y.g * n) / d), (uint8_t)((x.b * m + y.b * n) / d)}; };
      const Rgb c[4] = {x, y, is_four ? mix(2, 1, 3) : mix(1, 1, 2), mix(1, 2, 3)};
      int off = 0;
      uint8_t bits[4] = {};
      for (int i = 0; i < 16 && off < best; ++i) {
        int k = 3;
        if (!clear[i]) {
          int near = 1 << 30;
          for (int j = 0; j < (is_four ? 4 : 3); ++j) { const int r = c[j].r - want[i].r, g = c[j].g - want[i].g, u = c[j].b - want[i].b, d = 3 * r * r + 6 * g * g + u * u; if (d < near) { near = d; k = j; } }
          off += near;
        }
        bits[i / 4] |= (uint8_t)(k << (6 - 2 * (i % 4)));
      }
      if (off < best) { best = off; put16(out, c0); put16(out + 2, c1); std::memcpy(out + 4, bits, 4); }
    }
  std::memcpy(b, out, 8);
}

}  // namespace

int PlaceMap::at(int picture, int x, int y) const {
  if (picture < 0 || picture >= (int)sheets.size()) return -1;
  const Sheet& s = sheets[(size_t)picture];
  if (x < 0 || y < 0 || x >= s.width || y >= s.height) return -1;
  const uint8_t p = s.place[(size_t)(y * s.width + x)];
  return p == kNone ? -1 : p;
}

std::shared_ptr<const PlaceMap> places_of(const DatFile& f, const Surface& s) {
  static std::mutex mutex;
  static std::map<uint64_t, std::pair<std::shared_ptr<const PlaceMap>, uint64_t>> kept;
  static uint64_t clock = 0;
  if (!can(s)) return std::make_shared<PlaceMap>();
  uint64_t key = 1469598103934665603ull;
  const auto take = [&](uint32_t at, uint32_t n) { if (const uint8_t* b = f.bytes(at, n)) for (uint32_t i = 0; i < n; ++i) key = (key ^ b[i]) * 1099511628211ull; };
  for (const Picture& p : s.pictures) { key = (key ^ (p.width << 16 | p.height)) * 1099511628211ull; key = (key ^ p.format) * 1099511628211ull; take(p.at, picture_bytes(p.width, p.height, p.format)); }
  for (const Palette& p : s.palettes) take(p.at, p.entries * 2);
  if (s.drawn) for (uint8_t b : *s.drawn) key = (key ^ b) * 1099511628211ull;
  {
    std::lock_guard<std::mutex> lock(mutex);
    const auto it = kept.find(key);
    if (it != kept.end()) { it->second.second = ++clock; return it->second.first; }
  }
  auto m = std::make_shared<const PlaceMap>(make(f, s));
  std::lock_guard<std::mutex> lock(mutex);
  if (kept.size() >= 96) {
    auto old = kept.begin();
    for (auto it = kept.begin(); it != kept.end(); ++it) if (it->second.second < old->second.second) old = it;
    kept.erase(old);
  }
  kept[key] = {m, ++clock};
  return m;
}

std::vector<Rgb> place_colours(const PlaceMap& m, const std::vector<Place>* places, const std::vector<Change>* colours) {
  const Recolour rc(colours ? *colours : std::vector<Change>{});
  std::vector<Rgb> out;
  for (const PlaceMap::Spot& p : m.places) out.push_back(rc(p.colour));
  if (places) for (const Place& p : *places) if (const int k = m.at(p.picture, p.x, p.y); k >= 0) out[(size_t)k] = p.to;
  return out;
}

bool place_bytes(const DatFile& f, const Surface& s, const std::vector<Change>* colours, const std::vector<Place>& places, std::vector<Write>& out) {
  const std::shared_ptr<const PlaceMap> m = places_of(f, s);
  if (m->places.empty()) return false;
  // The way each place's pixels go: 0 with the rest, else one of its own.
  std::vector<Recolour> ways{Recolour(colours ? *colours : std::vector<Change>{})};
  std::vector<uint8_t> way(256, 0);
  for (const Place& p : places)
    if (const int k = m->at(p.picture, p.x, p.y); k >= 0) { way[(size_t)k] = (uint8_t)ways.size(); ways.push_back(Recolour(p.to == m->places[(size_t)k].colour ? std::vector<Change>{} : std::vector<Change>{{m->places[(size_t)k].colour, p.to}})); }
  if (ways.size() == 1) return false;
  const auto copy = [&](uint32_t at, uint32_t n) { const uint8_t* b = f.bytes(at, n); return b ? std::vector<uint8_t>(b, b + n) : std::vector<uint8_t>(); };

  // Every texel of a picture, its smaller copies' too: where its bits are, and which way it goes.
  const auto texels = [&](size_t picture, const auto& tile) {
    const Picture& p = s.pictures[picture];
    const PlaceMap::Sheet& sh = m->sheets[picture];
    const uint32_t bw = p.format == CI4 || p.format == CMPR || p.format == CI8 ? 8 : 4, bh = p.format == CI4 || p.format == CMPR ? 8 : 4, size = p.format == RGBA8 ? 64 : 32;
    uint32_t at = 0;
    for (uint32_t w = p.width, h = p.height; at < p.bytes; w = std::max(1u, w / 2), h = std::max(1u, h / 2)) {
      for (uint32_t ty = 0; ty < h; ty += bh)
        for (uint32_t tx = 0; tx < w && at + size <= p.bytes; tx += bw, at += size)
          tile(at, [&, w, h, tx, ty](uint32_t x, uint32_t y) {
            const uint32_t px = std::min(tx + x, w - 1), py = std::min(ty + y, h - 1);
            const uint8_t k = sh.place[(size_t)(((py * 2 + 1) * p.height / (h * 2)) * p.width + (px * 2 + 1) * p.width / (w * 2))];
            return k == kNone ? (uint8_t)0 : way[k];
          });
      if (w == 1 && h == 1) break;
    }
  };

  // Indexed pictures: an index two ways use becomes two. Past the palette's end the most alike join.
  for (const Palette& pal : s.palettes) {
    if (pal.format == 0) continue;
    std::map<uint32_t, double> used;                    // index | way << 16: how many texels
    std::vector<std::vector<uint8_t>> bytes(s.pictures.size());
    const auto each = [&](size_t i, const auto& f2) {
      const bool half = s.pictures[i].format == CI4;
      texels(i, [&](uint32_t at, const auto& where) {
        for (uint32_t k = 0; k < (half ? 64u : 32u); ++k) {
          uint8_t& b = bytes[i][half ? at + k / 2 : at + k];
          const int shift = half && !(k & 1) ? 4 : 0;
          const uint32_t v = half ? b >> shift & 15u : b;
          const uint32_t to = f2(v, where(k % 8, k / 8));
          b = half ? (uint8_t)((b & ~(15 << shift)) | (to & 15) << shift) : (uint8_t)to;
        }
      });
    };
    bool small = false;
    for (size_t i = 0; i < s.pictures.size(); ++i) {
      if ((s.pictures[i].format != CI4 && s.pictures[i].format != CI8) || palette_of(s, i) != &pal) continue;
      small |= s.pictures[i].format == CI4;
      bytes[i] = copy(s.pictures[i].at, s.pictures[i].bytes);
      if (bytes[i].empty()) return false;
      each(i, [&](uint32_t v, uint8_t w) { used[v | (uint32_t)w << 16] += 1; return v; });
    }
    const uint32_t room = std::min<uint32_t>(small ? 16 : 256, pal.entries);
    struct Entry { std::vector<uint32_t> keys; uint32_t key; double n; uint16_t v; };
    std::vector<Entry> list;
    std::map<uint32_t, double> way_n;                   // a small place's colours count as a large one's nearly do
    double total = 0;
    for (const auto& e : used) { way_n[e.first >> 16] += e.second; total += e.second; }
    for (const auto& e : used) {
      const uint32_t index = e.first & 0xFFFF;
      list.push_back({{e.first}, e.first, e.second * std::pow(total / way_n[e.first >> 16], 0.8), index < pal.entries ? recoloured(f.u16(pal.at + 2 * index), pal.format == 2, ways[e.first >> 16]) : (uint16_t)0});
    }
    const auto far = [&](uint16_t a, uint16_t b) {
      Rgb x, y;
      double clear = 0;
      if (pal.format == 1) { x = from565(a); y = from565(b); }
      else {
        const auto open = [](uint16_t v, Rgb& c) { if (v & 0x8000) { const int r = v >> 10 & 31, g = v >> 5 & 31, u = v & 31; c = {(uint8_t)(r << 3 | r >> 2), (uint8_t)(g << 3 | g >> 2), (uint8_t)(u << 3 | u >> 2)}; return 7; } c = {(uint8_t)((v >> 8 & 15) * 17), (uint8_t)((v >> 4 & 15) * 17), (uint8_t)((v & 15) * 17)}; return (int)(v >> 12 & 7); };
        const int p = open(a, x), q = open(b, y);
        clear = (p - q) * 9000.0;                        // how clear a texel is never changes for a colour
      }
      const double r = x.r - y.r, g = x.g - y.g, u = x.b - y.b;
      return 3 * r * r + 6 * g * g + u * u + 10 * clear * clear;
    };
    // Each one's nearest is kept, and found again only when that one goes.
    if (list.size() > room) {
      struct Near { double d = 1e300; size_t k = 0; };
      std::vector<Near> near(list.size());
      std::vector<uint8_t> gone(list.size(), 0);
      const auto cost = [&](size_t i, size_t k) { return (far(list[i].v, list[k].v) + 1e-6) * std::min(list[i].n, list[k].n); };
      const auto look = [&](size_t i) { near[i] = Near(); for (size_t k = 0; k < list.size(); ++k) if (k != i && !gone[k]) { const double d = cost(i, k); if (d < near[i].d) near[i] = {d, k}; } };
      for (size_t i = 0; i < list.size(); ++i) look(i);
      for (size_t left = list.size(); left > room; --left) {
        size_t p = 0;
        double best = 1e301;
        for (size_t i = 0; i < list.size(); ++i) if (!gone[i] && near[i].d < best) { best = near[i].d; p = i; }
        const size_t q = near[p].k;
        if (list[p].n < list[q].n) { list[p].key = list[q].key; list[p].v = list[q].v; }
        list[p].n += list[q].n;
        list[p].keys.insert(list[p].keys.end(), list[q].keys.begin(), list[q].keys.end());
        gone[q] = 1;
        look(p);
        for (size_t i = 0; i < list.size(); ++i) {
          if (gone[i] || i == p) continue;
          if (near[i].k == p || near[i].k == q) look(i);
          else if (const double d = cost(i, p); d < near[i].d) near[i] = {d, p};
        }
      }
      std::vector<Entry> kept;
      for (size_t i = 0; i < list.size(); ++i) if (!gone[i]) kept.push_back(std::move(list[i]));
      list = std::move(kept);
    }
    // An index keeps its place where it can: fewer bytes change.
    std::vector<int> owner(room, -1);
    std::vector<int> slot(list.size(), -1);
    for (int round = 0; round < 2; ++round)
      for (size_t i = 0; i < list.size(); ++i) {
        if (slot[i] >= 0) continue;
        const uint32_t own = list[i].key & 0xFFFF;
        if (!round) { if (own < room && owner[own] < 0) { owner[own] = (int)i; slot[i] = (int)own; } continue; }
        for (uint32_t k = 0; k < room; ++k) if (owner[k] < 0) { owner[k] = (int)i; slot[i] = (int)k; break; }
      }
    std::map<uint32_t, uint32_t> to;
    for (size_t i = 0; i < list.size(); ++i) for (uint32_t k : list[i].keys) to[k] = (uint32_t)slot[i];
    std::vector<uint8_t> b = copy(pal.at, pal.entries * 2);
    for (uint32_t i = 0; i < pal.entries; ++i) {
      const int o = i < room ? owner[i] : -1;
      const uint32_t from = o >= 0 ? list[(size_t)o].key & 0xFFFF : i;
      if (from < pal.entries) put16(&b[i * 2], recoloured(f.u16(pal.at + 2 * from), pal.format == 2, ways[o >= 0 ? list[(size_t)o].key >> 16 : 0]));
    }
    out.push_back({pal.at, std::move(b)});
    for (size_t i = 0; i < s.pictures.size(); ++i) {
      if (bytes[i].empty()) continue;
      each(i, [&](uint32_t v, uint8_t w) { const auto it = to.find(v | (uint32_t)w << 16); return it == to.end() ? v : it->second; });
      out.push_back({s.pictures[i].at, std::move(bytes[i])});
    }
  }

  for (size_t i = 0; i < s.pictures.size(); ++i) {
    const Picture& p = s.pictures[i];
    if (p.format == CI4 || p.format == CI8) continue;
    std::vector<uint8_t> b = copy(p.at, p.bytes);
    if (b.empty()) continue;
    texels(i, [&](uint32_t at, const auto& where) {
      if (p.format == RGB565 || p.format == RGB5A3)
        for (uint32_t k = 0; k < 16; ++k) put16(&b[at + 2 * k], recoloured(be16(&b[at + 2 * k]), p.format == RGB5A3, ways[where(k % 4, k / 4)]));
      else if (p.format == RGBA8)
        for (uint32_t k = 0; k < 16; ++k) {
          uint8_t *ar = &b[at + 2 * k], *gb = &b[at + 32 + 2 * k];
          const Rgb c = ways[where(k % 4, k / 4)]({ar[1], gb[0], gb[1]});
          ar[1] = c.r; gb[0] = c.g; gb[1] = c.b;
        }
      else
        for (uint32_t q = 0; q < 4; ++q) {              // CMPR: four blocks of four by four
          uint8_t* d = &b[at + 8 * q];
          uint8_t w[16];
          bool one = true;
          for (uint32_t k = 0; k < 16; ++k) { w[k] = where((q & 1) * 4 + k % 4, (q >> 1) * 4 + k / 4); one &= w[k] == w[0]; }
          if (one) { recolour_block(d, ways[w[0]]); continue; }
          const uint16_t c0 = be16(d), c1 = be16(d + 2);
          const Rgb x = from565(c0), y = from565(c1);
          const auto mix = [&](int m1, int n, int v) { return Rgb{(uint8_t)((x.r * m1 + y.r * n) / v), (uint8_t)((x.g * m1 + y.g * n) / v), (uint8_t)((x.b * m1 + y.b * n) / v)}; };
          const Rgb c[4] = {x, y, c0 > c1 ? mix(2, 1, 3) : mix(1, 1, 2), c0 > c1 ? mix(1, 2, 3) : mix(1, 1, 2)};
          Rgb want[16];
          bool clear[16], any = false, same = true;
          for (int k = 0; k < 16; ++k) {
            const int v = d[4 + k / 4] >> (6 - 2 * (k % 4)) & 3;
            clear[k] = c0 <= c1 && v == 3;
            any |= clear[k];
            want[k] = ways[w[k]](c[v]);
            same &= clear[k] || want[k] == c[v];
          }
          if (!same) pack(d, want, clear, !any);
        }
    });
    out.push_back({p.at, std::move(b)});
  }
  return true;
}

}  // namespace cosmetics
