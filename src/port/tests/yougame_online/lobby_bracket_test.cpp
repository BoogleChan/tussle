// The tournament's rules (runtime/online/lobby_bracket.h): every format, 2 to 64 entrants, random results, people leaving,
// results put back, and the same bracket from the results alone.
// Run (from src/port): g++ -O1 -std=c++17 tests/yougame_online/lobby_bracket_test.cpp runtime/online/lobby_bracket.cpp -o bracket_test && ./bracket_test
#include <algorithm>
#include <cstdio>
#include <map>
#include <random>
#include <set>
#include "../../runtime/online/lobby_bracket.h"

using namespace online::lobby::tour;
static int bad = 0, runs = 0;
static std::mt19937 rng(7);
static int rnd(int n) { return (int)(rng() % (unsigned)n); }
static void fail(const char* w, const Settings& o, int n) { if (++bad <= 20) std::printf("FAIL %s: format %d, %d entrants, pool %d advance %d rounds %d\n", w, o.format, n, o.pool, o.advance, o.rounds); }
static bool same(const Bracket& a, const Bracket& b) {
  if (a.all.size() != b.all.size() || a.over != b.over || a.places() != b.places()) return false;
  for (size_t i = 0; i < a.all.size(); ++i) {
    const Match &x = a.all[i], &y = b.all[i];
    if (x.who[0] != y.who[0] || x.who[1] != y.who[1] || x.win != y.win || x.no != y.no || x.off != y.off || x.walkover != y.walkover) return false;
  }
  return true;
}
static void run(int n, const Settings& o, bool mess) {
  ++runs;
  if (!settings_ok(o)) fail("settings", o, n);
  auto b = std::make_shared<Bracket>(n, o);
  std::shared_ptr<const Bracket> follows = Bracket::make(n, o, {});
  std::vector<int> lost((size_t)n);
  int left = 0;
  for (int k = 0; !b->over;) {
    std::vector<int> r;
    for (const Match& m : b->all) if (m.ready()) r.push_back(m.id);
    if (r.empty()) return fail("stuck", o, n);
    if (++k > 6000) return fail("endless", o, n);
    const Match& m = b->all[(size_t)r[(size_t)rnd((int)r.size())]];
    if (m.who[0] == m.who[1]) fail("against themselves", o, n);
    if (mess && rnd(33) == 0 && left < n - 1) { if (b->leave(rnd(n))) ++left; continue; }
    b->report(m.id, rnd(2), 2, rnd(2), rnd(5) == 0);
    if (mess && rnd(12) == 0) {
      std::vector<int> d;
      for (const Match& q : b->all) if (b->may_undo(q.id)) d.push_back(q.id);
      if (!d.empty()) {
        const int id = d[(size_t)rnd((int)d.size())];
        const auto l = b->without(id);
        b = std::make_shared<Bracket>(*Bracket::make(n, o, l));
        if (b->log.size() != l.size()) fail("a result was lost putting one back", o, n);
        if (b->all[(size_t)id].win >= 0 && !b->all[(size_t)id].walkover) fail("not put back", o, n);
      }
    }
    if (rnd(16) == 0) follows = Bracket::follow(follows, n, o, b->log);
  }
  follows = Bracket::follow(follows, n, o, b->log);
  std::vector<Result> read;
  if (!log_from(log_text(b->log), &read) || !same(*b, *Bracket::make(n, o, read))) fail("not the same from its log", o, n);
  if (!same(*b, *follows)) fail("not the same followed", o, n);
  const auto p = b->places();
  std::set<int> who;
  for (const auto& q : p) who.insert(q.first);
  if ((int)p.size() != n || (int)who.size() != n) fail("places", o, n);
  if (b->champion() < 0) fail("no champion", o, n);
  int real = 0;
  std::set<int> numbers;
  std::set<std::pair<int, int>> round, met;
  std::map<int, int> byes;
  for (const Match& m : b->all) {
    if (!m.off) ++real;
    if (!m.bye && !numbers.insert(m.no).second) fail("a number twice", o, n);
    if (b->round_name(m).empty()) fail("no name", o, n);
    if (m.bracket != 'P') {
      if (!m.off && !m.bye && !mess) ++lost[(size_t)m.who[1 - m.win]];
      if (const int t = b->top(m); t < 2 || (t > n && m.bracket != 'T')) fail("top", o, n);
      continue;
    }
    // (6 players over 5 rounds: the first rounds can leave two groups of three with only rematches.)
    for (int e : m.who) if (e >= 0 && !round.insert({m.round, e}).second) fail("twice in a round", o, n);
    if (m.bye) { if (++byes[m.who[0]] > 1 && !mess) fail("two free rounds", o, n); }
    else if (o.format == Swiss && !mess && (n > 6 || o.rounds != 5) && !met.insert(std::minmax(m.who[0], m.who[1])).second) fail("met twice", o, n);
  }
  if (mess) return;
  if (o.format == Single && real != n - 1 + (o.third && n > 3 ? 1 : 0)) fail("count", o, n);
  if (o.format == RoundRobin && real != n * (n - 1) / 2 * (o.twice ? 2 : 1)) fail("count", o, n);
  if (o.format == Double) {
    if (real != 2 * n - 2 && real != 2 * n - 1) fail("count", o, n);
    for (int e = 0; e < n; ++e) {
      const int l = lost[(size_t)e];
      if (e == b->champion() ? l > 1 : l < 1 || l > 2 || (o.reset && l != 2)) fail("lost", o, n);
    }
  }
}
int main() {
  for (int n = 2; n <= 64; n += n < 32 ? 1 : 8)
    for (int t = 0; t < (n > 32 ? 2 : 6); ++t)
      for (bool q : {false, true}) {
        Settings s;
        s.format = Single;
        for (bool v : {false, true}) { s.third = v; run(n, s, q); }
        s = Settings();
        for (bool v : {false, true}) { s.reset = v; run(n, s, q); }
        s = Settings(); s.format = RoundRobin;
        if (n <= 16) for (bool v : {false, true}) { s.twice = v; run(n, s, q); }
        s = Settings(); s.format = Swiss;
        for (int r : {0, 3, 5}) { s.rounds = r; run(n, s, q); }
        s = Settings(); s.format = Pools;
        for (int pool : {3, 4, 6}) for (int adv : {1, 2}) { s.pool = pool; s.advance = adv; s.after_single = t % 2; if (n >= minimum(s)) run(n, s, q); }
      }
  // Who is left in each round of 16 in double elimination.
  Settings s;
  s.from = 8; s.longer = 2;
  const Bracket b(16, s);
  std::map<std::pair<char, int>, int> c;
  int longer = 0;
  for (const Match& m : b.all) { ++c[{m.bracket, b.top(m)}]; longer += b.set_of(m) == 2; }
  const std::map<std::pair<char, int>, int> want = {{{'F', 2}, 1}, {{'R', 2}, 1}, {{'W', 4}, 1}, {{'W', 8}, 2}, {{'W', 16}, 12}, {{'L', 3}, 1}, {{'L', 4}, 1}, {{'L', 6}, 2}, {{'L', 8}, 2}, {{'L', 12}, 4}, {{'L', 16}, 4}};
  if (c != want) for (const auto& q : c) std::printf("%c top %d: %d\n", q.first.first, q.first.second, q.second);
  std::printf("%d tournaments, longer sets %d, bad %d\n", runs, longer, bad);
  return bad || longer != 11;
}
