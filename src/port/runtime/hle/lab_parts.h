// Parts of replays for Training CE's Lab (the replay timeline's "Practice in Training CE" and "Save to the Lab";
// docs/replay-timeline-2026-12-21.md, "The export"). A part is a replay of its own, cut after its last frame
// (replay::write_clip) with where it starts and who the player is in its metadata, in a folder beside the memory card's.
// The Lab lists them as recordings of the disc's TMREC folder (its import screen's ISO): recording() is that small
// file, and the game plays the replay itself up to the part's start (sourceport/game/shim/mu_lab_part.c).
// Plain C++ on files, as replay_library.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "replay_library.h"

namespace lab_parts {

constexpr int32_t kMostFrames = 3600;      // the Lab's recordings: a minute
constexpr int32_t kEarliest = -38;         // before it nobody can move (the countdown)
constexpr size_t kRecordingSize = 0x200;   // what the import screen reads of a file

struct Part {
  std::filesystem::path path;
  int32_t start = 0, end = 0;
  int you = 0, opponent = 1;               // ports
  bool still = false;                      // the opponent stands still in place of repeating the match
  replay::Summary summary;
};

// Cuts frames start..end out of `source` for the Lab, the player on port `you`. `now`: the one being practised, kept
// in one place and not listed; else a new file. The file, or empty with the reason in *why.
std::filesystem::path write(const std::filesystem::path& folder, const std::string& source, int32_t start, int32_t end, int you,
                            bool still, bool now, std::string* why);
// False when it isn't one.
bool read(const std::filesystem::path& file, Part& out);
// The saved ones, newest first. Files read before are not read again.
std::vector<Part> list(const std::filesystem::path& folder);
// The recording the Lab's import screen reads (its ExportMetadata, then the mark mu_lab_part_is looks for).
std::array<uint8_t, kRecordingSize> recording(const Part& part);

}  // namespace lab_parts
