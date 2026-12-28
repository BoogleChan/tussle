// SPDX-License-Identifier: GPL-2.0-or-later
// Cosmetics > Audio's song library (runtime/cosmetics_audio/library.h), in a folder of its own under the temp folder:
//  - a WAV added becomes a song: an .hps the reader takes, the right length, looping, levelled to the game;
//  - a WAV with its own loop mark keeps it; a setting changed and written again changes the song (loop off, cut, volume);
//  - renaming does not write the song again; the library read again from disk is the same;
//  - what is not a song is refused with a reason and leaves no file; deleting removes the three files;
//  - the import folder lists song files, and knows which were added.
#include "../runtime/cosmetics_audio/hps_file.cpp"
#include "../runtime/cosmetics_audio/wav_file.cpp"
#include "../runtime/cosmetics_audio/brstm_file.cpp"
#include "../runtime/cosmetics_audio/sound_file.cpp"
#include "../runtime/cosmetics_audio/opus_file.cpp"   // (links libopus: third_party/opus)
#include "../runtime/cosmetics_audio/library.cpp"
#include <cstdio>
#include <cstdlib>

namespace fs = std::filesystem;
namespace lib = cosmetics_audio::library;
static int g_checks = 0, g_failed = 0;
#define EXPECT(x) do { ++g_checks; if (!(x)) { ++g_failed; std::printf("FAILED line %d: %s\n", __LINE__, #x); } } while (0)

static void put32(std::vector<uint8_t>& v, uint32_t x) { for (int i = 0; i < 4; ++i) v.push_back((uint8_t)(x >> (8 * i))); }
static void put16(std::vector<uint8_t>& v, uint32_t x) { v.push_back((uint8_t)x); v.push_back((uint8_t)(x >> 8)); }
// A 16-bit stereo WAV: a 440 Hz tone at `level` of full scale; loop_start >= 0: with a "smpl" loop to its end.
static void make_wav(const fs::path& to, uint32_t rate, double seconds, double level, long loop_start = -1) {
  const uint32_t n = (uint32_t)(rate * seconds);
  std::vector<uint8_t> v = {'R', 'I', 'F', 'F'};
  put32(v, 0);
  for (char c : std::string("WAVEfmt ")) v.push_back((uint8_t)c);
  put32(v, 16); put16(v, 1); put16(v, 2); put32(v, rate); put32(v, rate * 4); put16(v, 4); put16(v, 16);
  if (loop_start >= 0) {
    for (char c : std::string("smpl")) v.push_back((uint8_t)c);
    put32(v, 60);
    for (int i = 0; i < 7; ++i) put32(v, 0);
    put32(v, 1); put32(v, 0);
    put32(v, 0); put32(v, 0); put32(v, (uint32_t)loop_start); put32(v, n - 1); put32(v, 0); put32(v, 0);
  }
  for (char c : std::string("data")) v.push_back((uint8_t)c);
  put32(v, n * 4);
  for (uint32_t i = 0; i < n; ++i) {
    const int s = (int)std::lround(std::sin(2.0 * 3.141592653589793 * 440.0 * i / rate) * level * 32767.0);
    put16(v, (uint32_t)(uint16_t)(int16_t)s); put16(v, (uint32_t)(uint16_t)(int16_t)s);
  }
  const uint32_t riff = (uint32_t)v.size() - 8;
  for (int i = 0; i < 4; ++i) v[4 + (size_t)i] = (uint8_t)(riff >> (8 * i));
  std::ofstream f(to, std::ios::binary);
  f.write((const char*)v.data(), (std::streamsize)v.size());
}
static cosmetics_audio::hps::Pcm song_sound(const std::string& id, bool* ok) {
  std::vector<uint8_t> bytes;
  cosmetics_audio::hps::File file;
  *ok = cosmetics_audio::library::read_file(fs::u8path(lib::hps_path(id)), bytes, 1u << 30) && cosmetics_audio::hps::parse(bytes.data(), bytes.size(), file);
  return *ok ? cosmetics_audio::hps::decode(file) : cosmetics_audio::hps::Pcm();
}
static double rms(const std::vector<int16_t>& v, size_t from, size_t to) {
  double sum = 0;
  for (size_t i = from; i < to && i < v.size(); ++i) sum += (double)v[i] * v[i];
  return std::sqrt(sum / (double)std::max<size_t>(1, to - from)) / 32768.0;
}

int main() {
  const fs::path root = fs::temp_directory_path() / "melee_port_audio_library_test";
  std::error_code ec;
  fs::remove_all(root, ec);
  fs::create_directories(root / "files", ec);
  const fs::path audio = root / "cosmetics" / "audio";
  lib::open(audio.u8string());
  EXPECT(lib::count() == 0);
  EXPECT(fs::exists(fs::u8path(lib::import_folder())));

  // ---- a plain WAV, quiet: levelled up, looping from its start
  make_wav(root / "files" / "night_drive (final mix).wav", 44100, 4.0, 0.1);
  EXPECT(lib::add((root / "files" / "night_drive (final mix).wav").u8string()));
  lib::wait();
  std::vector<lib::Done> done = lib::take_done();
  EXPECT(done.size() == 1 && done[0].error.empty() && done[0].added && !done[0].id.empty());
  const std::string a = done.empty() ? std::string() : done[0].id;
  lib::Song s;
  EXPECT(lib::find(a, s));
  EXPECT(s.name == "night drive (final m");   // 20 letters, the underscore a space
  EXPECT(s.kind == "WAV" && s.level && s.loop && !s.stale);
  EXPECT(std::abs((int)s.source_samples - 128000) <= 2 && s.samples == s.source_samples && s.loop_at == 0);
  EXPECT(s.wave.size() == (size_t)lib::kWaveColumns && s.bytes > 0 && fs::file_size(audio / (a + ".hps"), ec) == s.bytes);
  EXPECT(fs::exists(audio / (a + ".src")) && fs::exists(audio / (a + ".json")));
  EXPECT(s.lufs < -20.0f && s.gain_db > 6.0f);   // a tone at a tenth of full scale is far under the game's music
  bool ok = false;
  cosmetics_audio::hps::Pcm p = song_sound(a, &ok);
  EXPECT(ok && p.size() == s.samples && p.loop_start == 0);
  const double loud = cosmetics_audio::loudness::measure(p.left, p.right, 32000);
  EXPECT(std::fabs(loud - cosmetics_audio::loudness::kGameLufs) < 0.5);
  std::printf("a quiet tone, levelled: %.2f LUFS in the song (the game: %.1f), %+.1f dB\n", loud, cosmetics_audio::loudness::kGameLufs, s.gain_db);

  // ---- settings: the level off and 6 dB down, written again
  const uint64_t gen = lib::generation();
  s.level = false; s.volume = -6;
  EXPECT(lib::set(s) && lib::generation() != gen);
  EXPECT(lib::find(a, s) && s.stale);
  EXPECT(lib::write(a));
  lib::wait();
  done = lib::take_done();
  EXPECT(done.size() == 1 && done[0].error.empty() && !done[0].added && done[0].id == a);
  EXPECT(lib::find(a, s) && !s.stale && std::fabs(s.gain_db + 6.0f) < 0.01f);
  p = song_sound(a, &ok);
  EXPECT(ok && std::fabs(rms(p.left, 8000, 100000) - 0.1 * 0.7071 * 0.5012) < 0.003);
  // ---- loop off and a second cut from the end
  s.loop = false; s.cut = 10;
  EXPECT(lib::set(s) && lib::write(a));
  lib::wait();
  lib::take_done();
  EXPECT(lib::find(a, s) && s.loop_at == lib::kNoLoop && std::abs((int)s.samples - 96000) <= 2);
  p = song_sound(a, &ok);
  EXPECT(ok && p.loop_start == cosmetics_audio::hps::kNoLoop && p.size() == s.samples);
  // ---- a cut longer than the song leaves half a second
  s.cut = lib::kCutMost;
  EXPECT(lib::set(s) && lib::write(a));
  lib::wait();
  lib::take_done();
  EXPECT(lib::find(a, s) && s.samples == lib::kShortest);
  // ---- a new name alone writes nothing again
  s.name = "Night Drive";
  EXPECT(lib::set(s) && lib::find(a, s) && s.name == "Night Drive" && !s.stale);

  // ---- a WAV with its own loop mark, at 48 kHz, loud: brought down
  make_wav(root / "files" / "loop.wav", 48000, 3.0, 0.9, 48000);
  EXPECT(lib::add((root / "files" / "loop.wav").u8string()));
  lib::wait();
  done = lib::take_done();
  EXPECT(done.size() == 1 && done[0].error.empty());
  const std::string b = done.empty() ? std::string() : done[0].id;
  lib::Song t;
  EXPECT(lib::find(b, t) && t.loop_start == 32000 && t.gain_db < 0.0f);
  EXPECT(t.loop_at >= 32000 && t.loop_at < 32056 && t.loop_at % 56 == 0 && t.samples - t.loop_at == t.source_samples - 32000 - (t.source_samples - t.loop_end > 0 && t.loop_end ? t.source_samples - t.loop_end : 0));
  p = song_sound(b, &ok);
  EXPECT(ok && p.loop_start == t.loop_at);
  std::printf("a WAV's own loop at 1 s of 48 kHz: the song goes back to sample %u (%u of silence in front)\n", t.loop_at, t.loop_at - 32000);

  // ---- the loop editor's: the song's whole sound, and an End mark that holds with the loop off
  EXPECT(lib::read(b));
  lib::wait();
  done = lib::take_done();
  EXPECT(done.size() == 1 && done[0].read && done[0].error.empty() && done[0].id == b);
  std::shared_ptr<const lib::Sound> snd = lib::sound();
  EXPECT(snd && snd->id == b && snd->frames == t.source_samples && snd->stereo.size() == snd->frames * 2);
  EXPECT(snd && snd->low.size() == (snd->frames + 255) / 256 && snd->high.size() == snd->low.size());
  if (snd) {
    bool inside = true;
    for (size_t i = 0; i < snd->frames; ++i) inside = inside && snd->stereo[i * 2] >= snd->low[i / 256] && snd->stereo[i * 2] <= snd->high[i / 256] && snd->stereo[i * 2 + 1] <= snd->high[i / 256];
    EXPECT(inside);
    EXPECT(std::fabs(rms(std::vector<int16_t>(p.left.begin() + 40000, p.left.begin() + 60000), 0, 20000) * 32768.0 - std::sqrt([&] { double s = 0; for (size_t i = 40000; i < 60000; ++i) s += (double)snd->stereo[(i - (t.loop_at - 32000)) * 2] * snd->stereo[(i - (t.loop_at - 32000)) * 2]; return s / 20000.0; }())) < 400.0);   // as loud as the written song
  }
  t.loop = false; t.loop_start = 16000; t.loop_end = 64000;
  EXPECT(lib::set(t) && lib::write(b));
  lib::wait();
  lib::take_done();
  EXPECT(lib::find(b, t) && t.samples == 64000 && t.loop_at == lib::kNoLoop);
  t.loop = true;
  EXPECT(lib::set(t) && lib::write(b));
  lib::wait();
  lib::take_done();
  EXPECT(lib::find(b, t) && t.loop_at >= 16000 && t.loop_at < 16056 && t.samples - t.loop_at == 48000);
  lib::forget();
  EXPECT(!lib::sound());

  // ---- not a song: refused, nothing left behind
  { std::ofstream f(root / "files" / "notes.wav", std::ios::binary); f << "this is not a sound file at all, only words"; }
  EXPECT(lib::add((root / "files" / "notes.wav").u8string()));
  EXPECT(lib::add((root / "files" / "missing.mp3").u8string()));
  lib::wait();
  done = lib::take_done();
  EXPECT(done.size() == 2 && !done[0].error.empty() && !done[1].error.empty() && done[0].id.empty());
  if (done.size() == 2) std::printf("refused: \"%s\" and \"%s\"\n", done[0].error.c_str(), done[1].error.c_str());
  EXPECT(lib::count() == 2);
  size_t files = 0;
  for (fs::directory_iterator it(audio, ec), end; it != end; it.increment(ec)) ++files;
  EXPECT(files == 6);

  // ---- the import folder
  const fs::path import = fs::u8path(lib::import_folder());
  fs::copy_file(root / "files" / "loop.wav", import / "loop.wav", ec);
  make_wav(import / "new one.WAV", 32000, 1.0, 0.3);
  { std::ofstream f(import / "readme.txt"); f << "x"; }
  std::vector<lib::Waiting> w = lib::waiting();
  EXPECT(w.size() == 2 && w[0].name == "loop.wav" && !w[0].fresh && w[1].name == "new one.WAV" && w[1].fresh);

  // ---- read again from disk: the same
  lib::open(audio.u8string());
  std::vector<lib::Song> all = lib::list();
  EXPECT(all.size() == 2 && all[0].name == "loop" && all[1].name == "Night Drive");
  lib::Song s2;
  EXPECT(lib::find(a, s2) && s2.samples == s.samples && s2.cut == s.cut && s2.volume == -6 && !s2.level && !s2.loop && s2.wave == s.wave && s2.bytes == s.bytes);
  // A song left stale (the program closed before it was written) is written when the library opens.
  s2.cut = 0;
  EXPECT(lib::set(s2));
  lib::close();
  lib::open(audio.u8string());
  lib::wait();
  EXPECT(lib::find(a, s2) && !s2.stale && std::abs((int)s2.samples - 128000) <= 2);
  // A damaged settings file is not a song; a song without its .hps is not listed.
  { std::ofstream f(audio / "zzzz.json", std::ios::binary); f << "{\"name\": 5, \"samples\": \"many\"}"; }
  { std::ofstream f(audio / "bad name!.json", std::ios::binary); f << "{}"; }
  lib::open(audio.u8string());
  EXPECT(lib::count() == 2);

  // ---- delete
  EXPECT(lib::remove(b) && !lib::find(b, t) && !fs::exists(audio / (b + ".hps")) && !fs::exists(audio / (b + ".src")) && !fs::exists(audio / (b + ".json")));
  EXPECT(!lib::remove(b) && lib::count() == 1);
  EXPECT(lib::waiting().size() == 2 && lib::waiting()[0].fresh);   // loop.wav can be added again

  lib::close();
  fs::remove_all(root, ec);
  std::printf("%d checks, %d failed\n", g_checks, g_failed);
  return g_failed ? 1 : 0;
}
