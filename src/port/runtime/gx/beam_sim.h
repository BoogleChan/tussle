// The CRT beam simulator's renderer-independent part (beam_shader.h has the shader): the shader's constants, and what
// is kept from cycle to cycle. beam_schedule.h picks the pictures. Nothing here touches a graphics API or the host, so
// tests/beam_sim_test.cpp checks it with g++ alone.
//
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include "beam_shader.h"

namespace gx {

class BeamHistory {
 public:
  // This cycle is n refreshes; returns how many the last one was (n for the first).
  int cycle_length(int n) {
    const int last = last_n_ ? last_n_ : n;
    last_n_ = n;
    balance_ += odd_ ? 1 : -1;
    odd_ = odd_ != (n % 2 != 0);
    return last;
  }
  // LCD protection (RetroArch's LCD_ANTI_RETENTION). An LCD drives its pixels with a voltage that changes sign
  // every refresh. With an even N a pixel is lit on refreshes of one sign only, which can leave a faint image
  // behind for a while. True when the cycles have started on one sign for too long: this cycle should be a refresh
  // longer or shorter, which moves the picture to the other. With an odd N the sign changes every cycle by
  // itself and this never asks. About every 17 seconds at 60 frames a second, as RetroArch's slew of 0.001.
  bool swap_due() const { return odd_ ? balance_ >= kSwapCycles : balance_ <= -kSwapCycles; }
  static constexpr int kSwapCycles = 500;
  // The pictures were made again (a resize): the next cycle is the first.
  void reset() { last_n_ = 0; }

 private:
  int last_n_ = 0;
  bool odd_ = false;   // this cycle starts on an odd refresh
  int balance_ = 0;    // cycles started on odd refreshes less those on even ones
};

// The shader's constants for refresh `refresh` (0..n-1) of a cycle locked to the refresh: the picture's
// rectangle in window pixels, N, the previous cycle's N, the gain (percent, kept to 10..100), the display's gamma, the scan
// direction (0 no scan, 1..4) and where in the picture the scan starts (percent, 0..99). The frames' scans start at
// 0 (this cycle's) and -N (the previous one's).
inline BeamConstants beam_constants(const float pic[4], int n, int prev_n, int refresh, int gain_pct, float gamma, int scan, int pos_pct = 0,
                                    int prev_held = 0) {
  BeamConstants k{};
  std::memcpy(k.pic, pic, sizeof k.pic);
  k.beam[0] = (float)n;
  k.beam[1] = (float)refresh;
  k.beam[2] = std::clamp(gain_pct, 10, 100) / 100.0f;
  k.beam[3] = gamma;
  k.mode[0] = std::clamp(scan, 0, 4);
  k.mode[2] = prev_held;
  k.scan[1] = -(float)prev_n;
  k.scan[3] = (float)prev_n;
  k.scan[2] = std::clamp(pos_pct, 0, 99) / 100.0f;
  return k;
}
// A refresh held after a cycle of n: number `held` from 0 (no renderer asks for it since beam_presenter.h). Its two pictures are both the current one.
inline BeamConstants beam_hold_constants(const float pic[4], int n, int held, int gain_pct, float gamma, int scan, int pos_pct) {
  BeamConstants k = beam_constants(pic, n, n, held, gain_pct, gamma, scan, pos_pct);
  k.mode[1] = 1;
  return k;
}

}  // namespace gx
