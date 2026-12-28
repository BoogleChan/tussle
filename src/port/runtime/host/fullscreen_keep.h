// When to check that the fullscreen window still covers its monitor (window.cpp window_pump).
// A display that goes away for a moment (its driver or HDMI audio switched on or off, a cable, sleep)
// makes Windows move and shrink the window onto whatever screen is left, and nothing puts it back.
// Only the timing is here, so it can be tested without a display: tests/fullscreen_keep_test.cpp.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>

namespace host {
class FullscreenKeep {
 public:
  static constexpr uint64_t kWatchMs = 5000;    // Windows moves windows for a while after a display change
  static constexpr uint64_t kEveryMs = 250;
  static constexpr uint64_t kMovedMs = 500;     // a move alone: once it has settled
  static constexpr uint64_t kSettledMs = 1000;

  void display_changed(uint64_t now) { changed_ = now; have_change_ = unsettled_ = pending_ = true; next_ = now; }
  void window_moved(uint64_t now) {
    if (pending_) return;
    pending_ = true; next_ = now + kMovedMs;
  }
  // True when the window should be checked now.
  bool due(uint64_t now) {
    if (!pending_ || now < next_) return false;
    pending_ = display_changing(now);
    next_ = now + kEveryMs;
    return true;
  }
  // A display changed moments ago: a move now is Windows', not the player's.
  bool display_changing(uint64_t now) const { return have_change_ && now - changed_ < kWatchMs; }
  // True once per display change, when no other followed it for a second.
  bool settled(uint64_t now) {
    if (!unsettled_ || now - changed_ < kSettledMs) return false;
    unsettled_ = false;
    return true;
  }

 private:
  uint64_t changed_ = 0, next_ = 0;
  bool have_change_ = false, unsettled_ = false, pending_ = false;
};
}  // namespace host
