// SPDX-License-Identifier: GPL-2.0-or-later
// Cosmetics > Audio: the Switch's Opus songs (runtime/cosmetics_audio/opus_file.h). No file of the kind is kept here:
// a tune is packed with libopus's own encoder into the Switch's stream, wrapped as a .lopus and as a .nus3audio, and
// read back; then damaged copies. With a folder as its argument the files made are written there.
#include "../runtime/cosmetics_audio/opus_file.cpp"
#include <cmath>
#include <cstdio>
#include <fstream>
#include <random>

static int g_checks = 0, g_failed = 0;
#define EXPECT(x) do { ++g_checks; if (!(x)) { ++g_failed; std::printf("FAILED line %d: %s\n", __LINE__, #x); } } while (0)
namespace ca = cosmetics_audio;
using Bytes = std::vector<uint8_t>;
static void le32(Bytes& v, uint32_t x) { for (int k = 0; k < 4; ++k) v.push_back((uint8_t)(x >> (8 * k))); }
static void be32(Bytes& v, uint32_t x) { for (int k = 0; k < 4; ++k) v.push_back((uint8_t)(x >> (24 - 8 * k))); }
static void le16(Bytes& v, uint16_t x) { v.push_back((uint8_t)x); v.push_back((uint8_t)(x >> 8)); }

// The Switch's stream of `pcm` (interleaved, -1 to 1).
static Bytes make_stream(const std::vector<float>& pcm, int channels, uint32_t rate, int* skip_out = nullptr) {
  int error = 0;
  OpusEncoder* enc = opus_encoder_create((opus_int32)rate, channels, OPUS_APPLICATION_AUDIO, &error);
  opus_encoder_ctl(enc, OPUS_SET_BITRATE(160000));
  opus_int32 skip = 0;
  opus_encoder_ctl(enc, OPUS_GET_LOOKAHEAD(&skip));
  if (skip_out) *skip_out = (int)skip;
  const int frame = (int)rate / 50;   // 20 ms
  Bytes data;
  std::vector<float> in((size_t)frame * channels);
  const size_t frames = pcm.size() / (size_t)channels;
  for (size_t at = 0; at < frames + (size_t)skip; at += (size_t)frame) {   // (past the end: the encoder's delay comes out)
    for (size_t i = 0; i < in.size(); ++i) { const size_t s = at * channels + i; in[i] = s < pcm.size() ? pcm[s] : 0.0f; }
    uint8_t packet[1500];
    const int n = opus_encode_float(enc, in.data(), frame, packet, sizeof packet);
    be32(data, (uint32_t)n);
    be32(data, 0);
    data.insert(data.end(), packet, packet + n);
  }
  opus_encoder_destroy(enc);
  Bytes v;
  le32(v, 0x80000001u); le32(v, 0x24);
  v.push_back(0); v.push_back((uint8_t)channels); le16(v, 0);
  le32(v, rate); le32(v, 0x30); le32(v, 0); le32(v, 0);
  le16(v, (uint16_t)skip); le16(v, 0);
  v.resize(0x30, 0);
  le32(v, 0x80000004u); le32(v, (uint32_t)data.size());
  v.insert(v.end(), data.begin(), data.end());
  return v;
}
static Bytes make_lopus(const Bytes& stream, uint32_t samples, int channels, uint32_t rate, uint32_t loop_start, uint32_t loop_end) {
  Bytes v = {'O', 'P', 'U', 'S'};
  be32(v, 0); be32(v, samples); be32(v, (uint32_t)channels); be32(v, rate); be32(v, loop_start); be32(v, loop_end); be32(v, 0);
  be32(v, 0x28); be32(v, (uint32_t)stream.size());
  v.insert(v.end(), stream.begin(), stream.end());
  return v;
}
static Bytes make_nus3(const Bytes& sound) {
  Bytes v = {'N', 'U', 'S', '3'};
  le32(v, 0);
  for (char c : std::string("AUDIINDX")) v.push_back((uint8_t)c);
  le32(v, 4); le32(v, 1);
  for (char c : std::string("TNID")) v.push_back((uint8_t)c);
  le32(v, 4); le32(v, 0);
  for (char c : std::string("ADOF")) v.push_back((uint8_t)c);
  le32(v, 8);
  const size_t where = v.size();
  le32(v, 0); le32(v, (uint32_t)sound.size());
  for (char c : std::string("PACK")) v.push_back((uint8_t)c);
  le32(v, (uint32_t)sound.size());
  const uint32_t at = (uint32_t)v.size();
  for (int k = 0; k < 4; ++k) v[where + (size_t)k] = (uint8_t)(at >> (8 * k));
  v.insert(v.end(), sound.begin(), sound.end());
  return v;
}
// How alike two sounds are, -1 to 1.
static double alike(const std::vector<float>& a, const std::vector<float>& b) {
  double ab = 0, aa = 0, bb = 0;
  for (size_t i = 0; i < a.size() && i < b.size(); ++i) { ab += (double)a[i] * b[i]; aa += (double)a[i] * a[i]; bb += (double)b[i] * b[i]; }
  return aa > 0 && bb > 0 ? ab / std::sqrt(aa * bb) : 0;
}

int main(int argc, char** argv) {
  const uint32_t rate = 48000, n = rate * 4 + 1234;
  std::vector<float> pcm((size_t)n * 2), left(n), right(n);
  for (uint32_t i = 0; i < n; ++i) {
    const double t = (double)i / rate;
    left[i] = (float)(0.4 * std::sin(6.2831853 * 440 * t) + 0.2 * std::sin(6.2831853 * (660 + 60 * t) * t));
    right[i] = (float)(0.4 * std::sin(6.2831853 * 330 * t) * (0.5 + 0.5 * std::sin(6.2831853 * 2 * t)));
    pcm[(size_t)i * 2] = left[i]; pcm[(size_t)i * 2 + 1] = right[i];
  }
  int skip = 0;
  const Bytes stream = make_stream(pcm, 2, rate, &skip);
  const uint32_t loop = 48000;
  const Bytes lopus = make_lopus(stream, n, 2, rate, loop, n), nus3 = make_nus3(lopus);
  if (argc > 1) for (const auto& f : {std::make_pair("made.lopus", &lopus), std::make_pair("made.nus3audio", &nus3)}) {
    std::ofstream o(std::string(argv[1]) + "/" + f.first, std::ios::binary); o.write((const char*)f.second->data(), (std::streamsize)f.second->size());
  }
  std::string why;
  ca::wav::Sound s;
  // ---- the .lopus: every sample of the song, the loop, and the tune itself (Opus is not exact: it must be alike)
  EXPECT(ca::opus_file::is(lopus.data(), lopus.size()) == ca::opus_file::kLopus);
  EXPECT(ca::opus_file::read(lopus.data(), lopus.size(), s, &why));
  EXPECT(s.rate == rate && s.left.size() == n && s.right.size() == n && s.loop_start == loop && s.loop_end == n);
  std::printf("stereo, %u samples, %d skipped at the start: left %.4f, right %.4f alike (1 is the same)\n", n, skip, alike(s.left, left), alike(s.right, right));
  EXPECT(alike(s.left, left) > 0.98 && alike(s.right, right) > 0.98 && alike(s.left, right) < 0.5);
  // ---- the .nus3audio holds the same
  ca::wav::Sound t;
  EXPECT(ca::opus_file::is(nus3.data(), nus3.size()) == ca::opus_file::kNus3audio);
  EXPECT(ca::opus_file::read(nus3.data(), nus3.size(), t, &why) && t.left == s.left && t.right == s.right && t.loop_start == loop);
  // ---- the stream alone: all it holds (the last packet's padding too), no loop
  EXPECT(ca::opus_file::is(stream.data(), stream.size()) == ca::opus_file::kStream);
  EXPECT(ca::opus_file::read(stream.data(), stream.size(), t, &why) && t.left.size() >= n && t.left.size() < n + 2000 && t.loop_start == ca::hps::kNoLoop);
  // ---- no loop; one channel on both sides
  const Bytes once = make_lopus(stream, n, 2, rate, 0, 0);
  EXPECT(ca::opus_file::read(once.data(), once.size(), t, &why) && t.loop_start == ca::hps::kNoLoop && t.left.size() == n);
  const Bytes mono = make_lopus(make_stream(left, 1, rate), n, 1, rate, 0, 0);
  EXPECT(ca::opus_file::read(mono.data(), mono.size(), t, &why) && t.left.size() == n && t.left == t.right && alike(t.left, left) > 0.98);
  // ---- not read, with a reason: more than two channels, an IDSP sound, nothing in it
  { Bytes b = stream; b[0x18] = 1; EXPECT(!ca::opus_file::read(b.data(), b.size(), t, &why) && why.find("more than two") != std::string::npos); }
  { Bytes b = stream; b[0x09] = 6; EXPECT(!ca::opus_file::read(b.data(), b.size(), t, &why)); }
  { Bytes b = make_nus3({'I', 'D', 'S', 'P', 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}); EXPECT(!ca::opus_file::read(b.data(), b.size(), t, &why) && why.find("IDSP") != std::string::npos); }
  { Bytes b = stream; b.resize(0x38); EXPECT(!ca::opus_file::read(b.data(), b.size(), t, &why)); }
  { Bytes b = lopus; b.resize(0x20); EXPECT(!ca::opus_file::read(b.data(), b.size(), t, &why)); }
  { Bytes b = nus3; b.resize(0x30); EXPECT(!ca::opus_file::read(b.data(), b.size(), t, &why)); }
  EXPECT(ca::opus_file::is((const uint8_t*)"RIFF....WAVE", 12) == ca::opus_file::kNone && !ca::opus_file::read((const uint8_t*)"RIFF....WAVE", 12, t, &why));
  // A song cut off in the middle: what is there plays.
  { Bytes b = lopus; b.resize(b.size() / 2); EXPECT(ca::opus_file::read(b.data(), b.size(), t, &why) && t.left.size() > n / 3 && t.left.size() < n); }
  // ---- damaged copies: none may crash or read outside
  std::mt19937 dice(7);
  int read_ok = 0;
  for (int i = 0; i < 3000; ++i) {
    Bytes b = i % 2 ? nus3 : lopus;
    b.resize(std::min<size_t>(b.size(), 6000));   // (short: quick)
    const int hits = 1 + (int)(dice() % 6);
    for (int h = 0; h < hits; ++h) b[dice() % (i % 3 ? 0x90 : b.size())] = (uint8_t)dice();
    if (i % 7 == 0) b.resize(dice() % b.size());
    ca::wav::Sound d;
    read_ok += ca::opus_file::read(b.data(), b.size(), d, &why);
    if (d.left.size() != d.right.size()) { EXPECT(false); break; }
  }
  std::printf("3,000 damaged files: %d still readable, none crashed\n", read_ok);
  std::printf("%d checks, %d failed\n", g_checks, g_failed);
  return g_failed ? 1 : 0;
}
