// SPDX-License-Identifier: GPL-3.0-or-later
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <avrt.h>
#include <mmsystem.h>

#include <cctype>
#include <cstring>

#include "crt/win32.h"

#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif

namespace crt::win32 {
namespace {

// Documented layouts from d3dkmthk.h, declared here so the build needs no WDK.
using KmtHandle = UINT;
using KmtSourceId = UINT;
struct KmtOpenAdapterFromHdc {
  HDC hDc;
  KmtHandle hAdapter;
  LUID AdapterLuid;
  KmtSourceId VidPnSourceId;
};
struct KmtGetScanLine {
  KmtHandle hAdapter;
  KmtSourceId VidPnSourceId;
  BOOLEAN InVerticalBlank;
  UINT ScanLine;
};
struct KmtCloseAdapter {
  KmtHandle hAdapter;
};
using PfnOpen = LONG(APIENTRY*)(KmtOpenAdapterFromHdc*);
using PfnGetScanLine = LONG(APIENTRY*)(KmtGetScanLine*);
using PfnClose = LONG(APIENTRY*)(KmtCloseAdapter*);

struct Kmt {
  PfnOpen open = nullptr;
  PfnGetScanLine get_scanline = nullptr;
  PfnClose close = nullptr;
  bool ok() const { return open && get_scanline && close; }
};

const Kmt& kmt() {
  static const Kmt k = [] {
    Kmt r;
    HMODULE gdi = GetModuleHandleW(L"gdi32.dll");
    if (!gdi) gdi = LoadLibraryW(L"gdi32.dll");
    if (gdi) {
      r.open = reinterpret_cast<PfnOpen>(GetProcAddress(gdi, "D3DKMTOpenAdapterFromHdc"));
      r.get_scanline = reinterpret_cast<PfnGetScanLine>(GetProcAddress(gdi, "D3DKMTGetScanLine"));
      r.close = reinterpret_cast<PfnClose>(GetProcAddress(gdi, "D3DKMTCloseAdapter"));
    }
    return r;
  }();
  return k;
}

struct MonitorByIndex {
  int index;
  HMONITOR found;
};

BOOL CALLBACK monitor_by_index(HMONITOR m, HDC, LPRECT, LPARAM data) {
  auto* s = reinterpret_cast<MonitorByIndex*>(data);
  if (s->index-- == 0) {
    s->found = m;
    return FALSE;
  }
  return TRUE;
}

}  // namespace

std::vector<DisplayInfo> list_displays() {
  std::vector<DisplayInfo> out;
  for (DWORD i = 0;; ++i) {
    DISPLAY_DEVICEA dd{};
    dd.cb = sizeof dd;
    if (!EnumDisplayDevicesA(nullptr, i, &dd, 0)) break;
    DisplayInfo d;
    d.device_name = dd.DeviceName;
    d.adapter = dd.DeviceString;
    d.primary = (dd.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE) != 0;
    d.attached = (dd.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) != 0;
    out.push_back(d);
  }
  return out;
}

std::string resolve_display(const std::string& want) {
  if (want.size() == 1 && want[0] >= '0' && want[0] <= '9') {
    MonitorByIndex s{want[0] - '0', nullptr};
    EnumDisplayMonitors(nullptr, nullptr, monitor_by_index, reinterpret_cast<LPARAM>(&s));
    if (!s.found) return {};
    MONITORINFOEXA mi{};
    mi.cbSize = sizeof mi;
    if (!GetMonitorInfoA(s.found, &mi)) return {};
    return mi.szDevice;
  }
  const auto displays = list_displays();
  auto lower = [](std::string x) {
    for (char& c : x) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return x;
  };
  // An attached display on an adapter whose name contains `part`; a non-primary one is preferred
  // (a CRT card is usually the second display).
  auto by_adapter = [&](const std::string& part) -> const DisplayInfo* {
    const DisplayInfo* best = nullptr;
    for (const auto& d : displays) {
      if (!d.attached || lower(d.adapter).find(part) == std::string::npos) continue;
      if (!best || (best->primary && !d.primary)) best = &d;
    }
    return best;
  };
  if (want.empty() || want == "auto") {
    // CRT Emudriver only exists for AMD/ATI cards: the CRT is the display on one of those, even
    // when a faster card drives the primary display. Without one, the primary display.
    for (const char* part : {"radeon", "amd", "ati "}) {
      if (const DisplayInfo* d = by_adapter(part)) return d->device_name;
    }
    for (const auto& d : displays)
      if (d.primary) return d.device_name;
    return {};
  }
  for (const auto& d : displays)
    if (d.device_name == want) return d.device_name;
  const DisplayInfo* d = by_adapter(lower(want));
  return d ? d->device_name : std::string();
}

bool same_luid(const AdapterLuid& a, uint32_t dxgi_low, int32_t dxgi_high) {
  return a.low == dxgi_low && a.high == dxgi_high;
}

bool same_luid(const AdapterLuid& a, const uint8_t vk_device_luid[8]) {
  LUID l{};
  std::memcpy(&l, vk_device_luid, sizeof l);  // VkPhysicalDeviceIDProperties stores the LUID's bytes
  return a.low == l.LowPart && a.high == l.HighPart;
}

std::unique_ptr<D3dkmtScanline> D3dkmtScanline::open(const std::string& device_name, std::string* error) {
  auto fail = [&](const char* why) -> std::unique_ptr<D3dkmtScanline> {
    if (error) *error = std::string(why) + " (" + device_name + ")";
    return nullptr;
  };
  if (!kmt().ok()) return fail("gdi32.dll has no D3DKMT scanline functions");
  HDC dc = CreateDCA(device_name.c_str(), device_name.c_str(), nullptr, nullptr);
  if (!dc) dc = CreateDCA(nullptr, device_name.c_str(), nullptr, nullptr);
  if (!dc) return fail("could not open a device context for the display");
  KmtOpenAdapterFromHdc o{};
  o.hDc = dc;
  const LONG status = kmt().open(&o);
  DeleteDC(dc);
  if (status < 0) return fail("D3DKMTOpenAdapterFromHdc failed");
  std::unique_ptr<D3dkmtScanline> s(new D3dkmtScanline());
  s->adapter_ = o.hAdapter;
  s->source_id_ = o.VidPnSourceId;
  s->luid_.low = o.AdapterLuid.LowPart;
  s->luid_.high = o.AdapterLuid.HighPart;
  return s;
}

D3dkmtScanline::~D3dkmtScanline() {
  if (adapter_ && kmt().ok()) {
    KmtCloseAdapter c{adapter_};
    kmt().close(&c);
  }
}

ScanState D3dkmtScanline::read() {
  ScanState s;
  KmtGetScanLine g{};
  g.hAdapter = adapter_;
  g.VidPnSourceId = source_id_;
  if (kmt().get_scanline(&g) < 0) return s;
  s.ok = true;
  s.in_vblank = g.InVerticalBlank != 0;
  s.counter = static_cast<int>(g.ScanLine);
  return s;
}

Win32Clock::Win32Clock() {
  LARGE_INTEGER f;
  QueryPerformanceFrequency(&f);
  inv_freq_ = 1.0 / static_cast<double>(f.QuadPart);
  timer_ = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
  if (!timer_) {
    timer_ = CreateWaitableTimerExW(nullptr, nullptr, 0, TIMER_ALL_ACCESS);
    raised_period_ = timeBeginPeriod(1) == TIMERR_NOERROR;
  }
}

Win32Clock::~Win32Clock() {
  if (timer_) CloseHandle(timer_);
  if (raised_period_) timeEndPeriod(1);
}

double Win32Clock::now() {
  LARGE_INTEGER c;
  QueryPerformanceCounter(&c);
  return static_cast<double>(c.QuadPart) * inv_freq_;
}

void Win32Clock::sleep_for(double seconds) {
  if (!(seconds > 0)) return;
  if (timer_) {
    LARGE_INTEGER due;
    due.QuadPart = -static_cast<LONGLONG>(seconds * 1e7);  // relative, 100 ns units
    if (due.QuadPart == 0) due.QuadPart = -1;
    if (SetWaitableTimer(timer_, &due, 0, nullptr, nullptr, FALSE)) {
      WaitForSingleObject(timer_, INFINITE);
      return;
    }
  }
  Sleep(static_cast<DWORD>(seconds * 1000.0));
}

void* begin_pacing_priority() {
  DWORD task = 0;
  HANDLE h = AvSetMmThreadCharacteristicsW(L"Games", &task);
  if (h) AvSetMmThreadPriority(h, AVRT_PRIORITY_HIGH);
  else SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
  return h;
}

void end_pacing_priority(void* token) {
  if (token) AvRevertMmThreadCharacteristics(static_cast<HANDLE>(token));
  else SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_NORMAL);
}

}  // namespace crt::win32

#endif  // _WIN32
