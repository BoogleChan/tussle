// The updater: finds the newest release on GitHub, downloads what changed while the launcher is open, and puts it in
// at the next start (update_files.h). How a release is made: tools/make_update.py. docs/auto-updater-2026-12-28.md.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>

namespace online::update {

// First thing in a start that shows the launcher. True: files were changed and the program was started again; end this one.
// `build` 0 (a build that wasn't counted) never updates.
bool at_start(int build);
// The launcher is open: the version that runs is kept, and if `look`, a thread looks for a newer one.
void launcher_opened(bool look);
// A game begins or the program ends: the download stops after its current piece and goes on next time.
void launcher_closed();

enum class State { None, Downloading, Ready, Failed };
struct Status {
  State state = State::None;
  int build = 0;
  std::string version;
  uint64_t done = 0, total = 0;   // bytes to download
};
Status status();   // for the launcher to show

// One look, on the calling thread (the thread's work; tests call it). `stop` is asked between pieces.
bool look(const std::filesystem::path& program, int build, const std::string& releases, const std::function<bool()>& stop,
          const std::function<void(const std::string&)>& log);

}  // namespace online::update
