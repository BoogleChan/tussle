// SPDX-License-Identifier: GPL-3.0-or-later
#ifdef _WIN32
#include "crt/crt_display.h"

#include <cstdio>
#include <vector>
#include <windows.h>

namespace crt {

bool CrtDisplay::open(const CrtDisplayConfig& cfg, std::string* error) {
  close();
  if (!mode_.open(cfg.mode, &mode_result_, error)) return false;

  scan_ = win32::D3dkmtScanline::open(mode_result_.device_name, error);
  if (!scan_) {
    mode_.close();
    return false;
  }

  const ScanTiming nominal = timing_from_mode(mode_result_.line);
  calibration_ = calibrate(*scan_, clock_, nominal, cfg.calibrate_s, cfg.settle_s);
  if (!calibration_.ok) {
    if (error) *error = std::string("beam calibration failed: ") + calibration_.note;
    scan_.reset();
    mode_.close();
    return false;
  }
  delay_ = std::make_unique<FrameDelay>(*scan_, clock_, calibration_.timing, calibration_.map, cfg.delay, cfg.budget);
  return true;
}

// The display's current timing from DisplayConfig: the active and total lines and the line rate,
// as the driver drives the panel (the nominal timing frame delay calibrates from).
static bool desktop_modeline(const std::string& device_name, ModeLine* line, double* vfreq, std::string* error) {
  std::wstring want(device_name.begin(), device_name.end());
  for (int attempt = 0; attempt < 3; ++attempt) {
    UINT32 paths_count = 0, modes_count = 0;
    if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &paths_count, &modes_count) != ERROR_SUCCESS) break;
    std::vector<DISPLAYCONFIG_PATH_INFO> paths(paths_count);
    std::vector<DISPLAYCONFIG_MODE_INFO> modes(modes_count);
    const LONG status = QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &paths_count, paths.data(), &modes_count, modes.data(), nullptr);
    if (status == ERROR_INSUFFICIENT_BUFFER) continue;
    if (status != ERROR_SUCCESS) break;
    for (UINT32 i = 0; i < paths_count; ++i) {
      const DISPLAYCONFIG_PATH_INFO& path = paths[i];
      DISPLAYCONFIG_SOURCE_DEVICE_NAME source{};
      source.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
      source.header.size = sizeof source;
      source.header.adapterId = path.sourceInfo.adapterId;
      source.header.id = path.sourceInfo.id;
      if (DisplayConfigGetDeviceInfo(&source.header) != ERROR_SUCCESS || want != source.viewGdiDeviceName) continue;
      const UINT32 index = path.targetInfo.modeInfoIdx;
      if (index == DISPLAYCONFIG_PATH_MODE_IDX_INVALID || index >= modes_count ||
          modes[index].infoType != DISPLAYCONFIG_MODE_INFO_TYPE_TARGET) break;
      const DISPLAYCONFIG_VIDEO_SIGNAL_INFO& s = modes[index].targetMode.targetVideoSignalInfo;
      if (!s.hSyncFreq.Denominator || !s.vSyncFreq.Denominator || !s.totalSize.cy || !s.activeSize.cy) break;
      line->width = (int)s.activeSize.cx;
      line->height = (int)s.activeSize.cy;
      line->vtotal = (int)s.totalSize.cy;
      line->hfreq_hz = (double)s.hSyncFreq.Numerator / s.hSyncFreq.Denominator;
      line->interlaced = s.scanLineOrdering == DISPLAYCONFIG_SCANLINE_ORDERING_INTERLACED ||
                         s.scanLineOrdering == DISPLAYCONFIG_SCANLINE_ORDERING_INTERLACED_UPPERFIELDFIRST ||
                         s.scanLineOrdering == DISPLAYCONFIG_SCANLINE_ORDERING_INTERLACED_LOWERFIELDFIRST;
      *vfreq = (double)s.vSyncFreq.Numerator / s.vSyncFreq.Denominator;
      return true;
    }
    break;
  }
  if (error) *error = "the display's timing could not be read (" + device_name + ")";
  return false;
}

bool CrtDisplay::open_desktop(const std::string& device_name, const CrtDisplayConfig& cfg, std::string* error) {
  close();
  double vfreq = 0;
  if (!desktop_modeline(device_name, &mode_result_.line, &vfreq, error)) return false;
  mode_result_.vfreq_hz = vfreq;
  mode_result_.device_name = device_name;
  char summary[160];
  std::snprintf(summary, sizeof summary, "%s as it is: %dx%d%s at %.3f Hz, %d lines a refresh", device_name.c_str(),
                mode_result_.line.width, mode_result_.line.height, mode_result_.line.interlaced ? "i" : "p", vfreq,
                mode_result_.line.vtotal);
  mode_result_.summary = summary;
  scan_ = win32::D3dkmtScanline::open(device_name, error);
  if (!scan_) return false;
  const ScanTiming nominal = timing_from_mode(mode_result_.line);
  calibration_ = calibrate(*scan_, clock_, nominal, cfg.calibrate_s, cfg.settle_s);
  if (!calibration_.ok) {
    if (error) *error = std::string("beam calibration failed: ") + calibration_.note;
    scan_.reset();
    return false;
  }
  delay_ = std::make_unique<FrameDelay>(*scan_, clock_, calibration_.timing, calibration_.map, cfg.delay, cfg.budget);
  return true;
}

void CrtDisplay::close() {
  delay_.reset();
  scan_.reset();
  mode_.close();
}

std::string CrtDisplay::describe() const {
  char buf[640];
  const ScanTiming& t = calibration_.timing;
  std::snprintf(buf, sizeof buf, "%s\nbeam: field of %d lines (%d visible) | %s", mode_result_.summary.c_str(),
                t.period_lines, t.active_lines, calibration_.note.c_str());
  return buf;
}

std::string CrtDisplay::primary_warning() const {
  const win32::DisplayInfo* main = nullptr;
  const auto displays = win32::list_displays();
  for (const auto& d : displays)
    if (d.primary) main = &d;
  if (!main || main->device_name == mode_result_.device_name) return "";
  std::string crt_gpu;
  for (const auto& d : displays)
    if (d.device_name == mode_result_.device_name) crt_gpu = d.adapter;
  return "WARNING: the CRT (" + mode_result_.device_name + ", " + crt_gpu + ") is not the main display; " +
         main->device_name + " (" + main->adapter +
         ") is. Output to the CRT can stop or crash this way. In Windows Settings > System > Display, select "
         "the CRT, tick \"Make this my main display\", and start again.";
}

}  // namespace crt

#endif  // _WIN32
