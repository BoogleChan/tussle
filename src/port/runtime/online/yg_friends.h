// YouGame online, module yg_friends: the signed-in player's YouGame friends, the friend requests either way, and which of
// this game's lobbies a friend is in, for the Join lobby page and a lobby's players list (docs/lobby-history-2026-12-26.md).
//   GET  /api/games/<slug>/social?part=friends  -> {friends: [{username, name, online, here, friend}]}
//        (friend: "friends", "incoming" they asked, "requested" this player asked)
//   GET  /api/friends/lobbies?slug=<slug>       -> {lobbies: [{room, friends: [{username}]}]}
//   POST /api/friends  {action: "request" | "accept", username}     429: too many
// Reference: melee-unlocked 1.0.95 port/app/launcher_yglobby.cpp merge_friends, merge_friend_lobbies, friend_action.
//
// Asked only while a screen that shows it is up (want), on a thread that ends with the answers: never while a match plays,
// never more often than kEveryMs, and more and more seldom while YouGame refuses.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace online::yg::friends {

inline constexpr uint64_t kEveryMs = 30000;        // the Join lobby page: at most this often (YouGame asks for 15 s or more)
inline constexpr uint64_t kInLobbyMs = 300000;     // in a lobby: as good as once, when it opens
inline constexpr uint64_t kSoonMs = 15000;         // refresh(): not sooner than this after the last
inline constexpr uint64_t kMostWaitMs = 300000;    // the longest wait after refusals in a row

enum class Link { Friends, Incoming, Requested };
struct Friend {
  std::string username, name;
  Link link = Link::Friends;
  bool online = false;
};
// One of our lobbies with friends in it: its YouGame room's name (lobby_yg room_code), and how many players when it says.
struct Up { std::string room; std::vector<std::string> friends; int players = -1; };
struct Snapshot {
  bool known = false;            // the friends were read
  bool lobbies_known = false;    // the lobbies were read, the last time they were asked for
  bool lobbies_asked = false;    // and an answer came, whatever it was
  std::vector<Friend> list;
  std::vector<Up> up;
  std::string message;           // why the friends couldn't be read; empty: they were, or not asked yet
  uint64_t n = 0;                // goes up with each change
  // What came of the last request sent or accepted: ok, the words for the player, and its number.
  bool said_ok = false;
  std::string said, said_to;     // said_to: the username, when ok
  bool said_accept = false;
  uint32_t said_n = 0;
};

// Every frame of a screen that shows them, for the account signed in ("": none; another one's list is dropped at once):
// asks YouGame when the last answer is older than `age_ms`. lobbies: which lobbies the friends are in too.
void want(const std::string& account_id, uint64_t age_ms, bool lobbies);
void refresh();                  // another player's game says something changed: at the next want() that may ask
std::shared_ptr<const Snapshot> snapshot();
// Asks to be friends, or accepts their request (accept). One at a time; false: one is on its way, or not a username.
bool send(const std::string& username, bool accept);

// Pure, for tests.
bool is_username(const std::string& s);
std::vector<Friend> parse_friends(const std::string& body, bool* ok);
std::vector<Up> parse_lobbies(const std::string& body, bool* ok);
struct Said { bool ok = false; std::string words; };
Said read_reply(int status, const std::string& body, bool accept);
// How long to wait after `refusals` in a row (0: none), when the page asks every `age_ms`.
uint64_t wait_ms(int refusals, uint64_t age_ms);

}  // namespace online::yg::friends
