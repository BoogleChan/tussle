// The match camera (melee decomp cm/camera.c, the standard mode Camera_8002B3D4, and
// ft/ftcamera.c for the fighters' boxes). See match_camera.h.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "match_camera.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <iterator>

namespace launcher {
namespace {

constexpr float kDeg = 0.0174532925f;

// The game's camera tuning (cm_803BCCA0) this mode reads.
constexpr float kAimBase = -30.0f;                  // x8
constexpr float kTiltUp = 5.0f, kTiltDown = -7.0f;  // xC, x10: the vertical turn's limits
constexpr float kTurnMax = 17.5f;                   // x14, x18: the horizontal turn's limits
constexpr float kBiasNear = 0.0f, kBiasFar = 0.0682f, kBiasFrom = 60.0f, kBiasTo = 120.0f;   // x1C..x28
constexpr float kFollowNear = 0.05f, kFollowFar = 0.1f, kFollowFrom = 120.0f, kFollowTo = 900.0f;   // x2C..x38
constexpr float kMove = 0.15f;                      // x3C
constexpr float kFovRate = 0.1f;                    // x44
// How far each subject's box reaches, by how many subjects there are (cm_803BCB9C).
constexpr float kTrackWeight[] = {0.0f, 1.5f, 1.32f, 1.16f, 1.0f};

// lbVector_Rotate's sine and cosine (lbvector.c): a fifth-order polynomial, not the library's.
// The camera's keep-inside test turns its view corners with them, and the game's camera follows
// these numbers to the last digit (state log), so the preview uses them too.
float lb_sin(float a) {
  constexpr float kPi = 3.14159265358979f, kTau = 6.28318530717959f;
  if (a > kPi) a -= kTau;
  else if (a < -kPi) a += kTau;
  return 0.9878619909286499f * a - 0.15527099370956421f * a * a * a + 0.0056429998949170113f * a * a * a * a * a;
}
float lb_cos(float a) { return lb_sin(a + 1.5707963267949f); }

void rotate_x(float v[3], float a) {
  const float s = lb_sin(a), c = lb_cos(a);
  const float y = v[1] * c - v[2] * s, z = v[1] * s + v[2] * c;
  v[1] = y; v[2] = z;
}

void rotate_y(float v[3], float a) {
  const float s = lb_sin(a), c = lb_cos(a);
  const float x = v[0] * c + v[2] * s, z = v[2] * c - v[0] * s;
  v[0] = x; v[2] = z;
}

void normalize(float v[3]) {
  const float l = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
  if (l > 0) for (int k = 0; k < 3; ++k) v[k] /= l;
}

}  // namespace

void MatchCamera::reset(const StageCamera& stage) {
  stage_ = stage;
  // Where the game's camera object starts (cm_803BCB3C, cm_803BCB50, 30 degrees).
  const float eye[3] = {0.0f, 40.241425f, 300.241f}, at[3] = {0.0f, 10.0f, 0.0f};
  for (int k = 0; k < 3; ++k) {
    t_.pos[k] = t_.target_pos[k] = eye[k];
    t_.interest[k] = t_.target_interest[k] = at[k];
  }
  t_.fov = t_.target_fov = 30.0f;
  subjects_.clear();
  items_.clear();
  stage_subject_ = Subject();
}

void MatchCamera::stage_subject(bool framed, float x, float y, const float box[4]) {
  Subject& s = stage_subject_;
  s.active = true;
  s.state = framed ? kActive : kInactive;
  s.pos[0] = x; s.pos[1] = y;
  for (int k = 0; k < 4; ++k) s.target[k] = box[k];
}

// Camera_8002928C: whether a subject is framed this frame. An auto subject is framed only while
// it is in the middle part of the camera's limits (35% to 65% across and up); leaving it locks it
// out for 600 frames (counted down each time it is asked).
bool MatchCamera::framed(Subject& s) const {
  if (!s.active || s.state == kInactive) return false;
  if (s.state == kAuto) {
    if (s.timer != 0) { --s.timer; return false; }
    const float fx = (s.pos[0] - left()) / (right() - left()), fy = (s.pos[1] - bottom()) / (top() - bottom());
    auto out = [](float v) { return v > 0.65f || v < 0.35f; };
    if (out(fx) || out(fy)) {
      if (s.was_framed) { s.was_framed = false; s.timer = 600; }
      return false;
    }
    s.timer = 0;
  }
  s.was_framed = true;
  return true;
}

void MatchCamera::items_begin() {
  for (auto& it : items_) it.second.touched = false;
}

void MatchCamera::item(uint32_t spawn, int state, float x, float y) {
  if (state == kInactive) return;
  auto found = items_.find(spawn);
  if (found == items_.end()) {
    // A new subject (Camera_80029044): the default box, easing toward the items' box.
    Item it;
    it.subject.active = true;
    it.subject.state = state;
    it.subject.target[0] = item_box_[0]; it.subject.target[1] = item_box_[1];
    it.subject.target[2] = item_box_[2]; it.subject.target[3] = item_box_[3];
    found = items_.emplace(spawn, it).first;
  }
  found->second.touched = true;
  found->second.subject.pos[0] = x;
  found->second.subject.pos[1] = y;
}

void MatchCamera::items_end() {
  for (auto it = items_.begin(); it != items_.end();) it = it->second.touched ? std::next(it) : items_.erase(it);
}

bool MatchCamera::kirby_up_throw(const replay::Frames& frames, int port, int follower, int32_t frame) {
  const replay::FighterFrame* f = frames.at(port, follower, frame);
  if (!f) return false;
  if (f->action == 0xDD) return f->character == 4;
  for (int p = 0; p < 4; ++p)   // thrown: by a Kirby in his up throw (the nearest is the only one)
    if (p != port)
      if (const replay::FighterFrame* t = frames.at(p, 0, frame))
        if (t->character == 4 && t->action == 0xDD && std::fabs(t->x - f->x) < 30.0f) return true;
  return false;
}

void MatchCamera::rebirth_place(const replay::Frames& frames, int port, int follower, int32_t frame, float& x, float& y) const {
  // ftCo_Rebirth_Phys: from the camera's top (fn_8016719C), each frame goes 1/(frames left) of what is left, of 60. So a
  // step, times the frames that were left before it, tells where it is going (a stage's moving place too).
  constexpr int kRide = 60;   // p_ftCommonData's rebirth_countdown
  const replay::FighterFrame* f = frames.at(port, follower, frame);
  if (!f) return;
  int steps = 1;
  const replay::FighterFrame* before = nullptr;
  for (; steps < kRide; ++steps) {
    const replay::FighterFrame* p = frames.at(port, follower, frame - steps);
    if (!p || p->action != 0x0C) break;
    if (!before) before = p;
  }
  const float left = (float)(kRide - steps + 1);
  const float from_x = before ? before->x : f->x, from_y = before ? before->y : top();
  x = from_x + (f->x - from_x) * left;
  y = from_y + (f->y - from_y) * left;
}

int MatchCamera::item_camera_state(int kind) {
  // The fighter articles with a camera kind in their attributes (byte 1, bits 1-2), found by
  // reading every fighter's article list: Ness's PK Flash (and its blast) and Zelda's Din's Fire
  // (and its blast) frame while near the middle; PK Thunder always does.
  // The common items (ItCo.dat's article attributes, the same byte): the box (1), the barrel (2)
  // and a few others frame while near the middle (2); checked against the game's camera subjects
  // (state log). 0x2A's 1 is CmSubjectState's inactive, so it never frames.
  switch (kind) {
    case 0x44: case 0x4E: case 0x6C: case 0x6D: return kAuto;
    case 0x45: return kActive;
    case 0x01: case 0x02: case 0x04: case 0x05: case 0x08: case 0x09: case 0x0B: case 0x1A: case 0x1B: case 0x1C:
    case 0x1D: case 0x21: case 0x22:
      return kAuto;
    default: return kInactive;
  }
}

void MatchCamera::track(int i, float x, float y, float facing, const float box[6], float scale, int mode, bool reset) {
  if (i < 0) return;
  if ((size_t)i >= subjects_.size()) subjects_.resize((size_t)i + 1);
  Subject& s = subjects_[(size_t)i];
  float b[6];
  for (int k = 0; k < 6; ++k) b[k] = box[k] * scale;
  // Its reach ahead is stretched by the stage's zoom setting; facing left mirrors the box.
  auto horizontal = [&] {
    if (facing >= 0) { s.target[0] = b[2]; s.target[1] = b[1] * stage_.fixed_zoom; }
    else { s.target[0] = -b[1] * stage_.fixed_zoom; s.target[1] = -b[2]; }
  };
  if (reset || !s.active) {
    // ftCamera_80076064: active, the whole box taken at once, the vertical reach set.
    s.active = true;
    s.state = kActive;
    horizontal();
    s.target[2] = b[3]; s.target[3] = b[4]; s.target[4] = b[5];
    for (int k = 0; k < 5; ++k) s.ext[k] = s.target[k];
    s.pos[0] = x;
    s.pos[1] = y + b[0];
    if (mode != kRebirth) return;
  }
  s.state = mode == kOut ? kInactive : kActive;
  switch (mode) {
    case kOut:
    case kFrozen:
      break;
    case kTop:
      // ftCamera_80076320: the box as usual, the place drawn in to the camera's top and put on
      // the blast zone's top.
      horizontal();
      s.pos[0] = stage_.blast_top != 0 ? x * stage_.top / stage_.blast_top : x;
      s.pos[1] = stage_.blast_top + stage_.centre[1];
      break;
    case kRebirth:
      // ftCo_Rebirth_Cam: the platform's stopping place; the box is left as it is.
      s.pos[0] = x;
      s.pos[1] = y + b[0];
      break;
    default:
      horizontal();
      s.pos[0] = x;
      s.pos[1] = y + b[0];
      break;
  }
}

MatchCamera::Bounds MatchCamera::bounds() {
  Bounds b{FLT_MAX, -FLT_MAX, FLT_MAX, -FLT_MAX, 0};
  int n = 0;
  each([&](Subject& s) { n += framed(s); });
  const float m = (n < 5 ? kTrackWeight[n] : 1.0f) * stage_.track_ratio;
  auto clamp_x = [&](float v) { return std::min(std::max(v, left()), right()); };
  auto clamp_y = [&](float v) { return std::min(std::max(v, bottom()), top()); };
  each([&](Subject& s) {
    if (!framed(s)) return;
    ++b.count;
    // The subject's place held inside the limits, then each edge of its box (held inside too).
    const float bx = clamp_x(s.pos[0]), by = clamp_y(s.pos[1]);
    for (int k = 0; k < 2; ++k) {
      const float x = clamp_x(bx + s.ext[k] * m);
      b.x_min = std::min(b.x_min, x);
      b.x_max = std::max(b.x_max, x);
    }
    for (int k = 2; k < 4; ++k) {
      const float y = clamp_y(by + s.ext[k] * m);
      b.y_min = std::min(b.y_min, y);
      b.y_max = std::max(b.y_max, y);
    }
  });
  if (b.count == 0) {
    b.x_min = stage_.centre[0] - 40; b.x_max = stage_.centre[0] + 40;
    b.y_min = stage_.centre[1] - 40; b.y_max = stage_.centre[1] + 40;
  }
  // Room below grows as the camera pulls back.
  const float z = std::fabs(t_.pos[2]);
  const float zf = z < 80 ? 0.0f : z > 5000 ? 1.0f : (z - 80) / 4920;
  b.y_min -= 390 * zf + 10;
  return b;
}

// Where the camera should be to see all of `b` (Camera_80029CF8): turned a little toward what it
// frames, its distance the one that fits both ways.
void MatchCamera::aim(const Bounds& b) {
  const float dx = b.x_max - b.x_min, dy = b.y_max - b.y_min, spread = std::max(dx, dy);
  const float cx = stage_.centre[0], cy = stage_.centre[1];
  const float bias = spread > kBiasTo ? kBiasFar : spread < kBiasFrom ? kBiasNear
                   : (kBiasFar - kBiasNear) * ((spread - kBiasFrom) / (kBiasTo - kBiasFrom)) + kBiasNear;
  const float mid_y = ((b.y_min - cy) + (b.y_max - cy)) * (0.5f - bias) + cy;
  float pitch = -((mid_y + kAimBase) * stage_.turn_y) * kDeg;
  pitch = std::min(std::max(pitch, kTiltDown * kDeg), kTiltUp * kDeg);
  pitch += stage_.pan * kDeg;
  const float half = 0.5f * t_.fov * kDeg;
  const float tu = std::tan(half + pitch), td = std::tan(half - pitch);
  const float dist_y = dy / (tu + td);
  const float y_off = dist_y * std::tan(pitch);
  t_.target_interest[1] = y_off + (b.y_max - dist_y * tu);

  float yaw = -((0.5f * (b.x_min + b.x_max) - cx) * stage_.turn_x) * kDeg;
  yaw = std::min(std::max(yaw, -kTurnMax * kDeg), kTurnMax * kDeg);
  const float tr = kAspect * std::tan(half - yaw), tl = kAspect * std::tan(half + yaw);
  const float dist_x = dx / (tr + tl);
  const float x_off = kAspect * (dist_x * std::tan(yaw));
  t_.target_interest[0] = (b.x_max - dist_x * tr) - x_off;
  t_.target_interest[2] = 0;
  const float dist = std::min(std::max(std::max(dist_y, dist_x), stage_.min_distance), stage_.max_distance);
  t_.target_pos[0] = t_.target_interest[0] + x_off;
  t_.target_pos[1] = t_.target_interest[1] - y_off;
  t_.target_pos[2] = t_.target_interest[2] + dist;
}

// Keep what it sees on the stage's plane inside the camera's limits (Camera_8002A768): each
// corner of the view, cast onto z = 0, pushes the camera back in.
void MatchCamera::keep_inside() {
  const float half = 0.5f * t_.target_fov * kDeg;
  float d[3] = {t_.target_interest[0] - t_.target_pos[0], t_.target_interest[1] - t_.target_pos[1],
                t_.target_interest[2] - t_.target_pos[2]};
  normalize(d);
  const float pitch = std::atan2(d[1], -d[2]), yaw = std::atan2(-d[0], -d[2]);
  float push_l = 0, push_r = 0, push_t = 0, push_b = 0;
  bool l = false, r = false, t = false, bo = false;
  for (int up = 0; up < 2; ++up) {
    for (int lft = 0; lft < 2; ++lft) {
      float c[3] = {0, 0, -1};
      rotate_x(c, up ? half : -half);
      rotate_y(c, lft ? half : -half);
      c[0] *= kAspect;
      normalize(c);
      rotate_x(c, pitch);
      rotate_y(c, yaw);
      if (!(c[2] < -0.001f)) continue;
      const float k = -t_.target_pos[2] / c[2];
      const float x = c[0] * k + t_.target_pos[0], y = c[1] * k + t_.target_pos[1];
      if (lft && x < left() && left() - x > push_l) { push_l = left() - x; l = true; }
      if (!lft && x > right() && right() - x < push_r) { push_r = right() - x; r = true; }
      if (up && y > top() && top() - y < push_t) { push_t = top() - y; t = true; }
      if (!up && y < bottom() && bottom() - y > push_b) { push_b = bottom() - y; bo = true; }
    }
  }
  float fix[2] = {0, 0};
  fix[0] = l && r ? 0.5f * (push_l + push_r) : l ? push_l : r ? push_r : 0.0f;
  fix[1] = t && bo ? 0.5f * (push_b + push_t) : t ? push_t : bo ? push_b : 0.0f;
  for (int k = 0; k < 2; ++k) { t_.target_pos[k] += fix[k]; t_.target_interest[k] += fix[k]; }
}

void MatchCamera::step(bool snap) {
  // Each box eases toward its target, half a unit a frame.
  each([&](Subject& s) {
    if (!framed(s)) return;
    for (int k = 0; k < 5; ++k) {
      const float d = s.target[k] - s.ext[k];
      s.ext[k] = d > 0.5f ? s.ext[k] + 0.5f : d < -0.5f ? s.ext[k] - 0.5f : s.target[k];
    }
  });
  const Bounds b = bounds();
  t_.target_fov = stage_.fov;
  t_.fov += (t_.target_fov - t_.fov) * kFovRate;
  // Camera_80029BC4: the distance the shakes are sized by (the bounds over the full field of
  // view's tangent, not half of it; checked against the game's shakes, state log).
  {
    const float tf = std::tan(t_.target_fov * kDeg);
    const float d = std::max((b.y_max - b.y_min) / tf, (b.x_max - b.x_min) / (kAspect * tf));
    dist_ = std::min(std::max(d, stage_.min_distance), stage_.max_distance);
  }
  aim(b);
  keep_inside();
  // Then it moves part of the way there: the interest faster the more it frames.
  const float spread = b.count ? std::max(b.x_max - b.x_min, b.y_max - b.y_min) : 99999.0f;
  const float follow = spread > kFollowTo ? kFollowFar : spread < kFollowFrom ? kFollowNear
                     : ((spread - kFollowFrom) / (kFollowTo - kFollowFrom)) * (kFollowFar - kFollowNear) + kFollowNear;
  const float ease = std::min(std::max(follow * stage_.smooth, 0.0001f), 1.0f);
  for (int k = 0; k < 2; ++k) t_.interest[k] += (t_.target_interest[k] - t_.interest[k]) * ease;
  const float move = std::min(kMove * stage_.smooth, 1.0f);
  for (int k = 0; k < 3; ++k) t_.pos[k] += (t_.target_pos[k] - t_.pos[k]) * move;
  if (snap) {
    for (int k = 0; k < 3; ++k) { t_.pos[k] = t_.target_pos[k]; t_.interest[k] = t_.target_interest[k]; }
    t_.fov = t_.target_fov;
    // The game's camera is already where it frames the fighters at the match's first frame,
    // framed from there (its room below depends on how far back it is): again from the snapped
    // place until it stays, as the first frame of the state log shows. (Twice more where the stage
    // has a field of view of its own, Yoshi's Story's 20 degrees: the first place is by the 30 it starts with.)
    for (int n = 0; n < 4; ++n) {
      aim(bounds());
      keep_inside();
      for (int k = 0; k < 3; ++k) { t_.pos[k] = t_.target_pos[k]; t_.interest[k] = t_.target_interest[k]; }
    }
  }
}

MatchCamera::View MatchCamera::view() const {
  View v;
  for (int k = 0; k < 3; ++k) { v.eye[k] = t_.pos[k]; v.interest[k] = t_.interest[k]; }
  v.fov = t_.fov;
  v.dist = dist_;
  return v;
}

}  // namespace launcher
