// Switch the CRT to the game's exact video mode with Switchres, and put the desktop
// mode back afterwards. No modelines for the user to add: Switchres computes one for
// the monitor preset and installs it through the CRT Emudriver / AMD driver.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <string>
#include <utility>
#include <vector>

#include "crt/scan_timing.h"

namespace crt {

struct ModeRequest {
  int width = 640;                    // Melee's framebuffer
  int height = 480;
  double refresh_hz = 59.94;          // NTSC; Slippi's netcode assumes 16,683 us frames
  bool interlaced = true;             // 480i on a 15 kHz set
  // Ask for this width first ("super resolution"): the driver sets the pixel clock in coarse
  // steps, so a 4x wider mode lands the refresh rate 4x more precisely. The renderer stretches
  // 640 to it. Falls back to `width` if the driver has no such mode. 0 = only `width`.
  int super_width = 2560;
  std::string monitor = "generic_15"; // Switchres monitor preset (generic_15, ntsc, arcade_15, ...)
  // "auto" (the display on an AMD/ATI card, else the primary), a monitor index digit, \\.\DISPLAYn,
  // or part of the GPU's name ("Radeon"): a matching display that is not the primary one is preferred.
  std::string display = "auto";
  // Picture geometry (Switchres): h_size 0.5-2.0; h_shift in pixel clocks of the generated mode
  // (with 2560 super resolution, 4 = one 640 pixel; + moves right); v_shift in lines (+ moves down).
  double h_size = 1.0;
  int h_shift = 0;
  int v_shift = 0;
  int log_level = 1;                  // Switchres log level, 0 = quiet
  std::string log_path;               // Switchres' log goes here when set (appended)
  std::vector<std::pair<std::string, std::string>> options;  // extra Switchres options, applied last
};

struct ModeResult {
  ModeLine line;              // what frame delay needs (line.width is the super resolution width)
  double vfreq_hz = 0;        // the refresh Switchres achieved (the dot clock is not infinitely fine)
  std::string device_name;    // \\.\DISPLAYn that was switched
  std::string summary;        // one line for the log
};

class CrtMode {
 public:
  CrtMode() = default;
  ~CrtMode();
  CrtMode(const CrtMode&) = delete;
  CrtMode& operator=(const CrtMode&) = delete;

  bool open(const ModeRequest& request, ModeResult* result, std::string* error);
  void close();  // restores the desktop mode
  bool active() const { return active_; }
  const std::string& device_name() const { return device_; }

 private:
  bool active_ = false;
  std::string device_;
};

// Puts the switched display back to its desktop mode. Safe to call from a crash
// handler: no allocation, a single system call. No-op if no mode is active.
void emergency_restore_display();

}  // namespace crt
