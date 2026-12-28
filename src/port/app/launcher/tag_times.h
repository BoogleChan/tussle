// When the game shows a player's P1-P4 tag over the fighter (if/ifnametag.c's fn_802FCC44), worked out from a replay:
// through the countdown, then whenever Fighter::x209A has counted down to 1 (ftLib_80086F4C).
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cmath>
#include <cstdint>

#include "effects.h"
#include "match_camera.h"
#include "replay_library.h"

namespace launcher {

// ftCommonData's settings for it (PlCo.dat).
struct TagSettings {
  int still = 50;            // +0x5F0: frames of standing or crouching still before it comes
  int hit = 4;               // +0x5EC: the same after a hard hit
  float hard = 3.0f;         // +0x5E8: a hit this fast is one: its speed the knockback times kb_speed (+0x100),
  float kb_speed = 0.03f, kb_stun = 0.4f;   // its hitstun the knockback times kb_stun (+0x154), a whole number
};

// One player's tag, a frame at a time from the match's first (each once, in order).
class TagTimer {
public:
  // Whether it is up at frame `f`.
  bool step(const replay::Frames& frames, int port, int32_t f, const TagSettings& s) {
    if (order_ < 0) { order_ = 0; for (int p = 0; p < port; ++p) order_ += frames.at(p, 0, frames.first) != nullptr; }
    const replay::FighterFrame* now = frames.at(port, 0, f);
    if (!now) { was_ = replay::FighterFrame{}; timer_ = 0; return false; }
    const bool had = was_.have;
    // It counts while the fighter moves: not in hitlag, nor before GO (Fighter_procUpdate).
    if (timer_ > 1 && f >= kGo && !(had && was_.hitlag > 1.0f)) --timer_;
    const int a = now->action, b = had ? (int)was_.action : -1;
    const bool hurt = (a >= 75 && a <= 91) || a == 185 || a == 193;   // (or as it lies on the floor)
    // Hit once more, into the same action. (Fox's laser on the one he has thrown leaves it going on.)
    const bool again = had && hurt && (now->hitstun > was_.hitstun || (now->hitlag > was_.hitlag && !(now->hitstun < was_.hitstun && now->action_frame > was_.action_frame)));
    if (a != b || again) enter(*now, b, hurt, s, frames.teams);
    was_ = *now;
    was_.have = true;
    if (now->stocks == 0) return false;
    // In the countdown, from when each has come in (five frames after the one before) to GO (fn_8016B7B4, fn_8016B7F8).
    if (f >= kFirst + 5 * order_ && f < kGo) return true;
    return timer_ == 1 && !(a >= 4 && a <= 9 && f >= ko_frame(frames, port, 0, f));   // (gone as its star twinkles)
  }

private:
  static constexpr int32_t kFirst = -118, kGo = -39;

  // An action begins (Fighter_ChangeMotionState), after `b`.
  void enter(const replay::FighterFrame& now, int b, bool hurt, const TagSettings& s, bool teams) {
    const int a = now.action;
    const bool keeps =                                             // entered with Ft_MF_SkipNametagVis
        a == 13 || a == 253 ||                                     // waiting on the platform, on the ledge
        a == 27 || a == 28 ||                                      // a jump in the air, and Kirby's and Jigglypuff's
        ((now.character == 4 || now.character == 15) && a >= 341 && a <= 345) ||
        a == 38 || a == 183 || a == 191 || a == 184 || a == 192 || // tumbling, landing on the floor, lying there
        a == 247 || a == 248 ||                                    // off a wall or a ceiling
        (a == 40 && b == 39);                                      // down in the crouch
    if (!keeps) timer_ = 0;
    if (a == 14 || a == 39 || a == 252 || (a == 40 && b != 39)) timer_ = s.still;
    // Hit (ftCo_8008DCE0). (By some, the first frame has counted already: its animation is a frame on.)
    if (hurt) {
      const int counted = now.action_frame >= 2.0f ? 1 : 0, stun = (int)now.hitstun + counted;
      const float per = s.kb_speed / s.kb_stun, speed = std::sqrt(now.kb_vx * now.kb_vx + now.kb_vy * now.kb_vy);
      bool hard = (float)(stun + 1) * per > s.hard + 0.01f;
      // Softened in the air (ftCo_Damage_CheckAirMotion: +0x190, 0.95 of it): the speed is less than the hitstun says.
      if (hard && now.hitlag > 0.0f && speed < (float)stun * per * 0.975f && speed > (float)stun * per * 0.945f) hard = speed >= s.hard;
      if (hard) timer_ = s.hit - counted;
    }
    // At once: in Yoshi's egg, spat out by Kirby (hidden then, and outside team battles Slippi hides the tag with the
    // fighter: mu_nametag_hidden), flying off as a star or onto the screen, coming back.
    if (((a == 277 || a == 290 || a == 291) && teams) || a == 4 || a == 5 || a == 6 || a == 9 || a == 12) timer_ = 1;
  }

  int timer_ = 0, order_ = -1;
  replay::FighterFrame was_;
};

// Where the tag is on the game's 640x480 screen: 2.5 under `height` (FighterModel::name_tag_height) over the fighter's
// place, by the match's camera (Player_LoadPlayerCoords, lbVector_WorldToScreen). The game moves the tag before both: the
// one shown at `at_frame` is where the frame before has it. False behind the camera.
inline bool tag_place(const replay::Frames& frames, int port, int32_t at_frame, float height, float camera_top, const std::vector<MatchCamera::View>& views, float& x, float& y) {
  int32_t frame = std::max(frames.first, at_frame - 1);
  if ((size_t)(frame - frames.first) >= views.size()) return false;
  const MatchCamera::View& cv = views[(size_t)(frame - frames.first)];
  const replay::FighterFrame *f = frames.at(port, 0, frame), *now = frames.at(port, 0, at_frame);
  if (!now) return false;
  float fall = 0.0f, middle = 0.0f;
  if (!f || (now->action == 0x0C && f->action != 0x0C)) {   // put on its platform before the tags move
    f = now;
    frame = at_frame;
    if (now->action == 0x0C) fall = now->y - camera_top;   // (at the camera's top, not a step down yet: MatchCamera::top)
    // Popo comes in the middle of it, and steps aside for Nana after.
    if (const replay::FighterFrame* nana = frames.at(port, 1, at_frame); nana && nana->action == 0x0C) middle = 0.5f * (nana->x - now->x);
  }
  float z = f->z, p[3];
  if (f->action == 4 || f->action == 5) star_ko_depth(frames, port, 0, frame, &z);
  const float at[3] = {f->x + middle, f->y - fall + height - 2.5f, z};
  View3D::look_at(cv.eye, cv.interest).apply(at, p);
  if (p[2] > -0.001f) return false;
  const float t = std::tan(cv.fov * 0.5f * 3.14159265f / 180.0f);
  x = 320.0f + p[0] / (-p[2] * t * MatchCamera::kAspect) * 320.0f;
  y = 240.0f - p[1] / (-p[2] * t) * 240.0f;
  return std::fabs(x) < 100000.0f && std::fabs(y) < 100000.0f;
}

}  // namespace launcher
