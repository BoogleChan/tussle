// Frame delay: the lowest input-to-screen latency, with tears kept where nobody sees them.
//
// With an Immediate (no-vsync) present the flip happens the moment the frame is presented. A flip
// is invisible anywhere in the HIDDEN WINDOW: the last few picture lines (bottom overscan), all of
// vertical blanking, and the first few lines of the next field (top overscan). So:
//
//  - Each frame STARTS as late as the measured work allows to still finish by the END of the
//    hidden window (deadline: the next field's line `top_overscan_lines`). Input is read then.
//  - A frame that finishes BEFORE the window waits for its start (wait_for_flip_window), so it does
//    not tear the lower picture. That costs nothing at the top of the picture, where the new frame
//    appears at the same moment either way.
//  - A frame that finishes LATE is presented at once: it tears, but its fresher input reaches the
//    screen as early as possible. No field is ever skipped to hide a tear.
//  - After an overrun the next frame starts at once (late) and the loop is back on the grid the
//    frame after; the game never runs slower than the CRT to "recover".
//
// Loop, once per refresh:
//
//   Slot slot = delay.begin_frame();      // sleeps/spins until the start time
//   read pads; step Slippi netcode (rollback included); simulate; render;
//   wait for the GPU to finish the frame;
//   delay.wait_for_flip_window(slot);     // only waits if the frame is early
//   Present (Immediate);                  // this is the flip
//   delay.end_frame(slot, sample, clock.now());
//
// Timing is kept as a grid: every scanline reading taken while the beam is in the picture fixes
// when the current field started, and the measured period carries it across vblank, where the
// driver's line number is not meaningful.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <string>

#include "crt/beam.h"
#include "crt/frame_budget.h"
#include "crt/scan_timing.h"

namespace crt {

struct FrameDelayConfig {
  int top_overscan_lines = 6;     // first picture lines hidden by the CRT; a flip there is invisible
  int bottom_overscan_lines = 0;  // last picture lines hidden by the CRT; 0: flips wait for vblank
                                  // (on the first test CRT the bottom lines were visible)
  int flip_window_delay_lines = 3;  // and then wait this many lines more before a flip: a margin for
                                    // drivers whose line count is a little off the real picture.
                                    // Raise it if a tear shows at the very bottom. Costs no latency.
  double spin_s = 0.0015;         // stop sleeping this long before a target time, then poll
  double max_sleep_s = 0.004;     // re-read the beam at least this often while sleeping
  int max_catch_up_fields = 2;    // behind the grid by more than this: re-anchor instead of racing
  // true: one frame per refresh (a CRT, a 60 Hz panel), each aimed at the refresh after the last.
  // false: frames come on their own clock (a 60 Hz game on a faster panel): each aims at the first
  // refresh it can still reach from when begin_frame is called, and nothing is caught up.
  bool every_refresh = true;
  // every_refresh with a stride: one frame every this many refreshes, each aimed at the refresh that
  // many after the last one's (a flat panel's CRT beam simulator, which shows one frame over N
  // refreshes and flips each of them in its blank: wait_for_refresh_window).
  int refreshes_per_frame = 1;
  // Flip lead: start the present this long before the window opens, so that the flip lands in it
  // (the present call takes time to take effect; a panel's blank can be shorter than that). The
  // lead is the median of the recent present calls (note_present), less half the window (the flip
  // aimed at its middle), when learn_flip_lead is on, plus
  // flip_lead_offset_s (the player's own nudge: positive flips earlier, negative later). A CRT's
  // hidden window is wide enough without it: off there, as before.
  bool learn_flip_lead = false;
  double flip_lead_offset_s = 0;
  // Latched flips: the presents are V-Synced, so the display itself flips at the start of its blank and
  // nothing can tear or land a little off; frame delay only decides when each present is handed over: at
  // most one at a time, after the last one's flip (wait_for_latch), so no queue builds. For a panel whose
  // blank (0.1 ms at 1440p 300 Hz) is shorter than the present call's own jitter. A frame must then be
  // ready latch_margin_s before the blank instead of by its end.
  bool latched = false;
  double latch_margin_s = 0.0004;
};

struct Slot {
  double start_time = 0;     // begin_frame returned: read input now
  double flip_deadline = 0;  // end of the hidden window
  double window_start = 0;   // start of the hidden window
  int start_line = -1;       // field line (estimated from the grid) at start_time
  bool late = false;         // started after its planned time (the previous frame overran)
  bool beam_lost = false;    // the scanline source failed; this slot is timed by the clock only
  int pushed = 0;            // latched: refreshes the slot was moved on by, its frame not ready (plan_cycle)
};

struct FrameRecord {
  double planned_s = 0;   // flip_deadline - start_time
  double margin_s = 0;    // flip_deadline - flip time; negative = late, torn
  int tear_line = -1;     // the visible line the flip tore at (-1: inside the hidden window)
  double window_wait_s = 0;  // how long the finished frame waited for the hidden window
  bool missed = false;
};

struct FrameDelayStats {
  long frames = 0, misses = 0, visible_tears = 0, late_starts = 0, resyncs = 0, beam_errors = 0;
  long work_late = 0;     // late flips whose frame was not ready by the deadline (the budget's concern)
  long present_late = 0;  // late flips whose frame was ready, but the present call itself ran late
  double sum_planned_s = 0, max_planned_s = 0, sum_window_wait_s = 0;
  int last_tear_line = -1;
  double mean_planned_s() const { return frames ? sum_planned_s / frames : 0; }
  double mean_window_wait_s() const { return frames ? sum_window_wait_s / frames : 0; }
};

// What the debug overlay draws (field lines; the renderer scales them to the picture).
struct FlipMarker {
  int start_line = 0;          // where work starts; may be inside vblank
  int window_start_line = 0;   // the hidden window opens here (this field)...
  int deadline_line = 0;       // ...and closes here (next field)
  int last_tear_line = -1;     // where the last late frame tore
  int active_lines = 0;
  double budget_ms = 0;
  long misses = 0;
};

class FrameDelay {
 public:
  FrameDelay(ScanlineSource& src, Clock& clock, const ScanTiming& timing, const CounterMap& map,
             const FrameDelayConfig& cfg = {}, const BudgetConfig& budget = {});

  Slot begin_frame();
  // The frame is finished on the GPU: wait until the beam is in the hidden window, if it is not
  // there yet. Returns at once inside the window, or when late (the flip will tear; that beats
  // waiting a field).
  void wait_for_flip_window(const Slot& slot);
  // The k-th refresh after the slot's (refreshes_per_frame > 1: the frame's later flips). Its hidden
  // window and deadline are the slot's, k periods on; wait_for_refresh_window(slot, 0) is
  // wait_for_flip_window without its bookkeeping. Returns at once when the window is open or past.
  double refresh_deadline(const Slot& slot, int k) const { return slot.flip_deadline + k * timing_.period_s; }
  double refresh_window_start(const Slot& slot, int k) const { return slot.window_start + k * timing_.period_s; }
  void wait_for_refresh_window(const Slot& slot, int k);
  double now() const { return clock_.now(); }
  // Latched flips (FrameDelayConfig::latched), a frame shown over several refreshes (the beam simulator).
  // plan_cycle, once a frame, just before refresh 0 is drawn: moves the slot on when the frame cannot make
  // its refresh any more (cost_s: the time still needed), picks the refresh the NEXT frame flips at
  // (begin_frame aims there), and returns how many refreshes this one gets. That is n, unless next_tick
  // (when the next frame may start; negative: any time) has drifted out of reach: then one more or one
  // less, and not back again until it has drifted half a refresh, so noise in the budget cannot make
  // the count flicker. shift: make this cycle that many refreshes longer (or shorter), for LCD protection. The
  // caller moves its clock, next_tick included, by the same time, so no frame waits longer than before.
  // not_before: a refresh with this deadline or earlier is taken (the last picture was shown again in it while
  // this frame was late); the slot moves on past it. 0: none.
  int plan_cycle(Slot& slot, int n, double next_tick, double cost_s, int shift = 0, double not_before = 0);
  double latch_by(const Slot& slot, int k) const { return refresh_deadline(slot, k) - latch_lead_s(); }
  void wait_for_latch(const Slot& slot, int k);   // until refresh k - 1 is on its way out
  // How long a present call took (from the wait's return to the call's return), for the flip lead.
  void note_present(double call_s);
  double flip_lead_s() const;          // what the waits use now (learned + offset, clamped)
  double learned_flip_lead_s() const { return learned_lead_s_; }
  // `flip_time`: right after the present call. `sample` is the work up to the finished frame:
  // not the window wait, and not the present call, which no earlier start can speed up.
  FrameRecord end_frame(const Slot& slot, const WorkSample& sample, double flip_time);

  // New hidden lines and flip wait, applied from the next frame (a live calibration, the tear test).
  // The values are clamped as in the constructor; config() gives them back as applied.
  void set_config(const FrameDelayConfig& cfg);
  const FrameDelayConfig& config() const { return cfg_; }
  void reset_stats() { stats_ = FrameDelayStats{}; }

  int start_line() const;  // for the current budget
  int window_start_line() const {
    return timing_.active_lines - cfg_.bottom_overscan_lines + cfg_.flip_window_delay_lines;
  }
  int deadline_line() const { return cfg_.top_overscan_lines; }  // in the next field
  double hidden_window_s() const;
  FlipMarker marker() const;
  const ScanTiming& timing() const { return timing_; }
  const FrameDelayStats& stats() const { return stats_; }
  FrameBudget& budget() { return budget_; }

 private:
  bool read_phase(double* now);  // one reading; updates the grid when the beam is in the picture
  int line_at(double t) const;   // field line on the grid at time t (-1 without a grid)
  void wait_until(double t);     // sleep, then spin; refines the grid while spinning
  Slot clock_only_slot();
  double latch_lead_s() const { return cfg_.latched ? hidden_window_s() + cfg_.latch_margin_s : 0.0; }

  ScanlineSource& src_;
  Clock& clock_;
  ScanTiming timing_;
  CounterMap map_;
  FrameDelayConfig cfg_;
  FrameBudget budget_;
  FrameDelayStats stats_;
  double field_start_ = 0;  // when a field started, per the latest reading in the picture
  bool have_grid_ = false;
  double last_deadline_ = 0;
  double planned_deadline_ = 0;   // latched: the next frame's refresh, from plan_cycle (0: none)
  double window_wait_ = 0;  // this frame's wait in wait_for_flip_window
  double ready_time_ = 0;   // when the frame was finished (wait_for_flip_window was called)
  double oversleep_ = 0;    // worst recent timer oversleep, decaying
  double lead_samples_[63] = {};   // the recent present calls (note_present), a ring
  int lead_count_ = 0, lead_next_ = 0;
  double learned_lead_s_ = 0;      // their median
};

// Measures the real refresh period and how the driver counts lines, by watching the beam for
// `seconds`, after letting the display settle for `settle_s` (the first second or so after a
// mode switch is irregular). Run once after the mode switch, before the first frame.
//  - period: the median vblank-to-vblank interval, refined by the mean of the intervals near it;
//    accepted only within 1% of the mode's own period (a wrong period puts every flip off);
//  - counter: how fast it advances per scanned line (1 or 2) and how far it goes.
struct Calibration {
  bool ok = false;
  std::string note;
  ScanTiming timing;          // nominal timing with the measured period
  CounterMap map;
  double measured_period_s = 0;
  int periods_seen = 0;
  int max_visible_counter = -1;
  double counts_per_line = 0;  // measured counter speed
};
Calibration calibrate(ScanlineSource& src, Clock& clock, const ScanTiming& nominal, double seconds = 1.0,
                      double settle_s = 0.0);

}  // namespace crt
