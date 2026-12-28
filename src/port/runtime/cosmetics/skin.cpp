// Cosmetics, module skin (skin.h).
// SPDX-License-Identifier: GPL-2.0-or-later
#include "skin.h"
#include "places.h"

#include <unordered_map>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cctype>
#include <cstring>
#include <set>

#include <nlohmann/json.hpp>

namespace cosmetics {
namespace {
enum : uint32_t { I4 = 0, I8 = 1, IA4 = 2, IA8 = 3, RGB565 = 4, RGB5A3 = 5, RGBA8 = 6, CI4 = 8, CI8 = 9, CI14 = 10, CMPR = 14 };
bool indexed(uint32_t f) { return f == CI4 || f == CI8 || f == CI14; }
bool grey(uint32_t f) { return f == I4 || f == I8 || f == IA4 || f == IA8; }

uint32_t level_bytes(uint32_t w, uint32_t h, uint32_t f) {
  uint32_t bw = 4, bh = 4, size = 32;
  if (f == I4 || f == CI4 || f == CMPR) { bw = 8; bh = 8; }
  else if (f == I8 || f == IA4 || f == CI8) { bw = 8; bh = 4; }
  else if (f == RGBA8) size = 64;
  return ((w + bw - 1) / bw) * ((h + bh - 1) / bh) * size;
}

// HSD_ImageDesc: texels, width, height, format, mipmap flag, least and most detailed level.
bool read_picture(const DatFile& f, uint32_t desc, Picture& out) {
  uint32_t data = 0;
  if (!f.pointer(desc, &data)) return false;
  Picture p;
  p.at = data;
  p.width = f.u16(desc + 4);
  p.height = f.u16(desc + 6);
  p.format = f.u32(desc + 8);
  if (!p.width || !p.height || p.width > 1024 || p.height > 1024 || !(p.format <= RGBA8 || indexed(p.format) || p.format == CMPR)) return false;
  uint32_t levels = 1;
  if (f.u32(desc + 0xC)) {
    float most = 0;
    const uint32_t w = f.u32(desc + 0x14);
    std::memcpy(&most, &w, 4);
    if (most > 0 && most < 11) levels += (uint32_t)most;
  }
  uint32_t w = p.width, h = p.height;
  for (uint32_t i = 0; i < levels; ++i) {
    const uint32_t n = level_bytes(w, h, p.format);
    if (!f.bytes(p.at, p.bytes + n)) break;
    p.bytes += n;
    if (w == 1 && h == 1) break;
    w = std::max(1u, w / 2); h = std::max(1u, h / 2);
  }
  if (!p.bytes) return false;
  out = p;
  return true;
}
bool read_palette(const DatFile& f, uint32_t desc, Palette& out) {
  uint32_t data = 0;
  if (!f.pointer(desc, &data)) return false;
  Palette p{data, f.u32(desc + 4), f.u16(desc + 0xC)};
  if (!p.entries || p.format > 2 || !f.bytes(p.at, p.entries * 2)) return false;
  out = p;
  return true;
}
void add(std::vector<Picture>& v, const Picture& p) { for (const Picture& q : v) if (q.at == p.at) return; v.push_back(p); }
void add(std::vector<Palette>& v, const Palette& p) { for (const Palette& q : v) if (q.at == p.at) return; v.push_back(p); }

constexpr uint32_t kSpline = 0x4000, kPtcl = 0x20, kInstance = 0x1000;   // JOBJ_*: what +0x10 is then

// Walks a joint tree as HsdModel does (same mesh numbers), its material animations beside it, collecting surfaces.
// ---- an animation's keys (HSD_FObj's stream: an opcode with how many keys follow, then each key's value, its slope
// when the opcode has one, and how long until the next; values little end first, a float or a whole number over 2^n)
uint32_t key_size(uint8_t form) { return (form & 0xE0) == 0 ? 4 : (form & 0xE0) == 0x20 || (form & 0xE0) == 0x40 ? 2 : 1; }
float key_get(const uint8_t* p, uint8_t form) {
  if ((form & 0xE0) == 0) { const uint32_t u = (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; float v; std::memcpy(&v, &u, 4); return std::isfinite(v) ? v : 0.0f; }
  const float over = (float)(1u << (form & 0x1F));
  switch (form & 0xE0) {
    case 0x60: return (float)(int8_t)p[0] / over;
    case 0x80: return (float)p[0] / over;
    case 0x20: return (float)(int16_t)((uint16_t)p[1] << 8 | p[0]) / over;
    default: return (float)((uint16_t)p[1] << 8 | p[0]) / over;
  }
}
void key_put(uint8_t* p, uint8_t form, float v) {
  if ((form & 0xE0) == 0) { uint32_t u; std::memcpy(&u, &v, 4); p[0] = (uint8_t)u; p[1] = (uint8_t)(u >> 8); p[2] = (uint8_t)(u >> 16); p[3] = (uint8_t)(u >> 24); return; }
  const float n = std::round(v * (float)(1u << (form & 0x1F)));
  switch (form & 0xE0) {
    case 0x60: p[0] = (uint8_t)(int8_t)std::clamp(n, -128.0f, 127.0f); break;
    case 0x80: p[0] = (uint8_t)std::clamp(n, 0.0f, 255.0f); break;
    case 0x20: { const int16_t w = (int16_t)std::clamp(n, -32768.0f, 32767.0f); p[0] = (uint8_t)w; p[1] = (uint8_t)((uint16_t)w >> 8); break; }
    default: { const uint16_t w = (uint16_t)std::clamp(n, 0.0f, 65535.0f); p[0] = (uint8_t)w; p[1] = (uint8_t)(w >> 8); break; }
  }
}
// Where a track's keys' values are. False: a stream this can't follow.
bool track_keys(const DatFile& f, uint32_t data, uint32_t length, uint8_t value_form, uint8_t slope_form, std::vector<uint32_t>& out, std::vector<uint32_t>& times) {
  const uint8_t* b = f.bytes(data, length);
  if (!b || length > (1u << 20)) return false;
  uint32_t at = 0, now = 0;
  const auto packed = [&](bool first) {                 // a count: three bits of the opcode's byte, then seven a byte
    uint32_t n = 0;
    int shift = 0;
    if (first) { const uint8_t d = b[at++]; n = (d >> 4) & 7; shift = 3; if (!(d & 0x80)) return n; }
    while (at < length) { const uint8_t d = b[at++]; n |= (uint32_t)(d & 0x7F) << shift; shift += 7; if (!(d & 0x80)) break; }
    return n;
  };
  while (at < length && out.size() < 4096) {
    const uint8_t op = b[at] & 0xF;
    const uint32_t n = packed(true) + 1;
    if (op == 0 || op > 6) return !out.empty();          // (the end's padding)
    for (uint32_t k = 0; k < n && at < length; ++k) {
      if (op != 5) { if (at + key_size(value_form) > length) return false; out.push_back(data + at); times.push_back(now); at += key_size(value_form); }
      if (op == 4 || op == 5) at += key_size(slope_form);
      if (op != 5) now += packed(false);                 // how long until the next
    }
  }
  return !out.empty();
}

// A Keys surface's channel at a frame: between the two keys around it (as a straight line: near enough for a colour).
float keys_at(const DatFile& f, const Surface& s, int k, uint32_t frame) {
  const std::vector<uint32_t>& at = s.keys[k];
  const std::vector<uint32_t>& time = s.key_time[k];
  const auto value = [&](size_t i) { const uint8_t* b = f.bytes(at[i], key_size(s.key_form[k])); return b ? std::clamp(key_get(b, s.key_form[k]), 0.0f, 1.0f) : 0.0f; };
  if (at.empty() || time.size() != at.size()) return 0.0f;
  size_t after = 0;
  while (after < at.size() && time[after] < frame) ++after;
  if (after == 0) return value(0);
  if (after == at.size()) return value(at.size() - 1);
  if (time[after] == frame || time[after] == time[after - 1]) return value(after);
  const float t = (float)(frame - time[after - 1]) / (float)(time[after] - time[after - 1]);
  return value(after - 1) + (value(after) - value(after - 1)) * t;
}
Rgb keys_colour(const DatFile& f, const Surface& s, uint32_t frame) {
  uint8_t c[3];
  for (int k = 0; k < 3; ++k) c[k] = (uint8_t)(keys_at(f, s, k, frame) * 255.0f + 0.5f);
  return {c[0], c[1], c[2]};
}

Rgb vertex_get(const uint8_t* p, uint32_t comp);
uint32_t vertex_size(uint32_t comp);
struct Walk {
  const DatFile& f;
  Part& part;
  int joints = 0, meshes = 0;
  int left = 200000;
  bool own_stages = false;
  std::vector<uint32_t> places;                          // each joint's offset
  std::map<uint32_t, std::map<uint32_t, float>> votes;   // surface -> joint's offset -> how much of it follows that joint

  Surface& surface(Surface::Kind kind, uint32_t at, int mesh, int joint) {
    if (voted.empty()) votes[at][places[(size_t)joint]] += 1;
    else for (const auto& v : voted) votes[at][v.first] += v.second;
    for (Surface& s : part.surfaces)
      if (s.kind == kind && s.at == at) {
        if (std::find(s.meshes.begin(), s.meshes.end(), mesh) == s.meshes.end()) s.meshes.push_back(mesh);
        return s;
      }
    Surface s;
    s.kind = kind; s.at = at; s.joint = joint; s.meshes.push_back(mesh);
    part.surfaces.push_back(s);
    return part.surfaces.back();
  }

  // The joints a mesh's skinned polygons follow (POBJ_ENVELOPE: lists of joints and weights).
  std::map<uint32_t, float> voted;
  void read_votes(uint32_t pobj) {
    voted.clear();
    for (bool more = true; more && left-- > 0; more = f.pointer(pobj + 4, &pobj)) {
      uint32_t lists = 0, list = 0, j = 0;
      if ((f.u16(pobj + 0xC) & 0x3000) != 0x2000 || !f.pointer(pobj + 0x14, &lists)) continue;
      for (uint32_t k = 0; k < 64 && f.pointer(lists + 4 * k, &list); ++k)
        for (uint32_t n = 0; n < 16 && f.pointer(list + 8 * n, &j); ++n) {
          float w = 0;
          const uint32_t v = f.u32(list + 8 * n + 4);
          std::memcpy(&w, &v, 4);
          if (w > 0 && w <= 1.001f) voted[j] += w;
        }
    }
  }
  void settle() {
    std::map<uint32_t, int> index;
    for (size_t i = 0; i < places.size(); ++i) index[places[i]] = (int)i;
    for (Surface& s : part.surfaces) {
      float most = 0;
      for (const auto& v : votes[s.at]) if (v.second > most && index.count(v.first)) { most = v.second; s.joint = index[v.first]; }
    }
  }

  // `anims`: the material animation trees going with this joint (an article has one for each state).
  void joint(uint32_t at, std::vector<uint32_t> anims, int depth) {
    while (left-- > 0) {
      const int index = joints++;
      places.push_back(at);
      const uint32_t flags = f.u32(at + 4);
      uint32_t p = 0;
      if (!(flags & (kSpline | kPtcl | kInstance)) && f.pointer(at + 0x10, &p)) {
        std::vector<uint32_t> mats;
        for (uint32_t a : anims) { uint32_t m = 0; mats.push_back(f.pointer(a + 8, &m) ? m : 0xFFFFFFFFu); }
        mesh(p, mats, index);
      }
      auto follow = [&](uint32_t where) {
        std::vector<uint32_t> out;
        for (uint32_t a : anims) { uint32_t n = 0; if (f.pointer(a + where, &n)) out.push_back(n); }
        return out;
      };
      if (f.pointer(at + 8, &p) && depth < 256) joint(p, follow(0), depth + 1);
      if (!f.pointer(at + 0xC, &p)) return;
      anims = follow(4);
      at = p;
    }
  }

  // A colour an animation moves through: the three tracks of an AObj (HSD_FObjDesc: next, length, start, type, the
  // value's form, the slope's, data) whose types are `red` and the two after it. All three, key for key, or none.
  void keys(uint32_t aobj, uint8_t red, int mesh, int joint) {
    uint32_t fo = 0;
    if (!aobj || !f.pointer(aobj + 8, &fo)) return;
    std::vector<uint32_t> at[3], time[3];
    uint8_t form[3] = {0, 0, 0};
    for (int guard = 0; guard < 64; ++guard) {
      const uint8_t* h = f.bytes(fo + 0xC, 3);
      uint32_t data = 0;
      if (h && h[0] >= red && h[0] < red + 3 && at[h[0] - red].empty() && f.pointer(fo + 0x10, &data)) {
        const int k = h[0] - red;
        if (!track_keys(f, data, f.u32(fo + 4), h[1], h[2], at[k], time[k])) { at[k].clear(); time[k].clear(); }
        form[k] = h[1];
      }
      if (!f.pointer(fo, &fo)) break;
    }
    if (at[0].empty() || at[1].empty() || at[2].empty()) return;   // (one or two of the three: the rest is a colour that stays, elsewhere)
    Surface& s = surface(Surface::Keys, at[0][0], mesh, joint);
    for (int k = 0; k < 3; ++k) { s.keys[k] = at[k]; s.key_time[k] = time[k]; s.key_form[k] = form[k]; }
  }

  void mesh(uint32_t at, std::vector<uint32_t> mats, int joint) {
    while (left-- > 0) {
      const int index = meshes++;
      uint32_t mobj = 0, pobj = 0, p = 0;
      voted.clear();
      if (f.pointer(at + 0xC, &pobj)) read_votes(pobj);
      if (f.pointer(at + 8, &mobj)) {
        // Its material's colours as its animations move them (HSD_A_M_: ambient 1-3, diffuse 4-6).
        if (own_stages)
          for (uint32_t m : mats) {
            uint32_t ao = 0;
            if (m == 0xFFFFFFFFu || !f.pointer(m + 4, &ao)) continue;
            keys(ao, 1, index, joint);
            keys(ao, 4, index, joint);
          }
        bool coloured = false, lit = false;
        Picture greys;
        int number = 0;
        uint32_t t = 0;
        std::vector<uint32_t> shown;                      // the texture surfaces of this mesh
        // Its material's colours that tint it: the highlight's when it has one (lit with RENDER_SPECULAR), and for a mesh
        // with a picture (`under`) a strong ambient or diffuse (a plain one's are its own colour: Surface::Material).
        uint32_t mat0 = 0;
        const bool has_mat = f.pointer(mobj + 0xC, &mat0) && f.bytes(mat0, 12);
        const auto strong = [&](uint32_t at_c) { const uint8_t* c = f.bytes(at_c, 3); return c ? std::max({c[0], c[1], c[2]}) - std::min({c[0], c[1], c[2]}) : 0; };
        const auto glossy = [&](Surface& s, bool under = false) {
          if (!has_mat) return;
          const auto add_tint = [&](uint32_t at_c) { if (std::find(s.tints.begin(), s.tints.end(), at_c) == s.tints.end()) s.tints.push_back(at_c); };
          if ((f.u32(mobj + 4) & 8) && strong(mat0 + 8) > 16) add_tint(mat0 + 8);
          if (under) for (uint32_t at_c : {mat0, mat0 + 4}) if (strong(at_c) > 40) add_tint(at_c);
        };
        for (bool more = f.pointer(mobj + 8, &t); more && number < 8; more = f.pointer(t + 4, &t), ++number) {
          Picture pic;
          std::vector<Picture> pics;
          std::vector<Palette> pals;
          Palette pal;
          if (f.pointer(t + 0x4C, &p) && read_picture(f, p, pic)) pics.push_back(pic);
          if (f.pointer(t + 0x50, &p) && read_palette(f, p, pal)) pals.push_back(pal);
          // The pictures and palettes its animation goes through (eyes, mouths, water).
          const uint32_t id = f.u32(t + 8);
          for (uint32_t m : mats) {
            uint32_t ta = 0;
            if (m == 0xFFFFFFFFu) continue;
            for (bool on = f.pointer(m + 8, &ta); on && left-- > 0; on = f.pointer(ta, &ta)) {
              if (f.u32(ta + 4) != id) continue;
              // The texture's own colours as the animation moves them (HSD_A_T_: its konstant 12-14, its registers 16-18, 20-22).
              if (uint32_t ao = 0; own_stages && f.pointer(ta + 8, &ao)) { keys(ao, 12, index, joint); keys(ao, 16, index, joint); keys(ao, 20, index, joint); }
              uint32_t list = 0;
              if (f.pointer(ta + 0xC, &list))
                for (uint32_t i = 0; i < f.u16(ta + 0x14); ++i) if (f.pointer(list + 4 * i, &p) && read_picture(f, p, pic)) add(pics, pic);
              if (f.pointer(ta + 0x10, &list))
                for (uint32_t i = 0; i < f.u16(ta + 0x16); ++i) if (f.pointer(list + 4 * i, &p) && read_palette(f, p, pal)) add(pals, pal);
              break;
            }
          }
          if (pics.empty()) continue;
          if (grey(pics[0].format) || (indexed(pics[0].format) && (pals.empty() || pals[0].format == 0))) {
            if (!greys.at) greys = pics[0];
            // A grey picture coloured by its texture's own TEV stage (HSD_TObjTev: a konstant at +0x10 and a register at
            // +0x14, two RGBA as a material's ambient and diffuse are): those two are its colours.
            uint32_t stage = 0;
            if (own_stages && f.pointer(t + 0x58, &stage) && f.bytes(stage, 0x20) && (f.u32(stage + 0x1C) & 0xC0000000u)) {
              Surface& s = surface(Surface::Material, stage + 0x10, index, joint);
              add(s.pictures, pics[0]);
            }
            continue;
          }
          coloured = true;
          Surface& s = surface(Surface::Texture, indexed(pics[0].format) ? pals[0].at : pics[0].at, index, joint);
          s.flags |= f.u32(t + 0x40);
          shown.push_back(s.at);
          if (f.u32(t + 0x40) & 0x10) { if (!lit) glossy(s, true); lit = true; }
          for (const Picture& x : pics) add(s.pictures, x);
          {
            std::vector<uint8_t>& c = covers[s.at];
            const int w = (int)s.pictures[0].width, h = (int)s.pictures[0].height;
            if (c.empty()) c.assign((size_t)(w * h), 0);
            uint32_t first = 0;
            if (!f.pointer(at + 0xC, &first) || !cover(first, t, c, w, h)) unknown[s.at] = true;
          }
          for (const Palette& x : pals) add(s.palettes, x);
        }
        // Without a picture of its own colours, the mesh's come from its vertices or its material.
        if (!coloured) {
          uint32_t clr = 0, comp = 0, stride = 0, count = 0;
          std::vector<uint32_t> spots;
          if (f.pointer(at + 0xC, &pobj) && vertex_colours(pobj, clr, comp, stride, count, spots)) {
            Surface& s = surface(Surface::Vertex, clr, index, joint);
            s.component = comp; s.stride = stride; s.count = std::max(s.count, count);
            if (!spots.empty()) s.spots = spots;
            if (greys.at) add(s.pictures, greys);
            glossy(s);
          } else if (f.pointer(mobj + 0xC, &p) && f.bytes(p, 8)) {
            Surface& s = surface(Surface::Material, p, index, joint);
            if (greys.at) add(s.pictures, greys);
            glossy(s);
          }
        }
        // A stage's picture is often under colours of its mesh's own as well (light baked into the ground: Venom's is orange,
        // Brinstar Depths' far rock red), which tint whatever the picture becomes: those that are a colour, not a grey.
        if (coloured && own_stages) {
          uint32_t clr = 0, comp = 0, stride = 0, count = 0;
          std::vector<uint32_t> spots;
          if (f.pointer(at + 0xC, &pobj) && vertex_colours(pobj, clr, comp, stride, count, spots)) {
            bool tinted = false;
            for (uint32_t i = 0; i < count && !tinted; ++i)
              if (const uint8_t* b = f.bytes(spots.empty() ? clr + i * stride : spots[i], vertex_size(comp))) {
                const Rgb c = vertex_get(b, comp);
                tinted = std::max({c.r, c.g, c.b}) - std::min({c.r, c.g, c.b}) > 40;
              }
            if (tinted) {
              Surface& s = surface(Surface::Vertex, clr, index, joint);
              s.component = comp; s.stride = stride; s.count = std::max(s.count, count);
              if (!spots.empty()) s.spots = spots;
            }
          }
        }
        // Pictures but none lit as its own colour (a reflection on chrome, a highlight's pattern): those are what is seen of
        // it, no layer over something; and its material's colour shows through them unless it is a plain light grey.
        if (coloured && !lit) {
          for (uint32_t at_s : shown) sole[at_s] = true;
          for (Surface& x : part.surfaces) if (!shown.empty() && x.kind == Surface::Texture && x.at == shown[0]) glossy(x);   // a reflection's highlight
          const uint8_t* m = f.pointer(mobj + 0xC, &p) ? f.bytes(p, 8) : nullptr;
          const auto plain = [](const uint8_t* c) { return std::max({c[0], c[1], c[2]}) - std::min({c[0], c[1], c[2]}) <= 20 && c[0] * 0.299f + c[1] * 0.587f + c[2] * 0.114f >= 100.0f; };
          if (m && !plain(m + 4)) {
            Surface* s = nullptr;
            for (Surface& x : bare) if (x.at == p) s = &x;
            if (!s) { Surface x; x.kind = Surface::Material; x.at = p; x.joint = joint; bare.push_back(x); s = &bare.back(); votes[p][places[(size_t)joint]] += 1; }
            if (std::find(s->meshes.begin(), s->meshes.end(), index) == s->meshes.end()) s->meshes.push_back(index);
            glossy(*s);
          }
        }
      }
      for (uint32_t& m : mats) { uint32_t n = 0; m = m != 0xFFFFFFFFu && f.pointer(m, &n) ? n : 0xFFFFFFFFu; }
      if (!f.pointer(at + 4, &p)) return;
      at = p;
    }
  }

  // The texels a mesh shows of a texture: its polygons' texture coordinates through the TObj's own matrix (HSD_TObj's
  // scale, rotation, translation, repeats and wrapping), drawn into `cover` (the first picture's size). False: not
  // followed (the coordinates are made from normals or positions, an attribute read straight from the list).
  std::map<uint32_t, std::vector<uint8_t>> covers;       // by surface
  std::map<uint32_t, bool> sole;                         // a texture some mesh has nothing under: no picture lit as its own colour (TEX_LIGHTMAP_DIFFUSE)
  std::vector<Surface> bare;                             // the materials of such meshes, when they are not a plain light grey: after the others
  std::map<uint32_t, bool> unknown;
  static float real(uint32_t v) { float x; std::memcpy(&x, &v, 4); return x; }
  bool cover(uint32_t pobj, uint32_t tobj, std::vector<uint8_t>& out, int w, int h) {
    const uint32_t src = f.u32(tobj + 0xC);
    if (src < 4 || src > 11 || w < 1 || h < 1) return false;   // GX_TG_TEX0..7
    const uint32_t want = 13 + (src - 4);
    const float rz = -real(f.u32(tobj + 0x18)), sx0 = real(f.u32(tobj + 0x1C)), sy0 = real(f.u32(tobj + 0x20));
    const uint32_t wrap_s = f.u32(tobj + 0x34), wrap_t = f.u32(tobj + 0x38);
    const uint8_t* reps = f.bytes(tobj + 0x3C, 2);
    if (!reps || !(std::isfinite(rz) && std::isfinite(sx0) && std::isfinite(sy0))) return false;
    const float sx = std::fabs(sx0) < 1e-6f ? 0 : reps[0] / sx0, sy = std::fabs(sy0) < 1e-6f ? 0 : reps[1] / sy0;
    const float tx = -real(f.u32(tobj + 0x28)), ty = -(real(f.u32(tobj + 0x2C)) + (wrap_t == 2 && sy != 0 ? 1.0f / sy : 0.0f));
    const float cs = std::cos(rz), sn = std::sin(rz);
    const auto wrap = [](int v, int n, uint32_t mode) {
      if (mode == 1) return ((v % n) + n) % n;
      if (mode == 2) { const int m = ((v % (2 * n)) + 2 * n) % (2 * n); return m < n ? m : 2 * n - 1 - m; }
      return std::clamp(v, 0, n - 1);
    };
    const auto put = [&](int x, int y) { out[(size_t)(wrap(y, h, wrap_t) * w + wrap(x, w, wrap_s))] = 1; };
    for (bool more = true; more && left-- > 0; more = f.pointer(pobj + 4, &pobj)) {
      uint32_t attrs = 0, list = 0, data = 0;
      if (!f.pointer(pobj + 8, &attrs)) return false;
      uint32_t size = 0, where = 0, parts = 0, kind = 0, shift = 0, stride = 0;
      int width = 0;
      bool ok = false;
      for (int k = 0; k < 26; ++k) {
        const uint32_t e = attrs + 0x18u * (uint32_t)k, attr = f.u32(e), type = f.u32(e + 4);
        if (attr == 0xFF || !f.bytes(e, 0x18)) break;
        uint32_t n = 0;
        if (type == 2) n = 1;
        else if (type == 3) n = 2;
        else if (type == 1) { if (attr <= 8) n = 1; else return false; }
        if (attr == want && (type == 2 || type == 3) && f.pointer(e + 0x14, &data)) { ok = true; where = size; width = (int)n; parts = f.u32(e + 8); kind = f.u32(e + 0xC); shift = *f.bytes(e + 0x10, 1); stride = f.u16(e + 0x12); }
        size += n;
      }
      if (!ok || !size || !stride || kind > 4 || parts > 1) return false;
      const uint32_t bytes = (uint32_t)f.u16(pobj + 0xE) * 32;
      if (!f.pointer(pobj + 0x10, &list) || !f.bytes(list, bytes)) return false;
      static constexpr uint32_t kBytes[5] = {1, 1, 2, 2, 4};
      const auto at = [&](uint32_t index, float* uv) {
        const uint32_t each = kBytes[kind], p = data + index * stride;
        if (!f.bytes(p, each * (parts + 1))) return false;
        float c[2] = {0, 0};
        for (uint32_t j = 0; j <= parts; ++j) {
          const uint32_t q = p + j * each;
          switch (kind) {
            case 0: c[j] = (float)*f.bytes(q, 1); break;
            case 1: c[j] = (float)(int8_t)*f.bytes(q, 1); break;
            case 2: c[j] = (float)f.u16(q); break;
            case 3: c[j] = (float)(int16_t)f.u16(q); break;
            default: c[j] = real(f.u32(q)); break;
          }
          if (kind < 4) c[j] /= (float)(1u << std::min<uint32_t>(shift, 30));
        }
        const float x = c[0] + tx, y = c[1] + ty;
        uv[0] = (x * cs - y * sn) * sx * (float)w;
        uv[1] = (x * sn + y * cs) * sy * (float)h;
        return std::isfinite(uv[0]) && std::isfinite(uv[1]) && std::fabs(uv[0]) < 1e5f && std::fabs(uv[1]) < 1e5f;
      };
      const auto triangle = [&](const float* a, const float* b, const float* c) {
        const float x0 = std::min({a[0], b[0], c[0]}), x1 = std::max({a[0], b[0], c[0]}), y0 = std::min({a[1], b[1], c[1]}), y1 = std::max({a[1], b[1], c[1]});
        if (x1 - x0 > 4.0f * (float)w + 8 || y1 - y0 > 4.0f * (float)h + 8) { std::fill(out.begin(), out.end(), 1); return; }   // it tiles: all of it
        const float area = (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]), turn = area < 0 ? -1.0f : 1.0f;
        const float* v[3] = {a, b, c};
        for (int y = (int)std::floor(y0 - 1); y <= (int)std::ceil(y1 + 1); ++y)
          for (int x = (int)std::floor(x0 - 1); x <= (int)std::ceil(x1 + 1); ++x) {
            const float px = (float)x + 0.5f, py = (float)y + 0.5f;
            bool in = true;
            for (int k = 0; k < 3 && in; ++k) {          // within three quarters of a texel of every edge's inside
              const float *p = v[k], *q = v[(k + 1) % 3], ex = q[0] - p[0], ey = q[1] - p[1], len = std::sqrt(ex * ex + ey * ey);
              if (len < 1e-6f) continue;
              in = turn * (ex * (py - p[1]) - ey * (px - p[0])) / len >= -0.75f;
            }
            if (in && px >= x0 - 0.75f && px <= x1 + 0.75f && py >= y0 - 0.75f && py <= y1 + 0.75f) put(x, y);
          }
      };
      for (uint32_t i = 0; i + 3 <= bytes;) {
        const uint8_t op = *f.bytes(list + i, 1);
        if (!(op & 0x80)) break;
        const uint32_t n = f.u16(list + i + 1), shape = op & 0xF8;
        i += 3;
        if (i + n * size > bytes) break;
        std::vector<std::array<float, 2>> uv(n);
        for (uint32_t k = 0; k < n; ++k, i += size) if (!at(width == 2 ? f.u16(list + i + where) : *f.bytes(list + i + where, 1), uv[k].data())) return false;
        if (shape == 0x80) for (uint32_t k = 0; k + 3 < n; k += 4) { triangle(uv[k].data(), uv[k + 1].data(), uv[k + 2].data()); triangle(uv[k].data(), uv[k + 2].data(), uv[k + 3].data()); }
        else if (shape == 0x90) for (uint32_t k = 0; k + 2 < n; k += 3) triangle(uv[k].data(), uv[k + 1].data(), uv[k + 2].data());
        else if (shape == 0x98) for (uint32_t k = 0; k + 2 < n; ++k) triangle(uv[k].data(), uv[k + 1].data(), uv[k + 2].data());
        else if (shape == 0xA0) for (uint32_t k = 1; k + 1 < n; ++k) triangle(uv[0].data(), uv[k].data(), uv[k + 1].data());
      }
    }
    return true;
  }

  // The colour array of a mesh's polygons (GX_VA_CLR0, attribute 11), and how many of its colours the display lists use.
  // `spots`: where the colours are when the draws hold them themselves (GX_DIRECT) and no list does.
  bool vertex_colours(uint32_t pobj, uint32_t& at, uint32_t& comp, uint32_t& stride, uint32_t& count, std::vector<uint32_t>& spots) {
    bool found = false;
    for (bool more = true; more && left-- > 0; more = f.pointer(pobj + 4, &pobj)) {
      uint32_t attrs = 0, list = 0, data = 0;
      if (!f.pointer(pobj + 8, &attrs)) continue;
      uint32_t size = 0, where = 0, c = 0, st = 0;
      int width = 0;
      bool ok = false, known = true, direct = false;
      for (int k = 0; k < 26; ++k) {
        const uint32_t e = attrs + 0x18u * (uint32_t)k, attr = f.u32(e), type = f.u32(e + 4);
        if (attr == 0xFF || !f.bytes(e, 0x18)) break;
        uint32_t n = 0;
        if (type == 2) n = 1;
        else if (type == 3) n = 2;
        else if (type == 1) {   // written in the draw itself: so many bytes
          const uint32_t parts = f.u32(e + 8), form = f.u32(e + 0xC), each = form < 2 ? 1u : form < 4 ? 2u : 4u;
          static constexpr uint32_t kColour[6] = {2, 3, 4, 2, 3, 4};
          if (attr <= 8) n = 1;
          else if (attr == 9) n = (parts ? 3 : 2) * each;
          else if (attr == 10) n = 3 * each;
          else if (attr == 11 || attr == 12) { if (form < 6) n = kColour[form]; else known = false; }
          else if (attr >= 13 && attr <= 20) n = (parts ? 2 : 1) * each;
          else known = false;
          if (attr == 11 && known) { direct = true; where = size; c = form; }
        }
        if (attr == 11 && (type == 2 || type == 3) && f.pointer(e + 0x14, &data)) { ok = true; where = size; width = (int)n; c = f.u32(e + 0xC); st = f.u16(e + 0x12); }
        size += n;
      }
      const uint32_t bytes = (uint32_t)f.u16(pobj + 0xE) * 32;
      if (direct && known && size && c <= 5 && !found && f.pointer(pobj + 0x10, &list) && f.bytes(list, bytes)) {
        if (!spots.empty() && comp != c) continue;                        // (one format a surface)
        for (uint32_t i = 0; i + 3 <= bytes;) {
          const uint8_t op = *f.bytes(list + i, 1);
          if (!(op & 0x80)) break;
          const uint32_t n = f.u16(list + i + 1);
          i += 3;
          if (i + n * size > bytes) break;
          for (uint32_t v = 0; v < n && spots.size() < 65536; ++v, i += size) spots.push_back(list + i + where);
        }
        if (!spots.empty()) { at = spots[0]; comp = c; stride = 0; count = (uint32_t)spots.size(); }
        continue;
      }
      if (!ok || !known || !size || !st || c > 5 || (found && data != at) || !spots.empty()) continue;
      if (!f.pointer(pobj + 0x10, &list) || !f.bytes(list, bytes)) continue;
      uint32_t most = 0;
      for (uint32_t i = 0; i + 3 <= bytes;) {
        const uint8_t op = *f.bytes(list + i, 1);
        if (!(op & 0x80)) break;
        const uint32_t n = f.u16(list + i + 1);
        i += 3;
        if (i + n * size > bytes) break;
        for (uint32_t v = 0; v < n; ++v, i += size) most = std::max<uint32_t>(most, width == 2 ? f.u16(list + i + where) : *f.bytes(list + i + where, 1));
      }
      static constexpr uint32_t kSize[6] = {2, 3, 4, 2, 3, 4};
      if (!f.bytes(data, most * st + kSize[c])) continue;
      found = true;
      at = data; comp = c; stride = st; count = std::max(count, most + 1);
    }
    return found || !spots.empty();
  }
};

// `own_stages`: a grey picture's colours given by its texture's own TEV stage count too (an effect's: a fire's two).
void scan(const DatFile& f, Part& part, const std::vector<uint32_t>& anims, bool own_stages = false) {
  Walk w{f, part};
  w.own_stages = own_stages;
  w.joint(part.joint, anims, 0);
  for (Surface& s : w.bare) {                           // after the others: a surface's number is its name's (material_labels.inc)
    bool have = false;
    for (const Surface& o : part.surfaces) have |= o.kind == Surface::Material && o.at == s.at;
    if (!have) part.surfaces.push_back(s);
  }
  w.settle();
  // What of each texture is shown: a texel more all round (the console blends neighbours in); nearly all of it is all.
  for (Surface& s : part.surfaces) {
    const auto it = w.covers.find(s.at);
    if (s.kind != Surface::Texture || it == w.covers.end() || w.unknown.count(s.at) || s.pictures.empty()) continue;
    const std::vector<uint8_t>& c = it->second;
    const int wd = (int)s.pictures[0].width, h = (int)s.pictures[0].height;
    if (c.size() != (size_t)(wd * h)) continue;
    auto wide = std::make_shared<std::vector<uint8_t>>(c);
    size_t shown = 0;
    for (int y = 0; y < h; ++y)
      for (int x = 0; x < wd; ++x) {
        uint8_t& o = (*wide)[(size_t)(y * wd + x)];
        for (int dy = -1; dy <= 1 && !o; ++dy) for (int dx = -1; dx <= 1 && !o; ++dx) { const int nx = x + dx, ny = y + dy; o = nx >= 0 && ny >= 0 && nx < wd && ny < h && c[(size_t)(ny * wd + nx)]; }
        shown += o;
      }
    if (shown && shown * 100 < c.size() * 97) s.drawn = wide;
  }
  // An indexed picture two surfaces show, each in its own palette, keeps its indices, and a palette two have its
  // colours' order: no places in those.
  for (Surface& s : part.surfaces)
    for (const Surface& o : part.surfaces)
      if (&s != &o && s.kind == Surface::Texture && o.kind == Surface::Texture)
      {
        for (const Picture& p : s.pictures) for (const Picture& q : o.pictures) s.by_colour |= p.at == q.at && indexed(p.format);
        for (const Palette& p : s.palettes) for (const Palette& q : o.palettes) s.by_colour |= p.at == q.at;
      }
  for (Surface& s : part.surfaces) {
    if (s.kind != Surface::Texture || (s.flags & 0x10) || w.sole.count(s.at)) continue;
    s.shine = true;
    for (Rgb c : colours_of(f, s)) if (std::max({c.r, c.g, c.b}) - std::min({c.r, c.g, c.b}) > 18) s.shine = false;
  }
}

float lum(const float* c) { return 0.299f * c[0] + 0.587f * c[1] + 0.114f * c[2]; }
float apart(const float* a, const float* b) { const float x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2]; return x * x + y * y + z * z; }

// `p`'s shade of colour `c` (whose luminance is `from`): darker toward black, lighter toward white.
void shade(const float* c, float p, float from, float* out) {
  const float k = (p + 12.0f) / (from + 12.0f);
  if (k <= 1.0f) { for (int i = 0; i < 3; ++i) out[i] = c[i] * k; return; }
  const float most = 267.0f / (from + 12.0f), t = most > 1.0001f ? (k - 1.0f) / (most - 1.0f) : 0.0f;
  for (int i = 0; i < 3; ++i) out[i] = c[i] + (255.0f - c[i]) * t;
}
// What `p`, a shade of `from`, is when the colour is `to`. A pixel of a cloth is so much of the cloth's colour and so much
// white light on it: those two amounts are found and the new colour put in for the old, so nothing of the old hue stays.
// (A grey's shades say nothing of a hue: only how light they are counts.) What of `p` is neither, a hue of its own, stays
// as far as the change is a small one.
// `p`'s shade of a new colour `c` put in for one whose luminance was `from`. A white thing's shades all lie in the few
// steps between it and white, a black one's between it and black; given the whole way to white or black again in the new
// colour, most of a white glove would stay white and most of a pupil black. So they go only as far as they had room to.
void cast(const float* c, float p, float from, float* out) {
  constexpr float kRoom = 90.0f;
  const float k = (p + 12.0f) / (from + 12.0f);
  if (k <= 1.0f) { const float q = 1.0f - (1.0f - k) * std::min(1.0f, from / kRoom); for (int i = 0; i < 3; ++i) out[i] = c[i] * q; return; }
  const float most = 267.0f / (from + 12.0f), t = (most > 1.0001f ? (k - 1.0f) / (most - 1.0f) : 0.0f) * std::min(1.0f, (255.0f - from) / kRoom);
  for (int i = 0; i < 3; ++i) out[i] = c[i] + (255.0f - c[i]) * t;
}
void recast(const float* from, const float* to, const float* p, float* out) {
  const float lp = lum(p), lf = lum(from);
  float grey[3], hue[3] = {0, 0, 0};
  cast(to, lp, lf, grey);
  const float strong = std::max({from[0], from[1], from[2]}) - std::min({from[0], from[1], from[2]});
  const float t = std::clamp((strong - 12.0f) / 36.0f, 0.0f, 1.0f);
  if (t > 0) {
    // Least squares of p = a from + b (1, 1, 1), neither below nothing.
    const float mf = (from[0] + from[1] + from[2]) / 3, mp = (p[0] + p[1] + p[2]) / 3;
    float top = 0, below = 0;
    for (int k = 0; k < 3; ++k) { top += (from[k] - mf) * (p[k] - mp); below += (from[k] - mf) * (from[k] - mf); }
    float a = std::max(0.0f, top / below), b = mp - a * mf;
    if (b < 0) { b = 0; const float ff = from[0] * from[0] + from[1] * from[1] + from[2] * from[2]; a = (p[0] * from[0] + p[1] * from[1] + p[2] * from[2]) / ff; }
    b = std::min(b, 255.0f);
    // Brighter than the colour itself: up to where a channel is full, from there toward white.
    const float most = std::max({to[0], to[1], to[2], 1.0f}), room = std::max(0.0f, 255.0f - b), full = std::min(a, std::max(1.0f, room / most));
    float over = a > full ? std::min(1.0f, (a - full) / 2.0f) : 0.0f;
    for (int k = 0; k < 3; ++k) {
      const float v = std::min(255.0f, full * to[k] * std::min(1.0f, room / std::max(1.0f, full * most)) + b);
      hue[k] = v + (255.0f - v) * over;
    }
    // What is neither the colour nor light on it (a grey-brown thread in blue denim too small to be a place of its own:
    // none of the blue, and no gleam either, being darker than white light would leave it) would come out a grey. It takes
    // the new colour by how light it is instead, as a grey thing's shades do.
    const float lit = lf > 1.0f ? std::clamp((lp - lf) / std::max(40.0f, 255.0f - lf), 0.0f, 1.0f) : 0.0f;   // how far toward white it is: a gleam
    const float none = std::clamp(1.0f - a * 2.5f, 0.0f, 1.0f) * (1.0f - lit);
    if (none > 0) for (int k = 0; k < 3; ++k) hue[k] += (grey[k] - hue[k]) * none;
  }
  const float keep = std::clamp(1.0f - std::sqrt(apart(from, to)) / 60.0f, 0.0f, 1.0f);
  float own[3] = {0, 0, 0};
  if (keep > 0) { shade(from, lp, lf, own); for (int k = 0; k < 3; ++k) own[k] = p[k] - own[k]; }
  for (int k = 0; k < 3; ++k) {
    const float changed = grey[k] + (hue[k] - grey[k]) * t;
    out[k] = changed + (grey[k] + own[k] - changed) * keep;
  }
}
// How unlike colour `a` colour `b` is, for telling a picture's colours apart: being a lighter or darker shade of it counts
// little, so the shades of one cloth are one colour.
float unlike(const float* a, const float* b) {
  const float la = lum(a), lb = lum(b), dl = 0.3f * (lb - la);
  float s[3];
  shade(a, lb, la, s);
  return apart(s, b) + dl * dl;
}
uint8_t to8(float v) { return (uint8_t)std::clamp((int)std::lround(v), 0, 255); }

Rgb from565(uint16_t v) {
  const int r = v >> 11, g = v >> 5 & 63, b = v & 31;
  return {(uint8_t)(r << 3 | r >> 2), (uint8_t)(g << 2 | g >> 4), (uint8_t)(b << 3 | b >> 2)};
}
uint16_t to565(Rgb c) { return (uint16_t)((c.r * 31 + 127) / 255 << 11 | (c.g * 63 + 127) / 255 << 5 | (c.b * 31 + 127) / 255); }
Rgb from5a3(uint16_t v) {
  if (v & 0x8000) { const int r = v >> 10 & 31, g = v >> 5 & 31, b = v & 31; return {(uint8_t)(r << 3 | r >> 2), (uint8_t)(g << 3 | g >> 2), (uint8_t)(b << 3 | b >> 2)}; }
  return {(uint8_t)((v >> 8 & 15) * 17), (uint8_t)((v >> 4 & 15) * 17), (uint8_t)((v & 15) * 17)};
}
uint16_t to5a3(Rgb c, uint16_t old) {
  if (old & 0x8000) return (uint16_t)(0x8000 | (c.r * 31 + 127) / 255 << 10 | (c.g * 31 + 127) / 255 << 5 | (c.b * 31 + 127) / 255);
  return (uint16_t)((old & 0x7000) | (c.r + 8) / 17 << 8 | (c.g + 8) / 17 << 4 | (c.b + 8) / 17);
}
uint16_t be16(const uint8_t* p) { return (uint16_t)(p[0] << 8 | p[1]); }
void put16(uint8_t* p, uint16_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }

void recolour_picture(uint8_t* b, size_t n, uint32_t format, Recolour& rc) {
  switch (format) {
    case CMPR: for (size_t i = 0; i + 8 <= n; i += 8) recolour_block(b + i, rc); break;
    case RGB565: for (size_t i = 0; i + 2 <= n; i += 2) put16(b + i, rc.rgb565(be16(b + i))); break;
    case RGB5A3:
      for (size_t i = 0; i + 2 <= n; i += 2) {
        const uint16_t v = be16(b + i);
        const Rgb was = from5a3(v), now = rc(was);
        if (now != was) put16(b + i, to5a3(now, v));
      }
      break;
    case RGBA8:   // 4x4 tiles: alpha and red of the sixteen, then green and blue
      for (size_t t = 0; t + 64 <= n; t += 64)
        for (size_t i = 0; i < 16; ++i) {
          uint8_t *ar = b + t + 2 * i, *gb = b + t + 32 + 2 * i;
          const Rgb c = rc({ar[1], gb[0], gb[1]});
          ar[1] = c.r; gb[0] = c.g; gb[1] = c.b;
        }
      break;
    default: break;
  }
}

Rgb vertex_get(const uint8_t* p, uint32_t comp) {
  switch (comp) {
    case 0: return from565(be16(p));
    case 3: return {(uint8_t)((p[0] >> 4) * 17), (uint8_t)((p[0] & 15) * 17), (uint8_t)((p[1] >> 4) * 17)};
    case 4: { const uint32_t v = (uint32_t)p[0] << 16 | p[1] << 8 | p[2]; auto six = [](uint32_t x) { x &= 63; return (uint8_t)(x << 2 | x >> 4); }; return {six(v >> 18), six(v >> 12), six(v >> 6)}; }
    default: return {p[0], p[1], p[2]};
  }
}
void vertex_put(uint8_t* p, uint32_t comp, Rgb c) {
  switch (comp) {
    case 0: put16(p, to565(c)); break;
    case 3: p[0] = (uint8_t)(((c.r + 8) / 17) << 4 | (c.g + 8) / 17); p[1] = (uint8_t)(((c.b + 8) / 17) << 4 | (p[1] & 15)); break;
    case 4: {
      const uint32_t v = (uint32_t)(c.r >> 2) << 18 | (uint32_t)(c.g >> 2) << 12 | (uint32_t)(c.b >> 2) << 6 | (p[2] & 63u);
      p[0] = (uint8_t)(v >> 16); p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)v;
      break;
    }
    default: p[0] = c.r; p[1] = c.g; p[2] = c.b; break;
  }
}
uint32_t vertex_size(uint32_t comp) { static constexpr uint32_t k[6] = {2, 3, 4, 2, 3, 4}; return comp < 6 ? k[comp] : 4; }

// Counts a surface's colours: `into` by RGB565 value. A picture counts by its texels, a flat colour as a small one's.
void count(const DatFile& f, const Surface& s, std::map<uint16_t, double>& into) {
  auto one = [&](Rgb c, double w) { into[to565(c)] += w; };
  switch (s.kind) {
    case Surface::Texture: {
      if (!s.palettes.empty() && indexed(s.pictures[0].format)) {
        // How often each entry is used, over its pictures.
        std::vector<double> used(256, 0.0);
        for (const Picture& p : s.pictures) {
          const uint8_t* b = f.bytes(p.at, p.bytes);
          if (!b) continue;
          if (p.format == CI4) for (uint32_t i = 0; i < p.bytes; ++i) { used[b[i] >> 4] += 1; used[b[i] & 15] += 1; }
          else if (p.format == CI8) for (uint32_t i = 0; i < p.bytes; ++i) used[b[i]] += 1;
        }
        for (const Palette& pal : s.palettes)
          for (uint32_t i = 0; i < pal.entries && i < used.size(); ++i) {
            const uint16_t v = f.u16(pal.at + 2 * i);
            if (pal.format == 2 && !(v & 0x8000) && !(v & 0x7000)) continue;   // clear
            if (used[i] > 0) one(pal.format == 1 ? from565(v) : from5a3(v), used[i] / (double)s.palettes.size());
          }
        return;
      }
      for (const Picture& p : s.pictures) {
        const uint8_t* b = f.bytes(p.at, p.bytes);
        if (!b) continue;
        switch (p.format) {
          case CMPR:
            for (uint32_t i = 0; i + 8 <= p.bytes; i += 8) {
              const uint16_t c0 = be16(b + i), c1 = be16(b + i + 2);
              double n0 = 0, n1 = 0;
              for (int k = 4; k < 8; ++k)
                for (int sh = 0; sh < 8; sh += 2) {
                  const int ix = b[i + (uint32_t)k] >> sh & 3;
                  if (c0 > c1) { static constexpr double w[4] = {1, 0, 0.66, 0.33}; n0 += w[ix]; n1 += 1 - w[ix]; }
                  else if (ix != 3) { static constexpr double w[3] = {1, 0, 0.5}; n0 += w[ix]; n1 += 1 - w[ix]; }
                }
              if (n0 > 0) into[c0] += n0;
              if (n1 > 0) into[c1] += n1;
            }
            break;
          case RGB565: for (uint32_t i = 0; i + 2 <= p.bytes; i += 2) into[be16(b + i)] += 1; break;
          case RGB5A3:
            for (uint32_t i = 0; i + 2 <= p.bytes; i += 2) { const uint16_t v = be16(b + i); if ((v & 0x8000) || (v & 0x7000)) one(from5a3(v), 1); }
            break;
          case RGBA8:
            for (uint32_t t = 0; t + 64 <= p.bytes; t += 64)
              for (uint32_t i = 0; i < 16; ++i) if (b[t + 2 * i]) one({b[t + 2 * i + 1], b[t + 32 + 2 * i], b[t + 33 + 2 * i]}, 1);
            break;
          default: break;
        }
      }
      return;
    }
    case Surface::Material: { const uint8_t* b = f.bytes(s.at, 8); if (b) one({b[4], b[5], b[6]}, 256); return; }
    case Surface::Vertex:
      for (uint32_t i = 0; i < s.count; ++i)
        if (const uint8_t* b = f.bytes(s.spots.empty() ? s.at + i * s.stride : s.spots[i], vertex_size(s.component))) one(vertex_get(b, s.component), 512.0 / s.count);
      return;
    case Surface::Flat: { const uint8_t* b = f.bytes(s.at, 4); if (b) one({b[0], b[1], b[2]}, 256); return; }
    case Surface::Keys: {
      size_t all = 0;
      for (int k = 0; k < 3; ++k) all += s.keys[k].size();
      for (int k = 0; k < 3; ++k) for (uint32_t t : s.key_time[k]) one(keys_colour(f, s, t), 512.0 / (double)std::max<size_t>(1, all));
      return;
    }
  }
}

std::vector<Rgb> main_colours(const std::map<uint16_t, double>& counted) {
  struct Bin { float c[3]; double w; };
  std::vector<Bin> bins;
  double total = 0;
  for (const auto& e : counted) {
    Bin b;
    const Rgb c = from565(e.first);
    b.c[0] = c.r; b.c[1] = c.g; b.c[2] = c.b;
    b.w = e.second;
    total += b.w;
    bins.push_back(b);
  }
  if (bins.empty()) return {};
  struct Centre { float c[3]; double w; };
  std::vector<Centre> centres;
  auto start = [&](const Bin& b) { Centre x{}; std::memcpy(x.c, b.c, sizeof x.c); centres.push_back(x); };
  size_t best = 0;
  for (size_t i = 1; i < bins.size(); ++i) if (bins[i].w > bins[best].w) best = i;
  start(bins[best]);
  while ((int)centres.size() < kColours) {   // the colour furthest from the ones there are, by how much of it there is
    double top = 0;
    size_t pick = 0;
    for (size_t i = 0; i < bins.size(); ++i) {
      float d = 1e9f;
      for (const Centre& x : centres) d = std::min(d, unlike(x.c, bins[i].c));
      if (d < 18.0f * 18.0f) continue;
      const double v = d * std::sqrt(bins[i].w);
      if (v > top) { top = v; pick = i; }
    }
    if (top <= 0) break;
    start(bins[pick]);
  }
  for (int round = 0; round < 12; ++round) {
    std::vector<Centre> next(centres.size());
    for (Centre& x : next) x = Centre{};
    for (const Bin& b : bins) {
      size_t k = 0;
      float d = 1e9f;
      for (size_t i = 0; i < centres.size(); ++i) { const float e = unlike(centres[i].c, b.c); if (e < d) { d = e; k = i; } }
      for (int j = 0; j < 3; ++j) next[k].c[j] += b.c[j] * (float)b.w;
      next[k].w += b.w;
    }
    std::vector<Centre> kept;
    for (Centre& x : next) {
      if (x.w <= 0) continue;
      for (int j = 0; j < 3; ++j) x.c[j] /= (float)x.w;
      bool joined = false;
      for (Centre& y : kept)
        if (std::min(unlike(x.c, y.c), unlike(y.c, x.c)) < 14.0f * 14.0f) {   // two shades of one colour
          const double w = x.w + y.w;
          for (int j = 0; j < 3; ++j) { y.c[j] = (float)((y.c[j] * y.w + x.c[j] * x.w) / w); }
          y.w = w;
          joined = true;
          break;
        }
      if (!joined) kept.push_back(x);
    }
    centres = std::move(kept);
  }
  std::stable_sort(centres.begin(), centres.end(), [](const Centre& a, const Centre& b) { return a.w > b.w; });
  std::vector<Rgb> out;
  for (const Centre& x : centres) {
    if (!out.empty() && x.w < total * 0.003) continue;
    const Rgb c{to8(x.c[0]), to8(x.c[1]), to8(x.c[2])};
    if (std::find(out.begin(), out.end(), c) == out.end()) out.push_back(c);
  }
  return out;
}
}  // namespace

// ---------------------------------------------------------------- the file
bool DatFile::load(std::vector<uint8_t> bytes) {
  file_ = std::move(bytes);
  size_ = 0;
  relocations_.clear();
  roots_.clear();
  if (file_.size() < 0x20) return false;
  auto word = [&](size_t at) { return at + 4 <= file_.size() ? (uint32_t)file_[at] << 24 | (uint32_t)file_[at + 1] << 16 | (uint32_t)file_[at + 2] << 8 | file_[at + 3] : 0u; };
  const uint32_t data = word(4), relocs = word(8), roots = word(12), refs = word(16);
  const uint64_t rel_at = 0x20ull + data, root_at = rel_at + 4ull * relocs, names = root_at + 8ull * ((uint64_t)roots + refs);
  if (!data || names > file_.size()) return false;
  size_ = data;
  relocations_.reserve(relocs);
  for (uint32_t i = 0; i < relocs; ++i) relocations_.push_back(word((size_t)rel_at + 4 * i));
  std::sort(relocations_.begin(), relocations_.end());
  for (uint32_t i = 0; i < roots; ++i) {
    const uint32_t at = word((size_t)root_at + 8 * i);
    const uint64_t s = names + word((size_t)root_at + 8 * i + 4);
    std::string name;
    for (uint64_t k = s; k < file_.size() && file_[(size_t)k] && name.size() < 128; ++k) name += (char)file_[(size_t)k];
    roots_.push_back({name, at});
  }
  return true;
}
bool DatFile::root(const std::string& name, uint32_t* at) const {
  for (const auto& r : roots_) if (r.first == name) { *at = r.second; return true; }
  return false;
}
bool DatFile::pointer(uint32_t at, uint32_t* out) const {
  if (!std::binary_search(relocations_.begin(), relocations_.end(), at)) return false;
  const uint32_t v = u32(at);
  if (v >= size_) return false;
  *out = v;
  return true;
}

// ---------------------------------------------------------------- the parts
std::vector<Part> scan_costume(const DatFile& f, const std::string& file) {
  std::vector<Part> out;
  Part p, hat;
  p.file = hat.file = file;
  hat.kind = Part::Headgear;
  std::vector<uint32_t> anims;
  bool found = false;
  auto ends = [](const std::string& s, const char* e) { const size_t n = std::strlen(e); return s.size() > n && s.compare(s.size() - n, n, e) == 0; };
  for (const auto& r : f.roots()) {
    if (r.first.find("matanim_joint") != std::string::npos) anims.push_back(r.second);
    else if (ends(r.first, "Hat_TopN_joint")) hat.joint = r.second;
    else if (!found && ends(r.first, "_joint")) { p.joint = r.second; found = true; }
  }
  if (found) { scan(f, p, anims); out.push_back(p); }
  if (hat.joint) { scan(f, hat, {}); out.push_back(hat); }
  return out;
}

std::vector<Part> scan_fighter(const DatFile& f, const std::string& file, int kind, int costume) {
  std::vector<Part> out;
  if (f.roots().empty()) return out;
  const uint32_t ft = f.roots()[0].second;
  uint32_t list = 0, own = 0;
  if (kind == 24 && f.pointer(ft + 4, &own) && f.bytes(own + 4, 0x14)) {
    // Mr. Game & Watch: his body's colour (one a costume) and his outline's are values, not pictures.
    Part p;
    p.file = file;
    p.joint = own;
    Surface body, line;
    body.kind = line.kind = Surface::Flat;
    body.at = own + 4 + 4 * (uint32_t)std::clamp(costume, 0, 3);
    line.at = own + 0x14;
    p.surfaces = {body, line};
    out.push_back(p);
  }
  if (!f.pointer(ft + 0x48, &list)) return out;
  // The articles: a list of pointers, some empty; as far as pointers go (none has more than 16).
  int gap = 0;
  for (int i = 0; i < 24 && gap < 4; ++i) {
    uint32_t art = 0, desc = 0, joint = 0, states = 0;
    if (!f.pointer(list + 4u * (uint32_t)i, &art)) { ++gap; continue; }
    gap = 0;
    if (!f.pointer(art + 0x10, &desc) || !f.pointer(desc, &joint)) continue;
    Part p;
    p.kind = Part::Article;
    p.file = file;
    p.joint = joint;
    p.index = i;
    std::vector<uint32_t> anims;
    if (f.pointer(art + 0xC, &states))
      for (uint32_t s = 0; s < 18; ++s) {
        uint32_t m = 0;
        if (f.pointer(states + 0x10 * s + 4, &m)) anims.push_back(m);
        else if (f.u32(states + 0x10 * s + 4)) break;
      }
    scan(f, p, anims);
    if (!p.surfaces.empty()) out.push_back(p);
  }
  return out;
}

namespace {

// What a stage's file holds beside its map's groups. A stage's code reaches for more than those: models it makes itself
// (targets, a boss's parts, a transformation's props), held wherever its own tables put them, and pictures it puts on by
// name or through an animation's list (a switch's faces, a background's frames). None of that has one layout, so it is
// found from the other end: every mesh of the file is followed up to the joint it hangs from and that joint to the top
// of its model, and every picture the file describes is taken, whoever holds it.
//   index kStageModel - k: a model no group has, the k-th; kStagePictures: the pictures no model of the file wears.
void stage_rest(const DatFile& f, const std::string& file, std::vector<Part>& out) {
  std::unordered_multimap<uint32_t, uint32_t> held;                    // a place, and where a pointer to it is
  for (uint32_t r : f.pointers()) { uint32_t to = 0; if (f.pointer(r, &to)) held.emplace(to, r); }
  const auto real = [&](uint32_t at, uint32_t n) {                       // so many floats there, none wild
    for (uint32_t k = 0; k < n; ++k) { const uint32_t w = f.u32(at + 4 * k); float v; std::memcpy(&v, &w, 4); if (!std::isfinite(v) || std::fabs(v) > 1e6f) return false; }
    return f.bytes(at, 4 * n) != nullptr;
  };
  const auto joint_like = [&](uint32_t j) {                              // rotation, scale (never nothing), translation
    if (!real(j + 0x14, 9)) return false;
    for (uint32_t k = 0; k < 3; ++k) { const uint32_t w = f.u32(j + 0x20 + 4 * k); float v; std::memcpy(&v, &w, 4); if (std::fabs(v) < 1e-7f) return false; }
    return true;
  };
  const auto mesh_like = [&](uint32_t d) {                               // a DObj: its material's colours, its mesh's attributes and draws
    uint32_t m = 0, p = 0, x = 0;
    return f.u32(d) == 0 && f.pointer(d + 8, &m) && f.u32(m) == 0 && f.pointer(m + 0xC, &x) && f.pointer(d + 0xC, &p) && f.pointer(p + 8, &x) && f.pointer(p + 0x10, &x);
  };
  // ---- the models: each mesh up to its model's top joint
  std::set<uint32_t> walked;                                             // the joints of what is scanned already
  const auto walk = [&](uint32_t top) {
    std::vector<uint32_t> todo{top};
    while (!todo.empty() && walked.size() < 100000) {
      const uint32_t j = todo.back();
      todo.pop_back();
      if (!walked.insert(j).second) continue;
      uint32_t x = 0;
      if (f.pointer(j + 8, &x)) todo.push_back(x);
      if (f.pointer(j + 0xC, &x)) todo.push_back(x);
    }
  };
  for (const Part& p : out) walk(p.joint);
  std::vector<uint32_t> tops;
  for (uint32_t r : f.pointers()) {
    uint32_t d = r >= 8 ? r - 8 : 0;
    if (r < 8 || !mesh_like(d)) continue;
    for (int guard = 0; guard < 1024; ++guard) {                         // to the first mesh of its joint
      uint32_t before = 0;
      const auto range = held.equal_range(d);
      for (auto it = range.first; it != range.second && !before; ++it) if (it->second >= 4 && mesh_like(it->second - 4)) before = it->second - 4;
      if (!before || before == d) break;
      d = before;
    }
    uint32_t j = 0;
    {
      const auto range = held.equal_range(d);
      for (auto it = range.first; it != range.second && !j; ++it) if (it->second >= 0x10 && joint_like(it->second - 0x10)) j = it->second - 0x10;
    }
    if (!j || walked.count(j)) continue;
    for (int guard = 0; guard < 4096; ++guard) {                         // to the top of its model
      uint32_t above = 0;
      const auto range = held.equal_range(j);
      for (auto it = range.first; it != range.second && !above; ++it)
        for (uint32_t link : {8u, 0xCu}) {
          uint32_t x = 0;
          if (it->second >= link && f.pointer(it->second - link + link, &x) && x == j && joint_like(it->second - link) && it->second - link != j) { above = it->second - link; break; }
        }
      if (!above) break;
      j = above;
    }
    if (std::find(tops.begin(), tops.end(), j) == tops.end()) tops.push_back(j);
    walk(j);                                                             // (its other meshes lead here too)
  }
  std::sort(tops.begin(), tops.end());
  std::set<std::pair<int, uint32_t>> have;                               // the surfaces there are already
  std::set<uint32_t> worn;                                               // and the pictures they show
  const auto note = [&](const Part& p) {
    for (const Surface& x : p.surfaces) { have.insert({(int)x.kind, x.at}); for (const Picture& q : x.pictures) worn.insert(q.at); }
  };
  for (const Part& p : out) note(p);
  int number = 0;
  for (uint32_t top : tops) {
    Part p;
    p.kind = Part::Layer; p.file = file; p.joint = top; p.index = kStageModel - number;
    scan(f, p, {}, true);   // (a stage's grey pictures take their colours from their textures' own stages too: clouds)
    p.surfaces.erase(std::remove_if(p.surfaces.begin(), p.surfaces.end(), [&](const Surface& x) { return have.count({(int)x.kind, x.at}) != 0; }), p.surfaces.end());
    if (p.surfaces.empty()) continue;
    note(p);
    out.push_back(std::move(p));
    ++number;
  }
  // ---- the pictures: an animation's list of them as one surface (its frames change together), then each one alone.
  Part rest;
  rest.kind = Part::Layer; rest.file = file; rest.joint = 0; rest.index = kStagePictures;
  const auto put = [&](std::vector<Picture> pics, std::vector<Palette> pals) {
    pics.erase(std::remove_if(pics.begin(), pics.end(), [&](const Picture& q) { return worn.count(q.at) != 0; }), pics.end());
    if (pics.empty()) return;
    if (grey(pics[0].format) || (indexed(pics[0].format) && (pals.empty() || pals[0].format == 0))) return;   // no colours of its own
    Surface x;
    x.kind = Surface::Texture;
    x.at = indexed(pics[0].format) ? pals[0].at : pics[0].at;
    if (have.count({(int)x.kind, x.at})) return;
    x.flags = 0x10;
    for (const Picture& q : pics) { add(x.pictures, q); worn.insert(q.at); }
    for (const Palette& q : pals) add(x.palettes, q);
    have.insert({(int)x.kind, x.at});
    rest.surfaces.push_back(std::move(x));
  };
  for (uint32_t r : f.pointers()) {                                      // a texture's animation: {next, id, animation, pictures, palettes, how many of each}
    uint32_t list = 0, lists = 0, p = 0;
    const uint32_t n = f.u16(r + 8), n_pal = f.u16(r + 10);
    if (r < 0xC || !f.pointer(r, &list) || n < 1 || n > 600 || n_pal > 600 || f.u32(r - 8) > 16) continue;
    std::vector<Picture> pics;
    std::vector<Palette> pals;
    bool all = true;
    for (uint32_t i = 0; i < n && all; ++i) { Picture q; all = f.pointer(list + 4 * i, &p) && read_picture(f, p, q); if (all) add(pics, q); }
    if (!all) continue;
    if (n_pal && f.pointer(r + 4, &lists))
      for (uint32_t i = 0; i < n_pal; ++i) { Palette q; if (f.pointer(lists + 4 * i, &p) && read_palette(f, p, q)) add(pals, q); }
    put(std::move(pics), std::move(pals));
  }
  for (const auto& root : f.roots()) {                                   // a picture the code asks for by name, with its palette
    static const char kImage[] = "_image";
    const std::string& name = root.first;
    if (name.size() <= sizeof kImage - 1 || name.compare(name.size() - (sizeof kImage - 1), sizeof kImage - 1, kImage) != 0) continue;
    Picture q;
    if (!read_picture(f, root.second, q)) continue;
    std::vector<Palette> pals;
    if (indexed(q.format)) {                                             // "GrdKraidAntenna2_C8_image" goes with "GrdKraidAntenna2_tlut_desc"
      const size_t cut = name.rfind('_', name.size() - sizeof kImage);
      uint32_t desc = 0;
      Palette pal;
      if (cut != std::string::npos && f.root(name.substr(0, cut) + "_tlut_desc", &desc) && read_palette(f, desc, pal)) pals.push_back(pal);
    }
    put({q}, std::move(pals));
  }
  if (!rest.surfaces.empty()) out.push_back(std::move(rest));
}

}  // namespace

namespace {
// An effect file's models that skins colour: which of its table's (eff<X>DataTable: two banks, then 20 bytes a model: a
// lifetime, its joint, its animations).
struct Effects { const char* file; int subjects[2]; int models[6]; };   // (-1 ends them)
constexpr Effects kEffects[] = {
    // Fox's and Falco's: the Reflector held, its start, a reflect (0xBB8..0xBBA); Fire Fox or Fire Bird charging and flying
    // (0xBBB, 0xBBC); the Blaster's flash (0xBBD). The Illusion's streak is particles, which have no model to colour.
    {"EfFxData.dat", {2, 20}, {0, 1, 2, 3, 4, 5}},
};
}  // namespace

const char* effect_file(int subject) {
  for (const Effects& e : kEffects) for (int s : e.subjects) if (s == subject) return e.file;
  return nullptr;
}

std::vector<Part> scan_effects(const DatFile& f, const std::string& file) {
  std::vector<Part> out;
  auto lower = [](std::string n) { n = n.substr(0, n.find('.')); for (char& c : n) c = (char)std::tolower((unsigned char)c); return n; };
  if (f.roots().empty()) return out;
  const uint32_t table = f.roots()[0].second;
  for (const Effects& e : kEffects) {
    if (lower(e.file) != lower(file.substr(file.find_last_of('/') == std::string::npos ? 0 : file.find_last_of('/') + 1))) continue;
    for (int model : e.models) {
      if (model < 0) break;
      const uint32_t desc = table + 8 + 0x14u * (uint32_t)model;
      uint32_t joint = 0, anim = 0;
      if (!f.pointer(desc + 4, &joint)) continue;
      Part p;
      p.kind = Part::Article;
      p.file = file;
      p.joint = joint;
      p.index = 100 + model;
      std::vector<uint32_t> anims;
      if (f.pointer(desc + 12, &anim)) anims.push_back(anim);
      scan(f, p, anims, true);
      if (!p.surfaces.empty()) out.push_back(p);
    }
  }
  return out;
}

std::vector<Part> scan_stage(const DatFile& f, const std::string& file) {
  std::vector<Part> out;
  uint32_t head = 0, groups = 0;
  if (!f.root("map_head", &head) || !f.pointer(head + 8, &groups)) return out;
  const uint32_t n = std::min(f.u32(head + 0xC), 256u);
  for (uint32_t g = 0; g < n; ++g) {
    const uint32_t desc = groups + 0x34 * g;
    uint32_t joint = 0, list = 0;
    if (!f.pointer(desc, &joint)) continue;
    Part p;
    p.kind = Part::Layer;
    p.file = file;
    p.joint = joint;
    p.index = (int)g;
    std::vector<uint32_t> anims;
    if (f.pointer(desc + 8, &list))
      for (uint32_t i = 0; i < 32; ++i) { uint32_t m = 0; if (!f.pointer(list + 4 * i, &m)) break; anims.push_back(m); }
    scan(f, p, anims, true);
    if (!p.surfaces.empty()) out.push_back(p);
  }
  uint32_t star = 0;
  if (f.root("GrdIzumiStar_TopN_joint", &star)) {   // Fountain of Dreams' stars, a model of their own
    Part p;
    p.kind = Part::Layer; p.file = file; p.joint = star; p.index = -1;
    scan(f, p, {}, true);   // (a stage's grey pictures take their colours from their textures' own stages too: clouds)
    if (!p.surfaces.empty()) out.push_back(p);
  }
  stage_rest(f, file, out);
  // The fog: a group's HSD_FogDesc (its +0x1C), whose color is four bytes at +0x10. What is far takes it, and so does
  // the picture behind everything.
  {
    Part fog;
    fog.kind = Part::Layer; fog.file = file; fog.joint = 0; fog.index = kStageFog;
    for (uint32_t g = 0; g < n; ++g) {
      uint32_t fd = 0;
      if (!f.pointer(groups + 0x34 * g + 0x1C, &fd) || !f.bytes(fd, 0x14)) continue;
      bool have = false;
      for (const Surface& x : fog.surfaces) have = have || x.at == fd + 0x10;
      if (have) continue;
      Surface x;
      x.kind = Surface::Flat;
      x.at = fd + 0x10;
      fog.surfaces.push_back(x);
    }
    if (!fog.surfaces.empty()) out.push_back(std::move(fog));
  }
  // The lights on the stage: a group's lists (its +0x18: each {a light, its animations}); a light's color is four bytes
  // at its +0xC, and its animation's tracks 9 to 11 are that color's red, green and blue as it changes.
  // "map_plit" has the same lists: the lights on the fighters, which also light a stage's groups that have none of their
  // own (Brinstar Depths' rock, Venom's ground: an orange light there turns any colour red).
  for (int which = 0; which < 2; ++which) {
    Part lights;
    lights.kind = Part::Layer; lights.file = file; lights.joint = 0; lights.index = which ? kStageFighterLights : kStageLights;
    Walk w{f, lights};
    w.places.push_back(0);
    const auto take = [&](uint32_t lists) {
      for (uint32_t i = 0; i < 16; ++i) {
        uint32_t list = 0, desc = 0, anims = 0, anim = 0, ao = 0;
        if (!f.pointer(lists + 4 * i, &list)) break;
        if (!f.pointer(list, &desc) || !f.bytes(desc, 0x10) || (f.u16(desc + 8) & (1u << 5))) continue;   // (none, or hidden)
        bool have = false;
        for (const Surface& x : lights.surfaces) have = have || x.at == desc + 0xC;
        if (have) continue;
        Surface x;
        x.kind = Surface::Flat;
        x.at = desc + 0xC;
        lights.surfaces.push_back(x);
        if (f.pointer(list + 4, &anims) && f.pointer(anims, &anim) && f.pointer(anim + 4, &ao)) w.keys(ao, 9, 0, 0);
      }
    };
    uint32_t lists = 0;
    if (which) { if (f.root("map_plit", &lists)) take(lists); }
    else for (uint32_t g = 0; g < n; ++g) if (f.pointer(groups + 0x34 * g + 0x18, &lists)) take(lists);
    if (!lights.surfaces.empty()) out.push_back(std::move(lights));
  }
  return out;
}

std::vector<StageFile> stage_more_files(const std::string& file) {
  std::string stem = file.substr(0, file.find('.'));
  for (char& c : stem) c = (char)std::tolower((unsigned char)c);
  if (stem == "grps") return {{"GrPs1.dat", "Fire"}, {"GrPs2.dat", "Grass"}, {"GrPs3.dat", "Water"}, {"GrPs4.dat", "Rock"}};
  return {};
}

// ---------------------------------------------------------------- a skin
const Edit* Skin::find(const std::string& file, uint32_t part, bool whole, uint32_t at) const {
  for (const Edit& e : edits) if (e.whole == whole && e.file == file && (whole ? e.part == part : e.at == at)) return &e;
  return nullptr;
}
Edit* Skin::find(const std::string& file, uint32_t part, bool whole, uint32_t at) {
  return const_cast<Edit*>(static_cast<const Skin*>(this)->find(file, part, whole, at));
}
bool Skin::changes(const std::string& file) const {
  for (const Edit& e : edits) if (e.file == file && e.changes()) return true;
  return false;
}

std::vector<Rgb> colours_of(const DatFile& f, const Surface& s) {
  std::map<uint16_t, double> counted;
  count(f, s, counted);
  if (s.kind == Surface::Material || s.kind == Surface::Flat) {   // its one colour, exactly
    const uint8_t* b = f.bytes(s.kind == Surface::Material ? s.at + 4 : s.at, 4);
    return b ? std::vector<Rgb>{{b[0], b[1], b[2]}} : std::vector<Rgb>{};
  }
  return main_colours(counted);
}
std::vector<Rgb> colours_of(const DatFile& f, const std::vector<Surface>& s) {
  std::map<uint16_t, double> counted;
  for (const Surface& x : s) if (!x.shine) count(f, x, counted);
  if (counted.empty()) for (const Surface& x : s) count(f, x, counted);
  return main_colours(counted);
}

// ---------------------------------------------------------------- recolouring
// CMPR, a sub-block (two RGB565 ends and 2-bit indices): the ends recoloured, the indices kept. Which end is larger
// says whether the block has four colours or three and a clear one, so ends that come out the other way round are
// swapped, their indices with them.
void recolour_block(uint8_t* b, Recolour& rc) {
  const uint16_t a0 = be16(b), a1 = be16(b + 2);
  uint16_t c0 = rc.rgb565(a0), c1 = rc.rgb565(a1);
  if (c0 == a0 && c1 == a1) return;
  const bool four = a0 > a1;
  uint8_t map[4] = {0, 1, 2, 3};
  if (four && c0 == c1) map[1] = map[2] = map[3] = 0;   // one colour now: nothing may fall on the clear one
  else if (four && c0 < c1) { std::swap(c0, c1); map[0] = 1; map[1] = 0; map[2] = 3; map[3] = 2; }
  else if (!four && c0 > c1) { std::swap(c0, c1); map[0] = 1; map[1] = 0; }
  put16(b, c0);
  put16(b + 2, c1);
  for (int i = 4; i < 8; ++i) b[i] = (uint8_t)(map[b[i] >> 6] << 6 | map[b[i] >> 4 & 3] << 4 | map[b[i] >> 2 & 3] << 2 | map[b[i] & 3]);
}

Recolour::Recolour(const std::vector<Change>& colours) {
  for (const Change& c : colours) {
    Source s;
    s.from[0] = c.from.r; s.from[1] = c.from.g; s.from[2] = c.from.b;
    s.to[0] = c.to.r; s.to[1] = c.to.g; s.to[2] = c.to.b;
    s.lum = lum(s.from);
    s.same = c.from == c.to;
    if (!s.same) idle_ = false;
    sources_.push_back(s);
  }
}
Rgb Recolour::operator()(Rgb p) const {
  if (idle_) return p;
  const float c[3] = {(float)p.r, (float)p.g, (float)p.b};
  const float l = lum(c);
  float total = 0, add[3] = {0, 0, 0};
  for (const Source& s : sources_) {
    // How far it is from being a shade of the source; how light the two are settles it between sources alike.
    float a[3], b[3];
    shade(s.from, l, s.lum, b);
    const float dl = 0.3f * (l - s.lum), d = apart(c, b) + dl * dl + 30.0f, w = 1.0f / (d * d * d);
    total += w;
    if (s.same) continue;
    recast(s.from, s.to, c, a);
    for (int k = 0; k < 3; ++k) add[k] += w * (a[k] - c[k]);
  }
  if (!(total > 0)) return p;
  return {to8(c[0] + add[0] / total), to8(c[1] + add[1] / total), to8(c[2] + add[2] / total)};
}
uint16_t Recolour::rgb565(uint16_t v) {
  if (idle_) return v;
  if (seen_.empty()) seen_.assign(65536, 0);
  uint32_t& e = seen_[v];
  if (!e) {
    const Rgb was = from565(v), now = (*this)(was);
    e = 0x10000u | (now == was ? v : to565(now));
  }
  return (uint16_t)e;
}

// The colours of the surface's meshes' materials that tint it (Surface::tints, three bytes each): each goes as the one of
// the surface's own colours nearest it goes, so a coat made green hasn't the purple gleam of the coat it was.
void specular_bytes(const DatFile& f, const Surface& s, const std::vector<Change>* colours, const std::vector<Place>* places, std::vector<Write>& out) {
  if (s.tints.empty()) return;
  std::vector<Change> ways;
  if (places && s.kind == Surface::Texture && !s.by_colour) {   // by its places (split for them anyway)
    const std::shared_ptr<const PlaceMap> m = places_of(f, s);
    if (!m->places.empty()) {
      const std::vector<Rgb> now = place_colours(*m, places, colours);
      for (size_t i = 0; i < now.size() && i < m->places.size(); ++i) ways.push_back({m->places[i].colour, now[i]});
    }
  }
  if (ways.empty() && colours) ways = *colours;
  for (uint32_t tint : s.tints) {
    const uint8_t* b = f.bytes(tint, 3);
    if (!b) continue;
    const Rgb was{b[0], b[1], b[2]};
    Rgb now = was;
    const float c[3] = {(float)was.r, (float)was.g, (float)was.b};
    const Change* way = nullptr;
    float best = 1e9f;
    for (const Change& w : ways) {
      const float a[3] = {(float)w.from.r, (float)w.from.g, (float)w.from.b}, d = unlike(a, c);
      if (d < best) { best = d; way = &w; }
    }
    if (way && way->from != way->to) now = Recolour({*way})(was);
    out.push_back({tint, {now.r, now.g, now.b}});
  }
}

void surface_bytes(const DatFile& f, const Surface& s, const std::vector<Change>* colours, std::vector<Write>& out, const std::vector<Place>* places) {
  specular_bytes(f, s, colours, places, out);
  if (s.kind == Surface::Texture && places && place_bytes(f, s, colours, *places, out)) return;
  Recolour rc(colours ? *colours : std::vector<Change>{});
  auto take = [&](uint32_t at, uint32_t n) -> std::vector<uint8_t>* {
    const uint8_t* b = f.bytes(at, n);
    if (!b) return nullptr;
    out.push_back({at, std::vector<uint8_t>(b, b + n)});
    return &out.back().bytes;
  };
  auto flat = [&](uint8_t* p) { const Rgb c = rc({p[0], p[1], p[2]}); p[0] = c.r; p[1] = c.g; p[2] = c.b; };
  switch (s.kind) {
    case Surface::Texture:
      for (const Palette& p : s.palettes)
        if (p.format != 0)
          if (std::vector<uint8_t>* b = take(p.at, p.entries * 2); b && !rc.idle()) recolour_picture(b->data(), b->size(), p.format == 1 ? RGB565 : RGB5A3, rc);
      for (const Picture& p : s.pictures)
        if (indexed(p.format)) { if (!s.by_colour) take(p.at, p.bytes); }   // as on the disc: another skin's places may be in them
        else if (!grey(p.format))
          if (std::vector<uint8_t>* b = take(p.at, p.bytes); b && !rc.idle()) recolour_picture(b->data(), b->size(), p.format, rc);
      break;
    case Surface::Material:   // ambient (nearly black or grey: it takes the diffuse's change as a shade of it), diffuse
      if (std::vector<uint8_t>* b = take(s.at, 8); b && !rc.idle()) { flat(b->data()); flat(b->data() + 4); }
      break;
    case Surface::Vertex:
      // (Colours the draws hold themselves: each one written alone. A model's meshes are not in the file in the order
      // their joint has them, and two meshes' draws lie between each other's.)
      if (!s.spots.empty()) {
        for (uint32_t at : s.spots)
          if (std::vector<uint8_t>* b = take(at, vertex_size(s.component)); b && !rc.idle()) {
            const Rgb was = vertex_get(b->data(), s.component), now = rc(was);
            if (now != was) vertex_put(b->data(), s.component, now);
          }
      } else if (std::vector<uint8_t>* b = s.count ? take(s.at, (s.count - 1) * s.stride + vertex_size(s.component)) : nullptr; b && !rc.idle()) {
        for (uint32_t i = 0; i < s.count; ++i) {
          uint8_t* p = b->data() + i * s.stride;
          const Rgb was = vertex_get(p, s.component), now = rc(was);
          if (now != was) vertex_put(p, s.component, now);
        }
      }
      break;
    case Surface::Flat:
      if (std::vector<uint8_t>* b = take(s.at, 4); b && !rc.idle()) flat(b->data());
      break;
    case Surface::Keys:   // each track's keys: the colour the animation has at that key's frame, changed, and its part of it
      for (int k = 0; k < 3; ++k)
        for (size_t i = 0; i < s.keys[k].size() && i < s.key_time[k].size(); ++i) {
          const Rgb was = keys_colour(f, s, s.key_time[k][i]), now = rc.idle() ? was : rc(was);
          const uint8_t to[3] = {now.r, now.g, now.b}, from[3] = {was.r, was.g, was.b};
          if (std::vector<uint8_t>* b = take(s.keys[k][i], key_size(s.key_form[k])); b && to[k] != from[k]) key_put(b->data(), s.key_form[k], (float)to[k] / 255.0f);
        }
      break;
  }
}

const std::vector<Change>* edit_for(const Skin& skin, const Part& part, const Surface& s) {
  const Edit* e = skin.find(part.file, part.joint, false, s.at);
  if ((!e || e->colours.empty()) && !s.shine) e = skin.find(part.file, part.joint, true, 0);
  if (!e) return nullptr;
  for (const Change& c : e->colours) if (c.from != c.to) return &e->colours;
  return nullptr;
}
const std::vector<Place>* places_for(const Skin& skin, const Part& part, const Surface& s) {
  if (s.kind != Surface::Texture || s.by_colour) return nullptr;
  const Edit* e = skin.find(part.file, part.joint, false, s.at);
  return e && !e->places.empty() ? &e->places : nullptr;
}

std::vector<Change> followed(const DatFile& f, const Skin& skin, const Part& part, const Surface& s) {
  std::vector<Change> out;
  if (part.kind != Part::Layer || (s.kind != Surface::Vertex && s.kind != Surface::Material) || edit_for(skin, part, s)) return out;
  const auto hue = [](Rgb c, float* strength) {
    const float r = c.r, g = c.g, b = c.b, hi = std::max({r, g, b}), lo = std::min({r, g, b}), d = hi - lo;
    *strength = d;
    if (d < 1) return 0.0f;
    const float h = hi == r ? std::fmod((g - b) / d + 6.0f, 6.0f) : hi == g ? (b - r) / d + 2.0f : (r - g) / d + 4.0f;
    return h * 60.0f;
  };
  bool any = false;
  for (Rgb mine : colours_of(f, {s})) {
    Change c{mine, mine};
    float strong = 0, best = 30.0f;                    // degrees: the same hue
    const float h = hue(mine, &strong);
    if (strong >= 48)                                   // (a grey has no hue to follow by)
      for (const Surface& other : part.surfaces) {
        if (other.kind != Surface::Texture || other.at == s.at) continue;
        const Edit* e = skin.find(part.file, part.joint, false, other.at);
        if (!e) continue;
        for (const Change& x : e->colours) {
          float xs = 0;
          const float xh = hue(x.from, &xs);
          float apart = std::fabs(xh - h);
          apart = std::min(apart, 360.0f - apart);
          if (x.from == x.to || xs < 48 || apart >= best) continue;
          best = apart;
          c.to = Recolour({{x.from, x.to}})(mine);
        }
      }
    any = any || c.to != c.from;
    out.push_back(c);
  }
  if (!any) out.clear();
  return out;
}

std::vector<Write> file_bytes(const DatFile& f, const std::vector<Part>& parts, const Skin* skin) {
  // Two surfaces can share a picture (one tree shows it alone, another animates through it): the first with an edit
  // has it, and what is not edited is written first.
  std::vector<Write> plain, edited;
  for (const Part& p : parts)
    for (const Surface& s : p.surfaces) {
      const std::vector<Change>* c = skin ? edit_for(*skin, p, s) : nullptr;
      const std::vector<Place>* at = skin ? places_for(*skin, p, s) : nullptr;
      const std::vector<Change> follows = skin && !c && !at ? followed(f, *skin, p, s) : std::vector<Change>();
      if (!follows.empty()) c = &follows;
      surface_bytes(f, s, c, c || at ? edited : plain, at);
    }
  std::set<uint32_t> done;
  std::vector<Write> out;
  for (std::vector<Write>* v : {&edited, &plain})
    for (Write& w : *v) if (done.insert(w.at).second) out.push_back(std::move(w));
  // In the file's order where they overlap: edited ones last.
  std::reverse(out.begin(), out.end());
  return out;
}

// ---------------------------------------------------------------- a fighter's files
namespace {
// By external id, then Nana: the letters of the fighter's files and of their costumes', in the game's order.
struct Files { const char* code; const char* costumes[6]; };
const Files kFiles[27] = {
    {"Ca", {"Nr", "Gy", "Re", "Wh", "Gr", "Bu"}}, {"Dk", {"Nr", "Bk", "Re", "Bu", "Gr"}}, {"Fx", {"Nr", "Or", "La", "Gr"}},
    {"Gw", {"Nr", "Nr", "Nr", "Nr"}},   // one file: his costumes are colours of his own data
    {"Kb", {"Nr", "Ye", "Bu", "Re", "Gr", "Wh"}}, {"Kp", {"Nr", "Re", "Bu", "Bk"}}, {"Lk", {"Nr", "Re", "Bu", "Bk", "Wh"}},
    {"Lg", {"Nr", "Wh", "Aq", "Pi"}}, {"Mr", {"Nr", "Ye", "Bk", "Bu", "Gr"}}, {"Ms", {"Nr", "Re", "Gr", "Bk", "Wh"}},
    {"Mt", {"Nr", "Re", "Bu", "Gr"}}, {"Ns", {"Nr", "Ye", "Bu", "Gr"}}, {"Pe", {"Nr", "Ye", "Wh", "Bu", "Gr"}},
    {"Pk", {"Nr", "Re", "Bu", "Gr"}}, {"Pp", {"Nr", "Gr", "Or", "Re"}}, {"Pr", {"Nr", "Re", "Bu", "Gr", "Ye"}},
    {"Ss", {"Nr", "Pi", "Bk", "Gr", "La"}}, {"Ys", {"Nr", "Re", "Bu", "Ye", "Pi", "Aq"}}, {"Zd", {"Nr", "Re", "Bu", "Gr", "Wh"}},
    {"Sk", {"Nr", "Re", "Bu", "Gr", "Wh"}}, {"Fc", {"Nr", "Re", "Bu", "Gr"}}, {"Cl", {"Nr", "Re", "Bu", "Wh", "Bk"}},
    {"Dr", {"Nr", "Re", "Bu", "Gr", "Bk"}}, {"Fe", {"Nr", "Re", "Bu", "Gr", "Ye"}}, {"Pc", {"Nr", "Re", "Bu", "Gr"}},
    {"Gn", {"Nr", "Re", "Bu", "Gr", "La"}}, {"Nn", {"Nr", "Ye", "Aq", "Wh"}}};
}  // namespace

std::string costume_file(int subject, int costume) {
  if (costume < 0 || costume >= costumes_of(subject)) return {};
  return std::string("Pl") + kFiles[subject].code + kFiles[subject].costumes[costume] + ".dat";
}
int costumes_of(int subject) {
  if (subject < 0 || subject > 26) return 0;
  int n = 0;
  while (n < 6 && kFiles[subject].costumes[n]) ++n;
  return n;
}
int subject_of(const std::string& file) {
  if (file.size() < 4) return -1;
  auto low = [](char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; };
  if (low(file[0]) != 'p' || low(file[1]) != 'l') return -1;
  for (int i = 0; i < 27; ++i) if (low(kFiles[i].code[0]) == low(file[2]) && low(kFiles[i].code[1]) == low(file[3])) return i;
  return -1;
}

bool skeleton_of(const DatFile& from, const DatFile& to, std::vector<Write>& out) {
  auto joint = [](const DatFile& f, uint32_t* at) {
    for (const auto& r : f.roots())
      if (r.first.size() > 6 && r.first.compare(r.first.size() - 6, 6, "_joint") == 0 && r.first.find("matanim") == std::string::npos) { *at = r.second; return true; }
    return false;
  };
  uint32_t a = 0, b = 0;
  if (!joint(from, &a) || !joint(to, &b)) return false;
  // HSD_Joint: class, flags, child, next, _, then its turn, size and place: nine floats at 0x14.
  std::vector<std::pair<uint32_t, uint32_t>> left{{a, b}};
  for (int n = 0; !left.empty(); ++n) {
    if (n > 4000) return false;
    const auto [x, y] = left.back();
    left.pop_back();
    const uint8_t* p = from.bytes(x + 0x14, 0x24);
    const uint8_t* q = to.bytes(y + 0x14, 0x24);
    if (!p || !q) return false;
    if (std::memcmp(p, q, 0x24)) out.push_back({y + 0x14, std::vector<uint8_t>(p, p + 0x24)});
    for (uint32_t k : {8u, 0xCu}) {
      uint32_t i = 0, j = 0;
      const bool hi = from.pointer(x + k, &i), hj = to.pointer(y + k, &j);
      if (hi != hj) return false;
      if (hi) left.push_back({i, j});
    }
  }
  return true;
}

// ---------------------------------------------------------------- looking at a picture
uint32_t picture_bytes(uint32_t w, uint32_t h, uint32_t format) { return level_bytes(w, h, format); }
std::vector<uint8_t> decode(const DatFile& f, const Picture& p, const Palette* pal) {
  std::vector<uint8_t> out((size_t)p.width * p.height * 4, 0);
  const uint8_t* b = f.bytes(p.at, p.bytes);
  if (!b) return out;
  auto put = [&](uint32_t x, uint32_t y, Rgb c, uint8_t a) { if (x < p.width && y < p.height) { uint8_t* o = &out[((size_t)y * p.width + x) * 4]; o[0] = c.r; o[1] = c.g; o[2] = c.b; o[3] = a; } };
  auto entry = [&](uint32_t i, Rgb& c, uint8_t& a) {
    a = 255;
    if (!pal || i >= pal->entries) { c = {}; a = 0; return; }
    const uint16_t v = f.u16(pal->at + 2 * i);
    if (pal->format == 1) c = from565(v);
    else if (pal->format == 2) { c = from5a3(v); if (!(v & 0x8000)) a = (uint8_t)((v >> 12 & 7) * 36); }
    else { c = {(uint8_t)v, (uint8_t)v, (uint8_t)v}; a = (uint8_t)(v >> 8); }
  };
  uint32_t bw = 4, bh = 4;
  if (p.format == I4 || p.format == CI4 || p.format == CMPR) { bw = 8; bh = 8; } else if (p.format == I8 || p.format == IA4 || p.format == CI8) bw = 8;
  const uint8_t* at = b;
  const uint8_t* end = b + p.bytes;
  const uint32_t tile = p.format == RGBA8 ? 64 : 32;
  for (uint32_t ty = 0; ty < p.height; ty += bh)
    for (uint32_t tx = 0; tx < p.width && at + tile <= end; tx += bw, at += tile) {
      if (p.format == CMPR) {
        for (int k = 0; k < 4; ++k) {
          const uint8_t* s = at + 8 * k;
          const uint16_t c0 = be16(s), c1 = be16(s + 2);
          const Rgb a0 = from565(c0), a1 = from565(c1);
          Rgb c[4] = {a0, a1};
          auto mix = [&](int m, int n, int d) { return Rgb{(uint8_t)((a0.r * m + a1.r * n) / d), (uint8_t)((a0.g * m + a1.g * n) / d), (uint8_t)((a0.b * m + a1.b * n) / d)}; };
          if (c0 > c1) { c[2] = mix(2, 1, 3); c[3] = mix(1, 2, 3); } else { c[2] = mix(1, 1, 2); c[3] = c[2]; }
          for (uint32_t y = 0; y < 4; ++y)
            for (uint32_t x = 0; x < 4; ++x) { const int i = s[4 + y] >> (6 - 2 * x) & 3; put(tx + x + 4 * (k & 1), ty + y + 4 * (uint32_t)(k >> 1), c[i], c0 <= c1 && i == 3 ? 0 : 255); }
        }
        continue;
      }
      for (uint32_t i = 0; i < bw * bh; ++i) {
        const uint32_t x = tx + i % bw, y = ty + i / bw;
        Rgb c;
        uint8_t a = 255;
        switch (p.format) {
          case I4: { const uint8_t v = (uint8_t)((i & 1 ? at[i / 2] & 15 : at[i / 2] >> 4) * 17); c = {v, v, v}; break; }
          case I8: c = {at[i], at[i], at[i]}; break;
          case IA4: { const uint8_t v = (uint8_t)((at[i] & 15) * 17); c = {v, v, v}; a = (uint8_t)((at[i] >> 4) * 17); break; }
          case IA8: c = {at[2 * i + 1], at[2 * i + 1], at[2 * i + 1]}; a = at[2 * i]; break;
          case RGB565: c = from565(be16(at + 2 * i)); break;
          case RGB5A3: { const uint16_t v = be16(at + 2 * i); c = from5a3(v); if (!(v & 0x8000)) a = (uint8_t)((v >> 12 & 7) * 36); break; }
          case RGBA8: c = {at[2 * i + 1], at[32 + 2 * i], at[33 + 2 * i]}; a = at[2 * i]; break;
          case CI4: entry(i & 1 ? at[i / 2] & 15 : at[i / 2] >> 4, c, a); break;
          case CI8: entry(at[i], c, a); break;
          default: a = 0; break;
        }
        put(x, y, c, a);
      }
    }
  return out;
}

// ---------------------------------------------------------------- saved form
std::string hex(Rgb c) { char b[8]; std::snprintf(b, sizeof b, "%02X%02X%02X", c.r, c.g, c.b); return b; }
namespace {
bool unhex(const std::string& s, Rgb& c) {
  if (s.size() != 6) return false;
  uint32_t v = 0;
  for (char ch : s) {
    const int d = ch >= '0' && ch <= '9' ? ch - '0' : ch >= 'A' && ch <= 'F' ? ch - 'A' + 10 : ch >= 'a' && ch <= 'f' ? ch - 'a' + 10 : -1;
    if (d < 0) return false;
    v = v << 4 | (uint32_t)d;
  }
  c = {(uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v};
  return true;
}
// A disc file's name and nothing else: letters, digits, one dot.
bool file_name(const std::string& s) {
  if (s.size() < 5 || s.size() > 24) return false;
  for (char c : s) if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '_')) return false;
  return (s.compare(0, 2, "Pl") == 0 || s.compare(0, 2, "Gr") == 0 || s.compare(0, 2, "Ef") == 0) && s.find("..") == std::string::npos;
}
// Whether a skin of that subject may name that file: a fighter's own (Pl), a stage's (Gr), or the effect file the
// fighter's own effects are in (effect_file: Fox's and Falco's Reflector and fire).
bool file_of(const std::string& file, bool stage, int subject) {
  if (file.compare(0, 2, stage ? "Gr" : "Pl") == 0) return true;
  const char* effects = stage ? nullptr : effect_file(subject);
  return effects && file == effects;
}
}  // namespace

std::string to_json(const Skin& s, bool pretty) {
  using json = nlohmann::json;
  json edits = json::array();
  bool placed = false;
  for (const Edit& e : s.edits) {
    json colours = json::array();
    for (const Change& c : e.colours) colours.push_back(hex(c.from) + ">" + hex(c.to));
    json j = {{"file", e.file}, {"part", e.part}, {"colours", colours}};
    if (!e.whole) j["at"] = e.at;
    if (!e.whole && !e.places.empty()) {
      json list = json::array();
      for (const Place& p : e.places) list.push_back(std::to_string(p.picture) + "," + std::to_string(p.x) + "," + std::to_string(p.y) + ">" + hex(p.to));
      j["places"] = list;
      placed = true;
    }
    edits.push_back(j);
  }
  const bool sourced = (s.stage || s.slot) && !s.source.sha256.empty();
  json j = {{"format", sourced ? 4 : placed ? 3 : s.slot || !s.pictures.empty() ? 2 : 1}, {"id", s.id}, {"name", s.name}, {"kind", s.stage ? "stage" : "fighter"}, {"subject", s.subject}, {"edits", edits}};
  if (!s.stage) {
    j["costume"] = s.costume;
    if (s.slot) j["slot"] = s.slot;
    if (!s.pictures.empty()) {
      json list = json::array();
      for (const PartColour& c : s.pictures) list.push_back({{"on", c.portrait ? "portrait" : "stock"}, {"x", c.x}, {"y", c.y}, {c.like ? "like" : "colour", hex(c.colour)}});
      j["pictures"] = list;
    }
  }
  if (sourced) j["from"] = {{"sha256", s.source.sha256}, {"id", s.source.id}, {"mod", s.source.mod}};
  return j.dump(pretty ? 1 : -1, ' ', false, json::error_handler_t::replace);
}

bool from_json(const std::string& text, Skin& out) {
  using json = nlohmann::json;
  if (text.size() > kSkinBytesMax) return false;
  const json j = json::parse(text, nullptr, false);
  if (!j.is_object()) return false;
  auto number = [](const json& o, const char* key, int64_t least, int64_t most, int64_t& v) {
    const auto it = o.find(key);
    if (it == o.end() || !it->is_number_integer()) return false;
    v = it->get<int64_t>();
    return v >= least && v <= most;
  };
  auto words = [](const json& o, const char* key) { const auto it = o.find(key); return it != o.end() && it->is_string() ? it->get<std::string>() : std::string(); };
  int64_t v = 0;
  if (!number(j, "format", 1, kFormat, v)) return false;   // a newer one says things this version can't draw
  Skin s;
  const std::string kind = words(j, "kind");
  if (kind != "fighter" && kind != "stage") return false;
  s.stage = kind == "stage";
  if (!number(j, "subject", 0, s.stage ? 32 : 26, v)) return false;
  s.subject = (int)v;
  if (!s.stage) { if (!number(j, "costume", 0, 5, v)) return false; s.costume = (int)v; }
  if (!s.stage && j.find("slot") != j.end()) { if (!number(j, "slot", 0, kSlots, v)) return false; s.slot = (int)v; }
  if (const auto from = j.find("from"); from != j.end()) {   // made on a downloaded file: an added costume's, or a stage's
    if ((!s.stage && !s.slot) || !from->is_object()) return false;
    s.source.sha256 = words(*from, "sha256");
    if (s.source.sha256.size() != 64) return false;
    for (char c : s.source.sha256) if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    if (!number(*from, "id", 1, 0x7FFFFFFF, v)) return false;
    s.source.id = v;
    if (!number(*from, "mod", 1, 0x7FFFFFFF, v)) return false;
    s.source.mod = v;
  }
  if (const auto list = j.find("pictures"); !s.stage && list != j.end()) {
    if (!list->is_array() || list->size() > kPicturesMax) return false;
    for (const json& e : *list) {
      if (!e.is_object()) return false;
      PartColour c;
      const std::string on = words(e, "on");
      if (on != "stock" && on != "portrait") return false;
      c.portrait = on == "portrait";
      if (!number(e, "x", 0, 255, v)) return false;
      c.x = (int)v;
      if (!number(e, "y", 0, 255, v)) return false;
      c.y = (int)v;
      c.like = e.find("like") != e.end();
      if (!unhex(words(e, c.like ? "like" : "colour"), c.colour)) return false;
      s.pictures.push_back(c);
    }
  }
  for (char c : words(j, "id")) if (s.id.size() < 32 && ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z'))) s.id += c;
  for (char c : words(j, "name")) if (s.name.size() < kNameMax && c >= ' ' && c < 127) s.name += c;
  const auto edits = j.find("edits");
  if (edits == j.end() || !edits->is_array() || edits->size() > kEditsMax) return false;
  for (const json& e : *edits) {
    if (!e.is_object()) return false;
    Edit x;
    x.file = words(e, "file");
    if (!file_name(x.file) || !file_of(x.file, s.stage, s.subject)) return false;
    if (!number(e, "part", 0, 0x7FFFFFFF, v)) return false;
    x.part = (uint32_t)v;
    x.whole = e.find("at") == e.end();
    if (!x.whole) { if (!number(e, "at", 0, 0x7FFFFFFF, v)) return false; x.at = (uint32_t)v; }
    const auto colours = e.find("colours");
    if (colours == e.end() || !colours->is_array() || colours->size() > 16) return false;
    for (const json& c : *colours) {
      if (!c.is_string()) return false;
      const std::string t = c.get<std::string>();
      Change ch;
      if (t.size() != 13 || t[6] != '>' || !unhex(t.substr(0, 6), ch.from) || !unhex(t.substr(7), ch.to)) return false;
      x.colours.push_back(ch);
    }
    if (const auto places = e.find("places"); places != e.end()) {
      if (x.whole || !places->is_array() || places->size() > kPlacesMax) return false;
      for (const json& c : *places) {                   // "picture,x,y>RRGGBB"
        if (!c.is_string()) return false;
        const std::string t = c.get<std::string>();
        const size_t end = t.find('>');
        Place p;
        if (end == std::string::npos || end > 16 || !unhex(t.substr(end + 1), p.to)) return false;
        int* const to[3] = {&p.picture, &p.x, &p.y};
        int k = 0, digits = 0;
        for (size_t i = 0; i < end; ++i) {
          if (t[i] == ',') { if (!digits || ++k > 2) return false; digits = 0; continue; }
          if (t[i] < '0' || t[i] > '9' || ++digits > 4) return false;
          *to[k] = *to[k] * 10 + (t[i] - '0');
        }
        if (k != 2 || !digits || p.picture > 255 || p.x > 1023 || p.y > 1023) return false;
        x.places.push_back(p);
      }
    }
    s.edits.push_back(std::move(x));
  }
  out = std::move(s);
  return true;
}

}  // namespace cosmetics
