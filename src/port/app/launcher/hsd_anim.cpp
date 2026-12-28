// Joint animations (hsd_anim.h). The keyframe stream format and its stepping are the game's
// (sysdolphin/baselib/fobj.c): opcodes CON 1, LIN 2, SPL0 3, SPL 4, SLP 5, KEY 6 with a pack count,
// values in the track's fraction format, then the wait to the next key.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "hsd_anim.h"

#include <cmath>
#include <functional>
#include <algorithm>
#include <cstring>

namespace launcher {

namespace {
enum : uint8_t { OP_NONE = 0, OP_CON = 1, OP_LIN = 2, OP_SPL0 = 3, OP_SPL = 4, OP_SLP = 5, OP_KEY = 6 };

struct FObj {
  const uint8_t* ad = nullptr;
  const uint8_t* head = nullptr;
  uint32_t length = 0;
  uint8_t flags = 0, op = 0, op_intrp = 0, frac_value = 0, frac_slope = 0;
  uint32_t nb_pack = 0;
  uint32_t fterm = 0;
  float time = 0, p0 = 0, p1 = 0, d0 = 0, d1 = 0;
  bool have = false;   // a value was produced
  float value = 0;

  uint32_t state() const { return flags & 0xF; }
  uint32_t set_state(uint32_t s) { flags = (uint8_t)((s & 0xF) | (flags & 0xF0)); return s; }
  bool at_end() const { return (uint32_t)(ad - head) >= length; }

  float parse_float(uint8_t frac) {
    if (at_end()) return 0.0f;
    if ((frac & 0xE0) == 0) {   // float, little endian in the stream
      uint32_t u = (uint32_t)ad[0] | (uint32_t)ad[1] << 8 | (uint32_t)ad[2] << 16 | (uint32_t)ad[3] << 24;
      ad += 4;
      float f; std::memcpy(&f, &u, 4);
      return f;
    }
    const float denom = (float)(1u << (frac & 0x1F));
    float numer = 0;
    switch (frac & 0xE0) {
      case 0x60: numer = (float)(int8_t)ad[0]; ad += 1; break;                                   // S8
      case 0x80: numer = (float)ad[0]; ad += 1; break;                                           // U8
      case 0x20: numer = (float)(int16_t)((uint16_t)ad[1] << 8 | ad[0]); ad += 2; break;         // S16
      case 0x40: numer = (float)((uint16_t)ad[1] << 8 | ad[0]); ad += 2; break;                  // U16
      default: return 0.0f;
    }
    return numer / denom;
  }
  uint32_t parse_pack() {
    uint8_t d = *ad++;
    uint32_t n = ((d >> 4) & 7) + 1;
    int shift = 3;
    if (!(d & 0x80)) return n;
    do {
      if (at_end()) break;
      d = *ad++;
      n += (uint32_t)(d & 0x7F) << shift;
      shift += 7;
    } while (d & 0x80);
    return n;
  }
  uint32_t parse_wait() {
    uint32_t w = 0;
    int shift = 0;
    uint8_t d;
    do {
      if (at_end()) break;
      d = *ad++;
      w |= (uint32_t)(d & 0x7F) << shift;
      shift += 7;
    } while (d & 0x80);
    return w;
  }
  void launch_key() {
    if (flags & 0x40) { op_intrp = op; flags &= (uint8_t)~0x40; flags |= 0x80; p0 = p1; }
  }
  uint32_t load_wait() {
    if (at_end()) return 6;
    fterm = parse_wait();
    flags |= 0x20;
    return set_state(2);
  }
  uint32_t load_data() {
    if (at_end()) return 6;
    op_intrp = op;
    if (nb_pack == 0) { op = (uint8_t)(*ad & 0xF); nb_pack = parse_pack(); }
    nb_pack -= 1;
    const uint32_t st = state();
    const uint32_t next = st == 1 ? 3 : 4;
    switch (op) {
      case OP_CON: case OP_LIN:
        p0 = p1; p1 = parse_float(frac_value);
        if (op_intrp != OP_SLP) { d0 = d1; d1 = 0; }
        return set_state(next);
      case OP_SPL0:
        p0 = p1; d0 = d1; p1 = parse_float(frac_value); d1 = 0;
        return set_state(next);
      case OP_SPL:
        p0 = p1; p1 = parse_float(frac_value); d0 = d1; d1 = parse_float(frac_slope);
        return set_state(next);
      case OP_SLP:
        d0 = d1; d1 = parse_float(frac_slope);
        return st;
      case OP_KEY:
        launch_key(); p1 = parse_float(frac_value); flags |= 0x40;
        return set_state(next);
      default:
        return 0;
    }
  }
  void update() {
    switch (op_intrp) {
      case OP_KEY:
        if (flags & 0x80) { value = p0; flags &= (uint8_t)~0x80; have = true; }
        return;
      case OP_CON: value = time >= (float)fterm ? p1 : p0; break;
      case OP_LIN:
        if (flags & 0x20) {
          flags &= (uint8_t)~0x20;
          if (fterm) d0 = (p1 - p0) / (float)fterm; else { d0 = 0; p0 = p1; }
        }
        value = d0 * time + p0;
        break;
      case OP_SPL0: case OP_SPL: case OP_SLP:
        if (fterm) {
          const float ft = 1.0f / (float)fterm, t = time;
          const float t2 = t * t, f2 = ft * ft, t2_t = t2 * ft, t3_t2 = f2 * (t2 * t), _2t3 = 2.0f * t3_t2 * ft, _3t2 = 3.0f * t2 * f2;
          value = d1 * (t3_t2 - t2_t) + d0 * (t + ((t3_t2 - t2_t) - t2_t)) + p0 * (1.0f + (_2t3 - _3t2)) + p1 * (-_2t3 + _3t2);
        } else {
          value = p1;
        }
        break;
      default: return;
    }
    have = true;
  }
  // HSD_FObjInterpretAnim with `rate`.
  void interpret(float rate) {
    float fterm_done = 0;
    uint32_t st = state();
    if (st == 0) return;
    time += rate;
    if (time < 0) return;
    for (int guard = 0; guard < 100000; ++guard) {
      switch (st) {
        case 6: time += fterm_done; launch_key(); update(); return;
        case 1: case 2: st = load_data(); break;
        case 3: if (flags & 0x80) update(); st = load_wait(); break;
        case 4:
          if ((float)fterm <= time) { st = 3; fterm_done = (float)fterm; time -= (float)fterm; set_state(st); break; }
          update(); set_state(5); return;
        case 5: st = 4; set_state(st); break;
        default: return;
      }
    }
  }
};
}  // namespace

float evaluate_track(const uint8_t* data, uint32_t length, int16_t start, uint8_t frac_value, uint8_t frac_slope, float frame) {
  FObj f;
  f.ad = f.head = data;
  f.length = length;
  f.frac_value = frac_value;
  f.frac_slope = frac_slope;
  f.time = (float)start + frame;   // HSD_FObjReqAnim(frame)
  f.set_state(1);
  f.interpret(0.0f);
  return f.value;
}

bool FigaTree::load(std::vector<uint8_t> file) {
  nodes_.clear();
  frames_ = 0;
  if (!archive_.load(std::move(file))) return false;
  // The root is the archive's first (its name ends in _figatree).
  uint32_t at = 0;
  if (!archive_.root_at(0, &at)) return false;
  uint32_t w = 0, nodes = 0, tracks = 0;
  archive_.u32(at + 8, &w);
  std::memcpy(&frames_, &w, 4);
  if (!std::isfinite(frames_)) frames_ = 0;
  if (!archive_.pointer(at + 0x0C, &nodes) || !archive_.pointer(at + 0x10, &tracks)) return frames_ > 0;
  uint32_t t = tracks;
  for (uint32_t k = 0; k < 512; ++k) {
    const uint8_t* n = archive_.bytes(nodes + k, 1);
    if (!n || (int8_t)*n == -1) break;
    std::vector<Track> list;
    for (int i = 0; i < (int8_t)*n; ++i, t += 0x0C) {
      Track tr;
      uint16_t len = 0, start = 0;
      archive_.u16(t, &len); archive_.u16(t + 2, &start);
      tr.length = len; tr.start = (int16_t)start;
      if (const uint8_t* b = archive_.bytes(t + 4, 3)) { tr.type = b[0]; tr.frac_value = b[1]; tr.frac_slope = b[2]; }
      archive_.pointer(t + 8, &tr.data);
      list.push_back(tr);
    }
    nodes_.push_back(std::move(list));
  }
  return true;
}

namespace {
void apply_track_value(HsdModel::Srt& s, uint8_t type, float v, bool root_motion) {
  switch (type) {
    case 1: s.rot[0] = v; break;
    case 2: s.rot[1] = v; break;
    case 3: s.rot[2] = v; break;
    case 5: if (!root_motion) s.pos[0] = v; break;
    case 6: if (!root_motion) s.pos[1] = v; break;
    case 7: if (!root_motion) s.pos[2] = v; break;
    case 8: s.scale[0] = v; break;
    case 9: s.scale[1] = v; break;
    case 10: s.scale[2] = v; break;
    default: break;
  }
}
}  // namespace

void FigaTree::apply(float frame, std::vector<HsdModel::Srt>& pose, int root_motion_joint) const {
  for (size_t j = 0; j < nodes_.size() && j < pose.size(); ++j) {
    for (const Track& t : nodes_[j]) {
      const uint8_t* data = archive_.bytes(t.data, t.length);
      if (!data || (float)t.start + frame < 0) continue;   // not begun yet
      apply_track_value(pose[j], t.type, evaluate_track(data, t.length, t.start, t.frac_value, t.frac_slope, frame), (int)j == root_motion_joint);
    }
  }
}

bool FigaTree::has_track(size_t node, int type) const {
  if (node >= nodes_.size()) return false;
  for (const Track& t : nodes_[node]) if (t.type == type) return true;
  return false;
}

bool FigaTree::has_visibility() const {
  for (const auto& node : nodes_) for (const Track& t : node) if (t.type == 11 || t.type == 12) return true;
  return false;
}

void FigaTree::apply_visibility(float frame, std::vector<HsdModel::Joint>& joints) const {
  for (size_t j = 0; j < nodes_.size() && j < joints.size(); ++j) {
    for (const Track& t : nodes_[j]) {
      if (t.type != 11 && t.type != 12) continue;
      const uint8_t* data = archive_.bytes(t.data, t.length);
      if (!data || (float)t.start + frame < 0) continue;
      const bool hidden = !(evaluate_track(data, t.length, t.start, t.frac_value, t.frac_slope, frame) > 0.5f);
      joints[j].hidden = hidden;
      if (t.type != 12) continue;
      for (size_t k = j + 1; k < joints.size(); ++k) {   // everything under it (tree order)
        int p = joints[k].parent;
        while (p >= 0 && (size_t)p != j) p = joints[(size_t)p].parent;
        if (p < 0) break;
        joints[k].hidden = hidden;
      }
    }
  }
}

void FigaTree::apply_mapped(float frame, std::vector<HsdModel::Srt>& pose, const std::vector<uint8_t>& joint_of, int root_motion_joint,
                            const std::vector<int>* whole) const {
  for (size_t k = 0; k < nodes_.size() && k < joint_of.size(); ++k) {
    const size_t j = joint_of[k];
    if (j >= pose.size()) continue;
    // A motion of another kind (the thrown ones: the common kind 0x21) gives a joint without the
    // part flag flags_b3 (ftParts_80074A74: TopN, TransN, XRotN, YRotN, HipN, TransN2) its tracks
    // only up to the first translation track: fn_8001E60C skips translation tracks without stepping
    // past them, so it stops there (the tracks after, scale, are left out too).
    const bool cut = whole && std::find(whole->begin(), whole->end(), (int)j) == whole->end();
    for (const Track& t : nodes_[k]) {
      if (cut && t.type >= 5 && t.type <= 7) break;
      const uint8_t* data = archive_.bytes(t.data, t.length);
      if (!data || (float)t.start + frame < 0) continue;
      apply_track_value(pose[j], t.type, evaluate_track(data, t.length, t.start, t.frac_value, t.frac_slope, frame), (int)j == root_motion_joint);
    }
  }
}

// spline.c: the point at `along` (0..1 of its length) of an HSD_Spline (+0 its kind: 0 straight lines,
// 1 Bezier, 2 B-spline, 3 cardinal; +2 how many points it goes through; +4 tension; +8 the control
// points; +0xC its length; +0x10 where each segment starts, as a fraction of the length; +0x14 each
// segment's speed squared as a polynomial of degree 4).
static bool spline_point(const Archive& a, uint32_t spline, float along, float out[3]) {
  auto f = [&](uint32_t at) { uint32_t w = 0; a.u32(at, &w); float v; std::memcpy(&v, &w, 4); return std::isfinite(v) ? v : 0.0f; };
  const uint8_t* head = a.bytes(spline, 4);
  uint32_t cv = 0, seg = 0, poly = 0;
  if (!head || !a.pointer(spline + 8, &cv)) return false;
  const int kind = head[0], n = (int16_t)(head[2] << 8 | head[3]);
  if (kind > 3 || n < 2 || n > 4096) return false;
  along = std::clamp(along, 0.0f, 1.0f);
  // splArcLengthGetParameter: which segment, and how far along it (its length by Simpson's rule, halved
  // down to the place).
  float u = along;
  if (along > 0.0f && along < 1.0f) {
    if (!a.pointer(spline + 0x10, &seg)) return false;
    int i = 0;
    while (i < n - 2 && f(seg + 4u * (uint32_t)(i + 1)) < along) ++i;
    const float from = f(seg + 4u * (uint32_t)i), to = f(seg + 4u * (uint32_t)(i + 1));
    float t = 0;
    if (kind == 0) {
      t = to > from ? (along - from) / (to - from) : 0.0f;
    } else {
      if (!a.pointer(spline + 0x14, &poly)) return false;
      float k[5];
      for (uint32_t j = 0; j < 5; ++j) k[j] = f(poly + 0x14u * (uint32_t)i + 4 * j);
      auto speed = [&](float x) { return std::sqrt(std::max(0.0f, (((k[0] * x + k[1]) * x + k[2]) * x + k[3]) * x + k[4])); };
      float left = f(spline + 0x0C) * (along - from), lo = 0.0f, hi = 1.0f;
      for (int guard = 0; guard < 40 && hi - lo >= 0.00001f; ++guard) {
        t = (lo + hi) * 0.5f;
        const float dx = (t - lo) / 8.0f;
        float sum = speed(lo) + speed(t);
        for (int j = 1; j < 8; ++j) sum += (j & 1 ? 4.0f : 2.0f) * speed(lo + dx * (float)j);
        const float length = dx * sum / 3.0f;
        if (left < 0.00001f + length) hi = t; else { lo = t; left -= length; }
      }
    }
    u = (t + (float)i) / (float)(n - 1);
  }
  // splGetSplinePoint.
  int i = u < 1.0f ? (int)(u * (float)(n - 1)) : n - 2;
  i = std::clamp(i, 0, n - 2);
  const float t = u < 1.0f ? u * (float)(n - 1) - (float)i : 1.0f, t2 = t * t, t3 = t2 * t, r = 1.0f - t;
  float w[4] = {0, 0, 0, 0};
  switch (kind) {
    case 0: w[0] = r; w[1] = t; break;
    case 1: w[0] = r * r * r; w[1] = 3 * t * r * r; w[2] = 3 * t2 * r; w[3] = t3; break;
    case 2: w[0] = r * r * r / 6; w[1] = (4 + 3 * t3 - 6 * t2) / 6; w[2] = (3 * (-t3 + t2 + t) + 1) / 6; w[3] = t3 / 6; break;
    default: {
      const float s = f(spline + 4);
      w[0] = s * (-t3 + 2 * t2 - t); w[1] = (2 - s) * t3 + (s - 3) * t2 + 1;
      w[2] = (s - 2) * t3 + (3 - 2 * s) * t2 + s * t; w[3] = s * (t3 - t2);
      break;
    }
  }
  const uint32_t first = cv + 12u * (uint32_t)(kind == 1 ? 3 * i : i);
  for (uint32_t k = 0; k < 3; ++k) {
    out[k] = 0;
    for (uint32_t j = 0; j < (kind == 0 ? 2u : 4u); ++j) out[k] += w[j] * f(first + 12 * j + 4 * k);
  }
  return true;
}

// The spline is in its own joint's space, beside the moving one (Randall's is turned half around: with
// it the path starts at the joint's rest place, as every stage's does; HSD_WObjGetPosition for a light).
bool path_point(const Archive& a, uint32_t aobj, float along, float out[3]) {
  auto f = [&](uint32_t at) { uint32_t w = 0; a.u32(at, &w); float v; std::memcpy(&v, &w, 4); return std::isfinite(v) ? v : 0.0f; };
  uint32_t path = 0, spline = 0;
  float at[3], jr[3], js[3], jt[3];
  if (!a.pointer(aobj + 0x0C, &path) || !a.pointer(path + 0x10, &spline) || !spline_point(a, spline, along, at)) return false;
  for (uint32_t k = 0; k < 3; ++k) { jr[k] = f(path + 0x14 + 4 * k); js[k] = f(path + 0x20 + 4 * k); jt[k] = f(path + 0x2C + 4 * k); }
  const Mtx34 m = Mtx34::srt(js, jr, jt);
  for (int k = 0; k < 3; ++k) out[k] = m.m[k][0] * at[0] + m.m[k][1] * at[1] + m.m[k][2] * at[2] + m.m[k][3];
  return true;
}

float apply_anim_joint(const Archive& a, uint32_t anim_joint, float frame, HsdModel& model, bool loop, size_t first_joint, bool siblings,
                       bool below) {
  auto& joints = model.joints();
  auto& pose = model.pose();
  float longest = 0;
  size_t index = first_joint;
  auto f32at = [&](uint32_t at) { uint32_t w = 0; a.u32(at, &w); float v; std::memcpy(&v, &w, 4); return std::isfinite(v) ? v : 0.0f; };
  auto hide_all = [&](size_t j, bool hidden) {   // the joint and everything under it
    joints[j].hidden = hidden;
    for (size_t k = j + 1; k < joints.size(); ++k) {
      int p = joints[k].parent;
      while (p >= 0 && (size_t)p != j) p = joints[(size_t)p].parent;
      if (p < 0) break;   // joints after a subtree are not in it (tree order)
      joints[k].hidden = hidden;
    }
  };
  std::function<void(uint32_t, bool)> walk = [&](uint32_t aj, bool top) {
    for (int guard = 0; guard < 4096 && index < joints.size(); ++guard) {
      const size_t j = index++;
      uint32_t aobj = 0, fobj = 0;
      if (a.pointer(aj + 8, &aobj)) {
        const float end = f32at(aobj + 4);
        uint32_t aflags = 0;
        a.u32(aobj, &aflags);
        longest = std::max(longest, end);
        const bool loops = loop || (aflags & 0x20000000u) != 0;   // AOBJ_ANIM_LOOP
        const float t = loops && end > 0 ? std::fmod(std::max(0.0f, frame), end) : std::min(std::max(0.0f, frame), end);
        for (bool more = a.pointer(aobj + 8, &fobj); more; more = a.pointer(fobj, &fobj)) {
          uint32_t length = 0, data = 0;
          a.u32(fobj + 4, &length);
          const uint8_t* h = a.bytes(fobj + 0x0C, 3);
          if (!h || !a.pointer(fobj + 0x10, &data)) continue;
          const uint8_t* b = a.bytes(data, length);
          if (!b) continue;
          // A track that has not begun leaves the joint as it was (HSD_FObjInterpretAnim: its time is below 0).
          if (f32at(fobj + 8) + t < 0) continue;
          const float v = evaluate_track(b, length, (int16_t)f32at(fobj + 8), h[1], h[2], t);
          HsdModel::Srt& s = pose[j];
          switch (h[0]) {
            case 1: s.rot[0] = v; break;
            case 2: s.rot[1] = v; break;
            case 3: s.rot[2] = v; break;
            case 4: {   // PATH (jobj.c): its place along the spline of the joint its AObj names
              float at[3];
              if (path_point(a, aobj, v, at)) std::memcpy(s.pos, at, sizeof at);
              break;
            }
            case 5: s.pos[0] = v; break;
            case 6: s.pos[1] = v; break;
            case 7: s.pos[2] = v; break;
            case 8: s.scale[0] = std::fabs(v) < 1e-3f ? 1e-3f : v; break;
            case 9: s.scale[1] = std::fabs(v) < 1e-3f ? 1e-3f : v; break;
            case 10: s.scale[2] = std::fabs(v) < 1e-3f ? 1e-3f : v; break;
            case 11: joints[j].hidden = !(v > 0.5f); break;   // NODE
            case 12: hide_all(j, !(v > 0.5f)); break;          // BRANCH
            default: break;
          }
        }
      }
      uint32_t child = 0, next = 0;
      if (top && !below) break;
      if (a.pointer(aj, &child)) walk(child, false);
      {
        // The joints under this one that have no animation are still there, in order.
        const int me = (int)j;
        while (index < joints.size() && joints[index].parent >= 0) {
          int p = joints[index].parent;
          while (p >= 0 && p != me) p = joints[(size_t)p].parent;
          if (p != me) break;
          ++index;
        }
      }
      if (top && !siblings) break;
      if (!a.pointer(aj + 4, &next)) break;
      aj = next;
    }
  };
  walk(anim_joint, true);
  return longest;
}

}  // namespace launcher
