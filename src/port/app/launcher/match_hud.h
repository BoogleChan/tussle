// The match's HUD for the replay preview, as the game draws it (the decomp's if/ifall.c, ifstatus.c,
// ifstock.c, iftime.c): IfAll's scene with its own camera over the match, each player's damage
// (three digits and a percent sign that grow red with damage, shake when hit and fly apart when the
// player is KO'd), the series emblem behind them in the port's colour, the stock icons above and the
// time left at the top; under it all, the P1 to P4 tags over the fighters (ifnametag.c).
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <climits>
#include <cstdint>
#include <memory>
#include <vector>

#include "fighter_model.h"
#include "hsd_model.h"
#include "menu_art.h"
#include "replay_library.h"
#include "tag_times.h"

namespace launcher {

class MatchHud {
public:
  // IfAll.usd (IfAll.dat) and the match `frames` (kept: it must outlive the HUD's use) of `summary`. `playing`: the match is
  // still being played, so its frames are gone through as they come (follow), not here.
  bool load(Canvas& canvas, const FighterFiles& files, const replay::Summary& summary, const replay::Frames* frames, bool playing = false);
  bool loaded() const { return loaded_; }
  // The match's end shown too: from frame `at` the clock stands still and "Game!" (or "Time!") stays up, as
  // ifStatus_802F7034 puts it there. Before load; INT32_MAX: no end.
  void set_end(int32_t at, bool time) { end_at_ = at; end_sign_ = time ? 0 : 5; }
  // The HUD at `frame` over the picture's viewport (x, y, w, h: where the game's 640x480 lands).
  void draw(Canvas& canvas, float x, float y, float w, float h, int32_t frame);

  // Works out what the frames up to `last` (all final) mean for the display; draw does it too. A match being played grows.
  void follow(int32_t last);
  // Where a stock icon goes off as it is lost (ifStock_802F8298), in the display's own space: for the effects.
  using StockBurst = HudBurst;
  const std::vector<StockBurst>& stock_bursts() const { return bursts_; }
  // The display's own camera over the picture's viewport.
  View3D view(float x, float y, float w, float h) const;
  // The tag of the player at `port` this frame (off: none), at this point of the game's 640x480 screen: the match's camera
  // puts it there (tag_up says when). Drawn by draw_tags, before the display (its camera comes first).
  bool tag_up(int port, int32_t frame) const;
  void set_tag(int port, bool on, float screen_x = 0, float screen_y = 0);
  void draw_tags(Canvas& canvas, float x, float y, float w, float h);

  // The magnifying glass (ifmagnify.c, IfAll's "lupe"): a fighter off the screen, shown in a bubble
  // on the screen's edge toward it. The preview renders the fighter into `magnify_image(port)`
  // (64x64, as the game's camera does) and says where on the 640x480 screen the fighter is
  // (Fighter x2188, from its camera box's point); `on` false: no bubble this frame.
  const Texture* magnify_image(int port) const { return port >= 0 && port < 4 && mag_[port].image ? &mag_[port].image : nullptr; }
  void set_magnify(int port, bool on, int screen_x, int screen_y);
  // A lobby match's player colour (0xRRGGBB) for a port's emblem behind the percent and its bubble, as the game draws
  // them (if/ifstatus.c, if/ifmagnify.c); -1 puts the port's own back.
  void set_player_color(int port, int rgb);
  // A player's colour as the game picks it (3 bytes): the port's, the team's, a computer's grey.
  static const uint8_t* player_color(const replay::PlayerSummary& player, int port, bool teams);

private:
  struct Player {
    int port = 0;
    int character = -1;                 // external id
    int costume = 0;
    uint8_t emblem_rgb[3] = {255, 255, 255};
    uint8_t port_rgb[3] = {255, 255, 255};   // the port's own (emblem_rgb may hold a player colour)
    float pos[3] = {};                  // ifAll_GetPlayerHUDPosition
    std::unique_ptr<HsdModel> digits, emblem, stocks;
    // When the damage display was made (the match's start, each respawn) and when it flew apart.
    std::vector<int32_t> spawns, deaths;
    // Frames the shown damage went up (with by how much) and down.
    std::vector<int32_t> ups, downs;
    std::vector<int> up_by;
    int start_stocks = 0;
    // The last frame the replay has it (one out of the game is not in the frames after) and its
    // stocks there.
    int32_t final_frame = INT32_MIN;
    int final_stocks = 0;
    int32_t lost[5] = {};                // first frame with no more than k stocks (INT32_MAX never)
    // follow's place in the match.
    bool prev_dead = false, waiting = false;
    int prev = -1;
    TagTimer tag;
    std::vector<uint8_t> tag_up;         // each frame, from the match's first
  };
  // The damage shown at `frame` (whole percent, 0..999).
  int damage_at(const Player& p, int32_t frame) const;
  void burst(Player& p, int k, int32_t frame);
  // Digit positions and the like while the display is up (spawned at `spawn`), at `frame`.
  struct DigitState { float x[4], y[4]; int damage; };
  DigitState digits_at(Player& p, int32_t spawn, int32_t frame);
  void draw_damage(Canvas& c, const View3D& v, Player& p, int32_t frame);
  void draw_stocks(Canvas& c, const View3D& v, Player& p, int32_t frame);
  void draw_timer(Canvas& c, const View3D& v, int32_t frame);
  // The match's start signs (ScInfCnt_scene_models, ifStatus_803F9628's entries): READY (3) as the
  // scene starts, GO (4) when it is over (gmVs's fn_8016B7F8: the fighters move from then on).
  struct Sign {
    std::unique_ptr<HsdModel> model;
    uint32_t anim = 0, matanim = 0;
    float end = 0;      // its animation's length (lb_8000B09C: gone once played)
    int32_t start = 0;  // the replay frame its animation is at frame 1
    bool stays = false;   // held at its last frame
  };
  Sign signs_[3];       // READY, GO, and the end's
  int32_t end_at_ = INT32_MAX;
  int end_sign_ = 5;
  void draw_sign(Canvas& c, const View3D& v, Sign& s, int32_t frame);

  // The tags: ScInfPnm's model, one per port, each made with its own colour and number (NameTag_Create).
  struct Tag { std::unique_ptr<HsdModel> model; bool on = false; float x = 0, y = 0, frame = 0; uint32_t matanim = 0; };
  Tag tags_[4];
  TagSettings tag_settings_;
  std::vector<StockBurst> bursts_;
  int32_t followed_ = INT32_MIN;         // the last frame follow has been through

  bool loaded_ = false;
  const replay::Frames* frames_ = nullptr;
  Archive archive_;
  std::vector<Light3D> lights_;
  float eye_[3] = {0, 0, 64}, interest_[3] = {0, 0, 0}, fov_ = 41.539f, aspect_ = 1.216667f, near_ = 1, far_ = 3500;
  // DmgNum's joint animations (0 when it appears, 1 when the damage goes down) and the digits'
  // and percent sign's texture animations.
  uint32_t num_anims_[2] = {}, digit_texanim_ = 0, percent_texanim_ = 0;
  uint32_t mark_texanim_ = 0;
  // Stc_scemdls: each joint's animation and texture animation (tree order).
  std::vector<uint32_t> stock_anim_nodes_, stock_texanims_;
  int match_kind_ = 1;                  // 0 time, 1 stock, 2 coin
  bool show_damage_ = true;
  // The timer: its model, each digit joint's texture animation, the time limit and how it runs.
  std::unique_ptr<HsdModel> timer_;
  std::vector<uint32_t> timer_texanims_;
  float timer_pos_[3] = {0, 17.65f, 0};
  int time_limit_ = 0;
  bool timer_up_ = false;
  std::vector<Player> players_;
  struct Magnify {
    Texture image;          // the fighter as the bubble's camera sees it (RGB565, the copy's format)
    bool on = false;
    int sx = 0, sy = 0;     // where the fighter is on the screen (pixels)
  };
  Magnify mag_[4];
  std::unique_ptr<HsdModel> lupe_;
  void draw_magnify(Canvas& c, const View3D& v, int port);
};

}  // namespace launcher
