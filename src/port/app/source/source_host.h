// The Source Port's host: runs melee_game.dll (the Melee decomp built natively, src/sourceport) on this
// program's runtime, with the same window, renderers, CRT output, audio and controllers as the recomp.
// Our own host, written for slippi-crt-recomp with Melee Unlocked 1.0.95's app/source_host.cpp as the
// reference (GPL-2.0-or-later). See docs/source-port-plan-2026-12-18.md.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <string>

namespace source_port {
// The program holds the console's addresses (MEM1 at 0x80000000, the locked cache at 0xE0000000) and
// the range the game library loads into from before main, so either engine can be chosen after the
// settings and the launcher. reserve_memory takes them over for the Source Port (Native engine):
// MEM1 and the locked cache committed, host::ram on MEM1. release_reservations gives them all back
// (Recomp engine).
bool reserve_memory();
void release_reservations();
// --replay with the Native engine: plays this .slp, compares every frame's result with what the original
// game recorded ("replay check:" in the log), and exits 0 when they all match, 3 when not.
void set_replay(const std::string& path);
// Loads melee_game.dll and runs the game until it ends. `shutdown` runs the program's exit sequence
// when the game ends from inside (it cannot unwind through the game's frames); then the process ends.
int run(void (*shutdown)(int code));
// The launcher's memory on Native (Canvas::set_region) is ready: the in-game menu may open. False
// before the game library has loaded, or when the library is too big to leave room after it.
bool menu_memory();
// The replay timeline's parts for Training CE's Lab (hle/lab_parts.h): frames start..end of a replay, the player on port
// `you` (0-3). `now`: the Lab opens on it from the main menu as the launcher closes; else it is kept with the Lab's
// recordings. Empty, or why not.
std::string lab_part(const std::string& replay, int32_t start, int32_t end, int you, bool still, bool now);
// This session has the in-game menu (main.cpp): Native's rows in Melee's own Options and Data menus
// (Port Settings, Replay) are shown, once menu_memory() is true too. Set before run().
void set_menu_rows(bool on);
// Data > Cosmetics > Character select: the Smash 64 style, and its pose (Settings::css_pose). The next select has it.
void set_css_style(bool smash64, int pose);
// Its Try it: the menu opens the character select in that style (0 Melee, 1 Smash 64), and the page again after it.
void try_select(int style);
}  // namespace source_port
