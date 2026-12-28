// Frame delay on a variable-refresh screen (G-Sync, FreeSync): the screen waits for us and a flip
// starts its scan, so there is no beam to read and no refresh grid to aim at. Each frame starts when
// the game's clock says (its input read then) and is flipped at start + the work budget, the same
// learned budget frame delay uses ("auto-bias"), so frames reach the screen evenly spaced, one game
// frame apart, as late as the work allows. A frame that misses its time is flipped when it is ready:
// the screen waits for it (no tear, nothing skipped). With the CRT beam simulator a frame is several
// refreshes, each flipped at a fixed step after the first, so the screen runs at exactly that rate.
// Works where the scanline cannot be read (crt::ScanlineSource): only a clock is needed.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "crt/beam.h"
#include "crt/frame_budget.h"

namespace crt {

struct VrrConfig {
  bool learn_flip_lead = true;      // start each present early by the median time a present call takes
  double flip_lead_offset_s = 0.0;  // the player's own correction on top (positive: earlier)
  double late_tolerance_s = 0.0002; // a flip this much past its time still counts as on time
  double spin_s = 0.0015;           // spin (not sleep) the last stretch before a flip
  // The screen's fastest refresh (1 / the top of its VRR range): no flip comes sooner than this after
  // the last one, which the screen could not show without tearing or holding it.
  double min_step_s = 0.0;
};

struct VrrSlot {
  double start_time = 0;     // when the frame began (its input read)
  double flip_deadline = 0;  // when its first flip is to land: start + budget
};

struct VrrStats {
  long frames = 0;
  long late = 0;             // frames flipped after their time (the screen waited)
  long late_refreshes = 0;   // later refreshes (the beam) flipped after their time
  long skipped_refreshes = 0;   // later refreshes not shown: they could no longer land on time
  double worst_late_s = 0;
};

class VrrPacer {
 public:
  VrrPacer(Clock& clock, const BudgetConfig& budget = {}, const VrrConfig& cfg = {});

  // The frame starts now; its flip is due one work budget later.
  VrrSlot begin_frame();
  // Waits until the flip's time, less the flip lead. Returns at once for a late frame.
  void wait_for_flip(const VrrSlot& slot);
  // After the present: the frame's work, for the budget, and when the present call returned.
  void end_frame(const VrrSlot& slot, const WorkSample& work, double flipped);

  // Refresh k (0 = the frame's own flip) when a frame is several refreshes `step` apart.
  static double refresh_time(const VrrSlot& slot, int k, double step) { return slot.flip_deadline + k * step; }
  // Whether refresh k can still land on its time (the last flip is far enough behind). When it cannot
  // (after a late frame), skip it: pushing it back would push every later one back too, since N x the
  // game's rate sits right under the screen's top rate and leaves no room to catch up.
  bool refresh_on_time(const VrrSlot& slot, int k, double step) const;
  void wait_for_refresh(const VrrSlot& slot, int k, double step);
  void note_refresh(const VrrSlot& slot, int k, double step, double flipped);
  void note_skipped_refresh() { ++stats_.skipped_refreshes; }

  // How long the present call took (from the wait's end to its return): the flip lead learns from it.
  void note_present(double call_s);
  double flip_lead_s() const;
  double learned_flip_lead_s() const { return learned_lead_s_; }

  FrameBudget& budget() { return budget_; }
  const VrrConfig& config() const { return cfg_; }
  void set_config(const VrrConfig& cfg) { cfg_ = cfg; }
  const VrrStats& stats() const { return stats_; }
  void reset_stats() { stats_ = VrrStats{}; }
  double now() { return clock_.now(); }

 private:
  void wait_until(double t);
  void wait_to_flip(double t);   // until t (less the flip lead), and not before one refresh after the last flip
  double last_flip_ = -1.0;   // when the last flip was to land

  Clock& clock_;
  FrameBudget budget_;
  VrrConfig cfg_;
  VrrStats stats_;
  double oversleep_ = 0.0;
  double lead_samples_[63] = {};
  int lead_next_ = 0, lead_count_ = 0;
  double learned_lead_s_ = 0.0;
};

}  // namespace crt
