// The game's song format read and written (hps_file.h).
// SPDX-License-Identifier: GPL-2.0-or-later
#include "hps_file.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace cosmetics_audio::hps {
namespace {
uint32_t be32(const uint8_t* p) { return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; }
uint16_t be16(const uint8_t* p) { return (uint16_t)((p[0] << 8) | p[1]); }
void put32(std::vector<uint8_t>& b, size_t at, uint32_t v) { for (int k = 0; k < 4; ++k) b[at + k] = (uint8_t)(v >> (24 - 8 * k)); }
void put16(std::vector<uint8_t>& b, size_t at, uint16_t v) { b[at] = (uint8_t)(v >> 8); b[at + 1] = (uint8_t)v; }
bool fail(std::string* why, const char* text) { if (why) *why = text; return false; }

// Nibbles one channel uses for this many samples: 16 a full frame, 2 + the samples of a last, shorter one.
uint32_t nibbles_of(uint32_t samples) {
  const uint32_t full = samples / kFrameSamples, rest = samples % kFrameSamples;
  return full * 16 + (rest ? rest + 2 : 0);
}
uint32_t frames_of(uint32_t samples) { return (samples + kFrameSamples - 1) / kFrameSamples; }
uint32_t half_bytes(uint32_t samples) { return (frames_of(samples) * 8 + 0x1F) & ~0x1Fu; }

// One sample, as the console's decoder and the jukebox's (hle/jukebox.cpp) make it. The sum is taken in 64 bits and cut
// to 32 as the 32-bit sum would wrap, so a hostile file's large coefficients are no undefined behaviour.
inline int16_t step(int nibble, int scale, int c1, int c2, int16_t h1, int16_t h2) {
  const int64_t wide = ((int64_t)(nibble * scale) << 11) + 1024 + ((int64_t)c1 * h1 + (int64_t)c2 * h2);
  const int32_t s = (int32_t)(uint32_t)(uint64_t)wide >> 11;
  return (int16_t)std::clamp(s, -32768, 32767);
}
const int8_t kNibble[16] = {0, 1, 2, 3, 4, 5, 6, 7, -8, -7, -6, -5, -4, -3, -2, -1};
}  // namespace

bool parse(const uint8_t* d, size_t size, File& out, std::string* why) {
  out = File{};
  if (!d || size < 0x80 + 0x20) return fail(why, "too short to be a song");
  if (size > kMaxBytes) return fail(why, "too large");
  if (std::memcmp(d, " HALPST\0", 8) != 0) return fail(why, "not an HPS file");
  const uint32_t rate = be32(d + 8);
  if (be32(d + 12) != 2) return fail(why, "not two channels");
  if (rate != 0 && (rate < 8000 || rate > 96000)) return fail(why, "sample rate out of range");
  out.rate = rate ? rate : 32000;
  out.largest = be32(d + 0x10);
  for (int ch = 0; ch < 2; ++ch)
    for (int k = 0; k < 16; ++k) out.coef[ch][k] = (int16_t)be16(d + 0x10 + ch * 0x38 + 0x10 + k * 2);
  std::vector<uint32_t> offsets;
  uint64_t off = 0x80, total = 0;
  uint32_t last_next = 0xFFFFFFFFu;
  for (;;) {
    if (off + 0x20 > size) return fail(why, "a block starts outside the file");
    const uint8_t* b = d + off;
    const uint32_t len = be32(b), last_nibble = be32(b + 4), next = be32(b + 8);
    if (len == 0 || len % 0x40 != 0 || len > kBlockBytes) return fail(why, "a block's length is wrong");
    if (off + 0x20 + len > size) return fail(why, "a block runs past the end of the file");
    if (last_nibble >= len) return fail(why, "a block says it holds more than it has");
    const uint32_t nib = last_nibble + 1, full = nib / 16, rest = nib % 16;
    if (rest == 1 || rest == 2) return fail(why, "a block ends inside a frame's header");
    Block blk;
    blk.samples = full * kFrameSamples + (rest ? rest - 2 : 0);
    total += blk.samples;
    if (total > kMaxSamples) return fail(why, "too long");
    for (int ch = 0; ch < 2; ++ch) {
      blk.header[ch] = be16(b + 0x0C + ch * 8);
      blk.hist1[ch] = (int16_t)be16(b + 0x0E + ch * 8);
      blk.hist2[ch] = (int16_t)be16(b + 0x10 + ch * 8);
      blk.data[ch].assign(b + 0x20 + ch * (len / 2), b + 0x20 + ch * (len / 2) + len / 2);
    }
    offsets.push_back((uint32_t)off);
    out.blocks.push_back(std::move(blk));
    last_next = next;
    // The chain only goes forward, block after block: anything else ends the song (and is its loop, if it is a block).
    if (next != off + 0x20 + len) break;
    if (next >= size) return fail(why, "the song ends without saying so");
    off = next;
  }
  if (last_next != 0xFFFFFFFFu) {
    const auto it = std::find(offsets.begin(), offsets.end(), last_next);
    if (it == offsets.end()) return fail(why, "the loop goes back to no block");
    out.loop_block = (int)(it - offsets.begin());
  }
  return true;
}

std::vector<uint8_t> write(const File& f) {
  size_t size = 0x80;
  uint32_t nibbles = 0;
  std::vector<uint32_t> offsets;
  for (const Block& b : f.blocks) {
    offsets.push_back((uint32_t)size);
    size += 0x20 + b.data[0].size() + b.data[1].size();
    nibbles += nibbles_of(b.samples);
  }
  std::vector<uint8_t> out(size, 0);
  std::memcpy(out.data(), " HALPST\0", 8);
  put32(out, 8, f.rate);
  put32(out, 12, 2);
  for (int ch = 0; ch < 2; ++ch) {
    const size_t at = 0x10 + ch * 0x38;
    put32(out, at, f.largest);
    put32(out, at + 4, 2);
    put32(out, at + 8, nibbles ? nibbles - 1 : 0);
    put32(out, at + 12, 2);
    for (int k = 0; k < 16; ++k) put16(out, at + 0x10 + k * 2, (uint16_t)f.coef[ch][k]);
    put16(out, at + 0x32, f.blocks.empty() ? 0 : f.blocks[0].header[ch]);
  }
  for (size_t i = 0; i < f.blocks.size(); ++i) {
    const Block& b = f.blocks[i];
    const size_t at = offsets[i];
    const uint32_t len = (uint32_t)(b.data[0].size() + b.data[1].size());
    put32(out, at, len);
    put32(out, at + 4, nibbles_of(b.samples) - 1);
    put32(out, at + 8, i + 1 < f.blocks.size() ? offsets[i + 1]
                       : f.loop_block >= 0 && f.loop_block < (int)offsets.size() ? offsets[f.loop_block] : 0xFFFFFFFFu);
    for (int ch = 0; ch < 2; ++ch) {
      put16(out, at + 0x0C + ch * 8, b.header[ch]);
      put16(out, at + 0x0E + ch * 8, (uint16_t)b.hist1[ch]);
      put16(out, at + 0x10 + ch * 8, (uint16_t)b.hist2[ch]);
    }
    std::memcpy(out.data() + at + 0x20, b.data[0].data(), b.data[0].size());
    std::memcpy(out.data() + at + 0x20 + b.data[0].size(), b.data[1].data(), b.data[1].size());
  }
  return out;
}

Pcm decode(const File& f) {
  Pcm pcm;
  pcm.rate = f.rate;
  size_t total = 0;
  for (const Block& b : f.blocks) total += b.samples;
  pcm.left.reserve(total);
  pcm.right.reserve(total);
  for (size_t i = 0; i < f.blocks.size(); ++i) {
    const Block& b = f.blocks[i];
    if ((int)i == f.loop_block) pcm.loop_start = pcm.left.size();
    for (int ch = 0; ch < 2; ++ch) {
      std::vector<int16_t>& out = ch ? pcm.right : pcm.left;
      int16_t h1 = b.hist1[ch], h2 = b.hist2[ch];
      const std::vector<uint8_t>& data = b.data[ch];
      uint32_t left = b.samples;
      for (size_t fr = 0; left && fr * 8 + 8 <= data.size(); ++fr) {
        const uint8_t* frame = data.data() + fr * 8;
        const int scale = 1 << (frame[0] & 0xF), ci = (frame[0] >> 4) & 7;
        const int c1 = f.coef[ch][ci * 2], c2 = f.coef[ch][ci * 2 + 1];
        for (int n = 0; n < 14 && left; ++n, --left) {
          const uint8_t byte = frame[1 + n / 2];
          const int16_t s = step(kNibble[n % 2 ? byte & 0xF : byte >> 4], scale, c1, c2, h1, h2);
          h2 = h1; h1 = s;
          out.push_back(s);
        }
      }
      out.resize(out.size() + left, 0);   // a block that says more samples than its frames hold: silence
    }
  }
  return pcm;
}

// ---- writing: the eight coefficient pairs of a channel, then each frame with the pair and scale that fit it best
namespace {
struct Pair { double a1, a2; };

// A frame's best two-tap predictor (least squares over its 14 samples, with the two before it).
bool predictor_of(const int16_t* x, Pair& out, double& weight) {
  double r11 = 0, r22 = 0, r12 = 0, r01 = 0, r02 = 0, energy = 0;
  for (int i = 0; i < 14; ++i) {
    const double s0 = x[i], s1 = x[i - 1], s2 = x[i - 2];
    r11 += s1 * s1; r22 += s2 * s2; r12 += s1 * s2; r01 += s0 * s1; r02 += s0 * s2; energy += s0 * s0;
  }
  const double det = r11 * r22 - r12 * r12;
  if (energy < 14.0 * 16.0 || det < 1e-3 * r11 * r22 + 1.0) return false;
  out.a1 = std::clamp((r01 * r22 - r02 * r12) / det, -3.9, 3.9);
  out.a2 = std::clamp((r02 * r11 - r01 * r12) / det, -3.9, 3.9);
  weight = std::sqrt(energy);
  return true;
}

// Eight pairs for a channel: the frames' own predictors gathered into eight groups (k-means, weighted by loudness).
void coefficients_of(const std::vector<int16_t>& x, int16_t coef[16]) {
  Pair centre[8] = {{0, 0}, {0.9, 0}, {1.8, -0.85}, {1.5, -0.6}, {1.0, -0.2}, {1.95, -0.97}, {0.5, 0.2}, {1.2, -0.45}};
  std::vector<Pair> pairs;
  std::vector<double> weights;
  const size_t frames = x.size() >= 16 ? (x.size() - 2) / 14 : 0, stride = std::max<size_t>(1, frames / 60000);
  for (size_t f = 0; f < frames; f += stride) {
    Pair p; double w;
    if (predictor_of(x.data() + 2 + f * 14, p, w)) { pairs.push_back(p); weights.push_back(w); }
  }
  for (int round = 0; round < 16 && !pairs.empty(); ++round) {
    double s1[8] = {}, s2[8] = {}, sw[8] = {};
    for (size_t i = 0; i < pairs.size(); ++i) {
      int best = 0; double bd = 1e30;
      for (int k = 0; k < 8; ++k) {
        const double d1 = pairs[i].a1 - centre[k].a1, d2 = pairs[i].a2 - centre[k].a2, d = d1 * d1 + d2 * d2;
        if (d < bd) { bd = d; best = k; }
      }
      s1[best] += pairs[i].a1 * weights[i]; s2[best] += pairs[i].a2 * weights[i]; sw[best] += weights[i];
    }
    for (int k = 1; k < 8; ++k)   // pair 0 stays (0, 0): plain samples always have a way in
      if (sw[k] > 0) centre[k] = {s1[k] / sw[k], s2[k] / sw[k]};
  }
  for (int k = 0; k < 8; ++k) {
    coef[k * 2] = (int16_t)std::clamp(std::lround(centre[k].a1 * 2048.0), -8191L, 8191L);
    coef[k * 2 + 1] = (int16_t)std::clamp(std::lround(centre[k].a2 * 2048.0), -8191L, 8191L);
  }
}

// One frame with one pair and scale: the 14 nibbles, the samples a decoder makes of them, the squared error.
double try_frame(const int16_t* x, int count, int c1, int c2, int exponent, int16_t h1, int16_t h2, int8_t nib[14], int16_t* e1, int16_t* e2) {
  const int scale = 1 << exponent;
  const int64_t unit = (int64_t)scale << 11;
  double error = 0;
  for (int i = 0; i < 14; ++i) {
    const int target = i < count ? x[i] : h1;   // past the song's end: hold the last value, the cheapest thing to encode
    const int64_t predicted = (int64_t)c1 * h1 + (int64_t)c2 * h2;
    const int64_t want = ((int64_t)target << 11) - predicted;
    int64_t q = (want + (want >= 0 ? unit / 2 : -(unit / 2))) / unit;
    q = std::clamp<int64_t>(q, -8, 7);
    const int16_t s = step((int)q, scale, c1, c2, h1, h2);
    if (i < count) { const double d = (double)target - s; error += d * d; }
    nib[i] = (int8_t)q;
    h2 = h1; h1 = s;
  }
  *e1 = h1; *e2 = h2;
  return error;
}

// Encodes one channel into whole frames; `states` gets the decoder's history before each frame.
void encode_channel(const std::vector<int16_t>& x, const int16_t coef[16], std::vector<uint8_t>& out,
                    std::vector<std::pair<int16_t, int16_t>>& states, const std::function<bool(size_t)>& tick) {
  const size_t frames = (x.size() + 13) / 14;
  out.assign(frames * 8, 0);
  states.assign(frames, {0, 0});
  int16_t h1 = 0, h2 = 0;
  for (size_t f = 0; f < frames; ++f) {
    if ((f & 0x3FF) == 0 && tick && !tick(f)) { out.clear(); return; }
    const int16_t* frame = x.data() + f * 14;
    const int count = (int)std::min<size_t>(14, x.size() - f * 14);
    states[f] = {h1, h2};
    double best = 1e300;
    int8_t best_nib[14] = {};
    int best_k = 0, best_e = 0;
    int16_t best_h1 = h1, best_h2 = h2;
    for (int k = 0; k < 8; ++k) {
      const int c1 = coef[k * 2], c2 = coef[k * 2 + 1];
      // The scale the frame needs, from how far the samples are from what this pair predicts from the true ones.
      int64_t need = 0;
      for (int i = 0; i < count; ++i) {
        const int p1 = i >= 1 ? frame[i - 1] : h1, p2 = i >= 2 ? frame[i - 2] : i == 1 ? h1 : h2;
        const int64_t r = (int64_t)frame[i] * 2048 - ((int64_t)c1 * p1 + (int64_t)c2 * p2);
        need = std::max(need, r < 0 ? -r : r);
      }
      int e0 = 0;
      while (e0 < 12 && ((int64_t)7 << (11 + e0)) < need) ++e0;
      for (int e = std::max(0, e0 - 1); e <= std::min(12, e0 + 1); ++e) {
        int8_t nib[14]; int16_t a, b;
        const double err = try_frame(frame, count, c1, c2, e, h1, h2, nib, &a, &b);
        if (err < best) { best = err; best_k = k; best_e = e; best_h1 = a; best_h2 = b; std::memcpy(best_nib, nib, 14); }
      }
    }
    uint8_t* o = out.data() + f * 8;
    o[0] = (uint8_t)((best_k << 4) | best_e);
    for (int i = 0; i < 14; i += 2) o[1 + i / 2] = (uint8_t)(((best_nib[i] & 0xF) << 4) | (best_nib[i + 1] & 0xF));
    // What a decoder holds after the frame. Past the song's end the frame is never played, so its history is unused.
    h1 = best_h1; h2 = best_h2;
  }
}
}  // namespace

void encode_mono(const std::vector<int16_t>& sound, int16_t coef[16], std::vector<uint8_t>& frames) {
  std::vector<int16_t> x(2 + sound.size(), 0);   // two samples of silence in front, as encode() has them
  std::copy(sound.begin(), sound.end(), x.begin() + 2);
  coefficients_of(x, coef);
  x.erase(x.begin(), x.begin() + 2);
  x.resize((x.size() + 13) / 14 * 14, 0);
  std::vector<std::pair<int16_t, int16_t>> states;
  encode_channel(x, coef, frames, states, {});
}

File encode(const Pcm& in, size_t* lead_out, const std::function<bool(double)>& progress) {
  File f;
  if (in.left.size() != in.right.size() || in.left.empty() || in.left.size() > kMaxSamples) return f;
  const bool loops = in.loop_start != kNoLoop && in.loop_start < in.size();
  // A block holds whole frames in halves of 0x20 bytes: 4 frames, 56 samples. The loop's block starts on such a line.
  const size_t lead = loops ? (56 - in.loop_start % 56) % 56 : 0;
  if (lead_out) *lead_out = lead;
  f.rate = in.rate;
  std::vector<uint8_t> frames[2];
  std::vector<std::pair<int16_t, int16_t>> states[2];
  for (int ch = 0; ch < 2; ++ch) {
    // Two samples of silence in front, so the first frame has something to be predicted from.
    std::vector<int16_t> x(2 + lead + in.size(), 0);
    std::copy((ch ? in.right : in.left).begin(), (ch ? in.right : in.left).end(), x.begin() + 2 + lead);
    coefficients_of(x, f.coef[ch]);
    x.erase(x.begin(), x.begin() + 2);
    const size_t all = (x.size() + 13) / 14;
    encode_channel(x, f.coef[ch], frames[ch], states[ch],
                   [&](size_t at) { return !progress || progress((ch + (double)at / all) / 2.0); });
    if (frames[ch].empty()) return File{};
  }
  const size_t total = lead + in.size(), loop_at = loops ? in.loop_start + lead : kNoLoop;
  const size_t block_samples = (kBlockBytes / 2 / 8) * 14;   // 4096 frames a channel
  for (size_t at = 0; at < total;) {
    size_t end = std::min(total, at + block_samples);
    if (loop_at != kNoLoop && at < loop_at && end > loop_at) end = loop_at;
    Block b;
    b.samples = (uint32_t)(end - at);
    if (at == loop_at) f.loop_block = (int)f.blocks.size();
    const size_t first = at / 14, bytes = half_bytes(b.samples);
    for (int ch = 0; ch < 2; ++ch) {
      b.data[ch].assign(bytes, 0);
      const size_t have = std::min(bytes, frames[ch].size() - first * 8);
      std::memcpy(b.data[ch].data(), frames[ch].data() + first * 8, std::min<size_t>(have, frames_of(b.samples) * 8));
      b.header[ch] = b.data[ch][0];
      b.hist1[ch] = states[ch][first].first;
      b.hist2[ch] = states[ch][first].second;
    }
    f.blocks.push_back(std::move(b));
    at = end;
  }
  if (progress) progress(1.0);
  return f;
}

}  // namespace cosmetics_audio::hps
