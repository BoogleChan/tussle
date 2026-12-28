// SPDX-License-Identifier: GPL-2.0-or-later
// Cosmetics > Audio's Results list in the jukebox (jukebox.h, after()): a song file that starts by itself when the
// song the game started has played to its end. The disc is stood in for by one short song that does not loop.
// Run: jukebox_after_test <a folder to write two small files in>
#include "../runtime/hle/jukebox.cpp"
#include <cstdio>

namespace {
using Bytes = std::vector<uint8_t>;
void set32(Bytes& file, size_t at, uint32_t value) { for (int k = 0; k < 4; ++k) file[at + k] = (uint8_t)(value >> (24 - 8 * k)); }
// Two blocks of 0x40 bytes of frames each (4 frames a channel, 56 samples): 112 frames at 32 kHz.
Bytes song(uint32_t last_next, uint8_t sound) {
  Bytes file(0x140, 0);
  std::memcpy(file.data(), " HALPST\0", 8);
  set32(file, 8, 32000); set32(file, 12, 2);
  set32(file, 0x80, 0x40); set32(file, 0x88, 0xE0);
  set32(file, 0xE0, 0x40); set32(file, 0xE8, last_next);
  for (size_t at : {0xA0, 0xC0, 0x100, 0x120}) { file[at] = 0x08; for (int k = 1; k < 8; ++k) file[at + k] = sound; }   // scale 256, loud enough to see
  return file;
}
const Bytes g_theme = song(0xFFFFFFFFu, 0x17), g_other = song(0x80, 0x17);   // the theme plays once; the other loops
int g_checks = 0, g_failed = 0;
#define EXPECT(x) do { ++g_checks; if (!(x)) { ++g_failed; std::printf("FAILED line %d: %s\n", __LINE__, #x); } } while (0)
namespace jb = slippi::jukebox;
// Plays `frames` and says whether any of it sounded.
bool heard(size_t frames) {
  std::vector<float> out(frames * 2, 0.0f);
  jb::mix(out.data(), frames, 1.0, 32000.0, 32000);
  for (float v : out) if (v != 0.0f) return true;
  return false;
}
void settle() { std::this_thread::sleep_for(std::chrono::milliseconds(250)); }   // the worker reads and decodes
}  // namespace

namespace host {
void log(const char*, ...) {}
bool disc_read(uint32_t offset, void* out, uint32_t size) {
  const Bytes& f = offset == 0x1000 ? g_theme : g_other;
  if (size != f.size()) return false;
  std::memcpy(out, f.data(), size);
  return true;
}
void sim_cost_add(int, double) {}
const double tsc_seconds = 0.0;
}  // namespace host

int main(int argc, char** argv) {
  const std::string folder = argc > 1 ? argv[1] : ".";
  const std::string mine = folder + "/after_mine.hps", cut = folder + "/after_cut.hps";
  { std::ofstream f(mine, std::ios::binary); const Bytes b = song(0x80, 0x71); f.write((const char*)b.data(), (std::streamsize)b.size()); }
  { std::ofstream f(cut, std::ios::binary); f.write("nothing", 7); }
  const uint32_t size = (uint32_t)g_theme.size();

  // Nothing set: the theme plays to its end and the jukebox is silent, as the game's results screen is.
  jb::start_song(0x1000, size); settle();
  EXPECT(heard(64) && jb::sounding());
  heard(4000);
  EXPECT(!jb::sounding() && !heard(64));

  // A song set to follow the theme: it starts when the theme ends, and goes on (it loops).
  jb::after(0x1000, mine);
  jb::start_song(0x1000, size); settle();
  EXPECT(heard(64));
  heard(200);                       // past the theme's 112 frames
  EXPECT(jb::sounding() && heard(64));
  for (int i = 0; i < 50; ++i) heard(1000);
  EXPECT(jb::sounding() && heard(64));
  // The game's next stop ends it, as any song.
  jb::stop();
  heard(4000);
  EXPECT(!jb::sounding() && !heard(64));
  // The game's next song takes its place.
  jb::start_song(0x1000, size); settle();
  heard(400);
  EXPECT(jb::sounding());
  jb::start_song(0x2000, size); settle();
  heard(4000);
  uint32_t at = 0, n = 0;
  EXPECT(jb::sounding() && jb::current_song(&at, &n) && at == 0x2000);
  jb::stop(); heard(4000);

  // Another song than the one named is not followed (this one loops by itself; stop, and silence).
  jb::after(0x3000, mine);
  jb::start_song(0x1000, size); settle();
  heard(4000);
  EXPECT(!jb::sounding());
  // A file that cannot be read: the theme plays, then silence; nothing crashes.
  jb::after(0x1000, cut);
  jb::start_song(0x1000, size); settle();
  EXPECT(heard(64));
  heard(4000);
  EXPECT(!jb::sounding());
  jb::after(0x1000, folder + "/not_there.hps");
  jb::start_song(0x1000, size); settle();
  heard(4000);
  EXPECT(!jb::sounding());
  // after_nothing(): back to the game's silence.
  jb::after(0x1000, mine);
  jb::after_nothing();
  jb::start_song(0x1000, size); settle();
  heard(4000);
  EXPECT(!jb::sounding());
  // A song that loops never ends: nothing follows it (the song set would be heard as a change; the level stays).
  jb::after(0x2000, mine);
  jb::start_song(0x2000, size); settle();
  heard(4000);
  EXPECT(jb::sounding());
  jb::stop(); heard(4000);

  // ---- a fighter's victory theme from the player's songs: the file (it loops) plays once in the theme's place,
  // and the Results list's song follows it.
  jb::after_nothing();
  jb::replace(0x1000, mine, 0, 0, true);
  jb::start_song(0x1000, size); settle();
  EXPECT(heard(64));
  heard(4000);
  EXPECT(!jb::sounding());
  jb::after(0x1000, mine);
  jb::start_song(0x1000, size); settle();
  heard(4000);
  EXPECT(jb::sounding());
  jb::stop(); heard(4000);
  // Without `once` the same file loops, as a credits' song does.
  jb::after_nothing();
  jb::replace(0x1000, mine, 0, 0);
  jb::start_song(0x1000, size); settle();
  heard(4000);
  EXPECT(jb::sounding());
  jb::stop(); heard(4000);
  jb::replace_nothing();

  std::printf("%d checks, %d failed\n", g_checks, g_failed);
  return g_failed ? 1 : 0;
}
