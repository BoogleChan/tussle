// Offline input delay (offline_input_delay.h). It changes the sampled controls, never the simulation clock.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "offline_input_delay.h"
#include "input_timing.h"
#include "slippi_online.h"
#include <atomic>

namespace host::offline_delay {
namespace {
std::atomic<int> g_frames{0};
}  // namespace
void set_frames(int n) { g_frames.store(std::clamp(n, 0, 9), std::memory_order_relaxed); }
int frames() { return g_frames.load(std::memory_order_relaxed); }
void apply(PadState pads[4], bool gameplay, uint32_t scene) {
  static Queue queue;
  const int n = frames();
  const bool active = n > 0 && gameplay && slippi::online::session_mode() < 0;
  input_timing::offline_delay_now.store(active ? n : 0, std::memory_order_relaxed);   // for the log
  queue.apply(pads, active, n, retrace_count(), scene);
}
}  // namespace host::offline_delay
