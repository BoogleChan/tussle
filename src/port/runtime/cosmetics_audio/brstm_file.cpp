// A BRSTM, BCSTM or BFSTM file into sound (brstm_file.h).
// SPDX-License-Identifier: GPL-2.0-or-later
#include "brstm_file.h"

#include <algorithm>
#include <cstring>

namespace cosmetics_audio::brstm {
namespace {
struct Bytes {
  const uint8_t* d;
  size_t size;
  bool little = false;
  bool has(uint64_t at, uint64_t n) const { return at <= size && n <= size - at; }
  uint32_t u32(size_t at) const {
    return little ? ((uint32_t)d[at + 3] << 24) | ((uint32_t)d[at + 2] << 16) | ((uint32_t)d[at + 1] << 8) | d[at]
                  : ((uint32_t)d[at] << 24) | ((uint32_t)d[at + 1] << 16) | ((uint32_t)d[at + 2] << 8) | d[at + 3];
  }
  uint16_t u16(size_t at) const { return little ? (uint16_t)((d[at + 1] << 8) | d[at]) : (uint16_t)((d[at] << 8) | d[at + 1]); }
  int16_t s16(size_t at) const { return (int16_t)u16(at); }
};

// What every one of these files says about its sound, however its description is laid out.
struct Stream {
  const char* name = "";   // for the reasons: "BRSTM"
  uint8_t codec = 0, loops = 0;
  uint32_t channels = 0, rate = 0, loop_start = 0, total = 0;
  uint64_t data = 0;
  uint32_t blocks = 0, block_bytes = 0, block_samples = 0, last_bytes = 0, last_samples = 0, last_padded = 0;
  int16_t coef[2][16] = {};
  int hist1[2] = {}, hist2[2] = {};
};
bool fail(std::string* why, const Stream& s, const char* text) { if (why) *why = std::string("the ") + s.name + text; return false; }

// How many samples `bytes` of a block hold. An ADPCM frame is 8 bytes for 14 samples, and a block's last frame may be
// cut to the bytes its samples need: real files give the last block's size to the byte.
uint64_t holds(const Stream& s, uint64_t bytes) {
  if (s.codec == 1) return bytes / 2;
  if (s.codec != 2) return bytes;
  const uint64_t rest = bytes % 8;
  return bytes / 8 * 14 + (rest > 1 ? (rest - 1) * 2 : 0);
}

// The description's numbers, before anything is read by them.
bool check(const Bytes& b, const Stream& s, std::string* why) {
  if (s.codec > 2) return fail(why, s, "'s sound is of a kind this does not read");
  if (s.channels < 1 || s.channels > 16) return fail(why, s, "'s channels are out of range");
  if (s.rate < 8000 || s.rate > 192000) return fail(why, s, "'s rate is out of range");
  if (s.total == 0) return fail(why, s, " has no sound in it");
  if ((uint64_t)s.total > (uint64_t)((double)hps::kMaxSamples / wav::kGameRate * s.rate)) { if (why) *why = "too long (20 minutes at most)"; return false; }
  // What a block must be for its samples to be in it, and the blocks for the song's samples.
  if (s.blocks == 0 || s.block_bytes == 0 || s.block_samples == 0 || s.block_bytes > (1u << 24) || s.block_samples > (1u << 26)) return fail(why, s, "'s blocks are out of range");
  if ((uint64_t)s.block_samples > holds(s, s.block_bytes)) return fail(why, s, "'s blocks are too small for their samples");
  if ((uint64_t)s.last_samples > holds(s, s.last_bytes) || s.last_padded < s.last_bytes) return fail(why, s, "'s last block is too small for its samples");
  if ((uint64_t)(s.blocks - 1) * s.block_samples + s.last_samples < s.total) return fail(why, s, "'s blocks hold less than it says");
  const uint64_t need = (uint64_t)(s.blocks - 1) * s.block_bytes * s.channels + (uint64_t)s.last_padded * (s.channels - 1) + s.last_bytes;
  if (!b.has(s.data, need)) return fail(why, s, "'s sound is cut short");
  return true;
}

// The sound out of its blocks. check() has passed and, for ADPCM, the first two channels' coefficients are in.
void decode(const Bytes& b, Stream& s, wav::Sound& out) {
  const uint32_t take = std::min<uint32_t>(s.channels, 2);
  out.rate = s.rate;
  out.left.resize(s.total);
  out.right.resize(s.total);
  for (uint32_t ch = 0; ch < take; ++ch) {
    std::vector<float>& to = ch ? out.right : out.left;
    size_t made = 0;
    for (uint32_t k = 0; k < s.blocks && made < s.total; ++k) {
      const bool last = k + 1 == s.blocks;
      const size_t at = (size_t)s.data + (size_t)k * s.block_bytes * s.channels + (size_t)ch * (last ? s.last_padded : s.block_bytes);
      const size_t want = std::min<size_t>(last ? s.last_samples : s.block_samples, s.total - made);
      const uint8_t* p = b.d + at;
      if (s.codec == 2) {
        for (size_t n0 = 0; n0 < want; n0 += 14, p += 8) {
          const int pair = (p[0] >> 4) & 7, scale = 1 << (p[0] & 15);
          const int c1 = s.coef[ch][pair * 2], c2 = s.coef[ch][pair * 2 + 1];
          for (size_t n = 0; n < 14 && n0 + n < want; ++n) {
            int nib = n & 1 ? p[1 + n / 2] & 15 : p[1 + n / 2] >> 4;
            if (nib >= 8) nib -= 16;
            const long long v = ((long long)nib * scale * 2048 + 1024 + (long long)c1 * s.hist1[ch] + (long long)c2 * s.hist2[ch]) >> 11;
            const int sample = (int)std::clamp<long long>(v, -32768, 32767);
            s.hist2[ch] = s.hist1[ch];
            s.hist1[ch] = sample;
            to[made + n0 + n] = (float)sample / 32768.0f;
          }
        }
      } else if (s.codec == 1) {
        for (size_t n = 0; n < want; ++n) to[made + n] = (float)b.s16((size_t)(p - b.d) + n * 2) / 32768.0f;
      } else {
        for (size_t n = 0; n < want; ++n) to[made + n] = (float)(int8_t)p[n] / 128.0f;
      }
      made += want;
    }
  }
  if (take == 1) out.right = out.left;
  if (s.loops && s.loop_start < s.total) { out.loop_start = s.loop_start; out.loop_end = s.total; }
}
}  // namespace

bool is(const uint8_t* bytes, size_t size) { return bytes && size >= 8 && std::memcmp(bytes, "RSTM", 4) == 0 && bytes[4] == 0xFE && bytes[5] == 0xFF; }

bool read(const uint8_t* bytes, size_t size, wav::Sound& out, std::string* why) {
  out = wav::Sound{};
  const Bytes b{bytes, size};
  Stream s;
  s.name = "BRSTM";
  if (!is(bytes, size) || !b.has(0, 0x28)) { if (why) *why = "not a BRSTM file"; return false; }
  const uint64_t head = b.u32(0x10);
  if (!b.has(head, 0x20) || std::memcmp(bytes + head, "HEAD", 4) != 0) return fail(why, s, "'s description is missing");
  const uint64_t base = head + 8;
  const uint64_t info = base + b.u32((size_t)head + 0x0C), chans = base + b.u32((size_t)head + 0x1C);
  if (!b.has(info, 0x28) || !b.has(chans, 4)) return fail(why, s, "'s description is cut short");
  const size_t i = (size_t)info;
  s.codec = bytes[i]; s.loops = bytes[i + 1];
  s.channels = bytes[i + 2]; s.rate = b.u16(i + 4);
  s.loop_start = b.u32(i + 8); s.total = b.u32(i + 0x0C);
  s.data = b.u32(i + 0x10);
  s.blocks = b.u32(i + 0x14); s.block_bytes = b.u32(i + 0x18); s.block_samples = b.u32(i + 0x1C);
  s.last_bytes = b.u32(i + 0x20); s.last_samples = b.u32(i + 0x24); s.last_padded = b.has(info, 0x2C) ? b.u32(i + 0x28) : s.last_bytes;
  if (!check(b, s, why)) return false;
  // Each channel's coefficients and starting history (ADPCM).
  if (s.codec == 2) {
    if (bytes[(size_t)chans] < s.channels || !b.has(chans + 4, (uint64_t)s.channels * 8)) return fail(why, s, "'s channels are cut short");
    for (uint32_t ch = 0; ch < std::min<uint32_t>(s.channels, 2); ++ch) {
      const uint64_t ref = base + b.u32((size_t)chans + 4 + ch * 8 + 4);
      if (!b.has(ref, 8)) return fail(why, s, " is missing a channel");
      const uint64_t adpcm = base + b.u32((size_t)ref + 4);
      if (!b.has(adpcm, 0x28)) return fail(why, s, "'s channels are cut short");
      for (int k = 0; k < 16; ++k) s.coef[ch][k] = b.s16((size_t)adpcm + (size_t)k * 2);
      s.hist1[ch] = b.s16((size_t)adpcm + 0x24);
      s.hist2[ch] = b.s16((size_t)adpcm + 0x26);
    }
  }
  decode(b, s, out);
  return true;
}

int is_cstm(const uint8_t* d, size_t size) {
  if (!d || size < 8 || std::memcmp(d + 1, "STM", 3) != 0 || (d[0] != 'C' && d[0] != 'F')) return 0;
  if (!((d[4] == 0xFF && d[5] == 0xFE) || (d[4] == 0xFE && d[5] == 0xFF))) return 0;
  return d[0];
}

bool read_cstm(const uint8_t* bytes, size_t size, wav::Sound& out, std::string* why) {
  out = wav::Sound{};
  const int which = is_cstm(bytes, size);
  Stream s;
  s.name = which == 'F' ? "BFSTM" : "BCSTM";
  if (!which || size < 0x14) { if (why) *why = "not a BCSTM or BFSTM file"; return false; }
  const Bytes b{bytes, size, bytes[4] == 0xFF};
  // The sections: where the description and the sound are.
  uint64_t info = 0, data = 0;
  const uint32_t sections = std::min<uint32_t>(b.u16(0x10), 16);
  for (uint32_t k = 0; k < sections && b.has(0x14 + (uint64_t)k * 12, 12); ++k) {
    const size_t e = 0x14 + (size_t)k * 12;
    if (b.u16(e) == 0x4000 && !info) info = b.u32(e + 4);
    if (b.u16(e) == 0x4002 && !data) data = b.u32(e + 4);
  }
  if (!info || !b.has(info, 0x20) || std::memcmp(bytes + info, "INFO", 4) != 0) return fail(why, s, "'s description is missing");
  if (!data || !b.has(data, 0x20) || std::memcmp(bytes + data, "DATA", 4) != 0) return fail(why, s, "'s sound is missing");
  const uint64_t base = info + 8;
  const uint64_t stream = base + b.u32((size_t)info + 0x0C), chans = base + b.u32((size_t)info + 0x1C);
  if (!b.has(stream, 0x28) || !b.has(chans, 4)) return fail(why, s, "'s description is cut short");
  const size_t i = (size_t)stream;
  s.codec = bytes[i]; s.loops = bytes[i + 1];
  s.channels = bytes[i + 2]; s.rate = b.u32(i + 4);
  s.loop_start = b.u32(i + 8); s.total = b.u32(i + 0x0C);
  s.blocks = b.u32(i + 0x10); s.block_bytes = b.u32(i + 0x14); s.block_samples = b.u32(i + 0x18);
  s.last_bytes = b.u32(i + 0x1C); s.last_samples = b.u32(i + 0x20); s.last_padded = b.u32(i + 0x24);
  s.data = data + 0x20;
  if (s.codec == 3) return fail(why, s, "'s sound is IMA ADPCM, which this does not read");
  if (!check(b, s, why)) return false;
  if (s.codec == 2) {
    if (b.u32((size_t)chans) < s.channels || !b.has(chans + 4, (uint64_t)s.channels * 8)) return fail(why, s, "'s channels are cut short");
    for (uint32_t ch = 0; ch < std::min<uint32_t>(s.channels, 2); ++ch) {
      const uint64_t ref = chans + b.u32((size_t)chans + 4 + ch * 8 + 4);
      if (!b.has(ref, 8)) return fail(why, s, " is missing a channel");
      const uint64_t adpcm = ref + b.u32((size_t)ref + 4);
      if (!b.has(adpcm, 0x26)) return fail(why, s, "'s channels are cut short");
      for (int k = 0; k < 16; ++k) s.coef[ch][k] = b.s16((size_t)adpcm + (size_t)k * 2);
      s.hist1[ch] = b.s16((size_t)adpcm + 0x22);
      s.hist2[ch] = b.s16((size_t)adpcm + 0x24);
    }
  }
  decode(b, s, out);
  return true;
}

}  // namespace cosmetics_audio::brstm
