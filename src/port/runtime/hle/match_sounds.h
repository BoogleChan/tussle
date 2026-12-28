// A match's sounds outside the game: the replay viewer's (the launcher). The disc's sound scripts (smash2.sem) and
// banks (*.ssm) played the way the game plays them: the scripts run as axdriver.c runs them, the voices are mixed as
// synth.c and the AX library mix them (volume, pan, the delay between the ears, pitch, loops), with the two effects
// Melee sets up (lbAudioAx_8002838C: a reverb, and the stage's echo).
//
// Sounds go by the game's own numbers: bank x 10000 + the sound's place in it (HSD_AudioSFXStartParam).
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace match_sounds {

constexpr int kBanks = 55;        // smash2.sem's; the last holds nothing but "no sound"
constexpr int kNoSound = 0x83D60, kStopSound = 0x83D61;   // lbaudio_ax.c: a sound that is none, and "stop this track"

// The disc's files for a match: read once, on any thread, then only read.
struct Files {
  struct Bank { std::vector<uint8_t> data; std::vector<uint32_t> entries; uint32_t first = 0, samples = 0; };
  std::vector<uint8_t> scripts;             // smash2.sem
  std::vector<uint32_t> bank_first;         // each bank's first script
  std::vector<uint32_t> script_at;          // each script's place in the file
  Bank banks[kBanks];
  bool has(int id) const;                   // the sound is there to be played
  uint32_t script(int id) const;            // its script's place, 0 none
};
using ReadFile = std::function<bool(const char* path, std::vector<uint8_t>& out)>;   // "audio/us/smash2.sem"
int length(const Files& files, int id);     // how long a sound lasts, in frames of the game; 0 when it is not there
const char* bank_file(int bank);            // "fox.ssm"
// The scripts and the banks in `banks` (a bit each; the common one, 0, always). nullptr without the scripts.
std::shared_ptr<const Files> load(const ReadFile& read, uint64_t banks, bool english = true);

// ---- playing (one thread asks; the output thread mixes) ----
void set_files(std::shared_ptr<const Files> files);   // stops everything
// HSD_AudioSFXStartParam: volume and pan 0 to 255 (128 in the middle); a track other than 0 holds one sound at a time.
// `channel` is the game's volume group (7: a match's sounds, 8: the announcer's), `pitch` in hundredths of a semitone.
// Returns the sound's own number for the calls below (never 0).
uint32_t start(int id, int volume, int pan, int track = 0, int channel = 7, int pitch = 0);
void stop(uint32_t sound);
void stop_track(int track);
void set_pan(uint32_t sound, int pan);
void set_volume(uint32_t sound, int volume);
void set_echo(int level);        // the stage's echo for channels 7 and 8 (0 to 255: lbaudio_ax.c's table by stage)
void set_paused(bool paused);    // as the game's pause: everything holds where it is
void stop_all();
void set_level(int percent);     // on top of the Volume setting
bool active();                   // something is playing or still sounding (the output has work)
int playing();                   // voices, for tests

// Adds `frames` stereo device-rate samples to `out` (16-bit units), as jukebox::mix.
void mix(float* out, size_t frames, double master, double output_rate = 32000.0, uint32_t device_rate = 0);
void mix(int16_t* out, size_t frames, double master, double output_rate = 32000.0, uint32_t device_rate = 0);

}  // namespace match_sounds
