// The combo finder (runtime/hle/replay_combos.h): made-up matches for each rule, then real replays. Not part of the CMake build.
// From src/port, with MinGW or Linux's g++:
//   g++ -std=c++17 -O1 -Iruntime/hle -Ithird_party tests/replay_combos_test.cpp runtime/hle/replay_library.cpp -o replay_combos_test
//   ./replay_combos_test [replays or folders]...        --json <replay> prints one match's combos
// SPDX-License-Identifier: GPL-2.0-or-later
#include "replay_library.h"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
using namespace replay;
static int bad = 0;
#define CHECK(x) do { if (!(x)) { ++bad; std::printf("FAILED line %d: %s\n", __LINE__, #x); } } while (0)

// Two players standing for 400 frames, and what is done to port 1.
struct Match {
  std::vector<ComboFrame> f[4];
  std::vector<int> ports;
  explicit Match(int n = 2) { for (int p = 0; p < n; ++p) { ports.push_back(p); f[p].assign(400, {true, 14, 0, 4, 0, 6, 0}); } }
  // `by` hits `who` on frame i for `damage`, the stun lasting `stun` frames
  void hit(int by, int who, int i, int move, float damage, int stun) {
    for (size_t k = (size_t)i; k < 400; ++k) { f[who][k].percent += damage; f[who][k].last_hit_by = by; f[by][k].last_attack = move; }
    for (int k = i; k < i + stun && k < 400; ++k) { f[who][(size_t)k].stun = 1; f[who][(size_t)k].action = 0x4B; }
    for (int k = i; k < i + 5; ++k) f[by][(size_t)k].action = 0x40 + move;
  }
  std::vector<Combo> find() { return find_combos(f, ports, 0, [](int, int) { return false; }); }
};

static void rules() {
  { Match m; m.hit(0, 1, 50, 3, 5, 20); m.hit(0, 1, 70, 8, 7, 20); const auto c = m.find();   // the second lands as the stun ends
    CHECK(c.size() == 1 && c[0].moves.size() == 2 && c[0].combo && c[0].hits() == 2 && !c[0].killed && !c[0].highlight());
    CHECK(c.size() == 1 && c[0].attacker == 0 && c[0].defender == 1 && c[0].start == 50 && c[0].end == 90 + kComboFree); }
  { Match m; m.hit(0, 1, 50, 3, 5, 20); m.hit(0, 1, 80, 8, 7, 20); const auto c = m.find();   // 10 frames free: a string
    CHECK(c.size() == 1 && c[0].moves.size() == 2 && !c[0].combo); }
  { Match m; m.hit(0, 1, 50, 3, 5, 20); m.hit(0, 1, 90, 8, 7, 20); CHECK(m.find().size() == 1); }    // 20 frames free
  { Match m; m.hit(0, 1, 50, 3, 5, 20); m.hit(0, 1, 91, 8, 7, 20); CHECK(m.find().size() == 2); }    // 21
  { Match m; m.hit(0, 1, 50, 3, 5, 10); for (int i = 60; i < 200; ++i) m.f[1][(size_t)i].action = 0xB7;   // lying on the ground
    m.hit(0, 1, 200, 8, 7, 10); const auto c = m.find(); CHECK(c.size() == 1 && c[0].combo); }
  { Match m; m.hit(0, 1, 50, 3, 1, 10); m.hit(0, 1, 52, 3, 1, 10); m.hit(0, 1, 54, 3, 1, 10); const auto c = m.find();   // one attack, three hits
    CHECK(c.size() == 1 && c[0].moves.size() == 1 && c[0].hits() == 3 && c[0].moves[0].damage == 3); }
  { Match m; m.hit(0, 1, 50, 3, 5, 40); m.hit(1, 0, 60, 4, 5, 10); m.hit(0, 1, 80, 3, 5, 10); const auto c = m.find();   // hit back
    CHECK(c.size() == 3 && c[0].attacker == 0 && c[0].end == 60 && c[1].attacker == 1 && c[1].start == 60); }
  { Match m; m.hit(0, 1, 50, 3, 5, 40); for (size_t i = 85; i < 400; ++i) { m.f[1][i].stocks = 3; m.f[1][i].percent = 0; } const auto c = m.find();
    CHECK(c.size() == 1 && c[0].killed && c[0].highlight() && c[0].end == 85 && c[0].end_percent == 5); }
  { Match m; m.hit(0, 1, 50, 0, 5, 20); CHECK(m.find().empty()); }   // the stage's damage
  { Match m; for (int i = 50; i < 90; ++i) m.f[1][(size_t)i].action = 0xE0; CHECK(m.find().empty());   // a grab alone is nothing
    m.hit(0, 1, 90, 53, 6, 20); const auto c = m.find(); CHECK(c.size() == 1 && c[0].start == 50 && c[0].combo); }
  { Match m; for (auto& p : m.f) for (ComboFrame& x : p) x.stun = -1; m.hit(0, 1, 50, 3, 5, 1); for (int i = 50; i < 70; ++i) m.f[1][(size_t)i] = {true, 0x4B, 5, 4, 0, 0, -1};   // an old replay
    m.hit(0, 1, 70, 8, 7, 1); const auto c = m.find(); CHECK(c.size() == 1 && c[0].moves.size() == 2 && c[0].combo); }
  { Match m(4); m.hit(0, 1, 50, 3, 5, 20); m.hit(2, 1, 60, 8, 7, 20); const auto c = m.find();   // somebody else's hit
    CHECK(c.size() == 2 && c[0].attacker == 0 && c[1].attacker == 2 && c[1].start_percent == 5); }
  { Match m(4); m.hit(0, 1, 50, 3, 5, 20); CHECK(find_combos(m.f, m.ports, 0, [](int, int) { return true; }).empty()); }   // a teammate's
}

int main(int argc, char** argv) {
  if (argc == 3 && !std::strcmp(argv[1], "--json")) {
    Stats s;
    if (!compute_stats(argv[2], s)) return 1;
    std::printf("[");
    for (size_t i = 0; i < s.combos.size(); ++i) {
      const Combo& c = s.combos[i];
      std::printf("%s{\"a\":%d,\"d\":%d,\"s\":%d,\"e\":%d,\"p0\":%d,\"p1\":%d,\"kill\":%d,\"combo\":%d,\"m\":[", i ? "," : "", c.attacker, c.defender, c.start, c.end, (int)c.start_percent, (int)c.end_percent, c.killed, c.combo);
      for (size_t k = 0; k < c.moves.size(); ++k) std::printf("%s[%d,%d,%d]", k ? "," : "", c.moves[k].frame, c.moves[k].move, c.moves[k].hits);
      std::printf("]}");
    }
    std::printf("]\n");
    return 0;
  }
  rules();
  std::vector<std::string> files;
  for (int i = 1; i < argc; ++i)
    if (std::filesystem::is_directory(argv[i])) { for (const auto& e : std::filesystem::recursive_directory_iterator(argv[i])) if (e.path().extension() == ".slp") files.push_back(e.path().string()); }
    else files.push_back(argv[i]);
  size_t all = 0, conv = 0, old = 0, good = 0, kills = 0, strings = 0, deaths = 0, read = 0;
  double worst = 0, minutes = 0;
  for (const std::string& f : files) {
    Stats s;
    const auto t = std::chrono::steady_clock::now();
    if (!compute_stats(f, s)) continue;
    worst = std::max(worst, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count());
    ++read; minutes += s.summary.seconds() / 60; all += s.combos.size(); conv += s.conversions.size();
    for (const Conversion& c : s.conversions) old += c.killed || c.moves.size() >= 3 || c.end_percent - c.start_percent >= 20;
    for (int p = 0; p < 4; ++p) deaths += s.deaths[p].size();
    for (size_t i = 0; i < s.combos.size(); ++i) {
      const Combo& c = s.combos[i];
      good += c.highlight(); kills += c.killed; strings += c.highlight() && !c.combo;
      CHECK(c.start <= c.end && c.start >= kFirstFrame && c.end <= s.summary.last_frame && c.attacker != c.defender && !c.moves.empty());
      CHECK(c.end_percent > c.start_percent && c.hits() >= (int)c.moves.size());
      for (size_t k = 0; k < c.moves.size(); ++k) CHECK(c.moves[k].frame >= c.start && c.moves[k].frame <= c.end && (!k || c.moves[k].frame > c.moves[k - 1].frame));
      for (size_t k = 0; k < i; ++k) CHECK(s.combos[k].defender != c.defender || s.combos[k].end <= c.start);   // one at a time on a player
      if (c.killed) { bool lost = false; for (int32_t d : s.deaths[c.defender]) lost |= d == c.end; CHECK(lost); }
    }
  }
  std::printf("%zu replays, %.0f minutes, slowest %.0f ms: %zu combos (%zu conversions), %zu highlights (%.1f a minute; %zu KOs of %zu stocks lost, %zu strings), %zu under the old rule\n",
              read, minutes, worst, all, conv, good, minutes ? good / minutes : 0, kills, deaths, strings, old);
  std::printf(bad ? "%d FAILED\n" : "ok\n", bad);
  return bad != 0;
}
