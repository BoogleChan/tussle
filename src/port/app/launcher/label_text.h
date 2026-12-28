// The words on the tab of the practice window (lobby_screen.cpp window_draw), in letters near those of Training mode's
// own box ("Damage", GmTrain.usd: a heavy sans serif that is only in its pictures): Windows' Arial Black. No drawing here.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace launcher {

// A line of UTF-8 text as a GX I8 picture (kLabelW x kLabelH, 8x4 tiles; the letters white). width: how much of it the
// words take, in pixels. False where there is no such font (the caller writes in the game's own then).
inline constexpr int kLabelW = 640, kLabelH = 64;
bool label_picture(const std::string& text, std::vector<uint8_t>& i8, int& width);

}  // namespace launcher
