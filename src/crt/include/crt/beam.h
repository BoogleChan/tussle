// What frame delay needs from the platform: where the beam is, and a clock.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace crt {

struct ScanState {
  bool ok = false;         // false: the driver did not answer
  bool in_vblank = false;  // authoritative; the line number is not always meaningful inside vblank
  int counter = 0;         // the driver's raw scanline counter
};

class ScanlineSource {
 public:
  virtual ~ScanlineSource() = default;
  virtual ScanState read() = 0;
};

class Clock {
 public:
  virtual ~Clock() = default;
  virtual double now() = 0;                  // seconds, monotonic
  virtual void sleep_for(double seconds) = 0;  // may oversleep; callers spin the last stretch
  virtual void spin_pause() {}                 // one turn of such a spin (a test clock moves time on here)
};

// steady_clock + std::this_thread::sleep_for. Fine for tests and non-Windows builds.
class StdClock final : public Clock {
 public:
  double now() override;
  void sleep_for(double seconds) override;
};

}  // namespace crt
