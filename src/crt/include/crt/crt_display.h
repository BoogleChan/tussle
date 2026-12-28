// The one object the game's frame loop talks to in CRT mode:
// switch the mode (Switchres) -> find the GPU behind that output -> watch the beam ->
// calibrate -> frame delay.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#ifdef _WIN32

#include <memory>
#include <string>

#include "crt/crt_mode.h"
#include "crt/frame_delay.h"
#include "crt/win32.h"

namespace crt {

struct CrtDisplayConfig {
  ModeRequest mode;
  FrameDelayConfig delay;
  BudgetConfig budget;
  double settle_s = 1.5;     // after the mode switch, before measuring: the first second is irregular
  double calibrate_s = 1.0;
};

class CrtDisplay {
 public:
  bool open(const CrtDisplayConfig& cfg, std::string* error);  // switches the mode
  // A flat panel as it is (no mode switch): frame delay on the display `device_name` (\\.\DISPLAYn)
  // at its own mode, its beam read and calibrated the same way. cfg.mode is not used.
  bool open_desktop(const std::string& device_name, const CrtDisplayConfig& cfg, std::string* error);
  void close();                                                  // restores the desktop mode
  ~CrtDisplay() { close(); }

  bool active() const { return delay_ != nullptr; }
  FrameDelay& frame_delay() { return *delay_; }
  Clock& clock() { return clock_; }
  const ModeResult& mode() const { return mode_result_; }
  const Calibration& calibration() const { return calibration_; }
  // Create the D3D11 device / pick the Vulkan physical device with this LUID. If no
  // adapter matches, refuse CRT mode: rendering elsewhere means a cross-GPU copy.
  win32::AdapterLuid adapter_luid() const { return scan_ ? scan_->adapter_luid() : win32::AdapterLuid{}; }
  std::string describe() const;  // for the log
  // "" when the CRT is Windows' main display; otherwise a warning to show the player. With the CRT
  // on a secondary display, the R7 240's Vulkan driver ends the process at the first frame (seen on
  // CRT Emudriver, Vulkan 1.1.70), so CRT mode asks for the CRT to be the main display.
  std::string primary_warning() const;
  // The raw beam source, for diagnostics (crt_probe compares it with the frame-delay grid).
  ScanlineSource* scanline() { return scan_.get(); }

 private:
  CrtMode mode_;
  ModeResult mode_result_;
  win32::Win32Clock clock_;
  std::unique_ptr<win32::D3dkmtScanline> scan_;
  Calibration calibration_;
  std::unique_ptr<FrameDelay> delay_;
};

}  // namespace crt

#endif  // _WIN32
