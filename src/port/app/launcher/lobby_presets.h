// The New room window's presets (docs/lobby-design-2026-12-18.md, "Presets in the New room window"): whole sets of
// rules by a name, ours and the player's own. The player's are saved as lobby_presets.json beside settings.ini.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <string>
#include <vector>

namespace launcher {

// Create room's New room window (lobby_service::NewRoomRules): the rules a room is made with. special: 0 Normal, then
// Melee's Special Melee modes; mode: 0 Time, 1 Stock, 2 Coin, 3 Bonus; minutes 0: no time limit; stage_select: 0 Any,
// 1 Random, 2 Ordered, 3 Turns, 4 Loser's pick, 5 Strike; set: 0 Off, Best of 3/5, First to 3/5/10.
// Also the rest of what the room's select changes: handicap (0 Off, 1 Auto, 2 On), damage ratio in tenths, the Random
// Stage Select's list (Slippi's stage ids; empty: every stage), Skip results, and Room Rules (ports_by 0 Owner 1
// Anyone; rotation 0 Winner stays, 1 Winner leaves, 2 Leaves after wins, 3 Owner stays;
// first_strike 0 Random 1 Loser 2 Winner; runback 0 Off in sets, 1 On, 2 Off). name empty: "Room N".
struct NewRoomView {
  std::string name;
  int special = 0, mode = 1, stocks = 4, minutes = 8, goals = 10, hold = 30;   // goals: Smashketball's and Soccer's; hold: King of the Hill's seconds
  int handicap = 0, damage_tenths = 10, stage_select = 0;
  std::vector<int> random_stages{2, 3, 8, 28, 31, 32};   // the six legal stages (lobby_state.h kLegalStages)
  bool teams = false, skip_results = false;
  int ports = 4, ports_by = 0, set = 0, rotation = 0, rotation_wins = 3, first_strike = 0;
  bool spectators = true, joining = true, set_ps_starter = false;
  int runback = 0;
};

namespace presets {

constexpr int kMax = 32;        // the player's own
constexpr size_t kNameMax = 20;

struct Preset {
  std::string name;
  NewRoomView rules;            // its name isn't used: a preset doesn't name the room
  const char* say = "";         // ours: what it is, for the header
  const char* section = "";     // ours: the heading it is under
};
struct Store {
  std::vector<Preset> list;     // the player's own
  std::string last;             // the preset a room was last made with, ours or theirs ("" none)
};

const std::vector<Preset>& ours();                       // Standard first
void apply(NewRoomView& to, const NewRoomView& rules);   // everything but the room's name

// Pure: the store's JSON and back. A preset without a name is dropped, a rule out of range is Standard's.
std::string to_json(const Store& s);
Store from_json(const std::string& text);

std::string path_beside(const std::string& settings_path);
Store load(const std::string& settings_path);
bool save(const std::string& settings_path, const Store& s);

// "base", else "base 2", "base 3"...: a name that no preset has, ours or theirs, but the one at `except` (-1 none).
std::string free_name(const Store& s, const std::string& base, int except = -1);

}  // namespace presets
}  // namespace launcher
