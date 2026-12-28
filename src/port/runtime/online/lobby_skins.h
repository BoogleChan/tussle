// The lobby, module lobby_skins: the players' own skins (docs/cosmetics-2026-12-22.md) on their way between the games
// of one room. Each game says which skins it has for the fighters its players have picked; a game that shows other
// players' skins asks for the ones it hasn't got. Only colours travel, and only as text: this module carries it, the
// receiver checks it (runtime/cosmetics/skin.h from_json) before anything is drawn with it.
//
// Its messages (Session::tell, between the games, never to the lobby's owner as such):
//   skins {has: [hash, ...]}             to each other game in the room: ours for our picks, the picked costumes' first
//   skinWant {skin: hash}                to that game: send it
//   skin {skin: hash, i, n, data}        the answer: the text, base64, in n pieces
// Pure: the clock and the sending are given to it (tests/yougame_online/lobby_skins_test.cpp).
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "lobby_session.h"

namespace online::lobby::skins {

inline constexpr size_t kTextMax = 64 * 1024;    // a skin's text (cosmetics::kSkinBytesMax)
inline constexpr size_t kHasMax = 40;            // skins a game may have on offer: two guests' and its own picks, every costume (their names in one frame)
inline constexpr size_t kPieceBytes = 600;       // as the lobby state's pieces: the frame stays under 1,024 bytes
inline constexpr uint64_t kPieceMs = 40;         // one piece each 40 ms: 15 KB a second, a usual skin in a quarter second
inline constexpr uint64_t kAskAgainMs = 4000;    // a skin that didn't come (nothing of it for so long)
inline constexpr uint64_t kSayAgainMs = 20000;   // what we have, again (a game that lost its connection meanwhile)
inline constexpr size_t kKeepBytes = 2 * 1024 * 1024, kGamesMax = 64;

std::string hash_of(const std::string& text);    // 16 hex digits

using Send = std::function<void(const std::string& to, const char* op, const json& d)>;
// A game's skins (its connection id), as far as they have come; none: it has no skins now, or left.
using Got = std::function<void(const std::string& machine, const std::vector<std::string>& texts)>;

class Node {
 public:
  // Once a lobby frame. `others`: the room's other games; `mine`: our skins on offer; `want`: whether other players'
  // skins are shown here. `quiet`: this PC plays the room's match, nothing is asked for (it would be too late for it).
  // A game that only watches the match asks on: the skins are wanted before the match is loaded here.
  void step(const std::vector<std::string>& others, const std::vector<std::string>& mine, bool want, bool quiet, uint64_t now,
            const std::vector<Session::Note>& notes, const Send& send, const Got& got);
  // A skin of one of these games is still to come (or that game hasn't said yet what it has).
  bool waiting(const std::vector<std::string>& machines) const;
  void stop(const Got& got);                     // the lobby ended: everyone's skins are taken off

 private:
  struct Game { std::vector<std::string> has, shown; bool dirty = true; };
  struct Asked { std::string from; uint64_t at = 0; int n = 0; std::map<int, std::string> parts; };
  struct Out { std::string to, hash; int next = 0; };
  std::vector<std::string> others_, my_hashes_;
  std::map<std::string, std::string> mine_;      // hash -> text
  std::map<std::string, Game> games_;
  std::map<std::string, std::string> have_;      // hash -> text, others'
  size_t have_bytes_ = 0;
  std::map<std::string, Asked> asked_;
  std::deque<Out> out_;
  uint64_t said_ = 0, sent_ = 0;
  bool say_ = true;
};

}  // namespace online::lobby::skins
