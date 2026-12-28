// SPDX-License-Identifier: GPL-2.0-or-later
// Cosmetics > Audio's song lists (runtime/cosmetics_audio/lists.h): a stage's standard lists, a changed list kept and
// read back, the game's songs always in it, a damaged file, the roll's shares over many dice, a deleted song.
#include "../runtime/cosmetics_audio/lists.cpp"
#include <cstdio>

namespace L = cosmetics_audio::lists;
static int g_checks = 0, g_failed = 0;
#define EXPECT(x) do { ++g_checks; if (!(x)) { ++g_failed; std::printf("FAILED line %d: %s\n", __LINE__, #x); } } while (0)
static bool not_gone(const std::string& s) { return s != "gone"; }

int main() {
  namespace fs = std::filesystem;
  const fs::path dir = fs::temp_directory_path() / "melee_port_audio_lists_test";
  std::error_code ec;
  fs::remove_all(dir, ec);
  L::open(dir.u8string());
  // ---- the tables
  EXPECT(cosmetics_audio::kGameSongs >= 98 && std::string(cosmetics_audio::game_song_file(49)) == "izumi.hps");
  int stages = 0, with_alt = 0;
  for (const cosmetics_audio::StageSongs& s : cosmetics_audio::kStageSongs) { ++stages; with_alt += s.alternate >= 0; EXPECT(cosmetics_audio::game_song_file(s.main) != nullptr); }
  EXPECT(stages == 29 && with_alt == 11);
  // ---- standard lists
  EXPECT(L::standard(2, false).size() == 1 && L::standard(2, true).size() == 1 && L::standard(2, true)[0].chance == 50);   // Fountain of Dreams: one song
  EXPECT(L::standard(31, false).size() == 2 && L::standard(31, true)[0].chance == 0 && L::standard(31, true)[1].chance == 50);   // Battlefield
  EXPECT(L::standard(21, false).empty() && !L::put(21, false, {}));   // not a stage
  EXPECT(!L::changed(31, false) && L::get(31, false) == L::standard(31, false));
  EXPECT(L::pick(31, false, nullptr).games_choice);
  // ---- a changed list
  L::List l = L::get(31, false);
  l.push_back({"night", -1, 60});
  l.push_back({"lap", -1, 33});       // off the step: 30
  l.push_back({"night", -1, 10});     // twice: once
  EXPECT(L::put(31, false, l));
  l = L::get(31, false);
  EXPECT(L::changed(31, false) && !L::changed(31, true) && l.size() == 4 && l[2].song == "night" && l[2].chance == 60 && l[3].chance == 30);
  EXPECT(L::share(l, 0) == 33 && L::share(l, 1) == 7 && L::share(l, 2) == 40 && L::share(l, 3) == 20);
  EXPECT(L::in_lists("night") == 1 && L::in_lists("nobody") == 0);
  // The game's songs cannot be taken out: left out, they come back at their usual chance.
  EXPECT(L::put(31, true, {{"night", -1, 50}}));
  EXPECT(L::get(31, true).size() == 3 && L::get(31, true)[0].game == 0 && L::get(31, true)[1].game == 1 && L::in_lists("night") == 2);
  // ---- read again
  L::open(dir.u8string());
  EXPECT(L::get(31, false) == l && L::changed(31, true));
  // ---- the roll: every dice value lands in an entry, in proportion
  int hits[4] = {};
  std::mt19937 dice(7);
  for (uint32_t i = 0; i < 150000; ++i) { const int at = L::roll(l, (uint32_t)dice()); EXPECT(at >= 0 && at < 4); if (at >= 0 && at < 4) ++hits[at]; }
  g_checks -= 150000 - 1;
  EXPECT(L::roll(l, 0) == 0 && L::roll(l, 0xFFFFFFFFu) == 3);
  for (int i = 0; i < 4; ++i) EXPECT(std::abs(hits[i] / 1500.0 - 100.0 * l[(size_t)i].chance / 150.0) < 1.0);
  std::printf("150,000 rolls of 50/10/60/30: %.1f %.1f %.1f %.1f in 100\n", hits[0] / 1500.0, hits[1] / 1500.0, hits[2] / 1500.0, hits[3] / 1500.0);
  L::List zero = {{"", 0, 0}, {"a", -1, 0}};
  EXPECT(L::roll(zero, 12345) == -1 && L::share(zero, 0) == 0);
  // ---- the pick: a song that is gone is left out; with only it and zeros, the game's choice stands
  EXPECT(L::put(2, false, {{"", 0, 0}, {"gone", -1, 100}}));
  EXPECT(L::pick(2, false, not_gone).games_choice);
  EXPECT(L::put(2, false, {{"", 0, 0}, {"here", -1, 100}}));
  L::Pick p = L::pick(2, false, not_gone);
  EXPECT(!p.games_choice && p.song == "here");
  EXPECT(L::put(2, false, {{"", 0, 100}, {"here", -1, 0}}));
  p = L::pick(2, false, not_gone);
  EXPECT(!p.games_choice && p.song.empty() && p.game == 0);
  // ---- a deleted song leaves every list; a list back to standard is unchanged again
  L::forget("night");
  EXPECT(L::in_lists("night") == 0 && L::get(31, false).size() == 3 && !L::changed(31, true));
  L::forget("here");
  EXPECT(L::changed(2, false));   // its main song's chance is still not the usual one
  EXPECT(L::put(2, false, L::standard(2, false)) && !L::changed(2, false));
  // ---- series: every stage has one; a series' list holds the player's songs only
  {
    int per[L::kSeries] = {};
    for (const cosmetics_audio::StageSongs& s : cosmetics_audio::kStageSongs) { const int se = L::series_of(s.stage); EXPECT(se >= 0 && se < L::kSeries); if (se >= 0) ++per[se]; }
    for (int s = 0; s < L::kSeries; ++s) EXPECT(per[s] >= 1 && L::series_name(s)[0]);
    EXPECT(L::series_of(31) == L::series_of(32) && std::string(L::series_name(L::series_of(31))) == "Super Smash Bros." && per[L::series_of(4)] == 4 && L::series_of(21) == -1 && !L::series_name(13)[0]);
    const int kirby = L::kSeriesBase + L::series_of(2);   // Fountain of Dreams, Green Greens, Dream Land
    EXPECT(L::series_of(17) == L::series_of(2) && L::series_of(28) == L::series_of(2));
    EXPECT(L::standard(kirby, false).empty() && !L::changed(kirby, false) && L::whole(2, false) == L::get(2, false));
    EXPECT(L::pick(17, false, not_gone).games_choice);
    EXPECT(L::put(kirby, true, {{"", 0, 50}, {"harbor", -1, 30}, {"gone", -1, 100}}));   // a game's song is not kept; "held" means nothing
    EXPECT(L::changed(kirby, false) && L::get(kirby, false).size() == 2 && L::get(kirby, false)[0].song == "harbor" && L::in_lists("harbor") == 1);
    // Its stages roll it with their own, in both sets; a stage of another series does not.
    EXPECT(L::whole(17, false).size() == 3 && L::whole(17, true).size() == 3 && L::whole(31, false) == L::get(31, false) && L::series_part(31).empty());
    // A stage never changed: the game's songs stay the game's choice, a series song is said.
    int games = 0, harbors = 0, others = 0;
    for (int i = 0; i < 4000; ++i) { const L::Pick k = L::pick(17, false, not_gone); if (k.games_choice) ++games; else if (k.song == "harbor") ++harbors; else ++others; }
    std::printf("Green Greens, unchanged, with the series' song at 30 beside the main at 50: the game's choice %.1f, the series' song %.1f in 100\n", games / 40.0, harbors / 40.0);
    EXPECT(others == 0 && std::abs(harbors / 40.0 - 37.5) < 3.0);
    // The stage's own list has the song too: it counts once, as the stage's.
    EXPECT(L::put(17, false, {{"", 0, 0}, {"harbor", -1, 70}}));
    EXPECT(L::whole(17, false).size() == 3 && L::whole(17, false)[1].chance == 70 && L::whole(17, false)[2].song == "gone");
    L::Pick k = L::pick(17, false, not_gone);
    EXPECT(!k.games_choice && k.song == "harbor");
    // Series songs off, for that stage only; kept.
    EXPECT(L::series_on(17) && L::set_series_on(17, false) && !L::series_on(17) && L::series_on(2) && !L::set_series_on(21, false));
    EXPECT(L::whole(17, false).size() == 2 && L::series_part(17).empty() && L::whole(2, false).size() == 3);
    L::open(dir.u8string());
    EXPECT(!L::series_on(17) && L::series_on(2) && L::get(kirby, false).size() == 2 && L::whole(28, true).size() == 3);
    EXPECT(L::set_series_on(17, true) && L::whole(17, false).size() == 3);
    // Only a song that is gone in the series: nothing changes on a stage never changed.
    EXPECT(L::put(kirby, false, {{"gone", -1, 100}}) && L::pick(28, false, not_gone).games_choice);
    // A deleted song leaves the series' list; an empty one is unchanged again.
    L::forget("gone");
    EXPECT(!L::changed(kirby, false) && L::get(kirby, false).empty());
    EXPECT(L::put(17, false, L::standard(17, false)));
  }
  // ---- the menus' list: the game's two songs at the game's own chances, one set
  {
    EXPECT(L::standard(L::kMenu, false).size() == 2 && L::standard(L::kMenu, false)[0].chance == 75 && L::standard(L::kMenu, false)[1].chance == 25);
    EXPECT(L::game_song(L::kMenu, 0) == 52 && L::game_song(L::kMenu, 1) == 54 && L::game_song(L::kMenu, 2) == -1 && L::game_song(31, 0) == 81 && L::game_song(31, 1) == 38 && L::game_song(2, 1) == -1 && L::game_song(21, 0) == -1);
    EXPECT(std::string(cosmetics_audio::game_song_file(52)) == "menu01.hps" && std::string(cosmetics_audio::game_song_file(54)) == "menu3.hps");
    EXPECT(!L::changed(L::kMenu, false) && L::pick(L::kMenu, false, not_gone).games_choice && L::whole(L::kMenu, false) == L::standard(L::kMenu, false) && L::series_of(L::kMenu) == -1);
    EXPECT(L::put(L::kMenu, true, {{"rooftop", -1, 40}}));   // the game's songs come back; "held" means nothing
    EXPECT(L::changed(L::kMenu, false) && L::get(L::kMenu, false).size() == 3 && L::get(L::kMenu, true) == L::get(L::kMenu, false) && L::in_lists("rooftop") == 1);
    L::open(dir.u8string());
    EXPECT(L::get(L::kMenu, false).size() == 3 && L::get(L::kMenu, false)[2].song == "rooftop" && L::get(L::kMenu, false)[2].chance == 40);
    int one = 0, two = 0, mine = 0;
    for (int i = 0; i < 6000; ++i) { const L::Pick k = L::pick(L::kMenu, false, not_gone); EXPECT(!k.games_choice); if (k.song == "rooftop") ++mine; else if (k.game == 0) ++one; else ++two; }
    g_checks -= 6000 - 1;
    std::printf("the menus, 75 / 25 / a song at 40: %.1f %.1f %.1f in 100\n", one / 60.0, two / 60.0, mine / 60.0);
    EXPECT(std::abs(one / 60.0 - 53.6) < 3 && std::abs(two / 60.0 - 17.9) < 3 && std::abs(mine / 60.0 - 28.6) < 3);
    L::forget("rooftop");
    EXPECT(!L::changed(L::kMenu, false));
  }
  // ---- the lobby's list: "the game's music" and the player's songs
  {
    EXPECT(L::standard(L::kLobby, false).size() == 1 && L::game_song(L::kLobby, 0) == -1 && !L::changed(L::kLobby, false) && L::pick(L::kLobby, false, not_gone).games_choice);
    EXPECT(L::put(L::kLobby, false, {{"drive", -1, 50}}) && L::get(L::kLobby, false).size() == 2 && L::get(L::kLobby, false)[0].song.empty());
    L::open(dir.u8string());
    int games = 0, mine = 0;
    for (int i = 0; i < 4000; ++i) { const L::Pick k = L::pick(L::kLobby, false, not_gone); if (k.song == "drive") ++mine; else if (!k.games_choice && k.game == 0) ++games; }
    std::printf("the lobby, the game's music at 50 and a song at 50: %.1f %.1f in 100\n", games / 40.0, mine / 40.0);
    EXPECT(games + mine == 4000 && std::abs(mine / 40.0 - 50.0) < 3.0);
    EXPECT(L::put(L::kLobby, false, {{"", 0, 0}, {"gone", -1, 100}}) && L::pick(L::kLobby, false, not_gone).games_choice);
    EXPECT(L::put(L::kLobby, false, L::standard(L::kLobby, false)) && !L::changed(L::kLobby, false));
  }
  // ---- the results screen's list: "no music" (the game has no results song) and the player's songs
  {
    EXPECT(L::standard(L::kResults, false).size() == 1 && L::standard(L::kResults, false)[0].chance == 50 && L::game_song(L::kResults, 0) == -1 && !L::changed(L::kResults, false) && L::pick(L::kResults, false, not_gone).games_choice);
    EXPECT(L::put(L::kResults, true, {{"drive", -1, 30}}) && L::get(L::kResults, false).size() == 2 && L::get(L::kResults, false)[0].song.empty() && L::in_lists("drive") == 1);
    L::open(dir.u8string());
    EXPECT(L::get(L::kResults, false).size() == 2 && L::get(L::kResults, false)[1].song == "drive" && L::get(L::kResults, false)[1].chance == 30 && !L::changed(L::kLobby, false) && !L::changed(L::kMenu, false));
    int none = 0, mine = 0;
    for (int i = 0; i < 4000; ++i) { const L::Pick k = L::pick(L::kResults, false, not_gone); if (k.song == "drive") ++mine; else if (!k.games_choice && k.game == 0) ++none; }
    std::printf("the results, no music at 50 and a song at 30: %.1f %.1f in 100\n", none / 40.0, mine / 40.0);
    EXPECT(none + mine == 4000 && std::abs(mine / 40.0 - 37.5) < 3.0);
    L::forget("drive");
    EXPECT(!L::changed(L::kResults, false));
  }
  // ---- the fighters' lists: a victory theme and a credits song each; Sheik is Zelda
  {
    const int mario = 8, zelda = 18, sheik = 19;
    EXPECT(L::fighter_of(mario) == mario && L::fighter_of(sheik) == zelda && L::fighter_of(25) == 25 && L::fighter_of(26) == -1 && L::fighter_of(-1) == -1);
    EXPECT(L::is_victory(L::kVictoryBase + mario) && !L::is_victory(L::kVictoryBase + sheik) && !L::is_victory(L::kVictoryBase + 26) && L::is_credits(L::kCreditsBase + 25) && !L::is_credits(L::kVictoryBase + mario));
    int lists = 0;
    for (int f = 0; f < L::kFighters; ++f) lists += L::is_victory(L::kVictoryBase + f) && L::standard(L::kVictoryBase + f, false).size() == 1 && L::standard(L::kCreditsBase + f, false).size() == 1;
    EXPECT(lists == 25);
    // The game's own songs: Mario's theme is ff_mario, Yoshi's ff_yoshi, Marth's and Roy's ff_emb; credits by the fighter.
    EXPECT(std::string(cosmetics_audio::game_song_file(L::game_song(L::kVictoryBase + mario, 0))) == "ff_mario.hps" && std::string(cosmetics_audio::game_song_file(L::game_song(L::kVictoryBase + 17, 0))) == "ff_yoshi.hps");
    EXPECT(std::string(cosmetics_audio::game_song_file(L::game_song(L::kVictoryBase + 9, 0))) == "ff_emb.hps" && L::game_song(L::kVictoryBase + 23, 0) == L::game_song(L::kVictoryBase + 9, 0) && L::game_song(L::kVictoryBase + mario, 1) == -1);
    EXPECT(std::string(cosmetics_audio::game_song_file(L::game_song(L::kCreditsBase + 0, 0))) == "mutecity.hps" && std::string(cosmetics_audio::game_song_file(L::game_song(L::kCreditsBase + 2, 0))) == "corneria.hps");
    EXPECT(!L::changed(L::kVictoryBase + mario, false) && L::pick(L::kVictoryBase + mario, false, not_gone).games_choice);
    // Kept and read back, each fighter's own; a list for Sheik's number is not one.
    EXPECT(L::put(L::kVictoryBase + mario, false, {{"drive", -1, 50}}) && L::put(L::kCreditsBase + zelda, true, {{"rooftop", -1, 20}}) && !L::changed(L::kVictoryBase + 7, false));
    EXPECT(!L::put(L::kVictoryBase + sheik, false, {{"drive", -1, 50}}) || L::get(L::kVictoryBase + sheik, false).empty());
    L::open(dir.u8string());
    EXPECT(L::get(L::kVictoryBase + mario, false).size() == 2 && L::get(L::kVictoryBase + mario, false)[1].song == "drive" && L::get(L::kCreditsBase + zelda, false).size() == 2 && L::get(L::kCreditsBase + zelda, false)[1].chance == 20 && !L::changed(L::kCreditsBase + mario, false));
    EXPECT(L::in_lists("drive") == 1 && L::in_lists("rooftop") == 1);
    int mine = 0;
    for (int i = 0; i < 4000; ++i) mine += L::pick(L::kVictoryBase + mario, false, not_gone).song == "drive";
    std::printf("Mario's victory, the theme at 50 and a song at 50: the song %.1f in 100\n", mine / 40.0);
    EXPECT(std::abs(mine / 40.0 - 50.0) < 3.0);
    L::forget("drive"); L::forget("rooftop");
    EXPECT(!L::changed(L::kVictoryBase + mario, false) && !L::changed(L::kCreditsBase + zelda, false));
  }
  // ---- "Song name in a match": on until turned off, kept
  {
    EXPECT(L::song_name_on());
    EXPECT(L::set_song_name_on(false) && !L::song_name_on());
    L::open(dir.u8string());
    EXPECT(!L::song_name_on());
    EXPECT(L::set_song_name_on(true));
    L::open(dir.u8string());
    EXPECT(L::song_name_on());
  }
  // ---- a damaged file: nothing kept, nothing crashes
  { std::ofstream f(dir / "lists.json", std::ios::binary); f << "{\"stage-31\": [{\"song\": 5, \"chance\": \"x\"}, 7, {\"song\": \"ok\", \"chance\": 1e99}], \"stage-99\": [], \"stage-2\": {}, \"series-1\": [{\"game\": 0}, {\"song\": \"s\", \"chance\": 20}], \"series-99\": [{\"song\": \"s\"}], \"series-2\": 4, \"stage-31-series\": false, \"stage-2-series\": \"no\"}"; }
  L::open(dir.u8string());
  EXPECT(L::get(31, false).size() == 3 && L::get(31, false)[2].song == "ok" && L::get(31, false)[2].chance == 100 && !L::changed(2, false));
  EXPECT(L::get(L::kSeriesBase + 1, false).size() == 1 && L::get(L::kSeriesBase + 1, false)[0].chance == 20 && !L::changed(L::kSeriesBase + 2, false) && !L::series_on(31) && L::series_on(2));
  { std::ofstream f(dir / "lists.json", std::ios::binary); f << "[[[[ not json"; }
  L::open(dir.u8string());
  EXPECT(!L::changed(31, false));
  fs::remove_all(dir, ec);
  std::printf("%d checks, %d failed\n", g_checks, g_failed);
  return g_failed ? 1 : 0;
}
