// Cosmetics > Audio: a WAV file from a player's PC into the plain sound hps_file.h writes as a song. Reads PCM of 8, 16,
// 24 and 32 bits and 32-bit float, one or two channels (more: the first two), any rate from 8 to 192 kHz, and the
// file's own loop mark (its "smpl" chunk) when it has one. Brings it to the game's 32 kHz with the port's own
// band-limited resampler (host/audio_sinc.h). Pure: bytes in, samples out.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <functional>
#include <string>
#include "hps_file.h"

namespace cosmetics_audio::wav {

inline constexpr uint32_t kGameRate = 32000;

struct Sound {
  uint32_t rate = 0;                 // as the file has it
  std::vector<float> left, right;    // -1 to 1
  size_t loop_start = hps::kNoLoop, loop_end = hps::kNoLoop;   // in the file's samples, when it carries a loop
};

// False, with the reason, for anything that is not a WAV this reads. Never reads outside the bytes.
bool read(const uint8_t* bytes, size_t size, Sound& out, std::string* why = nullptr);

// To the game's rate and 16 bits. `gain` multiplies the sound first (levelling); what would clip is limited to full
// scale. A loop mark moves with the rate. `cut_end`: the song stops at the loop's end, when the file has one.
// progress: 0 to 1, may be empty; returning false stops (an empty Pcm comes back).
hps::Pcm to_game(const Sound& sound, double gain = 1.0, bool cut_end = true, const std::function<bool(double)>& progress = {});

}  // namespace cosmetics_audio::wav
