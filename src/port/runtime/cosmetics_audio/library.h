// Cosmetics > Audio (docs/cosmetics-audio-2026-12-22.md): the player's own songs on this PC. A song is three files in
// cosmetics/audio beside settings.ini: <id>.hps (the game's format, what plays), <id>.json (its name and settings) and
// <id>.src (the file it was made from, kept so that a change of level, cut or loop is made from the original and not
// from sound already packed once). Adding a file and writing a song again run on a thread of this module's own, one
// at a time; the menu reads status(). Any thread. No host, no game: tests/audio_library_test.cpp runs it alone.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace cosmetics_audio::library {

inline constexpr size_t kMost = 500;                          // songs in the folder
inline constexpr size_t kNameMost = 20;                       // letters in a name
inline constexpr uint64_t kSourceBytesMax = 400ull << 20;     // a file to add larger than this is refused
inline constexpr uint32_t kNoLoop = 0xFFFFFFFFu;
inline constexpr int kWaveColumns = 208;                      // the picture of its wave
inline constexpr int kVolumeLow = -12, kVolumeHigh = 6;       // dB
inline constexpr int kCutMost = 600;                          // tenths of a second off the end
inline constexpr uint32_t kShortest = 16000;                  // samples a cut always leaves (half a second)

struct Song {
  std::string id, name;
  std::string kind;                    // what it was made from: "WAV", "MP3"...
  std::string from;                    // that file's name, and its size: how the import folder knows it is added
  uint64_t from_bytes = 0;
  // ---- its settings
  bool level = true;                   // brought to the game's own music's loudness
  bool loop = true;
  int volume = 0;                      // dB on top
  int cut = 0;                         // tenths of a second taken off its end
  uint32_t loop_start = 0, loop_end = 0;   // in the source's samples at 32 kHz. The end: where the song stops (and, looping,
                                           // goes back), whether it loops or not; 0: where the source ends
  // ---- as it was last written
  bool stale = false;                  // a setting changed since: write() it
  uint32_t source_samples = 0;         // the whole source at 32 kHz
  uint32_t samples = 0;                // the song's length
  uint32_t loop_at = kNoLoop;          // the sample it goes back to; kNoLoop: it plays once
  float lufs = 0, gain_db = 0;         // the source's loudness, and what was done to it
  uint64_t bytes = 0;                  // the .hps
  std::vector<uint8_t> wave;           // kWaveColumns of 0..255: the loudest sample in each
};

void open(const std::string& folder);                // UTF-8, cosmetics/audio; reads what is there. Stale songs are written
std::string import_folder();                         // cosmetics/import, made if missing; "" before open
std::vector<Song> list();                            // by name
size_t count();
bool find(const std::string& id, Song& out);
std::string hps_path(const std::string& id);         // UTF-8
bool set(const Song& s);                             // its name and settings (the rest is kept); marks it stale when one that is heard changed
bool remove(const std::string& id);
uint64_t generation();                               // changes with every one of those, and when a job ends

// ---- jobs
// A file from this PC (UTF-8 path) becomes a song. False when the list is full or nothing is open.
bool add(const std::string& path);
bool write(const std::string& id);                   // a song again, from its source with its settings now
struct Status {
  bool busy = false;
  bool adding = false;                 // a file becoming a song; false: a song written again
  bool reading = false;                // a song's sound read for the loop editor (read())
  int waiting = 0;                     // jobs after the one running
  std::string name;                    // the file or song
  int step = 0;                        // 0 reading, 1 changing its rate, 2 writing the game's format
  float progress = 0;                  // 0 to 1, of the whole job
  std::string detail;                  // "44,100 Hz, stereo, 2:16", once read
};
Status status();
struct Done { std::string id, name, error; bool added = false, read = false; };   // error: why not, in words for the player
std::vector<Done> take_done();                       // the jobs that ended since last asked
void wait();                                         // until no job is left (tests)

// ---- the loop editor's
// A song's whole source as it sounds with its level and volume, before any cut: for the editor to draw, search and play.
struct Sound {
  std::string id;
  size_t frames = 0;
  std::vector<float> stereo;           // left, right, left... in 16-bit units, at 32 kHz
  std::vector<int16_t> low, high;      // the lowest and highest sample of each kBucket frames (both channels)
  static constexpr size_t kBucket = 256;
};
bool read(const std::string& id);                    // a job: sound() has it when it is done
std::shared_ptr<const Sound> sound();                // the last one read; kept until forget()
void forget();
void close();                                        // stops the thread; a job running is given up

// The import folder's files that can be songs, by name; `fresh`: no song was made from it yet.
struct Waiting { std::string name, path; uint64_t bytes = 0; bool fresh = true; };
std::vector<Waiting> waiting();

}  // namespace cosmetics_audio::library
