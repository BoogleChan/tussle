// SPDX-License-Identifier: GPL-3.0-or-later
#include "crt/frame_delay.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

namespace crt {

FrameDelay::FrameDelay(ScanlineSource& src, Clock& clock, const ScanTiming& timing, const CounterMap& map,
                       const FrameDelayConfig& cfg, const BudgetConfig& budget)
    : src_(src), clock_(clock), timing_(timing), map_(map), cfg_(cfg), budget_(budget) {
  set_config(cfg);
}

void FrameDelay::set_config(const FrameDelayConfig& cfg) {
  cfg_ = cfg;
  const int cap = timing_.active_lines / 8;
  cfg_.top_overscan_lines = std::max(0, std::min(cfg_.top_overscan_lines, cap));
  cfg_.bottom_overscan_lines = std::max(0, std::min(cfg_.bottom_overscan_lines, cap));
  cfg_.flip_window_delay_lines = std::max(0, std::min(cfg_.flip_window_delay_lines, timing_.blank_lines() - 1));
  cfg_.max_catch_up_fields = std::max(0, cfg_.max_catch_up_fields);
  cfg_.refreshes_per_frame = std::max(1, std::min(cfg_.refreshes_per_frame, 16));
}

double FrameDelay::hidden_window_s() const {
  return timing_.seconds_for(cfg_.bottom_overscan_lines + timing_.blank_lines() + cfg_.top_overscan_lines -
                             cfg_.flip_window_delay_lines);
}

int FrameDelay::start_line() const {
  return timing_.wrap(timing_.period_lines + cfg_.top_overscan_lines - timing_.lines_for(budget_.budget_s()));
}

FlipMarker FrameDelay::marker() const {
  FlipMarker m;
  m.start_line = start_line();
  m.window_start_line = window_start_line();
  m.deadline_line = deadline_line();
  m.last_tear_line = stats_.last_tear_line;
  m.active_lines = timing_.active_lines;
  m.budget_ms = budget_.budget_s() * 1000.0;
  m.misses = stats_.misses;
  return m;
}

bool FrameDelay::read_phase(double* now) {
  const ScanState s = src_.read();
  *now = clock_.now();
  if (!s.ok) return false;
  if (!s.in_vblank) {
    const int line = timing_.wrap(map_.field_line(s.counter));
    field_start_ = *now - (line + 0.5) * timing_.line_s();
    have_grid_ = true;
  }
  return true;
}

int FrameDelay::line_at(double t) const {
  if (!have_grid_) return -1;
  const double x = (t - field_start_) / timing_.period_s;
  return timing_.wrap(static_cast<int>((x - std::floor(x)) * timing_.period_lines));
}

void FrameDelay::wait_until(double t) {
  for (;;) {
    double now;
    read_phase(&now);  // refines the grid; the clock decides
    if (now >= t) return;
    // Stop sleeping early enough that the timer's worst recent oversleep still lands before `t`.
    const double remaining = t - now;
    const double spin = std::max(cfg_.spin_s, oversleep_ + 0.0002);
    if (remaining > spin) {
      const double want = std::min(remaining - spin, cfg_.max_sleep_s);
      const double before = clock_.now();
      clock_.sleep_for(want);
      const double over = clock_.now() - before - want;
      oversleep_ = std::max(over, oversleep_ * 0.999);
    }
  }
}

Slot FrameDelay::clock_only_slot() {
  const double now = clock_.now();
  const double budget = budget_.budget_s() + latch_lead_s();
  double deadline = now + budget;
  if (last_deadline_ > 0) {
    const double step = cfg_.refreshes_per_frame * timing_.period_s;
    deadline = last_deadline_ + step;
    while (deadline - budget < now - cfg_.max_catch_up_fields * step) deadline += step;
  }
  const double start = deadline - budget;
  if (start > now) clock_.sleep_for(start - now);
  Slot s;
  s.start_time = clock_.now();
  s.flip_deadline = deadline;
  s.window_start = deadline - hidden_window_s();
  s.start_line = -1;
  s.late = s.start_time - start > 2 * timing_.line_s();
  s.beam_lost = true;
  window_wait_ = 0;
  return s;
}

Slot FrameDelay::begin_frame() {
  const double entered = clock_.now();
  const double period = timing_.period_s;
  const double budget = budget_.budget_s() + latch_lead_s();
  const double past_vblank_s = timing_.seconds_for(cfg_.top_overscan_lines);
  // The deadline this frame aims for, before snapping it to the grid: the slot after the previous
  // frame's. Kept across iterations so phase refinements cannot move it by a field.
  const double stride = (cfg_.every_refresh ? cfg_.refreshes_per_frame : 1) * period;
  double anchor = cfg_.every_refresh && last_deadline_ > 0 ? last_deadline_ + stride : 0;
  if (cfg_.latched) {
    anchor = planned_deadline_ > entered ? planned_deadline_ : 0;   // plan_cycle's choice; past: the next in reach
    planned_deadline_ = 0;                                          // used once
  }

  for (;;) {
    double now;
    if (!read_phase(&now) || now - entered > stride + 1.5 * period) {
      ++stats_.beam_errors;
      return clock_only_slot();
    }
    if (!have_grid_) continue;  // first call, beam in vblank: keep reading until the picture starts

    // Deadline of the field we are in now: the next field's start plus the hidden top lines.
    const double k = std::floor((now - field_start_) / period);
    double target = field_start_ + (k + 1) * period + past_vblank_s;
    const double next_reachable = (target - budget < now) ? target + period : target;
    if (anchor == 0) {
      anchor = next_reachable;  // first frame
    } else if (anchor < now - cfg_.max_catch_up_fields * stride) {
      anchor = next_reachable;  // a long stall: re-anchor rather than race through old slots
      ++stats_.resyncs;
    }
    target += std::round((anchor - target) / period) * period;  // snap to the grid

    const double start = target - budget;
    if (now >= start) {
      // On time, or behind after an overrun: either way start now. Never wait a field to hide a
      // tear; a late frame is presented at once and the next one is back on the grid.
      Slot slot;
      slot.start_time = now;
      slot.flip_deadline = target;
      slot.window_start = target - hidden_window_s();
      slot.start_line = line_at(now);
      // Two lines, but never less than a scanline reading and a wake-up take (a 1440p 300 Hz line is 2 us:
      // every frame counted as late, and the budget then ignored every miss).
      slot.late = now - start > std::max(2 * timing_.line_s(), 50e-6);
      if (slot.late) ++stats_.late_starts;
      window_wait_ = 0;
      return slot;
    }
    wait_until(start);
  }
}

double FrameDelay::flip_lead_s() const {
  // Learning: aim the landing at the middle of the window rather than its first line, so that the
  // present call's jitter has room on both sides (on a panel a flip anywhere in the blank shows at
  // the same moment: the next refresh's first line).
  const double mid = cfg_.learn_flip_lead ? std::max(0.0, 0.5 * hidden_window_s() - timing_.line_s()) : 0.0;
  const double lead = (cfg_.learn_flip_lead ? learned_lead_s_ - mid : 0.0) + cfg_.flip_lead_offset_s;
  // Never so early that the flip lands a quarter refresh into the picture, never later than the window.
  return std::max(-hidden_window_s(), std::min(lead, 0.25 * timing_.period_s));
}

void FrameDelay::note_present(double call_s) {
  if (!cfg_.learn_flip_lead) return;
  lead_samples_[lead_next_] = std::max(0.0, std::min(call_s, 0.25 * timing_.period_s));
  lead_next_ = (lead_next_ + 1) % 63;
  if (lead_count_ < 63) ++lead_count_;
  // The median: a driver stall now and then does not drag every flip earlier.
  double v[63];
  std::copy(lead_samples_, lead_samples_ + lead_count_, v);
  std::nth_element(v, v + lead_count_ / 2, v + lead_count_);
  learned_lead_s_ = v[lead_count_ / 2];
}

void FrameDelay::wait_for_refresh_window(const Slot& slot, int k) {
  const double open = refresh_window_start(slot, k) + timing_.line_s() - flip_lead_s();
  if (clock_.now() < open) wait_until(open);
}

int FrameDelay::plan_cycle(Slot& slot, int n, double next_tick, double cost_s, int shift, double not_before) {
  const double period = timing_.period_s;
  double next = slot.flip_deadline + (n + shift) * period;
  const double missed_by = clock_.now() + cost_s - latch_by(slot, 0);
  if (missed_by > 0) {
    slot.pushed = static_cast<int>(std::ceil(missed_by / period));
    slot.flip_deadline += slot.pushed * period;
    slot.window_start += slot.pushed * period;
  }
  while (slot.flip_deadline < not_before + 0.5 * period) {
    ++slot.pushed;
    slot.flip_deadline += period;
    slot.window_start += period;
  }
  if (next_tick >= 0) {
    // How long the next frame would wait after its tick before starting. Under 0 it could not make that
    // refresh; over 1.5 refreshes an earlier one is well in reach.
    auto wait = [&] { return next - latch_lead_s() - budget_.budget_s() - next_tick; };
    while (wait() < 0) next += period;
    while (wait() > 1.5 * period) next -= period;
  }
  int count = static_cast<int>(std::lround((next - slot.flip_deadline) / period));
  count = std::max(1, std::min(count, 2 * n));
  planned_deadline_ = slot.flip_deadline + count * period;
  return count;
}

void FrameDelay::wait_for_latch(const Slot& slot, int k) {
  const double before = clock_.now();
  const double open = refresh_deadline(slot, k - 1) + 0.15 * timing_.period_s;
  if (before < open) wait_until(open);
  if (k == 0) {
    ready_time_ = before;
    window_wait_ = clock_.now() - before;
  }
}

void FrameDelay::wait_for_flip_window(const Slot& slot) {
  // One line of guard: the grid places the beam to within about half a line. The flip lead starts
  // the present that much earlier, so that it takes effect there.
  const double open = slot.window_start + timing_.line_s() - flip_lead_s();
  const double before = clock_.now();
  ready_time_ = before;
  if (before < open) wait_until(open);
  window_wait_ = clock_.now() - before;
}

FrameRecord FrameDelay::end_frame(const Slot& slot, const WorkSample& sample, double flip_time) {
  FrameRecord r;
  r.margin_s = slot.flip_deadline - flip_time;
  r.missed = r.margin_s < 0;
  if (cfg_.latched) {   // handed over after the blank began, or moved on: a refresh late, never torn
    r.margin_s = slot.window_start - flip_time;
    r.missed = r.margin_s < 0 || slot.pushed > 0;
  }
  // Input to flip: the deadline when on time, the actual flip when late.
  r.planned_s = (r.missed ? flip_time : slot.flip_deadline) - slot.start_time;
  if (!cfg_.latched && (r.missed || flip_time < slot.window_start)) {
    // Off the planned window; still invisible if it happened to land in some field's hidden lines.
    const int line = line_at(flip_time);
    const bool hidden = line >= timing_.active_lines - cfg_.bottom_overscan_lines ||
                        (line >= 0 && line < cfg_.top_overscan_lines);
    if (!hidden) {
      r.tear_line = line;
      ++stats_.visible_tears;
      stats_.last_tear_line = line;
    }
  }

  // Why was it late? Not ready by the deadline: the work took longer than planned (the budget's
  // business). Ready in time but the present call ran past the deadline: a driver stall that no
  // earlier start could have avoided, since a finished frame waits for the window anyway.
  const double ready = ready_time_ > 0 ? ready_time_ : flip_time;
  const bool work_late = cfg_.latched ? slot.pushed > 0 || ready > slot.window_start : ready > slot.flip_deadline;
  if (r.missed) ++(work_late ? stats_.work_late : stats_.present_late);
  ready_time_ = 0;
  // A frame that started late inherited its lateness: it says nothing about how long work takes.
  budget_.record(sample, r.missed && work_late && !slot.late);
  last_deadline_ = slot.flip_deadline;

  ++stats_.frames;
  if (r.missed) ++stats_.misses;
  stats_.sum_planned_s += r.planned_s;
  stats_.max_planned_s = std::max(stats_.max_planned_s, r.planned_s);
  stats_.sum_window_wait_s += window_wait_;
  r.window_wait_s = window_wait_;
  return r;
}

Calibration calibrate(ScanlineSource& src, Clock& clock, const ScanTiming& nominal, double seconds,
                      double settle_s) {
  Calibration c;
  c.timing = nominal;
  if (!nominal.valid()) {
    c.note = "the mode's timing is not valid";
    return c;
  }
  if (settle_s > 0) clock.sleep_for(settle_s);

  std::vector<double> edges, speeds;
  bool prev_vblank = true;  // ignore a vblank already in progress at the start
  // Counter speed: from a reading early in the visible picture to one at least 20 lines later
  // in the same field.
  double seg_t = 0;
  int seg_c = 0;
  bool seg = false;
  int errors = 0, reads = 0;
  const double line_s = nominal.line_s();
  const double t0 = clock.now();
  while (clock.now() - t0 < seconds) {
    const ScanState s = src.read();
    const double t = clock.now();
    ++reads;
    if (!s.ok) {
      ++errors;
      seg = false;
      continue;
    }
    if (s.in_vblank) {
      if (!prev_vblank) edges.push_back(t);
      seg = false;
    } else {
      c.max_visible_counter = std::max(c.max_visible_counter, s.counter);
      if (!seg || s.counter < seg_c) {
        seg = true;
        seg_t = t;
        seg_c = s.counter;
      } else if (t - seg_t > 20 * line_s) {
        speeds.push_back((s.counter - seg_c) / ((t - seg_t) / line_s));
        seg_t = t;
        seg_c = s.counter;
      }
    }
    prev_vblank = s.in_vblank;
  }

  char buf[256];
  auto median = [](std::vector<double> v) {
    if (v.empty()) return 0.0;
    std::sort(v.begin(), v.end());
    return v[v.size() / 2];
  };
  if (reads == 0 || errors * 2 > reads) {
    c.note = "the driver did not report the scanline";
    return c;
  }
  if (edges.size() < 5) {
    c.note = "no regular vertical blank seen";
    return c;
  }
  std::vector<double> intervals;
  for (size_t i = 1; i < edges.size(); ++i) intervals.push_back(edges[i] - edges[i - 1]);
  const double med = median(intervals);
  double sum = 0;
  int n = 0;
  for (double d : intervals)
    if (std::fabs(d - med) < 0.02 * med) {
      sum += d;
      ++n;
    }
  c.periods_seen = n;
  c.measured_period_s = n ? sum / n : med;
  c.counts_per_line = median(speeds);

  // Counter mapping, from its speed and its range.
  if (c.counts_per_line > 1.5) {
    c.map.scale = 2;
  } else {
    c.map = counter_map_from_max(nominal, c.max_visible_counter);
  }
  const char* counter = c.map.scale == 2 ? "frame lines, 2 counts per line"
                        : c.map.field_split ? "whole frame, field 2 continues"
                                            : "per field";

  const double ratio = c.measured_period_s / nominal.period_s;
  if (std::fabs(ratio - 1.0) < 0.01) {
    c.timing.period_s = c.measured_period_s;
    c.ok = true;
  } else if (std::fabs(ratio - 2.0) < 0.02 && (c.map.field_split || c.map.scale == 2)) {
    // The driver flags vblank once per frame; the counter still places both fields.
    c.timing.period_s = c.measured_period_s / 2;
    c.ok = true;
  }
  std::snprintf(buf, sizeof buf,
                "%s: measured %.4f Hz (mode %.4f Hz) over %d periods; counter %s (%.2f per line, max %d)",
                c.ok ? "ok" : "the measured refresh does not match the mode", 1.0 / c.measured_period_s,
                nominal.hz(), c.periods_seen, counter, c.counts_per_line, c.max_visible_counter);
  c.note = buf;
  return c;
}

}  // namespace crt
