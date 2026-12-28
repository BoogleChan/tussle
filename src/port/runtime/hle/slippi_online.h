// Slippi Online command handling for the EXI device: matchmaking, netplay input exchange,
// rollback savestates, chat, match state. Port of the online half of Dolphin's CEXISlippi.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <array>
#include <string>
#include <vector>
#include <memory>

namespace slippi { class Matchmaking; }

namespace slippi::online {

// The ping display's colour for a game port: a lobby match's player colour (0xRRGGBB), or -1 for the port's own. Set
// by the Native host (source_host.cpp); null: the port's colours.
extern int (*port_color)(int port);

struct Config {
  std::string user_dir = "runtime/slippi/User/Slippi";   // user.json, direct-codes.json (Slippi Launcher layout)
  int delay = 2;                 // Slippi Online input delay (frames)
  bool auto_delay = false;       // pick the delay from the measured ping each match (delay is the fallback)
  int chat = 0;                  // 0 enabled, 1 direct only, 2 disabled
  bool spectator = true;         // Slippi "EnableSpectator": the local spectator server
  int spectator_port = 51441;    // Slippi "SpectatorLocalPort"
  bool input_suggestions = true; // Slippi 3.7.0 "SlippiInputSuggestions": send and use mid-frame input suggestions
  bool ping_display = true;      // Settings > Online > Ping display: each other player's ping in the top left (gx_osd.h)
};
Config& config();

void init();
void shutdown();

// The Slippi account, for the online settings' Slippi page. The game's thread.
struct Account { bool in = false; std::string name, code; };
Account account_now();
// Looks for the account signed in to the Slippi Launcher, on a thread of its own. account_looked: -1 not looking, 0 still,
// 1 done (told once; the account is taken then, if there is one).
void account_look();
int account_looked();
// A search or connection that is still up ends first.
void account_log_out();
// The game wrote its game-end event (recording): input suggestions stop for that game.
void game_ended();
// The in-game menu pauses the game, which an online match cannot do: false from an online game's
// first frame to its end. The online menus and character select (the lobby) allow it.
bool menu_allowed();
// True when every player in the lobby has locked in: the match is starting, and a paused game would
// hold everyone up, so the menu closes.
bool lobby_match_starting();
// (A lobby match is started and ended with online/lobby_match.h.)
// A lobby match's game ports by netplay player index (the Native host's map, source_host.cpp), for the ping display;
// null: the index is the port, as in Slippi's own matches.
void set_net_ports(const int8_t* ports4);
// Handles one online command (cmd byte, payload after it); responses go to `read_queue`.
// Returns false for commands this module does not own.
bool handle(uint8_t cmd, const uint8_t* payload, uint32_t payload_len, std::vector<uint8_t>& read_queue);
// Validates the fixed EXI payload size before native or legacy callers enter a command handler.
bool valid_command_payload(uint8_t cmd, const uint8_t* payload, uint32_t payload_len);
// Counts rollback loads so the renderer can treat them as discontinuities.
uint64_t rollback_count();
// A rollback the Native game made with its own snapshots (source_host.cpp), for the same count.
void note_rollback();
// Game frames simulated online since the last call: one savestate is captured per frame simulated,
// rollback re-simulation included, so a tick with a 3-frame rollback reports 4. 0 offline.
int take_frames_simulated();
bool is_online_match();
// The in-game slot the local player occupies in the running online match (0-3).
int local_player_slot();
// Most recent measured round trip to the opponent, in milliseconds; 0 when not connected.
int ping_ms();
// The online mode of the session that is running or being set up, as a Matchmaking::OnlinePlayMode
// value (UNRANKED 1, DIRECT 2, TEAMS 3, PARTY 4; RANKED 0 is refused). -1 when there is no online session at
// all, which is what "offline" means to the rest of the port. Covers matchmaking, the online
// character select screen and the match itself, so a feature can be gated on the mode before the
// match starts rather than only once it is running.
int session_mode();
// The running online match's input delay, in frames.
int match_delay();
// In-game player slot of the local player in an online match (0..3).
int local_player_index();
// True while the game is polling the online menus (mode select, the online character select screen,
// waiting for an opponent) and not running a match.
bool in_online_menus();
// Early inputs (host/early_input.h): the player's setting; and whether this side takes the early pads
// other builds send (the setting, on the Native engine: the Recomp's game code predicts the Slippi way).
bool early_inputs_enabled();
bool early_inputs_accept();

}  // namespace slippi::online
