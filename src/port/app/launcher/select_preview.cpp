// The character select in small (select_preview.h).
// SPDX-License-Identifier: GPL-2.0-or-later
#include "select_preview.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace launcher {
namespace {
constexpr float kPi = 3.14159265f;
// Each port's two fighters, one icon apart, by their external ids; where their icon is (column, row); and the
// height each is seen at and the poses it stays in its place in, a bit each (mu_css64.c's tables).
struct Cast { int character, column, row; float height; int poses; };
constexpr Cast kCast[4][2] = {
    {{2, 1, 1, 25.65f, 0x1e},
     {20, 0, 1, 28.25f, 0x1a}},
    {{8, 1, 0, 21.67f, 0x06},
     {7, 2, 0, 20.88f, 0x14}},
    {{16, 5, 1, 32.08f, 0x1e},
     {4, 4, 1, 18.07f, 0x10}},
    {{9, 6, 2, 26.39f, 0x1e},
     {23, 7, 2, 27.93f, 0x1e}},
};
constexpr float kColumn[9] = {65, 128, 192, 257, 320, 385, 449, 513, 576}, kRow[3] = {102, 161, 221};
constexpr int kPortColor[4] = {2, 0, 8, 1};                // the doors' colours, by the select's own frames
constexpr float kTop = 0.05f, kPlate = 0.73f, kFloor = 0.668f;   // of the portrait: the frame's edge, the name's plate, the feet
float mix(float a, float b, float u) { return a + (b - a) * u; }
float eased(float u) { u = std::clamp(u, 0.0f, 1.0f); return u * u * (3 - 2 * u); }
void at(float x, float y, float z, TourKit::Play& p) { p.at((x - 320) / 9.117f, (240 - y) / 8.327f, z); }
}  // namespace

void SelectPreview::load(Canvas& c) {
  mark_ = c.memory_mark();
  tried_ = true;
  there_ = kit_.load_select(c, files_.disc_file);
  std::vector<uint8_t> px(64 * 32);                        // I8: Smash 64's light at their feet
  for (int y = 0; y < 32; ++y)
    for (int x = 0; x < 64; ++x) {
      const float r = std::hypot((x + 0.5f) / 32 - 1, (y + 0.5f) / 16 - 1);
      px[(size_t)((y / 4) * 256 + (x / 8) * 32 + (y % 4) * 8 + x % 8)] = (uint8_t)(255 * eased((1 - r) / 0.75f));
    }
  light_ = c.upload(px.data(), px.size(), 64, 32, 1);
  for (int i = 0; i < 4; ++i) {
    port_[i] = Port();
    port_[i].wait = 90 + 40 * i;
    port_[i].moves = 2 + i;
    port_[i].x = kColumn[kCast[i][0].column] + 14;
    port_[i].y = kRow[kCast[i][0].row] + 14;
  }
}

void SelectPreview::close(Canvas& c) {
  if (!tried_) return;
  for (auto& p : actor_) for (Actor& a : p) a = Actor();
  kit_ = TourKit();
  light_ = Texture();
  c.memory_release(mark_);
  tried_ = there_ = false;
  last_ = -1;
}

// One frame of the four ports (the mockup's players, tools/melee_mockup/examples/css-64).
void SelectPreview::step(int pose) {
  ++tick_;
  auto roll = [&](int n) { dice_ = dice_ * 1103515245u + 12345u; return (int)((dice_ >> 8) % (uint32_t)n); };
  for (int i = 0; i < 4; ++i) {
    Port& p = port_[i];
    if (--p.wait <= 0) {
      if (!p.held) {                                       // the coin is taken again
        p.held = true;
        p.wait = 50 + roll(40);
        p.moves = 2 + roll(4);
        if (p.win) p.blend = 0;
        p.win = p.front = false;
      } else if (p.moves-- <= 0) {                         // chosen
        p.held = false;
        p.front = true;
        p.wait = 200 + roll(160);
      } else {
        p.at ^= 1;
        p.wait = 60 + roll(60);
      }
    }
    const Cast& who = kCast[i][p.at];
    p.x += (kColumn[who.column] + 14 - p.x) * 0.3f;
    p.y += (kRow[who.row] + 14 - p.y) * 0.3f;
    p.idle += 1;
    if (p.blend < 1) p.blend = std::min(1.0f, p.blend + 1.0f / 8);
    if (p.win) p.frame += 1;
    else if (p.front) {
      if (p.angle >= 0.1f) p.angle += 20;
      if (p.angle < 0.1f || p.angle > 360) {
        p.angle = p.frame = p.blend = 0;
        p.win = true;
        p.pose = pose;
        if (pose < 1 || pose > 4 || !(who.poses >> pose & 1)) {   // (pose_pick there)
          int list[3], n = 0;
          for (int k = 1; k <= 3; ++k) if (who.poses >> k & 1) list[n++] = k;
          p.pose = n ? list[roll(n)] : 4;
        }
      }
    } else p.angle = std::fmod(p.angle + 2.0f, 360.0f);
  }
}

void SelectPreview::fighter(Canvas& c, int i, const float w[4]) {
  const Port& p = port_[i];
  Actor& a = actor_[i][p.at];
  const Cast& who = kCast[i][p.at];
  if (!a.model || !a.model->loaded()) return;
  FighterModel& m = *a.model;
  float p0[2], p1[2];
  kit_.select_point(3, 0x33 + i, 0, -3.1f, p0);
  kit_.select_point(3, 0x33 + i, 14.2f, -22.1f, p1);
  const float kx = (w[2] - w[0]) / 640, ky = (w[3] - w[1]) / 480;
  const float x0 = w[0] + p0[0] * kx, x1 = w[0] + p1[0] * kx, y0 = w[1] + p0[1] * ky, y1 = w[1] + p1[1] * ky;
  const float height = who.height * 1.06f, y = (kFloor - 0.5f) * height;
  const auto stand = [&](bool win) { if (!win || !m.pose_win(p.pose, p.frame)) m.pose_action(14, std::fmod(p.idle, std::max(1.0f, m.action_frames(14)))); };
  if (p.blend < 1 && p.pose) {
    stand(!p.win);
    const std::vector<HsdModel::Srt> from = m.model().pose();
    stand(p.win);
    m.blend_from(from, eased(p.blend), 2);
  } else stand(p.win);
  m.place_turned(0, 0, p.angle * kPi / 180);
  c.set_clip(x0, mix(y0, y1, kTop), x1, mix(y0, y1, kPlate));
  if (!p.win && !p.front && tick_ % 2 == 0) {              // there on one frame, gone on the next
    const float fx = (x0 + x1) * 0.5f, fy = mix(y0, y1, 0.5f + y / height), rx = (x1 - x0) * 0.38f, ry = (y1 - y0) * 0.075f;
    c.image(light_, fx - rx, fy - ry, fx + rx, fy + ry, 0, 0, 1, 1, Color(255, 255, 255), Blend::Modulate);
  }
  c.clear_depth();
  View3D v;
  v.x = x0; v.y = y0; v.w = x1 - x0; v.h = y1 - y0;
  v.aspect = v.w / v.h;
  v.fov_y = 20;
  const float eye[3] = {0, y, height * 0.5f / 0.17632698f}, look[3] = {0, y, 0};
  v.view = View3D::look_at(eye, look);
  v.near_z = 1;
  v.far_z = 1000;
  // Fox's blaster, the one thing any of these eight holds (ftCo_800BECB0): in his first victory from frame 4 to 90, as
  // that pose's script shows it, and in all of his second.
  const bool held = who.character == 2 && p.win && (p.pose == 2 || (p.pose == 1 && p.frame >= 4 && p.frame < 90));
  m.draw(c, v, held ? 0 : -1);
}

void SelectPreview::draw(Canvas& c, float x0, float y0, float x1, float y1, int style, int pose, double time) {
  if (!tried_) load(c);
  if (!there_) return;
  if (last_ < 0) last_ = time;
  int steps = (int)((time - last_) * 60 + 0.5);
  if (steps > 0) { last_ = time; for (steps = std::min(steps, 6); steps > 0; --steps) step(pose); }
  if (style) {                                             // one model a frame: the first of each port, then the others
    for (int k = 0; k < 8; ++k) {
      Actor& a = actor_[k % 4][k / 4];
      if (a.tried) continue;
      a.tried = true;
      a.model = std::make_unique<FighterModel>();
      a.model->load(c, files_, kCast[k % 4][k / 4].character, 0);
      break;
    }
  }
  // The page may be growing into place: 3D goes through its transform by hand.
  const Xform2D page = c.transform();
  float w[4];
  page.apply(x0, y0, w[0], w[1]);
  page.apply(x1, y1, w[2], w[3]);
  c.set_transform(Xform2D());
  c.set_clip(w[0], w[1], w[2], w[3]);
  c.clear_depth();
  kit_.select_window(w[0], w[1], w[2] - w[0], w[3] - w[1]);
  kit_.draw(c, 6, 0, TourKit::Play().frame((float)(tick_ % 201)));
  TourKit::Play o;
  o.joint_f.push_back({2, 20.0f});
  o.hide = {0x38, 0x39, 0x3a, 0x3b, 0x56};
  for (int i = 0; i < 4; ++i) {
    const int door[4] = {0x85, 0x8d, 0x95, 0x9d}, who = kCast[i][port_[i].at].character, pic = who > 19 ? who - 1 : who;   // (no picture of Sheik)
    o.joint_f.push_back({door[i], 30.0f});
    o.joint_f.push_back({0xa6 + 2 * i, 1.0f});
    o.joint_f.push_back({0x29 + i, (float)kPortColor[i]});
    o.joint_f.push_back({0x2e + i, (float)pic});
    o.mesh_f.push_back({(float)(0x2e + i), 0, (float)kPortColor[i]});
    o.mesh_f.push_back({(float)(0x2e + i), 1, (float)kPortColor[i]});
    o.joint_f.push_back({0x33 + i, (float)pic});
    for (int j : {0x3d + 6 * i, 0x71 + 5 * i, 0x72 + 5 * i}) o.hide.push_back(j);
    if (style) o.hide.push_back(0x33 + i);
  }
  kit_.draw(c, 6, 3, o);
  if (style) for (int i = 0; i < 4; ++i) fighter(c, i, w);
  c.set_clip(w[0], w[1], w[2], w[3]);
  c.clear_depth();
  for (int i = 3; i >= 0; --i) {
    const Port& p = port_[i];
    TourKit::Play coin, hand;
    coin.frame((float)(i * 4));
    coin.mesh_f = {{3, 0, (float)(i * 40)}, {3, 1, (float)(i * 40)}};
    at(p.x - 14, p.y - 14, p.held ? 1.5f : 1.0f, coin);
    kit_.draw(c, 6, 2, coin);
    hand.frame(p.held ? 1.0f : 2.0f);
    hand.joint_f = {{3, (float)(i * 5)}};
    at(p.x - 35, p.y - 5, 2 + (float)i * 0.01f, hand);
    kit_.draw(c, 6, 1, hand);
  }
  c.clear_clip();
  c.set_transform(page);
}

}  // namespace launcher
