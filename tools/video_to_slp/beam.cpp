// Finds inputs from blurred clues (blur.py): many versions of the match are kept at once, since many inputs fit a rounded
// place and only later frames tell them apart. beam.exe LIBRARY ISO GAME.blur HABITS OUT.inputs [seconds [versions [seed]]]
//
// Each frame, every version goes on with what the players were doing and with some other inputs; those that no longer fit
// the clues are dropped, and of the rest a varied few are kept. When none is left, the search goes back along one that got
// furthest and tries again round its inputs, further back each time.
// SPDX-License-Identifier: GPL-2.0-or-later
#include <cmath>
#include <fstream>
#include <random>
#include <set>
#include <sstream>
#include <tuple>
#include "match.h"
using namespace engine;

static Match g;
static std::map<std::tuple<int, int, int>, std::vector<Input>> g_habits, g_leads;   // at a change of action; the frame before one
static double g_box = 0.5;   // how far off a place is likely to be; one is let go g_near
static std::string g_out;
static double g_seconds = 1e9;
static size_t g_many = 12;
static std::mt19937 g_rnd(1);
static uint64_t g_tries = 0;
static bool g_again = false;   // going over a part again: other choices are wanted
static bool g_talk = false; static std::vector<Input> g_true;
static uint64_t g_spent[4] = {};   // tries: flights, other inputs, repairs
static int rnd(int n) { return (int)(g_rnd() % (unsigned)n); }

struct Node { std::shared_ptr<Node> up; int frame; Pair in; StateP after; };   // after: kept every kEvery frames
using NodeP = std::shared_ptr<Node>;
static constexpr int kEvery = 4, kBack = 400;
struct Plan { int from; std::vector<Input> in; double cost; int turn = -1; };   // what a player does from a frame on
struct Version {
  StateP at; NodeP node;
  Seen s[2]; Moving m[2];
  uint8_t since[2] = {60, 60};     // frames since a shoulder was pressed
  uint8_t mash[2] = {0, 0};
  float past = 0, cost = 0;        // how badly it fits: up to now, and with where it is going
  float gain[2] = {0, 0};          // what its speed changed by
  float ahead[2] = {0, 0};
  std::shared_ptr<const struct Plan> plan[2];
};

static int fighter(int k) { return g.setup.info[0x60 + 0x24 * g.setup.ports[k]]; }
static bool seen(int i, int k) { return i < g.frames() && g.clue(i, k).there != 2; }
static bool hurt(int a) { return (a >= 75 && a <= 91) || a == 38; }
static bool hurtful(int a) { return (a >= 44 && a <= 69) || a >= 341; }
static bool grabbed(int a) { return a >= 223 && a <= 232 && a != 229; }

// Whether a player fits a frame's clue; a change of action may have been seen `shift` frames early or late.
static bool fits(const Seen& s, int i, int k) {
  const Clue& c = g.clue(i, k);
  if (same(s, c)) return true;
  if (!g.shift) return false;
  if (s.there != (c.there != 0)) return false;
  if (!s.there) return true;
  if (!place(s.x, c.x) || !place(s.y, c.y)) return false;
  bool action = false, turned = false, percent = false, stocks = false;
  for (int j = std::max(0, i - g.shift); j <= std::min(g.frames() - 1, i + g.shift); ++j) {
    const Clue& o = g.clue(j, k);
    if (o.there == 2) continue;
    if (o.action == s.action) action = true;
    if (o.facing == s.facing) turned = true;
    if (o.percent == std::floor(s.percent)) percent = true;
    if (o.stocks == s.stocks) stocks = true;
  }
  return action && turned && percent && stocks;
}
// 0: fits. Else how wrong: a big number for a wrong action, the distance for a wrong place.
static double off(const Seen& s, int i, int k) {
  if (fits(s, i, k)) return 0;
  const Clue& c = g.clue(i, k);
  if (s.there != (c.there != 0) || s.stocks != c.stocks) return 3e6;
  if (s.action != c.action && !g.shift) return 2e6;
  if (std::floor(s.percent) != c.percent) return 1e6;
  if (s.facing != c.facing) return 5e5;
  if (place(s.x, c.x) && place(s.y, c.y)) return 1.5e6;
  return std::hypot(s.x - c.x, s.y - c.y);
}

static const int kSticks[][2] = {{0, 0}, {80, 0}, {-80, 0}, {0, 80}, {0, -80}, {57, 56}, {-57, 56}, {57, -56}, {-57, -56}, {50, 0}, {-50, 0}, {0, 50}, {0, -50},
                                 {74, 30}, {-74, 30}, {74, -30}, {-74, -30}, {30, 74}, {-30, 74}, {30, -74}, {-30, -74}, {30, 0}, {-30, 0}, {40, -40}, {-40, -40}, {40, 40}, {-40, 40}};
static Input stick(Input i, int x, int y) { if (const double m = std::hypot(x, y); m > 80) { x = (int)(x * 80 / m); y = (int)(y * 80 / m); } i.x = (int8_t)x; i.y = (int8_t)y; return i; }
static Input rest(Input i) { i.buttons = 0; i.trigger = 0; i.cx = i.cy = 0; return i; }
static bool shoulder(const Input& i) { return i.trigger > 42 || i.buttons & 0x60; }

struct List { std::vector<Input> v; void add(const Input& i) { if (std::find(v.begin(), v.end(), i) == v.end()) v.push_back(i); } };
static void usual(List& l, int k, int a, int b, float facing, size_t most, const std::map<std::tuple<int, int, int>, std::vector<Input>>& of = g_habits) {
  const std::tuple<int, int, int> keys[] = {{fighter(k), a, b}, {fighter(k), -1, b}, {-1, a, b}, {-1, -1, b}};
  size_t n = 0;
  for (const auto& key : keys) {
    const auto it = of.find(key);
    if (it != of.end()) for (Input h : it->second) {
      if (n++ >= most) return;
      if (facing < 0) { h.x = (int8_t)-h.x; h.cx = (int8_t)-h.cx; }
      l.add(h);
    }
  }
}
static void every(List& l, const Input& now) {
  for (uint16_t b : {0, 0x100, 0x200, 0x400, 0x40, 0x10, 0x500, 0x600, 0x440, 0x140}) for (const auto& s : kSticks) { Input i = stick(Input(), s[0], s[1]); i.buttons = (uint16_t)b; l.add(i); }
  for (const auto& s : kSticks) { Input i = rest(now); i.cx = (int8_t)s[0]; i.cy = (int8_t)s[1]; l.add(i); l.add(stick(now, s[0], s[1])); }
}

// The clue's action the fighter should have next: at i, or at the next frame that was seen.
// A hit lands on player k at frame i or the next (the percent goes up).
static bool struck(int i, int k) { for (int j = i; j <= i + 1; ++j) if (j > 0 && seen(j, k) && seen(j - 1, k) && g.clue(j, k).there && g.clue(j - 1, k).there && g.clue(j, k).percent > g.clue(j - 1, k).percent) return true; return false; }
// How far a jump off the ground (or a second one) can be followed from frame `from` on: to the next jump, or a little into an
// attack, since a hit there stops both fighters.
static int jump_to(int from, int k, int most) {
  int last = from, attack = 0;
  while (last < std::min(g.frames() - 1, from + most)) {
    if (seen(last + 1, k)) { const Clue& c = g.clue(last + 1, k); if (!c.there || c.action < 25 || c.action > 69 || (c.action > 34 && c.action < 65)) break; if ((c.action == 27 || c.action == 28) && last > from + 2) break; if (c.action >= 65 && ++attack > 3) break; }
    ++last;
  }
  return last;
}
// The clues have the attack begun over again at this frame.
static bool again(int j, int k) {
  if (!seen(j, k)) return false;
  int w = j - 1; while (w > 0 && w > j - 4 && !seen(w, k)) --w;
  const Clue& a = g.clue(w, k); const Clue& b = g.clue(j, k);
  return seen(w, k) && a.there && b.there && a.action == b.action && b.action >= 44 && b.action <= 69 && b.anim < a.anim - 1.5f;
}
static int wanted(int i, int k) { for (int j = i; j < std::min(i + 4, g.frames()); ++j) if (seen(j, k)) return g.clue(j, k).there ? g.clue(j, k).action : -1; return -1; }
// Frames until the clues first have player k in one of these actions; 99 if not within `most`.
template <class F> static int until(int i, int k, int most, F f) { for (int j = i; j < std::min(i + most + 1, g.frames()); ++j) if (seen(j, k) && g.clue(j, k).there && f(g.clue(j, k).action)) return j - i; return 99; }

// A shoulder pressed at frame i would keep the fighter from a tech the clues show later (a press counts for 20 frames, and
// none does for 40 after one).
static bool spoils(int i, int k) { const int t = until(i, k, 50, [](int x) { return x >= 199 && x <= 204; }); return t >= 20 && t < 99; }

static Result play(const StateP& s, const Pair& p) { go_to(s); ++g_tries; return step(p); }

// How far off the fighter's place will be some frames on, going on as it is (its speed, and how that is changing), in boxes;
// only while the clues have the same action. Several frames together make up for each one being rounded.
static float speed(const Moving& m) { return m.air ? m.self_x + m.hit_x : m.ground_x; }
static double heading(const Seen& s, const Moving& m, float gain, int i, int k, double* side = nullptr) {
  double e = 0, sum = 0; int n = 0;
  if (!s.there || m.hitlag > 0) return 0;
  const float v = speed(m); if (std::fabs(gain) > 0.12f) gain = 0;   // (a jump or a hit, not a drift)
  float x = s.x, u = v;
  for (int h = 1; h <= 10; ++h) {
    if (h <= 8 && std::fabs(u + gain) < 1.2f) u += gain;
    x += u;
    if (!seen(i + h, k)) continue;
    const Clue& c = g.clue(i + h, k);
    if (!c.there || c.action != s.action) break;
    const double d = (x - c.x) / g_box; sum += d; e += std::min(16.0, d * d); ++n;
  }
  if (side) *side = n ? sum / n : 0;
  return n ? e / n : 0;
}

// Something else that player k might be doing: which way to drift, a shoulder before a landing, a way out of a grab.
static Input other(const Version& v, int i, int k, const Input& held) {
  const Seen& s = v.s[k]; Input n = held;
  const int a = s.action;
  if (grabbed(a)) { n = Input(); const int c = i * (1 + v.mash[k]) / 4; if (v.mash[k]) { static const int t[4][2] = {{80, 0}, {0, 80}, {-80, 0}, {0, -80}}; n = stick(n, t[c & 3][0], t[c & 3][1]); n.buttons = i & 1 ? 0x100 : 0x200; } return n; }
  if (a >= 65 && a <= 69 && v.since[k] > 6 && rnd(2) && until(i, k, 6, [](int x) { return x >= 70 && x <= 74; }) < 99) { n = held; n.buttons |= shoulder(held) ? 0x10 : 0x40; return n; }
  if (hurt(a) && v.since[k] > 40 && rnd(2) && until(i, k, 18, [](int x) { return x >= 199 && x <= 204; }) < 99) { n = rest(held); n.buttons = 0x40; return n; }
  if ((a == 178 || a == 179) && until(i, k, 25, [](int x) { return x == 181; }) < 99) { n = held; const double r = rnd(628) / 100.0, m = 20 + rnd(3) * 28; n = stick(n, (int)(m * std::cos(r)), (int)(m * std::sin(r))); if (rnd(2)) n.trigger = (uint8_t)(50 + rnd(90)); return n; }   // leaning a shield, or holding it lightly, decides when it is met
  if (rnd(3) == 0) n = rest(n);
  const int w = rnd(10);
  // Which way the place will be off a few frames on, going on like this.
  double side = 0; heading(s, v.m[k], v.gain[k], i - 1, k, &side); const double want = -side;
  if (w < 2) return stick(n, want > 0 ? rnd(81) : -rnd(81), w == 0 ? n.y : 0);
  if (w < 5) { if (std::fabs(want) < 0.3) return stick(n, rnd(2) ? 0 : n.x + rnd(31) - 15, 0); return stick(n, want > 0 ? 80 : -80, w == 4 ? n.y : 0); }
  if (w == 5) return stick(n, n.x + rnd(21) - 10, n.y + rnd(21) - 10);
  if (w == 6) return stick(n, 0, 0);
  if (w == 7) { const double r = rnd(628) / 100.0; return stick(n, (int)(90 * std::cos(r)), (int)(90 * std::sin(r))); }
  if (w == 8) return stick(n, want > 0 ? 80 : -80, 0);
  const auto& q = kSticks[rnd((int)std::size(kSticks))]; return stick(n, q[0], q[1]);
}

// A version after one more frame, with how well it fits: the place now, and where its speed takes it.
static Version next(const Version& v, int i, const Pair& p, const Result& r) {
  Version n; n.node = std::make_shared<Node>(Node{v.node, i, p, nullptr});
  double e = 0, ahead = 0;
  for (int k = 0; k < 2; ++k) {
    n.s[k] = r.p[k]; n.m[k] = moving(k);
    const bool was = shoulder(v.node->in.p[k]), is = shoulder(p.p[k]);
    n.since[k] = is && !was ? 0 : (uint8_t)std::min(60, v.since[k] + (v.m[k].hitlag > 1 ? 0 : 1));   // (a hit's stop doesn't count)
    n.mash[k] = v.mash[k]; if (is && !was && spoils(i, k)) ahead += 2000;
    if (grabbed(r.p[k].action) && !grabbed(v.s[k].action)) n.mash[k] = (uint8_t)rnd(8);
    if (!r.p[k].there) continue;
    if (seen(i, k)) { const Clue& c = g.clue(i, k); const double x = (r.p[k].x - c.x) / g_box, y = (r.p[k].y - c.y) / g_box; e += std::min(16.0, x * x + y * y); }
    n.gain[k] = speed(n.m[k]) - speed(v.m[k]);
    n.ahead[k] = (float)heading(r.p[k], n.m[k], n.gain[k], i, k); ahead += n.ahead[k];
  }
  n.past = (float)(0.85 * v.past + 0.15 * e);
  n.cost = (float)(n.past + 0.5 * ahead);
  return n;
}

// A few frames' inputs for one player, the last one held on to, played on and judged by all the frames they lead to (up to
// `last`): 0 to 1 is as near as a box, 16 a frame that is wrong. The other player goes on as they are.
using PlanP = std::shared_ptr<const Plan>;
// (Past three boxes it only creeps up, so that being nearer still counts.)
static double miss(double x, double y) { const double d = std::hypot(x, y); return d < 3 ? d * d : 9 + 6 * std::log(d / 3); }
// `shape`: how well only the movement fits, from frame `loose` on, and how far to the side of the clues it is.
struct Shape { int loose; double cost = 1e9, x = 0, y = 0; };
static double follow(const StateP& at, int i, int k, const Pair& p, const std::vector<Input>& in, int last, bool leaves = false, Shape* shape = nullptr) {
  bool down = shoulder(p.p[k]);   // (p: what is held before)
  double spoilt = 0; for (size_t j = 0; j < in.size() && i + (int)j <= last; ++j) { const bool now = shoulder(in[j]); if (now && !down && spoils(i + (int)j, k)) spoilt = 15; down = now; }
  go_to(at);
  double sx = 0, sy = 0, sxx = 0; int sn = 0;
  double e = 0; int n = 0;
  Pair q = p;
  for (int j = i; j <= last; ++j) {
    q.p[k] = in[std::min((size_t)(j - i), in.size() - 1)];
    ++g_tries;
    const Result r = step(q);
    q.seed = 0;
    q.p[1 - k].buttons &= 0xC60;
    if (!seen(j, k)) continue;
    ++n;
    const Seen& s = r.p[k]; const Clue& c = g.clue(j, k);
    double o = off(s, j, k);
    if (o >= 1e5 && s.action >= 25 && s.action <= 28 && c.there && c.action >= 25 && c.action <= 69) o = 0;   // off the ground, and what is done there comes later: only the place counts
    if (o >= 1e5) { e += 40.0 * (last - j + 1); n += last - j; break; }
    if (!s.there) continue;
    const double x = (s.x - c.x) / g_box, y = (s.y - c.y) / g_box; e += miss(x, y);
    if (shape && j >= shape->loose) { sx += x; sy += y; sxx += x * x + y * y; ++sn; }
  }
  if (shape && sn && e < 40 * n) { shape->x = sx / sn * g_box; shape->y = sy / sn * g_box; shape->cost = sxx / sn - (sx / sn) * (sx / sn) - (sy / sn) * (sy / sn); }
  if (leaves && e < 40) { ++g_tries; if (step(q).p[k].action == g.clue(last, k).action) e += 40; }   // (a landing over when the clues have it over)
  return n ? e / n + spoilt : 0;
}
// The best of some plans, their stick then turned a little at a time while that makes them better. `turn`: from which input on.
static std::vector<PlanP> best_of(const StateP& at, int i, int k, const Pair& p, std::vector<Plan> all, int last, size_t turn, size_t most, bool leaves = false) {
  const auto less = [](const Plan& a, const Plan& b) { return a.cost < b.cost; };
  // (a long flight: the start of it sorts out most)
  // Going over it again: the same ways, each turned a little at random, so that it doesn't end in the same place.
  if (g_again) for (Plan& a : all) if (rnd(3)) { const int dx = rnd(33) - 16, dy = rnd(33) - 16; for (Input& t : a.in) if (t.x || t.y) t = stick(t, t.x + dx, t.y + dy); }
  size_t longest = 0; for (const Plan& a : all) longest = std::max(longest, std::min<size_t>(a.in.size(), 40));
  const double enough_ = g_again ? 0.35 + rnd(100) * 0.015 : 0.35;   // when a way is good enough to stop at
  const int near = std::min(last, i + (int)longest + (last - i > 20 ? 8 : 3));
  if (last > near + 2 && all.size() > 12) { for (Plan& a : all) a.cost = follow(at, i, k, p, a.in, near); std::stable_sort(all.begin(), all.end(), less); all.resize(12); }
  for (Plan& a : all) a.cost = follow(at, i, k, p, a.in, last, leaves);
  std::stable_sort(all.begin(), all.end(), less);
  if (all.size() > 16) all.resize(16);
  std::set<std::tuple<int, int, int, int>> kinds;
  const double top = all.empty() ? 0 : all[0].cost;
  for (size_t w = 0; w < all.size() && kinds.size() < 5 && top >= enough_; ++w) {
  const size_t turns = all[w].turn >= 0 ? (size_t)all[w].turn : turn;
  { const size_t j = std::min(turns, all[w].in.size() - 1); const Input& t = all[w].in[j]; const Input& z = all[w].in.back(); if (!kinds.insert({t.buttons & 0xF70, t.cx || t.cy, 0, z.x || z.y}).second) continue; }
  for (int size : {24, 10, 4, 2}) {
    if (all[w].cost < enough_) break;
    const Plan c = all[w];
    for (int d = 0; d < 8; ++d) {
      static const int way[8][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {-1, 1}, {1, -1}, {-1, -1}};
      Plan q = c; bool changed = false;
      const Input held = q.in[std::min(turns, q.in.size() - 1)];   // that stick, wherever the plan has it
      for (Input& t : q.in) { if (t.x != held.x || t.y != held.y) continue; const Input o = t; t = stick(t, t.x + way[d][0] * size, t.y + way[d][1] * size); changed |= !(o == t); }
      if (!changed) continue;
      q.cost = follow(at, i, k, p, q.in, last, leaves);
      if (q.cost < all[w].cost) all[w] = q;
    }
  }
  }
  std::stable_sort(all.begin(), all.end(), less);
  if (g_talk && !g_true.empty()) {   // (for working on this: what the real inputs would have come to; never used)
    std::vector<Input> in; for (int j = i; j <= last; ++j) in.push_back(g_true[2 * j + k]);
    std::printf("    real P%d @%d to %d: %.2f, best %.2f:", k + 1, i - 123, last - 123, follow(at, i, k, p, in, last, leaves), all.empty() ? -1 : all[0].cost);
    for (size_t j = 0; j < in.size() && j < 7; ++j) std::printf(" (%d,%d %d,%d %d %x)", in[j].x, in[j].y, in[j].cx, in[j].cy, in[j].trigger, in[j].buttons);
    if (!all.empty()) for (size_t j = 0; j < all[0].in.size() && j < 9; ++j) std::printf(" [%d,%d %d,%d %d %x]", all[0].in[j].x, all[0].in[j].y, all[0].in[j].cx, all[0].in[j].cy, all[0].in[j].trigger, all[0].in[j].buttons);
    std::printf("\n");
    if (const double real = follow(at, i, k, p, in, last, leaves); !all.empty() && all[0].cost > real + 1.5) {
      const char* const what[] = {"no buttons", "no trigger", "no C", "neutral after 1", "held from 1", "within 80", "first frame's all along"};
      std::printf("      but"); for (int w = 0; w < 7; ++w) { auto t = in; for (size_t j = 0; j < t.size(); ++j) { Input& e = t[j]; if (w == 0) e.buttons = 0; if (w == 1) e.trigger = 0; if (w == 2) e.cx = e.cy = 0; if (w == 3 && j) e = Input(); if (w == 4 && j) e = in[1]; if (w == 5) e = stick(e, e.x, e.y); if (w == 6) e = in[0]; } std::printf(" %s %.1f,", what[w], follow(at, i, k, p, t, last, leaves)); } std::printf("\n");
    }
  }
  std::vector<PlanP> out;
  for (const Plan& a : all) if (out.size() < most && (out.empty() || a.cost < 3 * out[0]->cost + 3) && std::none_of(out.begin(), out.end(), [&](const PlanP& o) { return o->in == a.in; })) out.push_back(std::make_shared<const Plan>(a));
  return out;
}
static Input keep_on(Input i) { i.buttons &= 0xC60; i.cx = i.cy = 0; return i; }   // what stays down after a press: a jump, a shoulder

// Ways through the air once `in` is done (its last input held on to): one way, one way then another, and falling fast from
// some frame on.
static void flights(std::vector<Plan>& all, int i, int k, const std::vector<Input>& in, int last) {
  const Input h = keep_on(in.back()); const int from = i + (int)in.size();
  const auto add = [&](int a, int m, int b, int y) { std::vector<Input> t = in; for (int j = 0; j < m; ++j) t.push_back(stick(h, a, 0)); t.push_back(stick(h, b, y)); all.push_back({i, t, 0}); };
  for (int x : {-80, -50, 0, 50, 80}) add(x, 0, x, 0);
  for (int m : {2, 4, 7, 11}) if (from + m <= last) for (int x : {-80, 0, 80}) for (int z : {-80, 0, 80}) if (x != z) add(x, m, z, 0);
  // Where the clues go down quicker than a fall does.
  int was = -1; float y = 0;
  for (int j = std::max(i, from - 2); j <= last; ++j) if (seen(j, k)) {
    if (was >= 0 && (g.clue(j, k).y - y) / (j - was) < -2 - g_box / (j - was)) {
      for (int f = std::max(from, was - 2); f <= std::max(from, j); ++f) for (int x : {-80, 0, 80}) for (int z : {-57, 0, 57}) add(x, f - from, z, z ? -57 : -80);
      break;
    }
    was = j; y = g.clue(j, k).y;
  }
}

// What player k might do from frame i on, when something is about to be decided: a hit's flight, another action, a drift that
// goes wrong. Empty when nothing is.
static std::vector<PlanP> plans(const Version& v, int i, int k, const Pair& base) {
  const Input held = base.p[k];
  const Seen& s = v.s[k];
  if (!s.there || (v.plan[k] && i < v.plan[k]->from + (int)v.plan[k]->in.size())) return {};
  std::vector<Plan> all;
  // While a hit holds the fighter: where the stick is as it lets go.
  const int thrown = s.action >= 239 && s.action <= 243 && !hurt(wanted(i, k)) ? until(i, k, 3, hurt) : 99;   // or a throw
  const bool shielded = s.action == 181 && v.m[k].hitlag > 0;
  if ((hurt(s.action) && v.m[k].hitlag > 0) || shielded || thrown < 3) {
    // (The stick counts a frame before the one a hit lets go at; a throw's, at that one.)
    const int left = thrown < 3 ? thrown + 1 : (int)std::ceil(v.m[k].hitlag) - 1;
    if (left < 1) return {};
    int last = i + left;
    const int b = wanted(std::min(i + left + 1, g.frames() - 1), k);
    while (last < std::min(g.frames() - 1, i + left + 32) && (!seen(last + 1, k) || (g.clue(last + 1, k).there && g.clue(last + 1, k).action == b))) ++last;
    Input r = rest(held); if (shielded) { r.buttons = held.buttons & 0x60; r.trigger = held.trigger; if (!shoulder(r)) r.buttons = 0x40; }
    bool tech = false;
    if (hurt(s.action) && v.since[k] > 40 && until(i, k, left + 8, [](int x) { return x >= 199 && x <= 204; }) < 99) tech = true;   // teched as it lets go: pressed then, since nothing pressed before that counts
    Input let = r; if (tech) let.buttons = 0x40;
    for (const auto& q : kSticks) {
      const Input c = stick(r, q[0], q[1]);
      std::vector<Input> in((size_t)left, c); in.push_back(let); all.push_back({i, in, 0});
      if (std::hypot(held.x, held.y) > 60 && std::hypot(q[0], q[1]) > 60) {   // held over already: turned there, or gone there at the end
        const double from = std::atan2(held.y, held.x); double turn = std::atan2(q[1], q[0]) - from; while (turn > 3.14159) turn -= 6.28319; while (turn < -3.14159) turn += 6.28319;
        for (int whole : {0, 1}) { for (int j = 0; j < left; ++j) { const double a = from + turn * (whole ? (j + 1.0) / left : j == left - 1); in[j] = stick(r, (int)std::lround(80 * std::cos(a)), (int)std::lround(80 * std::sin(a))); } all.push_back({i, in, 0}); }
      }
      if (left >= 3 && (q[0] || q[1])) {   // leaning that way first, or it would be a flick, which moves the fighter
        const Input l = stick(r, q[0] ? (q[0] > 0 ? 24 : -24) : 0, q[1] ? (q[1] > 0 ? 24 : -24) : 0);
        for (int j = 0; j < std::min(4, left - 1); ++j) in[j] = l;
        all.push_back({i, in, 0});
      }
    }
    auto some = best_of(v.at, i, k, base, all, last, (size_t)(left - 1), 3);
    if (some.empty() || some[0]->cost < 1.5) return some;
    all.clear();
    for (const auto& p : some) all.push_back(*p);
    // The way it flies is the stick's at the end; where it flies from can be shifted without it: by the C-stick (3 units) and by
    // flicks before (6 each). So: the sticks that give the right movement, then what makes up for the rest.
    static const int kC[][2] = {{80, 0}, {-80, 0}, {0, 80}, {0, -80}, {57, 56}, {-57, 56}, {57, -56}, {-57, -56}};
    struct Way { Input c; Shape s; };
    std::vector<Way> flies;
    for (const auto& q : kSticks) { Way w{stick(r, q[0], q[1]), {i + left}}; std::vector<Input> in((size_t)left, stick(r, 0, 0)); in.back() = w.c; in.push_back(let); follow(v.at, i, k, base, in, last, false, &w.s); if (w.s.cost < 1e8) flies.push_back(w); }
    std::stable_sort(flies.begin(), flies.end(), [](const Way& a, const Way& b) { return a.s.cost < b.s.cost; });
    if (flies.size() > 5) flies.resize(5);
    int jump = -1; for (int j = i; j < i + left - 1; ++j) if (seen(j, k) && std::hypot(g.clue(j, k).x - s.x, g.clue(j, k).y - s.y) > 3 + g_box) { jump = j - i; break; }   // a flick that shows
    if (g_talk) { std::printf("    flies (left %d, jump %d):", left, jump); for (const Way& w : flies) std::printf(" (%d,%d) %.2f by %.1f %.1f;", w.c.x, w.c.y, w.s.cost, w.s.x, w.s.y); std::printf("\n"); }
    for (const Way& w : flies) {
      struct Fix { double rest; int f, c; }; std::vector<Fix> fix;
      for (int f = -1; f < (left >= 2 ? (int)std::size(kSticks) : 0); ++f) for (int c = -1; c < 8; ++c) {
        if (f >= 0 && std::hypot(kSticks[f][0], kSticks[f][1]) < 60) continue;
        double x = w.s.x, y = w.s.y;
        if (f >= 0) { x += 6 * kSticks[f][0] / 80.0; y += 6 * kSticks[f][1] / 80.0; }
        if (c >= 0) { x += 3 * (kC[c][0] - w.c.x) / 80.0; y += 3 * (kC[c][1] - w.c.y) / 80.0; }
        fix.push_back({std::hypot(x, y), f, c});
      }
      std::stable_sort(fix.begin(), fix.end(), [](const Fix& a, const Fix& b) { return a.rest < b.rest; });
      for (size_t n = 0; n < fix.size() && n < 8; ++n) for (int at : {left - 2, std::max(0, left - 4), jump}) {
        if (at < 0) { if (fix[n].f >= 0) continue; at = 0; }
        std::vector<Input> in((size_t)left, stick(r, 0, 0)); in.back() = w.c;
        if (fix[n].f >= 0) for (int j = at; j < left - 1; ++j) in[j] = stick(r, kSticks[fix[n].f][0], kSticks[fix[n].f][1]);
        if (fix[n].c >= 0) { in.back().cx = (int8_t)kC[fix[n].c][0]; in.back().cy = (int8_t)kC[fix[n].c][1]; }
        in.push_back(let); all.push_back({i, in, 0});
        if (fix[n].f < 0) break;
      }
    }
    for (const auto& f : kC) for (int at = 1; at < std::min(left, 14); ++at) { std::vector<Input> in((size_t)left, stick(r, 0, 0)); for (int j = at; j < left; ++j) in[j] = stick(r, f[0], f[1]); in.push_back(let); all.push_back({i, in, 0}); }   // flicked, and held
    some = best_of(v.at, i, k, base, all, last, (size_t)(left - 1), 4);
    if (some.empty() || some[0]->cost < 1.5 || left < 2) return some;
    all.clear(); for (const auto& p : some) all.push_back(*p);
    return best_of(v.at, i, k, base, all, last, (size_t)(left - 2), 4);
  }
  // About to tech: a shoulder pressed now, and the stick for which way.
  if (hurt(s.action) && v.since[k] > 40) if (const int t = until(i, k, 12, [](int x) { return x >= 199 && x <= 204; }); t > 0 && t < 99) {
    for (const auto& q : kSticks) for (int cy : {0, -80}) { Input c = stick(Input(), q[0], q[1]); c.buttons = 0x40; std::vector<Input> in(1, c); c.cy = (int8_t)cy; in.insert(in.end(), (size_t)t, c); c.cy = 0; in.push_back(c); all.push_back({i, in, 0}); }
    return best_of(v.at, i, k, base, all, std::min(i + t + 8, g.frames() - 1), 0, 2);
  }
  // A shield that is hit: which way it leans decides when. Leaned little by little, or it would be a roll. The other fighter
  // is already on the way.
  if ((s.action == 178 || s.action == 179) && (hurtful(v.s[1 - k].action))) if (const int t = until(i, k, 14, [](int x) { return x == 181; }); t > 0 && t < 99) {
    for (const Input& down : {held, [] { Input c; c.buttons = 0x40; return c; }(), [] { Input c; c.trigger = 50; return c; }(), [] { Input c; c.trigger = 77; return c; }(), [] { Input c; c.trigger = 105; return c; }(), [] { Input c; c.trigger = 140; return c; }()}) for (int d = 0; d < 18; ++d) {   // (or there at once)
      const double a = (d % 9) * 0.785398; std::vector<Input> in;
      for (int j = 0; j <= t; ++j) { const double m = d == 17 ? std::hypot(held.x, held.y) : d == 8 ? 0 : d > 8 ? 80 : std::min(80, 24 + j * 14); if (d == 17) { in.push_back(stick(rest(held), held.x, held.y)); in.back().buttons = down.buttons & 0x60; in.back().trigger = down.trigger; continue; } in.push_back(stick(rest(held), (int)(m * std::cos(a)), (int)(m * std::sin(a)))); in.back().buttons = down.buttons & 0x60; in.back().trigger = down.trigger; }
      all.push_back({i, in, 0});
    }
    auto some = best_of(v.at, i, k, base, all, [&] { int e = i + t + 2; while (e < std::min(g.frames() - 1, i + t + 20) && (!seen(e + 1, k) || (g.clue(e + 1, k).there && g.clue(e + 1, k).action == 181))) ++e; return std::min(e, g.frames() - 1); }(), 99, 3);
    if (!some.empty() && some[0]->cost < 20) return some;
    all.clear();
  }
  // In a jump's crouch: how long the button is held decides how high, the stick how far.
  if (s.action == 24) {
    int t = 1; while (t < 9 && i + t < g.frames() && (!seen(i + t, k) || g.clue(i + t, k).action == 24)) ++t;   // the frames of it left
    const int last = jump_to(std::min(i + t, g.frames() - 1), k, 12);
    const int off_ground = i + t < g.frames() && g.clue(i + t, k).there ? g.clue(i + t, k).action : -1;
    if (off_ground >= 25 && off_ground <= 28) {
      for (int x : {(int)held.x, -80, 0, 80}) for (int z : {-80, 0, 80}) for (int hold : {0, t, t + 8}) {
        std::vector<Input> in; for (int j = 0; j <= t + 1; ++j) in.push_back(stick(j < hold ? held : rest(held), j < t ? x : z, j < t && x == held.x ? held.y : 0));
        all.push_back({i, in, 0});
      }
      for (int x : {(int)held.x, -80, 0, 80}) for (int hold : {0, t}) { std::vector<Input> in; for (int j = 0; j < t; ++j) in.push_back(stick(j < hold ? held : rest(held), x, x == held.x ? held.y : 0)); in.push_back(rest(in.back())); in.back().x = 0; flights(all, i, k, in, last); }
      auto some = best_of(v.at, i, k, base, all, last, 0, 4);
      if (!some.empty() && some[0]->cost < 20) return some;
      all.clear();
    }
  }
  // Another action, at the next frame or the first one seen after it.
  int at = i; while (at < g.frames() && !seen(at, k)) ++at;
  int change = -1;
  for (int j = at; j < g.frames() && change < 0 && j <= at + 3 + g.shift; ++j) if (seen(j, k)) { if (!g.clue(j, k).there) return {}; if (g.clue(j, k).action != s.action || again(j, k)) change = j; else if (j > i + g.shift) break; }
  if (change >= 0) {
    const int b = g.clue(change, k).action;
    int last = change; while (last < std::min(g.frames() - 1, change + 10) && (!seen(last + 1, k) || (g.clue(last + 1, k).there && g.clue(last + 1, k).action == b))) ++last;
    if (b == 236) { const int e = last; while (last < std::min(g.frames() - 1, e + 14) && (!seen(last + 1, k) || (g.clue(last + 1, k).there && g.clue(last + 1, k).action == 43))) ++last; }   // and the slide it ends in
    if (b == 18 && last < g.frames() - 4 && last < change + 6 && seen(last + 1, k) && g.clue(last + 1, k).there && g.clue(last + 1, k).action == 20) for (int m = 0; m < 3 && (!seen(last + 1, k) || (g.clue(last + 1, k).there && g.clue(last + 1, k).action == 20)); ++m) ++last;   // a turn into a dash
    if (b >= 25 && b <= 28) last = jump_to(change, k, 12);
    bool leaves = false;
    if (b >= 70 && b <= 74) { while (last < std::min(g.frames() - 1, change + 34) && (!seen(last + 1, k) || (g.clue(last + 1, k).there && g.clue(last + 1, k).action == b))) ++last; leaves = last < change + 34 && last + 1 < g.frames() && seen(last + 1, k) && g.clue(last + 1, k).there && !hurt(g.clue(last + 1, k).action); }
    if (b == 24) { int j = change; while (j < std::min(g.frames() - 1, change + 9) && (!seen(j, k) || (g.clue(j, k).there && g.clue(j, k).action == 24))) ++j; if (g.clue(j, k).there && g.clue(j, k).action >= 25 && g.clue(j, k).action <= 28) last = jump_to(j, k, 12); }   // a jump: how high, which way
    int from = change - 1; while (from > i && !seen(from, k)) --from;   // it began at one of from + 1 to change
    const int way = last > change ? (g.clue(last, k).x > g.clue(change, k).x + 0.5f ? 80 : g.clue(last, k).x < g.clue(change, k).x - 0.5f ? -80 : 0) : 0;
    List now; if (b == 236) for (const auto& q : kSticks) { Input c = stick(rest(held), q[0], q[1]); c.buttons = 0x40; now.add(c); }
    now.add(held); now.add(rest(held)); now.add(Input()); if (leaves) for (uint16_t press : {0x40, 0x10}) { Input c = rest(held); c.buttons = press; now.add(c); c = held; c.buttons |= press; now.add(c); }
    usual(now, k, s.action, b, s.facing, 26);
    for (size_t j = 0, most = std::min<size_t>(14, now.v.size()); j < most; ++j) { Input c = now.v[j]; if (std::abs(c.x) > 22) { c.x = (int8_t)-c.x; now.add(c); } }   // (a fighter turning round faces either way)
    const size_t n0 = now.v.size();
    if (way) for (size_t j = 0; j < n0 && j < 12; ++j) { Input c = now.v[j]; now.add(stick(c, way, 0)); }
    struct Good { double cost; std::vector<Input> in; };
    std::vector<Good> good;
    for (int start = std::max(i, change - 3); start <= std::min(change + g.shift, last); ++start) {   // (seen all along: only change itself)
      if (g.shift ? start < change - g.shift : start < change && seen(start, k)) continue;
      List lead;
      if (start == i) lead.add(held);
      else { lead.add(held); lead.add(rest(held)); lead.add(rest(stick(held, 0, 0))); lead.add(stick(held, 0, 0)); usual(lead, k, s.action, b, s.facing, 4, g_leads); if (way) lead.add(stick(rest(held), way, 0)); }
      for (const Input& l : lead.v) {
        go_to(v.at); bool ok = true;
        Pair q = base;
        for (int j = i; j < start && ok; ++j) { q.p[k] = j == start - 1 ? l : held; ++g_tries; const Result r = step(q); ok = off(r.p[k], j, k) == 0; }
        if (!ok) continue;
        const StateP there = start == i ? v.at : keep();
        int found = 0;
        for (const Input& c : now.v) {
          go_to(there); q.p[k] = c; ++g_tries; Result r = step(q);
          if ((!seen(start, k) || g.shift) && r.p[k].action != b) continue;
          const double o = off(r.p[k], start, k);
          if (o >= 1e5) continue;
          std::vector<Input> in; for (int j = i; j < start; ++j) in.push_back(j == start - 1 ? l : held);
          in.push_back(c);
          good.push_back({o, in});
          if (++found >= (b == 236 ? 27 : 12)) break;
        }
      }
    }
    std::stable_sort(good.begin(), good.end(), [](const Good& a, const Good& b) { return a.cost < b.cost; });
    if (good.size() > 30) good.resize(30);
    if (b == 24) { std::set<std::pair<int, int>> had; std::vector<Good> few; for (const Good& w : good) if (had.insert({w.in.back().buttons & 0xC00, (w.in.back().x > 40) - (w.in.back().x < -40)}).second) few.push_back(w); good = few; }   // which button, which way
    const bool falls = last > change && b >= 25 && g.clue(change, k).y - g.clue(last, k).y > 2.0f * (last - change);
    for (int j = change + 1; j <= last; ++j) if (again(j, k)) { last = j - 1; break; }
    const bool flies = (b >= 25 && b <= 34) || (b >= 65 && b <= 69);
    if (flies) { while (last < std::min(g.frames() - 1, change + 16) && (!seen(last + 1, k) || (g.clue(last + 1, k).there && g.clue(last + 1, k).action == b && !again(last + 1, k)))) ++last; std::set<std::tuple<int, int, int>> had; for (const Good& w : good) if (had.size() < 6 && had.insert({(w.in.back().buttons & 0xF70) * 3 + (w.in.back().x > 40 ? 1 : w.in.back().x < -40 ? 2 : 0), w.in.back().cx || w.in.back().cy, w.in.size()}).second) flights(all, i, k, w.in, last); }
    for (const Good& w : good) {
      const Input c = w.in.back();
      Plan a{i, w.in, 0, (int)w.in.size() - 1}; a.in.push_back(keep_on(c)); if (b == 236) a.in.back() = Input(); all.push_back(a); if (b == 236) continue;
      if (c.x || c.y) { a.in.back() = stick(a.in.back(), 0, 0); all.push_back(a); }
      if (falls) for (int x : {0, 57, -57}) { a.in.back() = stick(rest(c), x, x ? -57 : -80); all.push_back(a); }
      if (b == 24) {   // through the crouch one way, off the ground maybe another
        if (&w - good.data() > 7) break;
        int m = 1; while (change + m < g.frames() && m < 9 && (!seen(change + m, k) || g.clue(change + m, k).action == 24)) ++m;
        for (int x : {-80, 0, 80}) for (int z : {-80, 0, 80}) for (const Input& down : {rest(c), keep_on(c)}) { Plan t{i, w.in, 0}; for (int j = 1; j < m; ++j) t.in.push_back(stick(down, x, 0)); t.in.push_back(stick(down, z, 0)); all.push_back(t); }
        continue;
      }
      if (b >= 25 && b <= 69 && (b <= 28 || b >= 65)) { for (int x : {-80, 80}) if (c.x != x) { a.in.back() = stick(keep_on(c), x, 0); all.push_back(a); } }
      else if (way && c.x != way) { a.in.back() = stick(a.in.back(), way, 0); all.push_back(a); }
    }
    return best_of(v.at, i, k, base, all, last, 0, 4, leaves);
  }
  // Going on as it is will soon be wrong.
  double side = 0;
  if (v.plan[k] && v.plan[k]->cost < 2.5 && i < v.plan[k]->from + (int)v.plan[k]->in.size() + 3) return {};   // (just thought about)
  (void)side;
  if (i > 82 && !hurt(s.action) && !grabbed(s.action)) {
    int last = i; while (last < std::min(g.frames() - 1, i + 14) && (!seen(last + 1, k) || (g.clue(last + 1, k).there && g.clue(last + 1, k).action == s.action && !again(last + 1, k)))) ++last;
    const Input h = keep_on(held);
    if (follow(v.at, i, k, base, {h}, std::min(last, i + 7)) < 1.2) return {};
    all.push_back({i, {h}, 0});
    for (int m : {2, 4, 7}) if (i + m <= last) for (int x : {(int)h.x, -80, 0, 80}) for (int z : {-80, 0, 80}) if (x != z && (x != h.x || std::abs(x) % 80)) { std::vector<Input> in((size_t)m, stick(h, x, x == h.x ? h.y : 0)); in.push_back(stick(h, z, 0)); all.push_back({i, in, 0}); }   // one way, then another
    for (int x : {-80, -50, 0, 50, 80}) { all.push_back({i, {stick(h, x, 0)}, 0}); if (h.y) all.push_back({i, {stick(h, x, h.y)}, 0}); }
    if (v.m[k].air) for (int x : {(int)h.x, -80, 0, 80}) flights(all, i, k, {stick(h, x, x == h.x ? h.y : 0)}, last);
    return best_of(v.at, i, k, base, all, last, 0, 3);
  }
  return {};
}

struct Guide { std::vector<Pair> in; int from = 0; double change = 0; };   // an earlier try's inputs, to stay near

// One frame for every version. The new ones, not yet thinned out.
static std::vector<Version> advance(const std::vector<Version>& all, int i, const Guide* guide) {
  std::vector<Version> out;
  std::vector<Pair> worked;            // what did it for another version this frame
  std::vector<PlanP> ways[2]; std::set<std::tuple<int, int, int, int>> looked[2];
  const size_t enough = g_many * 8;
  const bool waiting = i < 82;   // the countdown: nothing a player does counts yet
  bool planned[2] = {};
  for (const Version& v : all) for (int k = 0; k < 2; ++k) if (v.plan[k] && i < v.plan[k]->from + (int)v.plan[k]->in.size() && v.plan[k]->cost < 2.5) planned[k] = true;
  for (size_t n = 0; n < all.size() && out.size() < enough; ++n) {
    const Version& v = all[n];
    size_t made = 0;
    Pair held; held.p[0] = v.node->in.p[0]; held.p[1] = v.node->in.p[1];
    Pair base = held; PlanP with[2];
    const auto attempt = [&](const Pair& p, double d[2]) {
      const Result r = play(v.at, p);
      d[0] = off(r.p[0], i, 0); d[1] = off(r.p[1], i, 1);
      if (d[0] != 0 || d[1] != 0) return false;
      Version w = next(v, i, p, r); w.at = keep();
      for (int k = 0; k < 2; ++k) w.plan[k] = with[k] ? with[k] : p.p[k] == base.p[k] ? v.plan[k] : nullptr;
      for (int k = 0; k < 2; ++k) if (w.plan[k] && i - w.plan[k]->from < (int)w.plan[k]->in.size() + 4) w.cost += (float)(0.5 * (std::min(12.0, w.plan[k]->cost) - w.ahead[k])); else if (hurt(w.s[k].action) && w.m[k].hitlag > 1) w.cost += 5;
      out.push_back(std::move(w)); ++made;
      return true;
    };
    double d[2];
    if (guide && i >= guide->from && i - guide->from < (int)guide->in.size()) { base = guide->in[i - guide->from]; }
    for (int k = 0; k < 2; ++k) if (v.plan[k] && i - v.plan[k]->from < (int)v.plan[k]->in.size()) base.p[k] = v.plan[k]->in[i - v.plan[k]->from];
    for (int k = 0; k < 2; ++k) if (grabbed(v.s[k].action)) base.p[k] = other(v, i, k, base.p[k]);
    const bool ok = attempt(base, d);
    double first[2] = {d[0], d[1]};
    // What is about to be decided, worked out for the first few versions and tried by all.
    if (!waiting) {
      for (int k = 0; k < 2; ++k) {
        if (looked[k].size() >= (v.m[k].hitlag > 1 ? 4u : 2u) || (!looked[k].empty() && !ways[k].empty() && ways[k][0]->cost < 1.5)) continue;
        if (planned[k] || (v.m[k].hitlag > 0 && !hurt(v.s[k].action) && v.s[k].action != 181)) continue;
        // (the same speeds lead to the same plans)
        const std::tuple<int, int, int, int> kind{v.s[k].action, (int)std::floor((v.m[k].self_x + v.m[k].ground_x) / 0.1f), (int)std::floor(v.m[k].hit_x / 0.05f), (int)std::floor((v.m[k].hit_y + v.m[k].self_y) / 0.05f)};
        if (looked[k].count(kind)) continue;
        const uint64_t f0 = g_tries; const double t0 = now(); auto w = plans(v, i, k, base); g_spent[0] += g_tries - f0;
        if (g_talk && g_tries - f0 > 2) std::printf("  plan @%d P%d action %d hitlag %.1f: %llu tries %.2f s, %zu, best %.2f [%d,%d %d,%d %x]\n", i - 123, k + 1, v.s[k].action, v.m[k].hitlag, (unsigned long long)(g_tries - f0), now() - t0, w.size(), w.empty() ? -1 : w[0]->cost, w.empty() ? 0 : w[0]->in.back().x, w.empty() ? 0 : w[0]->in.back().y, w.empty() ? 0 : w[0]->in.back().cx, w.empty() ? 0 : w[0]->in.back().cy, w.empty() ? 0 : w[0]->in[0].buttons);
        if (g_tries - f0 > 2) looked[k].insert(kind);
        // (Going over it again: not the same choice as last time.)
        if (guide) { std::vector<std::pair<double, PlanP>> o; for (const auto& p : w) o.push_back({(p->cost + 0.3) * std::exp(rnd(300) / 100.0 - 1.5), p}); std::stable_sort(o.begin(), o.end(), [](auto& a, auto& b) { return a.first < b.first; }); for (size_t j = 0; j < w.size(); ++j) w[j] = o[j].second; }
        if (!w.empty()) { ways[k].insert(ways[k].begin(), w.begin(), w.end()); } }
      // Its own plans, or the best of the others'.
      const auto with_plan = [&](const PlanP& x, const PlanP& y) { Pair q = base; with[0] = x; with[1] = y; if (x) q.p[0] = x->in[0]; if (y) q.p[1] = y->in[0]; attempt(q, d); with[0] = with[1] = nullptr; };
      const size_t some[2] = {std::min(ways[0].size(), n < 4 ? size_t{3} : size_t{1}), std::min(ways[1].size(), n < 4 ? size_t{3} : size_t{1})};
      if (some[0] && some[1]) { with_plan(ways[0][0], ways[1][0]); for (size_t a = 1; a < 3; ++a) { if (a < some[0]) with_plan(ways[0][a], ways[1][0]); if (a < some[1]) with_plan(ways[0][0], ways[1][a]); } }
      for (int k = 0; k < 2; ++k) if (first[1 - k] == 0 && !(some[1 - k] && made)) for (size_t a = 0; a < some[k]; ++a) with_plan(k ? nullptr : ways[k][a], k ? ways[k][a] : nullptr);
      bool met = false; for (int k = 0; k < 2; ++k) met |= struck(i + 1, k) || (v.s[k].action != 181 && until(i, k, 1, [](int x) { return x == 181; }) < 99);
      if (made >= 2 && !met) continue;
    }
      // A shield about to be hit: how hard it is held decides how far the fighter slides.
      for (int k = 0; k < 2; ++k) if (v.s[k].action != 181 && !waiting && until(i, k, 1, [](int x) { return x == 181; }) < 99)
        for (int hard : {999, 140, 50, 77, 105}) {   // (a click is the hardest)
          if (n >= 4) break; Pair q = base; Input& c = q.p[k]; c = rest(c); if (hard == 999) c.buttons = 0x40; else c.trigger = (uint8_t)hard; if (!(q.p[k] == base.p[k])) attempt(q, d); }
    if (ok && waiting) return out;
    if (ok) {
      // A hit about to land: a stick already held over to a side as it does moves the fighter otherwise than one pushed later.
      for (int k = 0; k < 2; ++k) if (n < 4 && struck(i + 1, k)) for (int a = 0; a < 8; ++a) { Pair q = base; q.p[k] = stick(q.p[k], (int)std::lround(80 * std::cos(a * 0.785398)), (int)std::lround(80 * std::sin(a * 0.785398))); if (!(q.p[k] == base.p[k])) attempt(q, d); }
      const int more = all.size() >= g_many ? 1 : all.size() * 2 >= g_many ? 2 : 4;
      for (int e = 0; e < more; ++e) { Pair q = base; const int k = rnd(2); q.p[k] = other(v, i, k, base.p[k]); if (rnd(4) == 0) q.p[1 - k] = other(v, i, 1 - k, base.p[1 - k]); if (q.p[0] == base.p[0] && q.p[1] == base.p[1]) continue; attempt(q, d); }
      // About to fall fast: the stick has to come from higher up.
      for (int k = 0; k < 2; ++k) if (v.m[k].air && !hurt(v.s[k].action) && base.p[k].y < -20 && seen(i + 1, k) && seen(i, k) && g.clue(i + 1, k).there && g.clue(i + 1, k).y - g.clue(i, k).y < v.m[k].self_y - 1 - 2 * g_box) { Pair q = base; q.p[k] = stick(q.p[k], q.p[k].x, 0); attempt(q, d); }
      continue;
    }
    for (const Pair& w : worked) { if (made >= 5) break; attempt(w, d); }
    if (made >= 2) continue;
    if (g_talk && n < 4) for (int k = 0; k < 2; ++k) if (first[k] != 0) { const Result r = play(v.at, base); std::printf("    %d version %zu P%d off %.4g: action %d want %d, %.2f %.2f want %.2f %.2f, was %.2f, speed %.3f, held %d,%d %x\n", i - 123, n, k + 1, first[k], r.p[k].action, g.clue(i, k).action, r.p[k].x, r.p[k].y, g.clue(i, k).x, g.clue(i, k).y, v.s[k].x, v.m[k].ground_x, base.p[k].x, base.p[k].y, base.p[k].buttons); }
    if (out.size() >= g_many * 2 / 3) continue;   // enough others go on
    // Who no longer fits gets other inputs, one player at a time.
    const uint64_t c0 = g_tries; struct Count { uint64_t from; ~Count() { g_spent[2] += g_tries - from; } } count{c0};
    const bool hard = out.empty() && n >= 2 && n < 5;
    if (out.empty() && n >= 16) break;
    std::vector<Input> good[2];
    for (int k = 0; k < 2; ++k) {
      if (first[k] == 0) { good[k].push_back(base.p[k]); continue; }
      List l; const Input h = held.p[k];
      l.add(h); l.add(rest(h)); l.add(Input());
      const int b = wanted(i, k);
      // Lower than a fall gives: a fast fall. Moved while a hit holds it: the stick flicked.
      if (v.m[k].air && seen(i, k) && first[k] < 1e5 && g.clue(i, k).y < v.s[k].y + v.m[k].self_y - 0.3) for (int x : {(int)h.x, 0, 57, -57}) { l.add(stick(rest(h), x, x == 0 ? -80 : -57 - (std::abs(x) != 57) * 20)); }
      if (v.m[k].hitlag > 1 && first[k] < 1e5) for (int x : {-80, 0, 80}) for (int y : {-80, 0, 80}) l.add(stick(rest(h), x, y));
      if (b >= 0) usual(l, k, v.s[k].action, b, v.s[k].facing, out.empty() ? 60 : 24);
      if (hard) every(l, h);
      std::vector<std::pair<double, Input>> near;
      const auto look = [&](const Input& c) { Pair q = base; q.p[k] = c; const Result r = play(v.at, q); const double e = off(r.p[k], i, k); if (e == 0) good[k].push_back(c); else if (e < 1e5) near.push_back({e, c}); return e; };
      for (const Input& c : l.v) { look(c); if (good[k].size() >= 6) break; }
      // The right action in a place a little off: other sticks round the nearest.
      if (good[k].size() < 4 && !near.empty()) {
        std::stable_sort(near.begin(), near.end(), [](auto& a, auto& b) { return a.first < b.first; });
        for (int size : {20, 8, 3}) { const Input c = near[0].second; double best = near[0].first; for (int m = 0; m < 10 && good[k].size() < 5; ++m) { const Input q = stick(c, c.x + rnd(2 * size + 1) - size, c.y + rnd(2 * size + 1) - size); if (const double e = look(q); e > 0 && e < best) { best = e; std::swap(near[0], near.back()); } } }
        // The stick straight left or right, all of it.
        if (good[k].empty()) for (int x = -80; x <= 80; x += 8) look(stick(near[0].second, x, 0));
      }
    }
    if (good[0].empty() || good[1].empty()) {
      // The dice: a few random numbers more or fewer.
      if (out.empty() && n < 2) for (int m = 1; m <= 120 && made < 3; ++m) { Pair q = base; for (int k = 0; k < 2; ++k) if (!good[k].empty()) q.p[k] = good[k][0]; q.seed = after(v.at->seed, m & 1 ? (m + 1) / 2 : -m / 2); attempt(q, d); }
      continue;
    }
    for (int m = 0; m < 8 && made < 5; ++m) {
      Pair q; for (int k = 0; k < 2; ++k) q.p[k] = good[k][m < (int)good[k].size() ? m : rnd((int)good[k].size())];
      if (attempt(q, d) && worked.size() < 10) worked.push_back(q);
      if (good[0].size() * good[1].size() == 1) break;
    }
  }
  // What a version without a plan comes to isn't known: worse than the best plan, not free.
  for (int k = 0; k < 2; ++k) {
    const auto planned_on = [&](const Version& v) { return v.plan[k] && i - v.plan[k]->from < (int)v.plan[k]->in.size() + 4; };
    double least = 1e9; for (const Version& v : out) if (planned_on(v)) least = std::min(least, v.plan[k]->cost);
    if (least < 1e9) for (Version& v : out) if (!planned_on(v)) v.cost += (float)(0.5 * std::min(12.0, least) + 1);
  }
  return out;
}

static double g_alike = std::getenv("VSLP_ALIKE") ? std::atof(std::getenv("VSLP_ALIKE")) : 1.0;   // what each more that moves the same way counts
// A varied few: first one of each kind (how each fighter moves, where in the clue's room it is, what is held), cheapest first.
static std::vector<Version> thin(std::vector<Version> all, size_t most) {
  if (all.size() <= 1) return all;
  std::stable_sort(all.begin(), all.end(), [](const Version& a, const Version& b) { return a.cost < b.cost; });
  std::map<std::vector<int>, int> kinds, moves;   // moves: how the fighters are and move alone, whatever is held
  std::vector<std::pair<double, size_t>> order;
  for (size_t n = 0; n < all.size(); ++n) {
    const Version& v = all[n]; std::vector<int> key, move;
    for (int k = 0; k < 2; ++k) {
      const Moving& m = v.m[k]; const Input& h = v.node->in.p[k];
      for (float x : {m.self_x + m.hit_x + m.ground_x, m.self_y + m.hit_y}) key.push_back((int)std::floor(x / 0.06f));
      for (float x : {v.s[k].x, v.s[k].y}) key.push_back((int)std::floor(x / (g_near * 0.4f)));
      move.insert(move.end(), key.end() - 4, key.end());
      if (hurt(v.s[k].action) && v.m[k].hitlag <= 0 && !struck(v.node->frame + 1, k)) { key.push_back(v.since[k] < 41); continue; }   // in flight nothing held counts, but for a tech
      key.push_back(v.since[k] < 7 ? 0 : v.since[k] < 20 ? 1 : v.since[k] < 41 ? 2 : 3);
      if (v.s[k].action >= 178 && v.s[k].action <= 181) key.push_back(h.buttons & 0x60 ? 9 : h.trigger / 25);   // how hard a shield is held
      key.push_back((h.buttons & 0xF70 ? 1 : 0) + (h.x > 22 ? 2 : h.x < -22 ? 4 : 0) + (h.y > 22 ? 8 : h.y < -22 ? 16 : 0)); key.push_back(v.mash[k]); key.push_back(v.plan[k] && v.node->frame - v.plan[k]->from + 1 < (int)v.plan[k]->in.size() ? (int)(v.plan[k]->cost * 4) : -1);
    }
    if (const int same = kinds[key]++; same < 2) order.push_back({v.cost + 1.5 * same + g_alike * moves[move]++ + rnd(100) * 0.004, n});
  }
  std::sort(order.begin(), order.end());
  std::vector<Version> out;
  for (size_t n = 0; n < order.size() && n < most; ++n) out.push_back(std::move(all[order[n].second]));
  for (Version& v : out) if (v.node->frame % kEvery == 0) v.node->after = v.at;
  return out;
}

static std::vector<Pair> line(const NodeP& last, int from) { std::vector<Pair> v; for (Node* n = last.get(); n && n->frame >= from; n = n->up.get()) v.push_back(n->in); std::reverse(v.begin(), v.end()); return v; }
static void save(const NodeP& last) {
  if (std::getenv("VSLP_FROM")) return;
  const auto v = line(last, 0); std::vector<Input> o; for (const Pair& p : v) { o.push_back(p.p[0]); o.push_back(p.p[1]); }
  write_inputs(g_out.c_str(), o);
  FILE* f = std::fopen((g_out + ".seeds").c_str(), "w");
  for (size_t i = 0; i < v.size(); ++i) if (v[i].seed) std::fprintf(f, "%d %08X\n", (int)i + g.setup.first, v[i].seed);
  std::fclose(f);
}

static int g_since[2] = {60, 60};   // at the start
// The version at an earlier frame along a line, its state played again from the nearest kept one.
static bool back_to(const Version& end, int frame, Version* out) {
  const Node* n = end.node.get(); std::vector<const Node*> path; NodeP at = end.node;
  while (n && !(n->frame < frame && n->after))   // (before it, so that at least one frame is played: its speeds are wanted)
    { path.push_back(n); at = n->up; n = n->up.get(); }
  if (!n) return false;
  Version v; v.node = at; v.at = n->after;
  // (what the state looks like: known from playing on; the frame itself for its own)
  bool any = false;
  for (auto it = path.rbegin(); it != path.rend() && (*it)->frame <= frame; ++it) {
    const Result r = play(v.at, (*it)->in);
    NodeP up = v.node; Version w = next(v, (*it)->frame, (*it)->in, r); w.at = keep(); w.node->up = up; w.cost = w.past = 0; v = w; any = true;
  }
  if (!any) return false;
  for (int k = 0; k < 2; ++k) {   // when a shoulder was last pressed
    int m = 0; const Node* q = v.node.get(); while (m < 60 && q->up && !(shoulder(q->in.p[k]) && !shoulder(q->up->in.p[k]))) { ++m; q = q->up.get(); }
    v.since[k] = (uint8_t)(q->up || m >= 60 ? m : std::min(60, m + g_since[k] + 1));
  }
  *out = v; return true;
}

// The best line played again from its start, against the exact clues: what the blurring hid.
static int g_first = 1;
static void judge(const NodeP& last, const StateP& start, const char* path) {
  Match x; x.load(path);
  const auto v = line(last, g_first); double sum = 0, most = 0; int wrong = 0, unseen_wrong = 0, percent = 0, count = 0, big = 0;
  go_to(start);
  for (size_t j = 0; j < v.size(); ++j) {
    const Result r = step(v[j]); const int i = g_first + (int)j;
    for (int k = 0; k < 2; ++k) {
      const Clue& c = x.clue(i, k); if (!c.there) continue;
      const double d = std::hypot(r.p[k].x - c.x, r.p[k].y - c.y); sum += d; most = std::max(most, d); big += d > 2; ++count;
      if (r.p[k].action != c.action) { ++wrong; unseen_wrong += g.clue(i, k).there == 2; }
      percent += r.p[k].percent != c.percent;
    }
  }
  std::printf("against the real match: %d player-frames, places off by %.3f on average, %.2f at most, %d by more than 2; actions wrong %d (%d of them not seen); percent not the same %d\n", count, sum / std::max(1, count), most, big, wrong, unseen_wrong, percent);
}

static void body() {
  const double t0 = now();
  Version start; start.at = keep(); start.node = std::make_shared<Node>(Node{nullptr, 0, Pair(), start.at});
  for (int k = 0; k < 2; ++k) { start.s[k].there = true; start.s[k].action = g.clue(0, k).action; start.s[k].facing = g.clue(0, k).facing; start.s[k].x = g.clue(0, k).x; start.s[k].y = g.clue(0, k).y; }
  int first = 1;
  if (const char* e = std::getenv("VSLP_FROM")) {   // "FRAME TRUE.inputs": a stretch by itself, begun from the real match
    char path[600]; int at = 0; if (std::sscanf(e, "%d %599s", &at, path) != 2) std::exit(2);
    const auto t = read_inputs(path); if (g_talk) g_true = t;
    for (; first <= at + 123; ++first) { Pair p; p.p[0] = t[2 * first]; p.p[1] = t[2 * first + 1]; const Result r = step(p); if (first == at + 123) { Version n = next(start, first, p, r); n.node->up = nullptr; n.at = keep(); n.node->after = n.at; n.past = n.cost = 0; for (int k = 0; k < 2; ++k) { int m = 0; while (m < 60 && first - m > 1 && !(shoulder(t[2 * (first - m) + k]) && !shoulder(t[2 * (first - m - 1) + k]))) ++m; n.since[k] = (uint8_t)m; g_since[k] = m; } start = n; } }
  }
  g_first = first;
  std::vector<Version> all = {start};
  std::vector<Version> best; int furthest = 0, stops = 0, attempts = 0, deepest = 0; double said = t0;
  Guide guide; bool guided = false; int stuck_at = -1, total_backs = 0;
  const int n = std::getenv("VSLP_LONG") ? std::min(g.frames(), first + std::atoi(std::getenv("VSLP_LONG"))) : g.frames();
  int i = first; furthest = first - 1; best = all;
  while (i < n) {
    if (now() - said > 10) { said = now(); std::printf("frame %d (furthest %d), %.0f s, %zu versions, %llu tries\n", i - 123, furthest - 123, said - t0, all.size(), (unsigned long long)g_tries); std::fflush(stdout); if (!best.empty()) save(best[0].node); }
    if (now() - t0 > g_seconds) { std::printf("out of time at frame %d\n", furthest - 123); break; }
    g_again = guided; std::vector<Version> more = advance(all, i, guided ? &guide : nullptr);
    if (!more.empty()) {
      all = thin(std::move(more), g_many);
      if (g_talk) for (int k = 0; k < 2; ++k) { std::printf("  @%d P%d want %d %.2f %.2f:", i - 123, k + 1, g.clue(i, k).action, g.clue(i, k).x, g.clue(i, k).y); for (size_t n = 0; n < all.size(); n += std::max<size_t>(1, all.size() / 4)) std::printf(" (%.2f,%.2f v%.2f c%.1f [%d,%d %x] %d)", all[n].s[k].x, all[n].s[k].y, speed(all[n].m[k]), all[n].cost, all[n].node->in.p[k].x, all[n].node->in.p[k].y, all[n].node->in.p[k].buttons, all[n].since[k]); std::printf(" %zu air%d\n", all.size(), all[0].m[k].air); }
      if (i > furthest) { furthest = i; best = all; }
      ++i;
      if (guided && i > stuck_at + 12) { guided = false; attempts = 0; }
      // Old states along the line are let go of.
      if (i % 50 == 0) { int m = 0; for (Node* q = all[0].node.get(); q; q = q->up.get()) if (++m > kBack) { if (!q->after && m > kBack + 60) break; q->after = nullptr; } }
      continue;
    }
    // Nothing fits any more. Back along one of those that got furthest.
    if (i > stuck_at) { if (g_talk || attempts == 0) { std::printf("frame %d: P1 %d -> %d, P2 %d -> %d: none of %zu fits\n", i - 123, g.clue(i - 1, 0).action, g.clue(i, 0).action, g.clue(i - 1, 1).action, g.clue(i, 1).action, all.size()); std::fflush(stdout); } stuck_at = i; if (!guided) { attempts = 0; ++stops; } }
    if (++attempts > 240) { std::printf("NOT FOUND from frame %d on\n", furthest + 1 - 123); break; }
    static const int kDepth[] = {8, 16, 28, 12, 45, 20, 70, 6, 35, 100, 24, 150};
    const int depth = kDepth[(attempts - 1) % 12] * (1 + (attempts - 1) / 36);   // (further, when that doesn't do it) deepest = std::max(deepest, depth); ++total_backs;
    const Version& e = best[rnd((int)best.size())];
    Version v;
    if (!back_to(e, std::max(first, furthest - depth), &v)) { std::printf("frame %d can't be gone back to\n", furthest - depth - 123); continue; }
    guide.from = v.node->frame + 1; guide.in = line(e.node, guide.from); guided = true;
    all = {v}; i = guide.from;
  }
  if (!best.empty()) save(best[0].node);
  std::printf("%d of %d frames fit; stopped %d times, went back %d times (at most %d frames); %llu tries, %.1f s\n", furthest + 1 - first, n - first, stops, total_backs, deepest, (unsigned long long)g_tries, now() - t0);
  if (const char* e = std::getenv("VSLP_EXACT")) judge(best[0].node, start.at, e);
  std::printf("tries: %llu flights, %llu repairs\n", (unsigned long long)g_spent[0], (unsigned long long)g_spent[2]);
  const Times& t = times(); std::printf("a step %.0f us, of which going back %.0f us (%.0f pages); keeping %.0f us (%.0f pages), %llu kept\n", t.step / t.steps * 1e6, t.ret / std::max<uint64_t>(1, t.returns) * 1e6, (double)t.pages_put / std::max<uint64_t>(1, t.returns), t.keep / t.keeps * 1e6, (double)t.pages_kept / t.keeps, (unsigned long long)t.keeps);
}

int main(int c, char** v) {
  if (c < 6) return 2;
  g.load(v[3]); g_out = v[5];
  if (!g.blurred) { std::fprintf(stderr, "blur.py's clues are wanted\n"); return 2; }
  g_box = std::max(0.02f, g.off); g_near = std::max(0.4f, g.off * 2.5f); g_whole = true;
  if (c > 6) g_seconds = std::atof(v[6]);
  if (c > 7) g_many = (size_t)std::atoi(v[7]);
  if (c > 8) g_rnd.seed((unsigned)std::atoi(v[8]));
  g_talk = std::getenv("VSLP_TALK") != nullptr;
  std::ifstream f(v[4]); std::string l; std::vector<Input>* to = nullptr;
  while (std::getline(f, l)) {
    std::istringstream s(l);
    if (l[0] == 'k' || l[0] == 'p') { char ch; int a, b, d; s >> ch >> a >> b >> d; to = &(l[0] == 'k' ? g_habits : g_leads)[{a, b, d}]; continue; }
    int m, x, y, cx, cy, t, b; s >> m >> x >> y >> cx >> cy >> t >> b;
    Input i; i.x = (int8_t)x; i.y = (int8_t)y; i.cx = (int8_t)cx; i.cy = (int8_t)cy; i.trigger = (uint8_t)t; i.buttons = (uint16_t)b;
    to->push_back(i);
  }
  run(v[1], v[2], g.setup, body);
}
