// SPDX-License-Identifier: GPL-3.0-or-later
// The MiSTer's modeline from Switchres' generator on its "dummy" display: the same monitor presets,
// geometry and refresh as a local CRT, with no display driver involved (GroovyMAME's MiSTer output
// works the same way). The MiSTer's PLL is fractional, so no super resolution is needed: 640 wide.
#ifdef _WIN32
#include <cstdio>

#include "crt/groovy_mister.h"
#include "switchres_defines.h"
#include "switchres_wrapper.h"

namespace crt {
namespace mister {

bool switchres_modeline(const ModeRequest& req, Modeline* out, std::string* error) {
  sr_init();
  sr_set_log_level(0);
  sr_set_option(SR_OPT_MONITOR, req.monitor.c_str());
  sr_set_option(SR_OPT_MODELINE_GENERATION, "1");
  sr_set_option(SR_OPT_INTERLACE, req.interlaced ? "1" : "0");
  char num[32];
  std::snprintf(num, sizeof num, "%.4f", req.h_size);
  sr_set_option(SR_OPT_H_SIZE, num);
  std::snprintf(num, sizeof num, "%d", req.h_shift);
  sr_set_option(SR_OPT_H_SHIFT, num);
  std::snprintf(num, sizeof num, "%d", req.v_shift);
  sr_set_option(SR_OPT_V_SHIFT, num);
  for (const auto& kv : req.options) sr_set_option(kv.first.c_str(), kv.second.c_str());
  if (sr_init_disp("dummy", nullptr) < 0) {
    sr_deinit();
    if (error) *error = "Switchres could not start its modeline generator";
    return false;
  }
  sr_mode m{};
  const int ok = sr_add_mode(req.width, req.height, req.refresh_hz, req.interlaced ? SR_MODE_INTERLACED : 0, &m);
  sr_deinit();
  if (!ok || m.width <= 0 || m.htotal <= 0 || m.vtotal <= 0 || m.pclock == 0) {
    char buf[128];
    std::snprintf(buf, sizeof buf, "Switchres made no modeline for %dx%d%s @ %.3f Hz (monitor %s)", req.width, req.height,
                  req.interlaced ? "i" : "p", req.refresh_hz, req.monitor.c_str());
    if (error) *error = buf;
    return false;
  }
  Modeline r;
  r.pclock_mhz = (double)m.pclock / 1e6;
  r.h_active = (uint16_t)m.width;
  r.h_begin = (uint16_t)m.hbegin;
  r.h_end = (uint16_t)m.hend;
  r.h_total = (uint16_t)m.htotal;
  r.v_active = (uint16_t)m.height;
  r.v_begin = (uint16_t)m.vbegin;
  r.v_end = (uint16_t)m.vend;
  r.v_total = (uint16_t)m.vtotal;
  // Interlaced: 2, the core scans both fields out of the whole frame it is sent (Groovy's
  // "progressive framebuffer"), so every picture is the game's full 480 lines and no field order
  // has to be matched on this side.
  r.interlace = m.interlace ? 2 : 0;
  if (req.interlaced && !m.interlace && error) *error = "interlace requested but Switchres made a progressive mode";
  *out = r;
  return true;
}

}  // namespace mister
}  // namespace crt
#endif  // _WIN32
