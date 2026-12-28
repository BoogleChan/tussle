// A YouGame lobby match over Slippi's online layer (see lobby_match.h).
// SPDX-License-Identifier: GPL-2.0-or-later
#include "lobby_match.h"
#include "slippi_session.h"
#include "host.h"
#include <cstring>

namespace slippi::online {
namespace {
bool g_lobby_match = false;
PlayerSelections g_selections;             // this player's own, for the Sudden Death rounds
std::vector<LobbyMatch::Guest> g_guests;   // this PC's guests
bool g_go_on = false;                      // the rounds go on without who dropped (lobby_again)
uint32_t g_rounds = 0;                     // Sudden Death rounds played on this connection
}  // namespace

bool start_lobby_match(const LobbyMatch& m) {
  if (!session::prepare()) return false;
  g_lobby_match = true;
  PlayerSelections s;
  s.character_id = (uint8_t)m.character;
  s.character_color = (uint8_t)m.costume;
  s.team_id = (uint8_t)m.team;
  s.is_character_selected = true;
  s.stage_id = (uint16_t)m.stage;
  s.is_stage_selected = true;
  s.alt_stage_mode = 0;
  s.rng_offset = m.seed % 0xFFFF;   // the setup's seed: every game sends the same
  g_selections = s;
  g_guests = m.guests;
  g_rounds = 0;
  g_go_on = false;
  Matchmaking::MatchSearchSettings search;
  search.mode = m.teams ? Matchmaking::TEAMS : Matchmaking::DIRECT;
  search.ticket = m.ticket;
  search.ticket_port = m.port;
  host::log("slippi: lobby match: character %d costume %d team %d stage %d, %s, %zu guests here", m.character, m.costume,
            m.team, m.stage, m.teams ? "teams" : "free for all", m.guests.size());
  session::start(s, search);
  return true;
}

void end_lobby_match() {
  if (g_lobby_match) session::drop();
}

bool lobby_goes_on() { return g_lobby_match && g_rounds > 0 && g_go_on; }

bool lobby_again(bool go_on) {
  g_go_on = go_on;
  NetplayClient* nc = session::netplay();
  if (!g_lobby_match || !nc || nc->GetSlippiConnectStatus() != NetplayClient::ConnectStatus::CONNECTED) {
    host::log("slippi: lobby sudden death: no connected lobby match");
    return false;
  }
  nc->BeginLobbyRound();   // the last match's late packets must not reach the round
  PlayerSelections s = g_selections;
  ++g_rounds;
  s.rng_offset = (g_selections.rng_offset + g_rounds * 7919u) % 0xFFFF;   // the same on every game
  PlayerSelections& mine = session::local_selections();
  mine.Reset();
  mine.Merge(s);
  lobby_hooks::send_guest_selections(mine);
  nc->SetMatchSelections(mine);
  host::log("slippi: lobby sudden death %u: selections sent again", g_rounds);
  return true;
}

bool lobby_match() { return g_lobby_match; }

namespace lobby_hooks {
void connection_dropped() { g_lobby_match = false; }

// In the netplay's order (its LocalGuestPort).
void send_guest_selections(const PlayerSelections& base) {
  NetplayClient* nc = session::netplay();
  if (!g_lobby_match || !nc || g_guests.empty()) return;
  std::vector<PlayerSelections> out;
  for (int k = 0; k < nc->LocalGuestCount(); ++k) {
    PlayerSelections s = base;
    const int net = nc->LocalGuestPort(k);
    for (const LobbyMatch::Guest& g : g_guests)
      if (g.net == net) { s.character_id = (uint8_t)g.character; s.character_color = (uint8_t)g.costume; s.team_id = (uint8_t)g.team; }
    s.is_character_selected = true;
    out.push_back(s);
  }
  nc->SetGuestSelections(out);
}

// The Native game (shim/mu_online.c) puts them after Slippi's 27 bytes: three slots of a netplay port (0xFF none) and a
// 9-byte pad. Returned in the netplay's order of this PC's guests.
const uint8_t* guest_pads(const uint8_t* payload, uint32_t payload_len) {
  static uint8_t wire[REMOTE_PLAYER_MAX * PAD_WIRE_SIZE];
  const NetplayClient* nc = session::netplay();
  const int guests = nc ? nc->LocalGuestCount() : 0;
  if (guests <= 0 || payload_len < 27 + 30) return nullptr;
  std::memset(wire, 0, sizeof wire);
  for (int k = 0; k < guests && k < REMOTE_PLAYER_MAX; ++k)
    for (int slot = 0; slot < 3; ++slot)
      if (payload[27 + slot * 10] == (uint8_t)nc->LocalGuestPort(k))
        std::memcpy(wire + k * PAD_WIRE_SIZE, payload + 27 + slot * 10 + 1, PAD_WIRE_SIZE);
  return wire;
}
}  // namespace lobby_hooks
}  // namespace slippi::online
