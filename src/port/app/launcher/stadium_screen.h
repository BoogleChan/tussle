// Pokemon Stadium's big screen (the decomp's gr/grpstadium.c, its "display" map group, 1): what it
// shows over a match. A state machine picks a mode for a while at a time (grStadium_801D2528,
// grStadium_801D2A60): the stage and fighters as text (1), the fighters' names in their colours
// (14), "Player n Defeated" after a KO (9), the whole picture (7), a close-up of one fighter (8),
// a still picture (15, 16). The text is drawn into an image the screen's texture shows (the game
// writes it with its SIS text library into a 250x160 copy of the picture; here it is rasterized
// from the stage file's own glyphs and main.dol's font); the pictures are copies of the preview
// (Canvas::copy_picture, done by the preview after it draws the match).
//
// The mode changes come from the game's random numbers, which the replay does not carry from frame
// to frame in a way that can be replayed here: the picks follow the game's weights and timings
// (yakumono_param) with a random sequence of the preview's own, started from the match's first seed: the
// same every time a replay is shown and while a live match grows, so seeking and playing agree.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "canvas.h"
#include "fighter_model.h"
#include "menu_art.h"
#include "replay_library.h"

namespace launcher {

class StadiumScreen {
public:
  // `grps`: GrPs.dat (SIS_GrPStadiumData, yakumono_param); the main font from main.dol.
  bool load(Canvas& canvas, const Archive& grps, const FighterFiles& files);
  bool loaded() const { return text_tex_.addr != 0; }

  // The match it shows: the replay's frames, the timer it started with (seconds, 0 none), each
  // port's character (external id, -1 none) and colour for the names, and where a port's fighter
  // is on the match camera's 640x480 picture (false when not known).
  using ScreenPos = std::function<bool(int port, int32_t frame, float& x, float& y)>;
  void set_match(const replay::Frames* frames, int timer_seconds, const int characters[4], ScreenPos pos);
  // Which ports a computer plays (its defeat reads "Computer Player Defeated").
  void set_cpus(const bool cpu[4]) { for (int p = 0; p < 4; ++p) cpu_[p] = cpu[p]; drawn_.clear(); }

  // A player's colour (3 bytes), its name's on the screen.
  void set_color(int port, const uint8_t* rgb) { for (int k = 0; k < 3; ++k) color_[port & 3][k] = rgb[k]; drawn_.clear(); }

  // The screen at match frame `frame`: its mode, its joints' visibility, the image it shows.
  void update(int32_t frame);
  int mode() const { return mode_; }
  // Joints 2..9 of the display group (Ground_801C3FA4's indices): which are shown (bit n: joint n).
  uint32_t shown_joints() const { return shown_; }
  // The image on the screen's surface (joint 2's texture) and whether it is a picture copy, drawn
  // at a constant colour (grStadium_801D21E4: yakumono_param's r, g, b) rather than lit.
  const Texture& surface() const;
  bool picture() const { return mode_ == 7 || mode_ == 8; }
  const uint8_t* picture_tint() const { return tint_; }
  // For the preview, after it has drawn the match: the part of the picture to copy for the screen
  // (on the 640x480 match picture: x, y, width, height), and where to (false: no copy this frame).
  bool copy_request(float& x, float& y, float& w, float& h, Texture& into) const;
  // The size the copy came out at (in the preview's pixels): the picture texture's.
  void copied(int w, int h);

private:
  struct Glyph { const uint8_t* pixels = nullptr; uint8_t left = 0, right = 0; };
  struct State {
    int mode = 0, prev = -1;     // xE4, xEA
    int timer = 0;               // xE0
    int picks = 0;               // xF2
    int closeup = 99;            // xEE
    uint32_t rng = 0;
  };
  void enter(State& s, int mode, int32_t frame) const;
  void pick(State& s, int32_t frame) const;
  bool closeup_ok(int port, int32_t frame) const;
  int next_port(int from) const;
  float rand01(State& s) const;
  int randi(State& s, int n) const;

  // The text: a SIS string or formatted text into the image.
  struct Pen {
    float x = 0, y = 0, sx = 1, sy = 1;
    uint8_t color[3] = {255, 255, 255};
  };
  void clear_text();
  void draw_sis(const uint8_t* code, size_t size, float scale_x, float scale_y);
  // A line of formatted text (HSD_SisLib_803A6B98) centred on x; `kern`: glyphs by their own widths
  // (the text's default_kerning 1), else a whole cell each.
  void draw_line(const std::vector<uint16_t>& glyphs, float x, float y, float sx, float sy, const uint8_t* rgb, bool kern, bool fit);
  float glyph_step(uint16_t code, bool kern) const;
  void draw_glyph(uint16_t code, float x, float y, float sx, float sy, const uint8_t* rgb);
  bool glyph(uint16_t code, Glyph& out) const;
  std::vector<uint16_t> sjis_glyphs(const std::string& sjis) const;
  float line_width(const std::vector<uint16_t>& glyphs, float sx, bool kern) const;
  void render_text(int32_t frame);
  void upload_text();
  const std::vector<uint8_t>* sis_string(int index) const;

  Canvas* canvas_ = nullptr;
  std::vector<std::vector<uint8_t>> strings_;   // SIS_GrPStadiumData's strings, by index
  std::vector<uint8_t> sis_glyphs_, sis_widths_;
  std::vector<uint8_t> font_pixels_, font_metrics_, font_codes_, font_sjis_;
  int32_t params_[32] = {};
  int16_t weights_[5] = {5, 2, 2, 0, 7};
  uint8_t tint_[3] = {150, 180, 160};
  const replay::Frames* frames_ = nullptr;
  int timer_ = 480;
  int characters_[4] = {-1, -1, -1, -1};
  bool cpu_[4] = {false, false, false, false};
  uint8_t color_[4][3] = {};
  ScreenPos pos_;

  static constexpr int kTextW = 250, kTextH = 160;
  std::vector<float> text_;     // RGB, kTextW x kTextH
  Texture text_tex_, feed_tex_[2];
  int mode_ = 0;
  uint32_t shown_ = 1u << 2;
  int32_t frame_ = INT32_MIN;
  std::array<std::string, 26> names_;   // main.dol's, by external id
  std::string drawn_;           // what the text image holds now (redrawn when it changes)
  float closeup_x_ = 0, closeup_y_ = 0;
  int closeup_port_ = -1;
};

}  // namespace launcher
