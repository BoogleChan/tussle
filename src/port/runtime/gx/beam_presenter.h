// The CRT beam simulator's own thread: one refresh of the scan for every vertical blank of the display, whatever the
// game is doing (beam_schedule.h decides what each shows). The renderer composes a picture for each game frame,
// publishes it and goes on; it never waits for a refresh. Before 2026-12-22 the renderer's thread presented a frame's
// N refreshes itself, which took the whole 16.7 ms, and the game waited for it before every frame: a frame made longer by
// a rollback was late every time, online and off.
//
// What spaces the refreshes is the swap chain alone: the thread is let through when there is room in the display's line
// (two at most), picks the part of the scan, draws it and presents with V-Sync. Until 2026-12-23 it waited for the
// vertical blank as well, with one in line: whenever the swap chain's wait ended after the next blank, a refresh was lost
// and the one before stayed up twice as long (uneven flashes and black bands on a 360 Hz screen). The blank is only
// waited for where the driver's settings turn V-Sync off and presents come back at once.
//
// Whoever changes the swap chain or the pictures (a resize, fullscreen) holds take() meanwhile.
//
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <windows.h>
#include <atomic>
#include <functional>
#include <mutex>
#include <thread>
#include "beam_pacer.h"
#include "beam_schedule.h"
#include "host.h"
#include "input_timing.h"
#include "vblank_model.h"

namespace gx {

// Waits for the vertical blank of the display a window is on. On the presenter's thread only.
class BlankWait {
 public:
  ~BlankWait() { close(); }
  bool open(HWND window, double hz) {
    close();
    nominal_ = hz > 1 ? 1.0 / hz : 1.0 / 60.0;
    HMODULE gdi = GetModuleHandleW(L"gdi32.dll");
    if (!gdi) gdi = LoadLibraryW(L"gdi32.dll");
    auto proc = [gdi](const char* name) { return gdi ? reinterpret_cast<void*>(GetProcAddress(gdi, name)) : nullptr; };
    const PfnOpen open_adapter = reinterpret_cast<PfnOpen>(proc("D3DKMTOpenAdapterFromHdc"));
    wait_ = reinterpret_cast<PfnWait>(proc("D3DKMTWaitForVerticalBlankEvent"));
    close_ = reinterpret_cast<PfnClose>(proc("D3DKMTCloseAdapter"));
    MONITORINFOEXW monitor{};
    monitor.cbSize = sizeof monitor;
    if (!open_adapter || !wait_ || !close_ || !GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitor)) return false;
    HDC dc = CreateDCW(nullptr, monitor.szDevice, nullptr, nullptr);
    if (!dc) return false;
    OpenAdapter o{};
    o.hDc = dc;
    const LONG opened = open_adapter(&o);
    DeleteDC(dc);
    if (opened != 0) return false;
    adapter_ = o.hAdapter;
    source_ = o.VidPnSourceId;
    return true;
  }
  void close() {
    if (adapter_) { CloseAdapter c{adapter_}; close_(&c); adapter_ = 0; }
    model_.clear();
    since_fit_ = 0;
    period_ = 0;
    last_ = 0;
  }
  // Returns just after a blank: the time. Without one to wait on, a refresh after the last time.
  double wait() {
    for (int tries = 0; adapter_ && tries < 16; ++tries) {
      WaitBlank w{adapter_, 0, source_};
      if (wait_(&w) != 0) break;
      const double now = host::now_seconds();
      const auto v = filter_.add(now);
      if (v == WakeFilter::kSkip) continue;
      if (v == WakeFilter::kSleep) { Sleep(4); filter_.slept(host::now_seconds()); continue; }
      model_.add(now);
      if (++since_fit_ >= 60) {
        since_fit_ = 0;
        double p = 0, last = 0;
        if (model_.fit(&p, &last) && p > 0.98 * nominal_ && p < 1.02 * nominal_) period_ = p;
      }
      if (last_ > 0 && now - last_ > 1.5 * nominal_) missed += (uint64_t)(std::min(now - last_, 1.0) / nominal_ + 0.5) - 1;
      return last_ = now;
    }
    // No blanks (the display asleep, a remote session): the clock keeps the rate.
    const double until = last_ > 0 ? last_ + nominal_ : host::now_seconds();
    for (double left = until - host::now_seconds(); left > 0; left = until - host::now_seconds())
      if (left > 0.002) Sleep(1); else YieldProcessor();
    return last_ = host::now_seconds();
  }
  double period() const { return period_ > 0 ? period_ : nominal_; }
  uint64_t missed = 0;   // blanks that passed without a wake

 private:
  // Documented layouts from d3dkmthk.h (as app/vsync_pacer.cpp).
  struct OpenAdapter { HDC hDc; UINT hAdapter; LUID AdapterLuid; UINT VidPnSourceId; };
  struct WaitBlank { UINT hAdapter; UINT hDevice; UINT VidPnSourceId; };
  struct CloseAdapter { UINT hAdapter; };
  using PfnOpen = LONG(APIENTRY*)(OpenAdapter*);
  using PfnWait = LONG(APIENTRY*)(const WaitBlank*);
  using PfnClose = LONG(APIENTRY*)(CloseAdapter*);
  PfnWait wait_ = nullptr;
  PfnClose close_ = nullptr;
  UINT adapter_ = 0, source_ = 0;
  VBlankModel model_;
  WakeFilter filter_;
  int since_fit_ = 0;
  double nominal_ = 1.0 / 60.0, period_ = 0, last_ = 0;
};

class BeamPresenter {
 public:
  explicit BeamPresenter(BeamPacer& pacer) : pacer_(pacer) {}
  ~BeamPresenter() { stop(); }
  BeamSchedule schedule;
  using Pick = std::function<BeamShow()>;
  using Show = std::function<bool(const Pick&)>;

  // show: wait for room in the display's line, call its argument for the part of the scan, draw and present it, on this
  // thread; false: it could not (hidden, a resize due). It must not hold the game up while it waits.
  // done: whether the GPU has finished picture i.
  void start(const char* who, HWND window, Show show, std::function<bool(int)> done) {
    stop();
    who_ = who; window_ = window;
    show_ = std::move(show); done_ = std::move(done);
    quit_ = false;
    wake_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    thread_ = std::thread([this] { run(); });
  }
  void stop() {
    if (thread_.joinable()) {
      quit_ = true;
      SetEvent(wake_);
      thread_.join();
    }
    if (wake_) { CloseHandle(wake_); wake_ = nullptr; }
  }

  // With take() held (or before start): N refreshes a game frame on a display of hz; 0: nothing is shown.
  void configure(int n, double hz, bool lcd, bool steady) {
    n_ = n; hz_ = hz; lcd_ = lcd;
    schedule.steady = steady;
    reopen_ = true;
    schedule.reset();
  }

  // The renderer: picture i was handed to the GPU.
  void publish(int i) {
    counts_[i] = host::input_timing::take(&ticks_[i]);
    const double now = host::now_seconds();
    const BeamPacer::Frame frame = pacer_.frame_at(now);
    schedule.publish(i, now, frame.planned, frame.tick);
    if (wake_) SetEvent(wake_);
  }

  // The swap chain and the pictures are the caller's while this lives; the thread shows nothing.
  class Hold {
   public:
    explicit Hold(BeamPresenter& p) : p_(&p) { ++p.wanted_; p.mutex_.lock(); }
    Hold(const Hold&) = delete;
    Hold& operator=(const Hold&) = delete;
    ~Hold() { p_->mutex_.unlock(); --p_->wanted_; }
   private:
    BeamPresenter* p_;
  };

 private:
  void run() {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    BlankWait blank;
    RefreshClock clock;
    bool waiting = true;       // for a first picture: nothing to show yet
    bool by_blank = false;     // the driver ignores V-Sync
    while (!quit_) {
      if (reopen_.exchange(false)) {
        waiting = true;
        by_blank = false;
        clock.start(hz_ > 1 ? 1.0 / hz_ : 1.0 / 60.0);
      }
      if (waiting) WaitForSingleObject(wake_, 100);
      if (quit_) break;
      if (n_ <= 0) { waiting = true; continue; }
      if (wanted_) { Sleep(1); continue; }   // the renderer is changing something: it goes first
      if (by_blank) blank.wait();
      std::lock_guard<std::recursive_mutex> lock(mutex_);
      if (n_ <= 0 || reopen_) continue;
      waiting = !schedule.any(done_);
      if (waiting) continue;
      BeamShow s;
      double begin = 0;
      const bool shown = show_([&] {
        begin = host::now_seconds();
        const double now = clock.add(begin), period = clock.period();
        const int locked = pacer_.lock_now();
        schedule.next(now, period, pacer_.tick(), n_, lcd_, done_, &s);
        pacer_.spare = schedule.spare_s();
        // The game follows the display: brought, over a few seconds, to where its pictures wait a third of a refresh.
        const double wait = schedule.wait_s();
        pacer_.trim = locked && wait > -1 ? std::clamp(0.01 * (wait - 0.3 * period), -3e-5, 3e-5) : 0.0;
        if (s.clock_shift) pacer_.shift(s.clock_shift * period);
        pacer_.refresh_period = period;
        return s;
      });
      if (shown && s.fresh && counts_[s.cur]) host::input_timing::shown(ticks_[s.cur], begin, host::now_seconds());
      if (!shown) Sleep(10);
      if (clock.unpaced() && !by_blank) {
        by_blank = true;
        const bool open = blank.open(window_, hz_);
        host::log("%s: CRT beam simulator: refreshes are not held to the display (V-Sync turned off in the graphics driver's settings?); "
                  "timed by %s instead", who_, open ? "the vertical blank" : "the clock");
      }
      if (schedule.cycles >= (logged_ ? 3600u : 600u)) {   // after ten seconds, then about once a minute
        logged_ = true;
        host::log("%s: beam: %d refreshes a frame, %.3f Hz | %llu cycles: %llu showed the last picture again, %llu pictures not shown, "
                  "%llu a refresh longer, %llu shorter | %ld refreshes lost | a picture ready %.2f ms after its frame starts, waits %.2f ms%s%s",
                  who_, n_.load(), 1.0 / clock.period(), (unsigned long long)schedule.cycles, (unsigned long long)schedule.repeats,
                  (unsigned long long)schedule.dropped, (unsigned long long)schedule.longer, (unsigned long long)schedule.shorter,
                  clock.lost(), schedule.work_s() * 1000.0, std::max(0.0, schedule.wait_s()) * 1000.0,
                  pacer_.lock_now() ? ", the game follows the display" : "", pacer_.delays() ? ", frames started late to match" : "");
        schedule.cycles = schedule.repeats = schedule.dropped = schedule.longer = schedule.shorter = 0;
        clock.clear_lost();
      }
    }
  }

  BeamPacer& pacer_;
  const char* who_ = "";
  HWND window_ = nullptr;
  Show show_;
  std::function<bool(int)> done_;
  std::recursive_mutex mutex_;
  std::atomic<int> wanted_{0};
  std::atomic<bool> quit_{false}, reopen_{false};
  std::atomic<int> n_{0};
  std::atomic<double> hz_{0};
  std::atomic<bool> lcd_{false};
  host::TickTiming ticks_[kBeamPictures] = {};   // each picture's, for the log's input timing
  bool counts_[kBeamPictures] = {};
  bool logged_ = false;
  HANDLE wake_ = nullptr;
  std::thread thread_;
};

}  // namespace gx
