// Vulkan output for CRT mode, written for the old Vulkan drivers CRT Emudriver ships:
//  - Vulkan 1.0 is enough; 1.1 (or the KHR extensions) is used only to find the GPU by LUID;
//  - the GPU that drives the CRT renders (same LUID as the scanline source), no cross-GPU copy;
//  - Immediate present, so the flip happens when frame delay says (Mailbox/FIFO only as reported
//    fallbacks);
//  - application-controlled exclusive fullscreen when VK_EXT_full_screen_exclusive exists;
//  - the GPU finishes the frame before vkQueuePresentKHR (fence), so the present is the flip,
//    and the caller can hold it until the beam is in the hidden window (FrameDelay);
//  - the next swapchain image is acquired right after each present, outside the timed path.
// The vulkan-1.dll loader is opened at run time: no Vulkan SDK needed to run or build.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#ifdef _WIN32

#include <cstdint>
#include <string>

#include "crt/beam.h"
#include "crt/win32.h"

namespace crt::vk {

struct PresenterConfig {
  bool exclusive_fullscreen = true;  // when the driver offers VK_EXT_full_screen_exclusive
  bool allow_fallback_modes = true;  // Mailbox / FIFO if Immediate is missing (reported)
};

struct PresenterInfo {
  std::string device_name;
  uint32_t instance_api = 0, device_api = 0, driver_version = 0, vendor_id = 0;
  bool luid_matched = false;     // false: picked by vendor / presentation support instead
  std::string present_mode;      // "immediate" expected
  bool fse_supported = false, fse_acquired = false;
  uint32_t images = 0;
  long timeouts = 0;             // image acquires / GPU waits that hit their 200 ms limit
  int width = 0, height = 0;
  std::string notes;
  std::string describe() const;
};

struct FrameTiming {
  double record_s = 0;    // record + submit
  double gpu_wait_s = 0;  // waiting for the GPU to finish the frame
  double present_s = 0;   // the vkQueuePresentKHR call
  double acquire_s = 0;   // getting the next image, right after the present (outside the frame's work)
  bool ok = false;
};

struct Rect {  // in pixels of the swapchain
  int x = 0, y = 0, w = 0, h = 0;
  float r = 1, g = 1, b = 1;
};

class Presenter {
 public:
  Presenter() = default;
  ~Presenter();
  Presenter(const Presenter&) = delete;
  Presenter& operator=(const Presenter&) = delete;

  // `hwnd`: a window covering the CRT (HWND); `hmonitor`: its monitor (HMONITOR), for exclusive
  // fullscreen. `luid`: the CRT's adapter (CrtDisplay::adapter_luid()).
  bool init(void* hwnd, void* hmonitor, const win32::AdapterLuid& luid, const PresenterConfig& cfg,
            std::string* error);
  void shutdown();

  // Clears to `bg`, fills `rects` and waits for the GPU to finish (record_s, gpu_wait_s).
  bool render(const float bg[3], const Rect* rects, int count, Clock& clock, FrameTiming* timing);
  // Presents the rendered frame (present_s): with Immediate present, the flip. Call
  // FrameDelay::wait_for_flip_window between render() and present().
  bool present(Clock& clock, FrameTiming* timing);

  const PresenterInfo& info() const;
  const std::string& last_error() const;  // why the last render() / present() failed

 private:
  struct Impl;
  Impl* m_ = nullptr;
};

}  // namespace crt::vk

#endif  // _WIN32
