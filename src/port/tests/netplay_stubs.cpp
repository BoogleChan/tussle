// Stand-ins for the host services the online layer calls, for building the netplay tests with g++ and without the rest
// of the runtime (tests/netplay_check.sh). The CMake build links the real runtime instead: never add this file there.
// NETPLAY_LOG=1 prints the host's log. At exit it prints each netplay message id the program sent and how.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "exi_slippi.h"
#include "gx_core.h"
#include "gx_osd.h"
#include "host.h"
#include "slippi_report.h"
#include "window.h"
#include <enet/enet.h>
#include <atomic>
#include <chrono>
#include <thread>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

static std::atomic<uint32_t> g_sent[256];   // by message id: the ENet flags it was sent with, + 0x80000000
static struct PrintSent { PrintSent() { std::atexit(print); std::at_quick_exit(print); } static void print() {
  if (!std::getenv("NETPLAY_WIRE")) return;
  std::printf("= sent:");
  for (int i = 0x80; i < 256; ++i) if (g_sent[i]) std::printf(" %02X/%X", i, g_sent[i].load() & 0xFFFF);
  std::printf("\n");
  std::fflush(stdout);
} } g_print_sent;
extern "C" ENetPacket* __real_enet_packet_create(const void*, size_t, enet_uint32);
extern "C" ENetPacket* __wrap_enet_packet_create(const void* data, size_t size, enet_uint32 flags) {
  if (data && size) g_sent[*(const uint8_t*)data] |= flags | 0x80000000u;
  return __real_enet_packet_create(data, size, flags);
}

namespace host {
Options options;
uint8_t* game_image = nullptr;
void (*native_retrace)() = nullptr;
double now_seconds() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
void log(const char* fmt, ...) {
  static const bool on = std::getenv("NETPLAY_LOG") != nullptr;
  if (!on) return;
  va_list a; va_start(a, fmt); std::vprintf(fmt, a); va_end(a); std::printf("\n");
}
uint32_t retrace_count() { return (uint32_t)(now_seconds() * 60); }
void set_emulation_speed(double) {}
double tick_hold(double) { return 0; }
TickTiming& tick_timing() { static TickTiming t{}; return t; }
double last_sim_frame_work_ms() { return 1; }
bool last_sim_frame_late() { return false; }
double recent_sim_frame_work_ms() { return 1; }
bool recent_sim_frames_steady() { return true; }
uint8_t* ptr(uint32_t, uint32_t) { std::abort(); }
uint32_t rd32(uint32_t) { std::abort(); }
uint8_t rd8(uint32_t) { std::abort(); }
void mark_ram_write(uint32_t, uint32_t) {}
void gcadapter_set_report_callback(GcAdapterReportFn) {}
bool gcadapter_wait_report(uint64_t*, int timeout_us) {   // no adapter here: the plain wait
  std::this_thread::sleep_for(std::chrono::microseconds(timeout_us));
  return false;
}
uint64_t gcadapter_game_polls(int) { return 0; }
uint64_t input_game_polls() { return 0; }
void input_last_pads(PadState out[4]) { std::memset(out, 0, 4 * sizeof *out); }
void input_read_devices(PadState out[4]) { std::memset(out, 0, 4 * sizeof *out); }
void input_script_peek(uint32_t, PadState out[4]) { std::memset(out, 0, 4 * sizeof *out); }
bool input_script_active() { return false; }
bool input_suggestion_pad(int, const uint8_t*, uint8_t*) { return false; }
int input_port_adapter(int) { return -1; }
void input_note_pad_frame(int32_t) {}
void input_mark_match_start() {}
}  // namespace host
namespace gx {
void mark_discontinuity(bool) {}
namespace osd { void set_ping_lines(const std::vector<PingLine>&) {} }
}  // namespace gx
namespace slippi {
const std::string& last_replay_path() { static const std::string none; return none; }
namespace report {
void init(const std::string&, const std::string&) {}
void shutdown() {}
void log_game(const GameReport&) {}
bool http_get(const std::string&, std::string*, int*) { return false; }
}  // namespace report
}  // namespace slippi
