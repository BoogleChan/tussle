// SPDX-License-Identifier: GPL-3.0-or-later
#include "crt/beam.h"

#include <chrono>
#include <thread>

namespace crt {

double StdClock::now() {
  using namespace std::chrono;
  return duration<double>(steady_clock::now().time_since_epoch()).count();
}

void StdClock::sleep_for(double seconds) {
  if (seconds > 0) std::this_thread::sleep_for(std::chrono::duration<double>(seconds));
}

}  // namespace crt
