// The game's clock while the CRT beam simulator runs, and the display check, shared by the Vulkan, Direct3D 11 and
// Direct3D 12 renderers (beam_presenter.h shows the refreshes).
//
// The game keeps its own clock, as without the beam, Slippi's nudges included: the display never holds a frame up
// and never sets the game's speed. Two things are asked of it: to start a frame as late as its work allows (Frame delay:
// its input is read later), and to move by one refresh now and then (LCD protection).
//
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>
#include "beam_sim.h"
#include "gx_core.h"
#include "host.h"
#include "render_options.h"
#include "window.h"

namespace gx {

struct BeamPacer final : host::FramePacer {
  std::atomic<double> refresh_period{0};   // measured, by the presenter
  std::atomic<double> spare{0};            // how late a frame may start (BeamSchedule::spare_s)
  // Beam timing > Steady: exactly N refreshes a frame, where the display's rate over N is the game's own: within 0.15%
  // of 60 Hz offline, 0.05% of 59.94 Hz online (Slippi's own nudges are always followed) and with console_rate.
  std::atomic<int> locked_n{0}, locked_online_n{0};
  std::atomic<double> trim{0};             // locked: a little slower or faster until pictures wait as short as they can
  bool delay = false;          // Video > Sync on Frame delay, or VRR with frame delay
  bool console_rate = false;   // VRR with frame delay: 59.94 Hz offline too

  double period_s() const override {
    const double speed = host::emulation_speed();
    if (const int n = lock_now()) return n * refresh_period + trim;
    return (console_rate && speed == 1.0 ? 0.016683 : 0.016667) / speed;   // online the speed makes it 59.94 already
  }
  void begin_frame() override {
    double now = host::now_seconds();
    double next = tick_;
    next = next > 0 ? next + period_s() + shift_.exchange(0.0) : now;
    if (now - next > 0.034) next = now;   // after a stall, go on instead of racing to catch up
    const double start = next + (delay ? spare.load() : 0.0);
    {
      std::lock_guard<std::mutex> lock(mutex_);
      before_ = last_;
      last_ = {next, start};
    }
    tick_ = next;
    while (start - now > 0.002) { Sleep(1); now = host::now_seconds(); }
    while (host::now_seconds() < start) YieldProcessor();
  }
  void shift(double s) { shift_ = s; }
  double tick() const { return tick_; }
  // The frame a picture handed over at `at` belongs to: the last one that had started by then. (The renderer's thread
  // hands it over while the game may already wait for the next frame.)
  struct Frame { double tick = 0, planned = 0; };
  Frame frame_at(double at) const {
    std::lock_guard<std::mutex> lock(mutex_);
    return last_.planned > at && before_.planned > 0 ? before_ : last_;
  }
  bool delays() const { return delay; }
  // The refreshes a frame is locked to now; 0: the game's own clock. 2x for a live match is followed too.
  int lock_now() const {
    const double speed = host::emulation_speed();
    return speed == 1.0 ? locked_n.load() : std::fabs(speed * 16683.0 / 16667.0 - 1.0) < 0.0002 ? locked_online_n.load() : 0;
  }

 private:
  std::atomic<double> tick_{0}, shift_{0};
  mutable std::mutex mutex_;
  Frame last_, before_;
};

// N for the display the window is on (DisplayConfig's rate, e.g. 300 or 299.97): logged when it changes
// (or the first time), and the game's clock installed for it, or taken away when the rate is not a whole 2 to
// 16 times 60 Hz. `who` names the renderer in the log ("vulkan", "d3d11", "d3d12"). Returns N (0: off).
inline int beam_setup(BeamPacer& pacer, const char* who, int old_n, bool* logged, const RenderOptions& o) {
  const double hz = host::window_refresh_rate();
  const int n = beam_frames_per_hz(hz);
  const bool steady = n && o.beam_timing == 0;
  const bool online = steady && std::fabs(hz / n / 59.94 - 1.0) <= 0.0005;
  const bool offline = steady && (o.beam_console_rate ? online : std::fabs(hz / n / 60.0 - 1.0) <= 0.0015);
  static const char* const kScan[] = {"off (the whole picture at once)", "down", "up", "right", "left"};
  if (n != old_n || !*logged) {
    *logged = true;
    if (n) host::log("%s: CRT beam simulator on: %.3f Hz display, %d refreshes per game frame, shown by a thread of its own; scan %s, timing %s; "
                     "the game follows the display offline: %s, online: %s; gain %d%%, gamma %.2f%s", who, hz, n,
                     kScan[std::clamp(o.beam_scan, 0, 4)], steady ? "steady" : "stretch", offline ? "yes" : "no", online ? "yes" : "no",
                     o.beam_gain_pct, o.beam_gamma,
                     n % 2 == 0 ? " (an even count: LCD protection acts, if on)" : "");
    else host::log("%s: CRT beam simulator off: %.3f Hz is not a whole multiple (2 to 16 times) of 60 Hz", who, hz);
  }
  pacer.refresh_period = n ? 1.0 / hz : 1.0 / 60.0;
  pacer.locked_n = offline ? n : 0;
  pacer.locked_online_n = online ? n : 0;
  pacer.trim = 0;
  pacer.delay = o.beam_frame_delay;
  pacer.console_rate = o.beam_console_rate;
  pacer.spare = 0;
  if (n) host::set_frame_pacer(&pacer);   // again with the same pacer: the audio speed follows a new period
  else if (host::frame_pacer() == &pacer) host::set_frame_pacer(nullptr);
  return n;
}

// The renderer is going away.
inline void beam_release(BeamPacer& pacer) {
  if (host::frame_pacer() == &pacer) host::set_frame_pacer(nullptr);
}

}  // namespace gx
