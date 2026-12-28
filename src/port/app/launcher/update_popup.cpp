// SPDX-License-Identifier: GPL-3.0-or-later
#include "update_popup.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include "hsd_anim.h"

namespace launcher {
namespace {

// The window: where the clip notice opens, larger, as it holds a picture, and clear of the launcher's own frame.
constexpr float kX0 = 472, kX1 = 606, kY0 = 411, kY1 = 456;
constexpr double kOpen = 10.0 / 60.0, kHold = 90.0 / 60.0;   // the clip notice's
// The part of the challenger screen in it, in that screen's 640x480.
constexpr float kFromX = 38, kFromY = 298, kScale = (kX1 - kX0) / 372.0f;
constexpr float kWordX = 56, kWordY = 343, kWordW = 163, kWordH = 48;   // the word: where WARNING starts, level with the sign
constexpr int kSign = 10, kWords = 11, kFoe = 12;                       // the model's joints: "!", the words, "A new foe has appeared!"
constexpr int kInkW = 184, kInkH = 96, kTop = 2, kBottom = 47;          // the words' picture; WARNING's rows in it
constexpr float kRest = -18;                                            // where the words' joint comes to rest
constexpr float kSlant = 0.27f;                                         // its lean, columns a row

float f32_be(const Archive& a, uint32_t at) {
  uint32_t v = 0;
  a.u32(at, &v);
  float f;
  std::memcpy(&f, &v, 4);
  return f;
}

}  // namespace

bool updating_word(const uint8_t* i4, std::vector<uint8_t>& out, int& w, int& h, float& used) {
  auto ink = [&](int x, int y) -> float {
    if (x < 0 || y < 0 || x >= kInkW || y >= kInkH) return 0;
    const uint8_t b = i4[((y / 8) * (kInkW / 8) + x / 8) * 32 + (y % 8) * 4 + (x % 8) / 2];
    return (float)((x & 1) ? b & 15 : b >> 4) / 15.0f;
  };
  // Each letter alone: its pixels that touch (the slanted letters' columns overlap, their strokes don't).
  std::vector<int> of((size_t)kInkW * kInkH, -1);
  auto letter = [&](int sx, int id) {
    std::vector<int> todo;
    for (int y = 20; y < 30 && todo.empty(); ++y) if (ink(sx, y) > 0.35f) todo.push_back(y * kInkW + sx);
    if (todo.empty()) return false;
    of[(size_t)todo[0]] = id;
    while (!todo.empty()) {
      const int at = todo.back(), x = at % kInkW, y = at / kInkW;
      todo.pop_back();
      static const int to[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
      for (const auto& d : to) {
        const int nx = x + d[0], ny = y + d[1];
        if (nx < 0 || ny < 0 || nx >= kInkW || ny > kBottom + 1) continue;
        int& o = of[(size_t)(ny * kInkW + nx)];
        if (o < 0 && ink(nx, ny) > 0.35f) { o = id; todo.push_back(ny * kInkW + nx); }
      }
    }
    return true;
  };
  enum { A, R, N, I, G };
  // A point inside each, on rows 20 to 30 of the picture.
  if (!letter(41, A) || !letter(62, R) || !letter(84, N) || !letter(112, I) || !letter(146, G)) return false;
  // A letter's soft pixel: its own, or one beside it.
  auto cut = [&](int id, int x, int y) -> float {
    for (int dy = -1; dy <= 1; ++dy) for (int dx = -1; dx <= 1; ++dx) {
      const int nx = x + dx, ny = y + dy;
      if (nx >= 0 && ny >= 0 && nx < kInkW && ny < kInkH && of[(size_t)(ny * kInkW + nx)] == id) return ink(x, y);
    }
    return 0;
  };
  auto lean = [](float y) { return kSlant * ((float)kBottom - y); };
  auto smooth_cut = [&](int id, float x, float y) {
    const float fx = x - 0.5f, fy = y - 0.5f;
    const int x0 = (int)std::floor(fx), y0 = (int)std::floor(fy);
    const float u = fx - (float)x0, v = fy - (float)y0;
    return (cut(id, x0, y0) * (1 - u) + cut(id, x0 + 1, y0) * u) * (1 - v) + (cut(id, x0, y0 + 1) * (1 - u) + cut(id, x0 + 1, y0 + 1) * u) * v;
  };
  // How far a letter reaches, upright.
  struct Reach { float a = 1e9f, b = -1e9f; } reach[5];
  for (int y = kTop; y <= kBottom; ++y) for (int x = 0; x < kInkW; ++x) {
    const int id = of[(size_t)(y * kInkW + x)];
    if (id < 0) continue;
    const float u = (float)x + 0.5f - lean((float)y + 0.5f);
    reach[id].a = std::min(reach[id].a, u - 0.5f);
    reach[id].b = std::max(reach[id].b, u + 0.5f);
  }
  constexpr float kStem = 7.4f, kBar = 7.6f, kHigh = 45;   // the strokes of WARNING; a letter's height
  // The drawn letters, upright, from their top left: how far inside a rounded box a point is.
  auto box = [](float x, float y, float x0, float y0, float x1, float y1, float r_left, float r_right) {
    const float cx = (x0 + x1) * 0.5f, cy = (y0 + y1) * 0.5f, r = x < cx ? r_left : r_right;
    const float qx = std::fabs(x - cx) - (x1 - x0) * 0.5f + r, qy = std::fabs(y - cy) - (y1 - y0) * 0.5f + r;
    return -(std::min(std::max(qx, qy), 0.0f) + std::hypot(std::max(qx, 0.0f), std::max(qy, 0.0f)) - r);
  };
  auto solid = [](float inside) { return std::clamp(inside * 2.0f + 0.5f, 0.0f, 1.0f); };   // twice the size: half a pixel of edge
  auto drawn = [&](char ch, float x, float y) {
    if (ch == 'U') return solid(std::min(box(x, y, 0, -30, 23, kHigh, 9, 9), std::min(y, -box(x, y, kStem, -30, 23 - kStem, kHigh - kBar, 3, 3))));
    if (ch == 'D') return solid(std::min(box(x, y, 0, 0, 23.5f, kHigh, 0.1f, 10), -box(x, y, kStem, kBar, 23.5f - kStem, kHigh - kBar, 0.1f, 4)));
    return solid(std::max(box(x, y, 0, 0, 21, kBar, 0.1f, 0.1f), box(x, y, 10.5f - kStem / 2, 0, 10.5f + kStem / 2, kHigh, 0.1f, 0.1f)));   // T
  };
  struct Place { char ch; int id; float w, before; };
  const float p_w = 25;
  const Place word[8] = {{'U', -1, 23, 0}, {'P', R, p_w, 3.0f}, {'D', -1, 23.5f, 1.4f}, {'A', A, reach[A].b - reach[A].a, 1.8f},
                         {'T', -1, 21, -3.5f}, {'I', I, reach[I].b - reach[I].a, 1.6f}, {'N', N, reach[N].b - reach[N].a, 1.6f},
                         {'G', G, reach[G].b - reach[G].a, 1.6f}};
  w = 416; h = 96;
  out.assign((size_t)w * h, 0);
  float at = 1.0f;
  for (const Place& p : word) {
    at += p.before;
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
      const float py = ((float)y + 0.5f) * 0.5f, px = ((float)x + 0.5f) * 0.5f;   // in the picture's own pixels
      const float u = px - lean(py) - at;
      if (u < -3 || u > p.w + 3) continue;
      float v = 0;
      if (p.id < 0) v = drawn(p.ch, u, py - (float)kTop);
      else {
        v = smooth_cut(p.id, u + reach[p.id].a + lean(py), py);
        // R without its leg: below the bowl only the stem goes on.
        if (p.id == R && py > 27.5f) v = std::min(v, solid(kStem + 0.2f - u));
      }
      uint8_t& o = out[(size_t)y * w + x];
      o = std::max(o, (uint8_t)std::lround(std::clamp(v, 0.0f, 1.0f) * 255));
    }
    at += p.w;
  }
  used = std::min(1.0f, (at + lean((float)kTop) + 1.0f) * 2.0f / (float)w);
  return true;
}

bool UpdatePopup::load(Canvas& c, const std::function<bool(const char*, std::vector<uint8_t>&)>& disc_file) {
  ready_ = false;
  std::vector<uint8_t> bytes;
  if (!disc_file || !(disc_file("NtAppro.usd", bytes) || disc_file("NtAppro.dat", bytes)) || !archive_.load(std::move(bytes))) return false;
  uint32_t scene = 0, list = 0, model = 0, joint = 0, slot = 0, q = 0;
  if (!archive_.root("ScNtcApproach_scene_data", &scene) || !archive_.pointer(scene, &list) || !archive_.pointer(list, &model) ||
      !archive_.pointer(model, &joint) || !model_.load_at(c, archive_, joint) || (int)model_.joints().size() <= kFoe) return false;
  if (archive_.pointer(model + 4, &slot)) archive_.pointer(slot, &anim_);
  if (archive_.pointer(model + 8, &slot)) archive_.pointer(slot, &mat_);
  if (!anim_) return false;
  // Its camera (HSD_CObjDesc), lights and fog, as its scene has them.
  float eye[3] = {0, 0, 18.9f}, at[3] = {};
  if (archive_.pointer(scene + 4, &slot) && archive_.pointer(slot, &q)) {
    uint32_t w = 0;
    if (archive_.pointer(q + 0x18, &w)) for (uint32_t k = 0; k < 3; ++k) eye[k] = f32_be(archive_, w + 4 + 4 * k);
    if (archive_.pointer(q + 0x1C, &w)) for (uint32_t k = 0; k < 3; ++k) at[k] = f32_be(archive_, w + 4 + 4 * k);
    view_.near_z = f32_be(archive_, q + 0x28); view_.far_z = f32_be(archive_, q + 0x2C);
    view_.fov_y = f32_be(archive_, q + 0x30); view_.aspect = f32_be(archive_, q + 0x34);
  }
  if (!(view_.fov_y > 1 && view_.fov_y < 170 && view_.aspect > 0.1f && view_.near_z > 0 && view_.far_z > view_.near_z)) return false;
  view_.view = View3D::look_at(eye, at);
  if (archive_.pointer(scene + 8, &slot)) load_light_lists(archive_, slot, lights_);
  if (!lights_.empty()) view_.lights = &lights_;
  if (archive_.pointer(scene + 12, &slot) && archive_.pointer(slot, &q)) {
    uint32_t type = 0, col = 0;
    if (archive_.u32(q, &type) && archive_.u32(q + 0x10, &col)) {
      fog_.type = (int)type;
      fog_.start = f32_be(archive_, q + 8); fog_.end = f32_be(archive_, q + 12);
      for (int k = 0; k < 3; ++k) fog_.color[k] = (uint8_t)(col >> (24 - 8 * k));
      view_.fog = &fog_;
    }
  }
  // The word. The words' own mesh is left out of the model.
  const Texture words = model_.mesh_texture(model_.mesh_of(kWords, 0));
  const uint8_t* i4 = words.width == kInkW && words.height == kInkH && words.format == I4 && words.addr >= model_.base()
                          ? archive_.bytes(words.addr - model_.base(), kInkW * kInkH / 2) : nullptr;
  std::vector<uint8_t> flat;
  int w = 0, h = 0;
  if (!i4 || !updating_word(i4, flat, w, h, word_w_)) return false;
  std::vector<uint8_t> tiles;
  tiles.reserve(flat.size());
  for (int by = 0; by < h; by += 4) for (int bx = 0; bx < w; bx += 8) for (int y = 0; y < 4; ++y)
    tiles.insert(tiles.end(), flat.begin() + (by + y) * w + bx, flat.begin() + (by + y) * w + bx + 8);
  word_ = c.upload(tiles.data(), tiles.size(), w, h, I8);
  model_.set_tree_order(true);
  return ready_ = (bool)word_;
}

// gmapproach.c fn_801AD920: the tunnel goes round frames 0 to 300, the plates and the signs stop at 300.
void UpdatePopup::pose(float f) {
  const float round = std::fmod(f, 301.0f), once = std::min(f, 300.0f);
  model_.reset_pose();
  apply_anim_joint(archive_, anim_, once, model_, false);
  if (mat_) model_.apply_texture_animation(archive_, mat_, once);
  uint32_t child = 0;
  if (archive_.pointer(anim_, &child)) apply_anim_joint(archive_, child, round, model_, false, 1, false);
  if (mat_ && archive_.pointer(mat_, &child)) model_.apply_texture_animation(archive_, child, round, false, 1, false);
  for (int j : {8, kWords, kFoe}) model_.joints()[(size_t)j].hidden = true;   // the fighter's shape, the words, "A new foe has appeared!"
  model_.compute();
}

void UpdatePopup::draw(Canvas& c, bool on, double now) {
  if (!ready_) return;
  const double dt = std::clamp(now - last_, 0.0, 0.1);
  last_ = now;
  if (on) {
    if (open_ <= 0 && now >= until_) { since_ = now; until_ = now + kOpen + kHold; }
    until_ = std::max(until_, now + 0.05);
  }
  open_ = std::clamp(open_ + (float)((now < until_ ? dt : -dt) / kOpen), 0.0f, 1.0f);
  if (open_ <= 0) return;
  const float k = open_ * open_ * (3 - 2 * open_), f = (float)((now - since_) * 60.0);
  // Out of its middle, everything in it with it.
  const float mx = (kX0 + kX1) * 0.5f, my = (kY0 + kY1) * 0.5f;
  auto X = [&](float x) { return mx + (x - mx) * k; };
  auto Y = [&](float y) { return my + (y - my) * k; };
  auto sx = [&](float x) { return X(kX0 + (x - kFromX) * kScale); };   // from the challenger screen's own pixels
  auto sy = [&](float y) { return Y(kY0 + (y - kFromY) * kScale); };
  constexpr float b = 2.4f;   // the frame's two lines
  c.rect(X(kX0), Y(kY0), X(kX1), Y(kY1), Color(16, 16, 89));
  pose(f);
  c.set_clip(X(kX0 + b), Y(kY0 + b), X(kX1 - b), Y(kY1 - b));
  c.clear_depth();
  view_.x = sx(0); view_.y = sy(0); view_.w = 640 * kScale * k; view_.h = 480 * kScale * k;
  model_.draw(c, view_);
  // The word where the words' joint is: it slides in from the left on frames 20 to 40.
  const float half = std::tan(view_.fov_y * 3.14159265f / 360.0f) * -(view_.view.m[2][3] + model_.joints()[kWords].world.m[2][3]);
  const float slide = (model_.joints()[kWords].world.m[0][3] - kRest) * 320.0f / (half * view_.aspect);
  c.image(word_, sx(kWordX + slide), sy(kWordY), sx(kWordX + slide + kWordW), sy(kWordY + kWordH), 0, 0, word_w_, 1, Color(255, 162, 0), Blend::Mask);
  c.clear_clip();
  // The clip notice's frame.
  auto edge = [&](float x0, float y0, float x1, float y1, float t, Color col) {
    c.rect(X(x0), Y(y0), X(x1), Y(y0 + t), col); c.rect(X(x0), Y(y1 - t), X(x1), Y(y1), col);
    c.rect(X(x0), Y(y0 + t), X(x0 + t), Y(y1 - t), col); c.rect(X(x1 - t), Y(y0 + t), X(x1), Y(y1 - t), col);
  };
  edge(kX0, kY0, kX1, kY1, 1.4f, Color(158, 158, 163));
  edge(kX0 + 1.4f, kY0 + 1.4f, kX1 - 1.4f, kY1 - 1.4f, 1.0f, Color(70, 70, 78));
}

}  // namespace launcher
