// How long before the flip the game must start a frame ("auto-bias").
//
// The plan covers the worst recent frame with margin: rendering and the present call,
// plus the simulation cost of as many game frames as one tick may have to run. Online
// that is 1 + Slippi's rollback limit (7), so a full-depth rollback never makes the
// flip miss its vblank. The plan rises at once when work gets slower and comes back
// down within about a second; a lone late frame does not raise it. Latency comes first: an
// occasional late frame only tears. Stalls longer than any allowed plan are counted but ignored.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <vector>

namespace crt {

struct BudgetConfig {
  double initial_s = 0.004;      // before any measurement; comes down within a few frames
  double min_s = 0.0015;         // never plan less
  double max_s = 0.012;          // never plan more (the start line must stay inside the picture)
  double safety_s = 0.0005;      // fixed margin
  double headroom = 0.15;        // proportional margin
  int reserve_sim_frames = 1;    // game frames one tick must be able to simulate: 1 offline, 8 online
  int window = 600;              // samples kept (10 s at 60 Hz)
  // Which share of recent frames the plan must cover. 0.98 on the R7 240: its present call takes
  // 2.5-4 ms on ~1% of frames; covering those (0.99) cost every frame ~1.6 ms more for half the tears.
  double quantile = 0.98;
  double shrink_per_frame_s = 0.0001;   // come down at most 0.1 ms per frame
  int hold_after_miss = 60;      // frames (1 s) to hold the plan after repeated misses
  long repeat_window = 60;       // 3 misses within this many frames = the work got slower
};

struct WorkSample {
  double sim_s = 0;          // simulation this tick, rollback re-simulation and state restore included
  int frames_simulated = 1;  // 1, or 1 + rollback depth
  double other_s = 0;        // input read, netcode step, render submission, present call
};

class FrameBudget {
 public:
  explicit FrameBudget(const BudgetConfig& cfg = {});

  double budget_s() const { return budget_; }
  // `missed`: the present came after the flip deadline.
  void record(const WorkSample& s, bool missed);
  void set_reserve_sim_frames(int frames);  // switch between offline (1) and online (8)
  void set_quantile(double q);              // the share of frames to cover, applied from the next frame

  double sim_per_frame_q() const { return sim_q_; }
  double other_q() const { return other_q_; }
  double target_s() const { return target_; }
  int misses() const { return misses_; }
  int outliers() const { return outliers_; }  // stalls longer than any plan, ignored
  int samples() const { return count_; }
  const BudgetConfig& config() const { return cfg_; }

 private:
  double clamp(double v) const;
  static double quantile_of(std::vector<double> v, double q);

  BudgetConfig cfg_;
  std::vector<double> sim_per_frame_, other_;
  int next_ = 0, count_ = 0;
  double budget_, target_ = 0, sim_q_ = 0, other_q_ = 0;
  int hold_ = 0, misses_ = 0, outliers_ = 0;
  static constexpr int kMissHistory = 3;
  long miss_times_[kMissHistory];
  int miss_next_ = 0;
  long frame_ = 0;
  double unfit_rate_ = 0;
};

}  // namespace crt
