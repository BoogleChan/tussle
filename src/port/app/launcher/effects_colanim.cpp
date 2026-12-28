// The fighters' colour animations, the picture's flash, KOs' effects and the camera's shakes, for
// the replay preview's EffectWorld (see effects.h, col_anim.h).
//   - ftcolanimlist.c: each fighter's two colour animations (Fighter::x408, x488), started by a hit
//     (ftCo_Damage.c's ftCo_8008DA4C: by the hit's element and how hard it is), by its script (event
//     46, 47) and by its body state (ftColl_8007B62C: event 26, invincibility's blink), stepped once a
//     frame (ftCo_800C0408) and spawning their effects as they go (a fire hit's flames);
//   - lb_0219.c: the picture's flash (LbBf.dat's colour animations) a hard hit starts
//     (ftCo_8008DB10);
//   - ft_0D31.c: a KO's blast at the blast zone (efSync 0x42B, coloured for the port), a star KO's
//     flight into the background and its twinkle (0x42D);
//   - Camera_RequestQuake's callers: hard hits that send a fighter flying, blast KOs, falls onto the
//     screen.
// SPDX-License-Identifier: GPL-2.0-or-later
#include <algorithm>
#include <cmath>
#include <cstring>

#include "effects.h"

namespace launcher {

namespace {
constexpr float kPi = 3.14159265358979f;
constexpr float kHalfPi = 1.57079632679490f;

float f32w(uint32_t u) { float f; std::memcpy(&f, &u, 4); return std::isfinite(f) ? f : 0.0f; }

// ftCommonData's settings these use (read from PlCo.dat when the effects load).
struct Settings {
  float scale_kb = 0.4f;                    // +0x154: knockback to its "scaled" size
  float level[3] = {10, 21, 32};            // +0x158..+0x160: the hit's level by scaled knockback
  float quake_medium = 50, quake_large = 70;   // +0x170, +0x174
  float flash_kb[5] = {160, 160, 160, 160, 160};   // +0x178..+0x188: normal, fire, electric, ice, dark
  int fall_total = 94;                      // FallCommon +0x524..+0x530: a fall onto the screen until its KO
  // The fall onto the screen (ftCommonData's FallCommon): frames waiting, coming, stuck and sliding
  // (+0x524..), where it comes from and to in the camera's space (+0x538, +0x544), the speed up and
  // toward the screen it slides off with (+0x550, +0x55C), its gravity and fastest fall (+0x554, +0x558).
  int fall_frames[4] = {1, 50, 3, 40};
  float fall_from[3] = {0.0f, 66.66f, -100.0f}, fall_to[3] = {0.0f, -15.0f, -50.0f};
  float fall_up = 1.0f, fall_gravity = 0.2f, fall_fastest = 1.7f, fall_near = -1.0f;
};
Settings g_settings;

int hit_level(float knockback) {
  const float k = knockback * g_settings.scale_kb;
  return k < g_settings.level[0] ? 0 : k < g_settings.level[1] ? 1 : k < g_settings.level[2] ? 2 : 3;
}

bool is_dead(int action) { return action >= 0 && action <= 10; }
}  // namespace

StarKo& star_ko() {
  static StarKo s;
  return s;
}

int32_t ko_frame(const replay::Frames& fr, int port, int follower, int32_t frame, int32_t* from) {
  const replay::FighterFrame* f = fr.at(port, follower, frame);
  if (!f || !is_dead(f->action)) return INT32_MIN;
  int32_t e = frame;
  for (int n = 0; n < 1200; ++n) {
    const replay::FighterFrame* p = fr.at(port, follower, e - 1);
    if (!p || !is_dead(p->action)) break;
    --e;
  }
  if (from) *from = e;
  const int a0 = fr.at(port, follower, e)->action;
  const StarKo& s = star_ko();
  if (a0 <= 3) return e;                                     // blast KOs: as they begin
  if (a0 == 4 || a0 == 5) return e + s.wait + s.travel;      // a star KO: its flight's end
  return e + g_settings.fall_total;                          // a fall onto the screen
}

bool star_ko_depth(const replay::Frames& fr, int port, int follower, int32_t frame, float* z) {
  if (z) *z = 0;
  const replay::FighterFrame* f = fr.at(port, follower, frame);
  if (!f || (f->action != 4 && f->action != 5)) return false;
  int32_t from = 0;
  const int32_t ko = ko_frame(fr, port, follower, frame, &from);
  const StarKo& s = star_ko();
  // ftCo_DeadUpStar_Anim: x504 frames still, then self_vel.z = x510 / x508 each frame.
  const int32_t moving = frame - from - s.wait + 1;
  if (z && moving > 0) *z = s.depth * (float)std::min(moving, s.travel) / (float)std::max(1, s.travel);
  return frame < ko;   // else gone (its twinkle shown), and still out there: its hair and capes swing on
}

// ftCo_DeadUpFall_Anim and _Phys, a frame at a time from the fall's first: it waits, comes from
// above the view to the screen over x528 frames, sticks for x52C (DeadUpFallHitCamera begins), then
// slides off with a speed of its own under the fall's gravity for x530, and is gone.
bool screen_ko_place(const replay::Frames& fr, int port, int follower, int32_t frame, float cam[3]) {
  const replay::FighterFrame* f = fr.at(port, follower, frame);
  if (!f || f->action < 6 || f->action > 10) return false;
  int32_t from = 0;
  const int32_t ko = ko_frame(fr, port, follower, frame, &from);
  const replay::FighterFrame* first = fr.at(port, follower, from);
  if (!first || first->action < 6 || frame >= ko) return false;
  const auto& s = g_settings;
  int state = 0, left = s.fall_frames[0];
  float t = 0.0f, rate = 0.0f, pos[3] = {s.fall_from[0], s.fall_from[1], s.fall_from[2]}, vel[3] = {0, 0, 0};
  for (int32_t g = from + 1; g <= frame; ++g) {
    bool changed = false;
    if (state == 1) t += rate;
    if (left) --left;
    if (left == 0) {
      changed = true;
      if (state == 0) { rate = 1.0f / (float)s.fall_frames[1]; t = rate; left = s.fall_frames[1]; state = 1; }
      else if (state == 1) { left = s.fall_frames[2]; state = 2; }
      else if (state == 2) { vel[1] = s.fall_up; vel[2] = s.fall_near; left = s.fall_frames[3]; state = 3; }
      else return false;
    }
    (void)changed;
    if (state == 1) for (int k = 0; k < 3; ++k) pos[k] = s.fall_from[k] + (s.fall_to[k] - s.fall_from[k]) * std::min(t, 1.0f);
    if (state == 3) {
      vel[1] = std::max(vel[1] - s.fall_gravity, -s.fall_fastest);
      for (int k = 0; k < 3; ++k) pos[k] += vel[k];
    }
  }
  std::memcpy(cam, pos, sizeof pos);
  return true;
}

// ---------------------------------------------------------------- loading

void EffectWorld::load_colanims(const FighterFiles& files) {
  fighter_col_ = ColAnimTable{};
  flash_col_ = ColAnimTable{};
  uint32_t root = 0, data = 0, table = 0, w = 0;
  if (common_.root_at(0, &root)) {
    if (common_.pointer(root + 0x18, &table)) {
      fighter_col_.archive = &common_;
      fighter_col_.table = table;
      fighter_col_.count = 0x80;
    }
    // The KO blast's colours (Fighter_804D650C / _804D6508), by colour index.
    uint32_t c1 = 0, c2 = 0;
    if (common_.pointer(root + 0x48, &c1) && common_.pointer(root + 0x4C, &c2)) {
      const uint8_t* a = common_.bytes(c1, 16);
      const uint8_t* b = common_.bytes(c2, 16);
      if (a && b)
        for (int i = 0; i < 4; ++i)
          for (int k = 0; k < 3; ++k) { ko_colors_[0][i][k] = a[4 * i + k]; ko_colors_[1][i][k] = b[4 * i + k]; }
    }
    if (common_.pointer(root, &data)) {
      auto f = [&](uint32_t at, float& out, float lo, float hi) { if (common_.u32(data + at, &w)) { const float v = f32w(w); if (v >= lo && v <= hi) out = v; } };
      auto i32 = [&](uint32_t at, int& out, int lo, int hi) { if (common_.u32(data + at, &w) && (int)w >= lo && (int)w <= hi) out = (int)w; };
      f(0x154, g_settings.scale_kb, 0.01f, 10.0f);
      for (int k = 0; k < 3; ++k) f(0x158 + 4 * (uint32_t)k, g_settings.level[k], 0.0f, 10000.0f);
      f(0x170, g_settings.quake_medium, 0.0f, 10000.0f);
      f(0x174, g_settings.quake_large, 0.0f, 10000.0f);
      for (int k = 0; k < 5; ++k) f(0x178 + 4 * (uint32_t)k, g_settings.flash_kb[k], 0.0f, 100000.0f);
      f(0x4F4, ko_scale_, 0.01f, 10.0f);
      StarKo& s = star_ko();
      i32(0x504, s.wait, 0, 600);
      i32(0x508, s.travel, 1, 600);
      i32(0x50C, s.hold, 0, 600);
      f(0x510, s.depth, -10000.0f, 10000.0f);
      int a = 1, b = 50, c = 3, d = 40;
      i32(0x524, a, 0, 600); i32(0x528, b, 0, 600); i32(0x52C, c, 0, 600); i32(0x530, d, 0, 600);
      g_settings.fall_total = a + b + c + d;
      g_settings.fall_frames[0] = a; g_settings.fall_frames[1] = std::max(1, b); g_settings.fall_frames[2] = c; g_settings.fall_frames[3] = d;
      for (int k = 0; k < 3; ++k) { f(0x538 + 4 * (uint32_t)k, g_settings.fall_from[k], -100000.0f, 100000.0f); f(0x544 + 4 * (uint32_t)k, g_settings.fall_to[k], -100000.0f, 100000.0f); }
      f(0x550, g_settings.fall_up, -1000.0f, 1000.0f);
      f(0x554, g_settings.fall_gravity, 0.0f, 1000.0f);
      f(0x558, g_settings.fall_fastest, 0.0f, 1000.0f);
      f(0x55C, g_settings.fall_near, -1000.0f, 1000.0f);
    }
  }
  // LbBf.dat: lbBgFlashColAnimData.
  std::vector<uint8_t> bytes;
  uint32_t t = 0;
  if (files.disc_file && files.disc_file("LbBf.dat", bytes) && lbbf_.load(std::move(bytes)) && lbbf_.root("lbBgFlashColAnimData", &t)) {
    flash_col_.archive = &lbbf_;
    flash_col_.table = t;
    flash_col_.count = 0x20;
  }
}

// ---------------------------------------------------------------- the fighters' colour animations

// ftCo_800BFFD0: entry `entry` on the colour animation its table entry's flag picks.
bool EffectWorld::start_colanim(int index, int entry, int frames) {
  if (index < 0 || (size_t)index >= tracks_.size() || !fighter_col_.loaded()) return false;
  uint8_t flag = 0;
  if (!fighter_col_.entry(entry, nullptr, nullptr, &flag)) return false;
  Track& t = tracks_[(size_t)index];
  // The game turns part 0x8D (a burning fighter's flames, in turn over ftData +0x54's five parts)
  // by a counter kept all match (x2220_b0); the preview, which rebuilds its world from a little
  // before the frame shown, starts it over with each colour animation, so a frame shows the same
  // flames however it was reached.
  if (!t.col[flag ? 1 : 0].start(fighter_col_, entry, frames)) return false;
  t.burn_part = 0;
  return true;
}

// A word of the fighter's special attributes (ftData +4).
static uint32_t special_attr(const FighterModel& fm, uint32_t offset) {
  const Archive& d = fm.data();
  uint32_t ft = 0, attrs = 0, w = 0;
  return d.root_at(0, &ft) && d.pointer(ft + 4, &attrs) && d.u32(attrs + offset, &w) ? w : 0;
}

// A move's charge, full or not on each frame of the match (ftSs, ftDk, ftSk, ftMt_SpecialNLoop_Anim; ftGw_SpecialLw's
// catches): counted from the actions, since the replay does not record it.
void EffectWorld::charge_frames(Track& t, int32_t last) {
  if (!frames_ || !frames_->ok) return;
  std::map<int, int>& count = t.charge_walk.count;   // by character: Sheik keeps hers while Zelda plays
  int& held = t.charge_walk.held;
  for (int32_t f = frames_->first + (int32_t)t.full.size(); f <= last; ++f) {
    const replay::FighterFrame* before = t.charge_walk.have ? &t.charge_walk.before : nullptr;
    const replay::FighterFrame* x = frames_->at(t.port, t.follower, f);
    uint8_t full = 0, charge = 0;
    if (x) {
      const int kind = x->character, a = x->action;
      const int p = before && before->character == kind ? before->action : -1;
      const bool began = p != a, wrapped = !began && x->action_frame < before->action_frame;
      if (kind == 13 || kind == 3 || kind == 7 || kind == 16 || kind == 24) {
        FighterModel* m = lookup_(t.port, t.follower, kind);
        int& n = count[kind];
        // Hit or grabbed while it charges or lets go: lost (the state's damage callback).
        const auto charging = [&](int s) {
          switch (kind) {
            case 13: return s == 343 || s == 344 || (s >= 346 && s <= 348);
            case 3: return ((s >= 369 && s <= 378) && s != 371 && s != 376) || s == 381 || s == 382;   // (and the Spinning Kong's)
            case 7: return (s >= 341 && s <= 348) && s != 343 && s != 347;
            case 16: return (s >= 341 && s <= 350) && s != 344 && s != 349;
            default: return false;
          }
        };
        if (a <= 0x0D) n = 0;
        else if (before && p >= 0 && charging(p) && !charging(a) && (x->percent > before->percent || (a >= 0xDF && a <= 0xE4))) n = 0;
        int most = 1;
        switch (kind) {
          case 13:
            most = m ? (int)f32w(special_attr(*m, 0x18)) : 7;
            if (began && a == 344) held = 0;
            else if (a == 344 || (began && a == 345 && p == 344)) { if (m && ++held > (int)special_attr(*m, 0x20)) { held = 0; ++n; } }
            if (!began && (a == 346 || a == 348)) n = 0;
            break;
          case 3:
            most = m ? (int)special_attr(*m, 0x2C) : 10;
            if (a == 370 || a == 375) { if (wrapped) ++n; }
            if (began && ((p == 370 && a == 14) || (p == 375 && a == 29))) n = most;   // the last swing goes straight to standing or falling
            if (!began && (a == 372 || a == 373 || a == 377 || a == 378)) n = 0;
            break;
          case 7:
            most = 6;
            if (began && (a == 341 || a == 345) && n == 0) n = 1;
            if ((a == 342 || a == 346) && wrapped) ++n;
            if (!began && (a == 344 || a == 348)) n = 0;
            break;
          case 16:
            if (began && (a == 343 || a == 348)) n = 1;
            if (!began && (a == 345 || a == 350)) n = 0;
            break;
          default:   // Mr. Game & Watch: three caught
            most = 3;
            if ((a == 376 || a == 379) && (began ? !(p == 376 || p == 379) : wrapped)) ++n;
            if (!began && (a == 377 || a == 380)) n = 0;
            break;
        }
        if (most > 0 && n >= most) { n = most; full = 1; }
        charge = (uint8_t)n;
      }
      t.charge_walk.have = true;
      t.charge_walk.before = *x;
    }
    t.full.push_back(full);
    t.charge.push_back(charge);
  }
}

bool EffectWorld::charge_full(const Track& t, int32_t frame) const {
  const int64_t i = frames_ ? (int64_t)frame - frames_->first : -1;
  return i >= 0 && (size_t)i < t.full.size() && t.full[(size_t)i] != 0;
}

// ftCo_800C0134: the flag one stops, and what is still due starts: a full charge's colours.
void EffectWorld::clear_flag_colanim(int index) {
  Track& t = tracks_[(size_t)index];
  t.col[1].clear();
  if (!charge_full(t, frame_)) return;
  const int kind = t.now.character;
  start_colanim(index, kind == 13 ? 53 : kind == 3 ? 57 : kind == 7 ? 86 : kind == 16 ? 92 : 5, 0);
}

// ftCo_800C0200: the animation `entry` belongs to stops (the own one starts what is still due).
void EffectWorld::reset_colanim(int index, int entry) {
  if (index < 0 || (size_t)index >= tracks_.size() || !fighter_col_.loaded()) return;
  uint8_t flag = 0;
  if (!fighter_col_.entry(entry, nullptr, nullptr, &flag)) return;
  Track& t = tracks_[(size_t)index];
  if (flag) clear_flag_colanim(index);
  else t.col[0].clear();
  // resetColAnimX408: invincibility from a timer (coming back, an item) blinks on.
  if (!flag && t.present && t.timed) start_colanim(index, 9, 0);
}

// ftCo_800C0408, once a frame: both animations a step, their effects spawned (the own one's and,
// while it is idle, the other's; ft_800BFF34), ended ones cleared and what is due started again and
// stepped in its turn.
void EffectWorld::step_colanims(int index) {
  Track& t = tracks_[(size_t)index];
  if (!fighter_col_.loaded()) return;
  const replay::FighterFrame* f = frames_ ? frames_->at(t.port, t.follower, frame_) : nullptr;
  if (!f) return;
  // Invincibility from a timer run out (ftColl_8007B6EC): its blink stops.
  if (!t.timed && t.col[0].index() == 9) t.col[0].clear();
  auto extra_for = [&](bool spawn) {
    return [this, index, spawn](int op, uint32_t at) -> int {
      Track& tr = tracks_[(size_t)index];
      switch (op) {
        case 0x15: {   // ftAction_80071028: an effect on the fighter (not while it is hidden)
          if (!spawn || tr.invisible) return 5;
          uint32_t w[5] = {};
          for (int k = 0; k < 5; ++k) common_.u32(at + 4u * (uint32_t)k, &w[k]);
          fighter_event(index, 10, w, true);
          return 5;
        }
        case 0x16: {   // ftAction_80071B50: a sound
          uint32_t w[3] = {};
          for (int k = 0; k < 3; ++k) common_.u32(at + 4u * (uint32_t)k, &w[k]);
          if (sounds_on_) script_sound(index, 17, w);
          return 3;
        }
        case 0x17: return 1;   // ftCo_800C8B60
        default: return 0;
      }
    };
  };
  auto flash = [this](int kind, int frames) { start_flash(kind, frames); };
  if (t.col[0].playing() || t.col[0].index() != 0) {
    for (int n = 0; n < 4 && t.col[0].step(fighter_col_, extra_for(true), flash); ++n) reset_colanim(index, t.col[0].index());
  }
  if (t.col[1].playing() || t.col[1].index() != 0) {
    const bool own_idle = t.col[0].index() == 0;
    for (int n = 0; n < 4 && t.col[1].step(fighter_col_, extra_for(own_idle), flash); ++n) clear_flag_colanim(index);
  }
}

// ftCo_8008DA4C / ftCo_8008DB10: a hit's colour animation on who it hit (by its element and level)
// and, a hard one, the picture's flash.
void EffectWorld::hit_colanim(const HitEvent& h) {
  if (h.damage <= 0) return;
  int index = -1;
  for (size_t i = 0; i < tracks_.size(); ++i)
    if (tracks_[i].port == h.port && tracks_[i].follower == h.follower) index = (int)i;
  const int level = hit_level(h.knockback);
  int entry = 4, flash_kind = 2, flash_at = 0;
  switch (h.element) {
    case 1: entry = 11 + level; flash_kind = 3; flash_at = 1; break;   // fire
    case 2: entry = 15 + level; flash_kind = 4; flash_at = 2; break;   // electric
    case 5: entry = 31 + level; flash_kind = 5; flash_at = 3; break;   // ice
    case 13: entry = 35 + level; flash_kind = 6; flash_at = 4; break;  // dark
    default: break;
  }
  // Held, and hurt without being put in CaptureDamage: damage alone, no flash.
  if (frames_) {
    const replay::FighterFrame* b = frames_->at(h.port, h.follower, h.frame - 1);
    const replay::FighterFrame* n = frames_->at(h.port, h.follower, h.frame);
    if (b && n && n->action == b->action && (n->action == 0xE0 || n->action == 0xE3) && n->action_frame > b->action_frame) return;
    if (n && n->action >= 0x113 && n->action <= 0x115) return;   // seized by a Falcon Dive
    // Already flying from a hit and not sent off anew (the lasers fired after a throw): damage alone, no flash
    // (the game's own effects: none of 98 such hits in 76 matches had one).
    if (b && n && n->action == b->action && n->action >= 0x4B && n->action <= 0x5B && n->action_frame > b->action_frame) return;
  }
  if (index >= 0 && start_colanim(index, entry, 0)) {
    step_colanims(index);   // ftCo_8008E9D0: stepped at once
    // Let go by a thrower whose turn comes first in the frame: its own step this frame is still to come.
    const replay::FighterFrame* was = frames_ ? frames_->at(h.port, h.follower, h.frame - 1) : nullptr;
    const replay::FighterFrame* now = frames_ ? frames_->at(h.port, h.follower, h.frame) : nullptr;
    if (was && now && was->action >= 0xEF && was->action <= 0xF3 && now->action != was->action && h.attacker >= 0 && h.attacker < h.port) step_colanims(index);
  }
  if (h.knockback > g_settings.flash_kb[flash_at]) start_flash(flash_kind, 0);
}

bool EffectWorld::color_overlay(int port, int follower, ColorOverlay3D& out) const {
  out = ColorOverlay3D{};
  if (!live_ready()) return false;
  for (const Track& t : tracks_) {
    if (t.port != port || t.follower != follower) continue;
    // ftCo_800C0658: the own animation while it plays, the other otherwise.
    const ColAnim& c = t.col[0].index() != 0 ? t.col[0] : t.col[1];
    if (!c.color_on && !c.light_on) return false;
    out.color = c.color_on;
    std::memcpy(out.rgba, c.color, 4);
    out.light = c.light_on;
    out.light_alpha = c.light_alpha;
    std::memcpy(out.light_rgba, c.light, 4);
    // ftCo_8009F5AC: the light turned by the animation's angles, x by the way the fighter faces.
    const float yz = c.light_rot_yz * kPi / 180.0f;
    const float x = c.light_rot_x * kPi / 180.0f * (t.now.facing < 0 ? -1.0f : 1.0f);
    out.light_from[1] = -std::sin(-yz);
    const float zc = std::cos(-yz);
    out.light_from[0] = zc * std::sin(x);
    out.light_from[2] = zc * std::cos(x);
    return true;
  }
  return false;
}

// ---------------------------------------------------------------- the picture's flash

void EffectWorld::start_flash(int kind, int frames) {
  if (flash_col_.loaded()) flash_.start(flash_col_, kind, frames);
}

// mu_player_color_shield's (shim/mu_lobby_match.c), and spawnDeadEffect's second colour for a KO's blast.
void EffectWorld::set_player_color(int port, int rgb) {
  if (port < 0 || port > 3 || rgb < 0) return;   // (load() put the ports' own back)
  int c[3] = {rgb >> 16 & 0xFF, rgb >> 8 & 0xFF, rgb & 0xFF};
  const int m = std::max({c[0], c[1], c[2]});
  if (m < 160) for (int& v : c) v = 255 - (255 - v) * (255 - 160) / (255 - m);
  for (int k = 0; k < 3; ++k) {
    shield_colors_[port][k] = ko_colors_[0][port][k] = (uint8_t)c[k];
    ko_colors_[1][port][k] = (uint8_t)(255 - (255 - c[k]) * 3 / 10);
  }
}

bool EffectWorld::flash(uint8_t rgba[4]) const {
  if (!flash_on_ || !live_ready()) return false;
  std::memcpy(rgba, flash_rgba_, 4);
  // fn_8001FEC4 draws the colour as a 640x480 quad blended by its alpha, which LbBf.dat's hard-hit
  // flash starts at 12 and fades out over 12 frames. Measured on the game's own picture (open sky
  // before and during a hard hit, Pokemon Stadium) the flash shows about 2.5 times that strong
  // (0.118 of the way to white, the same 12-frame fade); the path between the quad's vertex colour
  // and the blend (HSD_SetupRenderMode(0x68000002)'s channel and TEV set-up) is not ported, so the
  // measured strength is used.
  constexpr float kMeasured = 2.5f;
  rgba[3] = (uint8_t)std::min(255.0f, std::round((float)rgba[3] * kMeasured));
  return rgba[3] != 0;
}

// ---------------------------------------------------------------- KOs

void EffectWorld::step_kos(int index) {
  Track& t = tracks_[(size_t)index];
  t.invisible = false;
  if (!frames_) return;
  const replay::FighterFrame* f = frames_->at(t.port, t.follower, frame_);
  // Inside Kirby's mouth (CaptureWaitKirby: ftCo_800BD620 sets Fighter invisible).
  if (f && f->action == 289) { t.invisible = true; return; }
  if (!f || !is_dead(f->action)) return;
  int32_t from = 0;
  const int32_t ko = ko_frame(*frames_, t.port, t.follower, frame_, &from);
  const int a0 = frames_->at(t.port, t.follower, from)->action;
  if (a0 <= 3) {
    t.invisible = true;
    if (frame_ == from && t.follower == 0) {
      // spawnDeadEffect: the blast, at the fighter kept inside the zone along the edge it crossed,
      // pointing back in, the size of ftCommonData +0x4F4, in the port's colours.
      float pos[3] = {f->x, f->y, 0.0f}, angle = 0.0f;
      switch (a0) {
        case 0: angle = 0.0f; pos[0] = std::clamp(pos[0], blast_[0], blast_[1]); break;      // DeadDown
        case 1: angle = -kHalfPi; pos[1] = std::clamp(pos[1], blast_[3], blast_[2]); break;  // DeadLeft
        case 2: angle = kHalfPi; pos[1] = std::clamp(pos[1], blast_[3], blast_[2]); break;   // DeadRight
        default: angle = kPi; pos[0] = std::clamp(pos[0], blast_[0], blast_[1]); break;      // DeadUp
      }
      const float port = (float)(t.port & 3);
      ef_sync(0x42B, -1, -1, pos, &angle, &port);
    }
    return;
  }
  if (a0 == 4 || a0 == 5) {
    if (frame_ >= ko) t.invisible = true;
    if (frame_ == ko) {   // the twinkle where it went (efAsync 0x42D at cur_pos)
      const float pos[3] = {f->x, f->y, star_ko().depth};
      ef_sync(0x42D, -1, -1, pos, nullptr, nullptr);
    }
    return;
  }
  if (frame_ >= ko) t.invisible = true;
}

// ---------------------------------------------------------------- the camera's shakes

std::vector<std::pair<int32_t, int>> EffectWorld::quakes() {
  std::vector<std::pair<int32_t, int>> out;
  QuakeWalk walk;
  use();
  match_gusts().clear();
  if (frames_) quakes(frames_->first, frames_->last, walk, out);
  return out;
}

// ftCo_8008DCE0: a hit that sends its victim flying (DamageFlyHi 87 to DamageFlyRoll 91), or strikes it as it lies there and
// lifts it off the floor (DownDamageU 185, DownDamageD 193), shakes it by how hard it is. A throw's always does, however
// weak: it picks the flight itself. The lasers after Fox's and Falco's throws send no one off anew.
void EffectWorld::hit_quakes(const Track& t, const replay::FighterFrame& was, const replay::FighterFrame& now, int32_t f, std::vector<std::pair<int32_t, int>>& out) {
  const int a = now.action, b = was.action;
  const bool thrown = b >= 0xEF && b <= 0xF3, held = thrown || (b >= 0x10A && b <= 0x125);   // (or in a special's grip)
  auto size_of = [](float stun) { return stun >= g_settings.quake_large ? 3 : stun >= g_settings.quake_medium ? 2 : 1; };
  // It met the floor in tumble as it was struck there: its bounce shook too, though the replay shows only the blow.
  const bool floored = a == 185 || a == 193;
  if (((b >= 87 && b <= 91) || b == 38) && (floored || (now.hitlag > was.hitlag && struck_on_landing(was, now)))) out.push_back({f, 3});
  // Let go of and seized again at once (by the other Ice Climber): the throw is over in between.
  if (thrown && a >= 0xDF && a <= 0xE8 && now.percent > was.percent) { out.push_back({f - 1, 1}); return; }
  if (thrown && a != b && !(a >= 0xEF && a <= 0xF3)) {
    // A throw lets go early in the frame: a frame sooner than a blow. Struck at once as well (by its thrower's own
    // laser, by the other Ice Climber), the replay shows only what the blow left.
    const bool struck = now.hitlag > 0.0f && now.action_frame < 2.0f;
    if (struck) {
      const float stun = throw_release(t, was, f);
      if (stun >= 0.0f) out.push_back({f - 1, size_of(stun)});
      // (A laser sends no one off anew: only a blow whose striker stops with it.)
      bool blow = stun < 0.0f;
      for (const Track& o : tracks_) {
        const replay::FighterFrame *x = o.port == t.port ? nullptr : frames_->at(o.port, o.follower, f), *y = x ? frames_->at(o.port, o.follower, f - 1) : nullptr;
        if (x && y && x->hitlag > y->hitlag) blow = true;
      }
      if (!blow) return;
    } else if (a == 183 || a == 191 || (a >= 199 && a <= 204)) {   // thrown right into the floor: it bounces or techs in the same frame
      out.push_back({f - 1, size_of(now.hitstun)});
      return;
    }
  }
  if (!((a >= 87 && a <= 91) || floored) || !now.airborne) return;
  // (A tumble's animation goes round; a laser that sends no one off anew leaves it going on.)
  if (a == b && now.hitstun <= was.hitstun && (now.hitlag <= was.hitlag || now.action_frame > was.action_frame)) return;
  // Ice picks the flight straight up for a hit a level below too.
  if (a == 90 && !held)
    for (const HitEvent& h : hits_)
      if (h.frame == f && h.port == t.port && h.follower == t.follower && h.element == 5 && hit_level(h.knockback) < 3) return;
  // (Its hitstun has counted a frame already where its animation has.)
  const float stun = now.hitstun + (now.action_frame >= 2.0f ? 1.0f : 0.0f);
  const bool struck = now.hitlag > 0.0f && now.action_frame < 2.0f;
  out.push_back({held && !struck ? f - 1 : f, size_of(stun)});
}

void EffectWorld::quakes(int32_t from_frame, int32_t to_frame, QuakeWalk& walk, std::vector<std::pair<int32_t, int>>& out) {
  walk.fighters.resize(tracks_.size());
  script_quakes(from_frame, to_frame, walk, out);
  item_quakes(from_frame, to_frame, walk, out);
  stage_gusts(from_frame, to_frame);
  // processDeath (a blast KO) and a fall onto the screen (as it hits, and at its KO): large.
  if (frames_) {
    for (size_t i = 0; i < tracks_.size(); ++i) {
      const Track& t = tracks_[i];
      int &prev = walk.fighters[i].action, &breath = walk.fighters[i].breath;
      for (int32_t f = from_frame; f <= to_frame; ++f) {
        const replay::FighterFrame* x = frames_->at(t.port, t.follower, f);
        if (!x) continue;
        const int a = x->action;
        const replay::FighterFrame* p = f > frames_->first ? frames_->at(t.port, t.follower, f - 1) : nullptr;
        if (p && p->character == x->character) hit_quakes(t, *p, *x, f, out);
        // A broken shield's fall ends (ShieldBreakDownU, ShieldBreakDownD): as a bounce off the floor.
        if ((a == 207 || a == 208) && (prev == 205 || prev == 206)) out.push_back({f, 3});
        // Bowser breathing fire (ftKp_SpecialN_Anim): small, as it starts and every attributes +0x20 frames.
        if (x->character == 5 && (a == 342 || a == 345)) {
          if (prev != 342 && prev != 345) breath = 0;
          else {
            FighterModel* m = lookup_ ? lookup_(t.port, t.follower, 5) : nullptr;
            const int every = m ? (int)special_attr(*m, 0x20) : 0;
            if (breath == 0) out.push_back({f - 1, 1});   // (early in the frame)
            if (every > 0) breath = (breath + 1) % every;
          }
        }
        if (a != prev) {
          // Bouncing off a wall or a ceiling (FlyReflect, DownReflect): small.
          if (a == 247 || a == 248 || a == 335) out.push_back({f, 1});
          if (a <= 3 && !is_dead(prev)) out.push_back({f, 3});
          // Bouncing off the floor in tumble (DownBoundU 0xB7, DownBoundD 0xBF): large. Every such
          // landing shook the game's camera in the state log (its caller is not in the decomp yet).
          if ((a == 0xB7 || a == 0xBF) && prev != 0xB7 && prev != 0xBF && prev >= 0) out.push_back({f, 3});
          if ((a == 7 || a == 8 || a == 10) && !(prev == 7 || prev == 8 || prev == 10)) {
            // (Both from ftCo_DeadUpFall_Anim, early in the frame: a frame sooner than the others.)
            out.push_back({f - 1, 3});
            int32_t from = 0;
            const int32_t ko = ko_frame(*frames_, t.port, t.follower, f, &from);
            if (ko != INT32_MIN) out.push_back({ko - 1, 3});
          }
        }
        prev = a;
      }
    }
  }
  std::stable_sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
}

}  // namespace launcher
