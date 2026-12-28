// CRT mode: the game on a 15 kHz CRT through CRT Emudriver. Switchres puts the CRT into the game's
// own mode (480i or 240p at 59.94 Hz), the renderer goes on the CRT's GPU, and frame delay starts
// each frame as late as the measured work allows, so input reaches the screen as early as possible;
// a frame that finishes early waits for the lines the CRT hides, a late one is shown at once (it
// tears) rather than a field being skipped. The display module is the project's crt/ (MELEE_HAS_CRT).
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <string>
#include <vector>
#include "settings.h"

namespace app {

struct CrtStart {
  bool active = false;
  bool mister = false;         // the output is a Groovy MiSTer on the network (no GPU or display of this PC's)
  std::string status;          // one line for the launcher and the log: the mode, or why not
  std::string warning;         // the CRT is not Windows' main display (see crt_display.h)
  std::string device_name;     // \\.\DISPLAYn that was switched, or the MiSTer's address
  int width = 0, height = 0;   // the mode as set (2560 x 480, say)
  uint32_t luid_low = 0;       // the GPU behind it
  int32_t luid_high = 0;
};

// Switches the CRT and calibrates frame delay (about 2.5 s). Does nothing when CRT mode is off or
// this build has no CRT support. On success the renderer must use `luid` and cover the mode.
CrtStart crt_start(const CrtSettings& settings, const std::string& log_dir);
// From here on the game's frames and presents follow the beam (host and renderer pacers).
void crt_begin_pacing();
// Puts the desktop mode back and logs the session's numbers. Safe to call more than once.
void crt_stop();
// Flat-panel frame delay (Settings > Video > Display pacing, "Frame delay"): the same frame delay on
// the display the window is on, at its own mode (no switch), for a fixed-refresh flat panel of 60 Hz
// or more (faster than 60 Hz: the game keeps its own 60 Hz clock, each frame into the next refresh it can reach). Each frame
// starts as late as the measured work allows and flips in vertical blanking; a late frame tears rather
// than waiting a refresh. Off (with the reason in status) when the display is below 59 Hz, or its
// beam cannot be read. On success the renderer presents without V-Sync, and crt_begin_pacing starts it.
// beam: the CRT beam simulator is on: each game frame is about N refreshes, each V-Synced and handed over
// just in time, one at a time (gx::PresentPacer::beam_refreshes_latched), so nothing tears or queues.
// `flip_us`: the player's flip timing (Motion clarity > Flip timing), on top of the learned flip lead:
// negative flips earlier, positive later, in microseconds.
// `beam_lock` (Motion clarity > Beam timing > Lock): every frame exactly N refreshes, the game paced by the
// display, when its rate is within 0.05% of N x 59.94 Hz (as CRT mode, online too); otherwise the scan stretches.
CrtStart flat_pacing_start(void* hwnd, bool beam = false, int flip_us = 0, bool beam_lock = false);
// VRR with frame delay's timing (Video > Sync > VRR, VRR + Frame delay): no beam is read; the game at
// 59.94 Hz on its own clock, each frame flipped one work budget after its tick, and with the beam
// simulator its N refreshes at fixed steps. Started and stopped as frame delay is (crt_begin_pacing,
// crt_stop). The renderer presents without V-Sync (the VRR screen waits for each flip).
CrtStart vrr_pacing_start(void* hwnd, bool beam = false, int flip_us = 0);
// A new flip timing while frame delay runs on a flat panel, from the next frame. Nothing in CRT mode.
void flat_pacing_tune(int flip_us);
// Moves `hwnd` onto the switched display, so borderless fullscreen covers the CRT.
void crt_place_window(void* hwnd);
// For a crash or a fatal error: the desktop mode back, nothing else (no allocation, no locks).
void crt_emergency_restore();
// True when this build was made with the CRT module.
bool crt_available();
// Groovy MiSTers answering on the local networks ("192.168.1.50"), for the launcher. Takes about half a second.
std::vector<std::string> crt_find_misters();

// Frame delay as it runs, for the tear test (launcher, CRT page). Lines are field lines.
struct CrtLive {
  bool interlaced = false;
  int active_lines = 0, period_lines = 0;
  int top_hidden = 0, bottom_hidden = 0, flip_wait = 0;   // as applied (clamped to the mode)
  int start_line = 0, window_start_line = 0, deadline_line = 0, last_tear_line = -1;
  long frames = 0, late = 0, visible_tears = 0, late_starts = 0;
  double budget_ms = 0, quantile = 0, mean_wait_ms = 0;
};
// False when CRT mode is not running.
bool crt_live(CrtLive* out);
// The hidden lines, flip wait and frame budget share from `settings`, applied from the next frame.
void crt_tune(const CrtSettings& settings);
// Logs the numbers so far, then counts from zero.
void crt_reset_stats();

}  // namespace app
