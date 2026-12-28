// The program's side of the event menu's television (launcher_host.cpp, "Training CE's event menu"): that section as it is,
// cut out by view_test.sh, with stand-ins for what is round it. Loads, plays, loops, changes clip while one loads, waits for
// the in-game menu, and closes.   view_test <model_files folder> <main.dol> <folder of clips>
// SPDX-License-Identifier: GPL-2.0-or-later
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <string>
#include <thread>
#include <vector>
#include "canvas.h"
#include "event_clip.h"
#include "gx_core.h"
#include "host.h"
#include "launcher.h"
#include "settings.h"

namespace host {
uint8_t* ram = nullptr;
std::filesystem::path training_ce_folder() { return "."; }
}
namespace gx { std::vector<uint8_t> g_fifo; int begun, ended; void view_overlay_begin() { ++begun; } void view_overlay_end() { ++ended; } void view_sync() {} }
#define overlay_begin view_overlay_begin
#define overlay_end view_overlay_end
#define sync view_sync
namespace {
std::string g_dir;
std::vector<uint8_t> g_dol;
bool read_file(const std::string& p, std::vector<uint8_t>& out) {
  std::ifstream f(p, std::ios::binary);
  if (!f) return false;
  out.assign(std::istreambuf_iterator<char>(f), {});
  return true;
}
uint32_t be32(const uint8_t* p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
bool dol_read(uint32_t addr, void* dst, uint32_t size) {
  const uint8_t* b = g_dol.data();
  for (int i = 0; g_dol.size() >= 0x100 && i < 18; ++i) {
    const uint32_t off = be32(b + 4 * i), a = be32(b + 72 + 4 * i), z = be32(b + 144 + 4 * i);
    if (z && addr >= a && addr + size <= a + z && off + (addr - a) + size <= g_dol.size()) { std::memcpy(dst, b + off + (addr - a), size); return true; }
  }
  return false;
}
}  // namespace
namespace launcher {
struct LiveOptions { app::Settings* settings = nullptr; std::string settings_path; void* hwnd = nullptr; const char* version = ""; std::string crt_status; };
struct ClipAsk { std::string name; const uint8_t* file = nullptr; size_t size = 0; int32_t frame = 0; float x0 = 0, y0 = 0, x1 = 0, y1 = 0, bright = 0; };
struct ClipNow { int32_t length = 0; ClipPad pad; };
namespace {
struct Live {};
std::unique_ptr<LiveOptions> g_corner_options;
std::unique_ptr<Live> g_live;
uint32_t g_live_opens = 0;
bool near_frame(int32_t at, int32_t want) { return want >= at && want - at <= 6; }
double seconds() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
Environment make_environment(app::Settings&, const std::string&, void*, const char*, const std::string&) {
  Environment env;
  env.disc_file = [](const std::string& name, std::vector<uint8_t>& out) { return read_file(g_dir + name, out); };
  env.dol_read = dol_read;
  return env;
}
}  // namespace
void clips_join();
#include "clips_section.inc"
}  // namespace launcher
using namespace launcher;

static int failed;
#define CHECK(c) do { if (!(c)) { std::printf("FAILED line %d: %s\n", __LINE__, #c); ++failed; } } while (0)

int main(int argc, char** argv) {
  if (argc < 4) return 2;
  g_dir = std::string(argv[1]) + "/";
  read_file(argv[2], g_dol);
  std::vector<uint8_t> ram(0x08000000);
  host::ram = ram.data();
  app::Settings settings;
  std::vector<uint8_t> a, b, bad{1, 2, 3};
  if (!read_file(std::string(argv[3]) + "/wavedash.clip", a) || !read_file(std::string(argv[3]) + "/slideoff.clip", b)) return 2;
  ClipNow now;
  double slowest = 0;
  const auto step = [&](const std::vector<uint8_t>& f, const char* name, int frame) {
    ClipAsk ask{name, f.data(), f.size(), frame, 403, 131, 576.5f, 230.5f, 1};
    const double from = seconds();
    const int state = clips_step(ask, now);
    clips_draw();
    clips_tick();
    slowest = std::max(slowest, seconds() - from);
    gx::g_fifo.clear();
    return state;
  };
  const auto ready = [&](const std::vector<uint8_t>& f, const char* name, int frame) {
    for (int i = 0; i < 4000; ++i) {
      const int s = step(f, name, frame);
      if (s != 1) return s;
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return 1;
  };
  CHECK(step(a, "wavedash", 0) == 0);   // the in-game menu's settings aren't there yet
  g_corner_options = std::make_unique<LiveOptions>();
  g_corner_options->settings = &settings;
  CHECK(step(a, "wavedash", 0) == 1);
  CHECK(ready(a, "wavedash", 0) == 2);
  CHECK(now.length == 59);
  int drawn = gx::begun, lit = 0;
  for (int i = 0; i < 100; ++i) { CHECK(step(a, "wavedash", i) == 2); lit += now.pad.buttons != 0; }   // past its end: its last
  CHECK(gx::begun == drawn + 100 && lit > 0 && lit < 60);
  for (int loop = 0; loop < 3; ++loop) {                                                            // round again
    CHECK(step(a, "wavedash", 0) == 1);
    CHECK(ready(a, "wavedash", 0) == 2);
    for (int i = 0; i < 59; ++i) CHECK(step(a, "wavedash", i) == 2);
  }
  for (int i = 0; i < 12; ++i) { step(b, "slideoff", 0); step(a, "wavedash", 0); }                   // changed while it loads
  CHECK(ready(b, "slideoff", 0) == 2);
  CHECK(now.length == 81);
  CHECK(step(a, "wavedash", 0) == 1);
  clips_join();                                                                                      // the in-game menu tried to open, and didn't
  CHECK(ready(a, "wavedash", 0) == 2);
  step(b, "slideoff", 0);
  clips_join(); ++g_live_opens; g_live = std::make_unique<Live>();                                    // it did: nothing of ours is drawn
  drawn = gx::begun;
  for (int i = 0; i < 5; ++i) CHECK(step(b, "slideoff", 0) == 1);
  CHECK(gx::begun == drawn);
  g_live.reset();
  CHECK(ready(b, "slideoff", 0) == 2);                                                               // and back
  CHECK(ready(bad, "bad", 0) == 0);
  CHECK(step(bad, "bad", 0) == 0);
  step(a, "wavedash", 0);
  clips_close();                                                                                     // left while it loads
  for (int i = 0; g_clips && i < 4000; ++i) { clips_tick(); std::this_thread::sleep_for(std::chrono::milliseconds(5)); }
  CHECK(!g_clips);
  CHECK(ready(a, "wavedash", 0) == 2);                                                               // and opened again
  drawn = gx::begun;                                                                                 // an event was entered: nobody asks, nobody draws
  for (int i = 0; i < 9; ++i) clips_tick();
  CHECK(g_clips && gx::begun == drawn);
  for (int i = 0; i < 3; ++i) clips_tick();
  CHECK(!g_clips && gx::begun == drawn);
  CHECK(ready(a, "wavedash", 0) == 2);
  clips_close(); clips_draw(); clips_tick();
  CHECK(!g_clips && gx::begun == gx::ended);
  std::printf("%s; the slowest call on the game's thread %.2f ms\n", failed ? "FAILED" : "PASS", slowest * 1000);
  return failed != 0;
}
