// The replay page's music and sound in the offline menu check: the port's own players (runtime/hle/jukebox, match_sounds)
// and the page's side of them (app/launcher/replay_audio), with the disc's files from the model_files folder, into a WAV.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <string>
namespace launcher { struct Environment; }
namespace sound_feed {
void open(launcher::Environment& env, const std::string& disc_folder, const std::string& wav, const int* mode);
void frame();   // after each of the menu's frames: a 60th of a second of sound
double step(double uneven);   // the next frame's time when frames come up to `uneven` seconds early or late
void close();   // the menu closed: a second more, then the file is written
}
