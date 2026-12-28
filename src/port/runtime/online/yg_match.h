// YouGame online, module yg_match: a whole YouGame search, handed to our netplay in Slippi's own form.
//
// The search (yg_rooms: Direct by connect code, or the Unranked queue) seats both players in a room. Each
// side then opens its match port (net_connect: STUN and the LAN address) and sends the other, through the
// room, its candidate:
//   {"t":"msg","to":<conn>,"d":{"kind":"mu-cand","v":2,"compat",code,match,lan,ext,token,"links":false,name,uid}}
// (melee-unlocked 1.0.96's fields, plus name and uid for the opponent's name tag). With the other side's
// candidate in hand, the result is a Slippi "get-ticket-resp": the players by port (slot + 1), their
// addresses, who decides (slot 0) and the match id. Slippi's matchmaking (slippi_net.cpp ingest_ticket,
// handleConnecting) takes it from there exactly as from Slippi's server: both sides connect at once.
//
// The room stays open in the background (pings) until the next search or end_match(); leaving it tells the
// other side we've gone. Every search carries this game's own room-key tag (yg_env kOwnTag): only copies of
// this game are paired.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <atomic>
#include <cstdint>
#include <string>
#include <nlohmann/json.hpp>
#include "yg_compat.h"

namespace online::yg::match {

struct Found {
  bool ok = false;
  std::string error;
  nlohmann::json ticket;     // Slippi's get-ticket-resp
  uint16_t local_port = 0;   // the port the netplay binds (the one the candidate named)
};
// Blocking: the whole search. mode: Unranked (YouGame's queue) or Direct (code). *cancel stops it.
// static_engine: true on the Static Recomp, false on the Source Port (the room key keeps them apart).
Found find(compat::Mode mode, const std::string& direct_code, const std::atomic<bool>* cancel, bool static_engine);
// The match is over (or the search was abandoned): leaves the room kept for it.
void end_match();

// Pure, for tests: the get-ticket-resp for two seated players.
struct Side { int slot = -1; std::string uid, name, code, lan, ext, match; };
nlohmann::json ticket_for(const Side& me, const Side& them);
// The other side's candidate, checked: kind mu-cand v2, our room key, and usable addresses.
bool read_candidate(const nlohmann::json& d, const std::string& compat, Side* out);

}  // namespace online::yg::match
