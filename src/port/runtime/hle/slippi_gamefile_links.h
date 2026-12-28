// Slippi game file links (Slippi 3.7.0). Port of slippi-rust-extensions' hsd crate (archive.rs,
// hash.rs, link.rs) as far as resolving goes.
//
// A shipped Slippi game file (GameSetup_gui.dat, SlippiCSS_gui.dat) may name assets in the player's
// own disc through external symbols of the form slp:<disc file>:<anchor>[:at=0x..][:cut=..][:sha=..],
// so the file carries none of Nintendo's data. Resolving copies each named asset (a struct and
// everything it points to) in from the disc file and points the references at the copy.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace slippi::gamefile {

// Reads a whole file from the running disc; false when there is no such file.
using ReadDisc = std::function<bool(const std::string& name, std::vector<uint8_t>& out)>;

enum class Status { NoLinks, Resolved, Failed };
struct Result {
  Status status = Status::NoLinks;
  int links = 0;
  std::vector<std::string> sources;    // disc files read
  std::vector<std::string> warnings;   // links that resolved to something other than the recorded asset
  std::string error;                   // why it failed
};

// Resolves the slp: links of the archive in `data` in place. NoLinks leaves it untouched, Failed
// leaves it untouched too (the caller must not serve it: its links dangle).
Result resolve_links(std::vector<uint8_t>& data, const ReadDisc& read);

// Test hooks: lossless parse and serialize, and the structural hash of one struct's subtree.
bool roundtrip(const std::vector<uint8_t>& in, std::vector<uint8_t>& out, std::string* error);

}  // namespace slippi::gamefile
