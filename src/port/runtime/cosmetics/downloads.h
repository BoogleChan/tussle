// Cosmetics, module downloads: the files the player got from SSBM Nucleus (nucleus.h), kept on this PC so none is
// fetched twice (docs/nucleus-downloads-2026-12-27.md). cosmetics/nucleus/<sha256>.dat beside settings.ini, each with
// a small <sha256>.json saying what it is and who made it.
//
// A file is named by its SHA-256, the one the site lists for it: what arrives is kept only when its size and hash are
// the card's, and a file read back is hashed again, so one changed on the disk is not handed on. Whether the game may
// open it is file_check.h's business, asked each time it is worn.
// Any thread. The network is not this module's: `get` is given the bytes.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "nucleus.h"

namespace cosmetics::downloads {

constexpr size_t kMost = 2000;                       // files in the folder

struct Entry {
  std::string sha256;
  int64_t id = 0, mod = 0, size = 0;                 // the site's ids of the file and its mod
  nucleus::Kind kind = nucleus::Kind::Costume;
  std::string title, creator, file, page;            // as the card had them: the creator and the page are shown
  int subject = -1, costume = -1;                    // a costume's fighter and the disc's costume it was made on
  int stage = -1;                                    // a stage skin's (Slippi's id)
};

void open(const std::string& folder);                // UTF-8: the cosmetics folder; reads what is there
std::vector<Entry> list();
bool find(const std::string& sha256, Entry& out);
bool have(const std::string& sha256);

enum class Took { Kept, Had, WrongSize, WrongHash, NotACard, NotWritten };
// What a download of `card` brought. Kept only when it is the card's file, byte for byte.
Took put(const nucleus::Card& card, const std::vector<uint8_t>& bytes);
// The file's bytes, hashed again: false when it is gone or no longer the file it was (then forgotten).
bool read(const std::string& sha256, std::vector<uint8_t>& out);
bool remove(const std::string& sha256);

std::string sha256_of(const std::vector<uint8_t>& bytes);   // 64 lowercase hex digits

}  // namespace cosmetics::downloads
