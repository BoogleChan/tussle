// Cosmetics > Audio (docs/cosmetics-audio-2026-12-22.md): the stage's song picked from the player's list as the stage
// loads. The Native game tells which stage it is, its songs, whether L or R was held and which song it chose itself
// (gr/ground.c, command 0xEB, just before it starts that song); this rolls the stage's list with dice of its own and
// tells the jukebox what to play in that song's place. A list the player never changed changes nothing.
//
// In a lobby room whose File sync is on, the room owner's list picks for everyone: the owner's game rolls as its stage
// loads and tells the room (Room::tell); every other game holds the stage's song back for that word for a moment
// (kWaitMs), then plays the same song: the owner's file as file sync brought it, or the disc's. With no word in time, or
// a file that has not arrived, it plays its own pick, and changes over if the word comes a little late.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <functional>
#include <string>

namespace stage_music {
// The payload: seven big-endian 32-bit numbers: main song, alternate, the two other modes use, the stage (StKind), the
// flags the choice was made with (0x40: L or R held; 0x10, 0x20: a mode with songs of its own), the song chosen.
// The game's thread.
void on_stage(const uint8_t* payload, uint32_t size);

// The menus' song from the player's Menu list (lists::kMenu). Called for every song the game starts, just before the
// jukebox is given it, on both engines; only the game's menu songs are looked at. Each player hears their own list: a
// room does not share it. The winners' victory themes are looked at too: the player's Results list (lists::kResults)
// says which song, if any, starts when the theme ends. The game's thread.
void on_song(uint32_t disc_offset, uint32_t size);

// A fighter's victory theme or credits song from the player's lists (lists::kVictoryBase, kCreditsBase). The Native game
// tells it just before it starts the song (gm/gmresult.c, gm/gmstaffroll.c, command 0xEC): three big-endian 32-bit
// numbers: which (0 the winner's victory theme, 1 the credits' song), the fighter (CharacterKind) and the song the
// game is about to start. A song of the player's plays in its place; a victory theme plays once. The game's thread.
void on_fighter(const uint8_t* payload, uint32_t size);

// "Song name in a match" (lists::song_name_on): when a stage's song starts, its name goes to `show`: the player's
// song's own name, or the game's name for the song (song_title). Once for a stage's song, not again when it comes
// back after a hammer's or a star's music. A room owner's own song comes to the other PCs with its name.
void set_name_hook(std::function<void(const std::string& name)> show);
const char* song_title(int song);   // the game's name for one of its stage songs (the sound test's); nullptr: none

// ---- a room that shares its songs
enum Kind { kGamesChoice = 0, kMain = 1, kAlternate = 2, kFile = 3 };   // what the owner's roll came to
enum Role { kAlone = 0, kOwner = 1, kFollows = 2 };                     // this game, in the match being loaded
inline constexpr int kWaitMs = 700;        // how long the stage's song is held back for the owner's word
inline constexpr int kLateMs = 6000;       // a word later than the wait still changes the song over, this long
inline constexpr int kEarlyMs = 15000;     // a word that came before this game's stage loaded is good this long
struct Room {
  std::function<Role()> role;
  std::function<void(int stage, bool held, int kind, const std::string& hash, const std::string& name)> tell;   // the owner's, to the room (name: a file's song's name)
  std::function<std::string(const std::string& hash)> file_path;                       // a synced file on this PC; "": not here
  std::function<std::string(const std::string& path)> hash_of;                         // one of this PC's own files
  std::function<std::string(int port)> winner_song;   // the victory song of the player on that port of the room's match (their profile's): its file here; "": none
};
void set_room(Room room);   // the lobby's side (hle/cosmetics_host.cpp), before the first match
// For that Room (stage_music_room.cpp): this game's role from the lobby's view, and a file's name between games.
Role lobby_role();
std::string file_hash(const std::string& path);   // SHA-256 in hex; "": it cannot be read
// The owner's word reached this game (the room's "song" note, from the owner's game only). Any thread.
void room_said(int stage, bool held, int kind, const std::string& hash, const std::string& name = std::string());
}  // namespace stage_music
