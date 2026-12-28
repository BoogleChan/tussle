// Cosmetics on both engines: where the program and its engines meet runtime/cosmetics/match.h
// (docs/cosmetics-2026-12-22.md). Native reports its files through MuHostApi::cosmetics (shim/mu_cosmetics.c, source_host.cpp); the Recomp's
// two loading functions are replaced by `install`.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "match.h"

namespace cosmetics_host {

// The player's skins from <folder>/cosmetics, and the match's side of them. Once, when the disc is open.
void start(const std::string& folder);
// Cosmetics > Audio > Sound effects: the player's sounds laid over the disc's banks again (after one changed).
void sfx_apply();
// A file of the disc as the disc has it, by its path: for the Sound effects pages (sfx::Read).
bool disc_plain(const std::string& path, std::vector<uint8_t>& out);
// The recomp's hooks. After start, before the game runs.
void install();
// Whose skin a port's fighter wears in the match that began last (begin_match, or its stage), and at a door of the select.
void begin_match();
cosmetics::match::Wearer wearer(int port);
cosmetics::match::Wearer select_wearer(int port);
// The match is played with other PCs: an added costume has neutral's skeleton then, as the others play it.
bool online();
// The room's match is about to be watched, or that is over: its players wear their skins as in the match itself, by the
// room as it is now (it may move on while the match is still watched).
void watching(bool on);
// How a fighter of the room's match (`port` the match's own; a stage: -1) looks in a model drawn outside the game: false,
// the disc's. `subject`: Skin::subject, `kind` the internal one. An added costume becomes the one it is made on; `paint`
// recolours one of the disc's files, whole.
bool room_look(int port, int subject, int kind, int& costume, std::function<void(const char* name, std::vector<uint8_t>& bytes)>& paint);
// The portrait of whoever sits at a port of the room, as its select shows it, for the waiting screen of someone who
// watches. 0: the disc's, in `costume` (an added one becomes the one it is made on); 1: `key`'s, as before; 2: a new one in
// `texels` (136x188, RGB5A3), its `key` with it. `match`: a port of the match watched last, by its own players.
int room_portrait(bool match, int port, int character, int& costume, uint64_t& key, std::vector<uint8_t>& texels);
// The character select's Smash 64 style (shim/mu_css64.c): one of a fighter's two files, whole, with the skin on it that
// `port`'s player wears there: `file` names a costume of theirs, `own` asks for the fighter's own data instead. Read and
// painted on a thread of its own: -1 until it is there, 0 when it can't be had, else its size, copied to `to` if that
// is given and `room` is enough. Asked for a fighter for the first time, their animations are read ahead too.
int model_file(int port, const std::string& file, int kind, int costume, int slot, bool own, void* to, uint32_t room);
// Changes with every skin that changes, this player's or another's in the room: the models are asked for again then.
int model_stamp();
// Whether what plays now is a recording of someone's match (a replay): no skins in it, but in a match being watched.
void set_playback(bool (*playing)());
// Whether the player is in Training CE by themselves from a lobby: every door of its select is theirs then.
void set_practising(bool (*practising)());
// Settings: other players' skins in a lobby's rooms (else only this player's own).
void set_show_others(bool on);
bool show_others();

}  // namespace cosmetics_host
