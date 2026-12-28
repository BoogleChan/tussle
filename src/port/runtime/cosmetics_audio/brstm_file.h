// Cosmetics > Audio: a BRSTM file (the Wii's stream format: Brawl's songs, and most custom music made for Smash) into
// sound, with its loop. Read from bytes that may be anyone's: every offset and count is checked, nothing is read outside
// them. Pure: bytes in, samples out.
//
// The layout (big-endian), as this reads it:
//   0x00  "RSTM", u16 0xFEFF, u16 version, u32 file size, u16 header size, u16 chunks,
//         u32 HEAD offset, u32 HEAD size, u32 ADPC offset, u32 ADPC size, u32 DATA offset, u32 DATA size
//   HEAD  "HEAD", u32 size, then three references (u32 0x01000000, u32 offset from HEAD + 8): the stream's
//         description, its tracks, its channels.
//   The stream: u8 codec (0: 8-bit, 1: 16-bit, 2: DSP ADPCM), u8 loops, u8 channels, u8, u16 rate, u16,
//         u32 loop start (samples), u32 samples in all, u32 where the sound starts in the file, u32 blocks,
//         u32 bytes a block (one channel), u32 samples a block, u32 the last block's bytes, u32 its samples,
//         u32 its bytes with padding.
//   The channels: u8 count, 3 bytes, then a reference each to a reference to: 16 s16 coefficients, u16 gain,
//         u16 first frame header, s16 history 1, s16 history 2 (and the loop's, not needed here).
//   The sound: block after block, each holding every channel's part in turn. ADPCM is the same 8-byte frames of 14
//         samples as the game's own songs (hps_file.h), one unbroken run a channel.
//
// BCSTM (the 3DS's, "CSTM") and BFSTM (the Wii U's and the Switch's, "FSTM") hold the same sound in the same blocks
// behind a different description, read here too (is_cstm, read_cstm). Little-endian, or big-endian for the Wii U,
// told by the mark at 0x04 (bytes FF FE: little):
//   0x00  "CSTM" or "FSTM", u16 0xFEFF, u16 header size, u32 version, u32 file size, u16 sections, u16,
//         then a section each: u16 id (0x4000 INFO, 0x4001 SEEK, 0x4002 DATA), u16, u32 offset, u32 size
//   INFO  "INFO", u32 size, then three references (u16 kind, u16, u32 offset from INFO + 8): the stream's
//         description, its tracks, its channels.
//   The stream: u8 codec (as above; 3, IMA ADPCM, is not read), u8 loops, u8 channels, u8, u32 rate,
//         u32 loop start, u32 samples in all, u32 blocks, u32 bytes a block, u32 samples a block,
//         u32 the last block's bytes, u32 its samples, u32 its bytes with padding.
//   The channels: u32 count, then a reference each (offset from the table) to a reference (offset from itself)
//         to: 16 s16 coefficients, u16 first frame header, s16 history 1, s16 history 2.
//   The sound: at DATA + 0x20, in blocks as above. 16-bit sound is in the file's byte order.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <string>
#include "wav_file.h"

namespace cosmetics_audio::brstm {

bool is(const uint8_t* bytes, size_t size);
// False, with the reason, for anything that is not a BRSTM this reads. One channel plays on both sides; of more than two
// (a song with several tracks) the first two are taken.
bool read(const uint8_t* bytes, size_t size, wav::Sound& out, std::string* why = nullptr);

// The same for a BCSTM or a BFSTM. is_cstm gives 0 (neither), 'C' or 'F'.
int is_cstm(const uint8_t* bytes, size_t size);
bool read_cstm(const uint8_t* bytes, size_t size, wav::Sound& out, std::string* why = nullptr);

}  // namespace cosmetics_audio::brstm
