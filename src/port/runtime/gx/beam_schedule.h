// The CRT beam simulator's schedule: which picture and which part of the scan each refresh of the display shows.
// The renderer hands over a picture for each game frame and goes on; a thread of its own (beam_presenter.h) asks
// next() once per refresh. The game never waits for the display here, as with a separate program (ShaderGlass).
//
// A cycle is N refreshes and starts with the newest picture finished by then. With none, the last picture
// is scanned again: what a real tube does when a frame is late. The game keeps its own clock (59.94 Hz, Slippi's
// nudges), so its ticks slowly drift against the display's refreshes. How long after its tick nearly every picture is
// finished is measured.
//
// Steady (the default): every cycle is N refreshes. A picture waits for its cycle, a little less each time as the
// clocks drift, and when it would come too late one picture is scanned twice and they wait a whole cycle again. Where the
// game may follow the display (offline: BeamPacer) neither happens and the wait is kept short.
// Stretch: now and then one cycle is a refresh longer or shorter, so that the cycles keep starting just after the
// pictures are finished: less delay online, but the light of that cycle differs, which can show.
//
// No Windows, graphics API or host here: tests/beam_sim_test.cpp runs it against made-up games and displays.
//
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <mutex>
#include <atomic>
#include "beam_sim.h"

namespace gx {

// Pictures at the window's size: the one scanned, the one before it, the one before that (its last refresh may
// still be drawn on the GPU), up to two waiting for their cycles, and the one being composed.
constexpr int kBeamPictures = 6;

// The time of each refresh from the moments its thread is let through, which come late now and then. One present is one
// refresh, so the time goes on by a refresh each and only leans towards what is seen.
class RefreshClock {
 public:
  void start(double period) { nominal_ = period_ = period; t_ = 0; behind_ = 0; lost_ = 0; }
  double add(double now) {
    if (t_ <= 0 || now - t_ > 0.25) { behind_ = 0; return t_ = now; }   // the first, or a stop
    t_ += period_;
    double e = now - t_;
    if (e > 0.75 * period_) {
      // A refresh went by without one of ours, or this one was let through late and the next come quickly (given back below).
      const double k = std::floor(e / period_ + 0.25);
      t_ += k * period_; e -= k * period_;
      behind_ += (long)k; lost_ += (long)k;
    } else if (e < -0.75 * period_) {
      t_ = now; e = 0;
      --behind_; --lost_;
    }
    if (behind_ > 0 && ++since_ >= 600) { since_ = 0; --behind_; }   // old losses do not hide a display that lets everything through
    t_ += 0.05 * e;
    period_ = std::clamp(period_ + 0.0005 * e, 0.99 * nominal_, 1.01 * nominal_);
    return t_;
  }
  double period() const { return period_; }
  long lost() const { return std::max(0L, lost_); }   // refreshes that showed the one before again
  void clear_lost() { lost_ = 0; }
  // Presents come back at once: the driver ignores the program's V-Sync, and nothing spaces the refreshes.
  bool unpaced() const { return behind_ < -120; }

 private:
  double nominal_ = 1.0 / 60, period_ = 1.0 / 60, t_ = 0;
  long behind_ = 0, lost_ = 0;
  int since_ = 0;
};

struct BeamShow {
  int cur = 0, prev = 0;      // the pictures
  int n = 0, prev_n = 0;      // this cycle's refreshes, the last one's
  int k = 0;                  // this refresh's place in the cycle
  bool fresh = false;         // the cycle's first refresh, of a new picture
  int clock_shift = 0;        // the game's clock is to move by this many refreshes (LCD protection), once
};

class BeamSchedule {
 public:
  BeamHistory hist;   // the presenter's: cycle lengths, LCD protection
  std::atomic<bool> steady{true};

  void reset() {
    std::lock_guard<std::mutex> lock(mutex_);
    cur_ = prev_ = retired_ = -1;
    waiting_[0] = waiting_[1] = Waiting{};
    k_ = n_ = prev_n_ = 0;
    count_ = at_ = 0;
    gpu_s_ = 0;
    spare_ = 0;
    wait_ = -1;
    hist.reset();
  }

  // The renderer: a picture nothing shows or will show, to compose into.
  int compose_target() {
    std::lock_guard<std::mutex> lock(mutex_);
    for (int i = 0; i < kBeamPictures; ++i)
      if (i != cur_ && i != prev_ && i != retired_ && i != waiting_[0].i && i != waiting_[1].i) return i;
    return 0;   // six pictures, five in use at most
  }
  // It is handed to the GPU. at: now; planned: when its frame was to start (its tick, and spare_s with frame delay).
  // tick: its frame's own tick.
  void publish(int i, double at, double planned, double tick) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (waiting_[1].i >= 0) { waiting_[0] = waiting_[1]; ++dropped; }
    waiting_[waiting_[0].i >= 0 ? 1 : 0] = {i, at, planned, tick};
    const double took = at - planned;
    if (took < 0 || took > 0.1) return;   // a stop, not a frame
    samples_[at_] = took;
    at_ = (at_ + 1) % kSamples;
    count_ = std::min(count_ + 1, kSamples);
  }

  // Whether there is something to show: one is being scanned, or a first picture is finished.
  template <class Done>
  bool any(Done done) {
    std::lock_guard<std::mutex> lock(mutex_);
    return cur_ >= 0 || (waiting_[0].i >= 0 && done(waiting_[0].i));
  }

  // The presenter, once per refresh. now: the blank just passed; period: the display's refresh; tick: the
  // game's last tick; done(i): the GPU has finished picture i. False: nothing to show yet.
  template <class Done>
  bool next(double now, double period, double tick, int n, bool lcd, Done done, BeamShow* out) {
    std::lock_guard<std::mutex> lock(mutex_);
    *out = BeamShow{};
    // How many of the waiting pictures the GPU has finished, and how long it takes after the hand-over: seen only from
    // refresh to refresh, so the longest lately.
    int ready = 0;
    for (const Waiting& w : waiting_) {
      if (w.i < 0) break;
      if (done(w.i)) { ++ready; continue; }
      gpu_s_ = std::min(std::max(gpu_s_, now - w.at), 0.75 * n * period);
      break;
    }
    if (cur_ < 0 && !ready) return false;
    if (cur_ < 0 || k_ >= n_) begin(now, period, tick, n, lcd, ready, out);
    out->cur = cur_; out->prev = prev_;
    out->n = n_; out->prev_n = prev_n_;
    out->k = k_++;
    return true;
  }

  // How long the game may put off its frame, input read included, and still have it ready (frame delay).
  double spare_s() const { return spare_; }
  // Steady: how long a finished picture waits for its cycle (negative: not known yet).
  double wait_s() const { return wait_; }
  // For the log: from a frame's start until nearly every one is finished, the GPU's part included (seconds).
  double work_s() const { return work_; }
  uint64_t cycles = 0, repeats = 0, dropped = 0, longer = 0, shorter = 0;

 private:
  static constexpr int kSamples = 128;

  void begin(double now, double period, double tick, int n, bool lcd, int ready, BeamShow* out) {
    const double cycle = n * period;
    gpu_s_ *= 0.998;
    retired_ = prev_;
    prev_ = cur_;
    const double margin = std::max(0.3 * period, 0.0005);
    const bool even = steady;
    if (count_ >= 4) measure_work();
    if (even && count_ >= 4 && ready) {
      // How long a picture waits for its cycle, followed from cycle to cycle: past either end by a clear step only, so
      // that a picture on the edge is not shown twice, dropped, shown twice.
      double w = std::fmod(now - tick - work_ - margin, cycle);
      if (w < 0) w += cycle;
      if (wait_ > -1) w += cycle * std::round((wait_ - w) / cycle);
      while (w < -0.2 * period) w += cycle;
      while (w > cycle + 0.2 * period) w -= cycle;
      wait_ = w;
      // The newest finished picture whose turn it is; one that came early waits.
      const double due = now - work_ - margin - w + 0.5 * cycle;
      if (ready == 2 && waiting_[1].tick <= due) { waiting_[0] = waiting_[1]; waiting_[1] = Waiting{}; ++dropped; ready = 1; }
      if (cur_ >= 0 && waiting_[0].tick > due) ready = 0;
    }
    if (ready) {
      // Two are finished: the second only if it is this cycle's by its own time. Come early, it is the next one's.
      if (!(even && count_ >= 4) && ready == 2 && now - waiting_[1].planned >= work_) { waiting_[0] = waiting_[1]; waiting_[1] = Waiting{}; ++dropped; }
      cur_ = waiting_[0].i;
      waiting_[0] = waiting_[1];
      waiting_[1] = Waiting{};
      if (prev_ < 0) prev_ = cur_;
      out->fresh = true;
    } else {
      ++repeats;
    }
    int length = n;
    if (even) {
      spare_ = count_ >= 16 && wait_ > 0 ? std::clamp(0.75 * cycle - work_, 0.0, wait_.load()) : 0.0;
    } else if (count_ >= 4) {
      // How long the slowest of them waits for its cycle. Over a whole cycle it is the next cycle's.
      double wait = std::fmod(now - tick - work_ - margin, cycle);
      if (wait < 0) wait += cycle;
      if (wait > 1.25 * period) {
        // Too late for this cycle by a little, or early by a refresh or more: whichever way is shorter.
        if (wait > 0.5 * cycle) { ++length; ++longer; } else { --length; ++shorter; }
      }
      // Never so late that a longer frame (a rollback) would run into the next one's start.
      spare_ = count_ >= 16 && length == n ? std::clamp(0.75 * cycle - work_, 0.0, wait) : 0.0;
    }
    if (lcd && length == n && hist.swap_due()) {
      out->clock_shift = swap_earlier_ ? -1 : 1;
      swap_earlier_ = !swap_earlier_;
      length += out->clock_shift;   // the game moves with it: its pictures wait as long as before
    }
    n_ = std::max(1, length);
    prev_n_ = hist.cycle_length(n_);
    k_ = 0;
    ++cycles;
  }

  void measure_work() {
    // Nearly every picture: single hitches do not count, the frames of a match full of rollbacks do.
    double v[kSamples];
    std::copy(samples_, samples_ + count_, v);
    const int spared = count_ / 32;
    std::nth_element(v, v + spared, v + count_, std::greater<double>());
    work_ = v[spared] + gpu_s_;
  }

  std::mutex mutex_;
  struct Waiting { int i = -1; double at = 0, planned = 0, tick = 0; };
  int cur_ = -1, prev_ = -1, retired_ = -1;
  Waiting waiting_[2];   // the older first
  int k_ = 0, n_ = 0, prev_n_ = 0;
  double samples_[kSamples] = {};   // from a frame's planned start to its hand-over
  int count_ = 0, at_ = 0;
  double gpu_s_ = 0, work_ = 0;
  std::atomic<double> spare_{0.0}, wait_{-1.0};
  bool swap_earlier_ = false;
};

}  // namespace gx
