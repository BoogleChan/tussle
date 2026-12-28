// A simulated CRT beam and clock, so frame delay can be tested anywhere.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cmath>
#include <random>

#include "crt/beam.h"
#include "crt/scan_timing.h"

namespace sim {

struct World {
  double t = 1.0;               // seconds
  crt::ScanTiming field;        // field timing (what the game paces to)
  double phase = 0.0037;        // where the beam is at t = 0
  bool frame_counter = false;   // the driver counts 0..524 over the whole frame
  int frame_split = 263;        // counter value where field 2 starts when frame_counter
  bool vblank_once_per_frame = false;
  bool frame_line_counter = false;  // the counter numbers frame lines: 2 per scanned line (AMD, 480i)
  double flaky_until = 0;           // before this time, 1 field in 4 shows no vblank (just after a mode switch)
  double read_cost_s = 2e-6;    // each scanline query takes this long
  double oversleep_max_s = 0.0006;  // Windows timers wake late by up to this
  bool broken = false;          // the driver stops answering
  std::mt19937 rng{7};
};

class Clock final : public crt::Clock {
 public:
  explicit Clock(World& w) : w_(w) {}
  double now() override { return w_.t; }
  void sleep_for(double s) override {
    if (s <= 0) return;
    std::uniform_real_distribution<double> late(0, w_.oversleep_max_s);
    w_.t += s + late(w_.rng);
  }
  void advance(double s) { w_.t += s; }  // busy work
  void spin_pause() override { w_.t += 1e-6; }

 private:
  World& w_;
};

class Beam final : public crt::ScanlineSource {
 public:
  explicit Beam(World& w) : w_(w) {}
  crt::ScanState read() override {
    w_.t += w_.read_cost_s;
    crt::ScanState s;
    if (w_.broken) return s;
    s.ok = true;
    const double x = w_.t + w_.phase;
    const long field_index = static_cast<long>(std::floor(x / w_.field.period_s));
    const double in_field = x - field_index * w_.field.period_s;
    const int line = static_cast<int>(in_field / w_.field.line_s());
    s.in_vblank = line >= w_.field.active_lines;
    if (w_.vblank_once_per_frame && (field_index & 1)) s.in_vblank = false;
    if (w_.t < w_.flaky_until && field_index % 4 == 1) s.in_vblank = false;
    if (w_.frame_line_counter) s.counter = 2 * line + static_cast<int>(field_index & 1);
    else s.counter = (w_.frame_counter && (field_index & 1)) ? line + w_.frame_split : line;
    return s;
  }
  // Field line the beam is on now, without spending time.
  int line_now() const {
    const double x = w_.t + w_.phase;
    const double in_field = std::fmod(x, w_.field.period_s);
    return static_cast<int>(in_field / w_.field.line_s());
  }

 private:
  World& w_;
};

}  // namespace sim
