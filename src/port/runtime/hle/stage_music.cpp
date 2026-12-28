// The stage's song from the player's list, and from the room owner's in a room that shares its songs (stage_music.h).
// SPDX-License-Identifier: GPL-2.0-or-later
#include "stage_music.h"

#include <chrono>
#include <mutex>
#include <string>

#include "host.h"
#include "jukebox.h"
#include "../cosmetics_audio/library.h"
#include "../cosmetics_audio/lists.h"
#include "../cosmetics_audio/stage_songs.h"

namespace stage_music {
namespace {
namespace jb = slippi::jukebox;
using Clock = std::chrono::steady_clock;

int32_t be32s(const uint8_t* p) { return (int32_t)(((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]); }
bool song_file(int song, uint32_t* offset, uint32_t* size) {
  const char* name = cosmetics_audio::game_song_file(song);
  return name && host::disc_find_file(name, offset, size) && *size > 0;
}
// A song of the player's that can play now: there, and written since its settings last changed.
bool playable(const std::string& id) {
  cosmetics_audio::library::Song s;
  return cosmetics_audio::library::find(id, s) && !s.stale && s.bytes > 0;
}

std::mutex g_mutex;   // everything below: the game's thread loads stages, the lobby's brings the owner's word
Room g_room;
struct Loaded {       // the stage this game last loaded, while the owner's word for it may still come
  bool waiting = false;
  int stage = -1, main = -1, alternate = -1, chosen = -1;
  bool held = false;
  uint32_t from = 0, from_size = 0;
  Clock::time_point at;
} g_loaded;
bool g_menu_on = false;   // the jukebox's replacement is the Menu list's
std::function<void(const std::string&)> g_name_hook;
struct Named { bool on = false; uint32_t from = 0; std::string name; } g_named;   // what plays in the stage's song's place
uint32_t g_name_shown = 0;   // the stage song whose name was shown last
void show_name(const std::string& name) {
  if (!name.empty() && g_name_hook && cosmetics_audio::lists::song_name_on()) g_name_hook(name);
}
bool g_fighter_on = false;   // ... a fighter's victory or credits list's
struct Word { bool have = false; int stage = -1; bool held = false; int kind = 0; std::string hash, name; Clock::time_point at; } g_word;

// The jukebox told what plays in the chosen song's place. False: nothing could be set (a file that is not here).
bool put(const Loaded& l, int kind, const std::string& path, const std::string& name = std::string()) {
  if (kind == kFile) {
    if (path.empty()) return false;
    jb::replace(l.from, path, 0, 0);
    g_named = {true, l.from, name};
    return true;
  }
  const int song = kind == kAlternate && l.alternate >= 0 ? l.alternate : kind == kGamesChoice ? l.chosen : l.main;
  uint32_t to = 0, to_size = 0;
  if (song == l.chosen || !song_file(song, &to, &to_size)) { jb::replace_nothing(); g_named = Named(); }   // what the game chose anyway
  else { jb::replace(l.from, std::string(), to, to_size); const char* title = song_title(song); g_named = {true, l.from, title ? title : ""}; }
  return true;
}
// This PC's own list for the stage: what it comes to, and the file when it is one of the player's songs.
int own_pick(const Loaded& l, std::string* path, std::string* name) {
  const cosmetics_audio::lists::Pick pick = cosmetics_audio::lists::pick(l.stage, l.held, playable);
  if (pick.games_choice) return kGamesChoice;
  if (pick.song.empty()) return pick.game == 1 && l.alternate >= 0 ? kAlternate : kMain;
  *path = cosmetics_audio::library::hps_path(pick.song);
  { cosmetics_audio::library::Song s; if (cosmetics_audio::library::find(pick.song, s)) *name = s.name; }
  return path->empty() ? kGamesChoice : kFile;
}
// The owner's word for the stage just loaded: the song it names, when this PC can play it.
bool follow(const Loaded& l, const Word& w) {
  std::string path;
  if (w.kind == kFile) {
    path = g_room.file_path ? g_room.file_path(w.hash) : std::string();
    if (path.empty()) { host::log("stage music: the room's song has not arrived here: this PC's own pick plays"); return false; }
  }
  if (!put(l, w.kind, path, w.name)) return false;
  host::log("stage music: stage %d: the room owner's pick (%s)", l.stage, w.kind == kFile ? "a song of theirs" : w.kind == kAlternate ? "the alternate" : w.kind == kMain ? "the main song" : "the game's choice");
  return true;
}
}  // namespace

void set_name_hook(std::function<void(const std::string&)> show) { std::lock_guard<std::mutex> lock(g_mutex); g_name_hook = std::move(show); }
const char* song_title(int song) {
  // The sound test's names for the stages' songs, by the song's file.
  static const struct { const char* file; const char* title; } kTitles[] = {
      {"akaneia.hps", "Fire Emblem"}, {"baloon.hps", "Balloon Fight"}, {"bigblue.hps", "Big Blue"}, {"castle.hps", "Princess Peach's Castle"},
      {"corneria.hps", "Corneria"}, {"docmari.hps", "Dr. Mario"}, {"flatzone.hps", "Flat Zone"}, {"fourside.hps", "Fourside"},
      {"garden.hps", "Jungle Japes"}, {"greatbay.hps", "Great Bay"}, {"greens.hps", "Green Greens"}, {"hyaku.hps", "Multi-Man Melee 1"},
      {"hyaku2.hps", "Multi-Man Melee 2"}, {"icemt.hps", "Icicle Mountain"}, {"inis1_01.hps", "Mushroom Kingdom"}, {"inis2_01.hps", "Mushroom Kingdom II"},
      {"izumi.hps", "Fountain of Dreams"}, {"kongo.hps", "Kongo Jungle"}, {"kraid.hps", "Brinstar Depths"}, {"mrider.hps", "Mach Rider"},
      {"mutecity.hps", "Mute City"}, {"old_dk.hps", "Kongo Jungle N64"}, {"old_kb.hps", "Dream Land N64"}, {"old_ys.hps", "Yoshi's Island N64"},
      {"onetto.hps", "Mother"}, {"onetto2.hps", "Mother 2"}, {"pokesta.hps", "Battle Theme"}, {"pstadium.hps", "Pokemon Stadium"},
      {"pura.hps", "Poke Floats"}, {"rcruise.hps", "Rainbow Cruise"}, {"saria.hps", "Saria's Song"}, {"shrine.hps", "Temple"},
      {"smari3.hps", "Super Mario Bros. 3"}, {"sp_end.hps", "Final Destination"}, {"sp_zako.hps", "Battlefield"}, {"venom.hps", "Venom"},
      {"yorster.hps", "Yoshi's Island"}, {"ystory.hps", "Yoshi's Story"}, {"zebes.hps", "Brinstar"},
  };
  const char* file = cosmetics_audio::game_song_file(song);
  if (!file) return nullptr;
  for (const auto& t : kTitles) if (std::string(file) == t.file) return t.title;
  return nullptr;
}

void set_room(Room room) { std::lock_guard<std::mutex> lock(g_mutex); g_room = std::move(room); }

void on_stage(const uint8_t* payload, uint32_t size) {
  std::lock_guard<std::mutex> lock(g_mutex);
  jb::replace_nothing();
  g_menu_on = false;
  g_fighter_on = false;
  g_named = Named();
  g_name_shown = 0;
  jb::release();
  g_loaded = Loaded();
  if (!payload || size < 28) return;   // (a game library from before the lists: only the four songs)
  Loaded l;
  l.main = be32s(payload); l.alternate = be32s(payload + 4); l.stage = be32s(payload + 16); l.chosen = be32s(payload + 24);
  const uint32_t flags = (uint32_t)be32s(payload + 20);
  // Versus and Training's own choice only: Adventure, Classic and All-Star have songs of their own for a stage.
  if ((flags & 0x30) || l.chosen < 0 || !cosmetics_audio::stage_songs(l.stage)) return;
  l.held = (flags & 0x40) != 0;
  if (!song_file(l.chosen, &l.from, &l.from_size)) return;
  l.at = Clock::now();
  const Role role = g_room.role ? g_room.role() : kAlone;
  std::string path, name;
  const int kind = own_pick(l, &path, &name);
  if (kind != kGamesChoice) {
    put(l, kind, path, name);
    host::log("stage music: stage %d%s: %s", l.stage, l.held ? " (L or R held)" : "", kind == kFile ? "one of the player's songs" : kind == kAlternate ? "the list plays the alternate" : "the list plays the main song");
  }
  if (role == kOwner && g_room.tell) {
    // Everyone in the room hears this roll. A song of the player's goes by its file's hash, as file sync names it.
    std::string hash;
    if (kind == kFile) hash = g_room.hash_of ? g_room.hash_of(path) : std::string();
    if (kind == kFile && hash.empty()) host::log("stage music: the song could not be named for the room: the others hear their own pick");
    else g_room.tell(l.stage, l.held, kind, hash, kind == kFile ? name : std::string());
    return;
  }
  if (role != kFollows) return;
  // The owner's word: here already (its stage loaded first), or awaited with the song held back. Until it comes the
  // jukebox has this PC's own pick, which plays if the wait runs out.
  if (g_word.have && g_word.stage == l.stage && g_word.held == l.held && l.at - g_word.at < std::chrono::milliseconds(kEarlyMs)) {
    const Word w = g_word;
    g_word.have = false;
    follow(l, w);
    return;
  }
  g_word.have = false;
  l.waiting = true;
  g_loaded = l;
  jb::hold(l.from, kWaitMs);
}

void on_song(uint32_t offset, uint32_t size) {
  (void)size;
  // The game's menu songs on the disc: Menu 1, Menu 2, and the third that General Codes' random menu music adds.
  static const int kSongs[3] = {52, 54, 53};
  static uint32_t at[3] = {};
  static bool looked = false;
  // The winners' victory themes (gm_1601.c, ckind_victory_themes): the results screen's only music.
  static const int kThemes[] = {13, 14, 15, 16, 17, 19, 20, 21, 22, 23, 24, 25, 29};
  static uint32_t themes[sizeof kThemes / sizeof kThemes[0]] = {};
  static uint32_t titled[cosmetics_audio::kGameSongs] = {};   // the songs with a name: where each is on the disc
  std::lock_guard<std::mutex> lock(g_mutex);
  if (!looked) {
    uint32_t t = 0;
    for (size_t i = 0; i < sizeof kThemes / sizeof kThemes[0]; ++i) if (!song_file(kThemes[i], &themes[i], &t)) themes[i] = 0;
    for (int i = 0; i < cosmetics_audio::kGameSongs; ++i) if (!song_title(i) || !song_file(i, &titled[i], &t)) titled[i] = 0;
    uint32_t n = 0;
    looked = true;
    for (int i = 0; i < 3; ++i) if (!song_file(kSongs[i], &at[i], &n)) { at[i] = 0; if (i < 2) looked = false; }
  }
  if (!offset) return;
  // A stage's song: its name, once (while the room owner's word is awaited, room_said shows it).
  for (int i = 0; i < cosmetics_audio::kGameSongs; ++i) {
    if (titled[i] != offset) continue;
    if (g_name_shown != offset && !(g_loaded.waiting && g_loaded.from == offset)) {
      g_name_shown = offset;
      show_name(g_named.on && g_named.from == offset ? g_named.name : std::string(song_title(i)));
    }
    return;
  }
  for (const uint32_t theme : themes) {
    if (theme != offset) continue;
    g_name_shown = 0;
    // The Results list: a song of the player's starts when the theme is over; "no music" leaves the game's silence.
    const cosmetics_audio::lists::Pick pick = cosmetics_audio::lists::pick(cosmetics_audio::lists::kResults, false, playable);
    const std::string path = pick.games_choice || pick.song.empty() ? std::string() : cosmetics_audio::library::hps_path(pick.song);
    if (path.empty()) { jb::after_nothing(); return; }
    jb::after(offset, path);
    host::log("results music: one of the player's songs after the victory theme");
    return;
  }
  if (offset != at[0] && offset != at[1] && offset != at[2]) return;
  g_name_shown = 0;
  const auto games = [&] { if (g_menu_on) jb::replace_nothing(); g_menu_on = false; };
  const cosmetics_audio::lists::Pick pick = cosmetics_audio::lists::pick(cosmetics_audio::lists::kMenu, false, playable);
  if (pick.games_choice) { games(); return; }
  if (pick.song.empty()) {
    uint32_t to = 0, to_size = 0;
    const int song = cosmetics_audio::lists::game_song(cosmetics_audio::lists::kMenu, pick.game);
    if (!song_file(song, &to, &to_size) || to == offset) { games(); return; }
    jb::replace(offset, std::string(), to, to_size);
    host::log("menu music: the list plays Menu %d", pick.game + 1);
  } else {
    const std::string path = cosmetics_audio::library::hps_path(pick.song);
    if (path.empty()) { games(); return; }
    jb::replace(offset, path, 0, 0);
    host::log("menu music: one of the player's songs");
  }
  g_menu_on = true;
  g_fighter_on = false;
}

void on_fighter(const uint8_t* payload, uint32_t size) {
  if (!payload || size < 12) return;
  const int which = be32s(payload), fighter = cosmetics_audio::lists::fighter_of(be32s(payload + 4)), song = be32s(payload + 8);
  if ((which != 0 && which != 1) || fighter < 0) return;
  std::lock_guard<std::mutex> lock(g_mutex);
  const auto games = [&] { if (g_fighter_on) jb::replace_nothing(); g_fighter_on = false; };
  uint32_t from = 0, from_size = 0;
  if (!song_file(song, &from, &from_size)) { games(); return; }
  // A room's match: the winner's own victory song (their profile's), for everyone who has it, before this PC's lists.
  if (which == 0 && size >= 16 && g_room.winner_song) {
    const int port = be32s(payload + 12);
    const std::string theirs = g_room.winner_song(port);
    if (!theirs.empty()) {
      jb::replace(from, theirs, 0, 0, true);
      g_fighter_on = true;
      g_menu_on = false;
      host::log("fighter music: the winner's own victory song (port %d)", port + 1);
      return;
    }
  }
  const int list = (which ? cosmetics_audio::lists::kCreditsBase : cosmetics_audio::lists::kVictoryBase) + fighter;
  const cosmetics_audio::lists::Pick pick = cosmetics_audio::lists::pick(list, false, playable);
  const std::string path = pick.games_choice || pick.song.empty() ? std::string() : cosmetics_audio::library::hps_path(pick.song);
  if (path.empty()) { games(); return; }
  jb::replace(from, path, 0, 0, which == 0);
  g_fighter_on = true;
  g_menu_on = false;
  host::log("fighter music: fighter %d: one of the player's songs as the %s", fighter, which ? "credits' song" : "victory theme");
}

void room_said(int stage, bool held, int kind, const std::string& hash, const std::string& name) {
  if (kind < kGamesChoice || kind > kFile || hash.size() > 64 || name.size() > 64) return;
  std::lock_guard<std::mutex> lock(g_mutex);
  Word w;
  w.have = true; w.stage = stage; w.held = held; w.kind = kind; w.hash = hash; w.name = name; w.at = Clock::now();
  const Loaded l = g_loaded;
  if (!(l.waiting && l.stage == stage && l.held == held && w.at - l.at < std::chrono::milliseconds(kLateMs))) { g_word = w; return; }   // for a stage not loaded here yet
  g_loaded.waiting = false;
  const bool in_time = w.at - l.at < std::chrono::milliseconds(kWaitMs);
  const bool followed = follow(l, w);
  if (followed && g_named.on && g_named.from == l.from && g_name_shown != l.from) { g_name_shown = l.from; show_name(g_named.name); }
  if (followed && !in_time) {
    // The wait ran out and this PC's own pick is playing: change over, if the stage's song is still the one playing.
    uint32_t now = 0, now_size = 0;
    if (jb::current_song(&now, &now_size) && now == l.from) jb::start_song(l.from, l.from_size);
  }
  jb::release();
}

}  // namespace stage_music
