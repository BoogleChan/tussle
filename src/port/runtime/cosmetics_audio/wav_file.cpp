// A WAV file into the game's kind of sound (wav_file.h).
// SPDX-License-Identifier: GPL-2.0-or-later
#include "wav_file.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include "audio_sinc.h"

namespace cosmetics_audio::wav {
namespace {
uint32_t le32(const uint8_t* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }
uint16_t le16(const uint8_t* p) { return (uint16_t)(p[0] | (p[1] << 8)); }
bool fail(std::string* why, const char* text) { if (why) *why = text; return false; }
}  // namespace

bool read(const uint8_t* d, size_t size, Sound& out, std::string* why) {
  out = Sound{};
  if (!d || size < 44 || std::memcmp(d, "RIFF", 4) != 0 || std::memcmp(d + 8, "WAVE", 4) != 0) return fail(why, "not a WAV file");
  uint16_t format = 0, channels = 0, bits = 0, align = 0;
  const uint8_t* data = nullptr;
  size_t data_size = 0;
  bool have_fmt = false;
  for (size_t at = 12; at + 8 <= size;) {
    const uint32_t len = le32(d + at + 4);
    const size_t body = at + 8;
    if (len > size - body) {   // a last chunk cut short: its data is what there is of it
      if (std::memcmp(d + at, "data", 4) == 0 && !data) { data = d + body; data_size = size - body; }
      break;
    }
    if (std::memcmp(d + at, "fmt ", 4) == 0 && len >= 16) {
      format = le16(d + body); channels = le16(d + body + 2); out.rate = le32(d + body + 4);
      align = le16(d + body + 12); bits = le16(d + body + 14);
      if (format == 0xFFFE && len >= 26) format = le16(d + body + 24);   // WAVE_FORMAT_EXTENSIBLE: the real format's first two bytes
      have_fmt = true;
    } else if (std::memcmp(d + at, "data", 4) == 0 && !data) {
      data = d + body; data_size = len;
    } else if (std::memcmp(d + at, "smpl", 4) == 0 && len >= 36 + 24 && le32(d + body + 28) >= 1) {
      out.loop_start = le32(d + body + 36 + 8);
      out.loop_end = (size_t)le32(d + body + 36 + 12) + 1;   // the file's end is the last sample played
    }
    at = body + len + (len & 1);
  }
  if (!have_fmt || !data) return fail(why, "the WAV has no sound in it");
  if (format != 1 && format != 3) return fail(why, "a compressed WAV: save it as plain PCM");
  if (channels < 1 || channels > 8) return fail(why, "channels out of range");
  if (out.rate < 8000 || out.rate > 192000) return fail(why, "sample rate out of range");
  const int bytes = bits / 8;
  if (!((format == 1 && (bits == 8 || bits == 16 || bits == 24 || bits == 32)) || (format == 3 && bits == 32))) return fail(why, "sample size not read");
  if (align < bytes * channels) align = (uint16_t)(bytes * channels);
  const size_t frames = data_size / align;
  if (frames == 0) return fail(why, "the WAV is empty");
  if ((double)frames / out.rate > hps::kMaxSamples / (double)kGameRate) return fail(why, "too long (20 minutes at most)");
  out.left.resize(frames);
  out.right.resize(frames);
  const auto sample = [&](const uint8_t* p) -> float {
    if (format == 3) { float v; std::memcpy(&v, p, 4); return std::isfinite(v) ? std::clamp(v, -8.0f, 8.0f) : 0.0f; }
    switch (bits) {
      case 8: return ((int)p[0] - 128) / 128.0f;
      case 16: return (int16_t)le16(p) / 32768.0f;
      case 24: return (float)(((int32_t)((uint32_t)p[0] << 8 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 24)) >> 8) / 8388608.0f;
      default: return (float)((int32_t)le32(p) / 2147483648.0);
    }
  };
  for (size_t i = 0; i < frames; ++i) {
    const uint8_t* p = data + i * align;
    out.left[i] = sample(p);
    out.right[i] = channels > 1 ? sample(p + bytes) : out.left[i];
  }
  if (out.loop_start != hps::kNoLoop && (out.loop_start >= frames || out.loop_end <= out.loop_start)) out.loop_start = out.loop_end = hps::kNoLoop;
  if (out.loop_end != hps::kNoLoop) out.loop_end = std::min(out.loop_end, frames);
  return true;
}

hps::Pcm to_game(const Sound& in, double gain, bool cut_end, const std::function<bool(double)>& progress) {
  hps::Pcm pcm;
  pcm.rate = kGameRate;
  if (in.rate == 0 || in.left.empty() || in.left.size() != in.right.size()) return pcm;
  const bool loops = in.loop_start != hps::kNoLoop;
  const size_t source = loops && cut_end && in.loop_end != hps::kNoLoop ? std::min(in.loop_end, in.left.size()) : in.left.size();
  const double ratio = (double)in.rate / kGameRate;
  const size_t frames = (size_t)std::llround(source / ratio);
  if (frames == 0 || frames > hps::kMaxSamples) return pcm;
  pcm.left.resize(frames);
  pcm.right.resize(frames);
  const auto put = [&](size_t i, double l, double r) {
    pcm.left[i] = (int16_t)std::lround(std::clamp(l * gain, -1.0, 32767.0 / 32768.0) * 32768.0);
    pcm.right[i] = (int16_t)std::lround(std::clamp(r * gain, -1.0, 32767.0 / 32768.0) * 32768.0);
  };
  if (in.rate == kGameRate) {
    for (size_t i = 0; i < frames; ++i) put(i, in.left[i], in.right[i]);
  } else {
    host::audio_resampling::SincTable table;
    table.build(kGameRate, in.rate);
    const int64_t n = (int64_t)source;
    for (size_t i = 0; i < frames; ++i) {
      if ((i & 0x3FFF) == 0 && progress && !progress((double)i / frames)) return hps::Pcm{};
      const double pos = i * ratio;
      const int64_t base = (int64_t)std::floor(pos);
      const double frac = pos - (double)base;
      // The song's own ends are silence to the filter; inside a loop this is close enough for an import (the editor
      // sets the exact point afterwards, on the game's samples).
      const double l = table.sample(frac, [&](int k) { const int64_t at = base + k; return at >= 0 && at < n ? (double)in.left[(size_t)at] : 0.0; });
      const double r = table.sample(frac, [&](int k) { const int64_t at = base + k; return at >= 0 && at < n ? (double)in.right[(size_t)at] : 0.0; });
      put(i, l, r);
    }
  }
  if (loops) pcm.loop_start = std::min(frames - 1, (size_t)std::llround(in.loop_start / ratio));
  if (progress) progress(1.0);
  return pcm;
}

}  // namespace cosmetics_audio::wav
