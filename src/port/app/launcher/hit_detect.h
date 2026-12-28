// Where hits land in a replay, for the preview's hit effects. A replay records who took damage and
// from whom, but not where or with what: this finds the frames where a fighter's percent went up,
// then works out the attack the way the game does, from the attacker's own data. Its action's
// script (ftData's action table, the subaction events: hitboxes made, changed and removed, timers,
// loops, subroutines) run up to the frame's animation frame gives the hitboxes out then; posed with
// the animation, they sweep from where they were the frame before; the victim's hurtboxes (ftData
// +0x30) are posed the same way; and the first hitbox to touch a hurtbox gives the point the game
// spawns the effect at (lbColl_80006E58), its element the effect (ftColl.c's hit_effect_ids), its
// sound severity whether the extra sparks may come. Hits that come from elsewhere (projectiles,
// throws, a hitbox this misses) fall back to the projectile's place or the victim's nearest hurtbox.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <functional>
#include <vector>

#include "fighter_model.h"
#include "replay_library.h"

namespace launcher {

struct HitEvent {
  int32_t frame = 0;
  int port = 0, follower = 0;   // who was hit
  int attacker = -1;            // port, -1 unknown
  int element = 0;              // HitElement: 0 normal, 1 fire, 2 electric, 3 slash, 4 coin, 5 ice...
  int severity = 1;             // the hitbox's sound severity
  int sound = 1;                // and its kind of sound (lbColl_803B9880's rows), -1 none
  float damage = 0;             // percent taken
  float knockback = 0;          // from the victim's hitstun (hitstun = knockback x 0.4)
  float facing = 1;             // the victim's, before the hit
  int spark_variant = 0;        // the victim's attribute (+0xA0): 0 may add the extra sparks
  float pos[3] = {0, 0, 0};     // where the effect goes
  float angle = 0;              // the hitbox's launch angle, in degrees (over 180: downward)
  int item = -1, item_state = 0;   // a projectile's hit: its kind and state (its element is its script's)
  bool released = false;        // by its thrower's own hitbox, as it was let go
  bool clank = false;           // no one was hurt: this fighter's attack met another's, or an item (`item`, then)
  bool exact = false;           // from a hitbox touching a hurtbox (false: a fallback place)
};

// The fighters of the replay, as the preview loaded them: the model showing `kind` (internal) for
// a port's leader (follower 0) or Nana (1); null when there is none.
using FighterLookup = std::function<FighterModel*(int port, int follower, int kind)>;

std::vector<HitEvent> find_hits(const replay::Frames& frames, const FighterLookup& fighter);
// Those of the frames `from` to `to` alone, onto `out` (a match still being played).
void find_hits(const replay::Frames& frames, const FighterLookup& fighter, int32_t from, int32_t to, std::vector<HitEvent>& out);

}  // namespace launcher
