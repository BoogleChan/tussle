// Any song file into sound (sound_file.h).
// SPDX-License-Identifier: GPL-2.0-or-later
#include "sound_file.h"
#include "brstm_file.h"
#include "opus_file.h"
#include <algorithm>
#include <cmath>
#include <cstring>

#define DR_MP3_IMPLEMENTATION
#define DR_MP3_NO_STDIO
#include "dr_libs/dr_mp3.h"
#define DR_FLAC_IMPLEMENTATION
#define DR_FLAC_NO_STDIO
#include "dr_libs/dr_flac.h"
#define STB_VORBIS_NO_STDIO
#define STB_VORBIS_NO_PUSHDATA_API
#include "stb/stb_vorbis.c"
// stb_vorbis leaves short names defined that other code uses as its own.
#undef L
#undef C
#undef R

namespace cosmetics_audio::sound {
namespace {
bool fail(std::string* why, const char* text) { if (why) *why = text; return false; }
constexpr size_t kPiece = 4096;   // frames read at a time

// Takes interleaved float frames as they are decoded. False when the song has grown past 20 minutes.
struct Taker {
  wav::Sound& out;
  uint32_t channels;
  size_t limit;
  bool add(const float* frames, size_t count) {
    if (out.left.size() + count > limit) return false;
    for (size_t i = 0; i < count; ++i) {
      const float l = frames[i * channels], r = channels > 1 ? frames[i * channels + 1] : l;
      out.left.push_back(std::isfinite(l) ? std::clamp(l, -8.0f, 8.0f) : 0.0f);
      out.right.push_back(std::isfinite(r) ? std::clamp(r, -8.0f, 8.0f) : 0.0f);
    }
    return true;
  }
};
bool rate_ok(uint32_t rate, uint32_t channels) { return rate >= 8000 && rate <= 192000 && channels >= 1 && channels <= 8; }
size_t frames_limit(uint32_t rate) { return (size_t)((double)hps::kMaxSamples / wav::kGameRate * rate); }
uint32_t le32(const uint8_t* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }
}  // namespace

void LoopTags::take(const char* text, size_t size) {
  size_t eq = 0;
  while (eq < size && text[eq] != '=') ++eq;
  if (eq >= size) return;
  char name[12]; size_t n = 0;
  for (size_t i = 0; i < eq; ++i) {
    const char c = text[i];
    if (c == '_' || c == '-' || c == ' ') continue;
    if (n + 1 >= sizeof name) return;
    name[n++] = c >= 'a' && c <= 'z' ? (char)(c - 32) : c;
  }
  name[n] = 0;
  const int which = !std::strcmp(name, "LOOPSTART") ? 0 : !std::strcmp(name, "LOOPLENGTH") ? 1 : !std::strcmp(name, "LOOPEND") ? 2 : -1;
  if (which < 0) return;
  size_t a = eq + 1, b = size;
  while (a < b && text[a] == ' ') ++a;
  while (b > a && (text[b - 1] == ' ' || text[b - 1] == 0)) --b;
  if (a == b || b - a > 15) return;   // 15 digits: far past any song, and no overflow
  uint64_t v = 0;
  for (size_t i = a; i < b; ++i) { if (text[i] < '0' || text[i] > '9') return; v = v * 10 + (uint64_t)(text[i] - '0'); }
  if (which == 0) { has_start = true; start = v; }
  else if (which == 1) { has_length = true; length = v; }
  else { has_end = true; end = v; }
}

void LoopTags::apply(wav::Sound& s) const {
  const uint64_t frames = s.left.size();
  if (!has_start || start >= frames) return;
  uint64_t to = has_length ? start + length : has_end ? end : frames;
  if (to <= start) return;
  s.loop_start = (size_t)start;
  s.loop_end = (size_t)std::min(to, frames);
}

void flac_tags(const uint8_t* d, size_t size, LoopTags& out) {
  if (!d || size < 8 || std::memcmp(d, "fLaC", 4) != 0) return;
  size_t at = 4;
  while (at + 4 <= size) {
    const bool last = (d[at] & 0x80) != 0;
    const int type = d[at] & 0x7F;
    const size_t len = ((size_t)d[at + 1] << 16) | ((size_t)d[at + 2] << 8) | d[at + 3], body = at + 4;
    if (len > size - body) return;
    if (type == 4 && len >= 8) {   // VORBIS_COMMENT: the vendor's text, a count, then each comment behind its length
      const size_t stop = body + len;
      size_t p = body;
      const uint32_t vendor = le32(d + p); p += 4;
      if (vendor > stop - p || stop - p - vendor < 4) return;
      p += vendor;
      uint32_t count = le32(d + p); p += 4;
      for (; count && stop - p >= 4; --count) {
        const uint32_t n = le32(d + p); p += 4;
        if (n > stop - p) return;
        out.take((const char*)d + p, n);
        p += n;
      }
      return;
    }
    if (last) return;
    at = body + len;
  }
}

Kind kind_of(const uint8_t* d, size_t size) {
  if (!d || size < 12) return Kind::Unknown;
  if (std::memcmp(d, "RIFF", 4) == 0 && std::memcmp(d + 8, "WAVE", 4) == 0) return Kind::Wav;
  if (std::memcmp(d, " HALPST\0", 8) == 0) return Kind::Hps;
  if (brstm::is(d, size)) return Kind::Brstm;
  if (const int c = brstm::is_cstm(d, size)) return c == 'F' ? Kind::Bfstm : Kind::Bcstm;
  if (const opus_file::What o = opus_file::is(d, size)) return o == opus_file::kNus3audio ? Kind::Nus3audio : Kind::Lopus;
  if (std::memcmp(d, "fLaC", 4) == 0) return Kind::Flac;
  if (std::memcmp(d, "OggS", 4) == 0) return Kind::Ogg;
  if (std::memcmp(d, "ID3", 3) == 0 || (d[0] == 0xFF && (d[1] & 0xE0) == 0xE0)) return Kind::Mp3;
  return Kind::Unknown;
}
const char* name_of(Kind k) {
  switch (k) { case Kind::Wav: return "WAV"; case Kind::Mp3: return "MP3"; case Kind::Flac: return "FLAC"; case Kind::Ogg: return "OGG"; case Kind::Hps: return "HPS"; case Kind::Nus3audio: return "NUS3AUDIO"; case Kind::Lopus: return "LOPUS"; case Kind::Brstm: return "BRSTM"; case Kind::Bcstm: return "BCSTM"; case Kind::Bfstm: return "BFSTM"; default: return "unknown"; }
}

bool read(const uint8_t* d, size_t size, wav::Sound& out, std::string* why) {
  out = wav::Sound{};
  if (size > hps::kMaxBytes * 4) return fail(why, "too large");   // 256 MB: a 20-minute WAV at 96 kHz and 24 bits is 207
  switch (kind_of(d, size)) {
    case Kind::Wav: return wav::read(d, size, out, why);
    case Kind::Brstm: return brstm::read(d, size, out, why);
    case Kind::Bcstm: case Kind::Bfstm: return brstm::read_cstm(d, size, out, why);
    case Kind::Nus3audio: case Kind::Lopus: return opus_file::read(d, size, out, why);
    case Kind::Hps: {
      hps::File f;
      if (!hps::parse(d, size, f, why)) return false;
      const hps::Pcm p = hps::decode(f);
      out.rate = p.rate;
      out.left.resize(p.size()); out.right.resize(p.size());
      for (size_t i = 0; i < p.size(); ++i) { out.left[i] = p.left[i] / 32768.0f; out.right[i] = p.right[i] / 32768.0f; }
      if (p.loop_start != hps::kNoLoop) { out.loop_start = p.loop_start; out.loop_end = p.size(); }
      return !out.left.empty() || fail(why, "the song is empty");
    }
    case Kind::Mp3: {
      drmp3 mp3;
      if (!drmp3_init_memory(&mp3, d, size, nullptr)) return fail(why, "the MP3 can't be read");
      bool ok = rate_ok(mp3.sampleRate, mp3.channels);
      out.rate = mp3.sampleRate;
      Taker take{out, mp3.channels, ok ? frames_limit(mp3.sampleRate) : 0};
      std::vector<float> piece(kPiece * (ok ? mp3.channels : 1));
      bool fits = true;
      while (ok && fits) {
        const drmp3_uint64 got = drmp3_read_pcm_frames_f32(&mp3, kPiece, piece.data());
        if (got == 0) break;
        fits = take.add(piece.data(), (size_t)got);
      }
      drmp3_uninit(&mp3);
      if (!ok) return fail(why, "the MP3's rate or channels are out of range");
      if (!fits) return fail(why, "too long (20 minutes at most)");
      return !out.left.empty() || fail(why, "the MP3 has no sound in it");
    }
    case Kind::Flac: {
      drflac* flac = drflac_open_memory(d, size, nullptr);
      if (!flac) return fail(why, "the FLAC can't be read");
      const bool ok = rate_ok(flac->sampleRate, flac->channels);
      out.rate = flac->sampleRate;
      Taker take{out, flac->channels, ok ? frames_limit(flac->sampleRate) : 0};
      std::vector<float> piece(kPiece * (ok ? flac->channels : 1));
      bool fits = true;
      while (ok && fits) {
        const drflac_uint64 got = drflac_read_pcm_frames_f32(flac, kPiece, piece.data());
        if (got == 0) break;
        fits = take.add(piece.data(), (size_t)got);
      }
      drflac_close(flac);
      if (!ok) return fail(why, "the FLAC's rate or channels are out of range");
      if (!fits) return fail(why, "too long (20 minutes at most)");
      { LoopTags tags; flac_tags(d, size, tags); tags.apply(out); }
      return !out.left.empty() || fail(why, "the FLAC has no sound in it");
    }
    case Kind::Ogg: {
      if (size > 0x7FFFFFFF) return fail(why, "too large");
      int error = 0;
      stb_vorbis* v = stb_vorbis_open_memory(d, (int)size, &error, nullptr);
      if (!v) return fail(why, "the OGG can't be read (only Vorbis is)");
      const stb_vorbis_info info = stb_vorbis_get_info(v);
      const bool ok = info.channels >= 1 && rate_ok(info.sample_rate, (uint32_t)info.channels);
      out.rate = info.sample_rate;
      Taker take{out, (uint32_t)(ok ? info.channels : 1), ok ? frames_limit(info.sample_rate) : 0};
      LoopTags tags;
      {
        const stb_vorbis_comment c = stb_vorbis_get_comment(v);
        for (int i = 0; c.comment_list && i < c.comment_list_length; ++i)
          if (c.comment_list[i]) tags.take(c.comment_list[i], std::strlen(c.comment_list[i]));
      }
      std::vector<float> piece(kPiece * (ok ? info.channels : 1));
      bool fits = true;
      while (ok && fits) {
        const int got = stb_vorbis_get_samples_float_interleaved(v, info.channels, piece.data(), (int)piece.size());
        if (got <= 0) break;
        fits = take.add(piece.data(), (size_t)got);
      }
      stb_vorbis_close(v);
      if (!ok) return fail(why, "the OGG's rate or channels are out of range");
      if (!fits) return fail(why, "too long (20 minutes at most)");
      tags.apply(out);
      return !out.left.empty() || fail(why, "the OGG has no sound in it");
    }
    default: return fail(why, "not a song file this reads (WAV, MP3, OGG, FLAC, HPS, BRSTM, BCSTM, BFSTM)");
  }
}

}  // namespace cosmetics_audio::sound
