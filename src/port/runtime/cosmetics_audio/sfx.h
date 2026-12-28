// Cosmetics > Audio > Sound effects (docs/cosmetics-audio-2026-12-22.md): the player's own sound in place of one of the
// game's. The game keeps its sounds in banks on the disc (audio/us/*.ssm, the Japanese set in audio/*.ssm): a sound's
// number is bank x 10000 + its place in the bank; smash2.sem has a small script for each, which names one sample of
// the bank; SmSt.dat names every sound. A replacement is made to fit exactly where the game's sample is: the same
// rate, the same length (cut, or silence after it), the same bytes of the same file, so the bank needs no more memory
// and a sound lasts as long as it did. Every sound that plays the sample changes (a fighter's normal, big and small
// voice are one sample at three pitches). A sample that loops is not replaced.
//
// What is kept, in cosmetics/audio: sfx.json (for each replaced sound: the song it was made from, where in it the
// sound starts, its volume) and sfx/<language><sound>.sfx (the bytes to put over the bank's, made when it is set, for
// each language the disc has). The host lays those over the bank as the game reads it (host::set_disc_overlay), on
// both engines. A bank already in the game's memory is not read again: a change is heard when its bank next loads.
// Any thread. No host: the disc comes through a function, tests/sfx_test.cpp runs it on files.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace cosmetics_audio::sfx {

// A file of the disc by its path ("audio/us/main.ssm", "SmSt.dat"), as the disc has it (never with a replacement).
using Read = std::function<bool(const std::string& path, std::vector<uint8_t>& out)>;

inline constexpr int kAnnouncer = 100, kMenus = 101;   // the groups; a fighter's is the game's number for the fighter
inline constexpr int kStartMost = 600;                 // tenths of a second into the song
inline constexpr int kVolumeLow = -12, kVolumeHigh = 6;

struct Info {
  int id = 0;                 // the sound (the first of those that play its sample)
  std::string name, label;    // the disc's name for it ("SFXv_fox_comeon"), and ours
  int also = 0;               // how many more sounds play the same sample
  uint32_t rate = 0, samples = 0;
  int channels = 0;
  bool loops = false;         // not replaced
  bool mine = false;          // replaced
};
struct Mine { int id = 0; std::string song, song_name; int start = 0, volume = 0; };

// The disc's sounds, read once: its names, its scripts. english: which language the lists and hear_* go by.
bool open_disc(Read read, bool english);
bool ready();
std::vector<Info> group(int group);              // its sounds, one a sample, in the disc's order
bool info(int id, Info& out);
// The sound as plain stereo at 32 kHz in 16-bit units (the menu's player's): the game's own, and the player's as the
// game will play it. Null: it cannot be read.
std::shared_ptr<const std::vector<float>> hear_game(int id);
std::shared_ptr<const std::vector<float>> hear_mine(int id);

// ---- the player's
void open(const std::string& folder);            // UTF-8, cosmetics/audio
bool mine(int id, Mine& out);
size_t count(int group);
// Makes the replacement from a song file (UTF-8 path of an .hps, library.h's) and keeps it. False with the reason.
bool set(const Mine& m, const std::string& hps_path, std::string* why = nullptr);
bool remove(int id);
uint64_t generation();

// ---- for the host: what to lay over which file
struct Piece { uint32_t at = 0; std::vector<uint8_t> bytes; };
struct Overlay {
  std::string path;            // "audio/us/fox.ssm"
  uint32_t file_size = 0;      // what the file must be for the pieces to fit
  std::vector<Piece> checks;   // bytes the disc's file must have there (the sample's place), else it is another file
  std::vector<Piece> pieces;
};
std::vector<Overlay> overlays();

// Pure parts, for tests.
std::vector<float> resample(const std::vector<float>& in, uint32_t from, uint32_t to);
std::string label_of(int id, const std::string& disc_name);

}  // namespace cosmetics_audio::sfx
