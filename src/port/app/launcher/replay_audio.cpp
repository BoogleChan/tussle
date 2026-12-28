// The replay page's music and sound (replay_audio.h).
// SPDX-License-Identifier: GPL-2.0-or-later
#include "replay_audio.h"

#include <algorithm>
#include <atomic>
#include <memory>
#include <thread>

#include "host.h"
#include "jukebox.h"
#include "match_sounds.h"
#include "../../runtime/cosmetics_audio/library.h"
#include "../../runtime/cosmetics_audio/lists.h"
#include "../../runtime/cosmetics_audio/stage_songs.h"

namespace launcher::replay_audio {
namespace {
namespace jb = slippi::jukebox;
namespace ms = match_sounds;

// A match's banks, being read or here.
struct Banks {
  uint64_t which = 0;
  bool english = true;
  std::shared_ptr<const ms::Files> files;   // set before `done`
  std::atomic<bool> done{false};
};

struct State {
  bool on = false, said = false;     // a replay is heard; the page spoke this frame
  std::string match;
  int echo = 1;
  std::shared_ptr<Banks> banks;
  bool asked = false;                // for this match's banks
  bool banks_set = false;            // the player has them
  bool holding = false;              // paused: the sounds and the song hold where they are
  bool over = false;                 // the match played to its end: the song stopped, the last sounds run out
  std::vector<std::pair<uint32_t, uint32_t>> keyed;   // the sounds that can be stopped by their key
  bool tracks[256] = {};             // the tracks something was played on
  // The song, and the game's own that it took the place of.
  bool song = false;                 // the player is ours: a song, or nothing
  bool music = false;                // ... a song
  bool had = false;
  uint32_t had_offset = 0, had_size = 0, generation = 0;
} g;

// lbaudio_ax.c's tables in main.dol: each character's banks (lbl_803BB3C0), each stage's bank and echo (s32_arr_803BB6B0).
uint64_t character_banks(int character, const DolRead& dol) {
  uint8_t b[8];
  if (character < 0 || character >= 0x21 || !dol(0x803BB3C0u + (uint32_t)character * 16 + 8, b, 8)) return 0;
  uint64_t v = 0;
  for (const uint8_t x : b) v = v << 8 | x;
  return v;
}
uint64_t stage_bank(int ground, int* echo, const DolRead& dol) {
  uint8_t b[3];
  if (ground < 0 || ground >= 0x6F || !dol(0x803BB6B0u + (uint32_t)ground * 3, b, 3)) return 0;
  *echo = b[1];
  return b[0] < ms::kBanks - 1 ? 1ull << b[0] : 0;
}

void read_banks(const ReplayHeard& now, bool english, const DiscFile& disc, const DolRead& dol) {
  // What every match has (lbAudioAx_80026F2C: the common sounds, the announcer's and the crowd's), its fighters', its stage's.
  uint64_t which = 0x0048000000000003ull | 1ull << 2;
  g.echo = 1;
  which |= stage_bank(now.ground, &g.echo, dol);
  for (const int c : now.characters) which |= character_banks(c, dol);
  g.banks_set = false;
  if (g.banks && g.banks->which == which && g.banks->english == english) return;   // the last match's will do
  auto b = std::make_shared<Banks>();
  b->which = which;
  b->english = english;
  g.banks = b;
  std::thread([b, disc] {
    host::optional_work("replay sounds", [&] {
      b->files = ms::load(disc, b->which, b->english);   // (by path: both languages' files have the same names)
    });
    if (!b->files) host::log("replay sound: the disc's sound files could not be read");
    b->done.store(true, std::memory_order_release);
  }).detach();
}

bool song_mine() { return g.song && jb::song_generation() == g.generation; }
void take() { if (!song_mine()) g.had = jb::current_song(&g.had_offset, &g.had_size); }
void taken(bool music) { g.song = true; g.music = music; g.generation = jb::song_generation(); }
void no_music() {   // the page is open and the replay has none now: not the menu's either
  if (song_mine() && !g.music) return;
  take();
  jb::stop();
  taken(false);
}
bool playable(const std::string& id) {
  cosmetics_audio::library::Song s;
  return cosmetics_audio::library::find(id, s) && !s.stale && s.bytes > 0;
}
// The stage's song, from the player's own list for the stage when it was changed (Cosmetics > Audio). Which of the two
// the match itself had is not in a replay: the main one.
void start_song(int stage) {
  const cosmetics_audio::StageSongs* songs = cosmetics_audio::stage_songs(stage);
  if (!songs) { no_music(); return; }
  take();
  const cosmetics_audio::lists::Pick pick = cosmetics_audio::lists::pick(stage, false, playable);
  std::string file;
  if (!pick.games_choice && !pick.song.empty()) file = cosmetics_audio::library::hps_path(pick.song);
  if (!file.empty()) {
    jb::start_file(file);
  } else {
    const int n = !pick.games_choice && pick.game == 1 && songs->alternate >= 0 ? songs->alternate : songs->main;
    const char* name = cosmetics_audio::game_song_file(n);
    uint32_t offset = 0, size = 0;
    if (!name || !host::disc_find_file(name, &offset, &size)) return;
    jb::start_song(offset, size);
  }
  taken(true);
}
void end_song() {
  if (song_mine()) {   // (unless the game started or stopped a song meanwhile: then that stands)
    if (g.had) jb::start_song(g.had_offset, g.had_size); else jb::stop();
  }
  g.song = g.music = false;
}
void hold(bool on) {
  if (g.holding == on) return;
  g.holding = on;
  ms::set_paused(on);
  if (song_mine()) jb::set_paused(on);
}
void silence() { if (ms::active()) ms::stop_all(); g.keyed.clear(); }
// The match is over: what holds until something stops it (a charge, a loop) ends, the rest rings out.
void stop_held() {
  for (const auto& k : g.keyed) ms::stop(k.second);
  g.keyed.clear();
  for (int t = 1; t < 256; ++t) if (g.tracks[t]) { ms::stop_track(t); g.tracks[t] = false; }
}

void play(const SoundEvent& e) {
  const auto old = e.key ? std::find_if(g.keyed.begin(), g.keyed.end(), [&](const auto& k) { return k.first == e.key; }) : g.keyed.end();
  if (old != g.keyed.end()) { ms::stop(old->second); g.keyed.erase(old); }
  if (e.id == ms::kStopSound) { if (e.track < 0) silence(); else if (!e.key) ms::stop_track(e.track); return; }
  if (!g.banks->files->has(e.id)) return;
  if (e.track > 0 && e.track < 256) g.tracks[e.track] = true;
  const uint32_t n = ms::start(e.id, e.volume, e.pan, e.track, e.channel, e.pitch);
  if (e.key) {
    if (g.keyed.size() >= 64) g.keyed.erase(g.keyed.begin());
    g.keyed.push_back({e.key, n});
  }
}
}  // namespace

void heard(const ReplayHeard& now, int mode, bool english, const DiscFile& disc, const DolRead& dol) {
  if (!disc || !dol) return;
  g.said = true;
  if (!g.on || g.match != now.match || (g.asked && g.banks->english != english)) {
    end();
    g.said = g.on = true;
    g.match = now.match;
    g.banks_set = false;
  }
  if (mode >= 2) { silence(); no_music(); return; }
  if (!g.asked) { g.asked = true; read_banks(now, english, disc, dol); }
  if (!g.banks_set && g.banks->done.load(std::memory_order_acquire)) {
    g.banks_set = true;
    if (g.banks->files) { ms::set_files(g.banks->files); ms::set_echo(g.echo); }
  }
  if (now.jumped) silence();   // what was sounding belongs to another moment
  if (now.ended) {
    if (!g.over) { g.over = true; stop_held(); no_music(); }
  } else {
    hold(!now.playing);
    if (now.playing) {
      const bool again = g.over || now.restarted;   // from the match's start: its song too
      g.over = false;
      if (mode == 1) no_music();
      else if (again || !song_mine() || !g.music) start_song(now.stage);
    }
  }
  if (now.sounds && g.banks_set && g.banks->files && !g.holding)
    for (const SoundEvent& e : *now.sounds) play(e);
}

int length(int sound) {
  return g.banks && g.banks->done.load(std::memory_order_acquire) && g.banks->files ? ms::length(*g.banks->files, sound) : 0;
}

void drawn() {
  if (g.on && !g.said) end();
  g.said = false;
}

void end() {
  if (!g.on) return;
  silence();
  hold(false);
  end_song();
  g.on = g.over = g.asked = false;
  g.match.clear();
}
}  // namespace launcher::replay_audio
