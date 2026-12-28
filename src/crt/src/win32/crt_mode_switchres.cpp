// SPDX-License-Identifier: GPL-3.0-or-later
// Switchres usage follows the CRT mode that already runs on CRT Emudriver hardware in
// groovy-dolphin's local-crt-patch: super resolution first, modeline generation on, geometry
// options, Switchres' log routed to a file.
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <cstdarg>
#include <cstdio>
#include <cstring>

#include "crt/crt_mode.h"
#include "crt/win32.h"
#include "switchres_defines.h"
#include "switchres_wrapper.h"

namespace crt {
namespace {

// For emergency_restore_display: a fixed buffer, set while a mode is active.
char g_switched_device[64] = {};

// Switchres' log, when ModeRequest::log_path is set.
FILE* g_log = nullptr;
void sr_log(const char* prefix, const char* fmt, va_list ap) {
  if (!g_log) return;
  std::fputs(prefix, g_log);
  std::vfprintf(g_log, fmt, ap);
  std::fflush(g_log);
}
void sr_log_info(const char* fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  sr_log("[switchres] ", fmt, ap);
  va_end(ap);
}
void sr_log_error(const char* fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  sr_log("[switchres] ERROR: ", fmt, ap);
  va_end(ap);
}

}  // namespace

CrtMode::~CrtMode() { close(); }

bool CrtMode::open(const ModeRequest& req, ModeResult* result, std::string* error) {
  auto fail = [&](const std::string& why) {
    if (error) *error = why;
    return false;
  };
  close();

  device_ = win32::resolve_display(req.display);
  if (device_.empty()) return fail("no display matches \"" + req.display + "\" (crt_probe --list shows them)");

  if (!req.log_path.empty() && !g_log) g_log = std::fopen(req.log_path.c_str(), "a");

  sr_init();  // also reads switchres.ini from the working directory, if there is one
  sr_set_log_callback_info(reinterpret_cast<void*>(&sr_log_info));
  sr_set_log_callback_debug(reinterpret_cast<void*>(&sr_log_info));
  sr_set_log_callback_error(reinterpret_cast<void*>(&sr_log_error));
  sr_set_log_level(req.log_level);
  sr_set_option(SR_OPT_MONITOR, req.monitor.c_str());
  sr_set_option(SR_OPT_MODELINE_GENERATION, "1");
  sr_set_option(SR_OPT_INTERLACE, req.interlaced ? "1" : "0");
  sr_set_option(SR_OPT_KEEP_CHANGES, "0");  // the desktop mode comes back on close
  char num[32];
  std::snprintf(num, sizeof num, "%.4f", req.h_size);
  sr_set_option(SR_OPT_H_SIZE, num);
  std::snprintf(num, sizeof num, "%d", req.h_shift);
  sr_set_option(SR_OPT_H_SHIFT, num);
  std::snprintf(num, sizeof num, "%d", req.v_shift);
  sr_set_option(SR_OPT_V_SHIFT, num);
  for (const auto& kv : req.options) sr_set_option(kv.first.c_str(), kv.second.c_str());

  if (sr_init_disp(device_.c_str(), nullptr) < 0) {
    sr_deinit();
    return fail("Switchres could not open " + device_ + " (is CRT Emudriver installed for this GPU?)");
  }

  sr_mode m{};
  const int flags = req.interlaced ? SR_MODE_INTERLACED : 0;
  bool ok = false;
  bool super = false;
  if (req.super_width > req.width && req.width > 0 && req.super_width % req.width == 0) {
    ok = sr_switch_to_mode(req.super_width, req.height, req.refresh_hz, flags, &m) != 0 && m.height == req.height;
    super = ok;
  }
  if (!ok) ok = sr_switch_to_mode(req.width, req.height, req.refresh_hz, flags, &m) != 0;
  if (!ok) {
    sr_deinit();
    char buf[160];
    std::snprintf(buf, sizeof buf, "Switchres could not set %dx%d%s @ %.3f Hz on %s", req.width, req.height,
                  req.interlaced ? "i" : "p", req.refresh_hz, device_.c_str());
    return fail(buf);
  }

  ModeResult r;
  r.device_name = device_;
  r.line.width = m.width;
  r.line.height = m.height;
  r.line.vtotal = m.vtotal;
  r.line.hfreq_hz = m.hfreq;  // Hz
  r.line.interlaced = m.interlace != 0;
  r.vfreq_hz = m.vfreq;       // field rate for interlaced modes
  char buf[256];
  std::snprintf(buf, sizeof buf,
                "%s: %dx%d%s @ %.6f Hz (%s), %.4f kHz, %.6f MHz, h %d %d %d, v %d %d %d (Switchres, %s)",
                device_.c_str(), m.width, m.height, m.interlace ? "i" : "p", m.vfreq,
                super ? "super resolution" : "no super resolution", m.hfreq / 1000.0,
                static_cast<double>(m.pclock) / 1e6, m.hbegin, m.hend, m.htotal, m.vbegin, m.vend, m.vtotal,
                req.monitor.c_str());
  r.summary = buf;
  if (req.interlaced && !m.interlace) r.summary += " [interlace requested but not granted]";
  if (result) *result = r;

  std::snprintf(g_switched_device, sizeof g_switched_device, "%s", device_.c_str());
  active_ = true;
  return true;
}

void CrtMode::close() {
  if (!active_) return;
  sr_deinit();  // restores the original modelines and the desktop mode (keep_changes = 0)
  g_switched_device[0] = 0;
  active_ = false;
}

void emergency_restore_display() {
  if (g_switched_device[0]) ChangeDisplaySettingsExA(g_switched_device, nullptr, nullptr, 0, nullptr);
}

}  // namespace crt

#endif  // _WIN32
