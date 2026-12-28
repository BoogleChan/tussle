// Cosmetics > Audio: any song file a player adds, into sound (wav_file.h's Sound). WAV and HPS are read by our own code
// (wav_file.h, hps_file.h); MP3, FLAC and Ogg Vorbis by third_party/dr_libs and third_party/stb, in pieces, so a file
// that lies about its length never makes the program ask for more memory than 20 minutes of sound.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <string>
#include "wav_file.h"

namespace cosmetics_audio::sound {

enum class Kind { Unknown, Wav, Mp3, Flac, Ogg, Hps, Brstm, Bcstm, Bfstm, Nus3audio, Lopus };   // the last two: the Switch's Opus songs (opus_file.h)
Kind kind_of(const uint8_t* bytes, size_t size);   // by the file's first bytes, never its name
const char* name_of(Kind kind);

// The loop an OGG or a FLAC carries in its comments, as music made for games does: LOOPSTART with LOOPLENGTH or
// LOOPEND, in the file's samples (RPG Maker's tags, which vgmstream and most loop tools read and write). The names are
// taken in any case and with or without '_' ("loop_start"); a value that is not a whole number is passed over. With a
// start alone the loop runs to the song's end; with a length and an end, the length is taken.
struct LoopTags {
  bool has_start = false, has_length = false, has_end = false;
  uint64_t start = 0, length = 0, end = 0;
  void take(const char* text, size_t size);   // one comment, "NAME=value"
  void apply(wav::Sound& sound) const;        // onto the decoded sound; leaves it without a loop if the tags make none
};
// A FLAC's comments, found by walking its metadata blocks. Every length is checked against the file.
void flac_tags(const uint8_t* bytes, size_t size, LoopTags& out);

// False, with the reason, for anything that is not a song this reads. An HPS file's loop comes with it, a BRSTM's,
// BCSTM's or BFSTM's (brstm_file.h), a WAV's, and an OGG's or a FLAC's (LoopTags) too.
bool read(const uint8_t* bytes, size_t size, wav::Sound& out, std::string* why = nullptr);

}  // namespace cosmetics_audio::sound
