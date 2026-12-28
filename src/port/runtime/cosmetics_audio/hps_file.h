// Cosmetics > Audio (docs/cosmetics-audio-2026-12-22.md): the game's song format, HPS (a DSP-ADPCM stream in blocks, with
// a loop), read from bytes that may be anyone's and written from plain samples. Pure: no host, no game, no files.
//
// The layout, taken from the disc's own 98 songs (tests/hps_file_test.cpp reads and writes every one of them back byte
// for byte):
//   0x00  " HALPST\0", u32 rate, u32 channels (2)
//   0x10  per channel, 0x38 bytes: u32 largest block length, u32 2, u32 last nibble of the song, u32 2,
//         16 s16 coefficients (8 pairs), u16 gain (0), u16 first frame's header, s16 history 1, s16 history 2 (0, 0)
//   0x80  blocks, one after another: u32 data length (both channels, each half a whole number of 0x20 bytes),
//         u32 last nibble of the block for one channel, u32 the next block's offset (the last block's: the block the
//         song loops back to, or 0xFFFFFFFF), then per channel u16 first frame's header, s16 history 1, s16 history 2,
//         u16 0; 4 bytes of 0; the left channel's frames, then the right's.
//   A frame is 8 bytes, 16 nibbles: 2 of header (coefficient pair, scale), 14 samples.
// So a loop can only go back to where a block starts.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace cosmetics_audio::hps {

inline constexpr size_t kNoLoop = SIZE_MAX;
inline constexpr uint32_t kBlockBytes = 0x10000;        // a full block's data, both channels
inline constexpr uint32_t kFrameSamples = 14;
inline constexpr size_t kMaxBytes = 64u * 1024 * 1024;   // a song file larger than this is refused (the disc's largest: 7.5 MB)
inline constexpr size_t kMaxSamples = 32000u * 60 * 20;  // 20 minutes at 32 kHz

// Plain sound: two channels of the same length.
struct Pcm {
  uint32_t rate = 32000;
  std::vector<int16_t> left, right;
  size_t loop_start = kNoLoop;   // the sample the song goes back to when it reaches its end
  size_t size() const { return left.size(); }
};

struct Block {
  uint32_t samples = 0;          // per channel
  uint16_t header[2] = {};       // each channel's first frame header, as the block's state has it
  int16_t hist1[2] = {}, hist2[2] = {};
  std::vector<uint8_t> data[2];  // whole frames, padded to 0x20 bytes
};
struct File {
  uint32_t rate = 32000;
  int16_t coef[2][16] = {};
  std::vector<Block> blocks;
  int loop_block = -1;           // the block the last one points back at
  uint32_t largest = kBlockBytes;   // the header's "largest block" (0x10000 on the disc, whatever the blocks are)
};

// False, with the reason, for anything that is not a well-formed two-channel HPS file. Never reads outside the bytes.
bool parse(const uint8_t* bytes, size_t size, File& out, std::string* why = nullptr);
std::vector<uint8_t> write(const File& file);
Pcm decode(const File& file);

// Plain sound into a file. A loop start is moved to the next multiple of 56 samples by putting up to 55 samples of
// silence in front of the song (under 2 ms), so that it falls where a block can start; `lead` is how many were added.
// progress: 0 to 1, may be empty; returning false from it stops (an empty File comes back).
File encode(const Pcm& pcm, size_t* lead = nullptr, const std::function<bool(double)>& progress = {});

// One channel of plain sound as DSP ADPCM frames (8 bytes for 14 samples; the last frame padded with silence), with
// the coefficients chosen for it, starting from a silent history. For a sound effect's sample (sfx.h).
void encode_mono(const std::vector<int16_t>& sound, int16_t coef[16], std::vector<uint8_t>& frames);

}  // namespace cosmetics_audio::hps
