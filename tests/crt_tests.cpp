// Tests for the CRT display module, run against a simulated beam.
// SPDX-License-Identifier: GPL-3.0-or-later
#include <cmath>
#include <cstdio>
#include <functional>
#include <random>
#include <string>
#include <vector>

#include "crt/frame_budget.h"
#include "crt/frame_delay.h"
#include "crt/vrr_pacer.h"
#include "crt/scan_timing.h"
#include "sim_beam.h"

namespace {

int g_failed = 0, g_checks = 0;
#define CHECK(cond)                                                       \
  do {                                                                    \
    ++g_checks;                                                           \
    if (!(cond)) {                                                        \
      ++g_failed;                                                         \
      std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);       \
    }                                                                     \
  } while (0)
#define CHECK_NEAR(a, b, tol) CHECK(std::fabs((a) - (b)) <= (tol))

// 640x480i at 59.94 Hz: 525 lines, 15,734.27 Hz line rate.
crt::ModeLine mode_480i() {
  crt::ModeLine m;
  m.width = 640;
  m.height = 480;
  m.vtotal = 525;
  m.hfreq_hz = 15734.2657;
  m.interlaced = true;
  return m;
}

void test_scan_timing() {
  const crt::ScanTiming t = crt::timing_from_mode(mode_480i());
  CHECK(t.valid());
  CHECK(t.period_lines == 263);
  CHECK(t.active_lines == 240);
  CHECK_NEAR(t.hz(), 59.94, 0.005);
  CHECK(t.lines_for(0) == 0);
  CHECK(t.lines_for(t.line_s()) == 1);
  CHECK(t.lines_for(t.line_s() * 1.01) == 2);
  CHECK(t.wrap(-1) == 262);
  CHECK(t.wrap(263) == 0);
  CHECK(t.lines_until(250, 10) == 23);
  CHECK(t.in_span(5, 250, 10));     // wraps
  CHECK(!t.in_span(100, 250, 10));
  CHECK(t.in_span(200, 180, 240));
  CHECK(!t.in_span(240, 180, 240));  // end is exclusive

  crt::ModeLine p = mode_480i();
  p.interlaced = false;
  p.height = 240;
  p.vtotal = 262;
  const crt::ScanTiming tp = crt::timing_from_mode(p);
  CHECK(tp.period_lines == 262 && tp.active_lines == 240);
  CHECK_NEAR(tp.hz(), 60.05, 0.01);

  // Counter mapping.
  CHECK(crt::counter_map_from_max(t, 239).field_split == 0);
  const crt::CounterMap frame = crt::counter_map_from_max(t, 502);
  CHECK(frame.field_split == 263);
  CHECK(frame.field_line(300) == 37);
  CHECK(frame.field_line(100) == 100);
}

void test_budget() {
  crt::BudgetConfig cfg;
  cfg.initial_s = 0.010;
  crt::FrameBudget b(cfg);
  crt::WorkSample s;
  s.sim_s = 0.0003;
  s.other_s = 0.0010;
  for (int i = 0; i < 2000; ++i) b.record(s, false);
  const double offline_target = (0.0010 + 0.0003) * 1.15 + 0.0005;
  CHECK_NEAR(b.target_s(), offline_target, 1e-6);
  CHECK_NEAR(b.budget_s(), offline_target, 1e-6);  // shrank all the way at 20 us per frame

  b.set_reserve_sim_frames(8);  // online: room for a 7-frame rollback
  const double online_target = (0.0010 + 0.0003 * 8) * 1.15 + 0.0005;
  CHECK_NEAR(b.budget_s(), online_target, 1e-6);  // rises at once

  // A lone miss (a spike) does not raise the plan...
  crt::WorkSample slow = s;
  slow.other_s = 0.006;
  const double before_spike = b.budget_s();
  b.record(slow, true);
  CHECK(b.budget_s() <= before_spike + 1e-4);
  // ...three within a second do: the work got slower. Then the plan covers it and holds.
  b.record(slow, true);
  b.record(slow, true);
  const double after_miss = b.budget_s();
  CHECK(after_miss >= 0.006 * 1.15);
  for (int i = 0; i < cfg.hold_after_miss - 1; ++i) b.record(s, false);
  CHECK_NEAR(b.budget_s(), after_miss, 1e-9);  // held
  for (int i = 0; i < 50; ++i) b.record(s, false);
  CHECK(b.budget_s() < after_miss);  // coming down again
  CHECK(b.misses() == 3);

  // A stall longer than any plan is counted but does not move the plan.
  const double before_stall = b.budget_s();
  crt::WorkSample huge;
  huge.other_s = 0.5;
  b.record(huge, true);
  CHECK(b.outliers() == 1);
  CHECK(b.misses() == 4);
  CHECK_NEAR(b.budget_s(), before_stall, 1e-9);
  // ...unless the machine is that slow all the time: then plan the maximum.
  for (int i = 0; i < 20; ++i) b.record(huge, true);
  CHECK_NEAR(b.budget_s(), cfg.max_s, 1e-12);
}

struct LoopResult {
  long frames = 0, misses = 0, double_starts = 0, late = 0, tears = 0, true_tears = 0, resyncs = 0;
  long work_late = 0, present_late = 0;
  double mean_planned = 0, mean_window_wait = 0;
  double max_deadline_err_lines = 0;  // grid deadline vs the simulated beam's true deadline
};

// Runs the frame loop against the simulated beam with a work model.
LoopResult run_loop(sim::World& w, int frames, int reserve, const std::function<crt::WorkSample(std::mt19937&)>& work,
                    int top_overscan = 6, const std::function<double(std::mt19937&)>& present = nullptr) {
  sim::Clock clock(w);
  sim::Beam beam(w);
  crt::FrameDelayConfig dcfg;
  dcfg.top_overscan_lines = top_overscan;
  crt::BudgetConfig bcfg;
  bcfg.reserve_sim_frames = reserve;
  const crt::Calibration cal = crt::calibrate(beam, clock, w.field, 0.5);
  crt::FrameDelay fd(beam, clock, cal.timing, cal.map, dcfg, bcfg);
  std::mt19937 rng(11);
  LoopResult r;
  double prev_deadline = 0;
  for (int i = 0; i < frames; ++i) {
    const crt::Slot slot = fd.begin_frame();
    {
      // The true deadline: the next field's start on the simulated beam, plus the hidden lines.
      const double P = w.field.period_s;
      const double fs = std::floor((slot.start_time + w.phase) / P) * P - w.phase;
      const double truth = fs + P + top_overscan * w.field.line_s();
      if (!slot.late)  // a late slot's deadline is already behind it
        r.max_deadline_err_lines = std::max(r.max_deadline_err_lines, std::fabs(slot.flip_deadline - truth) / w.field.line_s());
    }
    if (prev_deadline > 0 && slot.flip_deadline - prev_deadline < 0.5 * w.field.period_s) ++r.double_starts;
    prev_deadline = slot.flip_deadline;
    const crt::WorkSample s = work(rng);
    clock.advance(s.sim_s + s.other_s);
    fd.wait_for_flip_window(slot);
    if (present) clock.advance(present(rng));  // the present call (a driver stall here and there)
    const double flip = clock.now();
    // Where the beam really was at the flip: inside the hidden window, or a visible tear?
    {
      const double P = w.field.period_s;
      const double x = flip + w.phase;
      const int line = static_cast<int>((x - std::floor(x / P) * P) / w.field.line_s());
      const bool hidden = line >= w.field.active_lines || line < top_overscan;  // bottom overscan 0
      if (!hidden) ++r.true_tears;
    }
    fd.end_frame(slot, s, flip);
  }
  const auto& st = fd.stats();
  r.frames = st.frames;
  r.misses = st.misses;
  r.late = st.late_starts;
  r.tears = st.visible_tears;
  r.resyncs = st.resyncs;
  r.work_late = st.work_late;
  r.present_late = st.present_late;
  r.mean_window_wait = st.mean_window_wait_s();
  r.mean_planned = st.mean_planned_s();
  return r;
}

void report(const char* name, const LoopResult& r, const sim::World& w) {
  const double hidden = 6 * w.field.line_s();
  std::printf("  %s: %ld frames, %ld missed, %ld visible tears (%ld on the beam), %ld late starts, %ld resyncs | "
              "input-to-top-of-picture %.2f ms | early frames waited %.2f ms on average | deadline error <= %.1f lines\n",
              name, r.frames, r.misses, r.tears, r.true_tears, r.late, r.resyncs, (r.mean_planned - hidden) * 1000,
              r.mean_window_wait * 1000, r.max_deadline_err_lines);
}

void test_calibration() {
  const char* names[] = {"per-field counter", "whole-frame counter", "vblank once per frame",
                         "frame-line counter (2 per line)", "irregular vblank after the mode switch"};
  for (int mode = 0; mode < 5; ++mode) {
    sim::World w;
    w.field = crt::timing_from_mode(mode_480i());
    w.field.period_s *= 1.0004;  // the real refresh is a hair off nominal
    w.frame_counter = mode == 1 || mode == 2;
    w.vblank_once_per_frame = mode == 2;
    w.frame_line_counter = mode == 3;
    if (mode == 4) w.flaky_until = w.t + 10;  // the whole measurement, no settling
    sim::Clock clock(w);
    sim::Beam beam(w);
    const crt::Calibration c = crt::calibrate(beam, clock, crt::timing_from_mode(mode_480i()), 1.0);
    std::printf("  calibration, %s: %s\n", names[mode], c.note.c_str());
    CHECK(c.ok);
    CHECK_NEAR(c.timing.period_s, w.field.period_s, 2e-6);
    CHECK(c.map.field_split == (mode == 1 || mode == 2 ? 263 : 0));
    CHECK(c.map.scale == (mode == 3 ? 2 : 1));
  }
  // A refresh 3.6% off the mode (what an irregular first second once produced) is refused.
  sim::World w;
  w.field = crt::timing_from_mode(mode_480i());
  w.field.period_s *= 1.036;
  sim::Clock clock(w);
  sim::Beam beam(w);
  const crt::Calibration c = crt::calibrate(beam, clock, crt::timing_from_mode(mode_480i()), 1.0);
  CHECK(!c.ok);
}

void test_frame_line_counter() {
  sim::World w;
  w.field = crt::timing_from_mode(mode_480i());
  w.frame_line_counter = true;
  auto work = [](std::mt19937& rng) {
    std::normal_distribution<double> n(1.0, 0.08);
    crt::WorkSample s;
    s.sim_s = 0.0005 * std::max(0.5, n(rng));
    s.other_s = 0.0010 * std::max(0.5, n(rng));
    return s;
  };
  const LoopResult r = run_loop(w, 6000, 1, work);
  report("frame-line counter", r, w);
  CHECK(r.true_tears == 0);
  CHECK(r.late <= 3);
  CHECK(r.max_deadline_err_lines <= 2);
}

void test_frame_delay_offline() {
  sim::World w;
  w.field = crt::timing_from_mode(mode_480i());
  // Offline: ~1.3 ms of work with jitter.
  auto work = [](std::mt19937& rng) {
    std::normal_distribution<double> n(1.0, 0.08);
    crt::WorkSample s;
    s.sim_s = 0.0003 * std::max(0.5, n(rng));
    s.other_s = 0.0010 * std::max(0.5, n(rng));
    return s;
  };
  const LoopResult r = run_loop(w, 6000, 1, work);
  report("offline", r, w);
  CHECK(r.double_starts == 0);
  CHECK(r.true_tears == r.tears);  // the module's own tear count agrees with the beam
  CHECK(r.true_tears <= 3);
  CHECK(r.misses <= 3);  // only while the budget comes down from its initial value
  CHECK(r.mean_planned < 0.0035);
  CHECK(r.max_deadline_err_lines <= 2);
}

void test_frame_delay_online() {
  sim::World w;
  w.field = crt::timing_from_mode(mode_480i());
  w.frame_counter = true;
  // Online: 10% of ticks roll back 1..7 frames; 0.05% hitch by 5 ms (the OS, not the game).
  auto work = [](std::mt19937& rng) {
    std::uniform_real_distribution<double> u(0, 1);
    std::uniform_int_distribution<int> depth(1, 7);
    std::normal_distribution<double> n(1.0, 0.08);
    crt::WorkSample s;
    s.frames_simulated = u(rng) < 0.10 ? 1 + depth(rng) : 1;
    s.sim_s = 0.00025 * s.frames_simulated * std::max(0.5, n(rng));
    s.other_s = 0.0012 * std::max(0.5, n(rng));
    if (u(rng) < 0.0005) s.other_s += 0.005;
    return s;
  };
  const LoopResult r = run_loop(w, 20000, 8, work, 6);
  report("online", r, w);
  CHECK(r.double_starts == 0);
  CHECK(r.true_tears == r.tears);
  CHECK(r.true_tears == r.misses);  // only late frames tear; early ones wait for the window
  CHECK(r.misses < 30);  // the 5 ms hitches; deep rollbacks never miss
  CHECK(r.mean_planned < 0.006);
}

void test_coarse_timer() {
  sim::World w;
  w.field = crt::timing_from_mode(mode_480i());
  w.oversleep_max_s = 0.0025;  // a system without high-resolution timers
  auto work = [](std::mt19937&) {
    crt::WorkSample s;
    s.sim_s = 0.0003;
    s.other_s = 0.0010;
    return s;
  };
  const LoopResult r = run_loop(w, 6000, 1, work);
  report("coarse timer", r, w);
  CHECK(r.double_starts == 0);
  CHECK(r.misses <= 3);
  CHECK(r.max_deadline_err_lines <= 2);
  CHECK(r.late <= 3);  // the spin window widened to cover the oversleep
}

void test_overrun() {
  sim::World w;
  w.field = crt::timing_from_mode(mode_480i());
  // 1% of frames take most of a field (a stall); the loop must neither start twice for one
  // flip nor lose the grid, and must recover on the next field.
  auto work = [](std::mt19937& rng) {
    std::uniform_real_distribution<double> u(0, 1);
    crt::WorkSample s;
    s.sim_s = 0.0003;
    const double x = u(rng);
    s.other_s = x < 0.005 ? 0.014 : x < 0.01 ? 0.020 : 0.0010;  // 20 ms stalls run into the next slot
    return s;
  };
  const LoopResult r = run_loop(w, 6000, 1, work);
  report("overrun", r, w);
  CHECK(r.double_starts == 0);
  CHECK(r.max_deadline_err_lines <= 2);
  // 14 ms stalls tear once; 20 ms stalls overrun the next slot too, which is then presented at once
  // (torn) instead of waiting a field. No field is skipped.
  CHECK(r.misses >= 60 && r.misses <= 120);
  CHECK(std::labs(r.true_tears - r.tears) <= 2);  // the grid is good to about half a line
  CHECK(r.late >= 15);
  CHECK(r.resyncs == 0);
  CHECK(r.mean_planned < 0.0035);  // stalls do not drag the plan up for everyone
}

void test_long_stall() {
  sim::World w;
  w.field = crt::timing_from_mode(mode_480i());
  long n = 0;
  auto work = [&n](std::mt19937&) {
    crt::WorkSample s;
    s.sim_s = 0.0003;
    s.other_s = (++n % 1000 == 500) ? 0.060 : 0.0010;  // a 60 ms freeze now and then
    return s;
  };
  const LoopResult r = run_loop(w, 3000, 1, work);
  report("long stall", r, w);
  CHECK(r.double_starts <= 3 * 4);  // catching up runs at most max_catch_up_fields frames back to back
  CHECK(r.resyncs == 3);            // then it re-anchors instead of racing through every missed slot
  CHECK(r.max_deadline_err_lines <= 2);
}

void test_driver_spikes() {
  // What the R7 240 showed: the present call itself takes 2.5-4 ms on about 1% of frames.
  sim::World w;
  w.field = crt::timing_from_mode(mode_480i());
  w.frame_line_counter = true;
  auto work = [](std::mt19937& rng) {
    std::uniform_real_distribution<double> u(0, 1);
    crt::WorkSample s;
    s.sim_s = 0.0005;
    s.other_s = 0.0010 + (u(rng) < 0.01 ? 0.0025 + 0.0015 * u(rng) : 0.0);
    return s;
  };
  const LoopResult r = run_loop(w, 20000, 1, work);
  report("driver spikes", r, w);
  CHECK(std::labs(r.true_tears - r.tears) <= 2);
  CHECK(r.double_starts == 0);
  CHECK(r.mean_planned < 0.0030);  // the spikes tear (about 1%), they do not raise everyone's latency
  CHECK(r.tears < 300);
}

void test_present_stalls() {
  // The third hardware run: the present call itself stalls 2.5-4 ms on a few percent of frames.
  // A finished frame waits for the window, so no earlier start helps: the budget must ignore them.
  sim::World w;
  w.field = crt::timing_from_mode(mode_480i());
  w.frame_line_counter = true;
  auto work = [](std::mt19937&) {
    crt::WorkSample s;
    s.sim_s = 0.0005;
    s.other_s = 0.0010;
    return s;
  };
  auto present = [](std::mt19937& rng) {
    std::uniform_real_distribution<double> u(0, 1);
    return u(rng) < 0.03 ? 0.0025 + 0.0015 * u(rng) : 0.00004;
  };
  const LoopResult r = run_loop(w, 20000, 1, work, 6, present);
  report("present stalls", r, w);
  std::printf("    late flips: %ld work late, %ld present late\n", r.work_late, r.present_late);
  CHECK(r.work_late == 0);
  CHECK(r.present_late == r.misses);
  CHECK(r.mean_planned < 0.0025);  // the budget stays at the work's size
  CHECK(std::labs(r.true_tears - r.tears) <= 2);
}

void test_beam_lost() {
  sim::World w;
  w.field = crt::timing_from_mode(mode_480i());
  sim::Clock clock(w);
  sim::Beam beam(w);
  crt::FrameDelay fd(beam, clock, w.field, crt::CounterMap{});
  crt::WorkSample s;
  s.other_s = 0.001;
  for (int i = 0; i < 10; ++i) {
    const crt::Slot slot = fd.begin_frame();
    clock.advance(0.001);
    fd.end_frame(slot, s, clock.now());
  }
  w.broken = true;
  double first = 0, last = 0;
  for (int i = 0; i < 60; ++i) {
    const crt::Slot slot = fd.begin_frame();
    CHECK(slot.beam_lost);
    if (i == 0) first = slot.flip_deadline;
    last = slot.flip_deadline;
    clock.advance(0.001);
    fd.end_frame(slot, s, clock.now());
  }
  CHECK_NEAR((last - first) / 59, w.field.period_s, 1e-6);  // keeps the cadence on the clock alone
  CHECK(fd.stats().beam_errors == 60);
}

}  // namespace

// A flat panel's CRT beam simulator (refreshes_per_frame): a 300 Hz panel, one game frame every 5
// refreshes, each refresh flipped in its own vertical blank (no overscan on a panel).
void test_beam_refreshes() {
  sim::World w;
  crt::ModeLine m;
  m.width = 1920; m.height = 1080; m.vtotal = 1250; m.hfreq_hz = 375000.0;   // 300 Hz, 170 blank lines (0.45 ms)
  w.field = crt::timing_from_mode(m);
  sim::Clock clock(w);
  sim::Beam beam(w);
  crt::FrameDelayConfig dcfg;
  dcfg.top_overscan_lines = 0;
  dcfg.bottom_overscan_lines = 0;
  dcfg.flip_window_delay_lines = 1;
  dcfg.refreshes_per_frame = 5;
  const crt::Calibration cal = crt::calibrate(beam, clock, w.field, 0.5);
  CHECK(cal.ok);
  crt::FrameDelay fd(beam, clock, cal.timing, cal.map, dcfg, crt::BudgetConfig{});
  std::mt19937 rng(5);
  std::normal_distribution<double> n(1.0, 0.08);
  const double P = w.field.period_s;
  auto in_blank = [&](double t) {
    const double x = t + w.phase;
    const int line = static_cast<int>((x - std::floor(x / P) * P) / w.field.line_s());
    return line >= w.field.active_lines;
  };
  long flips = 0, seen = 0, late = 0, wrong_stride = 0;
  double prev = 0;
  for (int i = 0; i < 3000; ++i) {
    const crt::Slot slot = fd.begin_frame();
    if (prev > 0 && std::fabs(slot.flip_deadline - prev - 5 * P) > 0.1 * P) ++wrong_stride;
    prev = slot.flip_deadline;
    crt::WorkSample s;
    s.sim_s = 0.0008 * std::max(0.5, n(rng));
    s.other_s = 0.0006 * std::max(0.5, n(rng));
    clock.advance(s.sim_s + s.other_s);
    fd.wait_for_flip_window(slot);
    double flip = clock.now();
    ++flips; if (!in_blank(flip)) ++seen;
    fd.end_frame(slot, s, flip);
    for (int k = 1; k < 5; ++k) {
      clock.advance(0.0003 * std::max(0.5, n(rng)));   // the beam pass for refresh k
      fd.wait_for_refresh_window(slot, k);
      flip = clock.now();
      ++flips; if (!in_blank(flip)) ++seen;
      if (flip > fd.refresh_deadline(slot, k)) ++late;
    }
  }
  std::printf("  300 Hz, 5 refreshes a frame: %ld flips, %ld seen (outside the blank), %ld later refreshes late, "
              "%ld frames off the 5-refresh stride, %ld late flips of the frame's own\n",
              flips, seen, late, wrong_stride, fd.stats().misses);
  CHECK(wrong_stride <= 2);      // only while the budget settles
  CHECK(late == 0);
  CHECK(seen <= 10);             // the frame's own flips while its budget comes down from the start value
  CHECK(fd.stats().misses <= 10);
}

// The flip lead: a present call that takes longer than the panel's blank (0.6 ms against 0.45 ms) lands
// in the top of the picture unless it starts early by what it takes (learned from note_present).
void test_flip_lead() {
  auto run = [](bool learn, double offset_s, double* lead_out) {
    sim::World w;
    crt::ModeLine m;
    m.width = 1920; m.height = 1080; m.vtotal = 1250; m.hfreq_hz = 375000.0;
    w.field = crt::timing_from_mode(m);
    sim::Clock clock(w);
    sim::Beam beam(w);
    crt::FrameDelayConfig dcfg;
    dcfg.top_overscan_lines = 0;
    dcfg.bottom_overscan_lines = 0;
    dcfg.flip_window_delay_lines = 1;
    dcfg.refreshes_per_frame = 5;
    dcfg.learn_flip_lead = learn;
    dcfg.flip_lead_offset_s = offset_s;
    const crt::Calibration cal = crt::calibrate(beam, clock, w.field, 0.5);
    crt::FrameDelay fd(beam, clock, cal.timing, cal.map, dcfg, crt::BudgetConfig{});
    std::mt19937 rng(9);
    std::normal_distribution<double> n(1.0, 0.05);
    const double P = w.field.period_s;
    long seen = 0;
    auto present = [&]() {   // the call takes 0.6 ms; the flip lands as it returns
      const double t0 = clock.now();
      clock.advance(0.0006 * std::max(0.8, n(rng)));
      const double x = clock.now() + w.phase;
      const int line = static_cast<int>((x - std::floor(x / P) * P) / w.field.line_s());
      fd.note_present(clock.now() - t0);
      return line >= w.field.active_lines;
    };
    for (int i = 0; i < 1000; ++i) {
      const crt::Slot slot = fd.begin_frame();
      crt::WorkSample s;
      s.sim_s = 0.0008;
      s.other_s = 0.0004;
      clock.advance(s.sim_s + s.other_s);
      fd.wait_for_flip_window(slot);
      const bool in0 = present();
      if (i >= 20 && !in0) ++seen;
      fd.end_frame(slot, s, clock.now());
      for (int k = 1; k < 5; ++k) {
        clock.advance(0.0003);
        fd.wait_for_refresh_window(slot, k);
        if (!present() && i >= 20) ++seen;
      }
    }
    *lead_out = fd.flip_lead_s();
    return seen;
  };
  double lead_off = 0, lead_on = 0, lead_late = 0, lead_early = 0;
  const long off = run(false, 0, &lead_off), on = run(true, 0, &lead_on);
  const long late = run(true, -0.0004, &lead_late), early = run(true, 0.0004, &lead_early);   // the player's nudge, too far
  std::printf("  present 0.6 ms, blank 0.45 ms, 5000 flips each: no lead %ld in the picture; learned (%.3f ms early) %ld; "
              "nudged 0.4 ms later %ld, earlier %ld\n", off, lead_on * 1000.0, on, late, early);
  CHECK(off > 4000);
  CHECK(on <= 10);        // a rare long present call still lands outside
  CHECK(late > 1000);    // the nudge moves the flips (a strip at the top again)...
  CHECK(early > 1000);   // ...or at the bottom
  CHECK_NEAR(lead_on, 0.0006 - 0.5 * 0.00045, 0.0001);
}

// The beam simulator as the port runs it (crt_mode.cpp Session): the game keeps its own 60 Hz clock,
// each frame aims at the first refresh it can reach (every_refresh false), and its cycle of beam
// refreshes ends where the next frame's first refresh begins (Session::beam_cycle_over). A 299 Hz panel
// drifts against the game quickly: cycles of 4 or 6 refreshes now and then, the game's speed exact.
void test_beam_own_clock() {
  sim::World w;
  crt::ModeLine m;
  m.width = 1920; m.height = 1080; m.vtotal = 1250; m.hfreq_hz = 373750.0;   // 299 Hz
  w.field = crt::timing_from_mode(m);
  sim::Clock clock(w);
  sim::Beam beam(w);
  crt::FrameDelayConfig dcfg;
  dcfg.top_overscan_lines = 0;
  dcfg.bottom_overscan_lines = 0;
  dcfg.flip_window_delay_lines = 1;
  dcfg.every_refresh = false;
  const crt::Calibration cal = crt::calibrate(beam, clock, w.field, 0.5);
  CHECK(cal.ok);
  crt::FrameDelay fd(beam, clock, cal.timing, cal.map, dcfg, crt::BudgetConfig{});
  std::mt19937 rng(9);
  std::normal_distribution<double> n(1.0, 0.08);
  const double P = w.field.period_s, game = 0.016667;
  const int N = 5;
  auto in_blank = [&](double t) {
    const double x = t + w.phase;
    const int line = static_cast<int>((x - std::floor(x / P) * P) / w.field.line_s());
    return line >= w.field.active_lines;
  };
  long flips = 0, seen = 0, overlap = 0, mispredicted = 0, cycles[8] = {0};
  double tick = 0, first_tick = 0, last_flip = 0;
  const int frames = 6000;
  for (int i = 0; i < frames; ++i) {
    tick = tick > 0 ? tick + game : clock.now();      // Session::wait_for_tick
    if (i == 0) first_tick = tick;
    if (clock.now() < tick) clock.advance(tick - clock.now());
    const crt::Slot slot = fd.begin_frame();
    if (slot.flip_deadline <= last_flip + 0.5 * P) ++overlap;   // a refresh the last cycle already used
    crt::WorkSample s;
    s.sim_s = 0.0008 * std::max(0.5, n(rng));
    s.other_s = 0.0006 * std::max(0.5, n(rng));
    clock.advance(s.sim_s + s.other_s);
    fd.wait_for_flip_window(slot);
    double flip = clock.now();
    ++flips; if (i > 60 && !in_blank(flip)) ++seen;
    fd.end_frame(slot, s, flip);
    last_flip = slot.flip_deadline;
    // Session::beam_cycle_refreshes, before refresh 0: the length the scan is stretched over.
    int predicted = 1;
    while (predicted < 2 * N && fd.refresh_deadline(slot, predicted) - fd.budget().budget_s() < tick + game) ++predicted;
    int k = 1;
    for (; k < 2 * N; ++k) {
      if (fd.refresh_deadline(slot, k) - fd.budget().budget_s() >= tick + game) break;   // beam_cycle_over
      clock.advance(0.0003 * std::max(0.5, n(rng)));
      fd.wait_for_refresh_window(slot, k);
      flip = clock.now();
      ++flips; if (!in_blank(flip)) ++seen;
      last_flip = fd.refresh_deadline(slot, k);
    }
    ++cycles[std::min(k, 7)];
    if (k != predicted) ++mispredicted;
  }
  const double rate = (frames - 1) / (tick - first_tick);
  std::printf("  299 Hz, game on its own clock: %.4f frames a second; cycles of 4/5 refreshes: %ld/%ld "
              "(one short cycle every %ld frames); %ld flips, %ld seen, %ld overlaps, %ld late\n",
              rate, cycles[4], cycles[5], frames / std::max(1L, cycles[4]), flips, seen, overlap, fd.stats().misses);
  CHECK_NEAR(rate, 1.0 / game, 1e-6);
  CHECK(cycles[4] > 0);            // the clocks drift: some cycles end a refresh early
  CHECK(cycles[5] > frames / 2);
  CHECK(overlap == 0);
  CHECK(mispredicted == 0);      // the stretched scan always fits the cycle it gets
  std::printf("  cycle lengths known before refresh 0: %ld of %d wrong\n", mispredicted, frames);
  CHECK(seen <= 10);
  CHECK(fd.stats().misses <= 10);
}

// The user's panel (melee_port.log, 2026-12-21): 1440p, 1485 lines, 300.028 Hz, so a blank of 0.10 ms,
// and present calls of 0.12 to 0.26 ms. Timed tearing flips cannot stay in that blank; with latched flips
// (V-Synced presents) the display flips. The simulated display shows a present at the first blank after the
// call returns, one present a blank, in order. Checked: the game's rate, how often the count of
// refreshes changes, that every refresh is shown for exactly one refresh, and that no queue builds.
void test_beam_latched() {
  sim::World w;
  crt::ModeLine m;
  m.width = 2560; m.height = 1440; m.vtotal = 1485; m.hfreq_hz = 300.0281 * 1485;
  w.field = crt::timing_from_mode(m);
  // The game on its own clock (Frame delay), the same at 59.94 Hz (VRR + Frame delay), and Beam timing > Lock.
  struct Case { const char* name; bool locked; double game; long max_changes; };
  for (const Case& c : {Case{"own clock", false, 0.016667, 60}, Case{"59.94 Hz", false, 0.016683, 150}, Case{"locked", true, 0.016667, 60}}) {
    const bool locked = c.locked;
    sim::Clock clock(w);
    sim::Beam beam(w);
    crt::FrameDelayConfig dcfg;
    dcfg.top_overscan_lines = 0;
    dcfg.bottom_overscan_lines = 0;
    dcfg.flip_window_delay_lines = 1;
    dcfg.every_refresh = locked;
    dcfg.refreshes_per_frame = locked ? 5 : 1;
    dcfg.latched = true;
    const crt::Calibration cal = crt::calibrate(beam, clock, w.field, 0.5);
    CHECK(cal.ok);
    crt::BudgetConfig bcfg;
    bcfg.quantile = 0.995;
    bcfg.max_s = 0.015;
    crt::FrameDelay fd(beam, clock, cal.timing, cal.map, dcfg, bcfg);
    std::mt19937 rng(11);
    std::normal_distribution<double> n(1.0, 0.15);
    std::uniform_real_distribution<double> u(0.0, 1.0);
    const double P = w.field.period_s, game = c.game;
    const int N = 5;
    double tick = 0, first_tick = 0, sum_latency = 0;
    long last_blank = -1, deepest = 0, held = 0, dropped = 0, changes = 0, pushed = 0, shown = 0;
    bool behind = false;
    int last_count = N;
    const int frames = 12000;
    auto present = [&](const crt::Slot& slot, int k) {
      clock.advance(0.00012 + 0.00014 * u(rng));
      const double active = w.field.active_lines * w.field.line_s();
      const long soonest = static_cast<long>(std::ceil((clock.now() + w.phase - active) / P));
      const long at = std::max(soonest, last_blank + 1);
      deepest = std::max(deepest, at - soonest);
      if (last_blank >= 0 && at > last_blank + 1) held += at - last_blank - 1;
      last_blank = at;
      ++shown;
      behind = behind || clock.now() > fd.refresh_window_start(slot, k);
      return at * P + active - w.phase;
    };
    for (int i = 0; i < frames; ++i) {
      if (!locked) {
        tick = tick > 0 ? tick + game : clock.now();
        if (i == 0) first_tick = tick;
        if (clock.now() < tick) clock.advance(tick - clock.now());
      }
      crt::Slot slot = fd.begin_frame();
      if (locked) { tick = slot.start_time; if (i == 0) first_tick = tick; }
      crt::WorkSample s;
      s.sim_s = 0.0012 * std::max(0.5, n(rng));
      s.other_s = 0.0011 * std::max(0.5, n(rng));
      if (i % 1000 == 500) s.other_s += 0.006;    // a hitch now and then
      clock.advance(s.sim_s + s.other_s);
      const int count = fd.plan_cycle(slot, N, locked ? -1.0 : tick + game, 0.0003);
      pushed += slot.pushed > 0;
      if (i > 60 && slot.pushed == 0 && count != last_count) ++changes;
      last_count = slot.pushed ? last_count : count;
      for (int k = 0; k < count; ++k) {
        clock.advance(0.0002 * std::max(0.5, n(rng)));   // the beam pass
        if (k > 0 && (behind || clock.now() > fd.latch_by(slot, k))) { behind = false; ++dropped; continue; }
        fd.wait_for_latch(slot, k);
        const double at = present(slot, k);
        if (k == 0) { sum_latency += at - slot.start_time; fd.end_frame(slot, s, clock.now()); }
      }
    }
    const double rate = (frames - 1) / (tick - first_tick);
    std::printf("  latched, %s: %.4f frames a second, count changed %ld times, %ld refreshes shown, %ld held, %ld dropped, "
                "%ld frames a refresh late, queue %ld at most, input to flip %.2f ms\n", c.name,
                rate, changes, shown, held, dropped, pushed, deepest, 1000.0 * sum_latency / frames);
    CHECK_NEAR(rate, locked ? 1.0 / (5 * P) : 1.0 / game, locked ? 0.01 : 1e-6);
    CHECK(changes <= c.max_changes);   // each long cycle counts twice; the log had 76 in 600 frames
    CHECK(held <= 40);        // the 12 hitches, and the budget settling
    CHECK(dropped <= 40);
    CHECK(deepest <= 1);      // nothing piles up in line
    CHECK(sum_latency / frames < 0.0065);
  }
}

// The game late now and then (a hitch, a rollback, a wait for the other player): the refreshes past a cycle's end are
// held (beam_keeper.h), from the moment plan_cycle would give one up. Every blank gets a present, a held refresh and a
// frame never go for the same one, the frame takes the first it can make, and the clock is back on time after.
void test_beam_hold() {
  for (const double hz : {120.0, 240.0, 299.97, 360.0}) {
    const int N = (int)std::lround(hz / 60);
    sim::World w;
    crt::ModeLine m;
    m.width = 2560; m.height = 1440; m.vtotal = 1485; m.hfreq_hz = hz * 1485;
    w.field = crt::timing_from_mode(m);
    sim::Clock clock(w);
    sim::Beam beam(w);
    crt::FrameDelayConfig dcfg;
    dcfg.top_overscan_lines = 0;
    dcfg.flip_window_delay_lines = 1;
    dcfg.every_refresh = false;
    dcfg.latched = true;
    const crt::Calibration cal = crt::calibrate(beam, clock, w.field, 0.5);
    crt::FrameDelay fd(beam, clock, cal.timing, cal.map, dcfg, crt::BudgetConfig{});
    const double P = cal.timing.period_s, game = 0.016667;
    double tick = 0, held_to = 0, late_sum = 0;
    crt::Slot last;
    int last_count = 0;
    long held = 0, empty = 0, clash = 0, hitches = 0, waits = 0;
    double shown_to = 0;   // the last refresh with a picture of its own
    for (int i = 0; i < 6000; ++i) {
      tick = tick > 0 ? tick + game : clock.now();
      if (clock.now() - tick > 0.034) tick = clock.now();
      if (clock.now() < tick) clock.advance(tick - clock.now());
      crt::Slot slot = fd.begin_frame();
      crt::WorkSample s;
      s.sim_s = 0.0012; s.other_s = 0.0011;
      const double stall = i % 300 == 200 ? 0.004 + 0.0137 * ((i / 300) % 12) : 0;
      s.other_s += stall;
      const double ready = clock.now() + s.sim_s + s.other_s;
      const double cost = 0.0004;
      // The thread's side: from the last cycle's end until this frame is ready to plan its own.
      if (last_count) {
        for (int k = 0;; ++k) {
          const double due = fd.latch_by(last, last_count + k) - cost;
          if (due >= ready) break;
          if (clock.now() < due) clock.advance(due - clock.now());
          held_to = fd.refresh_deadline(last, last_count + k);
          shown_to = held_to;
          ++held;
        }
      }
      if (clock.now() < ready) clock.advance(ready - clock.now());
      const double before = clock.now();
      last_count = fd.plan_cycle(slot, N, tick + game, cost, 0, held_to);
      if (held_to > 0 && slot.flip_deadline < held_to + 0.5 * P) ++clash;
      if (i > 60 && shown_to > 0) empty += std::lround((slot.flip_deadline - shown_to) / P) - 1;
      if (stall > 0) { ++hitches; late_sum += slot.flip_deadline - before; if (slot.flip_deadline - before > 1.0 * P + cost + 0.0007) ++waits; }
      held_to = 0;
      clock.advance(0.0003);
      fd.wait_for_latch(slot, 0);
      clock.advance(0.0001);
      fd.end_frame(slot, s, clock.now());
      for (int k = 1; k < last_count; ++k) { clock.advance(0.0002); fd.wait_for_latch(slot, k); }
      shown_to = fd.refresh_deadline(slot, last_count - 1);
      last = slot;
    }
    std::printf("  hold at %.2f Hz: %ld hitches, %ld refreshes held, %ld with no picture, %ld shared, a late frame up %.2f ms after it was ready\n",
                hz, hitches, held, empty, clash, 1000 * late_sum / hitches);
    CHECK(held > hitches);
    CHECK(empty == 0);
    CHECK(clash == 0);
    CHECK(waits == 0);
  }
}

// LCD protection: a cycle a refresh longer or shorter when asked (plan_cycle's shift), the game's clock moved
// with it (crt_mode.cpp Session::beam_cycle_refreshes), at 120 and 240 Hz. Every one asked for is made, nothing
// comes late for it, frames wait no longer than without it, and the game's speed stays.
void test_beam_swap() {
  for (const int n : {2, 4})
    for (const bool locked : {false, true}) {
      double wait_ms[2] = {}, fps[2] = {};
      for (const int asked : {0, 1}) {
        sim::World w;
        crt::ModeLine m;
        m.width = 2560; m.height = 1440; m.vtotal = 1500; m.hfreq_hz = 60.0 * n * 1500;
        w.field = crt::timing_from_mode(m);
        sim::Clock clock(w);
        sim::Beam beam(w);
        crt::FrameDelayConfig dcfg;
        dcfg.top_overscan_lines = 0;
        dcfg.flip_window_delay_lines = 1;
        dcfg.every_refresh = locked;
        dcfg.refreshes_per_frame = locked ? n : 1;
        dcfg.latched = true;
        const crt::Calibration cal = crt::calibrate(beam, clock, w.field, 0.5);
        crt::FrameDelay fd(beam, clock, cal.timing, cal.map, dcfg, crt::BudgetConfig{});
        const double period = cal.timing.period_s, game = 0.016667;
        double tick = 0, waited = 0, from = 0;
        long made = 0, others = 0, late = 0, counted = 0;
        bool earlier = false;
        const int frames = 8000;
        for (int i = 0; i < frames; ++i) {
          tick = tick > 0 ? tick + game : clock.now();
          if (!locked && clock.now() < tick) clock.advance(tick - clock.now());
          crt::Slot slot = fd.begin_frame();
          if (i == 100) from = slot.flip_deadline;
          if (i >= 100) { waited += slot.flip_deadline - (locked ? slot.start_time : tick); ++counted; }
          crt::WorkSample s;
          s.sim_s = 0.001;
          s.other_s = 0.001;
          clock.advance(s.sim_s + s.other_s);
          int shift = 0;
          if (asked && i % 1000 == 999) {
            shift = !locked && earlier ? -1 : 1;
            earlier = !earlier;
            tick += shift * period;
          }
          const int count = fd.plan_cycle(slot, n, locked ? -1.0 : tick + game, 0.0003, shift);
          if (shift) made += count == n + shift; else if (i > 100) others += count != n;
          late += i > 100 && slot.pushed;
          for (int k = 0; k < count; ++k) {
            clock.advance(0.0002);
            fd.wait_for_latch(slot, k);
            if (k == 0) fd.end_frame(slot, s, clock.now());
          }
          if (i == frames - 1) fps[asked] = (frames - 1 - 100) / (slot.flip_deadline - from);
        }
        wait_ms[asked] = waited / counted * 1000.0;
        if (asked) CHECK(made == frames / 1000);
        CHECK(others <= 6);
        CHECK(late == 0);
      }
      std::printf("  %d Hz, %s: tick to flip %.2f ms (%.2f without), %.4f frames a second (%.4f without)\n", 60 * n,
                  locked ? "locked" : "own clock", wait_ms[1], wait_ms[0], fps[1], fps[0]);
      CHECK(wait_ms[1] < wait_ms[0] + 0.1);
      CHECK(std::fabs(fps[1] / fps[0] - 1.0) < (locked ? 0.0006 : 0.0001));
    }
}

// Frame delay on a VRR screen (crt::VrrPacer): no beam; the screen starts a scan at each flip, as long
// as the last one has finished (the top of its range: 300 Hz). The game at 59.94 Hz, its own clock;
// with the beam simulator 5 refreshes a frame, one every game period / 5 (299.70 Hz).
void test_vrr_pacer() {
  for (int beam = 0; beam <= 1; ++beam) {
    sim::World w;
    sim::Clock clock(w);
    crt::VrrConfig vcfg;
    vcfg.min_step_s = 1.0 / 300.0;
    crt::VrrPacer vp(clock, crt::BudgetConfig{}, vcfg);
    std::mt19937 rng(11);
    std::normal_distribution<double> n(1.0, 0.08);
    std::uniform_real_distribution<double> spike(0, 1);
    const double game = 1.0 / 59.94, top = 1.0 / 300.0;
    const int N = beam ? 5 : 1;
    const double step = game / N;
    double tick = 0, first = 0, last_flip = -1, worst_gap_err = 0, closest = 1, latency = 0;
    long flips = 0, too_fast = 0;
    const int frames = 6000;
    for (int i = 0; i < frames; ++i) {
      tick = tick > 0 ? tick + game : clock.now();
      if (i == 0) first = tick;
      if (clock.now() < tick) clock.advance(tick - clock.now());
      const crt::VrrSlot slot = vp.begin_frame();
      crt::WorkSample s;
      s.sim_s = 0.0008 * std::max(0.5, n(rng)) + (spike(rng) < 0.002 ? 0.004 : 0.0);   // a rare stall
      s.other_s = 0.0006 * std::max(0.5, n(rng));
      clock.advance(s.sim_s + s.other_s);
      vp.wait_for_flip(slot);
      const double call = 0.0002;
      clock.advance(call);   // the present call
      double flipped = clock.now();
      vp.note_present(call);
      vp.end_frame(slot, s, flipped);
      auto scan = [&](double t) {   // the screen: a scan starts at the flip, not before the last one ends
        if (last_flip >= 0 && i > 120) {   // (from the start, the flip lead is still being learned)
          const double gap = t - last_flip;
          closest = std::min(closest, gap);
          if (gap < top - 1e-9) ++too_fast;
        }
        last_flip = t;
        ++flips;
      };
      scan(flipped);
      const bool on_time = flipped - slot.flip_deadline <= vcfg.late_tolerance_s;
      if (i > 120) latency += flipped - slot.start_time;
      for (int k = 1; k < N; ++k) {
        if (!vp.refresh_on_time(slot, k, step)) { vp.note_skipped_refresh(); continue; }
        clock.advance(0.0003 * std::max(0.5, n(rng)));   // the beam pass
        vp.wait_for_refresh(slot, k, step);
        clock.advance(call);
        flipped = clock.now();
        vp.note_present(call);
        vp.note_refresh(slot, k, step, flipped);
        if (i > 120 && on_time) worst_gap_err = std::max(worst_gap_err, std::fabs(flipped - crt::VrrPacer::refresh_time(slot, k, step)));
        scan(flipped);
      }
    }
    const double rate = (frames - 1) / (tick - first);
    std::printf("  %s: game %.4f Hz, %ld flips, %ld late frames (worst %.2f ms), %ld late refreshes, closest flips %.3f ms "
                "(%ld faster than 300 Hz), refreshes off their step by <= %.3f ms, input to flip %.2f ms, %ld refreshes skipped\n",
                beam ? "beam, 5 refreshes" : "no beam", rate, flips, vp.stats().late, vp.stats().worst_late_s * 1000.0,
                vp.stats().late_refreshes, closest * 1000.0, too_fast, worst_gap_err * 1000.0, latency / (frames - 121) * 1000.0,
                vp.stats().skipped_refreshes);
    CHECK_NEAR(rate, 59.94, 1e-6);
    CHECK(too_fast == 0);
    CHECK(vp.stats().late <= 30);              // the rare stalls (and the first frames)
    CHECK(worst_gap_err < 0.0005);
    CHECK(latency / (frames - 121) < 0.004);   // the work plus margin, as frame delay
  }
}

int main() {
  const std::pair<const char*, void (*)()> tests[] = {
      {"beam simulator, LCD protection", test_beam_swap},
      {"beam simulator, the game late", test_beam_hold},
      {"beam simulator, latched flips", test_beam_latched},
      {"frame delay on a VRR screen", test_vrr_pacer},
      {"beam simulator on the game's clock", test_beam_own_clock},
      {"flip lead", test_flip_lead},
      {"beam simulator refreshes", test_beam_refreshes},
      {"scan timing", test_scan_timing},       {"budget", test_budget},
      {"calibration", test_calibration},       {"frame delay offline", test_frame_delay_offline},
      {"frame delay online", test_frame_delay_online},
      {"frame-line counter", test_frame_line_counter}, {"coarse timer", test_coarse_timer},
      {"overrun", test_overrun},
      {"long stall", test_long_stall},
      {"driver spikes", test_driver_spikes},
      {"present stalls", test_present_stalls},
      {"beam lost", test_beam_lost},
  };
  for (const auto& t : tests) {
    std::printf("%s\n", t.first);
    t.second();
  }
  std::printf("%d checks, %d failed\n", g_checks, g_failed);
  return g_failed ? 1 : 0;
}
