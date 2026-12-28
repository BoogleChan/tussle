// The lobby's file cache (runtime/online/lobby_file_cache.h) in a folder under the temp folder: own files offered by
// hash and read in place; a received file checked, kept and found again after reopening; a refused one not kept; past
// the cap the one used longest ago goes; names that are not hashes are never written.
// Run (from src/port): g++ -std=c++17 -static -Ithird_party tests/yougame_online/lobby_file_cache_test.cpp runtime/online/lobby_file_cache.cpp runtime/online/lobby_files.cpp -o lobby_file_cache_test && ./lobby_file_cache_test
// SPDX-License-Identifier: GPL-2.0-or-later
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <thread>
#include "../../runtime/online/lobby_file_cache.h"
#include "../../runtime/online/sha256.h"

using namespace online::lobby::files;
using online::Sha256;
namespace fs = std::filesystem;
static int g_checks = 0, g_failed = 0;
#define CHECK(x) do { ++g_checks; if (!(x)) { ++g_failed; std::printf("FAILED line %d: %s\n", __LINE__, #x); } } while (0)
using Bytes = std::vector<uint8_t>;
Bytes make(size_t size, uint32_t seed) { Bytes b(size); for (auto& v : b) { seed = seed * 1664525u + 1013904223u; v = (uint8_t)(seed >> 24); } return b; }
std::string name_of(const Bytes& b) { return Sha256::hex(Sha256::of(b.data(), b.size())); }

int main() {
  const fs::path root = fs::temp_directory_path() / "melee_port_file_cache_test";
  std::error_code ec;
  fs::remove_all(root, ec);
  fs::create_directories(root / "mine", ec);
  const std::string folder = (root / "sync_cache").u8string();
  const cache::Check check = [](uint8_t kind, const Bytes& b) { return kind == kSong && !b.empty() && b[0] != 0xEE; };   // (the test's reader)
  cache::open(folder, 250000, check);
  // ---- own files
  const Bytes mine = make(100000, 1);
  { std::ofstream f(root / "mine" / "a.hps", std::ios::binary); f.write((const char*)mine.data(), (std::streamsize)mine.size()); }
  std::vector<Offer> offers = cache::offer({{(root / "mine" / "a.hps").u8string(), kSong}, {(root / "mine" / "missing.hps").u8string(), kSong}, {(root / "mine" / "a.hps").u8string(), 9}});
  CHECK(offers.size() == 1 && offers[0].hash == name_of(mine) && offers[0].size == 100000 && offers[0].kind == kSong);
  Store s = cache::store();
  Bytes part;
  CHECK(s.have(name_of(mine)) && s.read(name_of(mine), 99000, 1000, part) && std::equal(part.begin(), part.end(), mine.begin() + 99000));
  CHECK(!s.read(name_of(mine), 99500, 1000, part) && !s.have(std::string(64, '0')));
  CHECK(cache::path(name_of(mine)) == (root / "mine" / "a.hps").u8string() && cache::bytes() == 0);
  // ---- received files
  const Bytes x = make(100000, 2), y = make(100000, 3), z = make(100000, 4);
  Bytes bad = make(5000, 5); bad[0] = 0xEE;
  CHECK(s.keep({name_of(x), kSong, 100000}, x) && s.have(name_of(x)) && cache::bytes() == 100000);
  CHECK(!s.keep({name_of(bad), kSong, 5000}, bad) && !s.have(name_of(bad)));                 // the reader refuses it
  CHECK(!s.keep({name_of(y), kSong, 99999}, y));                                              // not the size it was offered at
  CHECK(!s.keep({"../../evil", kSong, 100000}, y) && !fs::exists(root / "evil"));             // a name that is no hash
  std::this_thread::sleep_for(std::chrono::milliseconds(30));
  CHECK(s.keep({name_of(y), kSong, 100000}, y) && cache::bytes() == 200000);
  CHECK(s.read(name_of(y), 0, 100000, part) && part == y);
  // ---- reopened: still there
  cache::open(folder, 250000, check);
  CHECK(cache::bytes() == 200000 && cache::store().have(name_of(x)) && !cache::path(name_of(y)).empty());
  // ---- past the cap: x was used longest ago (y's path was just asked for)
  std::this_thread::sleep_for(std::chrono::milliseconds(30));
  CHECK(cache::store().keep({name_of(z), kSong, 100000}, z));
  CHECK(cache::bytes() == 200000 && !cache::store().have(name_of(x)) && cache::store().have(name_of(y)) && cache::store().have(name_of(z)));
  size_t files = 0;
  for (fs::directory_iterator it(root / "sync_cache", ec), end; it != end; it.increment(ec)) ++files;
  CHECK(files == 2);
  cache::clear();
  CHECK(cache::bytes() == 0 && !cache::store().have(name_of(z)));
  fs::remove_all(root, ec);
  std::printf("%d checks, %d failed\n", g_checks, g_failed);
  return g_failed ? 1 : 0;
}
