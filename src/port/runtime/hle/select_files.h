// The files the character select's Smash 64 style shows its fighters from (shim/mu_css64.c), all of them in memory at
// once, so that a fighter stands in the door on the very frame the coin comes over it: every fighter's own data, first
// costume, results screen's animations, idle and sounds, some 40 MB. host::disc_read gives them from there to whoever asks, a
// match that loads included (host::set_disc_kept).
//
// On the disc they are in some 160 places, a second or more of a spinning disk's time. They are put together in one file
// beside the program (select_cache.bin), read whole the next time. It is made on the player's PC from their own disc, is
// never shipped, and is made again when the disc image is another.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "host.h"

namespace select_files {

// The disc: where a file is, and its bytes.
struct Disc {
  std::function<bool(const std::string& name, uint32_t* at, uint32_t* size)> find;
  std::function<bool(uint32_t at, void* to, uint32_t size)> read;
};
// The image the files came from: its size and when it was written.
struct Image { uint64_t size = 0, time = 0; };
using Pieces = std::vector<host::DiscPatch>;   // sorted by place, none over another

Pieces gather(const Disc& disc);
bool load(const std::filesystem::path& file, const Image& image, Pieces& out);
bool save(const std::filesystem::path& file, const Image& image, const Pieces& pieces);
// Where a fighter's idle is in their animations' file, by their own data's file; false when it can't be told.
bool idle_of(const std::vector<uint8_t>& own, uint32_t& at, uint32_t& size);

// The style is on: everything is read, on a thread of its own; off: the memory is given back. Any thread, any time.
void want(bool on);
bool ready();   // they are in memory

}  // namespace select_files
