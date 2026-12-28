// A skin's portrait drawn by the launcher's fighter model (portrait_studio.h).
// SPDX-License-Identifier: GPL-2.0-or-later
#include "portrait_studio.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <memory>

#include "canvas.h"
#include "soft_gx.h"

namespace launcher {
namespace {

constexpr int kWidth = 136, kHeight = 188;
constexpr size_t kMemory = 48u << 20;       // the canvas's own: two fighters' files and pictures fit several times
constexpr float kDim = 1.0f / 6.0f;         // the light's pass is drawn this much darker, so no light is cut off at white
constexpr int kShadowX = 11, kShadowY = 10; // the vanilla portraits' shadow: black, this far left and down
constexpr float kShadow = 0.4f;

float linear(float c) { return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f); }
float shown(float c) { c = std::clamp(c, 0.0f, 1.0f); return c <= 0.0031308f ? c * 12.92f : 1.055f * std::pow(c, 1 / 2.4f) - 0.055f; }

// A scene's view of an armature's space as the fighter model takes it: without the scene's size in it (a view that
// scales would scale the model's normals), and the size apart. `size`: the armature's space against the model's own.
struct Seen { Mtx34 view; float scale = 1; bool mirrored = false; };
Seen seen_of(const float m[12], float size) {
  Seen s;
  const float det = m[0] * (m[5] * m[10] - m[6] * m[9]) - m[1] * (m[4] * m[10] - m[6] * m[8]) + m[2] * (m[4] * m[9] - m[5] * m[8]);
  const float k = std::cbrt(std::fabs(det));
  s.mirrored = det < 0;
  s.scale = (k > 1e-9f ? k : 1) * size;
  for (int r = 0; r < 3; ++r) {
    for (int c = 0; c < 3; ++c) s.view.m[r][c] = m[r * 4 + c] / (k > 1e-9f ? k : 1);
    s.view.m[r][3] = m[r * 4 + 3] / s.scale;
  }
  return s;
}

// A model's joints put where the pose has them; one the pose doesn't know keeps its place on its parent. The armature's
// space is the model's own unless its joints reach another distance at rest (Pikachu's scene: a fifth): returned, and
// the joints' places are taken out of it.
float put(HsdModel& m, const cosmetics::PortraitPose& pose) {
  m.reset_pose();                             // (the model as its file has it: no size of the fighter's in it)
  m.compute();
  std::vector<HsdModel::Joint>& joints = m.joints();
  std::vector<Mtx34> rest(joints.size());
  float mine = 0;
  for (size_t i = 0; i < joints.size(); ++i) {
    rest[i] = joints[i].world;
    const float x = rest[i].m[0][3] - rest[0].m[0][3], y = rest[i].m[1][3] - rest[0].m[1][3], z = rest[i].m[2][3] - rest[0].m[2][3];
    if ((int)i < pose.joints) mine = std::max(mine, std::sqrt(x * x + y * y + z * z));
  }
  float size = mine > 1e-3f && pose.reach > 1e-3f ? pose.reach / mine : 1.0f;
  if (std::fabs(size - 1) < 0.03f) size = 1;
  for (size_t i = 0; i < joints.size(); ++i) {
    if ((int)i < pose.joints) {
      std::memcpy(&joints[i].world.m[0][0], pose.at + i * 12, 12 * sizeof(float));
      for (int r = 0; r < 3; ++r) joints[i].world.m[r][3] /= size;
    } else if (joints[i].parent >= 0) {
      joints[i].world = joints[(size_t)joints[i].parent].world * rest[(size_t)joints[i].parent].inverse() * rest[i];
    }
  }
  return size;
}

// The fighter's article with `count` joints (ftData's x48: a list of articles, each with its model), or 0.
uint32_t article_of(const Archive& data, int count) {
  uint32_t ft = 0, list = 0;
  if (!data.root_at(0, &ft) || !data.pointer(ft + 0x48, &list)) return 0;
  int gap = 0;
  for (uint32_t i = 0; i < 24 && gap < 4; ++i) {
    uint32_t art = 0, desc = 0, joint = 0;
    if (!data.pointer(list + 4 * i, &art)) { ++gap; continue; }
    gap = 0;
    if (!data.pointer(art + 0x10, &desc) || !data.pointer(desc, &joint)) continue;
    int n = 0;
    std::vector<uint32_t> todo{joint};
    while (!todo.empty() && n <= 600) {
      uint32_t at = todo.back(), child = 0, next = 0;
      todo.pop_back();
      ++n;
      if (data.pointer(at + 12, &next)) todo.push_back(next);
      if (data.pointer(at + 8, &child)) todo.push_back(child);
    }
    if (n == count) return joint;
  }
  return 0;
}

struct Stand {                               // one fighter of the picture, and what it holds
  std::unique_ptr<FighterModel> fighter;
  Seen seen;
  std::vector<std::unique_ptr<HsdModel>> held;
  std::vector<Seen> held_seen;
};

}  // namespace

int studio_faces(const FighterFiles& files, int subject, int costume) {
  Canvas canvas(kMemory);
  FighterModel f;
  return f.load(canvas, files, subject, costume) ? (int)f.texture_anim_count() : 0;
}

cosmetics::Bitmap studio_portrait(const FighterFiles& files, int subject, int costume, const cosmetics::PortraitLook* given) {
  cosmetics::PortraitScene scene;
  if (!cosmetics::portrait_scene(subject, scene)) return {};
  const cosmetics::PortraitLook look = given ? *given : cosmetics::portrait_look(subject);
  // (Drawn twice as large and averaged; the canvas's picture is 640x480, which a portrait twice its size just fits.)
  const int size = std::clamp(look.size, 1, 2), fine = size > 1 ? 1 : 2;
  const int W = kWidth * size * fine, H = kHeight * size * fine;
  Canvas canvas(kMemory);
  // ---- the fighters, posed
  std::vector<Stand> stands;
  for (int who : {subject, subject == 14 ? 26 : -1}) {
    cosmetics::PortraitScene its = scene;
    if (who < 0 || (who != subject && !cosmetics::portrait_scene(who, its))) continue;
    Stand s;
    s.fighter = std::make_unique<FighterModel>();
    if (!s.fighter->load(canvas, files, who, costume)) { if (who == subject) return {}; continue; }
    FighterModel& f = *s.fighter;
    std::vector<int8_t> parts;
    for (int v : cosmetics::portrait_parts(who, costume)) parts.push_back((int8_t)v);
    f.set_parts(parts);
    const cosmetics::PortraitLook mine = who == subject ? look : cosmetics::portrait_look(who);
    std::vector<float> frames(f.texture_anim_count(), 0.0f);
    for (const auto& face : mine.faces) if (face.first >= 0 && (size_t)face.first < frames.size()) frames[(size_t)face.first] = (float)face.second;
    f.set_texture_frames(frames);
    for (int draw : mine.leave_out) f.model().set_mesh_visible(draw, false);
    s.seen = seen_of(its.fighter.view, put(f.model(), its.fighter));
    f.model().set_mirrored(s.seen.mirrored);
    if (f.worn().loaded()) f.worn().set_mirrored(s.seen.mirrored);
    for (const cosmetics::PortraitPose& held : its.held) {
      const uint32_t joint = article_of(f.data(), held.joints);
      auto m = std::make_unique<HsdModel>();
      if (!joint || !m->load_at(canvas, f.data(), joint)) continue;
      s.held_seen.push_back(seen_of(held.view, put(*m, held)));
      m->set_mirrored(s.held_seen.back().mirrored);
      s.held.push_back(std::move(m));
    }
    stands.push_back(std::move(s));
  }
  if (stands.empty()) return {};
  // ---- the camera: the scene's lens over the picture's height, its picture shifted by a share of that height
  View3D view;
  view.x = 0; view.y = 0; view.w = (float)W; view.h = (float)H;
  view.windowed = true;
  const float half = 0.5f * (float)W / (float)H;
  view.left = (-half + scene.shift_x) / scene.focal; view.right = (half + scene.shift_x) / scene.focal;
  view.bottom = (-0.5f + scene.shift_y) / scene.focal; view.top = (0.5f + scene.shift_y) / scene.focal;
  // ---- the lamps as the model's lights, four a pass. A lamp of P watts lights a surface d meters off by
  // P / (4 pi^2 d^2), a sun of S watts a square meter by S / pi (as Blender counts them); a spot counts as a lamp if the
  // fighter stands in its cone. From the first fighter's place, in its own measure.
  const Seen& first = stands[0].seen;
  const Mtx34 back = first.view.inverse();
  float middle[3] = {0, 0, 0};
  {
    const std::vector<HsdModel::Joint>& joints = stands[0].fighter->model().joints();
    for (const HsdModel::Joint& j : joints) for (int k = 0; k < 3; ++k) middle[k] += j.world.m[k][3] / (float)joints.size();
  }
  std::vector<Light3D> lights;
  for (const cosmetics::PortraitLamp& lamp : scene.lamps) {
    float strongest = std::max({lamp.power[0], lamp.power[1], lamp.power[2]}) * lamp.lights * look.gain;
    if (strongest <= 0) continue;
    Light3D l;
    const float at[3] = {lamp.at[0] / first.scale, lamp.at[1] / first.scale, lamp.at[2] / first.scale};
    if (lamp.kind == 1) {                    // a sun: from far along the way to it
      float way[3];
      for (int r = 0; r < 3; ++r) way[r] = back.m[r][0] * lamp.at[0] + back.m[r][1] * lamp.at[1] + back.m[r][2] * lamp.at[2];
      l.type = 1;
      for (int k = 0; k < 3; ++k) { l.pos[k] = way[k] * 1000.0f; l.interest[k] = 0; }
      strongest *= 0.31830989f * kDim;
      for (int k = 0; k < 3; ++k) l.color[k] = (uint8_t)std::clamp(255.0f * strongest * lamp.power[k] / std::max({lamp.power[0], lamp.power[1], lamp.power[2]}) + 0.5f, 0.0f, 255.0f);
    } else {
      back.apply(at, l.pos);
      if (lamp.kind == 2) {                  // a spot: nothing outside its cone, fading in at its edge
        float to[3], seen_at[3];
        first.view.apply(middle, seen_at);
        for (int k = 0; k < 3; ++k) to[k] = seen_at[k] - at[k];
        const float n = std::sqrt(to[0] * to[0] + to[1] * to[1] + to[2] * to[2]);
        const float in = ((to[0] * lamp.cone[0] + to[1] * lamp.cone[1] + to[2] * lamp.cone[2]) / std::max(1e-6f, n) - lamp.cone[3]) / std::max(1e-4f, 1 - lamp.cone[3]);
        const float x = std::clamp(in / std::max(1e-3f, lamp.cone[4]), 0.0f, 1.0f);
        strongest *= in <= 0 ? 0 : x * x * (3 - 2 * x);
        if (strongest <= 0) continue;
      }
      l.type = 2;
      for (int k = 0; k < 3; ++k) l.color[k] = (uint8_t)std::clamp(255.0f * lamp.power[k] / std::max({lamp.power[0], lamp.power[1], lamp.power[2]}) + 0.5f, 0.0f, 255.0f);
      l.angle[0] = 1; l.angle[1] = 0; l.angle[2] = 0;
      l.distance[0] = 0; l.distance[1] = 0; l.distance[2] = 39.478418f * first.scale * first.scale / (strongest * kDim);
    }
    l.color[3] = 255;
    l.diffuse = true; l.specular = false;
    lights.push_back(l);
  }
  // ---- the passes
  SoftGx gx;
  gx.w = W; gx.h = H;
  gx.ram = canvas.own_memory();
  gx.smooth = true;
  auto pass = [&](int which, const std::vector<Light3D>* lit) {
    gx.clear(0, 0, 0);
    canvas.begin_frame();
    canvas.set_clip(0, 0, (float)W, (float)H);
    for (Stand& s : stands) {
      View3D v = view;
      v.lights = lit;
      v.view = s.seen.view;
      // (near and far in the model's own measure: the scenes stand their fighters some meters off)
      v.near_z = 0.5f / s.seen.scale; v.far_z = 200.0f / s.seen.scale;
      s.fighter->model().set_studio_pass(which);
      if (s.fighter->worn().loaded()) s.fighter->worn().set_studio_pass(which);
      s.fighter->draw(canvas, v);
      s.fighter->model().set_studio_pass(0);
      if (s.fighter->worn().loaded()) s.fighter->worn().set_studio_pass(0);
      for (size_t i = 0; i < s.held.size(); ++i) {
        v.view = s.held_seen[i].view;
        v.near_z = 0.5f / s.held_seen[i].scale; v.far_z = 200.0f / s.held_seen[i].scale;
        s.held[i]->set_studio_pass(which);
        s.held[i]->draw(canvas, v);
        s.held[i]->set_studio_pass(0);
      }
    }
    canvas.end_overlay();
    gx.run(canvas.take_commands());
  };
  pass(1, nullptr);
  const std::vector<float> colours = gx.fb, depth = gx.zb;
  std::vector<float> light((size_t)W * (size_t)H * 3, 0.0f);
  for (size_t from = 0; from < lights.size(); from += 4) {
    const std::vector<Light3D> four(lights.begin() + (long)from, lights.begin() + (long)std::min(lights.size(), from + 4));
    pass(2, &four);
    for (size_t i = 0; i < light.size(); ++i) light[i] += gx.fb[i] / kDim;
  }
  pass(3, nullptr);
  const std::vector<float>& takes = gx.fb;
  // ---- the picture: each pixel's colour out of sRGB, lit, exposed and put back, with the scene's contrast
  const float stops = std::pow(2.0f, look.exposure);
  std::vector<std::array<float, 4>> small((size_t)(kWidth * size) * (size_t)(kHeight * size), std::array<float, 4>{0, 0, 0, 0});
  for (int y = 0; y < H; ++y)
    for (int x = 0; x < W; ++x) {
      const size_t i = (size_t)y * (size_t)W + (size_t)x;
      if (depth[i] >= 1e29f) continue;
      std::array<float, 4>& to = small[(size_t)(y / fine) * (size_t)(kWidth * size) + (size_t)(x / fine)];
      const bool lit = takes[i * 3] > 0.5f;
      for (size_t k = 0; k < 3; ++k) {
        float c = shown(linear(std::clamp(colours[i * 3 + k], 0.0f, 1.0f)) * (lit ? look.around + light[i * 3 + k] : 1.0f) * stops);
        c += look.contrast * (c * c * (3 - 2 * c) - c);
        to[k] += std::clamp(c, 0.0f, 1.0f) / (float)(fine * fine);
      }
      to[3] += 1.0f / (float)(fine * fine);
    }
  cosmetics::Bitmap out;
  out.width = kWidth * size; out.height = kHeight * size;
  out.rgba.assign((size_t)out.width * (size_t)out.height * 4, 0);
  bool any = false;
  for (int y = 0; y < out.height; ++y)
    for (int x = 0; x < out.width; ++x) {
      const std::array<float, 4>& c = small[(size_t)y * (size_t)out.width + (size_t)x];
      const int sx = x + kShadowX * size, sy = y - kShadowY * size;
      const float behind = sy >= 0 && sx < out.width ? small[(size_t)sy * (size_t)out.width + (size_t)sx][3] : 0;
      const float a = c[3] + kShadow * behind * (1 - c[3]);
      if (a <= 0) continue;
      any = true;
      uint8_t* q = &out.rgba[((size_t)y * (size_t)out.width + (size_t)x) * 4];
      for (size_t k = 0; k < 3; ++k) q[k] = (uint8_t)std::clamp(c[k] / a * 255 + 0.5f, 0.0f, 255.0f);
      q[3] = (uint8_t)std::clamp(a * 255 + 0.5f, 0.0f, 255.0f);
    }
  return any ? out : cosmetics::Bitmap{};
}

}  // namespace launcher
