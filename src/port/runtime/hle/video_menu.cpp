// The port's video and CRT settings on Melee's own Options > Video (video_menu.h).
// SPDX-License-Identifier: GPL-2.0-or-later
#include "video_menu.h"

#include "../gx/gx_core.h"
#include "../host/host.h"
#include "../host/input_timing.h"
#include "../host/window.h"
#include "sound_menu.h"

namespace mu {
#include "mu_host.h"
}

#include <windows.h>

#include <algorithm>
#include <cstring>
#include <memory>
#include <mutex>

namespace video_menu {
namespace {
static_assert((int)mu_video::Output == (int)mu::MU_VIDEO_OUTPUT && (int)mu_video::Sync == (int)mu::MU_VIDEO_SYNC &&
              (int)mu_video::Tear == (int)mu::MU_VIDEO_TEAR && (int)mu_video::VPos == (int)mu::MU_VIDEO_VPOS &&
              (int)mu_video::Deflicker == (int)mu::MU_VIDEO_DEFLICKER && (int)mu_video::Timing == (int)mu::MU_VIDEO_TIMING &&
              (int)mu_video::Count == (int)mu::MU_VIDEO_SETTINGS, "video_menu.h has the same numbers");
constexpr double kKeep = 15.0;   // seconds to say yes

struct Search {
  std::mutex m;
  bool done = false;
  std::vector<std::string> found;
};

Link g_link;
std::function<void()> g_back;         // a setting is being tried: puts the ones before it back
bool g_restart = false, g_busy = false, g_changed = false;
double g_changed_at = 0;   // a setting that changes at once is saved a second after its last change
double g_until = 0;                   // when a tried one is undone; 0: the picture isn't back yet
std::shared_ptr<Search> g_search;     // a search belongs to its visit; a late thread keeps its own
std::string g_found;
int g_frames = 0, g_late = 0;
double g_last = 0;

bool live(int s) {
  using namespace mu_video;
  return s == Flip || s == Reflex || (s >= Top && s <= Room);
}

void count_again() {
  g_frames = g_late = 0;
  g_last = 0;
  host::input_timing::watched_us.store(0);
  if (g_link.reset) g_link.reset();
}

void restart() {
  g_link.live();
  g_restart = g_busy = true;
  g_until = 0;
}

void copy(char* to, size_t room, const std::string& text) {
  const size_t n = std::min(room - 1, text.size());
  std::memcpy(to, text.data(), n);
  to[n] = 0;
}

// The display the window is on.
void display(mu::MuVideoStatus& s) {
  static double asked = -10;
  static int w = 0, h = 0, hz = 0;
  const double now = host::now_seconds();
  if (now - asked > 0.5) {
    asked = now;
    hz = (int)(host::window_refresh_rate() * 100.0 + 0.5);
    MONITORINFOEXW mi{};
    mi.cbSize = sizeof mi;
    DEVMODEW mode{};
    mode.dmSize = sizeof mode;
    const HWND window = (HWND)g_link.window;
    if (window && GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &mi) &&
        EnumDisplaySettingsW(mi.szDevice, ENUM_CURRENT_SETTINGS, &mode)) {
      w = (int)mode.dmPelsWidth;
      h = (int)mode.dmPelsHeight;
    }
  }
  s.display_w = w; s.display_h = h; s.display_hz = hz;
}

void status(mu::MuVideoStatus& s) {
  s = {};
  if (g_changed && !g_back && host::now_seconds() > g_changed_at + 1.0) {
    g_changed = false;
    g_link.save();
  }
  display(s);
  host::window_client_size(&s.window_w, &s.window_h);
  s.drawn_scale = gx::g_drawn_scale.load(std::memory_order_relaxed);
  s.input_us = host::input_timing::watched_us.load(std::memory_order_relaxed);
  s.drawing_us = (int)(gx::g_gpu_frame_ms.load(std::memory_order_relaxed) * 1000.0f);
  const Timing t = g_link.timing();
  s.frames = g_frames;
  s.late = t.torn >= 0 ? (int)t.late : g_late;
  s.torn = (int)t.torn;
  s.tear_line = t.tear_line;
  s.tear_lines = t.tear_lines;
  s.timed = t.timed || t.crt || t.beam;
  s.crt = t.crt;
  s.beam = t.beam;
  s.busy = g_busy;
  if (g_back && !g_busy) {
    const double now = host::now_seconds();
    if (g_until == 0) g_until = now + kKeep;
    s.left_ms = std::max(0, (int)((g_until - now) * 1000.0));
  }
  s.found = -1;
  if (g_search) {
    std::lock_guard<std::mutex> lk(g_search->m);
    s.searching = !g_search->done;
    if (g_search->done) s.found = (int)g_search->found.size();
  }
  copy(s.mode, sizeof s.mode, t.crt_mode.empty() ? std::string() : sound_menu::font_name(t.crt_mode, 0));
  copy(s.mister, sizeof s.mister, g_link.mister());
}
}  // namespace

void link(Link l) { g_link = std::move(l); }

bool restart_due() {
  const double now = host::now_seconds();
  if (g_last > 0) {   // a frame counts from the one before; one half as long again came late
    ++g_frames;
    if (now - g_last > 0.025) ++g_late;
  }
  g_last = now;
  if (g_back && !g_busy && g_until > 0 && now > g_until + 2.0) {   // the menu went away without an answer
    undo_unkept();
    restart();
  }
  const bool due = g_restart;
  g_restart = false;
  return due;
}

void restarted() {
  if (!g_busy) return;
  g_busy = false;
  gx::g_gpu_frame_ms.store(0.0f);
  count_again();
}

bool asking() { return (bool)g_back; }

void undo_unkept() {
  if (!g_back) return;
  g_back();
  g_back = nullptr;
}

int32_t call(int32_t op, int32_t a, int32_t b, void* io) {
  if (!g_link.get) return 0;
  const bool setting = a >= 0 && a < mu_video::Count;
  switch (op) {
    case mu::MU_VIDEO_OP_OPEN:
      if (g_back) { undo_unkept(); restart(); }
      g_search = nullptr;
      count_again();
      host::input_timing::watched.store(true);
      return mu::MU_VIDEO_CAN | (g_link.crt_available ? mu::MU_VIDEO_CAN_CRT : 0);
    case mu::MU_VIDEO_OP_GET:
      return setting ? g_link.get(a) : 0;
    case mu::MU_VIDEO_OP_SET:
      if (!setting || !live(a)) return 0;
      g_link.set(a, b);
      g_link.live();
      g_changed = true;
      g_changed_at = host::now_seconds();
      return 1;
    case mu::MU_VIDEO_OP_SIZES: {
      const auto sizes = g_link.sizes();
      const int n = std::min((int)sizes.size(), 12);
      if (io) for (int i = 0; i < n; ++i) { ((int32_t*)io)[2 * i] = sizes[(size_t)i].first; ((int32_t*)io)[2 * i + 1] = sizes[(size_t)i].second; }
      return n;
    }
    case mu::MU_VIDEO_OP_TRY:
      if (!setting || live(a) || g_busy || g_back) return 0;
      if (a == mu_video::Mister && b) {   // the one after the last it took, when there are several
        if (!g_search) return 0;
        std::lock_guard<std::mutex> lk(g_search->m);
        const auto& found = g_search->found;
        if (!g_search->done || found.empty()) return 0;
        const auto last = std::find(found.begin(), found.end(), g_found);
        g_found = last == found.end() || last + 1 == found.end() ? found.front() : *(last + 1);
      }
      g_back = g_link.remember();
      if (a == mu_video::Mister) g_link.set_mister(b ? g_found : std::string());
      else g_link.set(a, b);
      host::log("video menu: setting %d tried at %d", a, b);
      restart();
      return 1;
    case mu::MU_VIDEO_OP_KEEP:
      if (!g_back) return 0;
      g_back = nullptr;
      g_link.save();
      host::log("video menu: kept");
      return 1;
    case mu::MU_VIDEO_OP_UNDO:
      if (!g_back) return 0;
      undo_unkept();
      host::log("video menu: undone");
      restart();
      return 1;
    case mu::MU_VIDEO_OP_STATUS:
      if (io) status(*(mu::MuVideoStatus*)io);
      return 1;
    case mu::MU_VIDEO_OP_RESET:
      count_again();
      return 1;
    case mu::MU_VIDEO_OP_LOAD: {   // the processor kept busy, as by a heavy moment: the frame is that much later
      const double until = host::now_seconds() + std::clamp(a, 0, 14) * 0.001;
      while (host::now_seconds() < until) YieldProcessor();
      return 1;
    }
    case mu::MU_VIDEO_OP_MISTER: {
      if (!g_link.find_misters) return 0;
      if (g_search) {
        std::lock_guard<std::mutex> lk(g_search->m);
        if (!g_search->done) return 1;
      }
      g_search = std::make_shared<Search>();
      g_link.post([search = g_search, find = g_link.find_misters] {
        std::vector<std::string> found = find();
        std::lock_guard<std::mutex> lk(search->m);
        search->found = std::move(found);
        search->done = true;
      });
      return 1;
    }
    case mu::MU_VIDEO_OP_CLOSE:
      host::input_timing::watched.store(false);
      if (g_back) { undo_unkept(); restart(); }
      if (g_changed) g_link.save();
      g_changed = false;
      return 1;
    default:
      return 0;
  }
}

}  // namespace video_menu
