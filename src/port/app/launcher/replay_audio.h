// What a replay sounds like on the launcher's replay page: the stage's song on the game's music player (hle/jukebox.h)
// and the match's sounds on the replay's own (hle/match_sounds.h), as Settings > "Replay sound" says. The page tells it
// every frame what it shows (heard); a frame without a word from it, and the game's own song is back.
// The disc's sound banks are read on a thread of their own the first time a match needs them.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <functional>
#include <string>

#include "launcher.h"

namespace launcher::replay_audio {
using DiscFile = std::function<bool(const char* name, std::vector<uint8_t>& out)>;
using DolRead = std::function<bool(uint32_t address, void* dst, uint32_t size)>;
// `mode`: the setting (0 music and sound, 1 sound only, 2 nothing); `english`: which voices. `disc` gets paths on the disc. Menu thread only, all of these.
void heard(const ReplayHeard& now, int mode, bool english, const DiscFile& disc, const DolRead& dol);
int length(int sound);        // how many frames one of the match's sounds lasts; 0: not known (yet)
void drawn();                 // after each of the menu's frames: silence if the page said nothing in it
void end();                   // the menu closes
}  // namespace launcher::replay_audio
