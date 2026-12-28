// Offline input delay: the player's own pads reach the game N frames late in offline matches, as they
// do online, so timing feels the same in both. From Melee Unlocked 1.0.95's
// runtime/host/offline_input_delay (GPL-3.0-or-later), shared by both engines.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "host.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>

namespace host::offline_delay {
// A frame-counted local input queue for N pads.
template <int N> class QueueN {
  std::array<std::array<PadState, N>, 9> history_{};
  std::array<PadState, N> output_{};
  uint32_t tick_ = 0, scene_ = 0;
  int delay_ = 0, position_ = 0;
  bool active_ = false;
public:
  void apply(PadState pads[N], bool active, int delay, uint32_t tick, uint32_t scene) {
    delay = std::clamp(delay, 1, 9);
    if (!active) { active_ = false; return; }
    const bool reset = !active_ || delay != delay_ || scene != scene_ || tick < tick_ || tick - tick_ > 1;
    if (reset) {
      history_ = {}; output_ = {}; position_ = 0;
      // Empty history is a neutral pad, retaining controller connection status.
      for (auto& frame : history_) for (int p = 0; p < N; ++p) frame[p].err = pads[p].err;
    } else if (tick == tick_) {
      std::memcpy(pads, output_.data(), sizeof output_);
      return;
    }
    active_ = true; delay_ = delay; tick_ = tick; scene_ = scene;
    output_ = history_[position_];
    for (int p = 0; p < N; ++p) {
      // Connection changes are immediate, and old input is discarded on a
      // disconnect/reconnect so a previous controller's held buttons cannot leak.
      if (output_[p].err != pads[p].err || pads[p].err != 0) {
        for (auto& frame : history_) { frame[p] = {}; frame[p].err = pads[p].err; }
        output_[p] = {}; output_[p].err = pads[p].err;
      }
    }
    std::memcpy(history_[position_].data(), pads, sizeof output_);
    position_ = (position_ + 1) % delay;
    std::memcpy(pads, output_.data(), sizeof output_);
  }
};
using Queue = QueueN<4>;

// The setting (Settings > Online, "Offline delay"): 0 off, 1-9 frames.
void set_frames(int frames);
int frames();
// The game's pad read, after the controllers are read and before anything plays a port for the
// player (Phillip's AI, a replay). `gameplay`: a match with a human fighter is running (the delay is
// for playing; the menus keep their own feel). `scene`: changes when the game changes scene (the
// queue starts empty there); 0 when unknown. Offline only: online the netcode's delay applies.
void apply(PadState pads[4], bool gameplay, uint32_t scene);
}  // namespace host::offline_delay
