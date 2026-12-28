// Cosmetics, module store: the player's skins on this PC, and which of them are in use. One small file a skin
// (cosmetics/<id>.json beside settings.ini: only colours, skin.h) and cosmetics/in_use.json.
// The menu writes it, the match reads it (runtime/cosmetics/match.h); any thread.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "skin.h"

namespace cosmetics::store {

constexpr size_t kMost = 1000;                       // skins in the folder

void open(const std::string& folder);                // UTF-8; reads what is there. Again: the folder read again
std::vector<Skin> list(bool stage, int subject);     // by name; every costume's
int count(bool stage, int subject);
bool find(const std::string& id, Skin& out);
bool save(const Skin& s);                            // a new one or a changed one; false when it could not be written
bool remove(const std::string& id);                  // and out of use
// The skin in use on a costume (a stage: costume 0); empty: the game's own look. An added costume (Skin::slot) is a place
// of its own: slot_place(slot) for `costume`.
constexpr int slot_place(int slot) { return 100 + slot; }
constexpr int place_of(const Skin& s) { return s.stage ? 0 : s.slot ? slot_place(s.slot) : s.costume; }
int free_slot(int subject);                          // the lowest added costume no skin of the fighter's takes; 0: all are taken
std::string in_use(bool stage, int subject, int costume);
bool use(bool stage, int subject, int costume, const std::string& id);
bool skin_in_use(bool stage, int subject, int costume, Skin& out);
std::vector<Skin> all_in_use(bool stage);
void on_change(std::function<void()> f);              // called after each of those, and after open, on its thread
uint64_t generation();                               // changes with every save, removal and use
std::string new_id();
std::string free_name(bool stage, int subject);      // "Skin 1"...: one no skin of the subject has

}  // namespace cosmetics::store
