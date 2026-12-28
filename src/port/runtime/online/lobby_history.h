// The lobbies this player has been in, kept on this PC for the Join lobby page (docs/lobby-history-2026-12-26.md), with
// their own lobby's code when they took a new one and the friend requests they declined. Saved as lobby_history.json
// beside settings.ini. Nothing here asks YouGame anything.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace online::lobby::history {

inline constexpr size_t kMax = 50;   // lobbies kept, the last played first

struct Past {
  std::string code;                  // the lobby's six characters
  std::string name;                  // empty: shown by its code
  std::string owner, owner_user;     // who had it when this player came in, and their YouGame username ("" not known)
  int character = -1, costume = 0;   // the owner's profile's
  int64_t last = 0;                  // when this player last came in (seconds since 1970)
};
struct Store {
  std::vector<Past> list;
  std::map<std::string, std::string> own;   // "Get a new code": the code YouGame's account id gives -> the one in its place
  std::vector<std::string> declined;        // usernames whose friend request was declined here
  bool listed = false;                      // YouGame's list of friends' lobbies has had one of ours: one missing there is not open
};

// Pure: the JSON and back (a bad entry is dropped, a bad file gives an empty store).
std::string to_json(const Store& s);
Store from_json(const std::string& text);
// Pure: this player came into p: at the top, once per code. An empty name or owner keeps what was known.
void put(Store& s, const Past& p);
void drop(Store& s, const std::string& code);
// Pure: "Today", "Yesterday", "Dec 18", or "Dec 2025" from another year; both in this PC's time.
std::string day(int64_t then, int64_t now);
bool same(const std::string& a, const std::string& b);   // two usernames, their case aside

// The one store of this program: opened once, saved with every change. Any thread.
void open(const std::string& settings_path);
Store all();
uint64_t changes();                  // goes up with each
void seen(const Past& p);
void remove(const std::string& code);
void decline(const std::string& username, bool on);
void set_listed();
// The code of this player's own lobby, from their YouGame account id ("" for none), and a new one in its place.
std::string own_code(const std::string& account_id);
std::string new_own_code(const std::string& account_id);

}  // namespace online::lobby::history
