// The lobby's player profiles, kept on this PC (docs/lobby-design-2026-12-18.md, "Groups, guests and profiles").
// SPDX-License-Identifier: GPL-2.0-or-later
//
// A profile is a name, a player colour (or none), the character and costume put on the player's port when they
// join a room, the name tag put on it (the user, 2026-12-23), and whether their controller rumbles. Anyone at this PC can make one, guests too; each controller remembers the profile last used with it.
// Saved as lobby_profiles.json beside settings.ini, between launches and lobbies.
#pragma once
#include <string>
#include <vector>

namespace online::lobby::profiles {

constexpr int kMax = 32;        // profiles kept
constexpr int kNameMax = 24;    // bytes, as a lobby name (lobby_state kNameMax)
constexpr size_t kTagMax = 8;   // bytes of a name tag (the save's namedata)
constexpr int kNoColor = -1;
constexpr int kNone = -1;

struct Profile {
  std::string name;
  int color = kNoColor;         // 0xRRGGBB, kNoColor: none
  int character = kNone;        // CSS character id, kNone: none
  int costume = 0;              // the select's number: vanilla's, then the ones the player added (lobby_state.h kAddedCostumes)
  bool rumble = true;           // the controller rumbles while its player is this profile
  std::string tag;              // the preferred name tag, as the save holds it (Shift JIS, up to 8 bytes); empty: none
  std::string victory;          // the victory song: one of this PC's songs (Cosmetics > Audio), by its id; empty: none
};

struct Store {
  std::vector<Profile> list;
  int last[4] = {-1, -1, -1, -1};   // per controller: the profile last used (index into list), -1 none
};

// Pure: the store's JSON and back (bad entries are dropped, a bad file gives an empty store).
std::string to_json(const Store& s);
Store from_json(const std::string& text);

// The file beside settings_path (lobby_profiles.json). load: an empty store when there is none; save: false when
// it can't be written (written to a temporary file first, then moved over the old one).
std::string path_beside(const std::string& settings_path);
Store load(const std::string& settings_path);
bool save(const std::string& settings_path, const Store& s);

// Edits keeping `last` right: add returns the new index (-1 when full), remove moves later indices down.
int add(Store& s, const Profile& p);
void remove(Store& s, int index);
// A name nobody's profile has: "base", else "base 2", "base 3"...
std::string free_name(const Store& s, const std::string& base);

}  // namespace online::lobby::profiles
