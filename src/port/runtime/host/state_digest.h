// The gameplay state the --state-digest writer records every retrace (host.cpp digest_state): the
// RNG, the scene and up to six fighters, so two runs can be compared value for value.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>

// Values are raw IEEE-754 bits so two runs can be compared exactly.
struct MuFighterState {
  uint32_t present, stocks, action, anim_frame;
  uint32_t pos_x, pos_y, pos_z, vel_x, vel_y, vel_z;
  uint32_t percent, facing;
};

// scene is GameRouting::curr_state_id, scene_major GameRouting::curr_mode (e.g. GM_VS), and
// match_frame VsSceneController::state.frame_count: zero outside a VS-family match, counting from 1
// once the match's fighters start simulating.
struct MuStatePod {
  uint32_t rng, scene;
  MuFighterState player[6];
  uint32_t scene_major, match_frame;
};
