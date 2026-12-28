// Offline test of the skins' way between a room's games (runtime/online/lobby_skins.h): offered, asked for, sent in
// pieces; a late joiner; a game that doesn't want them; bad messages; the frames' size.
// Run (from src/port): g++ -std=c++17 -static -Ithird_party tests/yougame_online/lobby_skins_test.cpp runtime/online/lobby_skins.cpp runtime/online/lobby_wire.cpp runtime/online/lobby_state.cpp -o lobby_skins_test && ./lobby_skins_test
// SPDX-License-Identifier: GPL-2.0-or-later
#include <algorithm>
#include <cstdio>
#include <map>
#include "../../runtime/online/lobby_skins.h"

using namespace online::lobby;
static int g_checks = 0, g_failed = 0;
#define CHECK(x) do { ++g_checks; if (!(x)) { ++g_failed; std::printf("FAILED line %d: %s\n", __LINE__, #x); } } while (0)

struct Game { skins::Node node; std::vector<std::string> mine; bool want = true; std::vector<Session::Note> inbox; std::map<std::string, std::vector<std::string>> worn; bool here = true; };
std::map<std::string, Game> games;
uint64_t now = 100000;
size_t biggest = 0, frames = 0;
bool quiet = false;
std::string watcher;   // who isn't quiet with the others
void run(int steps) {
  for (int i = 0; i < steps; ++i, now += 16)
    for (auto& [id, g] : games) {
      if (!g.here) continue;
      std::vector<std::string> others;
      for (auto& [o, x] : games) if (o != id && x.here) others.push_back(o);
      std::vector<Session::Note> notes;
      notes.swap(g.inbox);
      const std::string me = id;
      g.node.step(others, g.mine, g.want, quiet && id != watcher, now, notes, [&](const std::string& to, const char* op, const json& d) {
        json m = wire::envelope(op);
        for (auto it = d.begin(); it != d.end(); ++it) m[it.key()] = it.value();
        const size_t size = json{{"t", "msg"}, {"to", std::string(40, 'x')}, {"d", m}}.dump().size();
        biggest = std::max(biggest, size);
        ++frames;
        CHECK(wire::is_note(op));
        if (games.count(to)) games[to].inbox.push_back({me, op, json::parse(m.dump())});
      }, [&](const std::string& m, const std::vector<std::string>& t) { games[me].worn[m] = t; });
    }
}
std::string text(char c, size_t n) { std::string s; for (size_t i = 0; i < n; ++i) s += (char)(c + (i * 7 + i / 13) % 20); return s; }

int main() {
  const std::string a1 = text('A', 3000), a2 = text('B', 600), b1 = text('C', 64 * 1024);
  games["a"].mine = {a1, a2};
  games["b"].mine = {b1};
  games["c"].want = false;
  run(60);
  CHECK((games["b"].worn["a"] == std::vector<std::string>{a1, a2}));
  CHECK(games["c"].worn.empty());
  CHECK(games["a"].worn["b"].empty());           // the biggest a skin can be takes a few seconds
  run(400);
  CHECK((games["a"].worn["b"] == std::vector<std::string>{b1}));
  games["d"];                                    // someone comes into the room later
  run(60);
  CHECK((games["d"].worn["a"] == std::vector<std::string>{a1, a2}));
  games["c"].want = true;                        // the setting turned on in the room
  run(60);
  CHECK((games["c"].worn["a"] == std::vector<std::string>{a1, a2}));
  games["a"].mine = {a2};                        // another pick
  run(10);
  CHECK((games["b"].worn["a"] == std::vector<std::string>{a2}));
  games["a"].mine.clear();
  run(10);
  CHECK(games["b"].worn["a"].empty());
  games["a"].mine = {a1};
  run(10);
  CHECK((games["b"].worn["a"] == std::vector<std::string>{a1}));   // still kept
  games["a"].here = false;                       // left the room
  run(5);
  CHECK(games["b"].worn["a"].empty());
  games["a"].here = true;
  run(60);
  CHECK((games["b"].worn["a"] == std::vector<std::string>{a1}));
  // During a match nothing is asked for; it is after.
  quiet = true;
  const std::string a3 = text('D', 900);
  games["a"].mine = {a3};
  run(100);
  CHECK(games["b"].worn["a"].empty());
  quiet = false;
  run(60);
  CHECK((games["b"].worn["a"] == std::vector<std::string>{a3}));
  // A game that only watches the match asks on, and knows what is still to come.
  quiet = true;
  watcher = "b";
  const std::string a4 = text('E', 3000);
  games["a"].mine = {a4};
  run(3);
  CHECK(games["b"].node.waiting({"a"}) && !games["b"].node.waiting({"nobody"}));
  run(60);
  CHECK((games["b"].worn["a"] == std::vector<std::string>{a4}) && !games["b"].node.waiting({"a"}));
  CHECK(games["d"].worn["a"].empty());           // a player of it doesn't
  quiet = false;
  watcher.clear();
  run(60);
  // A quiet room: nearly nothing is sent.
  run(700);                                      // (the big one to the two others)
  const size_t before = frames;
  run(600);
  CHECK(frames - before <= 6);
  // What a broken or hostile game may send.
  const std::string h = skins::hash_of("evil"), ok = wire::base64("evil");
  auto to_b = [&](const char* op, json d) { games["b"].inbox.push_back({"c", op, std::move(d)}); };
  to_b("skins", {{"has", 4}}); to_b("skins", json::object()); to_b("skins", {{"has", {1, "x", nullptr, "ZZZZZZZZZZZZZZZZ"}}});
  to_b("skin", {{"skin", h}, {"i", 0}, {"n", 1}, {"data", ok}});                          // not asked for
  run(3);
  CHECK(games["b"].worn["c"].empty());
  to_b("skins", {{"has", {h}}});
  run(1);
  to_b("skin", {{"skin", h}, {"i", 5}, {"n", 2}, {"data", ok}}); to_b("skin", {{"skin", h}, {"i", -1}, {"n", 1}, {"data", ok}});
  to_b("skin", {{"skin", h}, {"i", 0}, {"n", 1000000}, {"data", ok}}); to_b("skin", {{"skin", h}, {"i", 0}, {"n", 1}, {"data", 3}});
  to_b("skin", {{"skin", h}, {"i", 0}, {"n", 1}, {"data", "*"}}); to_b("skin", {{"skin", h}, {"i", 0}, {"n", 1}, {"data", wire::base64(std::string(5000, 'x'))}});
  games["b"].inbox.push_back({"d", "skin", {{"skin", h}, {"i", 0}, {"n", 1}, {"data", ok}}});   // somebody else's answer
  to_b("skinWant", {{"skin", 5}}); to_b("skinWant", {{"skin", h}});
  run(1);
  CHECK(games["b"].worn["c"].empty());
  to_b("skins", {{"has", {h}}});
  to_b("skin", {{"skin", h}, {"i", 0}, {"n", 1}, {"data", ok}});
  run(1);
  CHECK((games["b"].worn["c"] == std::vector<std::string>{"evil"}));   // text as it came: from_json checks it
  games["b"].node.stop([&](const std::string& m, const std::vector<std::string>& t) { games["b"].worn[m] = t; });
  for (auto& w : games["b"].worn) CHECK(w.second.empty());
  CHECK(biggest <= wire::kFrameMax);
  std::printf("lobby_skins_test: %d checks, %d failed; biggest frame %zu bytes\n", g_checks, g_failed, biggest);
  return g_failed != 0;
}
