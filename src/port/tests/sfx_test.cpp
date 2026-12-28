// SPDX-License-Identifier: GPL-2.0-or-later
// Cosmetics > Audio > Sound effects (runtime/cosmetics_audio/sfx.h) on the disc's own files: a folder with the disc's
// files as they are on it (SmSt.dat, audio/us/*.ssm, audio/*.ssm, the two smash2.sem) as argv[1], a folder to write in
// as argv[2]. Without them only the pure parts run (the build's own run has no disc).
#include "../runtime/cosmetics_audio/hps_file.cpp"
#include "../runtime/cosmetics_audio/sfx.cpp"
#include <cstdio>

static int g_checks = 0, g_failed = 0;
#define EXPECT(x) do { ++g_checks; if (!(x)) { ++g_failed; std::printf("FAILED line %d: %s\n", __LINE__, #x); } } while (0)
namespace S = cosmetics_audio::sfx;
namespace H = cosmetics_audio::hps;
using Bytes = std::vector<uint8_t>;
static std::string g_disc;
static bool disc(const std::string& path, Bytes& out) {
  std::ifstream f(std::filesystem::u8path(g_disc + "/" + path), std::ios::binary);
  if (!f) return false;
  out.assign((std::istreambuf_iterator<char>(f)), {});
  return true;
}
static double alike(const std::vector<float>& a, const std::vector<float>& b, size_t n) {
  double ab = 0, aa = 0, bb = 0;
  for (size_t i = 0; i < n && i < a.size() && i < b.size(); ++i) { ab += (double)a[i] * b[i]; aa += (double)a[i] * a[i]; bb += (double)b[i] * b[i]; }
  return aa > 0 && bb > 0 ? ab / std::sqrt(aa * bb) : 0;
}

int main(int argc, char** argv) {
  // ---- the pure parts
  {
    std::vector<float> tone(32000);
    for (size_t i = 0; i < tone.size(); ++i) tone[i] = (float)(8000 * std::sin(6.2831853 * 440 * i / 32000.0));
    for (uint32_t to : {8000u, 12000u, 22050u, 44100u, 48000u}) {
      const std::vector<float> r = S::resample(tone, 32000, to);
      EXPECT(std::abs((long long)r.size() - (long long)to) <= 1);
      int crossings = 0;
      double peak = 0;
      for (size_t i = to / 10; i + to / 10 < r.size(); ++i) { crossings += r[i - 1] < 0 && r[i] >= 0; peak = std::max(peak, (double)std::fabs(r[i])); }
      EXPECT(std::abs(crossings - 352) <= 2 && peak > 7600 && peak < 8400);   // 440 Hz over 0.8 s, as loud
    }
    EXPECT(S::resample(tone, 32000, 32000) == tone && S::resample({}, 32000, 8000).empty());
    EXPECT(S::label_of(510039, "SFXnr_go") == "GO!" && S::label_of(174, "SFX_cs_mv") == "Move");
    EXPECT(S::label_of(110031, "SFXv_fox_comeon") == "Come on!" && S::label_of(110040, "SFXv_fox_huttobi1") == "Sent flying 1" && S::label_of(110055, "SFXv_fox_jump") == "Jump");
    EXPECT(S::label_of(110070, "SFX_fox_reflect") == "Reflect (move)" && S::label_of(123456, "") == "Sound 123456" && S::label_of(510005, "SFXnr_fox") == "Fox");
  }
  if (argc < 3) { std::printf("%d checks, %d failed (no disc folder: the rest was left out)\n", g_checks, g_failed); return g_failed ? 1 : 0; }
  g_disc = argv[1];
  const std::string out = argv[2];
  std::filesystem::remove_all(std::filesystem::u8path(out + "/sfx_test"));
  S::open(out + "/sfx_test");
  EXPECT(S::open_disc(disc, true) && S::ready());
  // ---- the lists: one row a sample, with the disc's names
  const std::vector<S::Info> ann = S::group(S::kAnnouncer), menus = S::group(S::kMenus), fox = S::group(2), sheik = S::group(19);
  std::printf("announcer %zu sounds, menus %zu, Fox %zu\n", ann.size(), menus.size(), fox.size());
  EXPECT(ann.size() > 80 && menus.size() == 10 && fox.size() > 30 && fox.size() < 150 && sheik.empty());
  int go = -1, also = 0, loops = 0;
  for (const S::Info& i : ann) { if (i.label == "GO!") go = i.id; EXPECT(i.samples > 0 && i.rate >= 8000 && !i.name.empty()); }
  for (const S::Info& i : fox) { also += i.also; loops += i.loops; }
  EXPECT(go == 510039 && also > 20);   // (Fox's big and small voices are the normal one's sample)
  for (int f = 0; f < 26; ++f) EXPECT(f == 19 || S::group(f).size() > 10);
  S::Info info;
  EXPECT(S::info(go, info) && info.channels == 1 && info.samples > 4000 && !info.loops && !info.mine && info.name == "SFXnr_go");
  const auto game = S::hear_game(go);
  EXPECT(game && game->size() > 8000 && !S::hear_mine(go));
  // ---- a song to make sounds from: 3 s, a rising tone left, a steady one right
  H::Pcm song;
  song.left.resize(96000); song.right.resize(96000);
  for (size_t i = 0; i < 96000; ++i) {
    const double t = i / 32000.0;
    song.left[i] = (int16_t)(9000 * std::sin(6.2831853 * (300 + 200 * t) * t));
    song.right[i] = (int16_t)(9000 * std::sin(6.2831853 * 500 * t));
  }
  const std::string hps_path = out + "/sfx_test_song.hps";
  { const Bytes b = H::write(H::encode(song)); std::ofstream f(std::filesystem::u8path(hps_path), std::ios::binary); f.write((const char*)b.data(), (std::streamsize)b.size()); }
  // ---- "GO!" replaced
  std::string why;
  S::Mine m;
  m.id = go; m.song = "song1"; m.song_name = "Test Song";
  EXPECT(S::set(m, hps_path, &why));
  if (!why.empty()) std::printf("  (%s)\n", why.c_str());
  S::Mine back;
  EXPECT(S::mine(go, back) && back.song == "song1" && S::count(S::kAnnouncer) == 1 && S::count(S::kMenus) == 0 && S::info(go, info) && info.mine);
  const std::vector<S::Overlay> over = S::overlays();
  EXPECT(over.size() == 2 && over[0].path == "audio/us/nr_name.ssm" && over[1].path == "audio/nr_name.ssm");
  for (const S::Overlay& o : over) {
    Bytes file;
    EXPECT(disc(o.path, file) && file.size() == o.file_size && o.checks.size() == 1 && o.pieces.size() == 2);
    for (const S::Piece& c : o.checks) EXPECT(std::equal(c.bytes.begin(), c.bytes.end(), file.begin() + c.at));
    size_t changed = 0;
    for (const S::Piece& p : o.pieces) { EXPECT((size_t)p.at + p.bytes.size() <= file.size()); changed += p.bytes.size(); }
    EXPECT(changed < 60000);
  }
  // As the game will play it: the same length as the game's, and the song's sound.
  const auto own = S::hear_mine(go);
  EXPECT(own && own->size() == game->size());
  if (own) {
    std::vector<float> heard, want;
    for (size_t i = 0; i < own->size() / 2; ++i) { heard.push_back((*own)[i * 2]); want.push_back(((float)song.left[i] + (float)song.right[i]) * 0.5f); }
    std::printf("GO!: %zu samples at 32 kHz, the replacement %.4f alike to the song (1 is the same), the game's own %.4f\n", heard.size(), alike(heard, want, heard.size() - 400), alike(*game, *own, own->size()));
    EXPECT(alike(heard, want, heard.size() - 400) > 0.97 && std::fabs(alike(*game, *own, own->size())) < 0.5);
  }
  // Louder, and from a second into the song: made again.
  m.volume = 6; m.start = 10;
  EXPECT(S::set(m, hps_path, &why) && S::mine(go, back) && back.volume == 6 && back.start == 10);
  const auto louder = S::hear_mine(go);
  EXPECT(louder && own && louder->size() == own->size());
  if (louder && own) { double a = 0, b = 0; for (float v : *own) a += (double)v * v; for (float v : *louder) b += (double)v * v; std::printf("  +6 dB: %.2f times the power\n", b / a); EXPECT(b / a > 3.2 && b / a < 4.8); }
  // Kept: read again from the folder.
  S::open(out + "/sfx_test");
  EXPECT(S::mine(go, back) && back.song_name == "Test Song" && S::overlays().size() == 2);
  // Too far into the song; a sound that is not one.
  m.start = 400;
  EXPECT(!S::set(m, hps_path, &why) && !why.empty());
  S::Mine none; none.id = 549999;
  EXPECT(!S::set(none, hps_path, &why) && !S::mine(549999, back));
  EXPECT(!S::set(m, out + "/not_there.hps", &why));
  // Taken out: the game's own again.
  EXPECT(S::remove(go) && !S::mine(go, back) && S::overlays().empty() && !S::hear_mine(go) && !S::remove(go));
  // ---- every sound of every group: made, laid over its bank, and nothing else in the bank changes
  int made = 0, looping = 0, refused = 0, stereo = 0;
  m.start = 0; m.volume = 0;
  std::vector<int> groups = {S::kAnnouncer, S::kMenus};
  for (int f = 0; f < 26; ++f) groups.push_back(f);
  for (int g : groups)
    for (const S::Info& i : S::group(g)) {
      m.id = i.id;
      const auto before = S::hear_game(i.id);
      if (!S::set(m, hps_path, &why)) { if (i.loops) ++looping; else { ++refused; std::printf("  refused %d %s: %s\n", i.id, i.name.c_str(), why.c_str()); } continue; }
      ++made; stereo += i.channels == 2;
      const auto after = S::hear_mine(i.id);
      if (!after || !before || after->size() != before->size()) { EXPECT(false); std::printf("  length changed: %d %s\n", i.id, i.name.c_str()); }
    }
  std::printf("%d sounds replaced (%d of them stereo), %d loop and are left, %d refused\n", made, stereo, looping, refused);
  EXPECT(made > 1000 && refused == 0);
  // With all of them laid over: each bank keeps its size and its table of where the samples are.
  std::map<std::string, std::vector<const S::Overlay*>> by_file;
  const std::vector<S::Overlay> all = S::overlays();
  for (const S::Overlay& o : all) by_file[o.path].push_back(&o);
  size_t files = 0, clashes = 0, shared = 0;
  for (const auto& f : by_file) {
    Bytes file;
    if (!disc(f.first, file)) { EXPECT(false); continue; }
    ++files;
    std::vector<uint8_t> touched(file.size(), 0);
    for (const S::Overlay* o : f.second)
      for (const S::Piece& p : o->pieces)
        for (size_t k = 0; k < p.bytes.size(); ++k) { (f.first.compare(0, 9, "audio/us/") == 0 ? clashes : shared) += touched[p.at + k]; touched[p.at + k] = 1; }
  }
  // (Two sounds that are apart in English can be one sample in Japanese: there the later one is the one heard.)
  std::printf("%zu bank files; bytes written twice: %zu in English, %zu in Japanese\n", files, clashes, shared);
  EXPECT(files > 50 && clashes == 0);
  for (int g : groups) for (const S::Info& i : S::group(g)) S::remove(i.id);
  EXPECT(S::overlays().empty());
  std::printf("%d checks, %d failed\n", g_checks, g_failed);
  return g_failed ? 1 : 0;
}
