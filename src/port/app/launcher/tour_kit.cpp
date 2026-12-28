// The Tournament mode drawing kit (tour_kit.h).
// SPDX-License-Identifier: GPL-2.0-or-later
#include "tour_kit.h"

#include "gx_texture.h"
#include "hsd_anim.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace launcher {

namespace {
constexpr float kPi = 3.14159265f;
float f32_at(const Archive& a, uint32_t at) {
  uint32_t w = 0;
  a.u32(at, &w);
  float f;
  std::memcpy(&f, &w, 4);
  return std::isfinite(f) ? f : 0.0f;
}
uint8_t byte(float v) { return (uint8_t)std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f); }

// ---- made pictures: a function of the texel's middle, stored in a GX format's own tiles.
using Shade = std::function<float(float, float)>;
Texture make_i(Canvas& c, int w, int h, bool four_bit, const Shade& f) {
  std::vector<uint8_t> t((size_t)w * h / (four_bit ? 2 : 1), 0);
  const int th = four_bit ? 8 : 4;   // tiles: I4 8x8, I8 8x4, 32 bytes each
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      const float v = std::clamp(f((float)x + 0.5f, (float)y + 0.5f), 0.0f, 1.0f);
      if (v <= 0) continue;
      const size_t tile = (size_t)(y / th) * (size_t)(w / 8) + (size_t)(x / 8), in = (size_t)(y % th) * 8 + (size_t)(x % 8);
      if (four_bit) t[tile * 32 + in / 2] |= (uint8_t)((int)std::lround(v * 15.0f) << ((in & 1) ? 0 : 4));
      else t[tile * 32 + in] = (uint8_t)std::lround(v * 255.0f);
    }
  return c.upload(t.data(), t.size(), w, h, four_bit ? I4 : I8);
}
// Grey and alpha (IA8: 4x4 tiles, alpha first).
Texture make_ia(Canvas& c, int w, int h, const std::function<void(float, float, float&, float&)>& f) {
  std::vector<uint8_t> t((size_t)w * h * 2, 0);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      float grey = 1, a = 0;
      f((float)x + 0.5f, (float)y + 0.5f, grey, a);
      const size_t at = ((size_t)(y / 4) * (size_t)(w / 4) + (size_t)(x / 4)) * 32 + ((size_t)(y % 4) * 4 + (size_t)(x % 4)) * 2;
      t[at] = byte(a);
      t[at + 1] = byte(grey);
    }
  return c.upload(t.data(), t.size(), w, h, IA8);
}
float seg_distance(float x, float y, float ax, float ay, float bx, float by) {
  const float dx = bx - ax, dy = by - ay, l = dx * dx + dy * dy;
  const float t = l > 0 ? std::clamp(((x - ax) * dx + (y - ay) * dy) / l, 0.0f, 1.0f) : 0.0f;
  return std::hypot(x - ax - dx * t, y - ay - dy * t);
}
// Signed distance to a closed polygon, negative inside.
float poly_distance(const std::vector<std::pair<float, float>>& p, float x, float y) {
  float d = 1e9f;
  bool in = false;
  for (size_t i = 0, j = p.size() - 1; i < p.size(); j = i++) {
    d = std::min(d, seg_distance(x, y, p[j].first, p[j].second, p[i].first, p[i].second));
    if ((p[i].second > y) != (p[j].second > y) &&
        x < (p[j].first - p[i].first) * (y - p[i].second) / (p[j].second - p[i].second) + p[i].first)
      in = !in;
  }
  return in ? -d : d;
}
float cover(float distance, float half) { return std::clamp(half - distance + 0.5f, 0.0f, 1.0f); }

// The world's coasts, longitude and latitude in turn (the globe's map).
const std::vector<std::vector<int>>& lands() {
  static const std::vector<std::vector<int>> k = {
      {-168, 66, -150, 71, -128, 70, -110, 73, -94, 72, -82, 73, -78, 62, -64, 60, -56, 52, -66, 45, -75, 38, -81, 31, -81, 25, -85, 30,
       -97, 27, -97, 21, -88, 21, -83, 9, -92, 14, -105, 20, -114, 31, -124, 40, -125, 49, -135, 58, -152, 59, -166, 60},
      {-80, 9, -62, 10, -50, 0, -35, -6, -39, -18, -48, -27, -57, -38, -66, -46, -70, -54, -75, -48, -71, -30, -71, -18, -81, -5},
      {-52, 60, -42, 60, -22, 70, -20, 80, -40, 83, -62, 80, -54, 70},
      {-17, 15, -16, 24, -9, 32, 10, 37, 20, 32, 33, 31, 43, 12, 51, 12, 40, -4, 40, -16, 32, -28, 19, -35, 12, -18, 9, 2, -8, 5},
      {-9, 37, -9, 43, -1, 44, 0, 49, 8, 54, 8, 58, 20, 55, 30, 60, 22, 60, 17, 57, 11, 58, 6, 62, 20, 70, 40, 67, 60, 69, 75, 72, 100, 77,
       130, 72, 160, 70, 179, 67, 163, 60, 158, 52, 142, 58, 135, 45, 128, 38, 122, 38, 121, 30, 109, 20, 107, 10, 100, 8, 98, 16, 91, 22,
       80, 8, 72, 20, 60, 25, 51, 25, 58, 20, 45, 13, 35, 28, 36, 36, 27, 37, 24, 40, 14, 45, 18, 40, 12, 42, 5, 43, 0, 39},
      {114, -22, 122, -18, 130, -12, 137, -12, 140, -17, 143, -11, 153, -26, 147, -38, 138, -34, 130, -32, 116, -34},
      {130, 32, 136, 35, 141, 38, 141, 43, 145, 43, 141, 35},
      {-5, 50, 0, 51, 1, 53, -3, 58, -6, 57},
      {95, 5, 104, -5, 115, -8, 108, -6, 100, 1},
      {109, 1, 117, 6, 117, -3, 111, -3},
      {132, -1, 146, -6, 150, -10, 140, -8},
      {44, -16, 50, -16, 47, -25, 44, -24},
      {168, -46, 175, -41, 178, -38, 174, -36, 172, -42}};
  return k;
}
}  // namespace

Color Col::c() const { return Color(byte(r), byte(g), byte(b), byte(a)); }
float smooth(float a, float b, float x) {
  const float u = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
  return u * u * (3.0f - 2.0f * u);
}

TourKit::Play::Play() {
  for (float& v : t) v = kKeep;
  for (float& v : s) v = kKeep;
}

// ---------------------------------------------------------------- loading
// A MatAnimJoint's or AnimJoint's tree beside the joints' (child, next): the node of each joint.
void TourKit::link(const Archive& a, Part& p) {
  const std::vector<HsdModel::Joint>& joints = p.model.joints();
  for (const HsdModel::Joint& j : joints) p.hidden.push_back(j.hidden ? 1 : 0);
  auto along = [&](uint32_t top, std::vector<uint32_t>& out) {
    out.assign(joints.size(), 0);
    if (!top) return;
    auto first_child = [&](int j) { return j + 1 < (int)joints.size() && joints[(size_t)j + 1].parent == j ? j + 1 : -1; };
    auto next = [&](int j) {
      for (int q = j + 1; q < (int)joints.size(); ++q) {
        if (joints[(size_t)q].parent == joints[(size_t)j].parent) return q;
        if (joints[(size_t)q].parent < joints[(size_t)j].parent) break;
      }
      return -1;
    };
    std::function<void(uint32_t, int)> walk = [&](uint32_t at, int j) {
      for (int guard = 0; guard < 256 && j >= 0; ++guard) {
        out[(size_t)j] = at;
        uint32_t child = 0;
        if (a.pointer(at, &child)) walk(child, first_child(j));
        if (!a.pointer(at + 4, &at)) break;
        j = next(j);
      }
    };
    walk(top, 0);
  };
  along(p.anim, p.anim_of);
  along(p.mat, p.mat_of);
  for (Anims& o : p.others) { along(o.anim, o.anim_of); along(o.mat, o.mat_of); }
  p.model.set_overlay(true);
  p.model.set_tree_order(true);
}

void TourKit::load_rumble(Canvas& c, Archive&& menu) {
  File& f = files_[5];
  f = File();
  controller_word_ = Texture();
  uint32_t joint = 0, last = 0;
  if (!ready_ || !menu.root("MenMainCtlVi_Top_joint", &joint)) return;
  f.a = std::move(menu);
  const Archive& a = f.a;
  // The caption: the tenth picture of the menu's panel, by its size and format (NTSC 1.02), as menu_art.cpp's pieces.
  const std::vector<ImageRef> panel = joint_textures(a, "MenMainPanel_Top_joint");
  if (panel.size() > 9 && panel[9].width == 168 && panel[9].height == 16 && panel[9].format == 0) {
    const uint32_t bytes = gx::texture_level_bytes(168, 16, 0);
    if (const uint8_t* texels = a.bytes(panel[9].offset, bytes)) controller_word_ = c.upload(texels, bytes, 168, 16, 0);
  }
  Part p;
  a.root("MenMainCtlVi_Top_animjoint", &p.anim);
  a.root("MenMainCtlVi_Top_matanim_joint", &p.mat);
  // The menu's archive is 2 MB, the controller's part of it 18 KB in one place: only that goes to the console's memory,
  // with 16 KB to spare on each side of its roots.
  last = std::max({joint, p.anim, p.mat});
  uint32_t first = std::min({joint, p.anim ? p.anim : joint, p.mat ? p.mat : joint});
  first = (first > 0x4000 ? first - 0x4000 : 0) & ~31u;
  last = std::min(a.size(), last + 0x4000);
  const uint8_t* bytes = a.bytes(first, last - first);
  const uint32_t at = bytes ? c.upload_raw(bytes, last - first) : 0;
  if (!at || !p.model.load_at(c, a, joint, at - first) || p.model.joints().size() < 4) return;
  link(a, p);
  f.parts.push_back(std::move(p));
}

// HSD_CObjDesc (0: none): eye and interest (WObjDescs: position at +4), near, far, fov, aspect.
void TourKit::read_camera(const Archive& a, uint32_t cam, View3D& v) {
  float eye[3] = {0, 0, 106}, at[3] = {};
  uint32_t q = 0;
  v.fov_y = 25; v.near_z = 0.5f; v.far_z = 5000;
  if (cam) {
    if (a.pointer(cam + 0x18, &q)) for (uint32_t k = 0; k < 3; ++k) eye[k] = f32_at(a, q + 4 + 4 * k);
    if (a.pointer(cam + 0x1C, &q)) for (uint32_t k = 0; k < 3; ++k) at[k] = f32_at(a, q + 4 + 4 * k);
    const float near_z = f32_at(a, cam + 0x28), far_z = f32_at(a, cam + 0x2C), fov = f32_at(a, cam + 0x30), aspect = f32_at(a, cam + 0x34);
    if (fov > 1 && fov < 170) v.fov_y = fov;
    if (aspect > 0.1f && aspect < 10) v.aspect = aspect;
    if (near_z > 0 && far_z > near_z) { v.near_z = near_z; v.far_z = far_z; }
  }
  v.view = View3D::look_at(eye, at);
}

bool TourKit::load_select(Canvas& c, const std::function<bool(const char*, std::vector<uint8_t>&)>& disc_file) {
  File& f = files_[6];
  f = File();
  select_lights_.clear();
  std::vector<uint8_t> bytes;
  uint32_t table = 0, q = 0, shared = 0;
  if (!disc_file || !(disc_file("MnSlChr.usd", bytes) || disc_file("MnSlChr.dat", bytes)) || !f.a.load(std::move(bytes))) return false;
  const Archive& a = f.a;
  if (!a.root("MnSelectChrDataTable", &table)) return false;
  read_camera(a, a.pointer(table, &q) ? q : 0, select_view_);
  for (uint32_t k = 1; k <= 2; ++k) {   // the ambient and the lamp, each an HSD_LightDesc: as a list of two
    if (a.pointer(table + 4 * k, &q)) load_light_desc(a, q, select_lights_);
  }
  if (!select_lights_.empty()) select_view_.lights = &select_lights_;
  for (uint32_t k = 0; k < 5; ++k) {   // StaticModelDescs: joint, joint animation, material animation, shapes
    static const uint32_t at[5] = {0x10, 0x20, 0x30, 0x40, 0x50};
    f.parts.emplace_back();
    Part& p = f.parts.back();
    uint32_t joint = 0;
    if (!a.pointer(table + at[k], &joint) || !p.model.load_at(c, a, joint, shared)) { f.parts.clear(); return false; }
    shared = p.model.base();
    a.pointer(table + at[k] + 4, &p.anim);
    a.pointer(table + at[k] + 8, &p.mat);
    link(a, p);
  }
  return true;
}

void TourKit::select_point(int model, int joint, float x, float y, float out[2]) const {
  out[0] = out[1] = 0;
  const Part* p = part(6, model);
  if (!p || joint < 0 || joint >= (int)p->model.joints().size()) return;
  const Mtx34& w = p->model.joints()[(size_t)joint].world;
  const Mtx34& v = select_view_.view;
  float at[3], e[3];
  for (int r = 0; r < 3; ++r) at[r] = w.m[r][0] * x + w.m[r][1] * y + w.m[r][3];
  for (int r = 0; r < 3; ++r) e[r] = v.m[r][0] * at[0] + v.m[r][1] * at[1] + v.m[r][2] * at[2] + v.m[r][3];
  const float t = std::tan(select_view_.fov_y * 0.5f * kPi / 180.0f) * std::max(0.001f, -e[2]);
  out[0] = 320.0f + 320.0f * e[0] / (t * select_view_.aspect);
  out[1] = 240.0f - 240.0f * e[1] / t;
}

bool TourKit::load_file(Canvas& c, int n, const std::function<bool(const char*, std::vector<uint8_t>&)>& disc_file) {
  File& f = files_[n];
  std::vector<uint8_t> bytes;
  const std::string name = "GmTou" + std::to_string(n) + "p";
  if (!disc_file((name + ".usd").c_str(), bytes) && !disc_file((name + ".dat").c_str(), bytes)) return false;
  if (!f.a.load(std::move(bytes))) return false;
  const Archive& a = f.a;
  uint32_t scene = 0, models = 0, model = 0;
  if (!a.root("ScGamTour_scene_data", &scene) || !a.pointer(scene, &models)) return false;
  uint32_t shared = 0;
  for (uint32_t k = 0; k < 32 && a.pointer(models + 4 * k, &model); ++k) {
    f.parts.emplace_back();
    Part& p = f.parts.back();
    uint32_t joint = 0, slot = 0;
    if (!a.pointer(model, &joint) || !p.model.load_at(c, a, joint, shared)) return false;
    shared = p.model.base();
    // DynamicModelDesc: joint, then slots (arrays of pointers) of joint, material and shape animations.
    if (a.pointer(model + 4, &slot)) a.pointer(slot, &p.anim);
    if (a.pointer(model + 8, &slot)) a.pointer(slot, &p.mat);
    if (a.pointer(model + 12, &slot)) a.pointer(slot, &p.shape);
    if (n == 3 && k == 0) {   // Victory, and the Champion's (its third)
      uint32_t joints = 0, mats = 0;
      a.pointer(model + 4, &joints);
      a.pointer(model + 8, &mats);
      for (uint32_t i = 1; i < 3; ++i) {
        Anims o;
        if (joints) a.pointer(joints + 4 * i, &o.anim);
        if (mats) a.pointer(mats + 4 * i, &o.mat);
        if (!o.anim && !o.mat) break;
        p.others.push_back(o);
      }
    }
    link(a, p);
  }
  if (n != 1) return true;
  uint32_t cams = 0, cam = 0, lights = 0, fogs = 0, fog = 0;
  read_camera(a, a.pointer(scene + 4, &cams) && a.pointer(cams, &cam) ? cam : 0, view_);
  if (a.pointer(scene + 8, &lights)) load_light_lists(a, lights, lights_);
  if (a.pointer(scene + 12, &fogs) && a.pointer(fogs, &fog)) {
    uint32_t type = 0, col = 0;
    if (a.u32(fog, &type) && a.u32(fog + 0x10, &col)) {
      fog_.type = (int)type;
      fog_.start = f32_at(a, fog + 8);
      fog_.end = f32_at(a, fog + 12);
      fog_.color[0] = (uint8_t)(col >> 24); fog_.color[1] = (uint8_t)(col >> 16); fog_.color[2] = (uint8_t)(col >> 8);
      has_fog_ = true;
    }
  }
  return true;
}

bool TourKit::load(Canvas& c, const std::function<bool(const char*, std::vector<uint8_t>&)>& disc_file) {
  ready_ = false;
  if (!disc_file) return false;
  for (int n = 1; n <= 4; ++n) if (!load_file(c, n, disc_file)) return false;
  static const int need[5] = {0, 6, 11, 3, 13};
  for (int n = 1; n <= 4; ++n) if ((int)files_[n].parts.size() < need[n]) return false;
  if (!lights_.empty()) view_.lights = &lights_;
  if (Part* p = part(1, 0)) {
    row_line_ = p->model.mesh_positions(files_[1].a, p->model.mesh_of(1, 0));
    row_box_ = p->model.mesh_positions(files_[1].a, p->model.mesh_of(1, 1));
  }
  if (Part* p = part(4, 10))
    for (int i = 1; i <= 13; ++i) {
      std::array<float, 4> b{1e9f, 1e9f, -1e9f, -1e9f};
      for (const auto& v : p->model.mesh_positions(files_[4].a, p->model.mesh_of(i, 0))) {
        b[0] = std::min(b[0], v[0]); b[1] = std::min(b[1], v[1]); b[2] = std::max(b[2], v[0]); b[3] = std::max(b[3], v[1]);
      }
      emblem_box_[(size_t)i] = b;
    }
  if (row_line_.empty() || row_box_.empty() || emblem_box_[1][0] > emblem_box_[1][2]) return false;
  make_pictures(c);
  load_clank(c, disc_file);
  load_letters();
  ready_ = true;
  return true;
}

void TourKit::make_pictures(Canvas& c) {
  made.disc = make_i(c, 64, 64, false, [](float x, float y) {
    const float d = std::hypot(x - 32, y - 32);
    if (d >= 31) return 0.0f;
    const float u = std::max(0.0f, (d - 8) / 23.0f);
    if (u < 0.82f) return 0.35f + 0.25f * u / 0.82f;
    if (u < 0.95f) return 0.6f + 0.4f * (u - 0.82f) / 0.13f;
    return 1 - (u - 0.95f) / 0.05f;
  });
  made.glow = make_i(c, 64, 64, false, [](float x, float y) {
    const float u = std::hypot(x - 32, y - 32) / 32;
    return u >= 1 ? 0.0f : u < 0.3f ? 1 - 0.45f * u / 0.3f : 0.55f * (1 - (u - 0.3f) / 0.7f);
  });
  made.ring = make_i(c, 128, 128, true, [](float x, float y) { return cover(std::fabs(std::hypot(x - 64, y - 64) - 58), 2.5f); });
  made.stroke = make_i(c, 8, 32, false, [](float, float y) {
    const float d = std::min(y, 32 - y) / 32;
    return d < 0.22f ? d / 0.22f : 1.0f;
  });
  made.arc = make_i(c, 64, 32, false, [](float x, float y) {
    const float v = std::fabs(y - 16) / 16, u = std::min(1.0f, std::min(x - 0.5f, 63.5f - x) / 16);
    return u * std::min(1.0f, std::exp(-v * v * 7) * 0.5f + std::exp(-v * v * 60));
  });
  {
    std::vector<std::pair<float, float>> star;
    for (int i = 0; i < 8; ++i) {   // eight points, long and short in turn
      const float a = kPi * 0.25f * (float)(i + 1), l = i % 2 ? 16.0f : 31.0f;
      star.push_back({32 + std::sin(a - 0.38f) * 8, 32 - std::cos(a - 0.38f) * 8});
      star.push_back({32 + std::sin(a) * l, 32 - std::cos(a) * l});
    }
    made.spark = make_i(c, 64, 64, false, [star](float x, float y) {
      return std::max(cover(poly_distance(star, x, y), 0.0f), cover(std::hypot(x - 32, y - 32), 9.0f));
    });
  }
  {
    const std::vector<std::pair<float, float>> p = {{10, 50}, {6, 20}, {20, 32}, {32, 10}, {44, 32}, {58, 20}, {54, 50}};
    made.crown = make_ia(c, 64, 64, [p](float x, float y, float& grey, float& a) {   // shaded, black outlined as the game's text
      const float d = poly_distance(p, x, y);
      float in = cover(d, 0.0f);
      a = cover(d, 4.5f);
      const float u = std::clamp((y - 10) / 44, 0.0f, 1.0f);
      grey = u < 0.45f ? 1 - 0.043f * u / 0.45f : 0.957f - 0.298f * (u - 0.45f) / 0.55f;
      if (y > 42 && y < 45 && x > 11 && x < 53) grey = 0.416f;
      for (const auto& b : {std::pair<float, float>{6, 20}, {32, 10}, {58, 20}}) {
        const float r = std::hypot(x - b.first, y - b.second), ball = cover(r, 4.0f), edge = cover(r, 5.25f);
        a = std::max(a, edge);
        in = in * (1 - edge) + ball;
        if (ball > 0) grey = grey * (1 - ball) + ball;
      }
      grey *= std::min(1.0f, in);
    });
  }
  {   // the globe's map, RGB565 (4x4 tiles): seas brighter to the poles, a grid, the coasts
    constexpr int w = 384, h = 192;
    std::vector<std::array<float, 3>> px((size_t)w * h);
    auto put = [](std::array<float, 3>& o, float r, float g, float b, float a) { o = {o[0] + (r - o[0]) * a, o[1] + (g - o[1]) * a, o[2] + (b - o[2]) * a}; };
    for (int y = 0; y < h; ++y)
      for (int x = 0; x < w; ++x) {
        const float v = ((float)y + 0.5f) / h;
        static const float stops[5][4] = {{0, 159, 208, 255}, {0.12f, 60, 120, 224}, {0.5f, 28, 79, 208}, {0.88f, 60, 120, 224}, {1, 200, 230, 255}};
        std::array<float, 3>& o = px[(size_t)y * w + x];
        for (int k = 0; k < 4; ++k)
          if (v >= stops[k][0] && v <= stops[k + 1][0]) {
            const float t = (v - stops[k][0]) / (stops[k + 1][0] - stops[k][0]);
            for (int q = 0; q < 3; ++q) o[(size_t)q] = (stops[k][q + 1] + (stops[k + 1][q + 1] - stops[k][q + 1]) * t) / 255.0f;
          }
        const float gx = std::fmod((float)x + 0.5f + 8, 16.0f) - 8, gy = std::fmod((float)y + 0.5f + 8, 16.0f) - 8;
        put(o, 0.745f, 0.863f, 1, 0.4f * std::max(cover(std::fabs(gx), 0.45f), cover(std::fabs(gy), 0.45f)));
      }
    for (const std::vector<int>& land : lands()) {
      std::vector<std::pair<float, float>> p;
      float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
      for (size_t i = 0; i + 1 < land.size(); i += 2) {
        const float x = (float)(land[i] + 180) * w / 360.0f, y = (float)(90 - land[i + 1]) * h / 180.0f;
        p.push_back({x, y});
        x0 = std::min(x0, x); y0 = std::min(y0, y); x1 = std::max(x1, x); y1 = std::max(y1, y);
      }
      for (int y = std::max(0, (int)y0 - 3); y <= std::min(h - 1, (int)y1 + 3); ++y)
        for (int x = std::max(0, (int)x0 - 3); x <= std::min(w - 1, (int)x1 + 3); ++x) {
          const float d = poly_distance(p, (float)x + 0.5f, (float)y + 0.5f);
          if (d > 2.6f) continue;
          std::array<float, 3>& o = px[(size_t)y * w + x];
          put(o, 0.039f, 0.141f, 0.408f, cover(d, 1.9f));
          const float t = std::clamp(((float)y - 30) / 135.0f, 0.0f, 1.0f);
          put(o, 0.933f - 0.372f * t, 0.973f - 0.22f * t, 1, cover(d, 0.0f));
          put(o, 1, 1, 1, cover(std::fabs(d), 0.35f));
        }
    }
    std::vector<uint8_t> t((size_t)w * h * 2);
    for (int y = 0; y < h; ++y)
      for (int x = 0; x < w; ++x) {
        std::array<float, 3> o = px[(size_t)y * w + x];
        if (y >= h - 9) o = {0.933f, 0.973f, 1};   // the southern ice
        const uint16_t v = (uint16_t)((byte(o[0]) >> 3) << 11 | (byte(o[1]) >> 2) << 5 | (byte(o[2]) >> 3));
        const size_t at = ((size_t)(y / 4) * (w / 4) + (size_t)(x / 4)) * 32 + ((size_t)(y % 4) * 4 + (size_t)(x % 4)) * 2;
        t[at] = (uint8_t)(v >> 8); t[at + 1] = (uint8_t)v;
      }
    made.earth = c.upload(t.data(), t.size(), w, h, RGB565);
  }
  {   // the connecting line from the TV (150, 204) to the globe (482, 204), in the Connecting window
    line.x0 = 150; line.w = 320; line.h = 152; line.y0 = 204 - line.h * 0.5f;
    line.path = {{168, 204}};
    static const float zz[11][2] = {{100, 85}, {135, 60}, {165, 110}, {200, 52}, {235, 116}, {270, 56}, {305, 112}, {340, 62}, {375, 108}, {410, 68}, {456, 85}};
    for (const auto& q : zz) line.path.push_back({216 + (q[0] - 100) * 200 / 356, 204 + (q[1] - 85) * 1.05f});
    line.path.push_back({460, 204});
    constexpr int w = 640, h = 304;   // two texels a pixel
    std::vector<float> dist((size_t)w * h), up((size_t)w * h);
    auto distance = [&](float x, float y) {
      float d = 1e9f;
      for (size_t i = 1; i < line.path.size(); ++i)
        d = std::min(d, seg_distance(x, y, line.path[i - 1].first, line.path[i - 1].second, line.path[i].first, line.path[i].second));
      return d;
    };
    for (int y = 0; y < h; ++y)
      for (int x = 0; x < w; ++x) dist[(size_t)y * w + x] = distance(line.x0 + ((float)x + 0.5f) * 0.5f, line.y0 + ((float)y + 0.5f) * 0.5f);
    auto stroke_of = [&](float width, float a, float width2 = 0, int raise = 0) {
      return make_i(c, w, h, true, [&, width, a, width2, raise](float x, float y) {
        const int row = std::min(h - 1, (int)y + raise);
        const float d = dist[(size_t)row * w + (size_t)x];
        auto k = [&](float half) { return std::clamp((half - d) * 2 + 0.5f, 0.0f, 1.0f); };
        const float v = k(width * 0.5f) * a;
        return width2 > 0 ? v + (1 - v) * k(width2 * 0.5f) * 0.8f : v;
      });
    };
    line.track[0] = stroke_of(11, 1); line.track[1] = stroke_of(7.5f, 1); line.track[2] = stroke_of(5, 1); line.track[3] = stroke_of(1.4f, 1, 0, 2);
    line.core[0] = stroke_of(7, 0.35f, 5.4f); line.core[1] = stroke_of(4, 1);
    line.hot = stroke_of(3, 0.45f, 1.7f);
    line.glow = make_i(c, 320, 152, false, [&](float x, float y) {   // many wide strokes over each other: a smooth falloff
      const float d = dist[(size_t)std::min(h - 1, (int)(y * 2)) * w + (size_t)std::min(w - 1, (int)(x * 2))];
      float left = 1;
      for (int i = 0; i < 22; ++i) {
        const float u = (float)i / 22;
        left *= 1 - (0.012f + 0.05f * u * u) * std::clamp((46 * std::pow(1 - u, 1.35f) + 3) * 0.5f - d + 0.5f, 0.0f, 1.0f);
      }
      return 1 - left;
    });
  }
}

void TourKit::load_clank(Canvas& c, const std::function<bool(const char*, std::vector<uint8_t>&)>& disc_file) {
  std::vector<uint8_t> bytes;
  Archive a;
  uint32_t table = 0, tex = 0, group = 0, format = 0, w = 0, h = 0;
  if (!disc_file("EfCoData.dat", bytes) || !a.load(std::move(bytes)) || !a.root("effCommonDataTable", &table) || !a.pointer(table + 4, &tex)) return;
  // The texture bank: a count, then each group's offset from the bank (particles.cpp load_banks).
  if (!a.u32(tex + 4 + 4 * 21, &group) || !group) return;
  group += tex;
  if (!a.u32(group + 4, &format) || !a.u32(group + 0x0C, &w) || !a.u32(group + 0x10, &h) || format != I4 || w != 32 || h != 32) return;
  for (uint32_t k = 0; k < 6; ++k) {
    uint32_t at = 0;
    if (!a.u32(group + 0x18 + 4 * k, &at)) return;
    const uint8_t* t = a.bytes(tex + at, 512);
    if (!t) return;
    // Generator 0x5D's colours: white over 25, 227, 136 by the picture, which is its alpha too. RGBA8's 4x4 tiles.
    std::vector<uint8_t> out(32 * 32 * 4);
    for (uint32_t y = 0; y < 32; ++y)
      for (uint32_t x = 0; x < 32; ++x) {
        const uint32_t in = ((y / 8) * 4 + x / 8) * 32 + (y % 8) * 4 + (x % 8) / 2;
        const uint32_t v = ((x & 1) ? t[in] & 15u : t[in] >> 4) * 17u;
        const uint32_t tile = ((y / 4) * 8 + x / 4) * 64, q = (y % 4) * 4 + x % 4;
        out[tile + 2 * q] = (uint8_t)v;
        out[tile + 2 * q + 1] = (uint8_t)(25 + 230 * v / 255);
        out[tile + 32 + 2 * q] = (uint8_t)(227 + 28 * v / 255);
        out[tile + 32 + 2 * q + 1] = (uint8_t)(136 + 119 * v / 255);
      }
    clank_[k] = c.upload(out.data(), out.size(), 32, 32, RGBA8);
  }
}

void TourKit::clank(Canvas& c, int k, float x, float y, float r, float angle, float alpha) const {
  if (k < 0 || k > 5 || !clank_[k]) return;
  // Mirrored both ways: the picture is one quarter, its last column and row the middle.
  const float cs = std::cos(angle) * r, sn = std::sin(angle) * r;
  const Color col = Col(1, 1, 1, alpha).c();
  for (int q = 0; q < 4; ++q) {
    const float sx = q & 1 ? 1.0f : -1.0f, sy = q & 2 ? 1.0f : -1.0f;
    auto at = [&](float u, float v) {   // u, v: 0 at the middle, 1 at the edge
      const float ax = u * sx, ay = v * sy;
      return Vertex2D{x + ax * cs - ay * sn, y + ax * sn + ay * cs, 1 - u, v, col};
    };
    const Vertex2D v[4] = {at(1, 1), at(0, 1), at(0, 0), at(1, 0)};
    c.quad(v, &clank_[k], Blend::Modulate);
  }
}

void TourKit::load_letters() {
  // GmTou4p model 5, joint 1: its texture animation's pictures are the sliding titles (I4 256x12). Each word is known by
  // how many letters it has; a letter is the columns between two empty ones.
  Part* p = part(4, 5);
  const Archive& a = files_[4].a;
  uint32_t ma = 0, ta = 0, images = 0;
  uint16_t count = 0;
  if (!p || p->mat_of.size() < 2 || !p->mat_of[1] || !a.pointer(p->mat_of[1] + 8, &ma) || !a.pointer(ma + 8, &ta) || !a.pointer(ta + 0x0C, &images) ||
      !a.u16(ta + 0x14, &count))
    return;
  for (uint32_t k = 0; k < count && k < 32; ++k) {
    uint32_t desc = 0, data = 0, format = 0;
    uint16_t w = 0, h = 0;
    if (!a.pointer(images + 4 * k, &desc) || !a.pointer(desc, &data) || !a.u16(desc + 4, &w) || !a.u16(desc + 6, &h) || !a.u32(desc + 8, &format)) continue;
    if (format != I4 || w > 512 || h > 32 || w % 8) continue;
    const uint32_t rows = (uint32_t)(h + 7) / 8 * 8;
    const uint8_t* t = a.bytes(data, w * rows / 2);
    if (!t) continue;
    std::vector<std::pair<int, int>> cells;
    int from = -1;
    for (uint32_t x = 0; x <= w; ++x) {
      bool ink = false;
      for (uint32_t y = 0; x < w && y < h; ++y) {
        const uint8_t b = t[((y / 8) * (w / 8u) + x / 8) * 32 + (y % 8) * 4 + (x % 8) / 2];
        ink |= ((x & 1) ? b & 15 : b >> 4) > 2;
      }
      if (ink && from < 0) from = (int)x;
      if (!ink && from >= 0) { cells.push_back({from, (int)x}); from = -1; }
    }
    const std::string word = cells.size() == 16 ? "TOURNAMENTBATTLE" : cells.size() == 9 ? "WINNEROUT" : cells.size() == 8 ? "LOSEROUT" : "";
    Texture tex;
    tex.addr = p->model.base() + data; tex.width = w; tex.height = h; tex.format = I4;
    for (size_t i = 0; i < word.size(); ++i)
      if (!letters_.count(word[i])) letters_[word[i]] = Letter{tex, (float)cells[i].first, (float)cells[i].second};
  }
}

void TourKit::title(Canvas& c, const std::string& words, float x, float y, float in) const {
  constexpr float kPitch = 14.4f, kScale = 257.4f / 256, kHalf = 5.1f;
  const float off = 1 - std::clamp(in, 0.0f, 1.0f), left = x - 128.7f - 257.4f * off;
  float at = left + (128 - kPitch * (float)words.size() * 0.5f) * kScale;
  for (char ch : words) {
    const auto l = letters_.find(ch);
    if (l != letters_.end()) {
      const float w = l->second.x1 - l->second.x0 + 1, x0 = at + (kPitch - w) * 0.5f * kScale;
      const float u0 = (l->second.x0 - 0.5f) / (float)l->second.t.width, u1 = (l->second.x1 + 0.5f) / (float)l->second.t.width;
      image(c, l->second.t, x0, y - kHalf, x0 + w * kScale, y + kHalf, Col(1, 1, 1, smooth(0, 0.6f, in)), u0, 0, u1, 1);
    }
    at += kPitch * kScale;
  }
}

// ---------------------------------------------------------------- the models
TourKit::Part* TourKit::part(int archive, int model) const {
  if (archive < 1 || archive > 6 || model < 0 || model >= (int)files_[archive].parts.size()) return nullptr;
  return &files_[archive].parts[(size_t)model];
}

void TourKit::pose(const File& f, Part& p, const Play& o) const {
  HsdModel& m = p.model;
  std::vector<HsdModel::Joint>& joints = m.joints();
  for (size_t i = 0; i < joints.size(); ++i) joints[i].hidden = !o.show && p.hidden[i];
  m.reset_pose();
  const Anims& q = o.anim > 0 && o.anim <= (int)p.others.size() ? p.others[(size_t)o.anim - 1] : p;
  if (q.anim) apply_anim_joint(f.a, q.anim, o.f, m, false);
  if (q.mat) m.apply_texture_animation(f.a, q.mat, o.f);
  for (const auto& [j, frame] : o.joint_f) {
    if (j < 0 || j >= (int)joints.size()) continue;
    if (q.anim_of[(size_t)j]) apply_anim_joint(f.a, q.anim_of[(size_t)j], frame, m, false, (size_t)j, false);
    if (q.mat_of[(size_t)j]) m.apply_texture_animation(f.a, q.mat_of[(size_t)j], frame, false, (size_t)j, false);
  }
  for (const auto& q : o.mesh_f) {
    const int j = (int)q[0];
    if (j >= 0 && j < (int)joints.size() && p.mat_of[(size_t)j]) m.apply_material_colours(f.a, p.mat_of[(size_t)j], j, (int)q[1], q[2]);
  }
  for (const Play::Rgb& q : o.mesh_rgb) {
    const Color rgb = q.col.c();
    const uint8_t v[3] = {rgb.r, rgb.g, rgb.b};
    m.set_mesh_diffuse(q.joint, q.mesh, v);
  }
  std::vector<HsdModel::Srt>& pose = m.pose();
  auto put = [](float* into, const float* v) { for (int k = 0; k < 3; ++k) if (v[k] != kKeep) into[k] = v[k]; };
  for (size_t i = 0; i < joints.size(); ++i)
    if (joints[i].parent < 0) { put(pose[i].pos, o.t); put(pose[i].scale, o.s); }
  for (const Play::Set& q : o.joint_t) if (q.joint >= 0 && q.joint < (int)pose.size()) put(pose[(size_t)q.joint].pos, q.v);
  for (const Play::Set& q : o.joint_s) if (q.joint >= 0 && q.joint < (int)pose.size()) put(pose[(size_t)q.joint].scale, q.v);
  for (int j : o.hide)
    for (size_t i = 0; i < joints.size(); ++i) {
      int up = (int)i;
      while (up > j) up = joints[(size_t)up].parent;
      if (up == j) joints[i].hidden = true;
    }
  m.compute();
}

void TourKit::draw(Canvas& c, int archive, int model, const Play& o) const {
  Part* p = part(archive, model);
  if (!p || (o.tinted && o.tint.a <= 0.002f)) return;
  pose(files_[archive], *p, o);
  for (const auto& q : o.hide_mesh) p->model.set_mesh_visible(p->model.mesh_of(q.first, q.second), false);
  const float tint[4] = {o.tint.r, o.tint.g, o.tint.b, o.tint.a};
  p->model.set_tint(o.tinted ? tint : nullptr);
  View3D v = archive == 6 ? select_view_ : view_;
  v.fog = archive != 6 && has_fog_ && o.fog ? &fog_ : nullptr;
  if (o.clear_joint >= 0) p->model.set_material_mode(o.clear_joint, 3u << 29, 0, nullptr);   // HSD's RENDER_XLU, RENDER_NO_ZUPDATE
  p->model.draw(c, v);
  if (o.clear_joint >= 0) p->model.set_material_mode(o.clear_joint, 0, 3u << 29, nullptr);
  for (const auto& q : o.hide_mesh) p->model.set_mesh_visible(p->model.mesh_of(q.first, q.second), true);
}

Mtx34 TourKit::joint_at(int archive, int model, int joint, float f, int anim) const {
  Part* p = part(archive, model);
  if (!p || joint < 0 || joint >= (int)p->model.joints().size()) return Mtx34();
  pose(files_[archive], *p, Play().frame(f).take(anim));
  return p->model.joints()[(size_t)joint].world;
}

Texture TourKit::picture(int archive, int model, int joint, int nth) const {
  Part* p = part(archive, model);
  return p ? p->model.mesh_texture(p->model.mesh_of(joint, nth)) : Texture();
}

void TourKit::background(Canvas& c, float frame) const {
  c.rect(0, 0, 640, 480, Color(0, 0, 0));   // as the game's pages: black behind the sphere
  Part* p = part(1, 5);
  if (!p) return;
  if (p->shape) p->model.apply_shape_animation(c, files_[1].a, p->shape, frame);
  draw(c, 1, 5, Play().frame(frame));
}

void TourKit::row(Canvas& c, float x, float y, float w, float size, float on, float ring, float a, float b) const {
  Part* p = part(1, 0);
  if (!p) return;
  const float half = w * kPx / size * 0.5f, to = kPx / size;
  const bool box = a >= 0;
  const std::array<int, 3> key{(int)std::lround(half * 100), box ? (int)std::lround(a * to * 100) : -1, box ? (int)std::lround(b * to * 100) : -1};
  auto it = wide_.find(key);
  if (it == wide_.end()) {
    if (wide_.size() >= 256) return;   // more widths than any page has: memory is kept for the rest
    std::vector<std::array<float, 3>> l = row_line_, v = row_box_;
    for (auto& q : l) q[0] = q[0] < 0 ? q[0] + 21 - half : q[0] - 21 + half;
    if (box) {
      const float va = -half + a * to, vb = -half + b * to, k = std::min(1.0f, (vb - va) / 4);
      for (auto& q : v) q[0] = q[0] < 3 ? va + (q[0] - 1.55f) * k : q[0] > 13 ? vb + (q[0] - 15.35f) * k : (va + vb) * 0.5f;
    }
    Wide made_wide;
    made_wide.line = HsdModel::upload_positions(c, l);
    if (box) made_wide.box = HsdModel::upload_positions(c, v);
    it = wide_.emplace(key, made_wide).first;
  }
  p->model.set_mesh_positions(p->model.mesh_of(1, 0), 0, it->second.line);
  p->model.set_mesh_positions(p->model.mesh_of(1, 1), 0, it->second.box);
  Play o;
  o.frame(on >= 0 ? on : 0).at(wx(x + w * 0.5f), wy(y), 0.1f).scale(size, size, 1);
  if (!box) o.hide_mesh.push_back({1, 1});
  draw(c, 1, 0, o);
  p->model.set_mesh_positions(p->model.mesh_of(1, 0), 0, 0);
  p->model.set_mesh_positions(p->model.mesh_of(1, 1), 0, 0);
  if (on >= 0) draw(c, 1, 1, Play().frame(ring).at(wx(x + w) - 21 * size, wy(y), 0.1f).scale(size, size, 1));
}

int TourKit::series_of(int ch) {
  // GmTou4p model 10's joints 1-13 less one, by gm_80168B34's external ids (Sheik as Zelda).
  static const int k[26] = {0, 1, 2, 3, 5, 6, 12, 6, 6, 7, 9, 8, 6, 9, 4, 9, 10, 11, 12, 12, 2, 12, 6, 7, 9, 12};
  return ch >= 0 && ch < 26 ? k[ch] : -1;
}

void TourKit::emblem(Canvas& c, int series, float x, float y, float w, float h, const Col& col) const {
  Part* p = part(4, 10);
  if (!p || series < 0 || series > 12 || col.a <= 0.002f) return;
  const int j = series + 1;
  const std::array<float, 4>& b = emblem_box_[(size_t)j];
  const float s = std::min(w * kPx / (b[2] - b[0]), h * kPx / (b[3] - b[1]));
  Play o;
  o.at(wx(x) - (b[0] + b[2]) * 0.5f * s, wy(y) - (b[1] + b[3]) * 0.5f * s, 0).scale(s, s, 1).colour(Col(1, 1, 1, col.a));
  for (int i = 1; i <= 13; ++i) if (i != j) o.hide.push_back(i);
  const uint8_t rgb[3] = {byte(col.r), byte(col.g), byte(col.b)};   // its colour is its material's own
  p->model.set_mesh_diffuse(j, 0, rgb);
  draw(c, 4, 10, o);
}

// ---------------------------------------------------------------- flat drawing
void TourKit::rect(Canvas& c, float x0, float y0, float x1, float y1, const Col& col) const {
  if (col.a > 0.002f && x1 > x0 && y1 > y0) c.rect(x0, y0, x1, y1, col.c());
}
void TourKit::image(Canvas& c, const Texture& t, float x0, float y0, float x1, float y1, const Col& col, float u0, float v0, float u1, float v1) const {
  if (t && col.a > 0.002f) c.image(t, x0, y0, x1, y1, u0, v0, u1, v1, col.c(), Blend::Modulate);
}
void TourKit::turned(Canvas& c, const Texture& t, float x, float y, float r, float angle, const Col& col) const {
  if (!t || col.a <= 0.002f) return;
  const float cs = std::cos(angle) * r, sn = std::sin(angle) * r;
  const Color k = col.c();
  auto at = [&](float u, float v) { return Vertex2D{x + u * cs - v * sn, y + u * sn + v * cs, (u + 1) * 0.5f, (v + 1) * 0.5f, k}; };
  const Vertex2D v[4] = {at(-1, -1), at(1, -1), at(1, 1), at(-1, 1)};
  c.quad(v, &t, Blend::Modulate);
}
void TourKit::blob(Canvas& c, const Texture& t, float x, float y, float r, const Col& col, bool add) const {
  if (t && col.a > 0.002f) c.image(t, x - r, y - r, x + r, y + r, 0, 0, 1, 1, col.c(), add ? Blend::MaskAdd : Blend::Mask);
}
void TourKit::frame(Canvas& c, const Texture& t, float x0, float y0, float x1, float y1, float cap, float u, const Col& col) const {
  frame(c, t, x0, y0, x1, y1, cap, cap, u, u, col);
}
void TourKit::frame(Canvas& c, const Texture& t, float x0, float y0, float x1, float y1, float cx, float cy, float u, float v, const Col& col) const {
  if (!t || col.a <= 0.002f) return;
  // The picture holds the left and bottom lines; the other sides are it mirrored.
  const float xs[4] = {x0, x0 + cx, x1 - cx, x1}, ys[4] = {y0, y0 + cy, y1 - cy, y1}, us[4] = {0, u, u, 0}, vs[4] = {1, 1 - v, 1 - v, 1};
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j) c.image(t, xs[i], ys[j], xs[i + 1], ys[j + 1], us[i], vs[j], us[i + 1], vs[j + 1], col.c(), Blend::Modulate);
}
void TourKit::line_box(Canvas& c, float x0, float y0, float x1, float y1, const Col& col, float cap) const {
  frame(c, picture(4, 12, 15), x0, y0, x1, y1, cap, 0.6f, col);
}
void TourKit::text(Canvas& c, const Font& font, const std::string& s, float x, float y, float sx, float sy, const Tx& o) const {
  if (o.colour.a > 0.002f) font.draw_sis(c, x, y - 16 * sy, o.w, sx, sy, o.align, o.fits, o.colour.c(), s.c_str());
}

void TourKit::strip(Canvas& c, const Texture& t, const Col& col, bool add, const std::function<float(float)>& how_much) const {
  constexpr float kStep = 2;
  float from = 0, level = -1;
  auto put = [&](float to) {
    if (level > 0.004f && to > from)
      c.image(t, line.x0 + from, line.y0, line.x0 + to, line.y0 + line.h, from / line.w, 0, to / line.w, 1, col.fade(level).c(), add ? Blend::MaskAdd : Blend::Mask);
  };
  for (float u = 0; u < line.w; u += kStep) {
    const float v = std::round(std::clamp(how_much(line.x0 + u + kStep * 0.5f), 0.0f, 1.0f) * 60) / 60;
    if (v != level) { put(u); level = v; from = u; }
  }
  put(line.w);
}

void TourKit::stroke(Canvas& c, const std::vector<std::pair<float, float>>& p, float w, const Col& col, float t0, float t1, bool add, const Texture* tex) const {
  if (p.size() < 2 || col.a <= 0.002f) return;
  std::vector<float> l{0};
  for (size_t i = 1; i < p.size(); ++i) l.push_back(l.back() + std::hypot(p[i].first - p[i - 1].first, p[i].second - p[i - 1].second));
  const float a = std::max(0.0f, t0) * l.back(), b = std::min(1.0f, t1) * l.back();
  if (b <= a) return;
  auto at = [&](float d) {
    size_t i = 1;
    while (i < p.size() - 1 && l[i] < d) ++i;
    const float k = (d - l[i - 1]) / std::max(1e-6f, l[i] - l[i - 1]);
    return std::pair<float, float>{p[i - 1].first + (p[i].first - p[i - 1].first) * k, p[i - 1].second + (p[i].second - p[i - 1].second) * k};
  };
  std::vector<std::pair<float, float>> q{at(a)}, n;
  for (size_t i = 1; i + 1 < p.size(); ++i) if (l[i] > a + 0.01f && l[i] < b - 0.01f) q.push_back(p[i]);
  q.push_back(at(b));
  auto side = [](std::pair<float, float> u, std::pair<float, float> v) {
    const float x = v.first - u.first, y = v.second - u.second, d = std::max(1e-6f, std::hypot(x, y));
    return std::pair<float, float>{-y / d, x / d};
  };
  for (size_t i = 0; i < q.size(); ++i) {
    const auto before = i ? side(q[i - 1], q[i]) : side(q[0], q[1]), after = i + 1 < q.size() ? side(q[i], q[i + 1]) : before;
    float x = before.first + after.first, y = before.second + after.second;
    const float d = std::max(1e-6f, std::hypot(x, y));
    x /= d; y /= d;
    const float m = std::min(2.0f, 1 / std::max(0.3f, x * before.first + y * before.second));
    n.push_back({x * m * w * 0.5f, y * m * w * 0.5f});
  }
  const Texture& t = tex ? *tex : made.stroke;
  const Color k = col.c();
  for (size_t i = 0; i + 1 < q.size(); ++i) {
    auto corner = [&](size_t j, float s) {
      const float u = tex ? (float)j / (float)(q.size() - 1) : 0.5f;
      return Vertex2D{q[j].first + s * n[j].first, q[j].second + s * n[j].second, u, s > 0 ? 1.0f : 0.0f, k};
    };
    const Vertex2D v[4] = {corner(i, -1), corner(i, 1), corner(i + 1, 1), corner(i + 1, -1)};
    c.quad(v, &t, add ? Blend::MaskAdd : Blend::Mask);
  }
}

void TourKit::globe(Canvas& c, float x, float y, float r, float turn, float dim, float tiles) const {
  // A ball turned about its own leaning axis, lit by the scene's light: its near side only, corner by corner.
  const float lean[3] = {0.32f, 0, -0.36f}, one[3] = {1, 1, 1}, zero[3] = {0, 0, 0};
  const Mtx34 axis = Mtx34::srt(one, lean, zero);
  float dir[3] = {0.577f, 0.577f, 0.577f};
  for (const Light3D& l : lights_)
    if (l.type != 0) {
      const float d = std::max(1e-6f, std::hypot(l.pos[0], l.pos[1], l.pos[2]));
      for (int k = 0; k < 3; ++k) dir[k] = l.pos[k] / d;
    }
  auto point = [&](float lon, float lat_from_top, float spin, float out[3]) {
    const float a = lon + spin, in[3] = {std::sin(lat_from_top) * std::sin(a), std::cos(lat_from_top), std::sin(lat_from_top) * std::cos(a)};
    axis.apply(in, out);
  };
  constexpr int A = 40, B = 20;
  static const float amb[3] = {0, 0, 235.0f * 51 / 65025};   // its ambient colour under the scene's blue ambient light
  auto lit = [&](const float n[3], float a) {
    const float d = std::max(0.0f, n[0] * dir[0] + n[1] * dir[1] + n[2] * dir[2]);
    return Col(dim * std::min(1.0f, amb[0] * dim + d), dim * std::min(1.0f, amb[1] * dim + d), dim * std::min(1.0f, amb[2] * dim + d), a).c();
  };
  struct P { float n[3]; };
  std::vector<P> grid((size_t)(A + 1) * (B + 1));
  for (int j = 0; j <= B; ++j) for (int i = 0; i <= A; ++i) point((float)i / A * 2 * kPi, (float)j / B * kPi, turn, grid[(size_t)j * (A + 1) + i].n);
  // Edge quads run past the rim: moved onto it, so the outline stays round.
  auto vertex = [&](const float n[3], float u, float v, float k, Color col) {
    float nx = n[0], ny = n[1];
    if (n[2] < 0) { const float d = std::max(1e-6f, std::hypot(nx, ny)); nx /= d; ny /= d; }
    return Vertex2D{x + nx * r * k, y - ny * r * k, u, v, col};
  };
  for (int j = 0; j < B; ++j)
    for (int i = 0; i < A; ++i) {
      const float *p[4] = {grid[(size_t)j * (A + 1) + i].n, grid[(size_t)j * (A + 1) + i + 1].n, grid[(size_t)(j + 1) * (A + 1) + i + 1].n, grid[(size_t)(j + 1) * (A + 1) + i].n};
      if (p[0][2] < 0 && p[1][2] < 0 && p[2][2] < 0 && p[3][2] < 0) continue;
      const float u0 = (float)i / A, u1 = (float)(i + 1) / A, v0 = (float)j / B, v1 = (float)(j + 1) / B;
      const Vertex2D v[4] = {vertex(p[0], u0, v0, 1, lit(p[0], 1)), vertex(p[1], u1, v0, 1, lit(p[1], 1)), vertex(p[2], u1, v1, 1, lit(p[2], 1)), vertex(p[3], u0, v1, 1, lit(p[3], 1))};
      c.quad(v, &made.earth, Blend::Modulate);
    }
  if (tiles <= 0.002f) return;
  // The sphere's lettered tiles, going the other way.
  const Texture letters = picture(1, 5, 1, 0);
  static const int bands[5][2] = {{62, 8}, {34, 13}, {6, 16}, {-22, 14}, {-50, 10}};
  const Color ink = Col(150 / 255.0f, 200 / 255.0f, 1, tiles).c();
  for (int b = 0; b < 5; ++b)
    for (int i = 0; i < bands[b][1]; ++i) {
      if ((i * 7 + b * 3) % 5 == 0) continue;
      const float w = 360.0f / (float)bands[b][1] * 0.74f, a0 = (float)i * 360.0f / (float)bands[b][1] + (float)b * 11;
      float n[4][5][3];
      for (int v = 0; v <= 3; ++v)
        for (int u = 0; u <= 4; ++u)
          point((a0 + w * (float)u / 4) * kPi / 180, (90 - (float)bands[b][0] - 21 * (0.5f - (float)v / 3)) * kPi / 180, -turn * 1.6f, n[v][u]);
      for (int v = 0; v < 3; ++v)
        for (int u = 0; u < 4; ++u) {
          if (n[v][u][2] < 0 || n[v][u + 1][2] < 0 || n[v + 1][u][2] < 0 || n[v + 1][u + 1][2] < 0) continue;
          const float u0 = (float)u / 4, u1 = (float)(u + 1) / 4, v0 = (float)v / 3, v1 = (float)(v + 1) / 3;
          const Vertex2D q[4] = {vertex(n[v][u], u0, v0, 0.985f, ink), vertex(n[v][u + 1], u1, v0, 0.985f, ink),
                                 vertex(n[v + 1][u + 1], u1, v1, 0.985f, ink), vertex(n[v + 1][u], u0, v1, 0.985f, ink)};
          c.quad(q, &letters, Blend::Modulate);
        }
    }
}

}  // namespace launcher
