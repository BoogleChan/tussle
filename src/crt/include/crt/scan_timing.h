// Beam timing in the units the scanline counter uses.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace crt {

// One refresh period as the game sees it. On an interlaced mode a period is one
// field: the game presents once per field (59.94 Hz for 480i), so all frame-delay
// arithmetic happens in field lines.
struct ScanTiming {
  int period_lines = 0;  // the field's lines 0 .. period_lines-1, then the next field starts at 0
  int active_lines = 0;  // lines 0 .. active_lines-1 are visible; the rest is vertical blanking
  double period_s = 0;   // seconds per refresh period

  bool valid() const {
    return period_lines > 0 && active_lines > 0 && active_lines < period_lines && period_s > 0;
  }
  double line_s() const { return period_s / period_lines; }
  double hz() const { return 1.0 / period_s; }
  int blank_lines() const { return period_lines - active_lines; }

  int lines_for(double seconds) const;           // rounded up, never negative
  double seconds_for(int lines) const { return lines * line_s(); }
  int wrap(int line) const;                      // into [0, period_lines)
  int lines_until(int from, int to) const;       // forward distance from -> to, in [0, period_lines)
  bool in_span(int line, int begin, int end) const;  // line in [begin, end), walking forward with wrap
};

// The part of a Switchres mode that frame delay needs.
struct ModeLine {
  int width = 0;
  int height = 0;        // full-frame active height: 480 for 480i
  int vtotal = 0;        // full-frame total lines: 525 for 480i
  double hfreq_hz = 0;   // line rate
  bool interlaced = false;
};

// Field timing derived from a modeline. Interlaced fields alternate 262 and 263
// lines; one period is taken as the longer field.
ScanTiming timing_from_mode(const ModeLine& m);

// How the driver's scanline counter maps onto field lines. On interlaced modes drivers differ:
//  - per field: 0 .. 262 in each field;
//  - whole frame, sequential: field 1 is 0 .. 261, field 2 continues 262 .. 524;
//  - frame lines: the counter numbers the frame's lines, so it advances by 2 per scanned line
//    (field 1 on the even lines, field 2 on the odd ones).
struct CounterMap {
  int field_split = 0;  // sequential whole-frame counter: the value where field 2 starts (0: none)
  int scale = 1;        // 2: frame-line numbering (2 counts per scanned line)
  int field_line(int counter) const {
    if (scale == 2) return counter / 2;
    return (field_split > 0 && counter >= field_split) ? counter - field_split : counter;
  }
};

// Decide the counter mapping from the largest counter value seen outside vblank over
// several periods. A per-field counter stays below the field length.
CounterMap counter_map_from_max(const ScanTiming& field, int max_visible_counter_seen);

}  // namespace crt
