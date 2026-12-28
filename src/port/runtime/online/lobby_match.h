// A YouGame lobby match over Slippi's online layer (hle/slippi_online.cpp): starting it from the lobby's ticket, its
// guests' picks and pads, its Sudden Death rounds, ending it. The netcode's side is online/lobby_net.*.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace slippi {
struct PlayerSelections;
}

namespace slippi::online {
// The match's ticket, made in the lobby (online/lobby_service.cpp) from the players' addresses, and this player's part
// of the room's frozen setup. Called on the game thread. Starts the connection the way a search would; the game then
// reads the match state as after any search.
struct LobbyMatch {
  std::string ticket;      // get-ticket-resp JSON text
  uint16_t port = 0;       // the UDP port the addresses were found on
  bool teams = false;
  int character = 0, costume = 0, team = 0;   // external character id
  int stage = 0;           // the setup's stage (the id Slippi's selections carry)
  uint32_t seed = 0;
  // This PC's guests (docs/lobby-design-2026-12-18.md, "Groups, guests and profiles"): each one's netplay port
  // (0-based, the ticket's port - 1) and pick. Their pads come with the local player's in the game's input command.
  struct Guest { int net = 0; int character = 0, costume = 0, team = 0; };
  std::vector<Guest> guests;
};
bool start_lobby_match(const LobbyMatch& m);
// The lobby's match is over (or was abandoned): drops its connection. Nothing when none is running.
void end_lobby_match();
// Is it time for that? `room_in_it`: the room is still in this match (it leaves once everybody is back on the select);
// `playing`: this game is still in its match or on the results. Not is_online_match(): that stays true until the
// connection is dropped, so the connection used to live on into the room's next match, and one against a CPU or Phillip
// counted as online: no offline delay (the user, 2026-12-26).
inline bool lobby_match_left(bool room_in_it, bool playing) { return !room_in_it && !playing; }
// A lobby match's Sudden Death (the game asks after a tie, MU_LOBBY_AGAIN): another game on the same connection, as
// Slippi's rematches: the match's selections sent again with the next round's seed, so the other games' pads start
// over and the game's match state says ready once every player has sent theirs. False with no connected lobby match.
// go_on: a round without who dropped, while anybody is left (Stadium, whose rounds are its scenes).
bool lobby_again(bool go_on = false);
bool lobby_goes_on();
// The session is a lobby match: its picks and stage are the lobby's, and Slippi's servers and login are not involved.
bool lobby_match();

// What slippi_online.cpp calls. Each does nothing in a Slippi match.
namespace lobby_hooks {
void connection_dropped();                                 // the session's connection was cleaned up
void send_guest_selections(const PlayerSelections& base);  // before the local player's: base's stage and seed
// This PC's guests' pads from the game's input command (B0), for SendSlippiPad; null when there are none. Good until
// the next call.
const uint8_t* guest_pads(const uint8_t* payload, uint32_t payload_len);
}  // namespace lobby_hooks
}  // namespace slippi::online
