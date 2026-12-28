// The lobby, module lobby_file_cache: this PC's side of lobby_files.h's Store. Its own files on offer are read where
// they lie; what came from other players is kept in sync_cache beside settings.ini, one file a hash, checked by the
// reader for its kind before it is written, and the oldest unused are removed past a size. Any thread.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "lobby_files.h"

namespace online::lobby::files::cache {

inline constexpr uint64_t kCapDefault = 2ull << 30;   // 2 GB

// A received file's bytes, by the reader for its kind: false keeps it out (a song that is not a well-formed .hps).
using Check = std::function<bool(uint8_t kind, const std::vector<uint8_t>& bytes)>;
void open(const std::string& folder, uint64_t cap, Check check);   // UTF-8; made if missing
// This PC's own files on offer (replaces the last list): where each lies. Their hashes are worked out here, once a
// file (by path, size and time), so the caller gets the offers back; a file that can't be read is left out.
struct Own { std::string path; uint8_t kind = 0; };
std::vector<Offer> offer(const std::vector<Own>& files);
// A file's SHA-256 by its path (UTF-8), worked out once while its size and time stay; "" when it can't be read.
std::string hash_of(const std::string& path);
Store store();                                        // for Node::step
// A file this PC has, its own or kept: its path ("" when not), marked as used now.
std::string path(const std::string& hash);
uint64_t bytes();                                     // kept from others
void clear();                                         // everything kept from others

}  // namespace online::lobby::files::cache
