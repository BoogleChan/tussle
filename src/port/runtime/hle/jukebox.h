// Slippi Jukebox: the netplay codes silence the game's own music and ask the EXI device to play
// the stage/menu HPS track instead (offset + size on the disc). This decodes the HPS (DSP-ADPCM,
// stereo, looping) and hands samples to the host audio mixer.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace slippi::jukebox {
void start_song(uint32_t disc_offset, uint32_t size);   // CMD_PLAY_MUSIC
void stop();                                            // CMD_STOP_MUSIC
void set_melee_volume(uint8_t volume);                  // CMD_CHANGE_MUSIC_VOLUME (0..254)
void set_user_volume(int percent);                      // the Music setting (0..100)
int user_volume();
// The song start_song() was last given (false after stop()), and a count that every start and stop moves on: the lobby
// screen plays its own song and puts this one back, unless the game changed the song meanwhile.
bool current_song(uint32_t* disc_offset, uint32_t* size);
uint32_t song_generation();
// A song file from this PC (UTF-8 path, HPS): Cosmetics > Audio's Play. It counts as a start for song_generation(), but
// current_song() keeps naming the game's song, so that one can be started again afterwards.
void start_file(const std::string& path);
// Sound the caller keeps (interleaved stereo in 16-bit units, 32 kHz; Cosmetics > Audio's loop editor): played from frame
// `start` to `end`, then from `loop` to `end` again and again (SIZE_MAX: once). Counts as start_file does.
void start_sound(std::shared_ptr<const std::vector<float>> stereo, size_t start, size_t end, size_t loop);
// Cosmetics > Audio's lists: from now on, when the game starts the disc's song at `from_offset`, play this instead: the
// song file at `path` (UTF-8, HPS), or with an empty path the disc's song at disc_offset/size. One at a time; it stays
// until replace_nothing() or the next replace(), so the game starting the same song again (after a hammer's or a
// star's music, a rematch) gets the same one. current_song() keeps naming what the game asked for.
// `once`: a song file plays to its end and stops, whatever its own loop says (a fighter's victory theme).
void replace(uint32_t from_offset, const std::string& path, uint32_t disc_offset, uint32_t size, bool once = false);
void replace_nothing();
// Cosmetics > Audio's Results list: when the song the game starts at `from_offset` (a victory theme) has played to its
// end, the song file at `path` (UTF-8, HPS) starts by itself. It goes as any song goes: at the game's next start or
// stop. One at a time, until after_nothing() or the next after(). A song that loops never ends, so nothing follows it.
void after(uint32_t from_offset, const std::string& path);
void after_nothing();
// The next start of the disc's song at `from_offset` waits up to `milliseconds` (2,000 at most) before it plays: until
// release(), which whoever was waited for calls once replace() says what to play. A song's start time is not part of the
// simulation. Any thread.
void hold(uint32_t from_offset, int milliseconds);
void release();
// Holds the song playing where it is, silent (a paused replay), or lets it go on. Any start or stop lets go too.
void set_paused(bool paused);
bool sounding();         // a song is playing (not held), or fading out: the output has work
double file_position();   // seconds into that song while it plays (it loops back); -1: it is not playing (not yet, or over)
// Called while device callbacks are stopped, before starting a new output stream.
void set_output_rate(uint32_t rate);
// Mixes `frames` stereo device-rate samples into `out` (adds to what is there). Audio-thread safe.
// `master` is the Volume setting as a fraction, applied on top of Melee's own music volume and the
// Music setting. output_rate: the device's sample rate divided by the clock-tracking ratio, so music
// follows the same clock correction as the game's sound; device_rate is the nominal rate, kept
// separate so clock tracking does not rebuild the filter.
void mix(int16_t* out, size_t frames, double master, double output_rate = 32000.0, uint32_t device_rate = 0);
// Float output uses 16-bit sample units (32768 = full scale), preserving fractional samples and mix headroom.
void mix(float* out, size_t frames, double master, double output_rate = 32000.0, uint32_t device_rate = 0);
}  // namespace slippi::jukebox
