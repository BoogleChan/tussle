// The lobby, module lobby_wire: the lobby's messages between our games, carried as YouGame's plain room
// messages (yg_rooms Room::send_to, {"t":"msg","d":<one of these>}). Nothing in them is YouGame's or Melee
// Unlocked's own protocol, so they work the same on any YouGame listing.
//
//   {"t":"crt.lobby","v":1,"op":<op>,...}
//
// Players send the owner requests, each with its own "req" number:
//   hello {name}                         join the lobby (or say who we are again after a reconnect)
//   sync {}                              send me the whole state
//   lobbySettings {name?, max?, roomsByOwner?, rulesByAnyone?, chat?, music?}   the lobby's owner only
//   createRoom {name, rules}             joinRoom {room}             leaveRoom {}
//   rules {room, rules}                  kick {player}               status {status}
//   seat {room, port, action, level?}    action: take, leave, open, close, cpu, phillip
//   pick {room, port, char, costume, team, handicap?}
//   start {room}                         stage {room, stage}         matchEnd {room, match}
// Between the games, not to the owner (Session::tell_all):
//   addr {match, lan, ext, name}         a match's address (lobby_service.cpp)
//   chat {text}                          a lobby chat line, at most kChatMax bytes
//   cursor {room, x, y}                  the striker's cursor (lobby_service.cpp)
//   watch {match, lan, ext}              a watcher's address; cast {match, lan, ext} its caster's (lobby_watch.h);
//                                       relay: may pass it on; to: who is served directly; via: whom the others ask
//   skins {has}, skinWant {skin}, skin {skin, i, n, data}   the players' own skins, to one game each (lobby_skins.h)
//   contest {room, match, state, who, round, rounds, tries, vote, event, points, chars, costumes, scores}   how a Stadium contest goes, to those of the room who aren't in it (lobby_service.h Contest)
//   song {stage, held, kind, hash, name}                          the room owner's game: the song its lists picked for the stage being loaded (lobby_service.h tell_song)
//   fileAt {pct}                                            how far this game is with the room's files (100: all here), for the select's SYNC bar
//   files {i, n, has}, fileLink {lan, ext}                  the players' own files: what a game offers, and its address for the direct connection (lobby_files.h, lobby_file_link.h)
//   link {match, try, done, relay}       a PC's tries at the match's connection and its answer on the relay (lobby_service.cpp)
//   matchOff {match, name}               who called off a match that had not connected
//   rl {p}                               a relayed match's datagrams, base64, to one game (lobby_relay.h)
//   friend {}                            the sender asked this player to be friends on YouGame, or accepted: look (yg_friends)
// (every one of them is in kNotes below: one that isn't would be taken for a request and lost)
// The owner answers:
//   state {rev, i, n, data}              the whole lobby (lobby_json), base64 in n pieces, to everyone
//   refused {req, why}                   to the sender only: the request changed nothing
// A room message is at most 1,024 bytes (YouGame refuses longer frames), so the state goes in pieces.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>
#include "lobby_state.h"

namespace online::lobby::wire {

inline constexpr const char* kType = "crt.lobby";
inline constexpr size_t kFrameMax = 1024;      // the whole room frame, envelope included
inline constexpr size_t kPieceBytes = 600;     // state bytes per piece (800 in base64): room for the envelope
inline constexpr const char* kNotes[] = {"addr", "chat", "cursor", "watch", "cast", "skins", "skinWant", "skin", "link", "matchOff", "rl", "files", "fileLink", "song", "fileAt", "lobbySong", "victory", "ironPicks", "friend", "contest"};   // Session::tell_all's
inline constexpr int kPiecesMax = 256;         // 150 KB of state: far above a 64-player lobby

json envelope(const char* op);
// A request with its number (the sender counts its own).
json request(const char* op, uint32_t req);
// Is this one of our frames, and its op ("" when not).
std::string op_of(const json& d);
inline bool is_note(const std::string& op) {
  for (const char* n : kNotes) if (op == n) return true;
  return false;
}

// The state in pieces, each a whole message for the room.
std::vector<json> state_pieces(const Lobby& l);
json refused(uint32_t req, const std::string& why);

// Puts the state's pieces back together. Pieces of an older revision than the last one completed, or than
// one already in progress, are dropped; a newer revision replaces the one in progress.
class Assembler {
 public:
  // Takes a "state" piece. True when it completed a state newer than the last; *out is that lobby.
  bool add(const json& piece, Lobby* out, std::string* why);
  uint64_t last_rev() const { return last_; }
  void reset() { last_ = 0; have_any_ = false; rev_ = 0; parts_.clear(); }

 private:
  uint64_t last_ = 0, rev_ = 0;
  bool have_any_ = false;
  int n_ = 0;
  std::map<int, std::string> parts_;
};

std::string base64(const std::string& in);
bool unbase64(const std::string& in, std::string* out);

}  // namespace online::lobby::wire
