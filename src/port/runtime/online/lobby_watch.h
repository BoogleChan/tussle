// The lobby, module lobby_watch: watching a room's match (the user, 2026-12-20: "spectating a room and when you're
// sitting out ... like Slippi spectate, using the player that plays back the whole game state on Native, in the
// main game window").
//
// One PC of the match casts: the first of its PCs in port order (lobby_service match_machines), every game agrees on
// which. Its game's recording (the .slp the host writes, native_replay_stream.h) goes out as it is made, byte for
// byte, from its payload-sizes event: what Slippi Dolphin's spectator server sends. Every other PC of the room watches:
// the Native engine's replay player plays the stream in the game window (source_host.cpp, "watching").
//
// The connection is the match's own kind (net_connect.h): each side finds its UDP address (LAN and STUN), tells the
// other through the lobby's room ("watch" from a watcher, "cast" from the caster, once a second until connected), and
// both connect to each other at once over ENet, which opens each NAT for the other. The caster sends a watcher the
// match's current game from its start (a late watcher catches up, at a limited rate: the caster is playing), then each new
// game as it starts. If the caster leaves a match that goes on without it, the next of its PCs casts from its next game.
//
// A big room (2026-12-27): the caster sends to eight watchers itself; a further one gets the match from one of those
// ("cast" names it, via), or from the caster after all when it can't reach it in 8 s.
//
// Wire (ENet channel 0): watcher -> sender  0x01 hello, the watcher's id (reliable);
//                                           0x04 game, bytes it has (u32 LE each; reliable, after the hello);
//                         sender -> watcher 0x02 game (u32 LE), offset (u32 LE), bytes (reliable);
//                                           0x03 game, bytes its caster has made (u32 LE each; unsequenced): what tells a
//                                                watcher that it is behind. Versions before 2026-12-27 know only 1 and 2.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>
#include "lobby_session.h"

namespace online::lobby::watch {

struct Chunk { std::string match; uint32_t game = 0; std::vector<uint8_t> bytes; };
using Tell = std::function<void(const char* op, const json& fields)>;
struct Stats { int watchers = 0, connected = 0; uint64_t sent = 0, received = 0; int relayed = 0; };

// One game's part (the program has one, below; the tests make two).
class Node {
 public:
  Node();
  ~Node();
  Node(const Node&) = delete;
  Node& operator=(const Node&) = delete;

  // ---- the game thread: the caster's recording ----
  // A new game's recording starts (its bytes from the payload-sizes event on); then its bytes as they come. Kept only
  // while this PC casts a match (its last two games).
  void feed_begin();
  void feed(const uint8_t* data, size_t size);
  bool casting() const;

  // ---- the game thread: the watcher's stream ----
  // The stream's bytes in order: `match` and `game` name the game they belong to (a new pair: a new game, its bytes
  // from its start). False when nothing new came.
  bool take(Chunk& out);
  bool receiving() const;   // the caster's bytes are coming
  bool linked() const;      // connected to the one who sends them (a paused match sends none)
  size_t to_come(uint32_t game) const;   // bytes of the game its caster has made that aren't here yet; 0 when it doesn't say

  // ---- the lobby thread ----
  // One frame of the lobby loop. match: the room's match (empty while the room has none); pcs: its PCs in port order
  // (lobby_service match_machines); me: this PC's connection id; allowed: the room lets others watch (Room Rules'
  // Spectators). tell_all sends a note to the lobby's other games; notes: the notes that came since the last call.
  void step(const std::string& me, const std::string& match, const std::vector<std::string>& pcs, bool allowed,
            uint64_t now_ms, const std::vector<Session::Note>& notes, const Tell& tell_all);
  // The lobby closes: the connections go, anything not taken yet is dropped.
  void stop();
  Stats stats() const;

  struct Impl;
 private:
  Impl* d_;
};

// The program's.
Node& node();

}  // namespace online::lobby::watch
