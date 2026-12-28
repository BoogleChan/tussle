// Melee's own menu sounds, read from the player's disc: the game's menu sound table (main.dol), the
// sound scripts (smash2.sem) and the common sound bank (main.ssm, DSP ADPCM).
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <functional>
#include <vector>

namespace launcher {

enum MenuSound { kSoundMove = 0, kSoundSelect = 1, kSoundBack = 2, kSoundError = 3, kSoundPhoto = 4, kMenuSoundCount = 5 };

struct SoundClip {
  std::vector<int16_t> stereo;   // interleaved left, right
  uint32_t rate = 0;
  float gain = 1.0f;             // the sound script's volume
  explicit operator bool() const { return !stereo.empty() && rate; }
};

// Decodes one DSP ADPCM channel of a .ssm sound bank. `data` is the bank's sample data.
std::vector<int16_t> decode_dsp_adpcm(const uint8_t* data, size_t size, uint32_t start_nibble, uint32_t end_nibble,
                                      const int16_t coefs[16], int16_t hist1, int16_t hist2);

// Reads the menu sounds the game itself plays (lbAudioAx_80024030: back 0, select 1, move 2, error 3,
// Camera Mode's picture taken 6). False when the disc's files are not as expected; the clips found are kept.
bool load_menu_sounds(const std::function<bool(const char* name, std::vector<uint8_t>& out)>& disc_file,
                      const std::function<bool(uint32_t address, void* dst, uint32_t size)>& dol_read,
                      SoundClip out[kMenuSoundCount]);

}  // namespace launcher
