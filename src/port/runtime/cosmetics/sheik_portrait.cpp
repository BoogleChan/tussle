// Cosmetics, module sheik_portrait (sheik_portrait.h). Layouts: the decomp's src/sysdolphin/baselib.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "sheik_portrait.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <map>

namespace cosmetics {
namespace {

constexpr int kWidth = 136, kHeight = 188, kFine = 3;                     // drawn three times as large, then averaged
constexpr float kPose = 80.0f;                                            // Win1's frame: the pose it holds
constexpr float kFov = 20.0f, kSeen = 7.0f, kEyeX = -0.75f, kEyeY = 10.2f;   // how much of her is seen, and its middle
constexpr float kLight = 0.57735027f;                                     // Ground_803E06C8: one white light, from (1, 1, 1)
constexpr int kShadowX = 11, kShadowY = 10;                               // the vanilla portraits': black, this far left and down
constexpr float kShadow = 0.4f;
constexpr int kMost = 4096;                                               // of anything a file counts

struct Vec { float x = 0, y = 0, z = 0; };
struct Mat {   // three rows of four
  float m[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
  Vec point(Vec v) const { return {m[0] * v.x + m[1] * v.y + m[2] * v.z + m[3], m[4] * v.x + m[5] * v.y + m[6] * v.z + m[7], m[8] * v.x + m[9] * v.y + m[10] * v.z + m[11]}; }
  Vec turn(Vec v) const { return {m[0] * v.x + m[1] * v.y + m[2] * v.z, m[4] * v.x + m[5] * v.y + m[6] * v.z, m[8] * v.x + m[9] * v.y + m[10] * v.z}; }
};
Mat operator*(const Mat& a, const Mat& b) {
  Mat o;
  for (int r = 0; r < 3; ++r)
    for (int c = 0; c < 4; ++c)
      o.m[r * 4 + c] = a.m[r * 4] * b.m[c] + a.m[r * 4 + 1] * b.m[4 + c] + a.m[r * 4 + 2] * b.m[8 + c] + (c == 3 ? a.m[r * 4 + 3] : 0);
  return o;
}
Mat inverse(const Mat& a) {
  const float* m = a.m;
  const float d = m[0] * (m[5] * m[10] - m[6] * m[9]) - m[1] * (m[4] * m[10] - m[6] * m[8]) + m[2] * (m[4] * m[9] - m[5] * m[8]);
  Mat o;
  if (std::fabs(d) < 1e-12f) return o;
  const float i = 1 / d;
  o.m[0] = (m[5] * m[10] - m[6] * m[9]) * i; o.m[1] = (m[2] * m[9] - m[1] * m[10]) * i; o.m[2] = (m[1] * m[6] - m[2] * m[5]) * i;
  o.m[4] = (m[6] * m[8] - m[4] * m[10]) * i; o.m[5] = (m[0] * m[10] - m[2] * m[8]) * i; o.m[6] = (m[2] * m[4] - m[0] * m[6]) * i;
  o.m[8] = (m[4] * m[9] - m[5] * m[8]) * i; o.m[9] = (m[1] * m[8] - m[0] * m[9]) * i; o.m[10] = (m[0] * m[5] - m[1] * m[4]) * i;
  for (int r = 0; r < 3; ++r) o.m[r * 4 + 3] = -(o.m[r * 4] * m[3] + o.m[r * 4 + 1] * m[7] + o.m[r * 4 + 2] * m[11]);
  return o;
}
Vec unit(Vec v) { const float n = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); return n > 0 ? Vec{v.x / n, v.y / n, v.z / n} : v; }
float dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

float f32(const DatFile& f, uint32_t at) { const uint32_t w = f.u32(at); float v; std::memcpy(&v, &w, 4); return std::isfinite(v) ? v : 0.0f; }
int u8(const DatFile& f, uint32_t at) { const uint8_t* b = f.bytes(at, 1); return b ? *b : 0; }
Vec vec(const DatFile& f, uint32_t at) { return {f32(f, at), f32(f, at + 4), f32(f, at + 8)}; }

// ---- an animation's track at a frame (HSD_FObjInterpretAnim)
bool track_at(const uint8_t* b, uint32_t n, int value_format, int slope_format, float start, float frame, float* out) {
  uint32_t i = 0;
  auto number = [&](int format) {
    const int kind = format >> 5;
    float v = 0;
    uint8_t c[4] = {0, 0, 0, 0};
    const uint32_t size = kind == 0 ? 4 : kind <= 2 ? 2 : 1;
    for (uint32_t k = 0; k < size; ++k) c[k] = i < n ? b[i] : 0, ++i;
    if (kind == 0) { const uint32_t w = (uint32_t)c[3] << 24 | (uint32_t)c[2] << 16 | (uint32_t)c[1] << 8 | c[0]; std::memcpy(&v, &w, 4); return v; }
    const int w = c[0] | c[1] << 8;
    v = kind == 1 ? (float)(int16_t)w : kind == 2 ? (float)w : kind == 3 ? (float)(int8_t)c[0] : (float)c[0];
    return v / (float)(1 << (format & 31));
  };
  float t = -start, p0 = 0, p1 = 0, d0 = 0, d1 = 0, t0 = 0, t1 = 0;
  int before = 1, op = 1;
  bool sloped = false, any = false;
  while (i < n) {
    const int code = b[i] & 15;
    int count = b[i] >> 4 & 7, shift = 3;
    while (b[i] & 0x80) { if (++i >= n) break; count |= (b[i] & 0x7F) << shift; shift += 7; }
    ++i;
    for (int k = 0; k <= count && i < n; ++k) {
      if (code == 0 || code > 6) return false;
      const float v = code != 5 ? number(value_format) : 0, s = code == 4 || code == 5 ? number(slope_format) : 0;
      if (code != 5 && t1 > frame && any) { i = n; break; }     // the span the frame is in is known
      before = op; op = code;
      if (code == 1 || code == 2) { p0 = p1; p1 = v; if (!sloped) { d0 = d1; d1 = 0; } sloped = false; t0 = t1; t1 = t; }
      else if (code == 3) { p0 = p1; d0 = d1; p1 = v; d1 = 0; t0 = t1; t1 = t; }
      else if (code == 4) { p0 = p1; p1 = v; d0 = d1; d1 = s; t0 = t1; t1 = t; }
      else if (code == 5) { d0 = d1; d1 = s; op = before; sloped = true; any = true; continue; }
      else { p0 = p1 = v; t0 = t1; t1 = t; }
      any = true;
      if (t1 > frame) { i = n; break; }
      before = op;
      uint32_t wait = 0;
      for (int bits = 0; i < n; bits += 7) { wait |= (uint32_t)(b[i] & 0x7F) << (bits & 31); if (!(b[i++] & 0x80)) break; }
      t += (float)wait;
    }
  }
  if (!any) return false;
  if (frame >= t1) { *out = p1; return true; }
  if (t1 == t0 || before == 1 || before == 6) { *out = p0; return true; }
  const float span = t1 - t0, s = (frame - t0) / span, s2 = s * s, s3 = s2 * s;
  *out = before == 2 ? p0 + (p1 - p0) * s
                     : p0 * (2 * s3 - 3 * s2 + 1) + p1 * (3 * s2 - 2 * s3) + (d0 * (s3 - 2 * s2 + s) + d1 * (s3 - s2)) * span;
  return true;
}

// ---- the model
struct Joint { uint32_t at = 0, flags = 0; int parent = -1; Vec r, s, t; Mat world, bind; bool bound = false; };

bool read_joints(const DatFile& f, uint32_t at, int parent, std::vector<Joint>& out, std::map<uint32_t, int>& by_place, int depth) {
  for (;;) {
    if (out.size() > 500 || depth > 200) return false;
    const int me = (int)out.size();
    Joint j;
    j.at = at; j.parent = parent; j.flags = f.u32(at + 4);
    j.r = vec(f, at + 20); j.s = vec(f, at + 32); j.t = vec(f, at + 44);
    uint32_t bind = 0;
    if (f.pointer(at + 56, &bind)) { j.bound = true; for (int k = 0; k < 12; ++k) j.bind.m[k] = f32(f, bind + 4 * (uint32_t)k); }
    out.push_back(j);
    by_place[at] = me;
    uint32_t next = 0;
    if (f.pointer(at + 8, &next) && !read_joints(f, next, me, out, by_place, depth + 1)) return false;
    if (!f.pointer(at + 12, &at)) return true;
  }
}

// The results pose, from its animation in GmRstMSk.dat: which one PlSk.dat's list names.
bool pose(const DatFile& data, const DatFile& results, std::vector<Joint>& joints) {
  uint32_t list = 0;
  if (data.roots().empty() || !data.pointer(data.roots()[0].second + 0x14, &list)) return false;
  static const char kWanted[] = "_ACTION_Win1_figatree";
  DatFile anim;
  for (uint32_t i = 0; i < 14; ++i, list += 0x18) {
    uint32_t name = 0;
    if (!data.pointer(list, &name)) continue;
    std::string label;
    for (int c; label.size() < 90 && (c = u8(data, name)) != 0; ++name) label += (char)c;
    const size_t n = sizeof kWanted - 1;
    if (label.size() < n || label.compare(label.size() - n, n, kWanted) != 0) continue;
    const uint32_t size = data.u32(list + 8);
    const uint8_t* b = results.bytes(data.u32(list + 4), size);
    if (!b || !anim.load(std::vector<uint8_t>(b, b + size)) || anim.roots().empty()) return false;
    break;
  }
  if (anim.roots().empty()) return false;
  uint32_t nodes = 0, track = 0;
  if (!anim.pointer(anim.roots()[0].second + 12, &nodes) || !anim.pointer(anim.roots()[0].second + 16, &track)) return false;
  for (Joint& j : joints) {
    const int count = u8(anim, nodes++);
    if (count >= 128) break;
    for (int k = 0; k < count; ++k, track += 12) {
      const uint32_t size = anim.u16(track);
      uint32_t at = 0;
      const uint8_t* b = anim.pointer(track + 8, &at) ? anim.bytes(at, size) : nullptr;
      float v = 0;
      if (!b || !track_at(b, size, u8(anim, track + 5), u8(anim, track + 6), (float)(int16_t)anim.u16(track + 2), kPose, &v)) continue;
      const int kind = u8(anim, track + 4);
      float* to = kind >= 1 && kind <= 3 ? &j.r.x + (kind - 1) : kind >= 5 && kind <= 7 ? &j.t.x + (kind - 5) : kind >= 8 && kind <= 10 ? &j.s.x + (kind - 8) : nullptr;
      if (to) *to = v;
    }
  }
  for (Joint& j : joints) {
    const float cx = std::cos(j.r.x), cy = std::cos(j.r.y), cz = std::cos(j.r.z), sx = std::sin(j.r.x), sy = std::sin(j.r.y), sz = std::sin(j.r.z);
    Mat l;
    const float m[12] = {j.s.x * cy * cz, j.s.y * (sx * sy * cz - cx * sz), j.s.z * (cx * sy * cz + sx * sz), j.t.x,
                         j.s.x * cy * sz, j.s.y * (sx * sy * sz + cx * cz), j.s.z * (cx * sy * sz - sx * cz), j.t.y,
                         -j.s.x * sy, j.s.y * sx * cy, j.s.z * cx * cy, j.t.z};
    std::memcpy(l.m, m, sizeof m);
    j.world = j.parent < 0 ? l : joints[(size_t)j.parent].world * l;
  }
  return true;
}

// The model's draws a match doesn't show: low detail's, and the variants of a part that isn't on (ftData + 8).
std::vector<bool> hidden(const DatFile& data) {
  std::vector<bool> out(256, false);
  uint32_t parts = 0, table = 0;
  if (!data.pointer(data.roots()[0].second + 8, &parts) || !data.pointer(parts + 4, &table)) return out;
  const uint32_t count = std::min<uint32_t>(data.u32(parts), 16);
  for (uint32_t detail = 0; detail < 2; ++detail) {
    uint32_t look = 0;
    if (!data.pointer(table + 4 * detail, &look)) continue;
    for (uint32_t part = 0; part < count; ++part, look += 8) {
      uint32_t groups = 0;
      const uint32_t n = std::min<uint32_t>(data.u32(look), 32);
      if (!n || !data.pointer(look + 4, &groups)) continue;
      for (uint32_t g = 0; g < n; ++g) {
        uint32_t list = 0;
        const uint32_t many = std::min<uint32_t>(data.u32(groups + 8 * g), 256);
        if (!many || !data.pointer(groups + 8 * g + 4, &list)) continue;
        for (uint32_t k = 0; k < many; ++k) if (detail == 1 || part != 0 || g != 0) out[(size_t)u8(data, list + k)] = true;
      }
    }
  }
  return out;
}

// ---- its picture
struct Texture { int width = 0, height = 0, wrap_s = 0, wrap_t = 0; std::vector<uint8_t> rgba; float su = 1, sv = 1, tu = 0, tv = 0; bool alpha = false; };
struct Corner { float x = 0, y = 0, depth = 0, w = 0, u = 0, v = 0; float lit[3] = {0, 0, 0}, shine[3] = {0, 0, 0}; };   // w: 1 / distance

struct Canvas {
  int width = kWidth * kFine, height = kHeight * kFine;
  std::vector<float> depth = std::vector<float>((size_t)width * (size_t)height, 1e30f);
  std::vector<std::array<float, 4>> colour = std::vector<std::array<float, 4>>((size_t)width * (size_t)height, std::array<float, 4>{0, 0, 0, 0});   // times its alpha
};

int wrapped(int i, int n, int how) {
  if (how == 0) return std::clamp(i, 0, n - 1);
  if (how == 2) { const int m = ((i % (2 * n)) + 2 * n) % (2 * n); return m < n ? m : 2 * n - 1 - m; }
  return ((i % n) + n) % n;
}

void sample(const Texture& t, float u, float v, float out[4]) {
  const float x = u * (float)t.width - 0.5f, y = v * (float)t.height - 0.5f, fx = std::floor(x), fy = std::floor(y), ax = x - fx, ay = y - fy;
  const int x0 = wrapped((int)fx, t.width, t.wrap_s), x1 = wrapped((int)fx + 1, t.width, t.wrap_s);
  const int y0 = wrapped((int)fy, t.height, t.wrap_t), y1 = wrapped((int)fy + 1, t.height, t.wrap_t);
  auto at = [&](int px, int py, int c) { return (float)t.rgba[((size_t)py * (size_t)t.width + (size_t)px) * 4 + (size_t)c]; };
  for (int c = 0; c < 4; ++c)
    out[c] = ((at(x0, y0, c) * (1 - ax) + at(x1, y0, c) * ax) * (1 - ay) + (at(x0, y1, c) * (1 - ax) + at(x1, y1, c) * ax) * ay) / 255.0f;
}

void triangle(Canvas& to, const Texture& t, const Corner& a, const Corner& b, const Corner& c, uint32_t flags) {
  const float area = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);   // y runs down: above 0 is clockwise, which faces front
  if (area == 0 || (flags & 0x8000 && area < 0) || (flags & 0x4000 && area > 0)) return;
  const int x0 = std::max(0, (int)std::floor(std::min({a.x, b.x, c.x}))), x1 = std::min(to.width - 1, (int)std::ceil(std::max({a.x, b.x, c.x})));
  const int y0 = std::max(0, (int)std::floor(std::min({a.y, b.y, c.y}))), y1 = std::min(to.height - 1, (int)std::ceil(std::max({a.y, b.y, c.y})));
  const float over = 1 / area;
  for (int y = y0; y <= y1; ++y)
    for (int x = x0; x <= x1; ++x) {
      const float px = (float)x + 0.5f, py = (float)y + 0.5f;
      const float ka = ((b.x - px) * (c.y - py) - (b.y - py) * (c.x - px)) * over, kb = ((c.x - px) * (a.y - py) - (c.y - py) * (a.x - px)) * over, kc = 1 - ka - kb;
      if (ka < 0 || kb < 0 || kc < 0) continue;
      const size_t at = (size_t)y * (size_t)to.width + (size_t)x;
      const float z = ka * a.depth + kb * b.depth + kc * c.depth;
      if (z > to.depth[at]) continue;
      const float wa = ka * a.w, wb = kb * b.w, wc = kc * c.w, w = 1 / (wa + wb + wc);
      auto mid = [&](float p, float q, float r) { return (p * wa + q * wb + r * wc) * w; };
      float s[4];
      sample(t, mid(a.u, b.u, c.u), mid(a.v, b.v, c.v), s);
      const float alpha = t.alpha ? s[3] : 1.0f;
      if (alpha <= 0.002f) continue;
      to.depth[at] = z;
      std::array<float, 4>& o = to.colour[at];
      for (size_t k = 0; k < 3; ++k)
        o[k] = o[k] * (1 - alpha) + alpha * std::min(1.0f, s[k] * mid(a.lit[k], b.lit[k], c.lit[k]) + mid(a.shine[k], b.shine[k], c.shine[k]));
      o[3] = o[3] * (1 - alpha) + alpha;
    }
}

struct Attribute { uint32_t name = 0, kind = 0, count = 0, format = 0, shift = 0, stride = 0, base = 0; };

float component(const DatFile& f, uint32_t at, uint32_t format, uint32_t shift, uint32_t i) {
  const float k = 1.0f / (float)(1u << (shift & 31));
  switch (format) {
    case 0: return (float)u8(f, at + i) * k;
    case 1: return (float)(int8_t)u8(f, at + i) * k;
    case 2: return (float)f.u16(at + 2 * i) * k;
    case 3: return (float)(int16_t)f.u16(at + 2 * i) * k;
    default: return f32(f, at + 4 * i);
  }
}

// The matrix a joint's skinned meshes are kept in (_HSD_mkEnvelopeModelNodeMtx).
bool own_matrix(const std::vector<Joint>& joints, int at, Mat& out) {
  const Joint& me = joints[(size_t)at];
  if (me.flags & 2) return false;
  int x = at;
  while (x >= 0 && !(joints[(size_t)x].flags & 3)) x = joints[(size_t)x].parent;
  if (x < 0) return false;
  const Joint& root = joints[(size_t)x];
  if (x == at) { if (!me.bound) return false; out = inverse(me.bind); return true; }
  out = inverse(root.flags & 2 ? root.world : root.world * root.bind) * me.world;
  return true;
}

struct Look { float ambient[3], diffuse[3], specular[3], gloss; bool lit, shines; };

bool draw_mesh(Canvas& to, const DatFile& f, uint32_t mesh, const std::vector<Joint>& joints, const std::map<uint32_t, int>& by_place, int joint, const Texture& tex, const Look& look) {
  std::vector<Attribute> attributes;
  uint32_t at = 0;
  if (!f.pointer(mesh + 8, &at)) return false;
  for (; f.u32(at) != 0xFF; at += 24) {
    if (attributes.size() > 24) return false;
    Attribute a{f.u32(at), f.u32(at + 4), f.u32(at + 8), f.u32(at + 12), (uint32_t)u8(f, at + 16), f.u16(at + 18), 0};
    if (a.kind >= 2) f.pointer(at + 20, &a.base);
    if (a.kind == 1 && a.name >= 9) return false;                         // values in the list itself: no costume of hers has them
    attributes.push_back(a);
  }
  const uint32_t flags = f.u16(mesh + 12);
  if (flags & 0x1000) return false;                                      // a morphing mesh: nor these
  // Whom its points follow: a list of joints and weights for each matrix they name.
  std::vector<Mat> follow;
  if ((flags & 0x3000) == 0x2000) {
    uint32_t lists = 0, list = 0;
    Mat own;
    const bool have = own_matrix(joints, joint, own);
    if (!f.pointer(mesh + 20, &lists)) return false;
    for (; follow.size() < 16 && f.pointer(lists, &list); lists += 4) {
      Mat m;
      std::fill(m.m, m.m + 12, 0.0f);
      uint32_t who = 0;
      for (int guard = 0; guard < 64 && f.pointer(list, &who); ++guard, list += 8) {
        const auto it = by_place.find(who);
        if (it == by_place.end()) return false;
        const Joint& j = joints[(size_t)it->second];
        const float weight = f32(f, list + 4);
        const Mat a = weight < 1 && j.bound ? j.world * j.bind : j.world;
        for (int k = 0; k < 12; ++k) m.m[k] += a.m[k] * weight;
      }
      follow.push_back(have ? m * own : m);
    }
    if (follow.empty()) return false;
  }
  uint32_t p = 0;
  if (!f.pointer(mesh + 16, &p)) return false;
  const uint32_t end = p + (uint32_t)f.u16(mesh + 14) * 32;
  const float distance = kSeen / 2 / std::tan(kFov * 3.14159265f / 360), scale = (float)to.height / kSeen * distance;
  const Vec light{kLight, kLight, kLight};
  const Mat& here = joints[(size_t)joint].world;
  // (the highlight's half way is the joint's, as the console works it out: one eye direction a model)
  const Vec half = unit([&] { const Vec e = unit({kEyeX - here.m[3], kEyeY - here.m[7], distance - here.m[11]}); return Vec{light.x + e.x, light.y + e.y, light.z + e.z}; }());
  std::vector<Corner> v;
  while (p < end) {
    const int op = u8(f, p++);
    if (op == 0) break;
    const uint32_t n = f.u16(p);
    p += 2;
    if (n > (uint32_t)kMost) return false;
    v.clear();
    for (uint32_t i = 0; i < n; ++i) {
      Vec place, normal{0, 0, 1};
      float uv[2] = {0, 0};
      size_t matrix = 0;
      for (const Attribute& a : attributes) {
        if (a.kind == 0) continue;
        if (a.name < 9) { const int m = u8(f, p++); if (a.name == 0) matrix = (size_t)m / 3; continue; }
        const uint32_t index = a.kind == 2 ? (uint32_t)u8(f, p) : f.u16(p), from = a.base + index * a.stride;
        p += a.kind == 2 ? 1 : 2;
        if (a.name == 9) place = {component(f, from, a.format, a.shift, 0), component(f, from, a.format, a.shift, 1), a.count ? component(f, from, a.format, a.shift, 2) : 0};
        else if (a.name == 10 || a.name == 25) { const uint32_t s = a.format == 1 ? 6 : a.format == 3 ? 14 : 0; normal = {component(f, from, a.format, s, 0), component(f, from, a.format, s, 1), component(f, from, a.format, s, 2)}; }
        else if (a.name == 13) { uv[0] = component(f, from, a.format, a.shift, 0); uv[1] = a.count ? component(f, from, a.format, a.shift, 1) : 0; }
      }
      if (!follow.empty() && matrix >= follow.size()) return false;
      const Mat& m = follow.empty() ? here : follow[matrix];
      const Vec world = m.point(place), nn = unit(m.turn(normal));
      const float far = distance - world.z;
      if (far < 1) return false;                                          // the camera is well before her
      Corner c;
      c.w = 1 / far;
      c.depth = -c.w;
      c.x = (float)to.width / 2 + (world.x - kEyeX) * c.w * scale;
      c.y = (float)to.height / 2 - (world.y - kEyeY) * c.w * scale;
      c.u = uv[0] * tex.su + tex.tu;
      c.v = uv[1] * tex.sv + tex.tv;
      const float nl = dot(nn, light), nh = std::max(0.0f, dot(nn, half)), g = look.gloss * 0.5f, s = nh * nh / (g + (1 - g) * nh * nh);
      for (int k = 0; k < 3; ++k) {
        c.lit[k] = look.lit ? std::min(1.0f, look.ambient[k] + std::max(0.0f, nl)) : 1.0f;
        c.shine[k] = look.shines && nl >= 0 ? look.specular[k] * std::min(1.0f, s) : 0.0f;
      }
      v.push_back(c);
    }
    auto tri = [&](size_t a, size_t b, size_t c) { triangle(to, tex, v[a], v[b], v[c], flags); };
    switch (op & 0xF8) {
      case 0x80: for (size_t i = 0; i + 3 < n; i += 4) { tri(i, i + 1, i + 2); tri(i, i + 2, i + 3); } break;
      case 0x90: for (size_t i = 0; i + 2 < n; i += 3) tri(i, i + 1, i + 2); break;
      case 0x98: for (size_t i = 0; i + 2 < n; ++i) i & 1 ? tri(i + 1, i, i + 2) : tri(i, i + 1, i + 2); break;
      case 0xA0: for (size_t i = 1; i + 1 < n; ++i) tri(0, i, i + 1); break;
      default: return false;
    }
  }
  return true;
}

bool read_texture(const DatFile& f, uint32_t material, std::map<uint32_t, std::vector<uint8_t>>& decoded, Texture& t) {
  uint32_t o = 0;
  if (!f.pointer(material + 8, &o)) return false;
  for (uint32_t at = o; (f.u32(at + 64) & 15) != 0 || !f.pointer(at + 76, &at);) {   // the first that isn't a reflection
    uint32_t next = 0;
    if (!f.pointer(at + 4, &next)) break;
    o = at = next;
  }
  uint32_t image = 0, look_up = 0;
  if (!f.pointer(o + 76, &image)) return false;
  Picture p;
  if (!f.pointer(image, &p.at)) return false;
  p.width = f.u16(image + 4); p.height = f.u16(image + 6); p.format = f.u32(image + 8);
  if (!p.width || !p.height || p.width > 1024 || p.height > 1024) return false;
  p.bytes = picture_bytes(p.width, p.height, p.format);
  std::vector<uint8_t>& rgba = decoded[o];
  if (rgba.empty()) {
    Palette pal;
    const bool indexed = f.pointer(o + 80, &look_up) && f.pointer(look_up, &pal.at);
    if (indexed) { pal.format = f.u32(look_up + 4); pal.entries = f.u16(look_up + 12); }
    rgba = decode(f, p, indexed ? &pal : nullptr);
  }
  t.width = (int)p.width; t.height = (int)p.height; t.rgba = rgba;
  t.wrap_s = (int)f.u32(o + 52); t.wrap_t = (int)f.u32(o + 56);
  t.alpha = (f.u32(o + 64) >> 20 & 15) == 4;
  // (TObjSetupMtx; none of hers is turned)
  const float rs = (float)std::max(1, u8(f, o + 60)), rt = (float)std::max(1, u8(f, o + 61)), sx = f32(f, o + 28), sy = f32(f, o + 32);
  t.su = std::fabs(sx) < 1e-7f ? 0 : rs / sx;
  t.sv = std::fabs(sy) < 1e-7f ? 0 : rt / sy;
  t.tu = -f32(f, o + 40) * t.su;
  t.tv = -(f32(f, o + 44) + (t.wrap_t == 2 ? sy / rt : 0)) * t.sv;
  return true;
}

}  // namespace

Bitmap sheik_portrait(const DatFile& costume, const DatFile& data, const DatFile& results) {
  uint32_t root = 0;
  for (const auto& r : costume.roots()) {
    static const char kModel[] = "_joint";
    const size_t n = sizeof kModel - 1;
    if (r.first.size() > n && r.first.compare(r.first.size() - n, n, kModel) == 0 && r.first.find("matanim") == std::string::npos) { root = r.second; break; }
  }
  if (!root && !costume.roots().empty()) root = costume.roots()[0].second;
  std::vector<Joint> joints;
  std::map<uint32_t, int> by_place;
  if (costume.roots().empty() || data.roots().empty() || !read_joints(costume, root, -1, joints, by_place, 0) || !pose(data, results, joints)) return {};
  const std::vector<bool> hide = hidden(data);
  Canvas canvas;
  std::map<uint32_t, std::vector<uint8_t>> decoded;
  size_t number = 0;
  for (size_t i = 0; i < joints.size(); ++i) {
    uint32_t d = 0;
    if (joints[i].flags & 0x5020 || !costume.pointer(joints[i].at + 16, &d)) continue;   // splines, particles, instances
    for (int guard = 0; guard < 256; ++guard) {
      uint32_t material = 0, colours = 0, mesh = 0;
      if ((number >= hide.size() || !hide[number]) && !(joints[i].flags & 16) && costume.pointer(d + 8, &material) && costume.pointer(material + 12, &colours) && costume.pointer(d + 12, &mesh)) {
        Texture tex;
        if (!read_texture(costume, material, decoded, tex)) return {};
        Look look;
        for (uint32_t k = 0; k < 3; ++k) {
          look.ambient[k] = (float)u8(costume, colours + k) / 255; look.diffuse[k] = (float)u8(costume, colours + 4 + k) / 255;
          look.specular[k] = (float)u8(costume, colours + 8 + k) / 255;
        }
        look.gloss = f32(costume, colours + 16);
        look.lit = (costume.u32(material + 4) & 4) != 0;
        look.shines = (costume.u32(material + 4) & 8) != 0;
        do if (!draw_mesh(canvas, costume, mesh, joints, by_place, (int)i, tex, look)) return {};
        while (costume.pointer(mesh + 4, &mesh));
      }
      ++number;
      if (!costume.pointer(d + 4, &d)) break;
    }
  }
  // Made smaller, and the shadow behind.
  std::vector<std::array<float, 4>> small((size_t)kWidth * kHeight);
  bool any = false;
  for (int y = 0; y < canvas.height; ++y)
    for (int x = 0; x < canvas.width; ++x)
      for (size_t k = 0; k < 4; ++k) small[(size_t)(y / kFine) * kWidth + (size_t)(x / kFine)][k] += canvas.colour[(size_t)y * (size_t)canvas.width + (size_t)x][k] / (float)(kFine * kFine);
  Bitmap out;
  out.width = kWidth; out.height = kHeight;
  out.rgba.assign((size_t)kWidth * kHeight * 4, 0);
  for (int y = 0; y < kHeight; ++y)
    for (int x = 0; x < kWidth; ++x) {
      const std::array<float, 4>& c = small[(size_t)y * kWidth + (size_t)x];
      const float behind = y >= kShadowY && x + kShadowX < kWidth ? small[(size_t)(y - kShadowY) * kWidth + (size_t)(x + kShadowX)][3] : 0;
      const float a = c[3] + kShadow * behind * (1 - c[3]);
      if (a <= 0) continue;
      any = true;
      uint8_t* p = &out.rgba[((size_t)y * kWidth + (size_t)x) * 4];
      for (size_t k = 0; k < 3; ++k) p[k] = (uint8_t)std::clamp(c[k] / a * 255 + 0.5f, 0.0f, 255.0f);
      p[3] = (uint8_t)std::clamp(a * 255 + 0.5f, 0.0f, 255.0f);
    }
  return any ? out : Bitmap{};
}

}  // namespace cosmetics
