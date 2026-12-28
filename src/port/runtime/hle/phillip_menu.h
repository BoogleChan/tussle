// Who plays a CPU, for Native's character select (docs/phillip-on-the-select-2026-12-21.md): Phillip's AIs, the ports'
// choices, downloads. MuHostApi::phillip. The AIs' list and files (phillip_models.h) are read on a thread of its own, so
// the game never waits for a disk or the network.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <functional>
#include <string>

namespace phillip_menu {
// MuHostApi::phillip (abi/mu_host.h: the ops MU_PHILLIP_*).
int32_t call(int32_t op, int32_t a, int32_t b, void* io);
// What keeps a port's choice, on the game's thread: the model ("" Melee's CPU, a preset, "*" Auto) and the player.
void set_save(std::function<void(int port, const std::string& model, const std::string& name)> save);
// Runs a job on the list's thread, after those already there (writing the settings file).
void post(std::function<void()> job);
// The lobby room the select shows (source_host.cpp fills it on the game's thread each frame): its CPUs' AIs stand in for
// this PC's settings, and the window's choice goes to `set`.
struct RoomPort { std::string ai, like; bool may = false, mine = false; int pct = 0; };
struct RoomView {
  bool on = false;
  RoomPort port[4];
  void (*set)(int port, const std::string& ai, const std::string& like) = nullptr;
};
void set_room(const RoomView& room);
// Who plays the CPUs of the matches from here on, when the game said so (MU_PHILLIP_MATCH) and not the settings: a choice
// a port. False: the settings do. The game's thread.
bool match_ai(std::string ai[4], int* pad = nullptr);
// How far the AI is that `ai` wants for a fighter against a foe (external ids, foe -1 none yet), for a Phillip this PC
// runs in a room: 100 he can play, 0-99 not here yet (its download is started), -1 it can't be had. Any thread but the
// game's.
int room_ai(const std::string& ai, int fighter, int foe);

}  // namespace phillip_menu
