// The lobby's watching link (lobby_watch.h): a caster and two watchers on this PC's loopback, their notes sent through
// the lobby's own sessions over an in-memory room (passed by hand they hid that sessions dropped them: 2026-12-22). The caster's games reach each watcher byte for byte: one that watches from the start,
// one that comes late (its game from the start), a second game, the caster's connection going and coming back.
// Run (from src/port, Windows MinGW): gcc -c third_party/enet/*.c -Ithird_party/enet/include (into a folder), then
//   g++ -std=c++17 -Ithird_party -Ithird_party/enet/include -Iruntime/online tests/yougame_online/lobby_watch_test.cpp
//   runtime/online/lobby_watch.cpp runtime/online/lobby_session.cpp runtime/online/lobby_state.cpp
//   runtime/online/lobby_wire.cpp runtime/online/lobby_authority.cpp runtime/online/net_connect.cpp <enet objects>
//   -lws2_32 -lwinmm -liphlpapi -static -o lobby_watch_test
// SPDX-License-Identifier: GPL-2.0-or-later
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>
#ifdef _WIN32
#include <winsock2.h>
#include <windows.h>
#include <mmsystem.h>
#endif
#include "../../runtime/online/lobby_watch.h"
#include "../../runtime/online/net_connect.h"

using namespace online::lobby;

static int g_checks = 0;
#define CHECK(x) do { ++g_checks; if (!(x)) { std::printf("FAILED line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)

namespace {
struct Side;
std::vector<Side*> g_all;   // everyone in the lobby's room
struct Side : Transport {
  std::string id;
  watch::Node node;
  std::unique_ptr<Session> session;
  std::deque<Event> events;
  std::string me() const override { return id; }
  bool send(const std::string& to, const json& d) override;
  bool poll(Event& out) override {
    if (events.empty()) return false;
    out = std::move(events.front());
    events.pop_front();
    return true;
  }
  bool open() const override { return true; }
  void enter(const char* as) {
    static uint32_t seed = 7;
    id = as;
    const auto random = [] { return seed++; };
    session = g_all.empty() ? Session::create(*this, "QWERTY", id, 64, random) : Session::join(*this, id, random);
    g_all.push_back(this);
  }
  std::map<uint32_t, std::vector<uint8_t>> got;   // game -> its bytes
  std::string match;
};
bool Side::send(const std::string& to, const json& d) {
  for (Side* o : g_all) if (o != this && (to.empty() || to == o->id)) o->events.push_back({Event::Message, id, d});
  return true;
}
std::vector<Side*> g_sides;
uint64_t g_now = 0;
int g_told = 0;   // notes to the lobby

void step_all(const std::string& match, const std::vector<std::string>& pcs, int frames) {
  for (int f = 0; f < frames; ++f) {
    for (Side* s : g_sides) {
      std::vector<Session::Note> notes;
      s->session->pump(g_now);
      for (Session::Note n; s->session->take_note(n);) notes.push_back(std::move(n));
      s->node.step(s->id, match, pcs, true, g_now, notes, [&](const char* op, const json& d) {
        ++g_told;
        s->session->tell_all(op, d);
      });
      watch::Chunk c;
      while (s->node.take(c)) {
        s->match = c.match;
        auto& b = s->got[c.game];
        b.insert(b.end(), c.bytes.begin(), c.bytes.end());
      }
    }
    g_now += 2;
#ifdef _WIN32
    Sleep(1);
#else
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
#endif
  }
}

std::vector<uint8_t> bytes(size_t n, uint32_t seed) {
  std::vector<uint8_t> b(n);
  for (auto& x : b) { seed = seed * 1103515245u + 12345u; x = uint8_t(seed >> 16); }
  return b;
}
}  // namespace

int main(int argc, char** argv) {
#ifdef _WIN32
  timeBeginPeriod(1);   // (else each step's 2 ms are 15)
#endif
  uint16_t next_port = argc > 1 ? (uint16_t)std::atoi(argv[1]) : 47100;   // (another: two copies at once)
  online::net::set_prepare_for_tests([&](uint16_t) {
    online::net::Local l;
    l.ok = true;
    l.port = next_port++;
    l.lan = "127.0.0.1:" + std::to_string(l.port);
    return l;
  });
  const int part = argc > 2 ? std::atoi(argv[2]) : 0;   // one part of it alone: 1 to 4 (each on its own ports, at once)
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  Side caster, early, late, player2;
  caster.enter("caster"); early.enter("early"); late.enter("late"); player2.enter("player2");
  g_sides = {&caster, &early};
  const std::vector<std::string> pcs = {"caster", "player2"};

  if (!part || part == 1) {
  // The room's match starts: the caster casts, the watcher asks.
  step_all("m1", pcs, 5);
  CHECK(caster.node.casting());
  CHECK(!early.node.casting());
  // The first game's recording comes in pieces while the watcher connects.
  const std::vector<uint8_t> game1 = bytes(300000, 1);
  caster.node.feed_begin();
  size_t fed = 0;
  for (int i = 0; i < 400 && (fed < game1.size() || early.got[1].size() < game1.size()); ++i) {
    const size_t n = std::min<size_t>(1500, game1.size() - fed);
    caster.node.feed(game1.data() + fed, n);
    fed += n;
    step_all("m1", pcs, 1);
  }
  step_all("m1", pcs, 200);
  CHECK(early.node.receiving());
  CHECK(early.got.size() == 1);
  CHECK(early.got[1] == game1);
  CHECK(early.match == "m1");
  CHECK(caster.node.stats().connected == 1);

  // A late watcher: the game from its start.
  g_sides.push_back(&late);
  step_all("m1", pcs, 600);
  CHECK(late.node.receiving());
  CHECK(late.got[1] == game1);
  CHECK(caster.node.stats().connected == 2);

  // A second game (Sudden Death, the runback): from its start, to both.
  const std::vector<uint8_t> game2 = bytes(70000, 2);
  caster.node.feed_begin();
  caster.node.feed(game2.data(), 40000);
  step_all("m1", pcs, 20);
  caster.node.feed(game2.data() + 40000, game2.size() - 40000);
  step_all("m1", pcs, 400);   // (what a watcher is behind by goes at a limited rate)
  CHECK(early.got[2] == game2);
  CHECK(late.got[2] == game2);
  CHECK(early.got[1] == game1);   // nothing more of the first

  // A player of the match never watches it; outside a match nobody casts.
  g_sides.push_back(&player2);
  step_all("m1", pcs, 10);
  CHECK(!player2.node.receiving());
  CHECK(caster.node.stats().watchers == 2);
  step_all("", {}, 5);
  CHECK(!caster.node.casting());
  CHECK(!early.node.receiving());

  // The next match: everything again from nothing.
  const std::vector<uint8_t> game3 = bytes(5000, 3);
  step_all("m2", pcs, 5);
  caster.node.feed_begin();
  caster.node.feed(game3.data(), game3.size());
  early.got.clear();
  step_all("m2", pcs, 600);
  CHECK(early.match == "m2");
  CHECK(early.got[1] == game3);

  }
  if (!part || part == 2) {
  // A late watcher knows it is behind until it has everything, and what is made meanwhile comes too. A paused match (no new
  // bytes) stays linked.
  step_all("", {}, 5);
  g_sides = {&caster, &early};
  std::vector<uint8_t> game4 = bytes(1500000, 4);
  step_all("m3", pcs, 5);
  caster.node.feed_begin();
  caster.node.feed(game4.data(), 1000000);
  early.got.clear();
  bool told = false;
  size_t late_at_most = 0;
  for (int i = 0; i < 6000 && early.got[1].size() < 1000000; ++i) {
    step_all("m3", pcs, 1);
    const size_t have = early.got[1].size(), to_come = early.node.to_come(1);
    if (to_come) { told = true; CHECK(have + to_come <= 1000000); }
    else if (told) CHECK(have == 1000000);
    if (have && !to_come) late_at_most = std::max(late_at_most, have);
  }
  CHECK(told);
  CHECK(early.got[1].size() == 1000000);
  CHECK(late_at_most <= 100000 || late_at_most == 1000000);   // told within a tenth of a second or so
  step_all("m3", pcs, 300);
  CHECK(early.node.linked() && early.node.to_come(1) == 0);

  // Its connection goes and comes back: it goes on from what it has.
  const uint64_t before = caster.node.stats().sent;
  early.node.stop();
  caster.node.feed(game4.data() + 1000000, 500000);
  step_all("m3", pcs, 2500);
  CHECK(early.got[1].size() >= 1500000);
  (void)before;

  }
  if (!part || part == 3) {
  // The caster leaves a match that goes on: the next PC casts, from its next game.
  step_all("", {}, 5);
  g_sides = {&caster, &player2, &early};
  step_all("m4", pcs, 5);
  early.got.clear();
  const std::vector<uint8_t> game5 = bytes(60000, 5), other5 = bytes(61000, 55), game6 = bytes(50000, 6);
  caster.node.feed_begin(); caster.node.feed(game5.data(), 30000);
  player2.node.feed_begin(); player2.node.feed(other5.data(), 30000);
  step_all("m4", pcs, 600);
  CHECK(early.got[1] == std::vector<uint8_t>(game5.begin(), game5.begin() + 30000));
  caster.node.stop();
  g_sides = {&player2, &early};
  step_all("m4", {"player2"}, 100);
  CHECK(player2.node.casting());
  player2.node.feed(other5.data() + 30000, 31000);
  step_all("m4", {"player2"}, 800);
  CHECK(early.got[1].size() == 30000);
  player2.node.feed_begin(); player2.node.feed(game6.data(), game6.size());
  step_all("m4", {"player2"}, 1500);
  CHECK(early.got[2] == game6);

  }
  if (!part || part == 4) {
  // Thirty watchers at once: eight from the match's PC, the others through those; then one of the eight leaves.
  step_all("", {}, 5);
  static std::vector<std::unique_ptr<Side>> crowd;
  g_sides = {&caster};
  for (int i = 0; i < 30; ++i) {
    crowd.push_back(std::make_unique<Side>());
    crowd.back()->enter((new std::string("w" + std::to_string(i)))->c_str());
    g_sides.push_back(crowd.back().get());
  }
  step_all("", {}, 100);
  std::vector<uint8_t> game7 = bytes(400000, 7);
  step_all("m5", {"caster"}, 5);
  caster.node.feed_begin();
  caster.node.feed(game7.data(), 200000);
  const auto all_have = [&](size_t n) { for (auto& w : crowd) if (w && w->got[1].size() < n) return false; return true; };
  int took = 0;
  for (; took < 20000 && !all_have(200000); ++took) step_all("m5", {"caster"}, 1);
  std::printf("30 watchers: all have the game after %d ms, %d from the caster, %d through others, %llu bytes sent by it\n", took * 2,
              caster.node.stats().connected, caster.node.stats().relayed, (unsigned long long)caster.node.stats().sent);
  CHECK(all_have(200000));
  CHECK(caster.node.stats().relayed > 0);
  size_t busiest = 0;
  for (size_t i = 0; i < crowd.size(); ++i) if (crowd[i]->node.stats().connected > (int)crowd[busiest]->node.stats().connected) busiest = i;
  CHECK(crowd[busiest]->node.stats().connected > 0);
  crowd[busiest]->node.stop();   // it leaves
  g_sides.erase(std::find(g_sides.begin(), g_sides.end(), crowd[busiest].get()));
  g_all.erase(std::find(g_all.begin(), g_all.end(), (Side*)crowd[busiest].get()));
  crowd[busiest].reset();
  caster.node.feed(game7.data() + 200000, 200000);
  for (took = 0; took < 20000 && !all_have(400000); ++took) step_all("m5", {"caster"}, 1);
  std::printf("one of the eight left: the others have the rest after %d ms\n", took * 2);
  for (auto& w : crowd) if (w) CHECK(w->got[1] == game7);
  // Nobody waits any more: no more notes to the lobby.
  step_all("m5", {"caster"}, 3000);
  g_told = 0;
  step_all("m5", {"caster"}, 1500);
  CHECK(g_told == 0);
  }

  for (Side* s : g_sides) s->node.stop();
  std::printf("lobby_watch_test: %d checks passed\n", g_checks);
  return 0;
}
