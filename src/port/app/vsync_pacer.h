// V-Sync pacing: with V-Sync on and no other display pacing (no CRT mode, VRR or flat-panel frame delay),
// each game frame starts on the display's vertical blank, before its input is read, instead of on the
// game's own 60 Hz clock with the wait for the display after the frame. The frame then reaches the
// screen at the next refresh: about one refresh sooner than before on Direct3D, up to two on Vulkan
// (docs/codebase-notes.md, "Why V-Sync adds latency").
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

namespace app {

// Starts the blank-waiting thread on the display `hwnd` is on and makes it the game's frame pacer.
// Off (logged, false) when the display's blanks cannot be waited for or it runs below 59 Hz; the game
// then keeps its own clock, as before. A display of about 60 Hz sets the game's rate (as in CRT mode);
// a faster one keeps the game's own 60 Hz clock and each frame starts on the first blank after its tick.
bool vsync_pacing_start(void* hwnd);
// The game's own clock again, and the thread gone. Safe to call when it is not running.
void vsync_pacing_stop();
bool vsync_pacing_active();

}  // namespace app
