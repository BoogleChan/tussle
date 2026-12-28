// Cosmetics > Audio (docs/cosmetics-audio-2026-12-22.md): which songs a stage can play and how likely each is, as
// Brawl's My Music: every entry has a chance of its own from 0 to 100, and they need not add up to anything. A stage
// has two lists: the usual one, and the one for when L or R is held as it loads. The game's own songs (the stage's
// main, and its alternate when it has one) are always in a list; at 0 they never play. Kept in
// cosmetics/audio/lists.json; a list never changed is not stored and the game picks as it always did.
// Series: every stage belongs to one of thirteen series, and a series has one list, of the player's songs only. A
// stage rolls its series' songs together with its own, in both sets, unless its "Series songs" is turned off. A song
// in both counts once, as the stage's own. A series' list is kept and changed as "stage" kSeriesBase + series.
// The pick uses dice of this module's own, never the game's: a song is only heard. Any thread.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace cosmetics_audio::lists {

inline constexpr int kChanceStep = 5, kChanceNew = 50;
inline constexpr size_t kMostEntries = 64;

struct Entry {
  std::string song;        // one of the player's songs (library.h's id); "" for the game's own
  int game = -1;           // the game's own: 0 the stage's main song, 1 its alternate
  int chance = kChanceNew; // 0 to 100
  bool operator==(const Entry& o) const { return song == o.song && game == o.game && chance == o.chance; }
};
using List = std::vector<Entry>;

// The menus have one list too ("stage" kMenu): the game's Menu 1 and Menu 2, at the chances the game rolls them with
// (3 in 4 and 1 in 4, once Menu 2 is unlocked), and the player's songs.
inline constexpr int kMenu = 2000;
// And the online lobby's page ("stage" kLobby): "the game's music" (whatever the game is playing: entry 0, no song of
// its own) and the player's songs. It is this player's own, for lobbies whose Lobby music is the game's.
inline constexpr int kLobby = 2001;
// And the results screen ("stage" kResults). The game has no results song: once the winner's victory theme is over the
// screen is silent. Entry 0 is that ("no music"); a song of the player's starts when the victory theme ends.
inline constexpr int kResults = 2002;
// A fighter has two lists, by the game's own number for the fighter (CharacterKind, Slippi's external id; Sheik is
// Zelda): the songs they can win to ("stage" kVictoryBase + fighter: the game's victory theme and the player's songs,
// which play once whatever their loop says) and the song of their credits (kCreditsBase + fighter: the game's choice
// for the fighter and the player's songs).
inline constexpr int kFighters = 26, kVictoryBase = 3000, kCreditsBase = 3100;
int fighter_of(int ckind);                       // the fighter whose lists `ckind` uses; -1: none
inline bool is_victory(int id) { return id >= kVictoryBase && id < kVictoryBase + kFighters && fighter_of(id - kVictoryBase) == id - kVictoryBase; }
inline bool is_credits(int id) { return id >= kCreditsBase && id < kCreditsBase + kFighters && fighter_of(id - kCreditsBase) == id - kCreditsBase; }
int game_song(int list, int game);               // an entry's own song by the game's number: a stage's main (0) or
                                                 // alternate (1), the menus' Menu 1 or Menu 2, a fighter's victory theme
                                                 // or the main song of their credits; -1: it has none
inline constexpr int kSeries = 13, kSeriesBase = 1000;
inline bool is_series(int id) { return id >= kSeriesBase && id < kSeriesBase + kSeries; }
const char* series_name(int series);             // "Super Smash Bros.", "Kirby", ...; "" out of range
int series_of(int stage);                        // -1: not a versus stage
bool series_on(int stage);                       // the stage's "Series songs" (on until turned off)
bool set_series_on(int stage, bool on);          // saved; false: the disk
List series_part(int stage);                     // the series' entries that roll with the stage: none when off
List whole(int stage, bool held);                // the stage's list, then series_part without the songs already in it

// "Song name in a match": the song's name shows for a few seconds as a match starts (on until turned off).
bool song_name_on();
bool set_song_name_on(bool on);                  // saved; false: the disk

void open(const std::string& folder);            // UTF-8, cosmetics/audio; reads lists.json
List standard(int stage, bool held);             // an unchanged stage's: the game's own songs (a series': empty)
List get(int stage, bool held);                  // the stage's list as it is; the game's songs first
bool changed(int stage, bool held);
bool put(int stage, bool held, List list);       // saved (the game's songs are put back if missing); false: the disk
                                                 // (a series' list: put(kSeriesBase + series, false, list))
size_t in_lists(const std::string& song);        // how many lists a song is in
void forget(const std::string& song);            // a deleted song leaves every list
uint64_t generation();

// Which entry plays: `dice` anywhere in 0..2^32-1, evenly. -1 when every chance is 0 (the game's choice stands).
int roll(const List& list, uint32_t dice);
// What a share comes to: the entry's times in 100, rounded.
int share(const List& list, size_t entry);
// For a stage being loaded. `playable(song)`: false for a song that is gone or not written yet (it is left out).
// Rolled over whole(). A stage whose own list was never changed still leaves the choice between the game's own songs
// to the game: with series songs it only says when one of those plays instead.
struct Pick { bool games_choice = true; std::string song; int game = -1; };
Pick pick(int stage, bool held, bool (*playable)(const std::string& song));

}  // namespace cosmetics_audio::lists
