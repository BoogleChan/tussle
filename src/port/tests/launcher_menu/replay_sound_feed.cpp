// See replay_sound_feed.h. Compiled with the program's own host.h (build_check.sh), not the check's stand-in.
// SPDX-License-Identifier: GPL-2.0-or-later
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <thread>

#include "../../app/launcher/replay_audio.cpp"
#include "../../runtime/hle/jukebox.cpp"
#include "../../runtime/hle/match_sounds.cpp"
#include "replay_sound_feed.h"

namespace {
std::string g_folder, g_wav;
std::vector<std::string> g_names;   // a disc file's place: its number in this list, times 0x100000
std::vector<int16_t> g_sound;
uint64_t g_frames = 0;
bool g_first = true;
uint32_t g_rate = 32000;
bool read(const std::string& p, std::vector<uint8_t>& out) {
  std::ifstream f(p, std::ios::binary);
  if (!f) return false;
  out.assign(std::istreambuf_iterator<char>(f), {});
  return true;
}
}  // namespace

namespace host {
void sim_cost_add(int, double) {}
const double tsc_seconds = 0.0;
bool disc_find_file(const std::string& name, uint32_t* offset, uint32_t* size) {
  std::vector<uint8_t> b;
  if (!read(g_folder + "audio/" + name, b)) return false;
  size_t k = 0;
  while (k < g_names.size() && g_names[k] != name) ++k;
  if (k == g_names.size()) g_names.push_back(name);
  *offset = (uint32_t)(k + 1) * 0x100000u;
  *size = (uint32_t)b.size();
  return true;
}
bool disc_read(uint32_t offset, void* dst, uint32_t size) {
  std::vector<uint8_t> b;
  const size_t k = offset / 0x100000u - 1;
  if (k >= g_names.size() || !read(g_folder + "audio/" + g_names[k], b) || b.size() < size) return false;
  std::memcpy(dst, b.data(), size);
  return true;
}
}  // namespace host

namespace sound_feed {
void open(launcher::Environment& env, const std::string& disc_folder, const std::string& wav, const int* mode) {
  g_folder = disc_folder; g_wav = wav;
  // The game's own song, playing behind the menu (SOUND_GAME=<file>): put back afterwards.
  if (const char* own = std::getenv("SOUND_GAME")) { uint32_t o = 0, s = 0; if (host::disc_find_file(own, &o, &s)) slippi::jukebox::start_song(o, s); std::this_thread::sleep_for(std::chrono::milliseconds(500)); }
  const auto dol = env.dol_read;
  env.heard = [mode, dol](const launcher::ReplayHeard& now) {
    launcher::replay_audio::heard(now, *mode, true, [](const char* name, std::vector<uint8_t>& out) { return read(g_folder + name, out); }, dol);
    if (now.jumped || g_first) std::printf("sound: frame %llu: %s%s%s\n", (unsigned long long)g_frames, now.playing ? "plays" : now.ended ? "at its end" : "paused", now.jumped ? ", another place" : "", now.restarted ? ", from its start" : "");
    if (g_first || now.restarted) std::this_thread::sleep_for(std::chrono::milliseconds(1200));   // (the check runs faster than the disc is read)
    g_first = false;
  };
  env.sound_length = launcher::replay_audio::length;
}
double g_time = 1.0 / 60.0;   // when this frame is drawn; the sound goes on by the same clock
double step(double uneven) {
  static uint32_t r = 1;
  static double late = 0;
  r = r * 1664525u + 1013904223u;
  const double now = ((double)(r >> 8) / (double)(1u << 24) * 2.0 - 1.0) * uneven, dt = 1.0 / 60.0 + now - late;
  late = now;
  return g_time = std::max(0.0, dt);
}
void frame() {
  launcher::replay_audio::drawn();
  ++g_frames;
  const uint32_t rate = g_rate = std::getenv("SOUND_RATE") ? (uint32_t)std::atoi(std::getenv("SOUND_RATE")) : 32000;
  static double done = 0;
  const double before = done;
  done += g_time * rate;
  const size_t n = (size_t)done - (size_t)before;
  std::vector<float> out(n * 2, 0.0f);
  slippi::jukebox::mix(out.data(), n, 1.0, rate, rate);
  match_sounds::mix(out.data(), n, 1.0, rate, rate);
  for (const float v : out) g_sound.push_back((int16_t)std::lround(std::clamp(v, -32768.0f, 32767.0f)));
}
void close() {
  launcher::replay_audio::end();
  std::this_thread::sleep_for(std::chrono::milliseconds(500));
  for (int k = 0; k < 60; ++k) frame();
  std::ofstream f(g_wav, std::ios::binary);
  const uint32_t bytes = (uint32_t)(g_sound.size() * 2);
  const auto u32 = [&](uint32_t v) { f.write((const char*)&v, 4); };
  f.write("RIFF", 4); u32(bytes + 36); f.write("WAVEfmt ", 8); u32(16); u32(0x00020001); u32(g_rate); u32(g_rate * 4); u32(0x00100004); f.write("data", 4); u32(bytes);
  f.write((const char*)g_sound.data(), bytes);
  std::printf("sound: %.1f s in %s\n", (double)g_sound.size() / 64000.0, g_wav.c_str());
}
}  // namespace sound_feed
