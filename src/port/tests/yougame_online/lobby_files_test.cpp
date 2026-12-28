// Offline test of the files' way between a room's games (runtime/online/lobby_files.h): offered through the room,
// fetched in pieces over a made-up direct connection, checked, kept; several sources; a third game passing a file on;
// lost and damaged pieces; a game that lies about a file; nothing during a match; the send rate; bad messages.
// Run (from src/port): g++ -std=c++17 -static -Ithird_party tests/yougame_online/lobby_files_test.cpp runtime/online/lobby_files.cpp -o lobby_files_test && ./lobby_files_test
// SPDX-License-Identifier: GPL-2.0-or-later
#include <algorithm>
#include <cstdio>
#include <map>
#include "../../runtime/online/lobby_files.h"
#include "../../runtime/online/sha256.h"

using namespace online::lobby;
using online::Sha256;
static int g_checks = 0, g_failed = 0;
#define CHECK(x) do { ++g_checks; if (!(x)) { ++g_failed; std::printf("FAILED line %d: %s\n", __LINE__, #x); } } while (0)

using Bytes = std::vector<uint8_t>;
struct Game {
  files::Node node;
  std::map<std::string, Bytes> own, cache;      // by hash
  std::vector<files::Offer> mine;
  uint32_t take = 1u << files::kSong;
  bool quiet = false, here = true;
  bool deaf = false;                            // in the lobby, without its state yet: its notes are lost, it says nothing
  std::vector<Session::Note> notes;
  std::vector<files::Packet> packets;
  std::vector<std::string> refused;
  bool refuse = false;                          // its reader takes nothing
};
std::map<std::string, Game> games;
std::map<std::pair<std::string, std::string>, bool> cut;   // no direct connection between these two
uint64_t now = 100000;
size_t biggest_note = 0;
int drop_every = 0, damage_every = 0, sent_packets = 0;
uint64_t carried = 0;

Bytes make(size_t size, uint32_t seed) {
  Bytes b(size);
  for (size_t i = 0; i < size; ++i) { seed = seed * 1664525u + 1013904223u; b[i] = (uint8_t)(seed >> 24); }
  return b;
}
std::string name_of(const Bytes& b) { return Sha256::hex(Sha256::of(b.data(), b.size())); }
files::Offer offer(Game& g, const Bytes& b) {
  files::Offer o{name_of(b), files::kSong, (uint32_t)b.size()};
  g.own[o.hash] = b;
  g.mine.push_back(o);
  return o;
}
void run(int steps) {
  for (int i = 0; i < steps; ++i, now += 16)
    for (auto& [id, g] : games) {
      if (!g.here) continue;
      if (g.deaf) { g.notes.clear(); g.packets.clear(); continue; }
      std::vector<std::string> others;
      for (auto& [o, x] : games) if (o != id && x.here) others.push_back(o);
      std::vector<Session::Note> notes;
      std::vector<files::Packet> packets;
      notes.swap(g.notes);
      packets.swap(g.packets);
      const std::string me = id;
      files::Store store;
      store.have = [&g](const std::string& h) { return g.own.count(h) || g.cache.count(h); };
      store.read = [&g](const std::string& h, uint32_t at, uint32_t n, Bytes& out) {
        const Bytes* b = g.own.count(h) ? &g.own[h] : g.cache.count(h) ? &g.cache[h] : nullptr;
        if (!b || (uint64_t)at + n > b->size()) return false;
        out.assign(b->begin() + at, b->begin() + at + n);
        return true;
      };
      store.keep = [&g](const files::Offer& f, const Bytes& b) {
        if (g.refuse) { g.refused.push_back(f.hash); return false; }
        g.cache[f.hash] = b;
        return true;
      };
      g.node.step(others, g.mine, g.take, g.quiet, now, notes, packets,
                  [&](const std::string& to, const char* op, const json& d) {
                    json m = json{{"t", "crt.lobby"}, {"op", op}, {"to", to}, {"from", me}};   // (about the room frame's envelope)
                    for (auto it = d.begin(); it != d.end(); ++it) m[it.key()] = it.value();
                    biggest_note = std::max(biggest_note, m.dump().size());
                    if (games.count(to) && games[to].here) games[to].notes.push_back({me, op, d});
                  },
                  [&](const std::string& to, const Bytes& b) {
                    if (!games.count(to) || !games[to].here || cut[{std::min(me, to), std::max(me, to)}]) return false;
                    ++sent_packets;
                    carried += b.size();
                    if (drop_every && sent_packets % drop_every == 0) return true;   // lost on the way
                    Bytes copy = b;
                    if (damage_every && sent_packets % damage_every == 0 && copy.size() > 40) copy[copy.size() - 3] ^= 0x55;
                    games[to].packets.push_back({me, std::move(copy)});
                    return true;
                  }, store);
    }
}

int main() {
  // The hash is the standard's.
  CHECK(Sha256::hex(Sha256::of("abc", 3)) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
  CHECK(Sha256::hex(Sha256::of("", 0)) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
  { const Bytes m = make(1000000, 7); Sha256 s; s.add(m.data(), 333); s.add(m.data() + 333, m.size() - 333); CHECK(Sha256::hex(s.done()) == name_of(m)); }

  // ---- two games: one song, 1 MB and a bit (a short last piece)
  const Bytes song = make(1024 * 1024 + 777, 1);
  const files::Offer a = offer(games["ann"], song);
  games["bob"];
  run(4);
  CHECK(games["bob"].node.offered("ann").size() == 1 && games["bob"].node.links() == std::vector<std::string>{"ann"});
  CHECK(games["ann"].node.links().empty());
  run(400);
  CHECK(games["bob"].cache.count(a.hash) && games["bob"].cache[a.hash] == song);
  CHECK(games["bob"].node.coming().empty() && games["bob"].node.links().empty());
  CHECK(games["bob"].node.received() == song.size() && games["ann"].node.sent() >= song.size());
  CHECK(biggest_note <= 1024);
  std::printf("a 1 MB song: %d packets, the largest room note %zu bytes\n", sent_packets, biggest_note);

  // ---- the send rate: 12 MB takes at least two seconds of the clock, and not much more
  const Bytes big = make(12 * 1024 * 1024, 2);
  const files::Offer b12 = offer(games["ann"], big);
  const uint64_t from = now;
  for (int i = 0; i < 400 && !games["bob"].cache.count(b12.hash); ++i) run(10);
  CHECK(games["bob"].cache.count(b12.hash) && games["bob"].cache[b12.hash] == big);
  CHECK(now - from >= 2000 && now - from <= 4500);
  std::printf("12 MB at the cap of 5 MB a second: %.1f s of the clock\n", (now - from) / 1000.0);

  // ---- a third game comes: it takes from both (bob passes on what he was given), and can do without ann
  games["cy"];
  cut[{"ann", "cy"}] = true;   // no connection between ann and cy: bob has both files too
  run(30);
  CHECK(games["cy"].node.offered("bob").size() == 2);
  for (int i = 0; i < 600 && games["cy"].cache.size() < 2; ++i) run(10);
  CHECK(games["cy"].cache.size() == 2 && games["cy"].cache[b12.hash] == big && games["cy"].cache[a.hash] == song);
  CHECK(games["ann"].node.sent() < 14u * 1024 * 1024);   // (she sent it once, to bob)
  cut.clear();

  // ---- lost and damaged pieces: asked again, the file still whole
  games["dee"];
  drop_every = 7; damage_every = 5;
  for (int i = 0; i < 3000 && games["dee"].cache.size() < 2; ++i) run(10);
  CHECK(games["dee"].cache.size() == 2 && games["dee"].cache[b12.hash] == big && games["dee"].cache[a.hash] == song);
  drop_every = damage_every = 0;

  // ---- during a match: nothing asked, nothing sent
  const Bytes later = make(300000, 3);
  const files::Offer l = offer(games["ann"], later);
  for (auto& g : games) g.second.quiet = true;
  const uint64_t before = carried;
  run(200);
  CHECK(carried == before && !games["bob"].cache.count(l.hash));
  for (auto& g : games) g.second.quiet = false;
  // (dee left ann and bob alone for a while after the lost pieces above: up to 30 s of the clock)
  for (int i = 0; i < 300 && !(games["bob"].cache.count(l.hash) && games["cy"].cache.count(l.hash) && games["dee"].cache.count(l.hash)); ++i) run(10);
  CHECK(games["bob"].cache.count(l.hash) && games["cy"].cache.count(l.hash) && games["dee"].cache.count(l.hash));

  // ---- a game that takes no songs fetches nothing; one whose reader refuses the file keeps nothing and asks once
  games["eve"].take = 0;
  games["fay"].refuse = true;
  run(600);
  CHECK(games["eve"].cache.empty() && games["eve"].node.received() == 0);
  CHECK(games["fay"].cache.empty() && games["fay"].refused.size() == 3);
  run(300);
  CHECK(games["fay"].refused.size() == 3);

  // ---- a game that lies: it offers a hash and sends other bytes with a table that fits them
  games.clear(); cut.clear(); sent_packets = 0;
  const Bytes truth = make(200000, 4), lie = make(200000, 5);
  games["liar"].mine.push_back({name_of(truth), files::kSong, (uint32_t)truth.size()});
  games["liar"].own[name_of(truth)] = lie;
  games["bob"];
  run(900);
  CHECK(games["bob"].cache.empty());
  // An honest game with the same file: it comes from there, though the liar goes on offering.
  offer(games["ann"], truth);
  run(900);
  CHECK(games["bob"].cache.count(name_of(truth)) && games["bob"].cache[name_of(truth)] == truth);

  // ---- bad messages: nothing crashes, nothing is taken
  {
    Game& bob = games["bob"];
    const size_t had = bob.cache.size();
    const char* texts[] = {R"({"i":0,"n":1,"has":[["zz",1,5]]})", R"({"i":0,"n":1,"has":[[5,1,5]]})", R"({"i":9,"n":1,"has":[]})", R"({"i":0,"n":99,"has":[]})",
                           R"({"i":0,"n":1,"has":"x"})", R"({"i":-1,"n":1,"has":[]})", R"({"has":[]})", R"([1,2])",
                           R"({"i":0,"n":1,"has":[["ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",9,5]]})",
                           R"({"i":0,"n":1,"has":[["ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",1,4000000000]]})",
                           R"({"i":0,"n":1,"has":[["ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",1,0]]})"};
    for (const char* t : texts) bob.notes.push_back({"ann", "files", json::parse(t)});
    bob.notes.push_back({"nobody", "files", json::parse(R"({"i":0,"n":1,"has":[]})")});
    uint32_t seed = 99;
    for (int i = 0; i < 4000; ++i) {
      seed = seed * 1664525u + 1013904223u;
      Bytes junk(seed >> 24 & 127);
      for (uint8_t& v : junk) { seed = seed * 1664525u + 1013904223u; v = (uint8_t)(seed >> 24); }
      if (!junk.empty()) junk[0] = (uint8_t)(0x10 + (seed >> 8) % 6);
      bob.packets.push_back({i % 3 ? "ann" : "liar", junk});
      if (i % 50 == 0) run(1);
    }
    run(50);
    CHECK(bob.cache.size() == had);
    CHECK(bob.node.offered("ann").empty());   // the last list that read was an empty one
  }

  // ---- a game that leaves: its fetches are let go
  games.clear();
  offer(games["ann"], big);
  games["bob"];
  run(40);
  CHECK(games["bob"].node.coming().size() == 1 && games["bob"].node.coming()[0].have > 0);
  games["ann"].here = false;
  run(5);
  CHECK(games["bob"].node.coming().empty() && games["bob"].node.links().empty());

  // A game that has just joined loses the notes sent before it had the lobby's state: the offer must reach it as
  // soon as it listens, not at the next repeat (the lobby's own song never came to a player who joined, 2026-12-26).
  games.clear();
  offer(games["ann"], make(40000, 77));
  games["bob"].deaf = true;
  run(30);                                  // ann told bob, who heard nothing
  CHECK(games["bob"].node.coming().empty() && games["bob"].cache.empty());
  games["bob"].deaf = false;
  run(60);                                  // one second, far short of the repeat
  CHECK(games["bob"].cache.size() == 1);
  // And the other way round: the one with the file is the one that joined.
  games.clear();
  games["bob"];
  offer(games["ann"], make(40000, 77));
  games["ann"].deaf = true;
  run(30);
  games["ann"].deaf = false;
  run(60);
  CHECK(games["bob"].cache.size() == 1);

  std::printf("%d checks, %d failed\n", g_checks, g_failed);
  return g_failed ? 1 : 0;
}
