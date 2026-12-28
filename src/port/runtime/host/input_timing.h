// How long this program takes from reading the controllers to handing the picture made from them to the display, for the
// log: one line a match, "input timing: ...", for all three renderers. It counts from the game's own pad read, so the
// online or offline input delay (whole frames, on top) is not in it, and neither are the GPU's last work after the
// present call, the display's line or the panel. What it does show is any delay this program adds.
//
// The thread that draws calls frame() with each of the game's pictures, then present_begin() and present_end() around
// the present that shows it. Only a picture's first present counts (the beam simulator presents it several times).
// Header only: the numbers are a small fixed table, nothing is allocated while a match runs.
#pragma once
#include "tick_timing.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <string>

namespace host::input_timing {

// The offline input delay in force at the game's last pad read, in frames (offline_input_delay.cpp); 0 online.
inline std::atomic<int> offline_delay_now{0};
// Options > Video shows the time from the controller read to the present as it runs, in the menus too: while `watched`, the
// newest pictures' (they weigh most), in microseconds; 0 none yet. The log's line stays a match's alone.
inline std::atomic<bool> watched{false};
inline std::atomic<int> watched_us{0};

// Milliseconds in steps of 0.1, up to 50; longer ones count in the last step (the worst is kept exactly).
class Spread {
  static constexpr int kSteps = 500;
  std::array<uint32_t, kSteps + 1> steps_{};
  uint32_t count_ = 0;
  double sum_ = 0, worst_ = 0;
public:
  void add(double ms) {
    ms = std::max(ms, 0.0);
    ++steps_[(size_t)std::min(ms * 10.0, (double)kSteps)];
    ++count_; sum_ += ms; worst_ = std::max(worst_, ms);
  }
  uint32_t count() const { return count_; }
  double mean() const { return count_ ? sum_ / count_ : 0.0; }
  double worst() const { return worst_; }
  // The value `share` of them are at or under (0.5 the median), to 0.1 ms.
  double at(double share) const {
    const double want = share * count_;
    double seen = 0;
    for (int i = 0; i < kSteps; ++i) if ((seen += steps_[i]) >= want && count_) return std::min((i + 1) / 10.0, worst_);
    return worst_;
  }
};

class Match {
  static constexpr uint32_t kFewest = 120;   // under two seconds is not worth a line
  Spread to_present_, to_return_, start_late_, start_to_read_, report_age_;
  TickTiming tick_;
  bool pending_ = false, begun_ = false, playing_ = false;
  double begin_ = 0;
  uint32_t scene_ = 0, match_frame_ = 0;
  int offline_ = 0;
  void clear() { *this = Match{}; }
public:
  // The next picture. The line of the match that just ended, or nothing.
  std::string frame(const TickTiming& tick, uint32_t scene, uint32_t match_frame, int offline_delay) {
    std::string line;
    if (scene != scene_ || match_frame < match_frame_) line = finish();
    // Counted while a match's clock runs: not in the menus, the countdown's first picture or the pause.
    const bool playing = match_frame > match_frame_ && tick.pad > 0;
    scene_ = scene; match_frame_ = match_frame;
    tick_ = tick; begun_ = false; playing_ = playing;
    pending_ = playing || (tick.pad > 0 && watched.load(std::memory_order_relaxed));
    if (playing) offline_ = std::max(offline_, offline_delay);
    return line;
  }
  void present_begin(double now) { if (pending_ && !begun_) { begin_ = now; begun_ = true; } }
  void present_end(double now) {
    if (!pending_ || !begun_) return;
    pending_ = begun_ = false;
    if (watched.load(std::memory_order_relaxed)) {
      const int us = (int)std::clamp((begin_ - tick_.pad) * 1e6, 0.0, 1e6), was = watched_us.load(std::memory_order_relaxed);
      watched_us.store(was ? was + (us - was) / 20 : us, std::memory_order_relaxed);
    }
    if (!playing_) return;
    to_present_.add((begin_ - tick_.pad) * 1000.0);
    to_return_.add((now - begin_) * 1000.0);
    start_late_.add((tick_.wake - tick_.target) * 1000.0);
    start_to_read_.add((tick_.pad - tick_.wake) * 1000.0);
    if (tick_.pad_age >= 0) report_age_.add(tick_.pad_age);
  }
  // The beam simulator shows a picture from a thread of its own, maybe with the next one already drawn: it takes the
  // picture's times along (false: not one that counts), and hands them back when it is shown.
  bool take(TickTiming* tick) {
    const bool counts = pending_;
    *tick = tick_; pending_ = begun_ = false;
    return counts;
  }
  void shown(const TickTiming& tick, double begin, double end) {
    const TickTiming newest = tick_;
    const bool pending = pending_;
    tick_ = tick; begin_ = begin; pending_ = begun_ = true;
    present_end(end);
    tick_ = newest; pending_ = pending;
  }
  std::string finish() {
    std::string line;
    if (to_present_.count() >= kFewest) {
      char text[480];
      int n = std::snprintf(text, sizeof text,
          "input timing: controller read to present: %.2f ms on average, median %.1f, p95 %.1f, p99 %.1f, worst %.1f, over %u frames | "
          "the present call %.2f ms (worst %.1f) | frame start late %.2f ms (worst %.1f), start to read %.2f ms",
          to_present_.mean(), to_present_.at(0.5), to_present_.at(0.95), to_present_.at(0.99), to_present_.worst(), to_present_.count(),
          to_return_.mean(), to_return_.worst(), start_late_.mean(), start_late_.worst(), start_to_read_.mean());
      if (report_age_.count())
        n += std::snprintf(text + n, sizeof text - n, " | adapter report %.2f ms old at the read (worst %.1f)", report_age_.mean(), report_age_.worst());
      if (offline_) std::snprintf(text + n, sizeof text - n, " | offline delay %d frames on top", offline_);
      line = text;
    }
    clear();
    return line;
  }
};

inline std::mutex g_match_lock;   // the drawing thread, and the program's end
inline Match g_match;

inline std::string frame(const TickTiming& tick, uint32_t scene, uint32_t match_frame) {
  std::lock_guard<std::mutex> lock(g_match_lock);
  return g_match.frame(tick, scene, match_frame, offline_delay_now.load(std::memory_order_relaxed));
}
inline void present_begin(double now) { std::lock_guard<std::mutex> lock(g_match_lock); g_match.present_begin(now); }
inline void present_end(double now) { std::lock_guard<std::mutex> lock(g_match_lock); g_match.present_end(now); }
inline bool take(TickTiming* tick) { std::lock_guard<std::mutex> lock(g_match_lock); return g_match.take(tick); }
inline void shown(const TickTiming& tick, double begin, double end) {
  std::lock_guard<std::mutex> lock(g_match_lock);
  g_match.shown(tick, begin, end);
}
inline std::string finish() { std::lock_guard<std::mutex> lock(g_match_lock); return g_match.finish(); }

}  // namespace host::input_timing
