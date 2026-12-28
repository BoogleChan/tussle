// What a match plays as it goes (EffectWorld::sounds): the sounds the fighters' and items' scripts ask for, and those
// the game's own code plays: hits, shields, jumps, techs, falls, KOs, the crowd, the countdown. Which sounds they are
// comes from the same places as the game's: the scripts, the characters' lists of voices (ftData +0x4C), the hit
// sounds' table, what the stage's floors are made of. `match_sounds` (runtime/hle) plays them.
//
// Checked against the game's own (tests/state_compare/draws/sound_starts.py). Where the game picks one of several at
// random, one is picked here by the frame, so that a replay sounds the same each time it is played.
// SPDX-License-Identifier: GPL-2.0-or-later
#include <algorithm>
#include <cmath>
#include <cstring>

#include "effects.h"
#include "fighter_script.h"
#include "match_camera.h"

namespace launcher {
namespace {
constexpr int kNone = 0x83D60, kStop = 0x83D61;   // lbaudio_ax.c: no sound, and "stop this track's"
// ft_0881.c's tracks, a pair a port (its leader, its follower): by what asks.
enum Track0 : int { kFree = 0, kVoice = 0x1E, kVoice2 = 0x2A, kMove = 0x36, kHold = 0x42, kDizzy = 0x4E, kCount = 0x5A, kIce = 0x72 };
// FtSFX, a character's own (ftData +0x4C).
enum Own : uint32_t { kSmash = 0, kOwnLost = 4, kOwnLost2 = 8, kOwnKo = 0xC, kOwnJump = 0x10, kOwnAir = 0x14, kOwnEdge = 0x18, kOwnHurt = 0x1C, kOwnFar = 0x20,
                      kOwnTech = 0x24, kOwnLedge = 0x28, kOwnHeavy = 0x2C, kOwnGrab = 0x30 };
bool in(int a, int lo, int hi) { return a >= lo && a <= hi; }
bool dead(int a) { return a <= 0x0A; }
float f32_of(uint32_t u) { float f; std::memcpy(&f, &u, 4); return std::isfinite(f) ? f : 0.0f; }
uint32_t mixed(uint32_t v) { v ^= v >> 16; v *= 0x45D9F3Bu; v ^= v >> 16; return v; }
}  // namespace

// ---------------------------------------------------------------- asking

void EffectWorld::take_dice() {
  const size_t k = (size_t)(frame_ - (frames_ ? frames_->first : 0));
  dice_on_ = frames_ && frames_->has_seeds && frame_ >= frames_->first && k < frames_->seeds.size();
  if (dice_on_) dice_ = frames_->seeds[k];
}
int EffectWorld::sound_pick(int n) {
  if (dice_on_ && n > 0) return (int)((uint32_t)n * roll() >> 16);   // HSD_Randi
  return n > 1 ? (int)(mixed(frame_seed(frame_ - first_) + 0x9E3779B9u * ++sound_draws_) % (uint32_t)n) : 0;
}

void EffectWorld::sound(int id, int track, int channel, int volume, int pan, uint32_t key) {
  if (!sounds_on_ || id == kNone || id < 0) return;
  SoundEvent e;
  e.frame = frame_; e.id = id; e.track = track; e.channel = channel; e.key = key;
  e.volume = std::min(255, volume * 2);
  e.pan = std::min(255, pan * 2);
  if (id == kStop && !track && !key) return;
  sounds_.push_back(e);
}

// ft_80087D0C, as far as a replay goes: the Ice Climbers' other pair of voices, by their colours.
int EffectWorld::fighter_sound_id(const Track& t, int id) {
  if ((t.now.character == 10 || t.now.character == 11) && lookup_)
    if (FighterModel* m = lookup_(t.port, t.follower, t.now.character)) {
      const bool other = m->costume_index() >= 2;
      if (other && in(id, 0x1FBFD, 0x1FC62)) return id + 0x66;
      if (!other && in(id, 0x1FC63, 0x1FCC8)) return id - 0x66;
    }
  return id;
}

// ftAction_80071B50's ways of asking (`how`): on their own, or on one of the fighter's tracks, each holding one sound.
void EffectWorld::fighter_sound(const Track& t, int how, int id, int volume, int pan) {
  if (id == kNone) return;
  const int own = t.port * 2 + t.follower;
  static constexpr int kTracks[7] = {kFree, kMove, kVoice, kHold, kDizzy, kCount, kVoice2};
  static constexpr int kStops[6] = {kMove, kVoice, kHold, kDizzy, kCount, kVoice2};   // from 10 on
  if (how >= 10 && how <= 15) { sound(kStop, kStops[how - 10] + own); return; }
  if (how < 0 || how > 6) return;
  if (id == kStop) { if (how) sound(kStop, kTracks[how] + own); return; }
  id = fighter_sound_id(t, id);
  if (how == 2 || how == 6) sound(kStop, (how == 2 ? kVoice2 : kVoice) + own);   // (a voice has the fighter's one mouth)
  sound(id, how ? kTracks[how] + own : 0, 7, volume, pan);
  // ft_PlaySFX: the steps' and swings' pitch is a little off, by up to a semitone either way.
  if (how == 0 && id >= 332 && id <= 370 && !sounds_.empty()) sounds_.back().pitch = sound_pick(200) - 100;
}

int EffectWorld::own_sound(const Track& t, uint32_t which) {
  FighterModel* m = lookup_ ? lookup_(t.port, t.follower, t.now.character) : nullptr;
  if (!m) return kNone;
  const Archive& d = m->data();
  uint32_t ft = 0, list = 0, id = 0;
  if (!d.root_at(0, &ft) || !d.pointer(ft + 0x4C, &list)) return kNone;
  if (which == kSmash || which == kOwnHurt || which == kOwnFar) {   // FtSFXArr: how many, and which (one at random)
    uint32_t arr = 0, n = 0, ids = 0;
    if (!d.pointer(list + which, &arr) || !arr) return kNone;
    if (d.u32(arr, &n) && n > 0 && n < 64 && d.pointer(arr + 4, &ids) && d.u32(ids + 4u * (uint32_t)sound_pick((int)n), &id)) return (int)id;
    return kNone;
  }
  return d.u32(list + which, &id) ? (int)id : kNone;
}

// What the floor stood on sounds like (ft_80084A80; `what` 0 a step, 1 a landing, 2 a fall on it): its own sounds in
// `ids`; `common` whether the usual one plays too.
bool EffectWorld::floor_sound(const Track& t, int what, int ids[4], bool* common) const {
  *common = true;
  for (int k = 0; k < 4; ++k) ids[k] = -1;
  if (t.now.airborne || ground_kind_ < 0 || t.now.ground < 0 || (size_t)t.now.ground >= floor_material_.size()) return false;
  const uint32_t material = floor_material_[(size_t)t.now.ground];
  uint32_t list = 0, entry = 0, w = 0;
  if (material >= 20 || !dol_word(0x803BF248u + 8u * (uint32_t)ground_kind_ + 4, &list) || !dol_word(list + 4 * material, &entry)) return false;
  const uint32_t at = entry + (what == 0 ? 0x4u : what == 1 ? 0x20u : 0x3Cu);
  for (uint32_t k = 0; k < 4; ++k) if (dol_word(at + 4 * k, &w)) ids[k] = (int)w;
  if (ids[0] != -1 && dol_word(at + 0x10, &w)) *common = w != 0;
  return true;
}

// ---------------------------------------------------------------- the scripts

void EffectWorld::script_sound(int index, int op, const uint32_t* w) {
  const Track& t = tracks_[(size_t)index];
  const auto one = [&](int id) { fighter_sound(t, (int)(w[0] >> 18 & 0xFF), id, (int)(w[2] >> 8 & 0xFF), (int)(w[2] & 0xFF)); };
  int ids[4];
  bool common = true;
  switch (op) {
    case 17: one((int)w[1]); break;
    case 18: fighter_sound(t, 2, own_sound(t, kSmash)); break;   // ftAction_80071CCC: a smash attack's shout
    case 38: {   // one of up to six
      const int n = std::clamp((int)(w[0] & 0x3F), 1, 6);
      fighter_sound(t, (int)(w[0] >> 6 & 0xF), (int)w[1 + sound_pick(n)], (int)(w[0] >> 18 & 0xFF), (int)(w[0] >> 10 & 0xFF));
      break;
    }
    case 39: {   // ftAction_80072320: one heard from where the fighter is; its tracks as above
      const int how = (int)(w[0] >> 16 & 0x3FF);
      if (how <= 6) fighter_sound(t, how, (int)w[1]);
      break;
    }
    case 54:   // ftAction_80072CD8: a step
      if (floor_sound(t, 0, ids, &common) && ids[0] != -1) one(ids[0]);
      if (common) one((int)w[1]);
      break;
    case 55: {   // ftAction_80072E4C: a landing
      const bool quiet = w[0] >> 16 & 1;
      if (floor_sound(t, 1, ids, &common) && ids[0] != -1 && !quiet) one(ids[0]);
      if (common) { fighter_sound(t, 0, 0x46); if (!quiet) one((int)w[1]); }
      break;
    }
    default: break;
  }
}

// ---------------------------------------------------------------- the fighters' own code

// Fighter_ChangeMotionState without Ft_MF_KeepSfx: what the old action was holding stops.
void EffectWorld::action_sounds_stop(int index) {
  const Track& t = tracks_[(size_t)index];
  for (const int k : {kHold, kDizzy, kVoice2}) sound(kStop, k + t.port * 2 + t.follower);
}

namespace {
// The up (and down) specials whose own code catches the ledge (ftCliffCommon_80081370, called for them by both the
// special and the shared ledge check): the catch is heard twice.
bool catches_twice(int kind, int action) {
  switch (kind) {
    case 2: case 25: return action == 0x162;                 // Captain Falcon, Ganondorf
    case 3: return action == 0x17E;                          // Donkey Kong
    case 4: return action == 0x186;                          // Kirby
    case 5: return action == 0x168 || action == 0x16A;       // Bowser
    case 8: return action == 0x16E;                          // Ness
    case 13: return action == 0x162;                         // Samus
    case 14: return action == 0x170;                         // Yoshi
    case 24: return action == 0x176;                         // Mr. Game & Watch
    default: return false;
  }
}
}  // namespace

void EffectWorld::fighter_sounds(int index, bool changed, const replay::FighterFrame* was) {
  Track& t = tracks_[(size_t)index];
  const replay::FighterFrame& f = t.now;
  const int a = f.action, b = was ? was->action : -1;
  const auto play = [&](int id) { fighter_sound(t, 0, id); };
  const auto voice = [&](uint32_t which) { fighter_sound(t, 2, own_sound(t, which)); };
  t.act_age = changed ? 0 : t.act_age + 1;
  if (t.hurt) {   // ftCo_80090718: the frame after the hit
    play(t.hurt == 2 ? 0x4F : 0x50);
    voice(t.hurt == 2 ? kOwnFar : kOwnHurt);
    t.hurt = 0;
  }
  if (changed && was) {
    // What it did and was already past within the frame: a jump become an attack or an air dodge, a shield struck as it rose.
    const bool hurt = in(a, 0x4B, 0x5B) || in(a, 0xDF, 0xF3);
    if (in(b, 0x19, 0x22) && a == 0x2B) passed_action(index, 0xEC);   // (only an air dodge ends so)
    if (b == 0x18 && a != 0x19 && a != 0x1A && !hurt && !dead(a) && (f.airborne || a == 0x2B)) {
      passed_action(index, 0x19);
      voice(kOwnJump);
      if (a == 0x2B) passed_action(index, 0xEC);   // (and the air dodge it landed from)
    }
    if (was->airborne && (in(a, 0xDF, 0xE8) || (in(a, 0x4B, 0x5B) && on_floor(f)))) {   // landed, and caught or struck at once
      if (in(b, 0x41, 0x45)) passed_action(index, b + 5);
      else if (in(b, 0x19, 0x22)) passed_action(index, 0x2A);
      else if (b == 0xEC || in(b, 0x23, 0x25)) passed_action(index, 0x2B);
    }
    if (f.character == 14 && (a == 341 || (a == 345 && !in(b, 341, 346)))) play(110);   // Yoshi's own
    if (a == 0xB5 && ((b == 0xB6 && power_shield(t)) || (!in(b, 0xB2, 0xB6) && f.lr && !was->lr))) play(104);
    if ((a == 0xB5 || a == 0xB4) && !in(b, 0xB2, 0xB6)) { play(110); if (f.character == 18) play(190115); }
    if (a == 0x19 || a == 0x1A) voice(kOwnJump);                                    // JumpF, JumpB
    if (a == 0x1B || a == 0x1C) fighter_sound(t, 6, own_sound(t, kOwnAir));         // JumpAerialF, B
    if (in(a, 0xC7, 0xCC) && b != 0xCA && b != 0xCB) { voice(kOwnTech); play(3); }  // techs
    if (a == 0xF6) fighter_sound(t, 6, own_sound(t, kOwnEdge));                     // OttottoWait: teetering
    if (a == 0xFC) { voice(kOwnLedge); play(4); if (catches_twice(f.character, b)) play(4); }                                   // CliffCatch
    if (a == 0xB4) play(127);                                                       // GuardOff
    if (a == 0xB2 || (a == 0xB6 && b != 0xB2)) {                                    // GuardOn, or straight into GuardReflect
      play(110);
      if (f.character == 18) play(190115);
    }
    if (a == 0xCD) play(129);                                                       // ShieldBreakFly
    if (a == 0xD3) fighter_sound(t, 4, 95);                                         // Furafura
    if (a == 0xB7 || a == 0xBF) {                                                   // DownBoundU, D: how hard it falls, by its weight
      const FighterModel* m = lookup_ ? lookup_(t.port, t.follower, f.character) : nullptr;
      const float vx = (was->airborne ? was->air_vx : was->ground_vx) + was->kb_vx, vy = was->air_vy + was->kb_vy;
      const float hard = std::sqrt(vx * vx + vy * vy) * (m ? common_float(*m, 0x88, 1.0f) : 1.0f);
      const int k = hard >= sound_fall_[0] ? 0 : hard >= sound_fall_[1] ? 1 : 3;
      static constexpr int kFall[4] = {9, 10, 11, 12};
      int ids[4];
      bool common = true;
      if (floor_sound(t, 2, ids, &common) && ids[0] != -1) play(ids[k]);
      if (common) play(kFall[k]);
    }
  }
  special_sounds(index, changed, was);
  // Falling fast from here on (ftCommon_CheckFallFast): faster at once than its fall gathers.
  if (was && was->airborne) step_fast_fall(index, *was);
  // Near the bottom of the stage (Fighter_procUpdate: half way from the camera's edge to the blast zone).
  if (was && was->y >= sound_low_ && f.y < sound_low_ && !t.near_bottom) { play(96); t.near_bottom = true; }
  if (t.near_bottom && f.y > sound_low_back_) t.near_bottom = false;
}

void EffectWorld::step_fast_fall(int index, const replay::FighterFrame& was) {
  Track& t = tracks_[(size_t)index];
  const replay::FighterFrame& f = t.now;
  const FighterModel* m = lookup_ ? lookup_(t.port, t.follower, f.character) : nullptr;
  if (!m) return;
  const float fast = -common_float(*m, 0x74, 0.0f);   // fast fall's speed
  if (!f.airborne) {   // down on the ground the very frame it began to
    const bool pressed = !(was.action == 0xEC && f.action == 0x2B) && f.stick_y <= -0.66f && was.stick_y > -0.66f;
    if (pressed && !t.fell_fast && was.air_vy < 0 && !(f.hitlag > 0) && (f.action == 0x2A || f.action == 0x2B || in(f.action, 0x46, 0x4A))) fighter_sound(t, 0, 150);
    t.fell_fast = false;
    return;
  }
  if (std::fabs(f.air_vy - fast) >= 1e-3f) { t.fell_fast = false; return; }
  if (!t.fell_fast && !(f.hitlag > 0) && f.stick_y <= -0.6f && was.air_vy > fast + 1e-3f) fighter_sound(t, 0, 150);
  t.fell_fast = true;
}

void EffectWorld::ko_sounds(int index) {
  Track& t = tracks_[(size_t)index];
  const replay::FighterFrame* f = frames_->at(t.port, t.follower, frame_);
  const replay::FighterFrame* was = frames_->at(t.port, t.follower, frame_ - 1);
  if (!f || !was || !dead(f->action)) return;
  t.now = *f;
  t.filled = 0;   // (what it had charged goes with it)
  const int own = t.port * 2 + t.follower;
  // (Kept a moment: the match's end stops every sound and starts these again, lbAudioAx_80024DC4.)
  const auto lost = [&](int how, int id) { fighter_sound(t, how, id); if (id > 0 && id < kNone) ko_heard_.push_back({frame_, id}); };
  const auto silence = [&] { for (const int k : {kMove, kVoice, kVoice2, kHold, kDizzy, kCount, kIce}) sound(kStop, k + own); };   // ft_80088C5C
  if (!dead(was->action)) {
    silence();
    switch (f->action) {
      case 0: case 3: lost(0, 0x61); break;   // DeadDown, DeadUp
      case 1: lost(0, 0x88); break;           // DeadLeft
      case 2: lost(0, 0x89); break;           // DeadRight
      default: break;
    }
    if (f->action <= 3) { lost(2, own_sound(t, kOwnLost)); if (const int more = own_sound(t, kOwnLost2); more != 540000) lost(2, more); }   // processDeath
    else if (f->action <= 5) fighter_sound(t, 2, own_sound(t, kOwnKo));   // the star's
    crowd_met();
  }
  // Onto the screen (ftCo_800D481C); and where it goes out of sight: the star's twinkle, the fall's end.
  if (f->action != was->action && (f->action == 7 || f->action == 8 || f->action == 10)) fighter_sound(t, 2, own_sound(t, kOwnFar));
  if (f->action >= 4 && ko_frame(*frames_, t.port, t.follower, frame_, nullptr) == frame_) { silence(); lost(0, f->action <= 5 ? 0x83 : 0x61); }
}

// ---------------------------------------------------------------- hits

void EffectWorld::hit_sound(const HitEvent& h) {
  if (h.clank) {   // ftColl_800784B4
    if (h.item >= 0) return;       // (an item met by an attack makes its own sound, or none)
    if (clanked_ == frame_) return;   // (one for the two of them)
    clanked_ = frame_;
    static constexpr int kBlades[3] = {107, 108, 109};
    sound(h.element == 3 ? kBlades[sound_pick(3)] : 0x6A);
    return;
  }
  if (h.damage <= 0) return;
  for (Track& t : tracks_)
    if (t.port == h.port && t.follower == h.follower && frames_) {   // ftCo_Damage: its cry, and the crowd
      const replay::FighterFrame* f = frames_->at(h.port, h.follower, frame_);
      if (!f || !in(f->action, 0x4B, 0x5B) || f->hitstun <= 0) break;
      t.hurt = f->hitstun >= sound_hurt_[1] ? 2 : f->hitstun >= sound_hurt_[0] ? 1 : 0;
      const float angle = std::atan2(f->kb_vy, -f->kb_vx * f->facing);
      t.flown = h.knockback * (angle > crowd_set_[3] && angle < crowd_set_[4] ? crowd_set_[5] : 1.0f);
      crowd_hit(h.attacker, (int)(&t - tracks_.data()), t.flown);
      break;
    }
  uint32_t id = 0;
  if (h.sound < 0 || h.sound > 13 || !dol_word(0x803B9880u + 4u * (uint32_t)(h.sound * 3 + std::clamp(h.severity, 0, 2)), &id)) return;
  play_hit((int)id);
}

// lbAudioAx_80024184: each kind of hit on a track of its own.
void EffectWorld::play_hit(int id) {
  static constexpr int kTracks[][2] = {{0x56, 9}, {0x57, 8}, {0x58, 7}, {0x59, 0xC}, {0x5A, 0xB}, {0x5B, 0xA}, {0x6F, 0xD}, {0x70, 0xE},
                                       {0x71, 0xF}, {0x65, 0x10}, {0x66, 0x11}, {0x67, 0x12}, {0x54, 0x17}, {0x12E, 0x18}};
  int track = 0;
  for (const auto& k : kTracks) if (k[0] == id) track = k[1];
  sound(id, track);
}

// ---------------------------------------------------------------- items

namespace {
// How long an item's animation is when it goes round (its joints' HSD_AObjDesc: AOBJ_LOOP, end_frame): its script starts
// over with it. 0: it plays once.
int loop_length(const Archive& d, uint32_t joint, int depth = 0) {
  int most = 0;
  for (int guard = 0; joint && guard < 64 && depth < 16; ++guard) {   // HSD_AnimJoint: child, next, aobjdesc
    uint32_t child = 0, next = 0, aobj = 0, flags = 0, end = 0;
    if (d.pointer(joint + 8, &aobj) && aobj && d.u32(aobj, &flags) && (flags & 0x20000000u) && d.u32(aobj + 4, &end)) {
      const float v = f32_of(end);
      if (v >= 1.0f && v < 10000.0f) most = std::max(most, (int)v);
    }
    if (d.pointer(joint, &child) && child) most = std::max(most, loop_length(d, child, depth + 1));
    joint = d.pointer(joint + 4, &next) ? next : 0;
  }
  return most;
}
}  // namespace

void EffectWorld::item_sounds(int32_t frame) {
  if (!frames_ || frame < frames_->first || (size_t)(frame - frames_->first) >= frames_->items.size()) return;
  const auto& now = frames_->items[(size_t)(frame - frames_->first)];
  for (auto r = item_runs_.begin(); r != item_runs_.end();) {   // gone: what it was holding stops
    if (item_on(frame, r->first)) { ++r; continue; }
    if (r->second.kind == 0x31 && r->second.left > 2.0f && !(r->second.x < blast_[0] || r->second.x > blast_[1] || r->second.y < blast_[3])) { sound(90030); sound(90033); }   // Dr. Mario's pill going to pieces (not for its age)
    for (uint32_t k = 1; k <= 2; ++k) if (r->second.held >> k & 1) sound(kStop, 0, 7, 127, 64, r->first * 4 + k);
    r = item_runs_.erase(r);
  }
  for (const replay::ItemFrame& it : now) {
    ItemRun& r = item_runs_[it.spawn];
    const bool made = r.state < 0, entered = r.state != it.state;
    item_code_sounds(it, r, made, entered);
    r.kind = it.kind; r.left = it.timer;
    r.owner = it.owner; r.vx = it.vx; r.vy = it.vy; r.x = it.x; r.y = it.y; ++r.life;
    if (entered) {
      r.state = it.state;
      r.age = 0;
      r.run = ScriptRun();
      r.data = nullptr;
      uint32_t anim = 0;
      if (const uint32_t script = item_script(it, &r.data, &anim)) r.run.start(script);
      r.loop = r.data && anim ? loop_length(*r.data, anim) : 0;
    } else {
      ++r.age;
    }
    if (!r.data || !r.run.pc) continue;
    r.run.step(*r.data, (float)(r.loop > 0 ? r.age % r.loop : r.age), r.age ? 1.0f : 0.0f, item_event_words, [&](int op, const uint32_t* w, int) {
      if (op != 16) return;   // it_8027978C
      const uint32_t how = w[0] >> 18 & 0xFF;
      if (how == 10 || how == 11) { sound(kStop, 0, 7, 127, 64, it.spawn * 4 + how - 9); return; }
      if (how > 2 || w[1] == 540000) return;
      if (how) r.held |= 1u << how;
      sound(w[1] == 540001 ? kStop : (int)w[1], 0, 7, (int)(w[2] >> 8 & 0xFF), (int)(w[2] & 0xFF), how ? it.spawn * 4 + how : 0);
    });
  }
}

uint32_t EffectWorld::item_script(const replay::ItemFrame& it, const Archive** data, uint32_t* anim_joint) const {
  const int anim = article_anim(it);
  uint32_t script = 0;
  if (auto a = articles_.find(it.kind); a != articles_.end()) {
    *data = a->second.data;
    if (anim >= 0 && anim < kArticleAnims) { script = a->second.scripts[anim]; if (anim_joint) *anim_joint = a->second.anims[anim]; }
  } else if (auto own = item_facts_.find(it.kind); own != item_facts_.end()) {
    *data = own->second.data;
    if (anim >= 0 && anim < 8) { script = own->second.scripts[anim]; if (anim_joint) *anim_joint = own->second.anims[anim]; }
  } else if (auto c = common_items_.find(it.kind); c != common_items_.end() && c->second.states && item_archive_) {
    *data = item_archive_.get();
    const std::vector<int8_t> states = item_states(it.kind);
    const int s = (size_t)it.state < states.size() ? states[it.state] : -1;
    if (s >= 0) (*data)->pointer(c->second.states + 0x10u * (uint32_t)s + 0xC, &script);
  }
  return *data ? script : 0;
}

// ---------------------------------------------------------------- the match

void EffectWorld::match_sounds(int32_t frame) {
  if (!frames_) return;
  if (frame == frames_->first) sound(510045);        // the countdown's (if_2F72.c)
  if (frame == frames_->first + 94) sound(510039);   // GO!
  for (const auto& e : frames_->wind)                // Dream Land's tree (grOldPupupu_802113E0)
    if (e.frame == frame && (e.what == 1 || e.what == 2)) sound(e.what == 1 ? 470000 : 470001);
  // The last blow: GAME!
  if (frame == frames_->last && frame > frames_->first + 200) {
    int left = 0, fell = 0;
    for (int port = 0; port < 4; ++port)
      if (const replay::FighterFrame* f = frames_->at(port, 0, frame)) (f->stocks > 0 ? left : fell)++;
    if (fell && left <= (frames_->teams ? 2 : 1)) {
      sound(kStop, -1);   // all of them (lbAudioAx_80024C84); then the last KO's again, and the announcer
      std::vector<int> again;
      for (const auto& k : ko_heard_) if (frame - k.first < 10 && std::find(again.begin(), again.end(), k.second) == again.end()) again.push_back(k.second);
      for (const int id : again) sound(id);
      sound(510037);
      return;
    }
  }
  crowd_step();
  off_screen_warning();
}

// ---------------------------------------------------------------- the crowd (sfx/crowdsfx.c, crowdsfx_1.c)

int EffectWorld::crowd_level(float force) const { return force >= crowd_set_[2] ? 3 : force >= crowd_set_[1] ? 2 : force >= crowd_set_[0] ? 1 : 0; }

void EffectWorld::crowd_plays(int id) {   // un_80321CA4: one at a time
  sound(kStop, 0, 6, 127, 64, 0xC0000001u);
  sound(id, 0, 6, 127, 64, 0xC0000001u);
}

void EffectWorld::crowd_met() { if (crowd_.calls < (int)crowd_set_[10] && crowd_.calls >= (int)crowd_set_[9]) crowd_.stop = true; }   // un_80321C70

// un_8032233C: a hit, by how far it sends whom.
void EffectWorld::crowd_hit(int by, int victim, float force) {
  const int level = crowd_level(force);
  if (!level) return;
  Crowd& c = crowd_;
  const Track* hitter = nullptr;
  for (const Track& t : tracks_) if (t.port == by && t.follower == 0) hitter = &t;
  const bool back = hitter && hitter->flown >= 3.0f;   // hit back while flying itself
  if (back || (c.by == by && (float)c.since < crowd_set_[6])) {   // un_80321D30; or on and on
    const float f = back ? force : std::max(force, c.force);
    const int l = crowd_level(f);
    const replay::FighterFrame* h = hitter && frames_ ? frames_->at(by, 0, frame_) : nullptr;
    const int chant = hitter && l >= 2 && h && h->percent >= crowd_set_[7] && (float)c.quiet >= crowd_set_[8] && c.fan != by ? own_sound(*hitter, 0x34) : kNone;
    if (chant != kNone) {   // un_80321EBC: the crowd calls its name
      sound(l == 3 ? 0x140 : 0x141, 0, 5);
      sound(kStop, 0, 6, 127, 64, 0xC0000001u);
      c.fan = by; c.chant = chant; c.calls = 0; c.until = frame_; c.stop = false;
    } else {
      crowd_plays(l == 3 ? 0x140 : l == 2 ? 0x141 : 0x142);
      if (by >= 0 && c.fan == by) crowd_met();
    }
  } else {
    crowd_plays(level == 3 ? 0x144 : level == 2 ? 0x145 : 0x146);
    if (level == 3 || (level == 2 && c.fan == tracks_[(size_t)victim].port)) crowd_met();
  }
  c.since = 0;
  c.by = by;
  c.force = force;
}

// un_803224DC: back from far out, on the ground or the ledge.
void EffectWorld::crowd_far(int index) {
  Track& t = tracks_[(size_t)index];
  const int level = crowd_level(t.flown);
  if (!(t.now.x < crowd_set_[11] + floor_box_[0] || t.now.x > floor_box_[1] - crowd_set_[11])) return;
  if (level) {
    crowd_plays(level == 3 ? 0x13D : level == 2 ? 0x13E : 0x13F);
    if (crowd_.fan == t.port) crowd_met();
    t.flown = 0;
  }
}

void EffectWorld::crowd_step() {   // un_80321A00
  Crowd& c = crowd_;
  if (c.since < 0x10000) ++c.since;
  const int most = (int)crowd_set_[10];
  if (c.calls >= most) { if ((float)c.quiet < crowd_set_[8]) ++c.quiet; return; }
  if (frame_ < c.until) return;
  if (++c.calls < most && !c.stop) {
    sound(c.chant, 0, 5);
    c.until = frame_ + (sound_length_ ? std::max(1, sound_length_(c.chant)) : 120);
    return;
  }
  if (!c.stop) crowd_plays(0x140);
  c.calls = most; c.quiet = 0; c.stop = false;
}

// fn_802FDA78: while someone is off to a side of the picture, a tone every 51 counts; each player off to the first
// one's side counts.
void EffectWorld::off_screen_warning() {
  if (frame_ < frames_->first + 90) return;   // (coming in: Fighter x221E_b2)
  for (int k = 0; k < 4; ++k) {
    if (!off_side_[0] && !off_side_[1] && !off_side_[2] && !off_side_[3]) { off_first_ = -1; off_count_ = 0; return; }
    if (!off_side_[k]) continue;
    if (off_first_ < 0) { off_first_ = k; continue; }
    if (off_side_[off_first_] != off_side_[k]) continue;
    if (off_count_ == 0) sound(176, 0x15, 3);
    off_count_ = (off_count_ + 1) % 51;
  }
}

// ---------------------------------------------------------------- moves gone by, and the characters' own

// An action that began and ended within the frame: what its script starts with (up to `until`).
void EffectWorld::passed_action(int index, int state, float until) {
  const Track& t = tracks_[(size_t)index];
  FighterModel* m = lookup_ ? lookup_(t.port, t.follower, t.now.character) : nullptr;
  if (!m) return;
  const int motion = m->motion_of(state);
  const Archive& d = m->data();
  uint32_t ft = 0, table = 0, script = 0;
  if (motion < 0 || !d.root_at(0, &ft) || !d.pointer(ft + 0x0C, &table) || !d.pointer(table + 0x18u * (uint32_t)motion + 0x0C, &script)) return;
  walk_script(d, script, -1.0f, until, [&](int op, const uint32_t* w, int, float) { script_sound(index, op, w); });
}

namespace {
bool fox(int k) { return k == 1 || k == 22; }
bool climber(int k) { return k == 10 || k == 11; }
}  // namespace

// A script's mark for its character's code (ftAction_80071820), where that plays something.
void EffectWorld::flag_sound(int index, int which, int value) {
  Track& t = tracks_[(size_t)index];
  const int k = t.now.character, a = t.now.action;
  if (fox(k) && ((a >= 341 && a <= 346) || in(a, 0xDB, 0xDE))) {   // the blaster (itfoxblaster.c)
    if (which == 3 && value == 1 && !t.gun_up) { t.gun_up = true; fighter_sound(t, 0, k == 1 ? 110085 : 100081); }
    if (which == 1 && value == 2 && in(a, 0xDC, 0xDE)) fighter_sound(t, 0, k == 1 ? 110100 : 100096);
  }
  if ((k == 12 || k == 23) && (a == 341 || a == 342) && which == 0 && value == 1) fighter_sound(t, 0, k == 12 ? 240076 : 230067);   // a Thunder Jolt
  if (climber(k) && which == 0) {
    if (a == 341 || a == 342) {   // the ice made, and struck
      if (value == 1) fighter_sound(t, 0, 130021);
      if (value == 2) { fighter_sound(t, 2, k == 10 ? 130141 : 130090); fighter_sound(t, 0, 130024); }
    }
    if ((a == 357 || a == 358) && value == 1) { fighter_sound(t, 2, k == 10 ? 0x1FC42 : 0x1FC0F); fighter_sound(t, 3, k == 10 ? 0x1FBEB : 0x1FBEE); }   // the Blizzard
  }
  if (k == 13 && which == 2 && value && a >= 343 && a <= 345) {   // the Charge Shot, by how full
    const float full = own_float(t, 0x18, 7.0f), every = own_float(t, 0x20, 15.0f);
    const int step = std::clamp((int)(5.0f * std::min((float)t.filled / std::max(1.0f, every + 1.0f), full) / std::max(1.0f, full)), 0, 4);
    fighter_sound(t, 3, 0x3F7A6 + 3 * step);
  }
}

// A shield struck within three frames of rising, by a fighter (ftcoll.c: Fighter x221C_b2 still set): someone else is
// stopped by the hit.
bool EffectWorld::power_shield(const Track& t) const {
  int up = 0;
  while (up < 4 && frames_) { const replay::FighterFrame* f = frames_->at(t.port, t.follower, frame_ - 1 - up); if (!f || f->action != 0xB6) break; ++up; }
  if (up < 1 || up > 3) return false;
  for (int port = 0; port < 4; ++port)
    for (int fol = 0; fol < 2 && port != t.port; ++fol)
      if (const replay::FighterFrame* f = frames_->at(port, fol, frame_); f && f->hitlag > 0) return true;
  return false;
}

// Standing where a floor is (not merely near it): it had come down before what struck it.
bool EffectWorld::on_floor(const replay::FighterFrame& f) {
  for (const StageFloor& l : stage_floors()) {
    if (f.x < std::min(l.x0, l.x1) || f.x > std::max(l.x0, l.x1) || std::fabs(l.x1 - l.x0) < 1e-3f) continue;
    if (std::fabs(l.y0 + (l.y1 - l.y0) * (f.x - l.x0) / (l.x1 - l.x0) - f.y) < 0.02f) return true;
  }
  return false;
}

// Which side of the picture something off it is at (ifMagnify_802FB73C), 0 when it is on it.
int EffectWorld::side_of(const MatchCamera::View& cv, const float at[3]) {
  float q[3];
  View3D::look_at(cv.eye, cv.interest).apply(at, q);
  if (q[2] > -0.001f) return 0;
  const float tn = std::tan(cv.fov * 0.5f * 3.14159265f / 180.0f);
  const int sx = (int)(320.0f + q[0] / (-q[2] * tn * MatchCamera::kAspect) * 320.0f), sy = (int)(240.0f - q[1] / (-q[2] * tn) * 240.0f);
  if (sx >= 0 && sx < 640 && sy >= 0 && sy < 480) return 0;
  const float x = (float)sx - 320.0f, y = 240.0f - (float)sy;
  if (x == 0 || std::fabs(y / x) > 0.6438464f) return 0;   // (above or below)
  return x > 0 ? 1 : -1;
}

// ftFox_SpecialN: a shot of the gun within a throw (the others are their lasers': item_code_sounds).
void EffectWorld::thrown_shot_sound(int index) {
  const Track& t = tracks_[(size_t)index];
  if (!fox(t.now.character) || !in(t.now.action, 0xDC, 0xDE)) return;
  const bool f = t.now.character == 1;
  if (t.now.action == 0xDC) fighter_sound(t, 0, t.now.facing > 0 ? (f ? 110106 : 100102) : (f ? 110103 : 100099));
  else fighter_sound(t, 0, f ? 110109 : 100105);
}

float EffectWorld::own_float(const Track& t, uint32_t offset, float fallback) const {   // Fighter::dat_attrs
  const FighterModel* m = lookup_ ? lookup_(t.port, t.follower, t.now.character) : nullptr;
  uint32_t ft = 0, attrs = 0, w = 0;
  if (!m || !m->data().root_at(0, &ft) || !m->data().pointer(ft + 4, &attrs) || !m->data().u32(attrs + offset, &w)) return fallback;
  float v;
  std::memcpy(&v, &w, 4);
  return v;
}

void EffectWorld::special_sounds(int index, bool changed, const replay::FighterFrame* was) {
  Track& t = tracks_[(size_t)index];
  const replay::FighterFrame& f = t.now;
  const int a = f.action, b = was ? was->action : -1, k = f.character;
  const auto play = [&](int id) { fighter_sound(t, 0, id); };
  if (changed) {
    t.gun_up = t.gun_up && fox(k) && a >= 341 && a <= 346;
    if (was && a == 0x143) sound(139, 0x16);                                      // coming in (ft_0C31.c)
    if (was && (a == 0xD5 || a == 0xD7)) play(own_sound(t, kOwnGrab));            // someone caught
    if (was && !f.airborne && was->airborne) crowd_far(index);
    if (was && a == 0xFC) crowd_far(index);
  }
  if (!(in(a, 0x4B, 0x5B) && f.hitstun > 0) && !(f.x < crowd_set_[11] + floor_box_[0] || f.x > floor_box_[1] - crowd_set_[11])) t.flown = 0;
  if (a == 0xB6 && f.hitlag > 0 && was && !(was->hitlag > 0)) play(104);          // a power shield
  // A smash held long enough to sparkle (ftCo_800DEF38).
  if (t.smash_held) { if (++t.held_for == sound_hold_ - 1) play(0x7B); } else t.held_for = 0;
  switch (k) {
    case 6: case 20:   // Link's and Young Link's hookshot, by its own times (ftCo_0D8E.c)
      if (in(a, 0xD4, 0xD7)) {
        const uint32_t at = a <= 0xD5 ? 0x88 : 0x98;
        const float frame = f.action_frame;
        const float out = own_int(t, at), back = own_int(t, at + 4);
        if (was && was->action_frame < out && frame >= out) play(k == 6 ? 160073 : 70073);
        if (was && was->action_frame < back && frame >= back) play(k == 6 ? 160076 : 70076);
      }
      break;
    case 7:   // Sheik's needles, one more each time round; her vanishing
      if ((b == 342 || b == 346) && !in(a, 0x4B, 0x5B) && was && was->action_frame == 0) {   // (its animation runs before it lets go: ftSk_SpecialNLoop_Anim)
        const replay::FighterFrame* before = frames_->at(t.port, t.follower, frame_ - 2);
        const bool round = before && (before->action == 342 || before->action == 346);
        if (round && t.filled < 7) ++t.filled;
        if (!round || t.filled < 7) play(270134);
      }
      if (changed && (a == 341 || a == 345)) t.filled = std::clamp(t.filled, 1, 6);
      if (changed && ((a == 356 && b == 355) || (a == 359 && b == 358))) play(115);
      if (changed && (a == 344 || a == 348)) t.filled = 0;
      break;
    case 13:   // Samus filling her cannon
      if (a == 343) ++t.filled;
      if (changed && (a == 345 || a == 347 || a == 348)) t.filled = 0;
      break;
    case 12: case 23:   // Quick Attack's second dash: begun by its own code, its script from the start (ftPk_SpecialHi_80126E1C)
      if (changed && a == 357 && b == 358) passed_action(index, a, std::max(0.0f, f.action_frame));
      break;
    case 16:   // Mewtwo's Shadow Ball, filling; his teleport, coming back
      if (changed && a == 357 && b == 356) play(200097);
      if (a == 342 || a == 347) {
        const float most = std::max(1.0f, own_float(t, 0x0, 1.0f)), every = own_int(t, 0xC) + 1.0f;
        const auto quarter = [&](int frames) { const float q = 4.0f * std::floor((float)frames / every) / most; return q > 3 ? 3 : q > 2 ? 2 : q > 1 ? 1 : 0; };
        const int before = quarter(t.filled), now = quarter(++t.filled);
        if (t.act_age == 1 || now > before) fighter_sound(t, 3, 200121 + 3 * now);
      }
      if (changed && (a == 345 || a == 350)) t.filled = 0;
      break;
    case 5:   // Bowser's flames, every third
      if ((a == 342 || a == 345) && t.act_age % 9 == 0) {
        const float most = own_float(t, 0x18, 1.0f), least = own_float(t, 0x1C, 0.0f);
        const float left = (most - (float)t.filled - least) / std::max(0.001f, most - least);
        play(left < 0.3333f ? 0x24A2B : left < 0.6666f ? 0x24A28 : 0x24A25);
      }
      t.filled = a == 342 || a == 345 ? t.filled + 1 : std::max(0, t.filled - 1);
      break;
    case 24: if (changed && (a == 373 || a == 374) && b != 373 && b != 374) fighter_sound(t, 3, 290066); break;   // Mr. Game & Watch's Fire
    default: break;
  }
}

float EffectWorld::own_int(const Track& t, uint32_t offset) const {
  const float v = own_float(t, offset, 0.0f);
  int32_t w;
  std::memcpy(&w, &v, 4);
  return w > -100000 && w < 100000 ? (float)w : v;
}

// ---------------------------------------------------------------- the items' own code

void EffectWorld::item_code_sounds(const replay::ItemFrame& it, ItemRun& r, bool made, bool entered) {
  const auto play = [&](int id) { sound(id); };
  const bool bounced = !made && !entered && ((r.vy < -0.05f && it.vy > 0.05f) || (r.vx * it.vx < -0.001f));
  const Track* owner = nullptr;
  for (const Track& t : tracks_) if (t.port == it.owner && t.follower == 0) owner = &t;
  if (!made && it.owner != r.owner && owner && owner->now.action == 0xB6) sound(128);   // sent back by a power shield
  const auto attr = [&](uint32_t offset, uint32_t fallback, bool common) {   // the article's own numbers, or an item's (ItemAttr)
    uint32_t w = 0;
    auto a = articles_.find(it.kind);
    if (a != articles_.end()) return a->second.data && a->second.data->u32((common ? a->second.item : a->second.special) + offset, &w) ? w : fallback;
    auto own = item_facts_.find(it.kind);   // (a turnip)
    const uint32_t at = own == item_facts_.end() ? 0 : common ? own->second.item : own->second.special;
    return at && own->second.data && own->second.data->u32(at + offset, &w) ? w : fallback;
  };
  const auto every = [&](uint32_t offset, int fallback) {   // a time kept as a float or a whole number
    const uint32_t w = attr(offset, (uint32_t)fallback, false);
    float v;
    std::memcpy(&v, &w, 4);
    const int n = w < 1000 ? (int)w : (int)v;
    return n > 0 && n < 1000 ? n : fallback;
  };
  switch (it.kind) {
    case 0x36: case 0x37:   // a laser: its shot, by the side the gun points to
      if (made && !(owner && in(owner->now.action, 0xDB, 0xDE))) {
        const bool left = owner ? owner->now.facing < 0 : it.vx < 0;
        play(it.kind == 0x36 ? (left ? 110106 : 110103) : (left ? 100102 : 100099));
      }
      break;
    case 0x30: if (bounced) play(180025); break;
    case 0x31: if (bounced) play(90030); break;
    case 0x3C: case 0x3D:   // a boomerang on its way
      if (it.state >= 1) {
        if (entered && r.state < 1) r.life = 0;
        if (r.life % every(0x38, 20) == 0) sound(it.kind == 0x3C ? 160091 : 70091, 0, 7, 127, 64, it.spawn * 4 + 1);
      }
      break;
    case 0x70:   // the Shadow Ball
      if (it.vx != 0 || it.vy != 0) {
        if (r.vx == 0 && r.vy == 0) { r.life = 0; play(200115); }
        if (r.life % every(0x20, 12) == 1) sound(200106 + 3 * (1 + sound_pick(3)) , 0, 7, 127, 64, it.spawn * 4 + 1);
      }
      break;
    case 0x56: case 0x33: if (entered && !made && it.state == 2) play(280088); break;   // Yoshi's egg breaking
    case 0x4F: if (made) play(270140); else if (entered && ((it.state == 2 && r.state == 0) || (it.state == 4 && r.state == 1))) play(270137); break;   // a needle, and one in the ground
    case 0x5C: case 0x5A:   // a Thunder Jolt along the ground, each leap
      if (made || std::fabs(it.x - r.x) + std::fabs(it.y - r.y) > 0.01f) sound(owner && owner->now.character == 23 ? 230070 : 240079, 0, 7, 127, 64, it.spawn * 4 + 1);
      break;
    default: break;
  }
  if (it.kind == 0x3A || it.kind == 0x3B || it.kind == 0x63) {   // held, then thrown or let fall: the item's own sounds
    const bool held = r.state == 0 || (it.kind != 0x63 && r.state == 1) || (it.kind == 0x63 && r.state == 4);
    if (entered && it.kind == 0x63 && !made && it.state == 4) sound((int)attr(0x6C, (uint32_t)kNone, true));   // caught
    if (entered && !made && held && it.state >= 2 && it.state <= 3) sound((int)attr(it.state == 2 ? 0x70 : 0x74, (uint32_t)kNone, true));
  }
}

// The match's sounds this frame, after everything has had its step (EffectWorld::step).
void EffectWorld::step_sounds(int32_t frame) {
  floor_box_[0] = 1e9f; floor_box_[1] = -1e9f; floor_box_[2] = 1e9f;
  for (const StageFloor& l : stage_floors()) {
    floor_box_[0] = std::min({floor_box_[0], l.x0, l.x1}); floor_box_[1] = std::max({floor_box_[1], l.x0, l.x1}); floor_box_[2] = std::min({floor_box_[2], l.y0, l.y1});
  }
  for (size_t i = 0; i < tracks_.size(); ++i) ko_sounds((int)i);
  item_sounds(frame);
  auto it = std::lower_bound(hits_.begin(), hits_.end(), frame, [](const HitEvent& e, int32_t f) { return e.frame < f; });
  for (; it != hits_.end() && it->frame == frame; ++it) hit_sound(*it);
  match_sounds(frame);
}

void EffectWorld::set_sound_edges(float camera_bottom, float blast_bottom, float crowd) {   // Stage_CalcUnkCamY, Stage_CalcUnkCamYBounds
  sound_low_ = 0.5f * (blast_bottom + camera_bottom) + crowd;
  sound_low_back_ = 0.25f * blast_bottom + 0.75f * camera_bottom + crowd;
}

float EffectWorld::common_float(const FighterModel& m, uint32_t offset, float fallback) {
  const Archive& d = m.data();
  uint32_t ft = 0, attrs = 0, w = 0;
  if (!d.root_at(0, &ft) || !d.pointer(ft, &attrs) || !d.u32(attrs + offset, &w)) return fallback;
  float v;
  std::memcpy(&v, &w, 4);
  return v;
}

}  // namespace launcher
