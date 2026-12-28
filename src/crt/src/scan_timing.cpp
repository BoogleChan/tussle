// SPDX-License-Identifier: GPL-3.0-or-later
#include "crt/scan_timing.h"

#include <cmath>

namespace crt {

int ScanTiming::lines_for(double seconds) const {
  if (!(seconds > 0) || !valid()) return 0;
  return static_cast<int>(std::ceil(seconds / line_s() - 1e-9));
}

int ScanTiming::wrap(int line) const {
  if (period_lines <= 0) return 0;
  int r = line % period_lines;
  return r < 0 ? r + period_lines : r;
}

int ScanTiming::lines_until(int from, int to) const { return wrap(to - from); }

bool ScanTiming::in_span(int line, int begin, int end) const {
  const int len = wrap(end - begin);
  return wrap(line - begin) < len;
}

ScanTiming timing_from_mode(const ModeLine& m) {
  ScanTiming t;
  if (m.vtotal <= 0 || m.height <= 0 || !(m.hfreq_hz > 0)) return t;
  if (m.interlaced) {
    t.period_lines = (m.vtotal + 1) / 2;                       // 263 for 525
    t.active_lines = m.height / 2;                             // 240 for 480
    t.period_s = (m.vtotal / 2.0) / m.hfreq_hz;                // 262.5 lines per field on average
  } else {
    t.period_lines = m.vtotal;
    t.active_lines = m.height;
    t.period_s = m.vtotal / m.hfreq_hz;
  }
  return t;
}

CounterMap counter_map_from_max(const ScanTiming& field, int max_visible_counter_seen) {
  CounterMap map;
  // A per-field counter never exceeds the field's visible lines while the picture is
  // drawn. Anything well past the field length means the counter runs over the frame.
  // Field 2 then starts half a frame in: the field length. (Not derived from the maximum:
  // a driver that flags vblank once per frame also counts field 2's blanking as visible.)
  if (field.valid() && max_visible_counter_seen >= field.period_lines + field.active_lines / 2)
    map.field_split = field.period_lines;
  return map;
}

}  // namespace crt
