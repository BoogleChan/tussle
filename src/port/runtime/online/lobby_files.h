// The lobby, module lobby_files: the players' own files (songs first; docs/room-file-sync-2026-12-22.md) on their way
// between the games of one room. Each game says through the room which files it offers, by SHA-256; a game that takes
// them asks for those it hasn't got, over a direct connection (lobby_file_link.h), in 16 KB pieces from every game
// that has the file. A piece is checked against a table of piece hashes, the whole file against its name, and then
// by the receiver's own reader (Store::keep) before anything uses it: the sender's word is never believed.
//
// Through the room (Session::tell, between our games only):
//   files {i, n, has: [[hash, kind, size], ...]}   what this game offers, in n notes of at most kPerNote
// Over the direct connection (one message each, little endian):
//   0x10 want   hash                      send me its table
//   0x11 table  hash, u32 size, 8 bytes a piece (the first 8 of each piece's SHA-256)
//   0x12 get    hash, u32 piece
//   0x13 piece  hash, u32 piece, its bytes
//   0x14 none   hash                      I don't have it (any more)
// Pure: the clock, the room's notes, the connection and the disk are given to it (tests/yougame_online/lobby_files_test.cpp).
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "lobby_session.h"

namespace online::lobby::files {

enum Kind : uint8_t { kSong = 1, kKinds = 2 };   // (costume and stage files: later steps of the design)
inline constexpr uint32_t kPieceBytes = 16 * 1024;
inline constexpr uint32_t kSongMax = 16u * 1024 * 1024;     // the largest file of a kind that is taken or offered
inline constexpr size_t kOffersMax = 64;                    // files a game may offer
inline constexpr uint64_t kOfferedBytesMax = 200ull << 20;  // and their sizes together
inline constexpr size_t kPerNote = 8;                       // offers in one room note (the frame stays under 1,024 bytes)
inline constexpr int kWindow = 4;                           // pieces asked of one game at a time
inline constexpr int kFetchesMax = 2;                       // files coming at a time
inline constexpr uint64_t kPieceWaitMs = 5000;              // a piece or table that didn't come: asked of another
inline constexpr uint64_t kSayAgainMs = 10000;              // what we offer, again
inline constexpr int kStrikes = 3;                          // bad or missing answers before a game is left alone for a while
inline constexpr uint64_t kStruckMs = 30000;
inline constexpr size_t kQueueMax = 64;                     // pieces one game may have asked of us and not got yet
inline constexpr uint32_t kSendRate = 5u * 1024 * 1024;     // bytes a second this game sends at most, all receivers together

uint32_t size_max(uint8_t kind);                            // 0: not a kind that travels

struct Offer {
  std::string hash;   // 64 hex digits
  uint8_t kind = 0;
  uint32_t size = 0;
  bool operator==(const Offer& o) const { return hash == o.hash && kind == o.kind && size == o.size; }
};
// This PC's files: its own on offer and what it has kept of others' (the cache).
struct Store {
  std::function<bool(const std::string& hash)> have;
  std::function<bool(const std::string& hash, uint32_t offset, uint32_t size, std::vector<uint8_t>& out)> read;
  // A whole file that matched its name. The store checks it with its own reader for the kind and keeps it; false: refused.
  std::function<bool(const Offer& file, const std::vector<uint8_t>& bytes)> keep;
};
using Tell = std::function<void(const std::string& to, const char* op, const json& d)>;
// One message to a game over the direct connection; false: there is none (yet), or it is full for now.
using Send = std::function<bool(const std::string& to, const std::vector<uint8_t>& bytes)>;
struct Packet { std::string from; std::vector<uint8_t> bytes; };
struct Coming { Offer file; uint32_t have = 0; int sources = 0; };   // for the screen

class Node {
 public:
  // Once a lobby frame. `others`: the room's other games; `mine`: what we offer; `take`: a bit a Kind we take (0: none);
  // `quiet`: this PC plays a match: it asks for nothing and sends nothing.
  void step(const std::vector<std::string>& others, const std::vector<Offer>& mine, uint32_t take, bool quiet, uint64_t now,
            const std::vector<Session::Note>& notes, const std::vector<Packet>& packets, const Tell& tell, const Send& send, const Store& store);
  void stop();
  // The games a direct connection is wanted to now (they have something we lack, or lack something we have).
  std::vector<std::string> links() const;
  // What a game offers, and whether this PC has all of it (to tell "ready" from "still coming").
  std::vector<Offer> offered(const std::string& machine) const;
  std::vector<Coming> coming() const;
  uint64_t sent() const { return sent_; }
  uint64_t received() const { return received_; }

 private:
  struct Game {
    std::vector<Offer> has, partial;   // partial: a list still arriving
    int parts = 0;
    int strikes = 0;
    uint64_t struck = 0;               // left alone until then
    std::deque<std::pair<std::string, uint32_t>> queue;   // what it asked of us: hash, piece
    std::deque<std::string> tables;                       // tables it asked for
    bool told = false;                 // it knows our offers
    bool heard = false;                // its first list came: ours is said to it once more then (see step)
  };
  struct Fetch {
    Offer file;
    std::vector<uint8_t> data, table;  // table: 8 bytes a piece
    std::vector<uint8_t> state;        // a piece: 0 missing, 1 asked, 2 here
    std::string table_from;
    uint64_t table_at = 0;
    struct Ask { std::string from; uint32_t piece; uint64_t at; };
    std::vector<Ask> asks;
    uint32_t done = 0;
    std::set<std::string> bad;         // games whose table was wrong for this file
  };
  void strike(const std::string& machine, uint64_t now);
  bool usable(const std::string& machine, uint64_t now) const;
  std::vector<std::string> others_;
  std::vector<Offer> mine_;
  std::map<std::string, Game> games_;
  std::map<std::string, Fetch> fetches_;
  std::set<std::string> refused_;      // files the store would not keep: not fetched again this lobby
  std::map<std::string, std::vector<uint8_t>> tables_;   // ours, made once
  uint64_t said_ = 0, budget_at_ = 0, sent_ = 0, received_ = 0;
  double budget_ = 0;
  bool say_ = true;
  uint32_t take_ = 0;
  const Store* store_ = nullptr;       // (during step)
};

}  // namespace online::lobby::files
