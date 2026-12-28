// X + Y + START held for three seconds sets a GameCube controller's neutral again, as on the console, where the
// controller itself does it (gc_adapter.cpp). Those three and nothing else, so a Phob's own combinations don't count.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>

namespace host {

struct RecentreHold {
  static constexpr double kHold = 3.0;   // seconds
  static constexpr double kGap = 0.25;   // unread for longer (the game was loading): nobody saw it held, so counted afresh
  double from = -1, last = -1;
  bool done = false;                     // once a hold
  // The adapter's two button bytes for the port, each time it is read. True when its neutral is to be taken now.
  bool step(uint8_t buttons1, uint8_t buttons2, double now) {
    if (buttons1 != 0x0C || (buttons2 & 0x0F) != 0x01) { *this = RecentreHold(); return false; }
    if (from < 0 || now - last > kGap) from = now;
    last = now;
    if (done || now - from < kHold) return false;
    return done = true;
  }
};

}  // namespace host
