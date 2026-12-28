// Phillip's AI plays ports (the launcher's Game > AI page): one, or several at once, so two of them
// can play each other. The player sets a port to CPU on the character select screen; when an offline
// match starts (VS, Sudden Death, Training) each chosen port becomes a player whose controller is
// Phillip: one of its published policies (phillip_models.h), run with onnxruntime (MIT,
// onnxruntime.dll beside the game, loaded only when needed). The policies are one against one: each
// port has its own policy, its own worker thread and its own view of the match (itself against the
// first other fighter).
//
// What the policy sees is what it was trained on: Slippi's own recording of the match (the post-frame
// update of both fighters, the items, the Fountain's platforms, the stage), taken from the events the
// game sends to the Slippi device each frame. It answers `delay` frames later (18 for most published
// policies), as Phillip plays on Slippi Dolphin, so each step runs on a worker thread. Never online,
// never in a replay. Adapted from melee-unlocked's Fight a pro (upstream phillip_ai.cpp), which
// follows slippi-ai's onnx_policies.py.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <string>

namespace host { struct PadState; }

namespace phillip_ai {

// The Recomp's match-start hooks (the VS, Sudden Death and Training scenes). After ppc::init_dispatch.
void install();
// A match is about to be built: which of its CPUs become Phillip's (a bit a slot). The caller makes those slots
// players until the match is built, then CPUs again for the menus. The Recomp's hooks ask it, and Native's game
// (MuHostApi::match_start, source_host.cpp). `setup` NULL: a match he can't see, so none; the last match's end.
struct Slot {
  int character = -1;   // CharacterKind, as the character select writes it
  int type = 3;         // 0 a player, 1 a CPU, 3 empty
  int controller = 0;   // the setup's slot field: port + 1, 0 the slot's own
  int team = -1;        // Team Battle: he plays against another team's; -1 free for all
};
// A lobby room's match (the user, 2026-12-22): the room says which slots his AI plays, not this PC's settings, and with
// which AI ("" none of his here). online: between PCs, where the slots he plays are players (type 0) already, a frame is
// his to see once it is final (the bookend's word), and the netplay's own delay counts towards his.
struct Room {
  bool online = false;
  std::string ai[4], like[4];
};
int match_start(const Slot setup[4], bool training, const Room* room = nullptr);
// From the settings: each port's AI (models[0] port 1's; empty: the port is not Phillip's; a
// preset, phillip_models.h: "*" is Auto; else a model's name) and the player it plays like (names[p]
// empty: the model's own default). Takes effect at the next match.
void configure(const std::string models[4], const std::string names[4]);
// What configure last set for a port, and a number that changes with it (the select's window, phillip_menu.h).
void port_setting(int port, std::string* model, std::string* name);
uint32_t settings_serial();
// Every event the game records (the Recomp: exi_slippi.cpp; Native: h_replay_event), whether or not a replay is
// being written.
void on_event(const uint8_t* payload, uint32_t length);
// The pads being read: replaces port `port` (0-3)'s controller while one of Phillip's fighters reads it. False:
// left alone.
bool pad(int port, host::PadState& out);

// The first port Phillip plays in this match (its player slot, 0-3), and its model; -1 when it plays
// none. live_ports: every one, a bit a slot.
int live_port(std::string* model);
int live_ports();

// For the menu: whether onnxruntime.dll loads (tries once), and why not.
bool runtime_available();
std::string runtime_status();

}  // namespace phillip_ai
