// A fighter's dynamic bones (fighter_dynamics.h). Layouts from the decomp's ft/types.h and
// lb/types.h: ftData +0x2C ftDynamics { +0 count, +4 BoneDynamicsTemplate[] (0x18 each: joint,
// params*, params count, pos), +8 collider count, +0xC AbsorbDesc[] (0x14 each: joint, offset,
// radius), +0x10 per slot an s32[count] of the joints each chain's animation keeps }; a chain's
// params (0x3C each): +0 stiffness, +4 convergence, +8 rest rotation, +0x18 the most it bends from
// rest, +0x34 damping, +0x38 the most it swings a frame. ftData +0x0C's motions (0x18 each) have
// their flags at +0x10 (0x10000000: the animation drives every chain joint, 0x08000000: it drives
// as many as ftData +0x10's slot (the motion's second byte) says).
// SPDX-License-Identifier: GPL-2.0-or-later
#include "fighter_dynamics.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace launcher {

namespace {
constexpr int kNone = 0x100;
constexpr int kKoopa = 5, kGKoopa = 31;   // Bowser and Giga Bowser: no floor check

float f32_at(const Archive& a, uint32_t at, float fallback = 0.0f) {
  uint32_t w = 0;
  if (!a.u32(at, &w)) return fallback;
  float v;
  std::memcpy(&v, &w, 4);
  return std::isfinite(v) ? v : fallback;
}

// lbvector.c's sine and cosine: quintic fits over (-pi, pi).
float lb_sin(float a) {
  const float pi = 3.14159265358979f;
  if (a > pi) a -= 2 * pi;
  else if (a < -pi) a += 2 * pi;
  return 0.9878619909286499f * a - 0.15527099370956421f * a * a * a + 0.0056429998949170113f * a * a * a * a * a;
}
float lb_cos(float a) { return lb_sin(a + 1.57079632679489662f); }

struct V3 { float x = 0, y = 0, z = 0; };
V3 v3(const float* p) { return {p[0], p[1], p[2]}; }
float len(const V3& v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }
void normalize(V3& v) {   // lbVector_Normalize
  const float l = len(v);
  if (l > 1e-10f) { v.x /= l; v.y /= l; v.z /= l; }
}
V3 cross(const V3& a, const V3& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
float angle(const V3& a, const V3& b) {   // lbVector_Angle
  const float ll = len(a) * len(b);
  if (ll > 1e-10f) {
    float c = (a.x * b.x + a.y * b.y + a.z * b.z) / ll;
    if (c > 1.0f) c = 1.0f;
    if (c < -1.0f) c = -1.0f;
    return std::acos(c);
  }
  return 0.0f;
}
// lbVector_RotateAboutUnitAxis, as written (through the axis turned onto z).
void rotate_about(V3& v, const V3& axis, float a) {
  const float yz = std::sqrt(axis.y * axis.y + axis.z * axis.z);
  const float s = lb_sin(a), c = lb_cos(a);
  float uy = 0, uz = 0, x, y, z;
  if (yz > 1e-10f) {
    uy = axis.z / yz; uz = axis.y / yz;
    x = v.x; y = v.y * uy - v.z * uz; z = v.y * uz + v.z * uy;
  } else {
    x = v.x; y = v.y; z = v.z;
  }
  const float x2 = x * yz - z * axis.x, z2 = x * axis.x + z * yz;
  const float x3 = x2 * c - y * s, y3 = x2 * s + y * c;
  x = x3 * yz + z2 * axis.x; y = y3; z = -x3 * axis.x + z2 * yz;
  if (yz > 1e-10f) { v.x = x; v.y = y * uy + z * uz; v.z = -y * uz + z * uy; }
  else { v.x = x; v.y = y; v.z = z; }
}
bool near_zero(float v) { return v < 1e-5f && v > -1e-5f; }

// 3x4 matrices as the game's PSMTX functions use them.
struct M { float m[3][4]; };
M identity() { M o{}; o.m[0][0] = o.m[1][1] = o.m[2][2] = 1; return o; }
M from(const Mtx34& a) { M o; std::memcpy(o.m, a.m, sizeof o.m); return o; }
M concat(const M& a, const M& b) {
  M o;
  for (int r = 0; r < 3; ++r) {
    for (int k = 0; k < 4; ++k) o.m[r][k] = a.m[r][0] * b.m[0][k] + a.m[r][1] * b.m[1][k] + a.m[r][2] * b.m[2][k];
    o.m[r][3] += a.m[r][3];
  }
  return o;
}
M trans(const float* t) { M o = identity(); o.m[0][3] = t[0]; o.m[1][3] = t[1]; o.m[2][3] = t[2]; return o; }
M scale(const float* s) { M o{}; o.m[0][0] = s[0]; o.m[1][1] = s[1]; o.m[2][2] = s[2]; return o; }
M euler(const float* r) {   // lbVector_CreateEulerMatrix (the quintic sine and cosine)
  const float sx = lb_sin(r[0]), cx = lb_cos(r[0]), sy = lb_sin(r[1]), cy = lb_cos(r[1]), sz = lb_sin(r[2]), cz = lb_cos(r[2]);
  M o{};
  o.m[0][0] = cy * cz; o.m[1][0] = cy * sz; o.m[2][0] = -sy;
  o.m[0][1] = cz * sx * sy - cx * sz; o.m[1][1] = sz * sx * sy + cx * cz; o.m[2][1] = sx * cy;
  o.m[0][2] = cz * cx * sy + sx * sz; o.m[1][2] = sz * cx * sy - sx * cz; o.m[2][2] = cx * cy;
  return o;
}
V3 apply(const M& a, const float* p) {   // PSMTXMultVec
  return {a.m[0][0] * p[0] + a.m[0][1] * p[1] + a.m[0][2] * p[2] + a.m[0][3],
          a.m[1][0] * p[0] + a.m[1][1] * p[1] + a.m[1][2] * p[2] + a.m[1][3],
          a.m[2][0] * p[0] + a.m[2][1] * p[1] + a.m[2][2] * p[2] + a.m[2][3]};
}
struct Q { float x, y, z, w; };
Q euler_quat(const float* e) {   // EulerToQuat
  const float cx = std::cos(0.5f * e[0]), cy = std::cos(0.5f * e[1]), cz = std::cos(0.5f * e[2]);
  const float sx = std::sin(0.5f * e[0]), sy = std::sin(0.5f * e[1]), sz = std::sin(0.5f * e[2]);
  const float ss = sy * sz, cc = cy * cz;
  return {sx * cc - cx * ss, cz * (cx * sy) + sz * (sx * cy), sz * (cx * cy) - cz * (sx * sy), cx * cc + sx * ss};
}
bool axis_quat(const V3& axis, float a, Q& q) {   // AngleAxisToQuat
  const float l = len(axis);
  if (std::fabs(l) < 1.1754944e-38f) return false;
  const float s = std::sin(0.5f * a), inv = 1.0f / l;
  q = {s * inv * axis.x, s * inv * axis.y, s * inv * axis.z, std::cos(0.5f * a)};
  return true;
}
Q mul(const Q& p, const Q& q) {   // QuatMul
  return {q.w * p.x + p.w * q.x + (p.y * q.z - q.y * p.z), q.w * p.y + p.w * q.y + (q.x * p.z - p.x * q.z),
          q.w * p.z + p.w * q.z + (p.x * q.y - q.x * p.y), p.w * q.w - (p.z * q.z + (p.x * q.x + p.y * q.y))};
}
void quat_euler(const Q& q, float out[3]) {   // PSMTXQuat, then MatToEuler
  const float xx = q.x * q.x, yy = q.y * q.y, zz = q.z * q.z;
  const float m00 = 1 - 2 * (yy + zz), m10 = 2 * (q.x * q.y + q.w * q.z), m20 = 2 * (q.x * q.z - q.w * q.y);
  const float m21 = 2 * (q.y * q.z + q.w * q.x), m22 = 1 - 2 * (xx + yy);
  const float m11 = 1 - 2 * (xx + zz), m12 = 2 * (q.y * q.z - q.w * q.x);
  const float l = std::sqrt(m00 * m00 + m10 * m10);
  if (l > 1e-5f) {
    out[0] = std::atan2(m21, m22); out[1] = std::atan2(-m20, l); out[2] = std::atan2(m10, m00);
  } else {
    out[0] = std::atan2(-m12, m11); out[1] = std::atan2(-m20, l); out[2] = 0;
  }
}
// mpLineIntersection: where the segment b, going down through it, crosses the sloped line a.
bool crosses_slope(float a0x, float a0y, float a1x, float a1y, float b0x, float b0y, float b1x, float b1y, float* y) {
  if (std::max(b0x, b1x) < std::min(a0x, a1x) || std::min(b0x, b1x) > std::max(a0x, a1x)) return false;
  if (std::max(b0y, b1y) < std::min(a0y, a1y) || std::min(b0y, b1y) > std::max(a0y, a1y)) return false;
  const double ah = a1y - a0y, aw = a1x - a0x, d0x = b0x - a0x, d0y = b0y - a0y, d1x = b1x - a1x, d1y = b1y - a1y;
  const double from = aw * d0y - ah * d0x, to = aw * d1y - ah * d1x;
  if (from < -0.1 || to > 0.1 || (from == 0.0 && to == 0.0)) return false;
  const double det = d0x * d1y - d0y * d1x;
  if ((det < from && det < to) || (det > from && det > to)) return false;
  const double bw = b1x - b0x, bh = b1y - b0y;
  if ((bw == 0.0 && bh == 0.0) || to > 0.0) return false;
  const double area = bw * ah - bh * aw;
  if (std::fabs(area) <= (double)0.0001f) return false;
  const double t = std::clamp((bw * d0y - bh * d0x) / area, 0.0, 1.0);
  *y = (float)(ah * t + a0y);
  return true;
}
// mpLineIntersectionH: the same for a level line.
bool crosses_level(float a0x, float ay, float a1x, float b0x, float b0y, float b1x, float b1y, float* y) {
  const float lo = std::min(a0x, a1x), hi = std::max(a0x, a1x);
  if (std::max(b0x, b1x) < lo || std::min(b0x, b1x) > hi) return false;
  if (b0y - ay < -0.0001f || b1y - ay > 0.0001f || std::fabs((double)(b1y - b0y)) < 0.0001) return false;
  const double x = (double)(b1x - b0x) / (double)(b1y - b0y) * (double)(ay - b0y) + (double)b0x;
  if (x - lo < -0.1 || x - hi > 0.1) return false;
  *y = ay;
  return true;
}
// mpCheckFloor, 0.1 above the lines: the first a segment going down from (x0, y0) to (x1, y1) comes to, its height in `y`.
bool crosses_floor(const std::vector<StageFloor>& floors, float x0, float y0, float x1, float y1, float* y) {
  float best = 0.0f;
  bool any = false;
  for (const StageFloor& f : floors) {
    const float a = 0.1f + f.y0, b = 0.1f + f.y1;
    float at = 0.0f;
    if (std::fabs(a - b) > 0.0001f ? !crosses_slope(f.x0, a, f.x1, b, x0, y0, x1, y1, &at)
                                   : !(y0 >= y1 && crosses_level(f.x0, a, f.x1, x0, y0, x1, y1, &at))) continue;
    if (!any || std::fabs(at - y0) < best) { best = std::fabs(at - y0); *y = at; }
    any = true;
  }
  return any;
}
// lbColl_80005C44: the segment a..b comes within `pad + r` of `c`.
bool segment_near(const V3& a, const V3& b, const V3& c, float pad, float r) {
  const float k = pad + r;
  if (a.x > b.x) { if (a.x + k < c.x || b.x - k > c.x) return false; }
  else if (a.x - k > c.x || b.x + k < c.x) return false;
  if (a.y > b.y) { if (a.y + k < c.y || b.y - k > c.y) return false; }
  else if (a.y - k > c.y || b.y + k < c.y) return false;
  if (a.z > b.z) { if (a.z + k < c.z || b.z - k > c.z) return false; }
  else if (a.z - k > c.z || b.z + k < c.z) return false;
  const V3 d1{b.x - a.x, b.y - a.y, b.z - a.z}, d2{a.x - c.x, a.y - c.y, a.z - c.z};
  const float dd = d1.x * d1.x + d1.y * d1.y + d1.z * d1.z, dt = d1.x * d2.x + d1.y * d2.y + d1.z * d2.z;
  float t = near_zero(dd) ? 0.0f : -dt / dd;
  if (t > 1.0f) t = 1.0f;
  else if (t < 0.0f) t = 0.0f;
  const V3 p{d1.x * t + a.x - c.x, d1.y * t + a.y - c.y, d1.z * t + a.z - c.z};
  return !(k * k < p.x * p.x + p.y * p.y + p.z * p.z);
}
// Where a joint is on the model as it is built (no animation, no size of the fighter's own).
V3 built(const HsdModel& m, int j) {
  Mtx34 w;
  for (int k = j; k >= 0; k = m.joints()[(size_t)k].parent) {
    const HsdModel::Joint& t = m.joints()[(size_t)k];
    w = Mtx34::srt(t.scale, t.rot, t.pos) * w;
  }
  return {w.m[0][3], w.m[1][3], w.m[2][3]};
}
int first_child(const HsdModel& m, int j) {
  const auto& js = m.joints();
  for (size_t i = (size_t)j + 1; i < js.size(); ++i) if (js[i].parent == j) return (int)i;
  return -1;
}
}  // namespace

// Chains `first` on of ftData's list, on `model`'s joints.
void FighterDynamics::add_sets(const Archive& data, const HsdModel& model, const std::vector<uint8_t>& added, uint32_t first, uint32_t count) {
  uint32_t bones = 0;
  if (!data.pointer(dyn_ + 4, &bones)) return;
  const int joints = (int)model.joints().size();
  auto joint_of = [&](uint32_t bone) {   // the model's joint for the game's bone
    int before = 0;
    for (uint8_t a : added) { if ((uint32_t)a < bone) ++before; else if ((uint32_t)a == bone) return -1; }
    return (int)bone - before;
  };
  for (uint32_t i = first; i < first + count; ++i) {
    const uint32_t b = bones + 0x18 * i;
    uint32_t bone = 0, params = 0, n = 0;
    if (!data.u32(b, &bone) || !data.pointer(b + 4, &params) || !data.u32(b + 8, &n) || n < 2) continue;
    n = std::min(n, 64u);
    Set s;
    for (int k = 0; k < 3; ++k) s.pos[k] = f32_at(data, b + 12 + 4 * k);
    int j = joint_of(bone);
    for (uint32_t k = 0; k < n && j >= 0 && j < joints; ++k, j = first_child(model, j)) {
      Node nd;
      nd.joint = j;
      const uint32_t p = params + 0x3C * k;
      nd.stiffness = f32_at(data, p + 0x00, 1.0f);
      nd.converge = f32_at(data, p + 0x04);
      for (int c = 0; c < 3; ++c) nd.rest[c] = f32_at(data, p + 0x08 + 4 * c);
      nd.max_bend = f32_at(data, p + 0x18, 3.14159265f);
      nd.damping = f32_at(data, p + 0x34);
      nd.max_swing = f32_at(data, p + 0x38, 3.14159265f);
      const HsdModel::Joint& jt = model.joints()[(size_t)j];
      std::memcpy(nd.rot, jt.rot, sizeof nd.rot);
      std::memcpy(nd.t, jt.pos, sizeof nd.t);
      std::memcpy(nd.s, jt.scale, sizeof nd.s);
      s.nodes.push_back(nd);
    }
    if (s.nodes.size() < 2) continue;
    // lb_8000FD48's lengths and lb_80011710's gravity (z over the length): measured as the fighter is made, before its
    // body's size is put on the model (Fighter_Create), so a big fighter's cape is longer than its chain says.
    for (size_t k = 0; k < s.nodes.size(); ++k) {
      Node& nd = s.nodes[k];
      nd.length = 0;
      if (k + 1 < s.nodes.size()) {
        const V3 a = built(model, nd.joint), b = built(model, s.nodes[k + 1].joint);
        nd.length = len({a.x - b.x, a.y - b.y, a.z - b.z});
      }
      nd.gravity = nd.length != 0.0f ? s.pos[2] / nd.length : 0.0f;
    }
    // lb_8000FD48: each joint's twist axis, from its child's rest translation.
    for (size_t k = 0; k + 1 < s.nodes.size(); ++k) {
      const float* t = s.nodes[k + 1].t;
      const float tx = std::fabs(t[0]), ty = std::fabs(t[1]), tz = std::fabs(t[2]);
      s.nodes[k].twist_axis = tz > ty ? (tz > tx ? -1 : 0) : (ty > tx ? 1 : 0);
    }
    sets_.push_back(std::move(s));
  }
}

bool FighterDynamics::load_worn(const Archive& data, const HsdModel& worn, uint32_t first, uint32_t count) {
  sets_.clear();
  colliders_.clear();
  data_ = &data;
  kind_ = -1;
  always_ = true;
  if (!data.root_at(0, &ft_) || !data.pointer(ft_ + 0x2C, &dyn_)) return false;
  add_sets(data, worn, {}, first, count);
  return !sets_.empty();
}

bool FighterDynamics::load(const Archive& data, int kind, const HsdModel& model, const std::vector<uint8_t>& added) {
  sets_.clear();
  colliders_.clear();
  data_ = &data;
  kind_ = kind;
  always_ = false;
  if (!data.root_at(0, &ft_) || !data.pointer(ft_ + 0x2C, &dyn_)) return false;
  uint32_t count = 0, bones = 0, ncol = 0, cols = 0;
  if (!data.u32(dyn_, &count) || count == 0 || !data.pointer(dyn_ + 4, &bones)) return false;
  count = std::min(count, 64u);   // (the disc's have up to 10; a bad file must not run away)
  const int joints = (int)model.joints().size();
  auto joint_of = [&](uint32_t bone) {   // the model's joint for the game's bone
    int before = 0;
    for (uint8_t a : added) { if ((uint32_t)a < bone) ++before; else if ((uint32_t)a == bone) return -1; }
    return (int)bone - before;
  };
  add_sets(data, model, added, 0, count);
  if (data.u32(dyn_ + 8, &ncol) && data.pointer(dyn_ + 0x0C, &cols)) {
    ncol = std::min(ncol, 64u);
    for (uint32_t i = 0; i < ncol; ++i) {
      uint32_t bone = 0;
      const uint32_t c = cols + 0x14 * i;
      if (!data.u32(c, &bone) || joint_of(bone) < 0 || joint_of(bone) >= joints) continue;
      Collider col{joint_of(bone), {f32_at(data, c + 4), f32_at(data, c + 8), f32_at(data, c + 12)}, f32_at(data, c + 16)};
      colliders_.push_back(col);
    }
  }
  return !sets_.empty();
}

// lb_800115F4's ageing and the first half of lb_800101C8.
void Wind::at_frame(const std::vector<Gust>& gusts, int32_t frame) {
  pushes.clear();
  float total = 0.0f;
  for (const Gust& g : gusts) {
    const int32_t age = frame - g.from;
    if (age < g.aged || (g.life >= 0 && age >= g.life)) continue;
    const float now = std::max(0.0f, g.strength - g.fade * (float)age);
    if (g.box) total += now;
    if (now <= 0.0f) continue;
    Push p;
    p.box = g.box;
    std::memcpy(p.at, g.at, sizeof p.at);
    std::memcpy(p.area, g.area, sizeof p.area);
    p.strength = (float)(0.5 * (double)now * (1.0 + (double)std::cos((float)age * g.pulse)));
    pushes.push_back(p);
  }
  blowing = total > 0.1f;
}

namespace {
// lb_800101C8: the force on a joint at `p`, its direction in `dir` and its size returned.
float force_at(const Wind& wind, const V3& p, V3& dir) {
  dir = {0.0f, 0.0f, 0.0f};
  for (const Wind::Push& w : wind.pushes) {
    V3 d = v3(w.at);
    float k = w.strength;
    if (w.box) {
      if (!(p.x > w.area[0] && p.x < w.area[2] && p.y < w.area[1] && p.y > w.area[3])) continue;
    } else {
      d = {p.x - d.x, p.y - d.y, p.z - d.z};
      const float far = std::max(1.0f, 0.05f * len(d));
      normalize(d);
      k /= far * far;
    }
    dir.x += d.x * k; dir.y += d.y * k; dir.z += d.z * k;
  }
  const float size = len(dir);
  normalize(dir);
  return size;
}
}  // namespace

void FighterDynamics::firsts(int motion, std::vector<int>& out) const {
  out.assign(sets_.size(), 0);   // none animated: every joint swings
  if (!data_ || motion < 0 || always_) return;
  uint32_t table = 0, flags = 0;
  if (!data_->pointer(ft_ + 0x0C, &table) || !data_->u32(table + 0x18u * (uint32_t)motion + 0x10, &flags)) return;
  if (flags & 0x08000000u) {   // x594_b4: the slot's counts
    uint32_t bytes = 0, list = 0, tree = 0;
    const uint8_t* b = data_->pointer(ft_ + 0x10, &bytes) ? data_->bytes(bytes + 2u * (uint32_t)motion, 2) : nullptr;
    if (!b || !data_->pointer(dyn_ + 0x10, &list) || !data_->pointer(list + 4u * b[1], &tree)) {
      for (int& f : out) f = kNone;
      return;
    }
    for (size_t i = 0; i < out.size(); ++i) {
      uint32_t w = 0;
      out[i] = data_->u32(tree + 4 * (uint32_t)i, &w) ? (int)w : kNone;
    }
  } else if (flags & 0x10000000u) {   // x594_b3: the animation drives them all
    for (int& f : out) f = kNone;
  }
  for (int joint : toggles_)
    for (size_t i = 0; i < sets_.size(); ++i)
      for (size_t k = 0; k < sets_[i].nodes.size(); ++k)
        if (sets_[i].nodes[k].joint == joint) {
          const bool swinging = out[i] != kNone && (int)k >= out[i];
          out[i] = swinging ? (int)k + 1 : (int)k;
        }
}

bool FighterDynamics::is_dynamic(int joint, int motion) const {
  if (motion < 0) {   // as the last motion left them
    for (const Set& s : sets_)
      for (const Node& n : s.nodes)
        if (n.joint == joint) return n.dynamic;
    return false;
  }
  std::vector<int> first;
  firsts(motion, first);
  for (size_t i = 0; i < sets_.size(); ++i)
    for (size_t k = 0; k < sets_[i].nodes.size(); ++k)
      if (sets_[i].nodes[k].joint == joint) return first[i] != kNone && (int)k >= first[i];
  return false;
}

void FighterDynamics::reset(const HsdModel& model) {
  const auto& js = model.joints();
  const auto& pose = model.pose();
  for (Set& s : sets_) {
    s.first = 0;
    for (Node& n : s.nodes) {
      const Mtx34& w = js[(size_t)n.joint].world;
      for (int k = 0; k < 3; ++k) n.pos[k] = w.m[k][3];
      if ((size_t)n.joint < pose.size()) std::memcpy(n.rot, pose[(size_t)n.joint].rot, sizeof n.rot);
      n.axis[0] = 1; n.axis[1] = n.axis[2] = 0;
      n.speed = 0;
      n.dynamic = true;
      n.has_shown = false;
    }
  }
}

// ftCo_8009E7B4 at the action's change (ftCo_8009CB40 for each chain): joints the animation lets go
// of start swinging from where they are, at rest; the ones it takes back follow it.
void FighterDynamics::configure(const HsdModel& model, int motion, bool blowing) {
  // No animation (anim_id -1): ftCo_8009E7B4 leaves the chains as they were.
  if (motion < 0) {
    const auto& pose = model.pose();
    for (Set& s : sets_)
      for (Node& n : s.nodes)
        if (!n.dynamic && (size_t)n.joint < pose.size()) std::memcpy(n.rot, pose[(size_t)n.joint].rot, sizeof n.rot);
    return;
  }
  std::vector<int> first;
  firsts(motion, first);
  if (blowing && (kind_ == 18 || kind_ == 26)) std::fill(first.begin(), first.end(), 0);   // ftCo_8009E614 (Marth, Roy)
  const auto& js = model.joints();
  const auto& pose = model.pose();
  for (size_t i = 0; i < sets_.size(); ++i) {
    Set& s = sets_[i];
    s.first = first[i];
    for (size_t k = 0; k < s.nodes.size(); ++k) {
      Node& n = s.nodes[k];
      const bool dyn = s.first != kNone && (int)k >= s.first;
      // ftCo_8009CB40: a joint let go starts from its jobj->mtx, where it was drawn the frame
      // before (the action changes before this frame's matrices are worked out), still.
      if (dyn && !n.dynamic) {
        const Mtx34& w = js[(size_t)n.joint].world;
        for (int c = 0; c < 3; ++c) n.pos[c] = n.has_shown ? n.shown[c] : w.m[c][3];
        n.speed = 0;
      }
      n.dynamic = dyn;
      if (!dyn && (size_t)n.joint < pose.size()) std::memcpy(n.rot, pose[(size_t)n.joint].rot, sizeof n.rot);
    }
  }
}

void FighterDynamics::remember(const HsdModel& model) {
  const auto& js = model.joints();
  for (Set& s : sets_)
    for (Node& n : s.nodes) {
      if ((size_t)n.joint >= js.size()) continue;
      const Mtx34& w = js[(size_t)n.joint].world;
      for (int c = 0; c < 3; ++c) n.shown[c] = w.m[c][3];
      n.has_shown = true;
    }
}

void FighterDynamics::leave_in(std::vector<HsdModel::Srt>& pose) const {
  for (const Set& s : sets_)
    for (const Node& n : s.nodes)
      if (n.dynamic && (size_t)n.joint < pose.size()) {
        HsdModel::Srt& p = pose[(size_t)n.joint];
        std::memcpy(p.rot, n.rot, sizeof p.rot);
        std::memcpy(p.pos, n.t, sizeof p.pos);
        std::memcpy(p.scale, n.s, sizeof p.scale);
      }
}

void FighterDynamics::put_back(HsdModel& model) const {
  auto& pose = model.pose();
  for (const Set& s : sets_)
    for (const Node& n : s.nodes) {
      if (!n.dynamic || (size_t)n.joint >= pose.size()) continue;
      std::memcpy(pose[(size_t)n.joint].rot, n.rot, sizeof n.rot);
      std::memcpy(pose[(size_t)n.joint].pos, n.t, sizeof n.t);
      std::memcpy(pose[(size_t)n.joint].scale, n.s, sizeof n.s);
    }
}

// lb_8001044C for each chain (ftCo_8009DD94).
void FighterDynamics::solve(HsdModel& model, bool ground_check, const std::vector<StageFloor>& floors, const Wind& wind) {
  const auto& js = model.joints();
  if (kind_ == kKoopa || kind_ == kGKoopa) ground_check = false;
  // ftColl_8007AF60: the fighter's collision spheres where its joints are now.
  std::vector<std::pair<V3, float>> spheres;
  for (const Collider& c : colliders_) spheres.push_back({apply(from(js[(size_t)c.joint].world), c.offset), c.radius});
  const V3 down{0.0f, -1.0f, 0.0f};
  for (Set& s : sets_) {
    if (s.first < 0 || s.first >= kNone || (size_t)s.first >= s.nodes.size()) continue;
    size_t k = (size_t)s.first;
    const int parent = js[(size_t)s.nodes[k].joint].parent;
    M parent_m = parent >= 0 ? from(js[(size_t)parent].world) : identity();
    bool on_ground = false;
    // ftCo_8009DD94: the first joint wind moves (Peach's skirt from its fourth, Mewtwo's tail not at all).
    const size_t windy = kind_ == 16 ? 8 : kind_ == 9 && &s != &sets_.back() ? 3 : 0;
    for (; k + 1 < s.nodes.size(); ++k) {
      Node& n = s.nodes[k];
      Node& next = s.nodes[k + 1];
      const M tm = trans(n.t), sm = scale(n.s);
      M bone = concat(parent_m, tm);
      M rest = concat(concat(bone, euler(n.rest)), sm);
      bone = concat(concat(bone, euler(n.rot)), sm);
      n.pos[0] = bone.m[0][3]; n.pos[1] = bone.m[1][3]; n.pos[2] = bone.m[2][3];
      const V3 p = v3(n.pos);
      V3 natural = apply(rest, next.t), current = apply(bone, next.t);
      natural = {natural.x - p.x, natural.y - p.y, natural.z - p.z};
      current = {current.x - p.x, current.y - p.y, current.z - p.z};
      V3 link{next.pos[0] - p.x, next.pos[1] - p.y, next.pos[2] - p.z};
      normalize(natural);
      normalize(current);
      normalize(link);
      const V3 saved = link;
      // Stiffness: toward where the joint points now.
      if (n.stiffness * s.pos[0] < 1.0f) {
        const float a = std::fabs(angle(link, current));
        if (a != 0.0f) {
          V3 ax = cross(link, current);
          normalize(ax);
          rotate_about(link, ax, a * (float)(1.0 - (double)(n.stiffness * s.pos[0])));
        }
      }
      // Gravity.
      {
        const float a = angle(link, down);
        if (a != 0.0f) {
          float g = n.gravity * std::sin(a);
          if (g < 0.0f) g = -g;
          V3 ax = cross(link, down);
          normalize(ax);
          rotate_about(link, ax, g);
        }
      }
      // Wind.
      float force = 0.0f;
      if (!wind.pushes.empty() && k >= windy) {
        V3 way;
        force = force_at(wind, v3(next.pos), way);
        const float a = force > 0.0f ? angle(link, way) : 0.0f;
        if (a != 0.0f && n.length > 0.0f) {
          V3 ax = cross(link, way);
          normalize(ax);
          rotate_about(link, ax, std::fabs(force * std::sin(a) / n.length));
        }
      }
      // The swing it had.
      if (0.0f != n.speed) rotate_about(link, v3(n.axis), n.speed);
      // At most max_swing from where it was pulled.
      if (force < n.gravity * n.length) {
        V3 c = saved;
        if (angle(c, link) > n.max_swing) {
          V3 ax = cross(c, link);
          normalize(ax);
          rotate_about(c, ax, n.max_swing);
          link = c;
        }
      }
      // Convergence to rest.
      if (n.converge > 0.0f) {
        if (angle(natural, link) < n.converge) {
          link = natural;
        } else {
          V3 ax = cross(link, natural);
          normalize(ax);
          rotate_about(link, ax, n.converge);
        }
      }
      // At most max_bend from rest.
      {
        const float a = angle(natural, link);
        if (a > n.max_bend) {
          V3 ax = cross(link, natural);
          normalize(ax);
          rotate_about(link, ax, a - n.max_bend);
        }
      }
      // Out of the fighter's collision spheres.
      if (!spheres.empty()) {
        normalize(link);
        for (const auto& sp : spheres) {
          const V3 tip{link.x * n.length + p.x, link.y * n.length + p.y, link.z * n.length + p.z};
          const V3 to{sp.first.x - p.x, sp.first.y - p.y, sp.first.z - p.z};
          const float dist = std::sqrt(to.z * to.z + (to.x * to.x + to.y * to.y));
          if (dist > sp.second && segment_near(p, tip, sp.first, 0.1f, sp.second)) {
            const float a = angle(to, link);
            if (0.0f != a) {
              const float r = (float)(0.1 + (double)sp.second);
              const float side = std::sqrt(dist * dist - r * r);
              float avoid = std::fabs(std::atan2(r, side));
              avoid -= a;
              if (avoid > 0.0f) {
                V3 ax = cross(to, link);
                normalize(ax);
                rotate_about(link, ax, avoid);
              }
            }
          }
        }
      }
      // Above the stage's floor.
      float floor_y = 0.0f;
      if (ground_check) {
        if (on_ground) {
          V3 g{0.0f, -1.0f, 0.0f};
          normalize(link);
          const float ex = link.x * n.length + p.x, ey = link.y * n.length + p.y;
          const bool hit = crosses_floor(floors, ex, (float)(1.0 + (double)ey), ex, (float)((double)ey - 1.0), &floor_y);
          V3 ax = cross(g, link);
          normalize(ax);
          rotate_about(g, ax, 1.5707964f);
          link = g;
          on_ground = hit;
        } else {
          V3 g{0.0f, -1.0f, 0.0f};
          normalize(link);
          if (crosses_floor(floors, p.x, (float)(1.0 + (double)p.y), p.x, p.y, &floor_y)) {
            V3 ax = cross(g, link);
            normalize(ax);
            rotate_about(g, ax, 1.5707964f);
            on_ground = true;
            link = g;
          } else {
            const float ex = link.x * n.length + p.x, ey = link.y * n.length + p.y;
            if (crosses_floor(floors, p.x, p.y, ex, ey, &floor_y)) {
              const float h = std::fabs(p.y - floor_y);
              const float across = std::sqrt(-(h * h - n.length * n.length));
              const float a = std::fabs(std::atan2(across, h));
              V3 ax = cross(g, link);
              normalize(ax);
              rotate_about(g, ax, a);
              on_ground = true;
              link = g;
            } else {
              on_ground = false;
            }
          }
        }
      }
      // Turn the joint from where it points to there.
      const float turn = angle(current, link);
      V3 axis = cross(current, link);
      normalize(axis);
      {
        V3 d = current;
        rotate_about(d, axis, turn);
        link = d;
      }
      n.speed = on_ground ? 0.0f : angle(saved, link);
      if (std::fabs(n.speed) > 0.0f) {
        V3 ax = cross(saved, link);
        normalize(ax);
        n.axis[0] = ax.x; n.axis[1] = ax.y; n.axis[2] = ax.z;
      }
      if (0.0f != n.speed) {
        if (n.speed > n.damping) n.speed -= n.damping;
        else if (n.speed < -n.damping) n.speed += n.damping;
        else n.speed = 0.0f;
      }
      if (!near_zero(turn)) {
        // The world axis into the parent's frame (its transpose), then turned before the joint's own.
        const V3 local{parent_m.m[0][0] * axis.x + parent_m.m[1][0] * axis.y + parent_m.m[2][0] * axis.z,
                       parent_m.m[0][1] * axis.x + parent_m.m[1][1] * axis.y + parent_m.m[2][1] * axis.z,
                       parent_m.m[0][2] * axis.x + parent_m.m[1][2] * axis.y + parent_m.m[2][2] * axis.z};
        Q aq;
        if (!(near_zero(local.x) && near_zero(local.y) && near_zero(local.z)) && axis_quat(local, turn, aq))
          quat_euler(mul(aq, euler_quat(n.rot)), n.rot);
      }
      // Its own twist damped.
      if (n.twist_axis == -1) n.rot[2] *= 0.9f;
      else if (n.twist_axis == 0) n.rot[0] *= 0.9f;
      else n.rot[1] *= 0.9f;
      parent_m = concat(concat(concat(parent_m, tm), euler(n.rot)), sm);
    }
    // The last joint: where it ends up.
    Node& last = s.nodes.back();
    const M end = concat(concat(concat(parent_m, trans(last.t)), euler(last.rot)), scale(last.s));
    last.pos[0] = end.m[0][3]; last.pos[1] = end.m[1][3]; last.pos[2] = end.m[2][3];
  }
}

}  // namespace launcher
