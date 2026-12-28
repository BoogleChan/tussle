// Melee's Tournament mode as a drawing kit for our own menus: the parts of GmTou1p-4p.usd (the frame, option rows,
// windows, doors, faces, emblems, Victory, Out...) played at any of their frames, anywhere on the 640x480 picture, with
// the game's text and flat quads between them, all in one drawing order. The lobby's screens are made of it
// (lobby_screen.cpp). Which model is what, and its frames: docs/lobby-tournament-look-2026-12-21.md; the same parts in a
// browser, for trying a design first: tools/melee_mockup/.
//
// Everything is read from the player's disc when the menu loads. The few pictures the disc has no version of (the crown,
// round glows, the globe's map, the connecting line) are made here, once, at load.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "hsd_model.h"
#include "menu_art.h"

namespace launcher {

// A colour as the parts take it: 0 to 1 each (a tint may go to 2).
struct Col {
  float r = 1, g = 1, b = 1, a = 1;
  constexpr Col() = default;
  constexpr Col(float r_, float g_, float b_, float a_ = 1) : r(r_), g(g_), b(b_), a(a_) {}
  constexpr Col fade(float k) const { return Col(r, g, b, a * k); }
  constexpr Col dark(float k) const { return Col(r * k, g * k, b * k, a); }
  Color c() const;
};

// Text's box and look, for TourKit::text: Tx().box(100).mid().fit().col(gold).
struct Tx {
  float w = 0;
  int align = 0;
  bool fits = false;
  Col colour;
  Tx& box(float v) { w = v; return *this; }
  Tx& mid() { align = 1; return *this; }
  Tx& right() { align = 2; return *this; }
  Tx& fit() { fits = true; return *this; }
  Tx& col(const Col& v) { colour = v; return *this; }
};

class TourKit {
public:
  // The z = 0 plane of Tournament's camera (z 106, 25 degrees) fills the picture: world units per pixel there.
  static constexpr float kPx = 0.0979151f;
  static float wx(float x) { return (x - 320.0f) * kPx; }
  static float wy(float y) { return (240.0f - y) * kPx; }
  static float px(float world_x) { return 320.0f + world_x / kPx; }
  static float py(float world_y) { return 240.0f - world_y / kPx; }

  // Reads the archives into the canvas's memory. False when the disc lacks them (nothing is drawn then).
  bool load(Canvas& c, const std::function<bool(const char*, std::vector<uint8_t>&)>& disc_file);
  bool ready() const { return ready_; }

  // Melee's Rumble screen's controller (MnMaAll's MenMainCtlVi_Top), as archive 5's model 0, and its CONTROLLER caption.
  // Takes the menu's archive as already read. Without them those two are left out.
  void load_rumble(Canvas& c, Archive&& menu);
  // The character select's own models, as archive 6 (MnSlChr's table): 0 its background, 1 a hand, 2 a coin, 3 the whole
  // menu, 4 READY TO FIGHT, through its own camera. On its own: load() isn't needed. For Cosmetics' preview of it.
  bool load_select(Canvas& c, const std::function<bool(const char*, std::vector<uint8_t>&)>& disc_file);
  void select_window(float x, float y, float w, float h) { select_view_.x = x; select_view_.y = y; select_view_.w = w; select_view_.h = h; }
  // Where a point of a joint's own space is on the whole 640x480 picture (archive 6, as it was last drawn).
  void select_point(int model, int joint, float x, float y, float out[2]) const;
  Texture controller_word() const { return controller_word_; }

  // How a part is drawn: its frame, and what is different from the disc's own.
  struct Play {
    float f = 0;                                        // the frame of the whole model
    int anim = 0;                                       // which of its animations (GmTou3p model 0 has three)
    std::vector<std::pair<int, float>> joint_f;         // a joint, and what is under it, at another frame
    std::vector<std::array<float, 3>> mesh_f;           // {joint, mesh, frame}: that mesh's material colours only
    struct Rgb { int joint, mesh; Col col; };
    std::vector<Rgb> mesh_rgb;                          // a mesh's material colour, its own
    std::vector<int> hide;                              // joints, with what is under them
    std::vector<std::pair<int, int>> hide_mesh;         // {joint, mesh}
    struct Set { int joint; float v[3]; };              // kKeep: as it is
    std::vector<Set> joint_t, joint_s;                  // a joint's own place or size
    float t[3], s[3];                                   // the whole model's
    bool show = false;                                  // hidden joints shown
    bool fog = true;
    int clear_joint = -1;                               // a joint's solid mesh drawn see-through, by its picture's alpha
    Col tint;
    bool tinted = false;
    Play();
    Play& at(float x, float y) { t[0] = x; t[1] = y; return *this; }
    Play& at(float x, float y, float z) { t[0] = x; t[1] = y; t[2] = z; return *this; }
    Play& frame(float v) { f = v; return *this; }
    Play& take(int v) { anim = v; return *this; }
    Play& scale(float x, float y) { s[0] = x; s[1] = y; return *this; }
    Play& scale(float x, float y, float z) { s[0] = x; s[1] = y; s[2] = z; return *this; }
    Play& colour(const Col& v) { tint = v; tinted = true; return *this; }
  };
  static constexpr float kKeep = -1e30f;
  // Model `model` of GmTou<archive>p (5: load_rumble's).
  void draw(Canvas& c, int archive, int model, const Play& p) const;
  // Its joint's world matrix at a frame, unplaced (where a part of it is).
  Mtx34 joint_at(int archive, int model, int joint, float f, int anim = 0) const;
  // The picture on a mesh, for flat drawing.
  Texture picture(int archive, int model, int joint, int nth = 0) const;
  // The tiled sphere behind every Tournament page (GmTou1p model 5), frame 0 to 800.
  void background(Canvas& c, float frame) const;

  // The option row (GmTou1p models 0 and 1) `w` wide from x, its middle at y, `size` as big as the game's; its value box
  // from a to b (pixels from x; a < 0: none). `on` >= 0: chosen, at that frame of its pulse (10-19), with the ring at
  // `ring` (0-100). The mesh is widened between its end caps, so its lines and corners stay the disc's.
  void row(Canvas& c, float x, float y, float w, float size, float on, float ring, float a = -1, float b = -1) const;
  // A series emblem (GmTou4p model 10) by Tournament's order of the series, inside a w x h box round (x, y).
  void emblem(Canvas& c, int series, float x, float y, float w, float h, const Col& col) const;
  static int series_of(int external_character);         // -1 none

  // Flat drawing on the same picture.
  void rect(Canvas& c, float x0, float y0, float x1, float y1, const Col& col) const;
  void image(Canvas& c, const Texture& t, float x0, float y0, float x1, float y1, const Col& col = Col(), float u0 = 0, float v0 = 0,
             float u1 = 1, float v1 = 1) const;
  // A picture turned by `angle` round (x, y), `r` from its middle to its sides.
  void turned(Canvas& c, const Texture& t, float x, float y, float r, float angle, const Col& col) const;
  // A round glow or disc; `add`: as light.
  void blob(Canvas& c, const Texture& t, float x, float y, float r, const Col& col, bool add = false) const;
  // A 16x16 corner picture as a frame of any size: `cap` pixels a corner, `u` of the picture.
  void frame(Canvas& c, const Texture& t, float x0, float y0, float x1, float y1, float cap, float u, const Col& col) const;
  // The same, a corner `cx` by `cy` of `u` by `v` of the picture.
  void frame(Canvas& c, const Texture& t, float x0, float y0, float x1, float y1, float cx, float cy, float u, float v, const Col& col) const;
  // The door's name window line (GmTou4p model 12, joint 15): the box round rooms, cards and lists.
  void line_box(Canvas& c, float x0, float y0, float x1, float y1, const Col& col, float cap = 4.9f) const;
  // The game's text, its cells centred on y. sx, sy: 1 is a 32-pixel cell. cap: capitals centred on y instead.
  void text(Canvas& c, const Font& font, const std::string& s, float x, float y, float sx, float sy, const Tx& o = Tx()) const;
  void caps(Canvas& c, const Font& font, const std::string& s, float x, float y, float sx, float sy, const Tx& o = Tx()) const {
    text(c, font, s, x, y + 0.9f * sy, sx, sy, o);
  }

  // The flash of two attacks that cancel (effect 0x41C: EfCoData's texture group 21, six pictures of 2 frames each).
  void clank(Canvas& c, int picture, float x, float y, float r, float angle, float alpha) const;
  // A sliding title in the game's own letters ("NEW ROOM"; it has those of its three titles), its middle at (x, y); in: 0
  // to 1 as it slides in from the left.
  void title(Canvas& c, const std::string& words, float x, float y, float in) const;

  // Made pictures: white with their shape in alpha (tint them), but the crown (greys) and the earth (its colours).
  struct Made { Texture crown, disc, glow, ring, spark, arc, stroke, earth; } made;
  // The connecting line, drawn whole as layers (edge, deep, blue, shine; core, hot; glow), each lit by an amount along x.
  struct Line {
    float x0 = 0, y0 = 0, w = 0, h = 0;
    std::vector<std::pair<float, float>> path;
    Texture track[4], core[2], hot, glow;
  } line;
  // `how_much(x)` 0 to 1 along the picture; add: as light.
  void strip(Canvas& c, const Texture& t, const Col& col, bool add, const std::function<float(float)>& how_much) const;
  // A mitred stroke through points, from t0 to t1 of its length, soft at its sides (made.stroke, or made.arc).
  void stroke(Canvas& c, const std::vector<std::pair<float, float>>& p, float w, const Col& col, float t0 = 0, float t1 = 1, bool add = false,
              const Texture* tex = nullptr) const;
  // A lit globe with the sphere's own lettering over it. turn: radians; dim 1 bright; tiles: the lettering's strength.
  void globe(Canvas& c, float x, float y, float r, float turn, float dim, float tiles) const;

private:
  struct Anims {
    uint32_t anim = 0, mat = 0;
    std::vector<uint32_t> anim_of, mat_of;   // per joint (0 none)
  };
  struct Part : Anims {                      // its first animation, and any others
    HsdModel model;
    uint32_t shape = 0;
    std::vector<Anims> others;
    std::vector<uint8_t> hidden;             // as the disc has them
  };
  struct File { Archive a; std::vector<Part> parts; };
  Part* part(int archive, int model) const;
  void pose(const File& f, Part& p, const Play& play) const;
  bool load_file(Canvas& c, int n, const std::function<bool(const char*, std::vector<uint8_t>&)>& disc_file);
  static void link(const Archive& a, Part& p);          // a loaded part's animations beside its joints
  static void read_camera(const Archive& a, uint32_t cam, View3D& v);
  void make_pictures(Canvas& c);
  void load_clank(Canvas& c, const std::function<bool(const char*, std::vector<uint8_t>&)>& disc_file);
  void load_letters();
  Texture clank_[6], controller_word_;
  struct Letter { Texture t; float x0 = 0, x1 = 0; };
  std::map<char, Letter> letters_;
  mutable File files_[7];
  View3D view_, select_view_;
  std::vector<Light3D> lights_, select_lights_;
  Fog3D fog_;
  bool has_fog_ = false, ready_ = false;
  struct Wide { uint32_t line = 0, box = 0; };
  mutable std::map<std::array<int, 3>, Wide> wide_;     // row(): the widened vertices, by width and value box
  std::vector<std::array<float, 3>> row_line_, row_box_;
  std::array<std::array<float, 4>, 14> emblem_box_{};
  std::array<float, 14> emblem_light_{};                // each emblem's own diffuse colour (its strongest part)
};

float smooth(float a, float b, float x);   // 0 at a, 1 at b, eased at both ends

}  // namespace launcher
