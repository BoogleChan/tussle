// Cosmetics > Audio: the Switch's Opus songs into sound, with their loop: Smash Ultimate's .nus3audio and .lopus, and
// the plain Switch Opus stream inside them. Read from bytes that may be anyone's: every offset and count is checked.
// The Opus packets themselves are decoded by libopus (third_party/opus, BSD).
//
// The layouts, as this reads them:
//   .nus3audio  "NUS3", u32 size, "AUDIINDX", u32 4, u32 count, then parts, each a 4-letter name, a u32 size and its
//               bytes (all little-endian): "ADOF" holds, for each sound, u32 where it is in the file and u32 its
//               size. The first sound is read. It is a .lopus ("OPUS"); an "IDSP" one is not read.
//   .lopus      "OPUS", u32, then big-endian: u32 samples in all (0x08), u32 channels, u32 rate, u32 loop start
//               (0x14), u32 loop end (0x18; 0: no loop), u32, u32 where the Switch's stream starts (0x20).
//   The stream  little-endian: u32 0x80000001, u32 size, u8 version, u8 channels, u16 frame size, u32 rate,
//               u32 where the sound is from here (0x10), u32, u32 (not 0: several streams, more than two channels:
//               not read), s16 samples to skip at the start (0x1C). The sound: u32 0x80000004, u32 its size, then
//               packet after packet: u32 size and u32 the decoder's state (both big-endian), and an Opus packet.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <string>
#include "wav_file.h"

namespace cosmetics_audio::opus_file {

enum What { kNone = 0, kNus3audio = 1, kLopus = 2, kStream = 3 };
What is(const uint8_t* bytes, size_t size);
// False, with the reason, for anything that is not one of these this reads. One channel plays on both sides.
bool read(const uint8_t* bytes, size_t size, wav::Sound& out, std::string* why = nullptr);

}  // namespace cosmetics_audio::opus_file
