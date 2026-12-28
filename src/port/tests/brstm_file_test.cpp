// SPDX-License-Identifier: GPL-2.0-or-later
// Cosmetics > Audio's BRSTM reader (runtime/cosmetics_audio/brstm_file.h). No BRSTM is shipped, so the test makes its
// own: a tune packed with the song encoder (hps_file.h), its frames laid out as a BRSTM lays them (blocks of 0x2000
// bytes a channel, a short last block), then read back:
//  - the same samples as the song decoder makes of the same frames, the right length, rate and loop;
//  - one channel plays on both sides; the 16-bit kind is read too; through sound_file.h it is told by its first bytes;
//  - damaged copies never crash the reader, and what they give is never longer than the file allows.
// The same tune as a BCSTM (little-endian) and a BFSTM (big- and little-endian) is read back the same way.
// With a path as argument the stereo file is also written there, for decoding with another program (ffmpeg reads
// BRSTM): tools were compared that way on 2026-12-25 (docs/cosmetics-audio-2026-12-22.md).
#include "../runtime/cosmetics_audio/hps_file.cpp"
#include "../runtime/cosmetics_audio/wav_file.cpp"
#include "../runtime/cosmetics_audio/brstm_file.cpp"
#include "../runtime/cosmetics_audio/sound_file.cpp"
#include "../runtime/cosmetics_audio/opus_file.cpp"   // (links libopus: third_party/opus)
#include <cstdio>
#include <fstream>
#include <random>

namespace ca = cosmetics_audio;
static int g_checks = 0, g_failed = 0;
#define EXPECT(x) do { ++g_checks; if (!(x)) { ++g_failed; std::printf("FAILED line %d: %s\n", __LINE__, #x); } } while (0)

static void p32(std::vector<uint8_t>& v, uint32_t x) { for (int i = 3; i >= 0; --i) v.push_back((uint8_t)(x >> (8 * i))); }
static void p16(std::vector<uint8_t>& v, uint32_t x) { v.push_back((uint8_t)(x >> 8)); v.push_back((uint8_t)x); }
static void set32(std::vector<uint8_t>& v, size_t at, uint32_t x) { for (int i = 0; i < 4; ++i) v[at + (size_t)i] = (uint8_t)(x >> (8 * (3 - i))); }

// A BRSTM around channels of sound already in the file's form: `data[ch]` is a channel's whole run (ADPCM frames, or
// big-endian 16-bit samples), `samples` its length.
static std::vector<uint8_t> make_brstm(int codec, uint32_t rate, uint32_t samples, bool loops, uint32_t loop_start,
                                       const std::vector<std::vector<uint8_t>>& data, const int16_t coef[2][16],
                                       const std::vector<const std::vector<int16_t>*>& decoded = {}) {
  const uint32_t channels = (uint32_t)data.size(), unit = codec == 2 ? 8 : 2, per = codec == 2 ? 14 : 1;
  const uint32_t block_bytes = 0x2000, block_samples = block_bytes / unit * per;
  const uint32_t blocks = (samples + block_samples - 1) / block_samples;
  const uint32_t last_samples = samples - (blocks - 1) * block_samples;
  const uint32_t last_bytes = (last_samples + per - 1) / per * unit, last_padded = (last_bytes + 0x1F) & ~0x1Fu;
  std::vector<uint8_t> v = {'R', 'S', 'T', 'M', 0xFE, 0xFF, 0x01, 0x00};
  p32(v, 0); p16(v, 0x40); p16(v, 2);
  p32(v, 0x40); p32(v, 0);   // HEAD
  p32(v, 0); p32(v, 0);      // ADPC (set below when there is one)
  p32(v, 0); p32(v, 0);      // DATA
  v.resize(0x40, 0);
  const size_t head = v.size();
  for (char c : std::string("HEAD")) v.push_back((uint8_t)c);
  p32(v, 0);
  const size_t base = v.size();
  for (int k = 0; k < 3; ++k) { p32(v, 0x01000000); p32(v, 0); }
  const size_t info = v.size();
  set32(v, base + 4, (uint32_t)(info - base));
  v.push_back((uint8_t)codec); v.push_back(loops ? 1 : 0); v.push_back((uint8_t)channels); v.push_back(0);
  p16(v, rate); p16(v, 0);
  p32(v, loop_start); p32(v, samples);
  const size_t data_at_field = v.size();
  p32(v, 0);
  p32(v, blocks); p32(v, block_bytes); p32(v, block_samples); p32(v, last_bytes); p32(v, last_samples); p32(v, last_padded);
  p32(v, 0x3800); p32(v, 4);
  const size_t tracks = v.size();
  set32(v, base + 12, (uint32_t)(tracks - base));
  v.push_back(1); v.push_back(0); v.push_back(0); v.push_back(0);
  const size_t chans = v.size();
  set32(v, base + 20, (uint32_t)(chans - base));
  v.push_back((uint8_t)channels); v.push_back(0); v.push_back(0); v.push_back(0);
  const size_t refs = v.size();
  for (uint32_t ch = 0; ch < channels; ++ch) { p32(v, 0x01000000); p32(v, 0); }
  for (uint32_t ch = 0; ch < channels; ++ch) {
    set32(v, refs + ch * 8 + 4, (uint32_t)(v.size() - base));
    p32(v, 0x01000000); p32(v, (uint32_t)(v.size() + 4 - base));
    for (int k = 0; k < 16; ++k) p16(v, (uint16_t)coef[ch & 1][k]);
    p16(v, 0); p16(v, data[ch].empty() ? 0 : data[ch][0]); p16(v, 0); p16(v, 0);
    p16(v, 0); p16(v, 0); p16(v, 0); p16(v, 0);
  }
  while (v.size() % 0x20) v.push_back(0);
  set32(v, head + 4, (uint32_t)(v.size() - head));
  set32(v, 0x14, (uint32_t)(v.size() - head));
  // ADPC: each channel's two last samples before every block, for a player that starts anywhere (this reader plays from
  // the start and does not need it; ffmpeg does).
  if (!decoded.empty()) {
    const size_t adpc = v.size();
    for (char c : std::string("ADPC")) v.push_back((uint8_t)c);
    p32(v, 0);
    for (uint32_t k = 0; k < blocks; ++k)
      for (uint32_t ch = 0; ch < channels; ++ch) {
        const std::vector<int16_t>& d = *decoded[ch];
        const size_t at = (size_t)k * block_samples;
        p16(v, (uint16_t)(at >= 1 ? d[at - 1] : 0)); p16(v, (uint16_t)(at >= 2 ? d[at - 2] : 0));
      }
    while (v.size() % 0x20) v.push_back(0);
    set32(v, adpc + 4, (uint32_t)(v.size() - adpc));
    set32(v, 0x18, (uint32_t)adpc); set32(v, 0x1C, (uint32_t)(v.size() - adpc));
  }
  const size_t chunk = v.size();
  for (char c : std::string("DATA")) v.push_back((uint8_t)c);
  p32(v, 0); p32(v, 0x18);
  v.resize(chunk + 0x20, 0);
  set32(v, data_at_field, (uint32_t)v.size());
  for (uint32_t k = 0; k < blocks; ++k)
    for (uint32_t ch = 0; ch < channels; ++ch) {
      const bool last = k + 1 == blocks;
      const size_t from = (size_t)k * block_bytes, n = last ? last_padded : block_bytes;
      for (size_t i = 0; i < n; ++i) v.push_back(from + i < data[ch].size() ? data[ch][from + i] : 0);
    }
  set32(v, 0x20, (uint32_t)chunk); set32(v, 0x24, (uint32_t)(v.size() - chunk)); set32(v, chunk + 4, (uint32_t)(v.size() - chunk));
  set32(v, 8, (uint32_t)v.size());
  return v;
}

// The same around a BCSTM ('C') or BFSTM ('F') description, in either byte order. 16-bit `data` is big-endian as for
// make_brstm and is turned to the file's order here.
static std::vector<uint8_t> make_cstm(char which, bool little, int codec, uint32_t rate, uint32_t samples, bool loops, uint32_t loop_start,
                                      const std::vector<std::vector<uint8_t>>& data, const int16_t coef[2][16],
                                      const std::vector<const std::vector<int16_t>*>& decoded = {}) {
  const uint32_t channels = (uint32_t)data.size(), unit = codec == 2 ? 8 : 2, per = codec == 2 ? 14 : 1;
  const uint32_t block_bytes = 0x2000, block_samples = block_bytes / unit * per;
  const uint32_t blocks = (samples + block_samples - 1) / block_samples;
  const uint32_t last_samples = samples - (blocks - 1) * block_samples;
  const uint32_t last_bytes = (last_samples + per - 1) / per * unit, last_padded = (last_bytes + 0x1F) & ~0x1Fu;
  std::vector<uint8_t> v;
  const auto w16 = [&](uint32_t x) { if (little) { v.push_back((uint8_t)x); v.push_back((uint8_t)(x >> 8)); } else p16(v, x); };
  const auto w32 = [&](uint32_t x) { if (little) for (int i = 0; i < 4; ++i) v.push_back((uint8_t)(x >> (8 * i))); else p32(v, x); };
  const auto s32 = [&](size_t at, uint32_t x) { for (int i = 0; i < 4; ++i) v[at + (size_t)i] = (uint8_t)(x >> (8 * (little ? i : 3 - i))); };
  const auto pad = [&]() { while (v.size() % 0x20) v.push_back(0); };
  v = {(uint8_t)which, 'S', 'T', 'M'};
  w16(0xFEFF); w16(0x40); w32(which == 'C' ? 0x02000000 : 0x00030000); w32(0);
  w16(3); w16(0);
  w16(0x4000); w16(0); w32(0); w32(0);
  w16(0x4001); w16(0); w32(0); w32(0);
  w16(0x4002); w16(0); w32(0); w32(0);
  pad();
  const size_t info = v.size();
  for (char c : std::string("INFO")) v.push_back((uint8_t)c);
  w32(0);
  w16(0x4100); w16(0); w32(0x18);          // the stream's description
  w16(0); w16(0); w32(0xFFFFFFFF);         // tracks: none
  w16(0x0101); w16(0); w32(0x18 + 0x38);   // the channels' table
  v.push_back((uint8_t)codec); v.push_back(loops ? 1 : 0); v.push_back((uint8_t)channels); v.push_back(0);
  w32(rate); w32(loop_start); w32(samples); w32(blocks); w32(block_bytes); w32(block_samples);
  w32(last_bytes); w32(last_samples); w32(last_padded); w32(4); w32(block_samples);
  w16(0x1F00); w16(0); w32(0x18);          // the sound, from DATA + 8
  w32(channels);
  for (uint32_t ch = 0; ch < channels; ++ch) { w16(0x4102); w16(0); w32(4 + channels * 8 + ch * 8); }
  for (uint32_t ch = 0; ch < channels; ++ch) {
    if (codec == 2) { w16(0x0300); w16(0); w32((channels - ch) * 8 + ch * 0x2E); } else { w16(0); w16(0); w32(0xFFFFFFFF); }
  }
  if (codec == 2)
    for (uint32_t ch = 0; ch < channels; ++ch) {
      for (int k = 0; k < 16; ++k) w16((uint16_t)coef[ch][k]);
      w16(data[ch][0]); w16(0); w16(0); w16(data[ch][0]); w16(0); w16(0); w16(0);
    }
  pad();
  s32(info + 4, (uint32_t)(v.size() - info)); s32(0x18, (uint32_t)info); s32(0x1C, (uint32_t)(v.size() - info));
  const size_t seek = v.size();
  for (char c : std::string("SEEK")) v.push_back((uint8_t)c);
  w32(0);
  for (uint32_t k = 0; k < blocks; ++k)
    for (uint32_t ch = 0; ch < channels; ++ch) {
      const size_t at = (size_t)k * block_samples;
      const bool have = ch < decoded.size();
      const uint16_t h1 = (uint16_t)(have && at >= 1 ? (*decoded[ch])[at - 1] : 0), h2 = (uint16_t)(have && at >= 2 ? (*decoded[ch])[at - 2] : 0);
      v.push_back((uint8_t)h1); v.push_back((uint8_t)(h1 >> 8)); v.push_back((uint8_t)h2); v.push_back((uint8_t)(h2 >> 8));   // little-endian in both
    }
  pad();
  s32(seek + 4, (uint32_t)(v.size() - seek)); s32(0x24, (uint32_t)seek); s32(0x28, (uint32_t)(v.size() - seek));
  const size_t chunk = v.size();
  for (char c : std::string("DATA")) v.push_back((uint8_t)c);
  w32(0);
  v.resize(v.size() + 0x18);
  for (uint32_t k = 0; k < blocks; ++k)
    for (uint32_t ch = 0; ch < channels; ++ch) {
      const bool last = k + 1 == blocks;
      const size_t from = (size_t)k * block_bytes, n = last ? last_bytes : block_bytes;
      const size_t start = v.size();
      v.insert(v.end(), data[ch].begin() + (std::ptrdiff_t)from, data[ch].begin() + (std::ptrdiff_t)(from + n));
      if (codec == 1 && little) for (size_t i = start; i + 1 < v.size(); i += 2) std::swap(v[i], v[i + 1]);
      if (last) v.resize(v.size() + (last_padded - last_bytes));
    }
  s32(chunk + 4, (uint32_t)(v.size() - chunk)); s32(0x30, (uint32_t)chunk); s32(0x34, (uint32_t)(v.size() - chunk));
  s32(0x0C, (uint32_t)v.size());
  return v;
}

int main(int argc, char** argv) {
  // A tune of 9.7 seconds at 44.1 kHz (more than one block, a short last one), different on each side.
  const uint32_t rate = 44100, n = 427777, loop = 133000;
  ca::hps::Pcm pcm;
  pcm.rate = rate;
  pcm.left.resize(n); pcm.right.resize(n);
  for (uint32_t i = 0; i < n; ++i) {
    const double t = (double)i / rate;
    pcm.left[i] = (int16_t)(9000 * std::sin(6.2831853 * 330 * t) + 5000 * std::sin(6.2831853 * 1234 * t) * std::sin(3.0 * t));
    pcm.right[i] = (int16_t)(8000 * std::sin(6.2831853 * 220 * t) + 4000 * std::sin(6.2831853 * 2500 * t + 1.0) * std::cos(2.0 * t));
  }
  const ca::hps::File packed = ca::hps::encode(pcm);
  EXPECT(!packed.blocks.empty());
  const ca::hps::Pcm want = ca::hps::decode(packed);
  EXPECT(want.size() == n);
  std::vector<std::vector<uint8_t>> frames(2);
  for (const ca::hps::Block& b : packed.blocks)
    for (int ch = 0; ch < 2; ++ch) frames[(size_t)ch].insert(frames[(size_t)ch].end(), b.data[ch].begin(), b.data[ch].begin() + (b.samples + 13) / 14 * 8);
  const std::vector<uint8_t> file = make_brstm(2, rate, n, true, loop, frames, packed.coef, {&want.left, &want.right});
  if (argc > 1) { std::ofstream f(argv[1], std::ios::binary); f.write((const char*)file.data(), (std::streamsize)file.size()); }
  // ---- read back: the same samples
  ca::wav::Sound s;
  std::string why;
  EXPECT(ca::brstm::is(file.data(), file.size()));
  EXPECT(ca::brstm::read(file.data(), file.size(), s, &why));
  EXPECT(s.rate == rate && s.left.size() == n && s.right.size() == n && s.loop_start == loop && s.loop_end == n);
  size_t off = 0;
  for (uint32_t i = 0; i < n && i < s.left.size(); ++i) off += std::lround(s.left[i] * 32768.0f) != want.left[i] || std::lround(s.right[i] * 32768.0f) != want.right[i];
  EXPECT(off == 0);
  if (argc > 1) {   // what this reader made of it, as plain 16-bit sound, beside the file
    std::ofstream f(std::string(argv[1]) + ".raw", std::ios::binary);
    for (uint32_t i = 0; i < n; ++i) { const int16_t lr[2] = {(int16_t)std::lround(s.left[i] * 32768.0f), (int16_t)std::lround(s.right[i] * 32768.0f)}; f.write((const char*)lr, 4); }
  }
  std::printf("stereo ADPCM, %u samples in %u blocks: %zu samples differ from the song decoder's\n", n, (n + 14335) / 14336, off);
  // Told by its first bytes, whatever it is called.
  EXPECT(ca::sound::kind_of(file.data(), file.size()) == ca::sound::Kind::Brstm && std::string(ca::sound::name_of(ca::sound::Kind::Brstm)) == "BRSTM");
  ca::wav::Sound through;
  EXPECT(ca::sound::read(file.data(), file.size(), through, &why) && through.left == s.left && through.loop_start == loop);
  // To the game's rate, with its loop moved along.
  const ca::hps::Pcm game = ca::wav::to_game(s, 1.0, true);
  EXPECT(game.rate == 32000 && std::abs((long long)game.size() - (long long)n * 32000 / rate) <= 2 && std::abs((long long)game.loop_start - (long long)loop * 32000 / rate) <= 1);
  // ---- the last block's size to the byte, as real files give it (its last frame cut to what its samples need)
  {
    std::vector<uint8_t> exact = file;
    const auto be = [&](size_t at) { return ((uint32_t)exact[at] << 24) | ((uint32_t)exact[at + 1] << 16) | ((uint32_t)exact[at + 2] << 8) | exact[at + 3]; };
    const size_t head = be(0x10), info = head + 8 + be(head + 0x0C);
    const uint32_t last_samples = be(info + 0x24), rest = last_samples % 14;
    const uint32_t bytes = last_samples / 14 * 8 + (rest ? 1 + (rest + 1) / 2 : 0);
    EXPECT(rest != 0 && bytes < be(info + 0x20));
    for (int k = 0; k < 4; ++k) exact[info + 0x20 + (size_t)k] = (uint8_t)(bytes >> (24 - 8 * k));
    ca::wav::Sound e;
    EXPECT(ca::brstm::read(exact.data(), exact.size(), e, &why) && e.left == s.left && e.right == s.right && e.loop_start == loop);
    if (!why.empty()) std::printf("  (%s)\n", why.c_str());
    // One byte fewer than its samples need is still refused.
    for (int k = 0; k < 4; ++k) exact[info + 0x20 + (size_t)k] = (uint8_t)((bytes - 1) >> (24 - 8 * k));
    EXPECT(!ca::brstm::read(exact.data(), exact.size(), e, &why));
  }
  // ---- no loop; one channel on both sides
  const std::vector<uint8_t> once = make_brstm(2, rate, n, false, 0, frames, packed.coef);
  EXPECT(ca::brstm::read(once.data(), once.size(), s, &why) && s.loop_start == ca::hps::kNoLoop);
  int16_t right_coef[2][16];
  std::memcpy(right_coef[0], packed.coef[1], sizeof right_coef[0]);
  std::memcpy(right_coef[1], packed.coef[1], sizeof right_coef[1]);
  const std::vector<uint8_t> mono = make_brstm(2, rate, n, true, 14, {frames[1]}, right_coef);
  EXPECT(ca::brstm::read(mono.data(), mono.size(), s, &why) && s.left == s.right && s.left.size() == n);
  // ---- the 16-bit kind
  std::vector<std::vector<uint8_t>> plain(2);
  for (uint32_t i = 0; i < n; ++i) { p16(plain[0], (uint16_t)pcm.left[i]); p16(plain[1], (uint16_t)pcm.right[i]); }
  const std::vector<uint8_t> pcm16 = make_brstm(1, rate, n, true, loop, plain, packed.coef);
  EXPECT(ca::brstm::read(pcm16.data(), pcm16.size(), s, &why) && s.left.size() == n);
  off = 0;
  for (uint32_t i = 0; i < n && i < s.left.size(); ++i) off += std::lround(s.left[i] * 32768.0f) != pcm.left[i] || std::lround(s.right[i] * 32768.0f) != pcm.right[i];
  EXPECT(off == 0);
  // ---- refused, with a reason
  std::vector<uint8_t> bad = file;
  bad.resize(bad.size() - 5000);
  EXPECT(!ca::brstm::read(bad.data(), bad.size(), s, &why) && !why.empty());
  bad = file; bad[0x40 + 8 + 24] = 7;   // a codec there is none of
  EXPECT(!ca::brstm::read(bad.data(), bad.size(), s, &why));
  EXPECT(!ca::brstm::read(file.data(), 0x30, s, &why) && !ca::brstm::read(nullptr, 0, s, &why));
  // ---- BCSTM and BFSTM: the same tune behind the other description
  std::mt19937 rnd(11);
  {
    struct Form { char which; bool little; ca::sound::Kind kind; const char* name; const char* ext; } forms[] = {
      {'C', true, ca::sound::Kind::Bcstm, "BCSTM", ".bcstm"}, {'F', false, ca::sound::Kind::Bfstm, "BFSTM", ".be.bfstm"}, {'F', true, ca::sound::Kind::Bfstm, "BFSTM", ".le.bfstm"}};
    for (const Form& f : forms) {
      const std::vector<uint8_t> c = make_cstm(f.which, f.little, 2, rate, n, true, loop, frames, packed.coef, {&want.left, &want.right});
      if (argc > 1) { std::ofstream o(std::string(argv[1]) + f.ext, std::ios::binary); o.write((const char*)c.data(), (std::streamsize)c.size()); }
      ca::wav::Sound t;
      EXPECT(ca::brstm::is_cstm(c.data(), c.size()) == f.which && !ca::brstm::is(c.data(), c.size()));
      EXPECT(ca::brstm::read_cstm(c.data(), c.size(), t, &why));
      EXPECT(t.rate == rate && t.left.size() == n && t.right.size() == n && t.loop_start == loop && t.loop_end == n);
      size_t differ = 0;
      for (uint32_t i = 0; i < n && i < t.left.size(); ++i) differ += std::lround(t.left[i] * 32768.0f) != want.left[i] || std::lround(t.right[i] * 32768.0f) != want.right[i];
      EXPECT(differ == 0);
      std::printf("%s, %s-endian, stereo ADPCM: %zu samples differ from the song decoder's\n", f.name, f.little ? "little" : "big", differ);
      EXPECT(ca::sound::kind_of(c.data(), c.size()) == f.kind && std::string(ca::sound::name_of(f.kind)) == f.name);
      ca::wav::Sound via;
      EXPECT(ca::sound::read(c.data(), c.size(), via, &why) && via.left == t.left && via.loop_start == loop);
      // No loop; one channel; the 16-bit kind, in the file's byte order.
      const std::vector<uint8_t> c_once = make_cstm(f.which, f.little, 2, rate, n, false, 0, frames, packed.coef);
      EXPECT(ca::brstm::read_cstm(c_once.data(), c_once.size(), t, &why) && t.loop_start == ca::hps::kNoLoop && t.left.size() == n);
      const std::vector<uint8_t> c_mono = make_cstm(f.which, f.little, 2, rate, n, true, 14, {frames[1]}, right_coef);
      EXPECT(ca::brstm::read_cstm(c_mono.data(), c_mono.size(), t, &why) && t.left == t.right && t.left.size() == n && t.loop_start == 14);
      const std::vector<uint8_t> c_pcm = make_cstm(f.which, f.little, 1, rate, n, true, loop, plain, packed.coef);
      EXPECT(ca::brstm::read_cstm(c_pcm.data(), c_pcm.size(), t, &why) && t.left.size() == n);
      differ = 0;
      for (uint32_t i = 0; i < n && i < t.left.size(); ++i) differ += std::lround(t.left[i] * 32768.0f) != pcm.left[i] || std::lround(t.right[i] * 32768.0f) != pcm.right[i];
      EXPECT(differ == 0);
      // Refused, with a reason: cut short, IMA ADPCM, no description.
      std::vector<uint8_t> x = c;
      x.resize(x.size() - 5000);
      EXPECT(!ca::brstm::read_cstm(x.data(), x.size(), t, &why) && !why.empty());
      x = c; x[0x60] = 3;
      EXPECT(!ca::brstm::read_cstm(x.data(), x.size(), t, &why) && why.find("IMA") != std::string::npos);
      x = c; x[0x14] = 0x55; x[0x15] = 0x55;
      EXPECT(!ca::brstm::read_cstm(x.data(), x.size(), t, &why));
      EXPECT(!ca::brstm::read_cstm(c.data(), 0x30, t, &why) && !ca::brstm::read_cstm(file.data(), file.size(), t, &why));
      int still = 0;
      for (int k = 0; k < 3000; ++k) {
        std::vector<uint8_t> d = k % 2 ? c : c_pcm;
        const int hits = 1 + (int)(rnd() % 6);
        for (int h = 0; h < hits; ++h) d[rnd() % (k % 4 < 2 ? 0x200 : d.size())] = (uint8_t)rnd();
        if (k % 7 == 0) d.resize(rnd() % d.size());
        ca::wav::Sound o;
        if (ca::brstm::read_cstm(d.data(), d.size(), o, &why)) { ++still; EXPECT(o.left.size() == o.right.size() && o.left.size() <= d.size() * 14 && o.rate >= 8000); --g_checks; }
      }
      ++g_checks;
      std::printf("%s, %s-endian: 3,000 damaged files, %d still readable, none crashed\n", f.name, f.little ? "little" : "big", still);
    }
  }
  // ---- damaged copies: never a crash, never more sound than the file allows
  int readable = 0;
  for (int k = 0; k < 4000; ++k) {
    std::vector<uint8_t> d = k % 2 ? file : pcm16;
    const int hits = 1 + (int)(rnd() % 6);
    for (int h = 0; h < hits; ++h) d[rnd() % (k % 4 < 2 ? 0x200 : d.size())] = (uint8_t)rnd();
    if (k % 7 == 0) d.resize(rnd() % d.size());
    ca::wav::Sound o;
    if (ca::brstm::read(d.data(), d.size(), o, &why)) { ++readable; EXPECT(o.left.size() == o.right.size() && o.left.size() <= d.size() * 14 && o.rate >= 8000); --g_checks; }
  }
  ++g_checks;
  std::printf("4,000 damaged files: %d still readable, none crashed\n", readable);
  std::printf("%d checks, %d failed\n", g_checks, g_failed);
  return g_failed ? 1 : 0;
}
