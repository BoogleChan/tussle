// Windows side of the CRT display module: which display, where its beam is, a precise clock.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#ifdef _WIN32

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "crt/beam.h"

namespace crt::win32 {

struct DisplayInfo {
  std::string device_name;  // \\.\DISPLAY2
  std::string adapter;      // the driver's description of the GPU
  bool primary = false;
  bool attached = false;
};
std::vector<DisplayInfo> list_displays();

// "auto": the display on an AMD/ATI card (the only cards CRT Emudriver supports), else the primary
// display. A single digit is a monitor index, \\.\DISPLAYn a device name (Switchres' rules); anything
// else is matched against the GPU's name ("Radeon"), preferring a display that is not the primary
// one. Returns "" when nothing matches.
std::string resolve_display(const std::string& want);

// The GPU that drives a display. The renderer must create its device on this adapter:
//   D3D11:  IDXGIFactory1::EnumAdapters1, DXGI_ADAPTER_DESC1::AdapterLuid
//   Vulkan: VkPhysicalDeviceIDProperties::deviceLUID (deviceLUIDValid)
struct AdapterLuid {
  uint32_t low = 0;
  int32_t high = 0;
};
bool same_luid(const AdapterLuid& a, uint32_t dxgi_low, int32_t dxgi_high);
bool same_luid(const AdapterLuid& a, const uint8_t vk_device_luid[8]);

// The beam position from the display driver (D3DKMTGetScanLine, loaded from gdi32.dll
// at run time, so no WDK headers are needed). Works for any graphics API.
class D3dkmtScanline final : public ScanlineSource {
 public:
  static std::unique_ptr<D3dkmtScanline> open(const std::string& device_name, std::string* error);
  ~D3dkmtScanline() override;
  ScanState read() override;
  AdapterLuid adapter_luid() const { return luid_; }

 private:
  D3dkmtScanline() = default;
  uint32_t adapter_ = 0;
  uint32_t source_id_ = 0;
  AdapterLuid luid_;
};

// QueryPerformanceCounter, and a high-resolution waitable timer for sleeps
// (Windows 10 1803+; older systems fall back to a 1 ms timer resolution).
class Win32Clock final : public Clock {
 public:
  Win32Clock();
  ~Win32Clock() override;
  double now() override;
  void sleep_for(double seconds) override;

 private:
  double inv_freq_ = 0;
  void* timer_ = nullptr;
  bool raised_period_ = false;
};

// Raise this thread's priority while frame pacing (MMCSS "Games" when available).
// Returns an opaque token for end_pacing_priority.
void* begin_pacing_priority();
void end_pacing_priority(void* token);

}  // namespace crt::win32

#endif  // _WIN32
