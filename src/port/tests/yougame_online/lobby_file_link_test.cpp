// The lobby's file connections (lobby_file_link.h) with the transfer on top (lobby_files.h), on this PC's loopback:
// three games; one offers a 3 MB file and a small one; the others fetch them over real ENet connections opened from
// "fileLink" notes; a connection nobody uses closes and opens again when a new file is offered; the ops are notes.
// Run (from src/port, Windows MinGW): gcc -c third_party/enet/*.c -Ithird_party/enet/include (into a folder), then
//   g++ -std=c++17 -Ithird_party -Ithird_party/enet/include -Iruntime/online tests/yougame_online/lobby_file_link_test.cpp
//   runtime/online/lobby_file_link.cpp runtime/online/lobby_files.cpp runtime/online/net_connect.cpp <enet objects>
//   -lws2_32 -lwinmm -liphlpapi -static -o lobby_file_link_test
// SPDX-License-Identifier: GPL-2.0-or-later
#include <chrono>
#include <cstdio>
#include <map>
#include <thread>
#include "../../runtime/online/lobby_file_link.h"
#include "../../runtime/online/lobby_wire.h"
#include "../../runtime/online/net_connect.h"
#include "../../runtime/online/sha256.h"
#include "../../runtime/online/yg_log.h"

using namespace online::lobby;
using online::Sha256;
static int g_checks = 0, g_failed = 0;
#define CHECK(x) do { ++g_checks; if (!(x)) { ++g_failed; std::printf("FAILED line %d: %s\n", __LINE__, #x); } } while (0)
using Bytes = std::vector<uint8_t>;

struct Game {
  files::Node node;
  files::Link link;
  std::map<std::string, Bytes> own, cache;
  std::vector<files::Offer> mine;
  std::vector<Session::Note> notes;
};
std::map<std::string, Game> games;
uint64_t clock_ms() { return (uint64_t)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count() + 1000000; }
Bytes make(size_t size, uint32_t seed) {
  Bytes b(size);
  for (size_t i = 0; i < size; ++i) { seed = seed * 1664525u + 1013904223u; b[i] = (uint8_t)(seed >> 24); }
  return b;
}
files::Offer offer(Game& g, const Bytes& b) {
  files::Offer o{Sha256::hex(Sha256::of(b.data(), b.size())), files::kSong, (uint32_t)b.size()};
  g.own[o.hash] = b;
  g.mine.push_back(o);
  return o;
}
int notes_sent = 0;
void frame() {
  const uint64_t now = clock_ms();
  for (auto& [id, g] : games) {
    std::vector<std::string> others;
    for (auto& [o, x] : games) if (o != id) others.push_back(o);
    std::vector<Session::Note> notes;
    notes.swap(g.notes);
    const std::string me = id;
    const files::Tell tell = [&](const std::string& to, const char* op, const json& d) { ++notes_sent; if (games.count(to)) games[to].notes.push_back({me, op, d}); };
    g.link.step(me, others, g.node.links(), now, notes, tell);
    files::Store store;
    store.have = [&g](const std::string& h) { return g.own.count(h) || g.cache.count(h); };
    store.read = [&g](const std::string& h, uint32_t at, uint32_t n, Bytes& out) {
      const Bytes* b = g.own.count(h) ? &g.own[h] : g.cache.count(h) ? &g.cache[h] : nullptr;
      if (!b || (uint64_t)at + n > b->size()) return false;
      out.assign(b->begin() + at, b->begin() + at + n);
      return true;
    };
    store.keep = [&g](const files::Offer& f, const Bytes& b) { g.cache[f.hash] = b; return true; };
    g.node.step(others, g.mine, 1u << files::kSong, false, now, notes, g.link.take(), tell,
                [&](const std::string& to, const Bytes& b) { return g.link.send(to, b); }, store);
    g.link.flush();
  }
  std::this_thread::sleep_for(std::chrono::milliseconds(2));
}

int main() {
  online::yg::log::set([](const std::string& line) { std::printf("  %s\n", line.c_str()); });
  // Each game's address is this PC's loopback, a port each (no STUN).
  static int next_port = 47310;
  online::net::set_prepare_for_tests([](uint16_t) {
    online::net::Local l;
    l.ok = true; l.port = (uint16_t)next_port++;
    l.lan = "127.0.0.1:" + std::to_string(l.port);
    return l;
  });
  // The room carries these as notes (one that isn't in the list is taken for a request and lost).
  { bool files_note = false, link_note = false; for (const char* n : wire::kNotes) { files_note = files_note || std::string(n) == "files"; link_note = link_note || std::string(n) == "fileLink"; } CHECK(files_note && link_note); }

  const Bytes big = make(3 * 1024 * 1024 + 5, 11), small = make(40000, 12);
  const files::Offer a = offer(games["ann"], big), b = offer(games["ann"], small);
  games["bob"]; games["cy"];
  const auto t0 = std::chrono::steady_clock::now();
  for (int i = 0; i < 6000 && !(games["bob"].cache.size() == 2 && games["cy"].cache.size() == 2); ++i) frame();
  const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
  CHECK(games["bob"].cache.size() == 2 && games["bob"].cache[a.hash] == big && games["bob"].cache[b.hash] == small);
  CHECK(games["cy"].cache.size() == 2 && games["cy"].cache[a.hash] == big && games["cy"].cache[b.hash] == small);
  CHECK(games["bob"].link.connected("ann") && games["ann"].link.connected("bob"));
  CHECK(games["ann"].link.trouble().empty());
  std::printf("3 MB and 40 KB to two games over loopback: %.2f s, %d room notes\n", took, notes_sent);
  CHECK(notes_sent < 200);

  // Every message of the transfer fits a connection's limit: a 16 MB file's table is the largest.
  CHECK(1 + 32 + 4 + (files::kSongMax / files::kPieceBytes) * 8 <= 1 + 32 + 4 + 64 * 1024 * 8 / 16);

  std::printf("%d checks, %d failed\n", g_checks, g_failed);
  return g_failed ? 1 : 0;
}
