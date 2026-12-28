// The port's rows in Melee's own menus, each opening the port's in-game menu (the one the menu buttons
// open):
// - Options > "Port Settings", between Screen Display and Language: the main page.
// - Data > "Replay", after Special: the Replays page (the replay viewer).
//
// Port Settings is the Options menu's hidden sixth entry. The menu has always had six (mnmain.c's
// SettingsMenuSelection: Rumble, Sound, Screen Display, an unused one, Language, Erase Data), and
// mn_80229938 hides the fourth. That slot already has a plate in the six-plate layout, a label frame
// (an empty 8x4 picture), a preview loop and a description index. Here it is shown, given a label
// made from the game's own letters (options_label.h) and its own description.
//
// Replay is a new sixth entry of the Data menu. The plates' layout for six exists (the Options menu
// uses it), so only the menu's tables (count, preview loops, description strings) grow by one, in
// copies in the scene's heap, and the Data menu's input is helped round its wrap-round. Its preview is
// Special's picture (a data folder with a timer and video frames).
//
// On the Native engine the game library has the same two rows (mn/mnmain.c under MU_NATIVE,
// shim/mu_port_rows.c), built in the decomp's C instead of hooked, and asks for the page with request().
//
// Offline only: these menus are never part of an online match, and nothing here runs in a fight.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <string>

namespace options_entry {

// After ppc::init_dispatch, in a session with the in-game menu (the pause hook in main.cpp).
void install();

// The in-game menu's page the last row pressed asks for ("main", "replays"), once; empty when the menu
// was asked for some other way (the menu buttons).
std::string take_page();

// A row of ours was pressed: the in-game menu opens between two frames on `page`. The Recomp's rows
// call it from here; the Native engine's (mn/mnmain.c in the game library) through its host,
// source_host.cpp, which also makes their labels and descriptions with options_label.h.
void request(const std::string& page);

}  // namespace options_entry
