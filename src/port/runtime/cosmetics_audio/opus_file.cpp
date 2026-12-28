// The Switch's Opus songs into sound (opus_file.h).
// SPDX-License-Identifier: GPL-2.0-or-later
#include "opus_file.h"

#include <algorithm>
#include <cstring>
#include <vector>

#include "hps_file.h"
#include "opus/include/opus.h"

namespace cosmetics_audio::opus_file {
namespace {
struct Bytes {
  const uint8_t* d;
  size_t size;
  bool has(uint64_t at, uint64_t n) const { return at <= size && n <= size - at; }
  uint32_t le32(size_t at) const { return ((uint32_t)d[at + 3] << 24) | ((uint32_t)d[at + 2] << 16) | ((uint32_t)d[at + 1] << 8) | d[at]; }
  uint32_t be32(size_t at) const { return ((uint32_t)d[at] << 24) | ((uint32_t)d[at + 1] << 16) | ((uint32_t)d[at + 2] << 8) | d[at + 3]; }
  int16_t le16s(size_t at) const { return (int16_t)((d[at + 1] << 8) | d[at]); }
};
bool fail(std::string* why, const char* text) { if (why) *why = text; return false; }

// What a .lopus says before its stream: 0 where it says nothing.
struct Said { uint32_t samples = 0, loop_start = 0, loop_end = 0; };

// The Switch's stream at `at`.
bool read_stream(const Bytes& b, uint64_t at, const Said& said, wav::Sound& out, std::string* why) {
  if (!b.has(at, 0x28) || b.le32((size_t)at) != 0x80000001u) return fail(why, "the Opus song's description is missing");
  const size_t h = (size_t)at;
  const int channels = b.d[h + 0x09];
  uint32_t rate = b.le32(h + 0x0C);
  const uint64_t data = at + b.le32(h + 0x10);
  const int skip = std::max(0, (int)b.le16s(h + 0x1C));
  if (b.le32(h + 0x18) != 0 || channels > 2) return fail(why, "the Opus song has more than two channels, which this does not read");
  if (channels < 1) return fail(why, "the Opus song's channels are out of range");
  if (rate != 8000 && rate != 12000 && rate != 16000 && rate != 24000 && rate != 48000) rate = 48000;   // Opus's own rates
  if (!b.has(data, 8) || b.le32((size_t)data) != 0x80000004u) return fail(why, "the Opus song's sound is missing");
  const uint64_t end = std::min<uint64_t>(b.size, data + 8 + b.le32((size_t)data + 4));
  const uint64_t most = (uint64_t)((double)hps::kMaxSamples / wav::kGameRate * rate);   // 20 minutes
  if (said.samples > most) return fail(why, "too long (20 minutes at most)");

  int error = 0;
  OpusDecoder* dec = opus_decoder_create((opus_int32)rate, channels, &error);
  if (!dec || error != OPUS_OK) { if (dec) opus_decoder_destroy(dec); return fail(why, "the Opus decoder could not start"); }
  constexpr int kMostFrame = 5760;   // 120 ms at 48 kHz: the longest an Opus packet holds
  std::vector<float> pcm((size_t)kMostFrame * 2);
  out.rate = rate;
  bool long_song = false;
  int packets = 0, bad = 0;
  uint64_t p = data + 8;
  while (p + 8 <= end) {
    const uint32_t n = b.be32((size_t)p);
    if (n == 0 || n > end - p - 8) break;   // the end, or a packet cut short
    const int got = opus_decode_float(dec, b.d + p + 8, (opus_int32)n, pcm.data(), kMostFrame, 0);
    p += 8 + (uint64_t)n;
    ++packets;
    if (got < 0) { if (++bad > 8 && bad * 4 > packets) break; continue; }   // a damaged packet is left out; mostly damaged: stop
    if (out.left.size() + (size_t)got > most + (uint64_t)skip) { long_song = true; break; }
    for (int i = 0; i < got; ++i) {
      out.left.push_back(pcm[(size_t)i * channels]);
      out.right.push_back(pcm[(size_t)i * channels + (channels > 1 ? 1 : 0)]);
    }
  }
  opus_decoder_destroy(dec);
  if (long_song) { out = wav::Sound{}; return fail(why, "too long (20 minutes at most)"); }
  // The decoder's own lead-in comes off the front; a .lopus says how many samples the song has.
  const size_t lead = std::min<size_t>((size_t)skip, out.left.size());
  out.left.erase(out.left.begin(), out.left.begin() + (ptrdiff_t)lead);
  out.right.erase(out.right.begin(), out.right.begin() + (ptrdiff_t)lead);
  if (said.samples && out.left.size() > said.samples) { out.left.resize(said.samples); out.right.resize(said.samples); }
  if (out.left.empty()) { out = wav::Sound{}; return fail(why, bad ? "the Opus song's sound could not be decoded" : "the Opus song has no sound in it"); }
  if (said.loop_end > said.loop_start && said.loop_start < out.left.size()) {
    out.loop_start = said.loop_start;
    out.loop_end = std::min<uint64_t>(said.loop_end, out.left.size());
  }
  return true;
}

bool read_lopus(const Bytes& b, uint64_t at, uint64_t size, wav::Sound& out, std::string* why) {
  if (size < 0x28 || !b.has(at, size)) return fail(why, "the .lopus is cut short");
  const Bytes in{b.d + at, (size_t)size};
  Said said;
  said.samples = in.be32(0x08);
  said.loop_start = in.be32(0x14);
  said.loop_end = in.be32(0x18);
  return read_stream(in, in.be32(0x20), said, out, why);
}
}  // namespace

What is(const uint8_t* d, size_t size) {
  if (!d || size < 12) return kNone;
  if (std::memcmp(d, "NUS3", 4) == 0 && std::memcmp(d + 8, "AUDIINDX", 4) == 0) return kNus3audio;
  if (std::memcmp(d, "OPUS", 4) == 0) return kLopus;
  if (d[0] == 0x01 && d[1] == 0x00 && d[2] == 0x00 && d[3] == 0x80) return kStream;
  return kNone;
}

bool read(const uint8_t* bytes, size_t size, wav::Sound& out, std::string* why) {
  out = wav::Sound{};
  const Bytes b{bytes, size};
  switch (is(bytes, size)) {
    case kStream: return read_stream(b, 0, Said(), out, why);
    case kLopus: return read_lopus(b, 0, size, out, why);
    case kNus3audio: {
      // The parts after "AUDIINDX": the one that says where the sounds are.
      if (!b.has(0x10, 4)) return fail(why, "the .nus3audio is cut short");
      uint64_t at = 0x14 + (uint64_t)b.le32(0x10);   // past "AUDIINDX", its size and its count
      for (int parts = 0; parts < 64 && b.has(at, 8); ++parts) {
        const uint64_t n = b.le32((size_t)at + 4);
        if (std::memcmp(bytes + at, "ADOF", 4) == 0) {
          for (uint64_t k = 0; k + 8 <= n && b.has(at + 8 + k, 8); k += 8) {
            const uint64_t where = b.le32((size_t)(at + 8 + k)), bytes_n = b.le32((size_t)(at + 12 + k));
            if (bytes_n < 12 || !b.has(where, bytes_n)) continue;
            if (std::memcmp(bytes + where, "OPUS", 4) == 0) return read_lopus(b, where, bytes_n, out, why);
            if (std::memcmp(bytes + where, "IDSP", 4) == 0) return fail(why, "the .nus3audio's sound is IDSP, which this does not read");
            return fail(why, "the .nus3audio's sound is of a kind this does not read");
          }
          return fail(why, "the .nus3audio has no sound in it");
        }
        if (!b.has(at + 8, n)) break;
        at += 8 + n;
      }
      return fail(why, "the .nus3audio does not say where its sound is");
    }
    default: return fail(why, "not a Switch Opus song");
  }
}

}  // namespace cosmetics_audio::opus_file
