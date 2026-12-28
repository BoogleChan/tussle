// SPDX-License-Identifier: GPL-2.0-or-later
// The stage's song from the player's list (runtime/hle/stage_music.h), with the host, the jukebox and the song library
// stood in for: what the jukebox is told for the game's message (gr/ground.c, command 0xEB) in each case.
#include "../runtime/cosmetics_audio/lists.cpp"
#include "../runtime/hle/stage_music.cpp"
#include <cstdarg>
#include <cstdio>

static int g_checks = 0, g_failed = 0;
#define EXPECT(x) do { ++g_checks; if (!(x)) { ++g_failed; std::printf("FAILED line %d: %s\n", __LINE__, #x); } } while (0)

// ---- stand-ins
static bool g_held = false;
static uint32_t g_held_from = 0, g_now = 0;
static int g_restarts = 0;
static struct { bool on = false; uint32_t from = 0; std::string path; uint32_t offset = 0, size = 0; bool once = false; } g_told;
namespace host {
void log(const char*, ...) {}
bool disc_find_file(const std::string& name, uint32_t* offset, uint32_t* size) {   // a song's place: its number * 0x1000
  for (int i = 0; i < cosmetics_audio::kGameSongs; ++i)
    if (name == cosmetics_audio::kGameSongFiles[i]) { *offset = 0x100000u + (uint32_t)i * 0x1000u; *size = 0x800; return true; }
  return false;
}
}  // namespace host
namespace slippi::jukebox {
void replace(uint32_t from, const std::string& path, uint32_t offset, uint32_t size, bool once) { g_told.on = true; g_told.from = from; g_told.path = path; g_told.offset = offset; g_told.size = size; g_told.once = once; }
void replace_nothing() { g_told = {}; }
static struct { bool on = false; uint32_t from = 0; std::string path; } g_then;
void after(uint32_t from, const std::string& path) { g_then.on = true; g_then.from = from; g_then.path = path; }
void after_nothing() { g_then = {}; }
void hold(uint32_t from, int) { g_held = true; g_held_from = from; }
void release() { g_held = false; }
bool current_song(uint32_t* offset, uint32_t* size) { *offset = g_now; *size = 0x800; return g_now != 0; }
void start_song(uint32_t offset, uint32_t) { ++g_restarts; g_now = offset; }
}  // namespace slippi::jukebox
namespace cosmetics_audio::library {
bool find(const std::string& id, Song& out) { if (id != "mine" && id != "stale") return false; out = Song(); out.id = id; out.bytes = 100; out.name = "My Song"; out.stale = id == "stale"; return true; }
std::string hps_path(const std::string& id) { return "songs/" + id + ".hps"; }
}  // namespace cosmetics_audio::library

static void tell(int main, int alt, int stage, uint32_t flags, int chosen, uint32_t size = 28) {
  const int v[7] = {main, alt, main, alt, stage, (int)flags, chosen};
  uint8_t p[28];
  for (int k = 0; k < 28; ++k) p[k] = (uint8_t)((uint32_t)v[k / 4] >> (24 - 8 * (k % 4)));
  stage_music::on_stage(p, size);
}
static uint32_t place(int song) { return 0x100000u + (uint32_t)song * 0x1000u; }

int main() {
  namespace L = cosmetics_audio::lists;
  const int bf = 31, bf_main = 81, bf_alt = 38;   // Battlefield
  // An unchanged list: nothing is replaced, whatever the game chose.
  tell(bf_main, bf_alt, bf, 0x05, bf_main);
  EXPECT(!g_told.on);
  // Only the player's song can play: it replaces the song the game chose.
  EXPECT(L::put(bf, false, {{"", 0, 0}, {"", 1, 0}, {"mine", -1, 100}}));
  tell(bf_main, bf_alt, bf, 0x05, bf_main);
  EXPECT(g_told.on && g_told.from == place(bf_main) && g_told.path == "songs/mine.hps");
  tell(bf_main, bf_alt, bf, 0x06, bf_alt);   // the game chose the alternate: that is the one replaced
  EXPECT(g_told.on && g_told.from == place(bf_alt) && g_told.path == "songs/mine.hps");
  // L or R held uses the other list, which is unchanged.
  tell(bf_main, bf_alt, bf, 0x46, bf_alt);
  EXPECT(!g_told.on);
  // Adventure's and All-Star's own songs (flags 0x10, 0x20), a song by fighter (-2), another game library's short
  // message, a stage that is none of the 29: left alone, and what was replaced before is cleared.
  tell(bf_main, bf_alt, bf, 0x05, bf_main);
  EXPECT(g_told.on);
  tell(bf_main, bf_alt, bf, 0x15, bf_main);
  EXPECT(!g_told.on);
  tell(bf_main, bf_alt, bf, 0x25, bf_main);
  EXPECT(!g_told.on);
  tell(bf_main, bf_alt, bf, 0x05, -2);
  EXPECT(!g_told.on);
  tell(bf_main, bf_alt, bf, 0x05, bf_main, 16);
  EXPECT(!g_told.on);
  tell(bf_main, bf_alt, 200, 0x05, bf_main);
  EXPECT(!g_told.on);
  stage_music::on_stage(nullptr, 0);
  EXPECT(!g_told.on);
  // The list says the alternate, the game chose the main: the alternate's place on the disc. The same song: nothing.
  EXPECT(L::put(bf, false, {{"", 0, 0}, {"", 1, 100}}));
  tell(bf_main, bf_alt, bf, 0x05, bf_main);
  EXPECT(g_told.on && g_told.from == place(bf_main) && g_told.path.empty() && g_told.offset == place(bf_alt) && g_told.size == 0x800);
  tell(bf_main, bf_alt, bf, 0x06, bf_alt);
  EXPECT(!g_told.on);
  // A song not written since its settings changed, or gone, is left out: with nothing else above 0 the game's stands.
  EXPECT(L::put(bf, false, {{"", 0, 0}, {"", 1, 0}, {"stale", -1, 100}, {"gone", -1, 100}}));
  tell(bf_main, bf_alt, bf, 0x05, bf_main);
  EXPECT(!g_told.on);
  // Shares hold over many stage loads.
  EXPECT(L::put(bf, false, {{"", 0, 50}, {"", 1, 0}, {"mine", -1, 50}}));
  int mine = 0;
  for (int i = 0; i < 20000; ++i) { tell(bf_main, bf_alt, bf, 0x05, bf_main); mine += g_told.on; }
  EXPECT(mine > 9500 && mine < 10500);
  std::printf("20,000 loads of a 50/50 list: the player's song %d times\n", mine);
  // ---- a room that shares its songs
  static stage_music::Role role = stage_music::kOwner;
  static struct { int n = 0, stage = 0, kind = -1; bool held = false; std::string hash, name; } said;
  stage_music::Room room;
  room.role = [] { return role; };
  room.tell = [](int stage, bool held, int kind, const std::string& hash, const std::string& name) { ++said.n; said.stage = stage; said.held = held; said.kind = kind; said.hash = hash; said.name = name; };
  room.file_path = [](const std::string& hash) { return hash == "abc" ? std::string("cache/abc.hps") : std::string(); };
  room.hash_of = [](const std::string& path) { return path == "songs/mine.hps" ? std::string("abc") : std::string(); };
  stage_music::set_room(room);
  // The owner: its own list plays here, and the room is told what it came to.
  EXPECT(L::put(bf, false, {{"", 0, 0}, {"", 1, 0}, {"mine", -1, 100}}));
  tell(bf_main, bf_alt, bf, 0x05, bf_main);
  EXPECT(g_told.on && g_told.path == "songs/mine.hps" && said.n == 1 && said.stage == bf && !said.held && said.kind == stage_music::kFile && said.hash == "abc" && !g_held);
  EXPECT(L::put(bf, false, {{"", 0, 0}, {"", 1, 100}}));
  tell(bf_main, bf_alt, bf, 0x05, bf_main);
  EXPECT(said.n == 2 && said.kind == stage_music::kAlternate && said.hash.empty());
  tell(bf_main, bf_alt, bf, 0x46, bf_alt);   // its held list is unchanged: the game's choice, said so
  EXPECT(said.n == 3 && said.kind == stage_music::kGamesChoice && said.held && !g_told.on);
  tell(bf_main, bf_alt, bf, 0x15, bf_main);  // Adventure: nothing said
  EXPECT(said.n == 3);
  // Another game of the room: its own pick is ready, the song is held back, and the owner's word replaces the pick.
  role = stage_music::kFollows;
  EXPECT(L::put(bf, false, {{"", 0, 0}, {"", 1, 100}}));   // this PC's own list would play the alternate
  tell(bf_main, bf_alt, bf, 0x05, bf_main);
  EXPECT(said.n == 3 && g_held && g_held_from == place(bf_main) && g_told.on && g_told.offset == place(bf_alt));
  stage_music::room_said(bf, false, stage_music::kFile, "abc");
  EXPECT(!g_held && g_told.on && g_told.from == place(bf_main) && g_told.path == "cache/abc.hps" && g_restarts == 0);
  // The owner says "the game's choice": this PC's own list does not play.
  tell(bf_main, bf_alt, bf, 0x05, bf_main);
  stage_music::room_said(bf, false, stage_music::kGamesChoice, "");
  EXPECT(!g_held && !g_told.on);
  // A file that has not arrived: this PC's own pick stays.
  tell(bf_main, bf_alt, bf, 0x05, bf_main);
  stage_music::room_said(bf, false, stage_music::kFile, "notyet");
  EXPECT(!g_held && g_told.on && g_told.offset == place(bf_alt));
  // A word for another stage or the other set is not this load's; a second word for the same load changes nothing.
  tell(bf_main, bf_alt, bf, 0x05, bf_main);
  stage_music::room_said(32, false, stage_music::kMain, "");
  stage_music::room_said(bf, true, stage_music::kMain, "");
  EXPECT(g_held && g_told.offset == place(bf_alt));
  stage_music::room_said(bf, false, stage_music::kMain, "");
  EXPECT(!g_held && !g_told.on);   // the main song is what the game chose
  stage_music::room_said(bf, false, stage_music::kFile, "abc");
  EXPECT(!g_told.on);
  // The owner's stage loaded first: its word is here when this game's stage loads, and no song is held back.
  stage_music::room_said(bf, false, stage_music::kFile, "abc");
  tell(bf_main, bf_alt, bf, 0x05, bf_main);
  EXPECT(!g_held && g_told.on && g_told.path == "cache/abc.hps");
  tell(bf_main, bf_alt, bf, 0x05, bf_main);   // used once: the next load waits again
  EXPECT(g_held);
  // Nonsense from the room is dropped.
  stage_music::room_said(bf, false, 9, "");
  stage_music::room_said(bf, false, stage_music::kFile, std::string(200, 'a'));
  EXPECT(g_held);
  // Not in a room that shares: as before.
  role = stage_music::kAlone;
  tell(bf_main, bf_alt, bf, 0x05, bf_main);
  EXPECT(!g_held && said.n == 3 && g_told.on && g_told.offset == place(bf_alt));
  // ---- the menus: the player's Menu list picks when the game starts one of its menu songs
  {
    const uint32_t menu1 = place(52), menu2 = place(54), menu3 = place(53);
    stage_music::on_stage(nullptr, 0);
    // An unchanged list: the game's choice, whichever it starts; another song is not looked at.
    stage_music::on_song(menu1, 0x800);
    EXPECT(!g_told.on);
    EXPECT(L::put(L::kMenu, false, {{"", 0, 0}, {"", 1, 0}, {"mine", -1, 100}}));
    stage_music::on_song(place(bf_main), 0x800);
    EXPECT(!g_told.on);
    // Only the player's song: it plays in place of whichever menu song the game starts.
    stage_music::on_song(menu1, 0x800);
    EXPECT(g_told.on && g_told.from == menu1 && g_told.path == "songs/mine.hps");
    stage_music::on_song(menu2, 0x800);
    EXPECT(g_told.on && g_told.from == menu2 && g_told.path == "songs/mine.hps");
    stage_music::on_song(menu3, 0x800);
    EXPECT(g_told.on && g_told.from == menu3);
    // A stage loads: the menus' replacement is gone; back in the menus it is rolled again.
    tell(bf_main, bf_alt, 200, 0x05, bf_main);
    EXPECT(!g_told.on);
    stage_music::on_song(menu1, 0x800);
    EXPECT(g_told.on && g_told.from == menu1);
    // Only Menu 2: the game starts Menu 1, Menu 2 plays; the game starts Menu 2 itself, nothing is replaced.
    EXPECT(L::put(L::kMenu, false, {{"", 0, 0}, {"", 1, 100}}));
    stage_music::on_song(menu1, 0x800);
    EXPECT(g_told.on && g_told.from == menu1 && g_told.path.empty() && g_told.offset == menu2);
    stage_music::on_song(menu2, 0x800);
    EXPECT(!g_told.on);
    // A song not written yet is left out; with every chance at 0 the game's choice stands.
    EXPECT(L::put(L::kMenu, false, {{"", 0, 0}, {"", 1, 0}, {"stale", -1, 100}}));
    stage_music::on_song(menu1, 0x800);
    EXPECT(!g_told.on);
    // Back to the game's own chances: unchanged, and a stage's replacement is not touched by a menu song.
    EXPECT(L::put(L::kMenu, false, L::standard(L::kMenu, false)) && !L::changed(L::kMenu, false));
    tell(bf_main, bf_alt, bf, 0x05, bf_main);
    EXPECT(g_told.on && g_told.from == place(bf_main));
    stage_music::on_song(menu1, 0x800);
    EXPECT(g_told.on && g_told.from == place(bf_main));
    stage_music::on_song(0, 0);
    EXPECT(g_told.on);
  }
  // ---- the results screen: the player's Results list says what starts when the winner's victory theme ends
  {
    using slippi::jukebox::g_then;
    const uint32_t mario = place(22), fox = place(16), yoshi = place(29), clear = place(10);
    const auto told = g_told;
    // An unchanged list: silence after the theme, as the game.
    stage_music::on_song(mario, 0x800);
    EXPECT(!g_then.on);
    // Only the player's song: it follows whichever fighter's theme the game starts, and nothing is replaced.
    EXPECT(L::put(L::kResults, false, {{"", 0, 0}, {"mine", -1, 100}}));
    stage_music::on_song(mario, 0x800);
    EXPECT(g_then.on && g_then.from == mario && g_then.path == "songs/mine.hps");
    stage_music::on_song(fox, 0x800);
    EXPECT(g_then.on && g_then.from == fox);
    stage_music::on_song(yoshi, 0x800);
    EXPECT(g_then.on && g_then.from == yoshi);
    EXPECT(g_told.on == told.on && g_told.from == told.from && g_told.path == told.path);
    // A stage-clear fanfare and a stage's song are not victory themes: what was set stays as it was.
    stage_music::on_song(clear, 0x800);
    stage_music::on_song(place(bf_main), 0x800);
    EXPECT(g_then.on && g_then.from == yoshi);
    // "No music" only: the next theme is followed by nothing.
    EXPECT(L::put(L::kResults, false, {{"", 0, 100}, {"mine", -1, 0}}));
    stage_music::on_song(yoshi, 0x800);
    EXPECT(!g_then.on);
    // A song not written yet is left out.
    EXPECT(L::put(L::kResults, false, {{"", 0, 0}, {"stale", -1, 100}}));
    stage_music::on_song(mario, 0x800);
    EXPECT(!g_then.on);
    // Half and half: about half the results screens get the song.
    EXPECT(L::put(L::kResults, false, {{"", 0, 50}, {"mine", -1, 50}}));
    int with = 0;
    for (int i = 0; i < 2000; ++i) { stage_music::on_song(mario, 0x800); if (g_then.on) ++with; }
    std::printf("results, no music at 50 and a song at 50: the song after %.1f in 100\n", with / 20.0);
    EXPECT(with > 900 && with < 1100);
    EXPECT(L::put(L::kResults, false, L::standard(L::kResults, false)) && !L::changed(L::kResults, false));
  }
  // ---- a fighter's victory theme and credits song (the game's command 0xEC: which, the fighter, the song)
  {
    using slippi::jukebox::g_then;
    const auto fighter = [](int which, int ckind, int song, uint32_t size = 12) {
      const int v[3] = {which, ckind, song};
      uint8_t p[12];
      for (int k = 0; k < 12; ++k) p[k] = (uint8_t)((uint32_t)v[k / 4] >> (24 - 8 * (k % 4)));
      stage_music::on_fighter(p, size);
    };
    const int mario = 8, luigi = 7, zelda = 18, sheik = 19, theme = 0x16, zelda_theme = 0x15;
    stage_music::on_stage(nullptr, 0);
    // Unchanged lists: nothing is replaced.
    fighter(0, mario, theme);
    EXPECT(!g_told.on);
    // Mario's victory list has only the player's song: it plays in the theme's place, once.
    EXPECT(L::put(L::kVictoryBase + mario, false, {{"", 0, 0}, {"mine", -1, 100}}));
    fighter(0, mario, theme);
    EXPECT(g_told.on && g_told.from == place(theme) && g_told.path == "songs/mine.hps" && g_told.once);
    // Luigi shares Mario's theme on the disc but has his own list, unchanged: the replacement is taken away.
    fighter(0, luigi, theme);
    EXPECT(!g_told.on);
    // Sheik wins to Zelda's list.
    EXPECT(L::put(L::kVictoryBase + zelda, false, {{"", 0, 0}, {"mine", -1, 100}}));
    fighter(0, sheik, zelda_theme);
    EXPECT(g_told.on && g_told.from == place(zelda_theme) && g_told.once);
    // The Results list still follows whatever plays as the theme.
    EXPECT(L::put(L::kResults, false, {{"", 0, 0}, {"mine", -1, 100}}));
    stage_music::on_song(place(zelda_theme), 0x800);
    EXPECT(g_then.on && g_then.from == place(zelda_theme) && g_told.on && g_told.from == place(zelda_theme));
    EXPECT(L::put(L::kResults, false, L::standard(L::kResults, false)));
    // The credits: Mario's list replaces whichever song the game chose for them; it loops as the song says.
    EXPECT(L::put(L::kCreditsBase + mario, false, {{"", 0, 0}, {"mine", -1, 100}}));
    fighter(1, mario, 0x4D);
    EXPECT(g_told.on && g_told.from == place(0x4D) && g_told.path == "songs/mine.hps" && !g_told.once);
    fighter(1, luigi, 0x2B);
    EXPECT(!g_told.on);
    // A song not written yet, a fighter or a message that is not one: nothing set, nothing crashes.
    EXPECT(L::put(L::kCreditsBase + mario, false, {{"", 0, 0}, {"stale", -1, 100}}));
    fighter(1, mario, 0x4D);
    EXPECT(!g_told.on);
    fighter(0, 33, theme); fighter(0, -1, theme); fighter(2, mario, theme); fighter(0, mario, 500); fighter(0, mario, theme, 8);
    stage_music::on_fighter(nullptr, 12);
    // A stage's own replacement is not taken away by a fighter whose list changes nothing.
    tell(bf_main, bf_alt, bf, 0x05, bf_main);
    EXPECT(g_told.on && g_told.from == place(bf_main));
    fighter(0, luigi, theme);
    EXPECT(g_told.on && g_told.from == place(bf_main));
    // Half and half: the song about half the time.
    EXPECT(L::put(L::kVictoryBase + mario, false, {{"", 0, 50}, {"mine", -1, 50}}));
    int mine = 0;
    for (int i = 0; i < 2000; ++i) { fighter(0, mario, theme); if (g_told.on && g_told.from == place(theme)) ++mine; stage_music::on_stage(nullptr, 0); }
    std::printf("Mario's victory, the theme at 50 and a song at 50: the song %.1f in 100\n", mine / 20.0);
    EXPECT(mine > 900 && mine < 1100);
    for (int id : {L::kVictoryBase + mario, L::kVictoryBase + zelda, L::kCreditsBase + mario}) EXPECT(L::put(id, false, L::standard(id, false)) && !L::changed(id, false));
  }
  // ---- "Song name in a match": the name of what plays, once, as a stage's song starts
  {
    static std::vector<std::string> shown;
    stage_music::set_name_hook([](const std::string& n) { shown.push_back(n); });
    stage_music::set_room(stage_music::Room());
    // Every stage's songs have a name; a fanfare has none.
    int named = 0, songs = 0;
    for (const cosmetics_audio::StageSongs& s : cosmetics_audio::kStageSongs) { ++songs; named += stage_music::song_title(s.main) != nullptr; if (s.alternate >= 0) { ++songs; named += stage_music::song_title(s.alternate) != nullptr; } }
    EXPECT(named == songs && !stage_music::song_title(22) && !stage_music::song_title(-1) && !stage_music::song_title(500));
    EXPECT(std::string(stage_music::song_title(bf_main)) == "Battlefield" && std::string(stage_music::song_title(bf_alt)) == "Multi-Man Melee 1");
    // An unchanged list: the game's song's own name, when the song starts; not again after a hammer's music.
    EXPECT(L::put(bf, false, L::standard(bf, false)) && L::put(L::kSeriesBase, false, {}));
    tell(bf_main, bf_alt, bf, 0x05, bf_main);
    EXPECT(shown.empty());
    stage_music::on_song(place(bf_main), 0x800);
    EXPECT(shown.size() == 1 && shown[0] == "Battlefield");
    stage_music::on_song(place(47), 0x800);   // item_h.hps
    stage_music::on_song(place(bf_main), 0x800);
    EXPECT(shown.size() == 1);
    // The next match, the same stage: shown again. The list plays the alternate in the main song's place: its name.
    EXPECT(L::put(bf, false, {{"", 0, 0}, {"", 1, 100}}));
    tell(bf_main, bf_alt, bf, 0x05, bf_main);
    stage_music::on_song(place(bf_main), 0x800);
    EXPECT(shown.size() == 2 && shown[1] == "Multi-Man Melee 1");
    // One of the player's songs: its own name.
    EXPECT(L::put(bf, false, {{"", 0, 0}, {"", 1, 0}, {"mine", -1, 100}}));
    tell(bf_main, bf_alt, bf, 0x05, bf_main);
    stage_music::on_song(place(bf_main), 0x800);
    EXPECT(shown.size() == 3 && shown[2] == "My Song");
    // With no stage message (the Recomp): the song's own name, again after the results or the menus.
    stage_music::on_stage(nullptr, 0);
    stage_music::on_song(place(49), 0x800);
    EXPECT(shown.size() == 4 && shown[3] == "Fountain of Dreams");
    stage_music::on_song(place(49), 0x800);
    EXPECT(shown.size() == 4);
    stage_music::on_song(place(22), 0x800);   // a victory theme
    stage_music::on_song(place(49), 0x800);
    EXPECT(shown.size() == 5);
    stage_music::on_song(place(52), 0x800);   // the menus: no name, and the next match shows its song's again
    EXPECT(shown.size() == 5);
    stage_music::on_song(place(49), 0x800);
    EXPECT(shown.size() == 6);
    // Turned off: nothing.
    EXPECT(L::set_song_name_on(false));
    tell(bf_main, bf_alt, bf, 0x05, bf_main);
    stage_music::on_song(place(bf_main), 0x800);
    EXPECT(shown.size() == 6);
    EXPECT(L::set_song_name_on(true) && L::put(bf, false, L::standard(bf, false)));
    // In a room that shares its songs: the owner's game says its song's name with the song; a guest's shows it.
    {
      static int role = stage_music::kOwner;
      stage_music::Room room;
      room.role = [] { return (stage_music::Role)role; };
      room.tell = [](int, bool, int kind, const std::string&, const std::string& name) { said.kind = kind; said.name = name; };
      room.file_path = [](const std::string& hash) { return hash == "abc" ? std::string("cache/abc.hps") : std::string(); };
      room.hash_of = [](const std::string&) { return std::string("abc"); };
      stage_music::set_room(room);
      EXPECT(L::put(bf, false, {{"", 0, 0}, {"", 1, 0}, {"mine", -1, 100}}));
      tell(bf_main, bf_alt, bf, 0x05, bf_main);
      EXPECT(said.kind == stage_music::kFile && said.name == "My Song");
      EXPECT(L::put(bf, false, {{"", 0, 0}, {"", 1, 100}}));
      tell(bf_main, bf_alt, bf, 0x05, bf_main);
      EXPECT(said.kind == stage_music::kAlternate && said.name.empty());
      // The guest: the stage loads, the song waits; the owner's word comes with the name, and that name shows.
      role = stage_music::kFollows;
      EXPECT(L::put(bf, false, L::standard(bf, false)));
      const size_t before = shown.size();
      tell(bf_main, bf_alt, bf, 0x05, bf_main);
      stage_music::on_song(place(bf_main), 0x800);
      EXPECT(shown.size() == before);
      stage_music::room_said(bf, false, stage_music::kFile, "abc", "Owner's Song");
      EXPECT(shown.size() == before + 1 && shown.back() == "Owner's Song" && g_told.on && g_told.path == "cache/abc.hps");
      // A word with no name (an older game), and a name too long: the song plays, nothing shows.
      tell(bf_main, bf_alt, bf, 0x05, bf_main);
      stage_music::room_said(bf, false, stage_music::kFile, "abc");
      EXPECT(shown.size() == before + 1 && g_told.on);
      tell(bf_main, bf_alt, bf, 0x05, bf_main);
      stage_music::room_said(bf, false, stage_music::kFile, "abc", std::string(200, 'n'));
      EXPECT(shown.size() == before + 1);
      stage_music::room_said(bf, false, stage_music::kAlternate, "");
      EXPECT(shown.size() == before + 2 && shown.back() == "Multi-Man Melee 1");
      stage_music::set_room(stage_music::Room());
      stage_music::on_stage(nullptr, 0);
    }
    stage_music::set_name_hook({});
  }
  std::printf("%d checks, %d failed\n", g_checks, g_failed);
  return g_failed ? 1 : 0;
}
