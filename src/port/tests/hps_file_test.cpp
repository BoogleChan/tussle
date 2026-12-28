// SPDX-License-Identifier: GPL-2.0-or-later
// Cosmetics > Audio's song format (runtime/cosmetics_audio/hps_file.h):
//  - with a folder of the disc's songs (argv[1], or HPS_SONGS): every one is read and written back byte for byte, and
//    decodes to the samples the jukebox's own decoder (hle/jukebox.cpp, compiled in here) makes of it;
//  - damaged copies never crash the reader;
//  - plain sound written as a song comes back the same length, with its loop on the asked sample, close to the sound;
//  - WAV files (16 and 24 bits, float, 44.1, 48 and 96 kHz, with a loop mark) come out at 32 kHz with the same pitch
//    and level, and damaged ones never crash the reader.
//  - with a folder of made tones (argv[2], or SOUND_SAMPLES; tone.mp3, tone.ogg, tone.flac, mono48.mp3, tone.opus: a
//    1 kHz sine of 2 s at half scale, made with ffmpeg): MP3, Ogg Vorbis and FLAC come out with that pitch and level,
//    Opus is refused, and damaged copies never crash the decoders.
// Without the folders those parts are left out (the build's own run has no disc).
#include "../runtime/hle/jukebox.cpp"
#include "../runtime/cosmetics_audio/hps_file.cpp"
#include "../runtime/cosmetics_audio/wav_file.cpp"
#include "../runtime/cosmetics_audio/loudness.h"
#include "../runtime/cosmetics_audio/brstm_file.cpp"
#include "../runtime/cosmetics_audio/sound_file.cpp"
#include "../runtime/cosmetics_audio/opus_file.cpp"   // (links libopus: third_party/opus)
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>

namespace host {
void log(const char*, ...) {}
bool disc_read(uint32_t, void*, uint32_t) { return false; }
void sim_cost_add(int, double) {}
const double tsc_seconds = 0.0;
}  // namespace host

namespace {
namespace hps = cosmetics_audio::hps;
int failures = 0, checks = 0;
void check(bool ok, const std::string& what) { ++checks; if (!ok) { std::printf("FAILED: %s\n", what.c_str()); ++failures; } }
std::vector<uint8_t> read_file(const std::filesystem::path& p) {
  std::ifstream f(p, std::ios::binary);
  return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}
double snr_db(const std::vector<int16_t>& a, const std::vector<int16_t>& b, size_t skip_b) {
  double sig = 0, err = 0;
  for (size_t i = 0; i < a.size() && i + skip_b < b.size(); ++i) { const double d = (double)a[i] - b[i + skip_b]; sig += (double)a[i] * a[i]; err += d * d; }
  return err <= 0 ? 200.0 : 10.0 * std::log10(sig / err);
}
uint32_t rng_state = 12345;
uint32_t rnd() { rng_state = rng_state * 1664525u + 1013904223u; return rng_state >> 8; }

// A made-up tune: a chord, a bass with a decay, a little noise.
hps::Pcm tune(size_t samples, size_t loop) {
  hps::Pcm p;
  p.left.resize(samples); p.right.resize(samples); p.loop_start = loop;
  for (size_t i = 0; i < samples; ++i) {
    const double t = i / 32000.0, beat = std::fmod(t, 0.5);
    double v = 0.18 * std::sin(6.283185307 * 220.0 * t) + 0.14 * std::sin(6.283185307 * 277.2 * t) + 0.12 * std::sin(6.283185307 * 329.6 * t);
    v += 0.35 * std::sin(6.283185307 * 55.0 * t) * std::exp(-beat * 6.0);
    v += ((int)(rnd() & 0xFFFF) - 32768) / 32768.0 * 0.03 * std::exp(-beat * 30.0);
    p.left[i] = (int16_t)std::lround(v * 30000.0);
    p.right[i] = (int16_t)std::lround((v * 0.8 + 0.1 * std::sin(6.283185307 * 440.0 * t)) * 30000.0);
  }
  return p;
}
}  // namespace

int main(int argc, char** argv) {
  const char* env = std::getenv("HPS_SONGS");
  const std::string folder = argc > 1 ? argv[1] : env ? env : "";
  std::vector<uint8_t> sample_file;
  hps::Pcm sample_pcm;
  if (!folder.empty()) {
    int songs = 0, same_bytes = 0, same_sound = 0, loops = 0, shown = 0;
    std::vector<std::pair<double, std::string>> loud;
    size_t most_extra = 0;
    double worst_s = 0;
    for (const auto& e : std::filesystem::directory_iterator(folder)) {
      if (e.path().extension() != ".hps") continue;
      const std::vector<uint8_t> bytes = read_file(e.path());
      const std::string name = e.path().filename().string();
      hps::File f; std::string why;
      ++songs;
      if (!hps::parse(bytes.data(), bytes.size(), f, &why)) { check(false, name + ": not read: " + why); continue; }
      const std::vector<uint8_t> again = hps::write(f);
      if (again == bytes) ++same_bytes;
      else {
        size_t at = 0; while (at < again.size() && at < bytes.size() && again[at] == bytes[at]) ++at;
        char line[160]; std::snprintf(line, sizeof line, "%s: written back differs at 0x%zX (sizes %zu, %zu)", name.c_str(), at, bytes.size(), again.size());
        check(false, line);
      }
      const hps::Pcm pcm = hps::decode(f);
      const auto ref = slippi::jukebox::decode_hps(bytes);
      bool ok = ref && ref->samples.size() / 2 >= pcm.size();
      // The jukebox plays a last block's frames whole, padding too; the file says where the song really ends (up to 55
      // samples sooner: 13 of a last frame, 42 of three frames of padding).
      size_t differ = SIZE_MAX;
      for (size_t i = 0; ok && i < pcm.size(); ++i)
        if (ref->samples[i * 2] != pcm.left[i] || ref->samples[i * 2 + 1] != pcm.right[i]) { ok = false; differ = i; }
      const size_t extra = ref ? ref->samples.size() / 2 - std::min(ref->samples.size() / 2, pcm.size()) : 0;
      most_extra = std::max(most_extra, extra);
      if (ok && extra > 55) ok = false;
      if (!ok && shown++ < 3) std::printf("  %s: ours %zu samples, jukebox %zu, first difference at %zu, loop %zu / %zu\n", name.c_str(), pcm.size(), ref ? ref->samples.size() / 2 : 0, differ, pcm.loop_start, ref ? ref->loop_frame : 0);
      if (ok && (ref->loop_frame == SIZE_MAX) != (pcm.loop_start == hps::kNoLoop)) ok = false;
      if (ok && pcm.loop_start != hps::kNoLoop && ref->loop_frame != pcm.loop_start) ok = false;
      if (ok) ++same_sound; else check(false, name + ": decodes differently from the jukebox");
      if (pcm.loop_start != hps::kNoLoop) ++loops;
      worst_s = std::max(worst_s, pcm.size() / (double)pcm.rate);
      loud.push_back({cosmetics_audio::loudness::measure(pcm.left, pcm.right, pcm.rate), name});
      if (name == "menu01.hps" || sample_file.empty()) { sample_file = bytes; sample_pcm = pcm; }
    }
    std::printf("disc songs: %d read, %d written back the same, %d decode as the jukebox does (it plays up to %zu samples past the end), %d loop, longest %.0f s\n", songs, same_bytes, same_sound, most_extra, loops, worst_s);
    if (!loud.empty()) {   // the disc's own loudness: what "Level to the game" aims at (loudness.h kGameLufs)
      std::sort(loud.begin(), loud.end());
      const auto at = [&](double q) { return loud[(size_t)(q * (loud.size() - 1))]; };
      std::printf("loudness of the disc's songs (LUFS): quietest %.1f (%s), a tenth below %.1f, middle %.1f (%s), a tenth above %.1f, loudest %.1f (%s)\n",
                  at(0).first, at(0).second.c_str(), at(0.1).first, at(0.5).first, at(0.5).second.c_str(), at(0.9).first, at(1).first, at(1).second.c_str());
      if (std::getenv("HPS_LOUDNESS_TABLE")) for (const auto& l : loud) std::printf("  %7.1f  %s\n", l.first, l.second.c_str());
      check(std::abs(at(0.5).first - cosmetics_audio::loudness::kGameLufs) < 0.3, "kGameLufs is the middle song's loudness");
    }
    check(songs > 0, "no songs in the folder");
    check(same_bytes == songs && same_sound == songs, "every disc song round-trips");
  }
  // Damaged files: cut short, and with random bytes changed. Whatever parse says, nothing may crash or run away.
  {
    std::vector<uint8_t> base = sample_file;
    if (base.empty()) base = hps::write(hps::encode(tune(32000 * 2, 14000)));
    {   // a real song's first three blocks, the last looping to the second: small, and whole
      hps::File whole;
      if (hps::parse(base.data(), base.size(), whole) && whole.blocks.size() > 3) { whole.blocks.resize(3); whole.loop_block = 1; base = hps::write(whole); }
    }
    int read = 0;
    for (int i = 0; i < 3000; ++i) {
      std::vector<uint8_t> bad = base;
      if (i % 5 == 0) bad.resize(rnd() % (bad.size() + 1));
      for (int k = 0, n = rnd() % 4; k < n && !bad.empty(); ++k) {
        const size_t at = (i % 2) ? rnd() % std::min<size_t>(bad.size(), 0x200) : rnd() % bad.size();
        bad[at] = (uint8_t)rnd();
      }
      hps::File f;
      if (hps::parse(bad.data(), bad.size(), f)) { ++read; const hps::Pcm p = hps::decode(f); check(p.left.size() == p.right.size() && p.size() <= hps::kMaxSamples, "a damaged file decodes within bounds"); }
    }
    hps::File f;
    check(!hps::parse(nullptr, 0, f), "nothing is not a song");
    std::printf("damaged copies: 3000 tried, %d still readable, none crashed\n", read);
  }
  // Plain sound into a song and back.
  for (const size_t loop : {(size_t)hps::kNoLoop, (size_t)0, (size_t)12345, (size_t)57344, (size_t)70001}) {
    const size_t n = 32000 * 3 + 7;
    const hps::Pcm in = tune(n, loop);
    size_t lead = 0;
    const hps::File f = hps::encode(in, &lead);
    const std::vector<uint8_t> bytes = hps::write(f);
    hps::File g; std::string why;
    char tag[64]; std::snprintf(tag, sizeof tag, "loop %lld: ", loop == hps::kNoLoop ? -1LL : (long long)loop);
    check(hps::parse(bytes.data(), bytes.size(), g, &why), std::string(tag) + "our own file is read (" + why + ")");
    const hps::Pcm out = hps::decode(g);
    check(out.size() == n + lead, std::string(tag) + "the length is the sound's, plus the silence in front");
    check(lead < 56, std::string(tag) + "under 56 samples of silence in front");
    check(loop == hps::kNoLoop ? out.loop_start == hps::kNoLoop : out.loop_start == loop + lead, std::string(tag) + "the loop is on the asked sample");
    check(hps::write(g) == bytes, std::string(tag) + "written again the same");
    const double l = snr_db(in.left, out.left, lead), r = snr_db(in.right, out.right, lead);
    std::printf("%sencoded, %zu blocks, lead %zu, signal to noise %.1f dB left, %.1f dB right\n", tag, f.blocks.size(), lead, l, r);
    check(l > 30.0 && r > 30.0, std::string(tag) + "close to the sound (over 30 dB)");
    const auto ref = slippi::jukebox::decode_hps(bytes);
    bool same = ref && ref->samples.size() / 2 >= out.size();
    for (size_t i = 0; same && i < out.size(); ++i) same = ref->samples[i * 2] == out.left[i] && ref->samples[i * 2 + 1] == out.right[i];
    check(same, std::string(tag) + "the jukebox decodes our file to the same samples");
  }
  // A disc song decoded and encoded again: how close ours comes to a real song's sound.
  if (sample_pcm.size() > 0) {
    hps::Pcm part = sample_pcm;
    const size_t keep = std::min<size_t>(part.size(), 32000 * 20);
    part.left.resize(keep); part.right.resize(keep); part.loop_start = hps::kNoLoop;
    const auto from = std::chrono::steady_clock::now();
    const hps::File made = hps::encode(part);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count();
    const hps::Pcm out = hps::decode(made);
    std::printf("a disc song (%.0f s) encoded again: %.1f dB left, %.1f dB right, in %.0f ms (%.1f s for a minute of music)\n", keep / 32000.0,
                snr_db(part.left, out.left, 0), snr_db(part.right, out.right, 0), ms, ms / 1000.0 * 60.0 / (keep / 32000.0));
    check(snr_db(part.left, out.left, 0) > 25.0, "a real song encodes again over 25 dB");
  }
  // Loudness: a full-scale 997 Hz sine on both channels reads -3.01 + 3.01 LUFS by the standard's own definition
  // (0 dB for one channel at -3.01 dBFS... here: one channel at full scale is -3.01, two are 0.0), and half the level
  // is 6.02 lower.
  {
    namespace ld = cosmetics_audio::loudness;
    for (const uint32_t rate : {32000u, 44100u, 48000u}) {
      std::vector<int16_t> a(rate * 5), q(rate * 5), none(rate * 5, 0);
      for (size_t i = 0; i < a.size(); ++i) { const double v = std::sin(6.283185307179586 * 997.0 * i / rate); a[i] = (int16_t)std::lround(v * 32767); q[i] = (int16_t)std::lround(v * 16383.5); }
      const double two = ld::measure(a, a, rate), one = ld::measure(a, none, rate), half = ld::measure(q, q, rate);
      std::printf("loudness at %u Hz: a full sine on both channels %.2f LUFS, on one %.2f, at half level %.2f\n", rate, two, one, half);
      check(std::abs(two - 0.0) < 0.1 && std::abs(one + 3.01) < 0.1 && std::abs(half + 6.02) < 0.1, "a sine reads what the standard says");
    }
    check(ld::measure({}, {}, 32000) == ld::kSilence, "nothing has no loudness");
    check(std::abs(ld::gain_to_game(ld::kGameLufs - 6.0206) - 2.0) < 0.001, "a song 6 dB quieter than the game is doubled");
  }
  // WAV files.
  {
    namespace wav = cosmetics_audio::wav;
    const auto make = [](uint32_t rate, int channels, int bits, bool is_float, double seconds, double hz, bool loop) {
      const size_t frames = (size_t)(rate * seconds), align = (size_t)channels * bits / 8;
      std::vector<uint8_t> w;
      const auto p32 = [&](uint32_t v) { for (int k = 0; k < 4; ++k) w.push_back((uint8_t)(v >> (8 * k))); };
      const auto p16 = [&](uint16_t v) { w.push_back((uint8_t)v); w.push_back((uint8_t)(v >> 8)); };
      w.insert(w.end(), {'R', 'I', 'F', 'F'}); p32(0); w.insert(w.end(), {'W', 'A', 'V', 'E', 'f', 'm', 't', ' '}); p32(16);
      p16(is_float ? 3 : 1); p16((uint16_t)channels); p32(rate); p32((uint32_t)(rate * align)); p16((uint16_t)align); p16((uint16_t)bits);
      if (loop) {
        w.insert(w.end(), {'s', 'm', 'p', 'l'}); p32(60);
        for (int k = 0; k < 7; ++k) p32(0);
        p32(1); p32(0);                                              // one loop, no extra data
        p32(0); p32(0); p32(rate / 2); p32(rate * 3 / 2 - 1); p32(0); p32(0);   // from 0.5 s to 1.5 s
      }
      w.insert(w.end(), {'d', 'a', 't', 'a'}); p32((uint32_t)(frames * align));
      for (size_t i = 0; i < frames; ++i)
        for (int ch = 0; ch < channels; ++ch) {
          const double v = 0.5 * std::sin(6.283185307179586 * hz * (ch + 1) * i / rate);
          if (is_float) { const float f = (float)v; uint8_t b[4]; std::memcpy(b, &f, 4); w.insert(w.end(), b, b + 4); }
          else if (bits == 16) p16((uint16_t)(int16_t)std::lround(v * 32767));
          else { const int32_t s = (int32_t)std::lround(v * 8388607); w.push_back((uint8_t)s); w.push_back((uint8_t)(s >> 8)); w.push_back((uint8_t)(s >> 16)); }
        }
      return w;
    };
    const auto pitch = [](const std::vector<int16_t>& x) {   // from the upward crossings of the middle
      int n = 0; for (size_t i = 1; i < x.size(); ++i) n += x[i - 1] < 0 && x[i] >= 0; return n * 32000.0 / x.size(); };
    const auto level = [](const std::vector<int16_t>& x) { double s = 0; for (int16_t v : x) s += (double)v * v; return std::sqrt(s / x.size()) / 32768.0; };
    struct Case { uint32_t rate; int channels, bits; bool is_float, loop; } cases[] = {{44100, 2, 16, false, true}, {48000, 1, 24, false, false}, {96000, 2, 32, true, false}, {32000, 2, 16, false, true}, {22050, 1, 16, false, false}};
    for (const Case& c : cases) {
      const std::vector<uint8_t> file = make(c.rate, c.channels, c.bits, c.is_float, 2.0, 1000.0, c.loop);
      wav::Sound s; std::string why;
      char tag[64]; std::snprintf(tag, sizeof tag, "WAV %u Hz %d ch %d bit: ", c.rate, c.channels, c.bits);
      check(wav::read(file.data(), file.size(), s, &why), std::string(tag) + "read (" + why + ")");
      const hps::Pcm p = wav::to_game(s);
      const size_t want = c.loop ? 48000 : 64000;
      check(p.size() + 1 >= want && p.size() <= want + 1, std::string(tag) + "the right length at 32 kHz");
      check(c.loop ? p.loop_start == 16000 : p.loop_start == hps::kNoLoop, std::string(tag) + "its loop mark, moved with the rate");
      const double hz = pitch(p.left), rms = level(p.left), hz_r = pitch(p.right);
      std::printf("%s%zu samples, left %.1f Hz at %.3f, right %.1f Hz\n", tag, p.size(), hz, rms, hz_r);
      check(std::abs(hz - 1000.0) < 2.0 && std::abs(rms - 0.3536) < 0.004, std::string(tag) + "the same pitch and level");
      check(std::abs(hz_r - (c.channels > 1 ? 2000.0 : 1000.0)) < 3.0, std::string(tag) + "the right channel (one channel: the same on both)");
    }
    // A 20 kHz tone at 96 kHz is above what 32 kHz can hold: it must be gone, not folded down into hearing.
    {
      wav::Sound s;
      const std::vector<uint8_t> file = make(96000, 1, 16, false, 1.0, 20000.0, false);
      check(wav::read(file.data(), file.size(), s), "a 20 kHz tone is read");
      const hps::Pcm p = wav::to_game(s);
      std::printf("a 20 kHz tone at 96 kHz, brought to 32 kHz: level %.5f (was 0.354)\n", level(p.left));
      check(level(p.left) < 0.002, "what 32 kHz cannot hold is filtered out");
    }
    const std::vector<uint8_t> base = make(44100, 2, 16, false, 0.05, 1000.0, true);
    int read = 0;
    for (int i = 0; i < 3000; ++i) {
      std::vector<uint8_t> bad = base;
      if (i % 4 == 0) bad.resize(rnd() % (bad.size() + 1));
      for (int k = 0, n = rnd() % 5; k < n && !bad.empty(); ++k) bad[rnd() % std::min<size_t>(bad.size(), 120)] = (uint8_t)rnd();
      wav::Sound s;
      if (wav::read(bad.data(), bad.size(), s)) { ++read; const hps::Pcm p = wav::to_game(s); check(p.left.size() == p.right.size() && p.size() <= hps::kMaxSamples, "a damaged WAV stays in bounds"); }
    }
    std::printf("damaged WAVs: 3000 tried, %d still readable, none crashed\n", read);
  }
  // MP3, Ogg Vorbis, FLAC.
  {
    namespace snd = cosmetics_audio::sound;
    namespace wav = cosmetics_audio::wav;
    const char* env2 = std::getenv("SOUND_SAMPLES");
    const std::string tones = argc > 2 ? argv[2] : env2 ? env2 : "";
    const auto pitch = [](const std::vector<int16_t>& x) { int n = 0; for (size_t i = 1; i < x.size(); ++i) n += x[i - 1] < 0 && x[i] >= 0; return x.empty() ? 0.0 : n * 32000.0 / x.size(); };
    const auto level = [](const std::vector<int16_t>& x) { double s = 0; for (int16_t v : x) s += (double)v * v; return x.empty() ? 0.0 : std::sqrt(s / x.size()) / 32768.0; };
    check(snd::kind_of((const uint8_t*)"RIFF\0\0\0\0WAVEfmt ", 16) == snd::Kind::Wav && snd::kind_of((const uint8_t*)"fLaC\0\0\0\0\0\0\0\0", 12) == snd::Kind::Flac &&
          snd::kind_of((const uint8_t*)"OggS\0\0\0\0\0\0\0\0", 12) == snd::Kind::Ogg && snd::kind_of((const uint8_t*)"ID3\3\0\0\0\0\0\0\0\0", 12) == snd::Kind::Mp3 &&
          snd::kind_of((const uint8_t*)"hello, world", 12) == snd::Kind::Unknown, "a file's kind is told by its first bytes");
    { wav::Sound s; std::string why; check(!snd::read((const uint8_t*)"hello, world", 12, s, &why) && !why.empty(), "what is no song is refused, with a reason"); }
    // The loop in an OGG's or a FLAC's comments.
    {
      const auto tags = [](std::initializer_list<const char*> list) { snd::LoopTags t; for (const char* c : list) t.take(c, std::strlen(c)); return t; };
      const auto loop = [](const snd::LoopTags& t, size_t frames) { wav::Sound s; s.left.resize(frames); s.right.resize(frames); t.apply(s); return std::pair<size_t, size_t>(s.loop_start, s.loop_end); };
      const std::pair<size_t, size_t> none(hps::kNoLoop, hps::kNoLoop);
      check(loop(tags({"TITLE=x", "LOOPSTART=1000", "LOOPLENGTH=5000"}), 9000) == std::pair<size_t, size_t>(1000, 6000), "LOOPSTART and LOOPLENGTH make a loop");
      check(loop(tags({"loop_start=1000", "Loop-End = 7000 "}), 9000) == std::pair<size_t, size_t>(1000, 7000), "the names in any case, with '_' or '-', and LOOPEND");
      check(loop(tags({"LOOPSTART=1000"}), 9000) == std::pair<size_t, size_t>(1000, 9000), "a start alone loops to the song's end");
      check(loop(tags({"LOOPSTART=1000", "LOOPEND=7000", "LOOPLENGTH=2000"}), 9000) == std::pair<size_t, size_t>(1000, 3000), "with both, the length is taken");
      check(loop(tags({"LOOPSTART=1000", "LOOPLENGTH=99999999"}), 9000) == std::pair<size_t, size_t>(1000, 9000), "a loop past the end stops at the end");
      check(loop(tags({"LOOPSTART=9000", "LOOPLENGTH=10"}), 9000) == none && loop(tags({"LOOPSTART=50", "LOOPEND=50"}), 9000) == none && loop(tags({"LOOPLENGTH=50"}), 9000) == none &&
            loop(tags({"LOOPSTART=0:01.5", "LOOPLENGTH=50"}), 9000) == none && loop(tags({"LOOPSTART=-5"}), 9000) == none && loop(tags({"LOOPSTART=", "LOOPSTART", "=5"}), 9000) == none &&
            loop(tags({"LOOPSTART=99999999999999999999"}), 9000) == none && loop(tags({"LOOPSTARTS=5", "XLOOPSTART=5", "COMMENT=LOOPSTART=5"}), 9000) == none, "tags that make no loop leave the song without one");
      // A FLAC's metadata, made here: stream info, padding, then the comments.
      const auto p32 = [](std::vector<uint8_t>& v, uint32_t x) { for (int i = 0; i < 4; ++i) v.push_back((uint8_t)(x >> (i * 8))); };
      const auto flac = [&](std::initializer_list<const char*> list) {
        std::vector<uint8_t> body; const char* vendor = "test";
        p32(body, 4); body.insert(body.end(), vendor, vendor + 4); p32(body, (uint32_t)list.size());
        for (const char* c : list) { p32(body, (uint32_t)std::strlen(c)); body.insert(body.end(), c, c + std::strlen(c)); }
        std::vector<uint8_t> f = {'f', 'L', 'a', 'C', 0, 0, 0, 34};
        f.resize(f.size() + 34);
        f.insert(f.end(), {1, 0, 0, 16}); f.resize(f.size() + 16);
        f.insert(f.end(), {0x84, (uint8_t)(body.size() >> 16), (uint8_t)(body.size() >> 8), (uint8_t)body.size()});
        f.insert(f.end(), body.begin(), body.end());
        return f;
      };
      const std::vector<uint8_t> made = flac({"ARTIST=someone", "LOOPSTART=4410", "LOOPLENGTH=44100"});
      { snd::LoopTags t; snd::flac_tags(made.data(), made.size(), t); check(t.has_start && t.start == 4410 && t.has_length && t.length == 44100 && !t.has_end, "a FLAC's comments are found behind its other blocks"); }
      int found = 0;
      for (int i = 0; i < 4000; ++i) {
        std::vector<uint8_t> bad = made;
        if (i % 4 == 0) bad.resize(rnd() % (bad.size() + 1));
        for (int k = 0, n = 1 + rnd() % 4; k < n && !bad.empty(); ++k) bad[rnd() % bad.size()] = (uint8_t)rnd();
        snd::LoopTags t; snd::flac_tags(bad.data(), bad.size(), t); found += t.has_start;
      }
      std::printf("damaged FLAC comments: 4000 tried, %d still give a loop start, none crashed\n", found);
    }
    if (!tones.empty()) {
      // Loops made with ffmpeg's -metadata (44.1 kHz, 2 s): what each file should give, in its own samples.
      struct Looped { const char* file; size_t start, end; } loops[] = {{"loop.ogg", 22050, 66150}, {"loop.flac", 11025, 77175}, {"loopend.flac", 11025, 66150}, {"start.ogg", 22050, 0}, {"past.flac", hps::kNoLoop, hps::kNoLoop}, {"tone.ogg", hps::kNoLoop, hps::kNoLoop}, {"tone.flac", hps::kNoLoop, hps::kNoLoop}};
      for (const Looped& l : loops) {
        const std::vector<uint8_t> bytes = read_file(std::filesystem::path(tones) / l.file);
        if (bytes.empty()) { check(false, std::string(l.file) + ": not in the folder"); continue; }
        wav::Sound s;
        check(snd::read(bytes.data(), bytes.size(), s), std::string(l.file) + ": read");
        const size_t end = l.end ? l.end : s.left.size();
        std::printf("%s: %zu samples, loop %lld to %lld\n", l.file, s.left.size(), s.loop_start == hps::kNoLoop ? -1LL : (long long)s.loop_start, s.loop_end == hps::kNoLoop ? -1LL : (long long)s.loop_end);
        check(s.loop_start == l.start && s.loop_end == end, std::string(l.file) + ": the loop its comments give");
        if (l.start != hps::kNoLoop) {
          const hps::Pcm p = wav::to_game(s);
          check(p.loop_start != hps::kNoLoop && std::llabs((long long)p.loop_start - std::llround(l.start * 32000.0 / 44100.0)) <= 1, std::string(l.file) + ": the loop at 32 kHz");
        }
      }
      struct Tone { const char* file; bool ok; double level_slack; } list[] = {{"tone.mp3", true, 0.012}, {"tone.ogg", true, 0.012}, {"tone.flac", true, 0.002}, {"mono48.mp3", true, 0.012}, {"tone.opus", false, 0}};
      for (const Tone& t : list) {
        const std::vector<uint8_t> bytes = read_file(std::filesystem::path(tones) / t.file);
        if (bytes.empty()) { check(false, std::string(t.file) + ": not in the folder"); continue; }
        wav::Sound s; std::string why;
        const bool got = snd::read(bytes.data(), bytes.size(), s, &why);
        if (!t.ok) { std::printf("%s: refused: %s\n", t.file, why.c_str()); check(!got, std::string(t.file) + " is refused"); continue; }
        check(got, std::string(t.file) + ": read (" + why + ")");
        const hps::Pcm p = wav::to_game(s);
        std::printf("%s (%s, %u Hz): %zu samples at 32 kHz, left %.1f Hz at %.3f, right %.1f Hz at %.3f\n", t.file, snd::name_of(snd::kind_of(bytes.data(), bytes.size())), s.rate, p.size(), pitch(p.left), level(p.left), pitch(p.right), level(p.right));
        check(p.size() > 63000 && p.size() < 67000, std::string(t.file) + ": about two seconds");
        check(std::abs(pitch(p.left) - 1000.0) < 12.0 && std::abs(pitch(p.right) - 1000.0) < 12.0, std::string(t.file) + ": the tone's pitch");
        check(std::abs(level(p.left) - 0.3536) < t.level_slack + 0.012 && std::abs(level(p.right) - level(p.left)) < 0.004, std::string(t.file) + ": the tone's level, the same on both channels");
        // Through the whole way in: a song file of ours, read back.
        const hps::File made = hps::encode(p);
        const std::vector<uint8_t> song = hps::write(made);
        wav::Sound back;
        check(snd::read(song.data(), song.size(), back) && back.left.size() == p.size() && back.rate == 32000, std::string(t.file) + ": written as a song and read again");
        int read = 0;
        for (int i = 0; i < 1500; ++i) {
          std::vector<uint8_t> bad = bytes;
          if (i % 4 == 0) bad.resize(rnd() % (bad.size() + 1));
          for (int k = 0, n = 1 + rnd() % 5; k < n && !bad.empty(); ++k) bad[(i % 2) ? rnd() % std::min<size_t>(bad.size(), 400) : rnd() % bad.size()] = (uint8_t)rnd();
          wav::Sound q;
          if (snd::read(bad.data(), bad.size(), q)) { ++read; check(q.left.size() == q.right.size(), "a damaged file's channels are the same length"); }
        }
        std::printf("%s: 1500 damaged copies, %d still readable, none crashed\n", t.file, read);
      }
    }
  }
  std::printf("%d checks, %d failed\n", checks, failures);
  return failures ? 1 : 0;
}
