// YouGame online, module yg_ticket: asking YouGame for a match ticket. A ticket names the rooms server (url),
// the pass to open it (ticket, good for 5 minutes) and, for a private room, its code. yg_rooms opens it.
//
//   POST /api/multiplayer/ticket  (signed in, JSON)
//     {slug, player_id, name, anonymous:false, players, mode:"singles", queue:"casual"|"ranked",
//      build:{version, exe_sha256, game_sha256}, native_build?, links:false,
//      lobby:{version:1, minPlayers, maxLocalPlayers:1, compatibility:<yg_compat key>},
//      direct?:<connect code>, after_match?:"stay", bestOf?, winsRequired?, rulesVersion?}
//   -> {url, ticket, room?, queue?, rating?, rank?, ice?, server?, direct?, player?, bestOf?, winsRequired?,
//       rulesVersion?, reason?}, or {error, code} with a non-200 status.
//
// links:false says this copy has no YouGame app links (as melee-unlocked's launcher copies), so every seat
// of its match connects over direct UDP.
// Reference: melee-unlocked 1.0.95 port/app/launcher_yougame.cpp bridge mpTicket, yougame_link.cpp search.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <string>
#include <nlohmann/json.hpp>
#include "yg_compat.h"

namespace online::yg::ticket {

// What this copy of the game is, as the ticket reports it. The version is set per ticket to the release
// YouGame lists now (yg_listing); kProtocolRelease when it can't be read.
struct Build {
  std::string version = compat::kProtocolRelease;
  std::string exe_sha256;    // this program's file
  std::string game_sha256;   // the Source Port's game library; empty for the Static Recomp
};
// This program's own build (hashes its .exe once). static_engine: the Static Recomp is running.
Build this_build();

struct Search {
  compat::Mode mode = compat::Mode::Unranked;
  bool static_engine = true;
  std::string direct_code;            // Direct: the other player's YouGame connect code
  nlohmann::json ranked_contract;     // Ranked (later): bestOf, winsRequired, rulesVersion, and the rules digest
  std::string rules_digest;
  std::string tag;                    // empty for melee-unlocked's shared modes; ours for our own modes
  // A private room by its code (our lobby: lobby_yg.h): the room is made by the first ticket naming the code
  // and joined by the rest (melee-unlocked 1.0.95's launcher: queue "private", room <code>). players: its seats.
  std::string room;
  int players = 2;
};

// The request body (pure; tests compare it with 1.0.95's). player_id and name are the signed-in account's.
nlohmann::json body(const Search& s, const std::string& player_id, const std::string& name, const Build& build,
                    const std::string& native_build);

struct Ticket {
  bool ok = false;
  std::string url, pass, room;
  nlohmann::json answer;   // everything YouGame said (rank, rating, rules for Ranked)
  std::string error, code; // a refusal: YouGame's words and its code ("unknown_code", "update_required", ...)
};
// Blocking. Signs the request with the saved sign-in, reads the account and the listing first.
Ticket request(const Search& s);

}  // namespace online::yg::ticket
