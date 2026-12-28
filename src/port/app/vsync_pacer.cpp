// V-Sync pacing (vsync_pacer.h): a thread waits on the display's vertical blank (D3DKMTWaitForVerticalBlankEvent)
// and signals each one; the game's frame starts on it (host::FramePacer::begin_frame, before the input read).
// SPDX-License-Identifier: GPL-2.0-or-later
#include "vsync_pacer.h"

#include <windows.h>
#include <atomic>
#include <cmath>
#include <mutex>
#include <string>
#include <thread>

#include "host.h"
#include "window.h"
#include "vblank_model.h"

namespace app {
namespace {

// Documented layouts from d3dkmthk.h, declared here so the build needs no WDK (as crt/src/win32/win32.cpp).
using KmtHandle = UINT;
struct KmtOpenAdapterFromHdc { HDC hDc; KmtHandle hAdapter; LUID AdapterLuid; UINT VidPnSourceId; };
struct KmtWaitForVerticalBlankEvent { KmtHandle hAdapter; KmtHandle hDevice; UINT VidPnSourceId; };
struct KmtCloseAdapter { KmtHandle hAdapter; };
using PfnOpen = LONG(APIENTRY*)(KmtOpenAdapterFromHdc*);
using PfnWait = LONG(APIENTRY*)(const KmtWaitForVerticalBlankEvent*);
using PfnClose = LONG(APIENTRY*)(KmtCloseAdapter*);

class VsyncPacer final : public host::FramePacer {
 public:
  ~VsyncPacer() override { stop(); }

  bool start(void* hwnd) {
    HMODULE gdi = GetModuleHandleW(L"gdi32.dll");
    if (!gdi) gdi = LoadLibraryW(L"gdi32.dll");
    auto proc = [gdi](const char* name) { return gdi ? reinterpret_cast<void*>(GetProcAddress(gdi, name)) : nullptr; };
    open_ = reinterpret_cast<PfnOpen>(proc("D3DKMTOpenAdapterFromHdc"));
    wait_ = reinterpret_cast<PfnWait>(proc("D3DKMTWaitForVerticalBlankEvent"));
    close_ = reinterpret_cast<PfnClose>(proc("D3DKMTCloseAdapter"));
    if (!open_ || !wait_ || !close_) return fail("this Windows has no vertical blank wait");
    MONITORINFOEXW monitor{};
    monitor.cbSize = sizeof monitor;
    if (!hwnd || !GetMonitorInfoW(MonitorFromWindow((HWND)hwnd, MONITOR_DEFAULTTONEAREST), &monitor))
      return fail("the window's display was not found");
    for (const wchar_t* c = monitor.szDevice; *c; ++c) device_ += (char)*c;
    const double hz = host::window_refresh_rate();
    if (hz < 59.0) return fail(device_ + " runs below 59 Hz");
    HDC dc = CreateDCW(nullptr, monitor.szDevice, nullptr, nullptr);
    if (!dc) return fail("no device context for " + device_);
    KmtOpenAdapterFromHdc open{};
    open.hDc = dc;
    const LONG opened = open_(&open);
    DeleteDC(dc);
    if (opened != 0) return fail("the display's adapter did not open");
    adapter_ = open.hAdapter;
    source_ = open.VidPnSourceId;
    // About 60 Hz: one game frame a refresh, the game at the display's rate (as on a CRT). Faster: the
    // game keeps its own 60 Hz clock and each frame waits for the first blank after its tick.
    own_clock_ = hz > 61.0;
    period_.store(1.0 / hz);
    event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);   // auto-reset: one frame start per blank
    running_.store(true);
    thread_ = std::thread([this] { run(); });
    host::log("display: V-Sync paced from %s's vertical blank (%.2f Hz%s): each frame starts on a blank, then its input is read",
              device_.c_str(), hz, own_clock_ ? ", the game on its own 60 Hz clock" : ", the game at the display's rate");
    return true;
  }

  void stop() {
    if (running_.exchange(false) && thread_.joinable()) thread_.join();   // the wait returns at the next blank
    if (adapter_) { KmtCloseAdapter c{adapter_}; close_(&c); adapter_ = 0; }
    if (event_) { CloseHandle(event_); event_ = nullptr; }
  }

  void begin_frame() override {
    const double period = period_.load(std::memory_order_relaxed);
    if (own_clock_) {
      // The game's own 60 Hz tick (Slippi Online's speed nudges included), then the next blank.
      const double game = 0.016667 / host::emulation_speed();
      double now = host::now_seconds();
      next_tick_ = next_tick_ > 0 ? next_tick_ + game : now;
      if (now - next_tick_ > 0.034) next_tick_ = now;   // after a stall, go on at 60 Hz instead of racing to catch up
      while (next_tick_ - now > 0.002) { Sleep(1); now = host::now_seconds(); }
      while (host::now_seconds() < next_tick_) YieldProcessor();
      ResetEvent(event_);
    }
    // A blank that came while the frame was still running starts the next one at once (it is late
    // already); otherwise the wait ends on the coming blank. No blanks (display asleep, thread gone):
    // a refresh and a half, then the frame starts anyway.
    const DWORD timeout = (DWORD)std::ceil(period * 1500.0);
    if (WaitForSingleObject(event_, timeout) == WAIT_TIMEOUT) ++timeouts_;
    // The sound's speed follows the measured rate (set_frame_pacer works it out from period_s).
    if (!own_clock_ && std::fabs(period - applied_period_) > 2e-6) {
      applied_period_ = period;
      host::set_frame_pacer(this);
    }
  }

  double period_s() const override {
    return own_clock_ ? 0.016667 / host::emulation_speed() : period_.load(std::memory_order_relaxed);
  }

  void log_stats() const {
    host::log("display: V-Sync pacing stopped (%.3f Hz measured, %llu frame starts without a blank)",
              1.0 / period_.load(), (unsigned long long)timeouts_);
  }

 private:
  bool fail(const std::string& why) {
    host::log("display: V-Sync pacing off (%s); the game keeps its own clock", why.c_str());
    return false;
  }

  void run() {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    gx::VBlankModel model;
    gx::WakeFilter filter;
    int since_fit = 0;
    while (running_.load(std::memory_order_relaxed)) {
      KmtWaitForVerticalBlankEvent w{adapter_, 0, source_};
      if (wait_(&w) != 0) { Sleep(4); continue; }
      const double now = host::now_seconds();
      switch (filter.add(now)) {
        case gx::WakeFilter::kBlank:
          SetEvent(event_);
          model.add(now);
          if (++since_fit >= 60) {
            since_fit = 0;
            double p = 0, last = 0;
            if (model.fit(&p, &last) && p > 1.0 / 75.0 && p < 1.0 / 55.0) period_.store(p, std::memory_order_relaxed);
          }
          break;
        case gx::WakeFilter::kSkip: break;
        case gx::WakeFilter::kSleep: Sleep(4); filter.slept(host::now_seconds()); break;
      }
    }
  }

  PfnOpen open_ = nullptr;
  PfnWait wait_ = nullptr;
  PfnClose close_ = nullptr;
  KmtHandle adapter_ = 0;
  UINT source_ = 0;
  std::string device_;
  bool own_clock_ = false;
  double next_tick_ = 0;
  double applied_period_ = 0;
  std::atomic<double> period_{1.0 / 60.0};
  std::atomic<bool> running_{false};
  HANDLE event_ = nullptr;
  std::thread thread_;
  unsigned long long timeouts_ = 0;
};

VsyncPacer* g_pacer = nullptr;

}  // namespace

bool vsync_pacing_start(void* hwnd) {
  vsync_pacing_stop();
  auto* p = new VsyncPacer();
  if (!p->start(hwnd)) { delete p; return false; }
  g_pacer = p;
  host::set_frame_pacer(p);
  return true;
}

void vsync_pacing_stop() {
  if (!g_pacer) return;
  if (host::frame_pacer() == g_pacer) host::set_frame_pacer(nullptr);
  g_pacer->stop();
  g_pacer->log_stats();
  delete g_pacer;
  g_pacer = nullptr;
}

bool vsync_pacing_active() { return g_pacer != nullptr; }

}  // namespace app
