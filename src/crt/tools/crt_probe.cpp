// crt_probe: try CRT mode on the CRT Emudriver PC before it goes into the game. It renders and
// presents through Vulkan, the game's target backend.
//
//   crt_probe --list
//   crt_probe [options]
//
//   --display X        auto | monitor index digit | \\.\DISPLAYn | part of the GPU name ("Radeon")
//   --monitor PRESET   Switchres monitor preset (default generic_15)
//   --refresh HZ       default 59.94
//   --progressive      640x240p instead of 640x480i
//   --super-width N    super resolution width tried first (default 2560, 0 = only 640)
//   --hsize X --hshift N --vshift N    picture geometry (Switchres)
//   --top-overscan-lines N --bottom-overscan-lines N   picture lines the CRT hides, where a flip is
//                      invisible (default 6 at the top, 0 at the bottom)
//   --flip-window-delay-lines N   lines into vblank before a flip may happen (default 3); raise it
//                      if a tear shows at the very bottom
//   --seconds S        default 20
//   --sim-ms MS        stand-in for simulating one game frame (default 0.5)
//   --online           plan for Slippi's 7-frame rollbacks, and simulate them (10% of frames)
//   --budget-quantile Q  share of recent frames the budget covers (default 0.98; 0.99 also covers
//                      the driver's rare slow presents: fewer tears, more latency on every frame)
//   --no-fse           do not ask Vulkan for exclusive fullscreen
//   --backend none     no rendering: a busy-wait of --work-ms (default 2) stands in for it
//
// On the CRT: a white bar moving left to right (a break in it = a visible tear),
// 1-line stripes at the top (flickering grey in 480i = both fields shown), a block blinking every
// frame. Esc quits. The desktop mode comes back on exit, Esc, Ctrl+C and a crash.
// Everything printed also goes to crt_probe_log.txt (Switchres' own log: crt_probe_switchres_log.txt).
// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include "crt/crt_display.h"
#include "crt/vk_presenter.h"

namespace {

volatile LONG g_stop = 0;
BOOL WINAPI on_ctrl(DWORD type) {
  InterlockedExchange(&g_stop, 1);
  // Closing the console ends the process within seconds: put the desktop mode back now.
  if (type != CTRL_C_EVENT && type != CTRL_BREAK_EVENT) crt::emergency_restore_display();
  return TRUE;
}

// What the frame loop is doing, for the watchdog: a run that stops making progress (a driver call
// that never returns) is reported with the step it is stuck in, and the desktop mode is restored.
std::atomic<const char*> g_phase{"starting"};
std::atomic<long> g_progress{0};
std::atomic<bool> g_watch{false};
std::atomic<bool> g_trace{false};  // the first frame's steps go in the log: a silent exit still shows where
void out(const char* fmt, ...);
void phase(const char* p) {
  g_phase.store(p);
  g_progress.fetch_add(1);
  if (g_trace.load()) out("  first frame: %s\n", p);
}

FILE* g_log = nullptr;
void out(const char* fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  std::vprintf(fmt, ap);
  va_end(ap);
  if (g_log) {
    va_start(ap, fmt);
    std::vfprintf(g_log, fmt, ap);
    va_end(ap);
    std::fflush(g_log);
  }
}

// A crash (often inside a driver DLL) goes in the log with the step and the DLL it happened in.
std::atomic<long> g_frame{0};
LONG WINAPI on_crash(EXCEPTION_POINTERS* ep) {
  const EXCEPTION_RECORD* er = ep ? ep->ExceptionRecord : nullptr;
  char module[MAX_PATH] = "unknown";
  HMODULE h = nullptr;
  if (er && GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                               static_cast<LPCSTR>(er->ExceptionAddress), &h))
    GetModuleFileNameA(h, module, MAX_PATH);
  out("CRASHED: exception 0x%08lX in %s (offset 0x%llX), during: %s, frame %ld. Restoring the desktop mode.\n",
      er ? static_cast<unsigned long>(er->ExceptionCode) : 0ul, module,
      er && h ? static_cast<unsigned long long>(static_cast<const char*>(er->ExceptionAddress) -
                                                reinterpret_cast<const char*>(h))
              : 0ull,
      g_phase.load(), g_frame.load());
  crt::emergency_restore_display();
  return EXCEPTION_CONTINUE_SEARCH;
}

void watchdog() {
  long last = -1;
  int still = 0;
  while (g_watch.load()) {
    Sleep(250);
    const long now = g_progress.load();
    still = (now == last) ? still + 1 : 0;
    last = now;
    if (still == 12) {  // 3 s without progress
      out("STUCK for 3 s in: %s (frame step %ld). Restoring the desktop mode and exiting.\n", g_phase.load(), now);
      crt::emergency_restore_display();
      if (g_log) std::fflush(g_log);
      ExitProcess(3);
    }
  }
}

void busy_wait(crt::Clock& clock, double seconds) {
  const double end = clock.now() + seconds;
  while (clock.now() < end) {
  }
}

double pct(std::vector<double> v, double p) {
  if (v.empty()) return 0;
  std::sort(v.begin(), v.end());
  return v[static_cast<size_t>(p * (v.size() - 1))];
}

// A borderless window covering the CRT's display, as the game will have.
LRESULT CALLBACK window_proc(HWND h, UINT msg, WPARAM w, LPARAM l) {
  if ((msg == WM_KEYDOWN && w == VK_ESCAPE) || msg == WM_CLOSE) {
    InterlockedExchange(&g_stop, 1);
    return 0;
  }
  if (msg == WM_SETCURSOR) {
    SetCursor(nullptr);
    return TRUE;
  }
  return DefWindowProcW(h, msg, w, l);
}

struct CrtWindow {
  HWND hwnd = nullptr;
  HMONITOR monitor = nullptr;
  int x = 0, y = 0, w = 0, h = 0;

  bool create(const std::string& device) {
    DEVMODEA dm{};
    dm.dmSize = sizeof dm;
    if (!EnumDisplaySettingsA(device.c_str(), ENUM_CURRENT_SETTINGS, &dm)) return false;
    x = dm.dmPosition.x;
    y = dm.dmPosition.y;
    w = static_cast<int>(dm.dmPelsWidth);
    h = static_cast<int>(dm.dmPelsHeight);
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof wc;
    wc.style = CS_OWNDC;
    wc.lpfnWndProc = window_proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"crt_probe";
    RegisterClassExW(&wc);
    hwnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_APPWINDOW, L"crt_probe", L"crt_probe", WS_POPUP | WS_VISIBLE, x, y, w,
                           h, nullptr, nullptr, wc.hInstance, nullptr);
    if (!hwnd) return false;
    SetForegroundWindow(hwnd);
    POINT centre{x + w / 2, y + h / 2};
    monitor = MonitorFromPoint(centre, MONITOR_DEFAULTTONEAREST);
    pump();
    return true;
  }
  void pump() {
    MSG msg;
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
      TranslateMessage(&msg);
      DispatchMessageW(&msg);
    }
  }
  ~CrtWindow() {
    if (hwnd) DestroyWindow(hwnd);
  }
};

// The test pattern, in swapchain pixels: x in 640-wide units scaled to the mode's width, y in lines.
int build_pattern(long frame, int width, int height, crt::vk::Rect* r) {
  const double sx = width / 640.0;
  int n = 0;
  auto add = [&](double x, int y, double w, int h, float c) {
    r[n].x = static_cast<int>(x * sx);
    r[n].y = y;
    r[n].w = std::max(1, static_cast<int>(w * sx));
    r[n].h = h;
    r[n].r = r[n].g = r[n].b = c;
    ++n;
  };
  add(static_cast<double>((frame * 4) % 640), 0, 8, height, 1.0f);              // moving bar
  for (int line = 0; line < 32 && line < height; line += 2) add(0, line, 640, 1, 1.0f);  // 1-line stripes
  add(16, height / 12, 32, height / 15, (frame & 1) ? 1.0f : 0.0f);              // blinks every frame
  return n;
}

}  // namespace

int main(int argc, char** argv) {
  crt::CrtDisplayConfig cfg;
  cfg.mode.log_path = "crt_probe_switchres_log.txt";
  crt::vk::PresenterConfig vk_cfg;
  double seconds = 20, sim_ms = 0.5, work_ms = 2.0;
  bool online = false, render = true;
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    auto next = [&]() -> const char* { return i + 1 < argc ? argv[++i] : ""; };
    if (a == "--list") {
      for (const auto& d : crt::win32::list_displays())
        std::printf("%-14s %-44s%s%s\n", d.device_name.c_str(), d.adapter.c_str(), d.primary ? " [primary]" : "",
                    d.attached ? "" : " [not attached]");
      return 0;
    } else if (a == "--display") cfg.mode.display = next();
    else if (a == "--monitor") cfg.mode.monitor = next();
    else if (a == "--refresh") cfg.mode.refresh_hz = std::atof(next());
    else if (a == "--progressive") { cfg.mode.interlaced = false; cfg.mode.height = 240; }
    else if (a == "--super-width") cfg.mode.super_width = std::atoi(next());
    else if (a == "--hsize") cfg.mode.h_size = std::atof(next());
    else if (a == "--hshift") cfg.mode.h_shift = std::atoi(next());
    else if (a == "--vshift") cfg.mode.v_shift = std::atoi(next());
    else if (a == "--top-overscan-lines") cfg.delay.top_overscan_lines = std::atoi(next());
    else if (a == "--bottom-overscan-lines") cfg.delay.bottom_overscan_lines = std::atoi(next());
    else if (a == "--flip-window-delay-lines") cfg.delay.flip_window_delay_lines = std::atoi(next());
    else if (a == "--seconds") seconds = std::atof(next());
    else if (a == "--sim-ms") sim_ms = std::atof(next());
    else if (a == "--work-ms") work_ms = std::atof(next());
    else if (a == "--online") online = true;
    else if (a == "--budget-quantile") cfg.budget.quantile = std::atof(next());
    else if (a == "--no-fse") vk_cfg.exclusive_fullscreen = false;
    else if (a == "--backend") render = std::string(next()) != "none";
    else {
      std::fprintf(stderr, "unknown option %s (see the top of crt_probe.cpp)\n", a.c_str());
      return 2;
    }
  }
  if (online) cfg.budget.reserve_sim_frames = 8;  // 1 + Slippi's rollback limit of 7

  g_log = std::fopen("crt_probe_log.txt", "a");
  out("---- crt_probe:");
  for (int i = 1; i < argc; ++i) out(" %s", argv[i]);
  out("\n");

  SetConsoleCtrlHandler(on_ctrl, TRUE);
  SetUnhandledExceptionFilter(on_crash);

  crt::CrtDisplay display;
  std::string error;
  if (!display.open(cfg, &error)) {
    out("FAILED: %s\n", error.c_str());
    return 1;
  }
  out("%s\n", display.describe().c_str());
  const std::string primary_warning = display.primary_warning();
  out("%s\n", primary_warning.empty() ? "the CRT is the main display" : primary_warning.c_str());

  CrtWindow window;
  crt::vk::Presenter presenter;
  if (render) {
    if (!window.create(display.mode().device_name)) {
      out("FAILED: could not open a window on %s\n", display.mode().device_name.c_str());
      return 1;
    }
    phase("vulkan init");
    if (!presenter.init(window.hwnd, window.monitor, display.adapter_luid(), vk_cfg, &error)) {
      out("FAILED: %s\n", error.c_str());
      return 1;
    }
    out("%s\n", presenter.info().describe().c_str());
  } else {
    out("no rendering (--backend none): a %.1f ms busy-wait stands in for it\n", work_ms);
  }

  g_watch.store(true);
  std::thread watch(watchdog);
  g_trace.store(render);
  long failures_in_a_row = 0;
  void* prio = crt::win32::begin_pacing_priority();
  crt::FrameDelay& fd = display.frame_delay();
  crt::Clock& clock = display.clock();
  crt::ScanlineSource& beam = *display.scanline();
  const crt::ScanTiming& t = fd.timing();
  const crt::CounterMap map = display.calibration().map;
  const int width = presenter.info().width, height = presenter.info().height;

  std::mt19937 rng(1);
  std::uniform_real_distribution<double> u(0, 1);
  std::uniform_int_distribution<int> depth(1, 7);
  std::vector<double> grid_err, margin_ms, rec_ms, gpu_ms, pres_ms, acq_ms, planned_ms, wait_ms, budget_ms;
  long present_failures = 0, frame = 0;
  crt::vk::Rect rects[40];
  const float bg[3] = {0.12f, 0.12f, 0.12f};

  const double t_end = clock.now() + seconds;
  while (!g_stop && clock.now() < t_end) {
    phase("waiting for the start line (begin_frame)");
    const crt::Slot slot = fd.begin_frame();
    phase("simulating");
    // How well does the grid's idea of the beam match the driver right now?
    const crt::ScanState s = beam.read();
    if (s.ok && !s.in_vblank && slot.start_line >= 0) {
      int d = t.wrap(map.field_line(s.counter)) - slot.start_line;
      if (d > t.period_lines / 2) d -= t.period_lines;
      if (d < -t.period_lines / 2) d += t.period_lines;
      grid_err.push_back(std::fabs(static_cast<double>(d)));
    }

    // Stand-in for the game: read input + simulate (with rollbacks online).
    crt::WorkSample ws;
    ws.frames_simulated = (online && u(rng) < 0.10) ? 1 + depth(rng) : 1;
    const double t0 = clock.now();
    busy_wait(clock, sim_ms / 1000.0 * ws.frames_simulated);
    const double t1 = clock.now();
    ws.sim_s = t1 - t0;

    if (render) {
      const int n = build_pattern(frame, width, height, rects);
      crt::vk::FrameTiming ft;
      phase("vulkan render (record, submit, wait for the GPU)");
      const bool rendered = presenter.render(bg, rects, n, clock, &ft);
      phase("waiting for the flip window");
      fd.wait_for_flip_window(slot);  // an early frame waits for the hidden lines; a late one does not
      phase("vulkan present + next image");
      const bool presented = rendered && presenter.present(clock, &ft);
      if (!presented) {
        ++present_failures;
        if (++failures_in_a_row == 1 || failures_in_a_row % 60 == 0)
          out("frame %ld: %s\n", frame, presenter.last_error().c_str());
        if (failures_in_a_row >= 300) {
          out("giving up: 300 frames in a row failed\n");
          break;
        }
      } else {
        failures_in_a_row = 0;
      }
      rec_ms.push_back(ft.record_s * 1000);
      gpu_ms.push_back(ft.gpu_wait_s * 1000);
      pres_ms.push_back(ft.present_s * 1000);
      acq_ms.push_back(ft.acquire_s * 1000);
      ws.other_s = ft.record_s + ft.gpu_wait_s;  // the work up to the finished frame (no wait, no present)
    } else {
      busy_wait(clock, work_ms / 1000.0);
      ws.other_s = clock.now() - t1;
      fd.wait_for_flip_window(slot);
    }
    const double flip = clock.now();
    phase("end_frame");
    const crt::FrameRecord r = fd.end_frame(slot, ws, flip);
    margin_ms.push_back(r.margin_s * 1000.0);
    planned_ms.push_back(r.planned_s * 1000.0);
    wait_ms.push_back(r.window_wait_s * 1000.0);
    budget_ms.push_back(fd.budget().budget_s() * 1000.0);
    ++frame;
    g_frame.store(frame);
    if (frame == 1 && g_trace.exchange(false)) out("  first frame: done\n");
    phase("window messages");
    if (render) window.pump();  // outside the timed part
  }
  crt::win32::end_pacing_priority(prio);
  g_watch.store(false);
  watch.join();

  const auto& st = fd.stats();
  const auto m = fd.marker();
  if (render && presenter.info().timeouts)
    out("vulkan waits that hit their 200 ms limit: %ld (last problem: %s)\n", presenter.info().timeouts,
        presenter.last_error().c_str());
  out("frames %ld | late flips %ld (work late %ld, present call late %ld), visible tears %ld (last on line %d) | "
      "late starts %ld | resyncs %ld | beam errors %ld | present failures %ld\n",
      st.frames, st.misses, st.work_late, st.present_late, st.visible_tears, st.last_tear_line, st.late_starts,
      st.resyncs, st.beam_errors, present_failures);
  out("budget %.2f ms at the end: work starts on field line %d; flips allowed from line %d to line %d of the next field "
      "(%d visible lines)\n",
      m.budget_ms, m.start_line, m.window_start_line, m.deadline_line, m.active_lines);
  out("input to flip (median / 99%% / max ms): %.2f / %.2f / %.2f | waiting for the hidden lines: %.2f / %.2f | "
      "budget over the run: %.2f / %.2f\n",
      pct(planned_ms, 0.5), pct(planned_ms, 0.99), pct(planned_ms, 1.0), pct(wait_ms, 0.5), pct(wait_ms, 0.99),
      pct(budget_ms, 0.5), pct(budget_ms, 0.99));
  out("margin before the deadline: min %.3f ms, 1%% %.3f ms, median %.3f ms\n", pct(margin_ms, 0.0),
      pct(margin_ms, 0.01), pct(margin_ms, 0.5));
  if (render)
    out("vulkan per frame (median / 99%% / max ms): record+submit %.3f / %.3f / %.3f, GPU %.3f / %.3f / %.3f, "
        "present call %.3f / %.3f / %.3f, next-image acquire %.3f / %.3f / %.3f\n",
        pct(rec_ms, 0.5), pct(rec_ms, 0.99), pct(rec_ms, 1.0), pct(gpu_ms, 0.5), pct(gpu_ms, 0.99),
        pct(gpu_ms, 1.0), pct(pres_ms, 0.5), pct(pres_ms, 0.99), pct(pres_ms, 1.0), pct(acq_ms, 0.5),
        pct(acq_ms, 0.99), pct(acq_ms, 1.0));
  out("grid vs driver at frame start (lines): median %.1f, 99%% %.1f, max %.1f (%zu samples)\n", pct(grid_err, 0.5),
      pct(grid_err, 0.99), pct(grid_err, 1.0), grid_err.size());

  presenter.shutdown();
  display.close();
  out("desktop mode restored\n");
  if (g_log) std::fclose(g_log);
  return 0;
}
