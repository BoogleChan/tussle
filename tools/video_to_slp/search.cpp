// Finds inputs that make the game do what the clues say, a frame at a time. search.exe LIBRARY ISO GAME.clues HABITS OUT.inputs [last frame or 0 [seconds]]
//
// Each frame is first played with what the players were already doing. A player who then isn't where the clues have them
// gets other inputs: what players usually press for that change of action, then every kind of input. If the action is right
// and the place is not, the stick is narrowed down. If nothing at this frame does it, an earlier frame's input was wrong
// though it looked right (a tech, a short hop, a flick from a stick that never came back): those are changed, the nearest
// first, as long as every frame in between still fits.
// SPDX-License-Identifier: GPL-2.0-or-later
#include <cmath>
#include <deque>
#include <fstream>
#include <functional>
#include <map>
#include <set>
#include <sstream>
#include <tuple>
#include "match.h"
using namespace engine;

static Match g;
static constexpr double kNear = 1e-4;
static std::string g_out;
static int g_end;
static std::map<std::tuple<int, int, int>, std::vector<Input>> g_habits;
static constexpr int kKeep = 130;      // frames that can still be gone back to
static std::vector<Pair> in;           // the inputs so far
static std::deque<StateP> states;      // before each frame, the last kKeep
static int first_state = 0;
static uint64_t g_tries = 0;
static int g_dice = 0;
static double g_started_at, g_seconds = 1e9; static bool g_resume = false, g_talk = false;

static StateP& state(int i) { return states[i - first_state]; }
static bool have(int i) { return i >= first_state && i < first_state + (int)states.size(); }

// How far a frame is from its clue: 0 the same.
static bool g_saw = false;   // something was only a number's last digits off
static double far(const Seen& s, const Clue& c) {
  if (same(s, c)) return 0;
  if (s.there != (c.there != 0)) return 3e6;
  if (s.action != c.action || s.stocks != c.stocks) return 2e6;
  if (!same_pose(s, c)) return 1.5e6;
  double d = 1e-7;
  if (s.facing != c.facing) d += 1e5;
  d += std::fabs((g_whole ? std::floor(s.percent) : s.percent) - c.percent) * 100;
  d += std::hypot((double)s.x - c.x, (double)s.y - c.y);
  if (d < kNear) g_saw = true;
  return d;
}
static double far(const Result& r, int i, int k) { return far(r.p[k], g.clue(i, k)); }

static int face(int i, int k) { return i > 0 && g.clue(i - 1, k).facing < 0 ? -1 : 1; }
static int fighter(int k) { return g.setup.info[0x60 + 0x24 * g.setup.ports[k]]; }

struct Less { bool operator()(const Input& a, const Input& b) const { return std::tie(a.x, a.y, a.cx, a.cy, a.trigger, a.buttons) < std::tie(b.x, b.y, b.cx, b.cy, b.trigger, b.buttons); } };
struct List {   // inputs in the order to try them, each once
  std::vector<Input> v; std::set<Input, Less> seen;
  void add(const Input& i) { if (seen.insert(i).second) v.push_back(i); }
};
static Input stick(Input i, int x, int y) { i.x = (int8_t)x; i.y = (int8_t)y; return i; }

// What the clues' change of action at frame i suggests.
static void usual(List& l, int i, int k, size_t most) {
  if (i < 1) return;
  const int a = g.clue(i - 1, k).action, b = g.clue(i, k).action, f = face(i, k);
  const std::tuple<int, int, int> keys[] = {{fighter(k), a, b}, {fighter(k), -1, b}, {-1, a, b}, {-1, -1, b}};
  size_t n = 0;
  for (const auto& key : keys) {
    const auto it = g_habits.find(key);
    if (it == g_habits.end()) continue;
    for (Input h : it->second) {
      if (n++ >= most) return;
      h.x = (int8_t)(h.x * f); h.cx = (int8_t)(h.cx * f);
      l.add(h);
    }
  }
}
static const int kSticks[][2] = {{0, 0}, {80, 0}, {-80, 0}, {0, 80}, {0, -80}, {57, 56}, {-57, 56}, {57, -56}, {-57, -56}, {50, 0}, {-50, 0}, {0, 50}, {0, -50},
                                 {74, 30}, {-74, 30}, {74, -30}, {-74, -30}, {30, 74}, {-30, 74}, {30, -74}, {-30, -74}, {30, 0}, {-30, 0}, {0, 30}, {0, -30}, {40, -40}, {-40, -40}, {40, 40}, {-40, 40}};
static const uint16_t kButtons[] = {0, 0x100, 0x200, 0x400, 0x40, 0x10, 0x500, 0x600, 0x440, 0x140};
static void every(List& l, const Input& now) {
  for (const auto& s : kSticks) { Input i; i.x = (int8_t)s[0]; i.y = (int8_t)s[1]; i.buttons = now.buttons; i.trigger = now.trigger; l.add(i); }
  for (uint16_t b : kButtons) {
    for (const auto& s : kSticks) { Input i; i.x = (int8_t)s[0]; i.y = (int8_t)s[1]; i.buttons = b; l.add(i); }
    Input i = now; i.buttons = b; l.add(i);
  }
  for (const auto& s : kSticks) { Input i = now; i.buttons = 0; i.cx = (int8_t)s[0]; i.cy = (int8_t)s[1]; l.add(i); i.x = i.y = 0; l.add(i); }
  for (const auto& s : kSticks) { Input i; i.x = (int8_t)s[0]; i.y = (int8_t)s[1]; i.trigger = 70; l.add(i); }
}

// As the game pulls a stick back onto its circle.
static void pull(int& x, int& y) { if (const double m = std::hypot(x, y); m > 80) { x = (int)(x * 80 / m); y = (int)(y * 80 / m); } }

// The stick narrowed down until the place is right. `how` plays an input and says how far off it is; `from` is right but for
// the place. Coarse to fine round the best so far, then all its neighbours.
static bool narrow(Input from, double d, const std::function<double(const Input&)>& how, Input* found, bool c_stick = false, bool smooth = false, int held_x = 999) {
  std::map<std::pair<int, int>, double> tried;
  auto at = [&](int x, int y) {
    if (x < -80 || x > 80 || y < -80 || y > 80 || x * x + y * y > 6400) return 1e9;   // (the game pulls anything further out back to 80)
    const auto it = tried.find({x, y});
    if (it != tried.end()) return it->second;
    Input i = from;
    (c_stick ? i.cx : i.x) = (int8_t)x; (c_stick ? i.cy : i.y) = (int8_t)y;
    return tried[{x, y}] = how(i);
  };
  int x = c_stick ? from.cx : from.x, y = c_stick ? from.cy : from.y;
  if (const double m = std::hypot(x, y); m > 80) { x = (int)(x * 80 / m); y = (int)(y * 80 / m); }
  // Mostly only one of the two directions matters, but not smoothly: all of it, from the nearest value out.
  const auto along = [&](bool upright, int other, int from_here = 999) {
    const int c = from_here != 999 ? from_here : upright ? y : x;
    for (int r = 0; r <= 160; ++r) for (int sign = -1; sign <= 1; sign += 2) {
      const int v = c + sign * r;
      const double e = upright ? at(other, v) : at(v, other);
      if (e < d) { d = e; if (d == 0) { x = upright ? other : v; y = upright ? v : other; return true; } }
    }
    return false;
  };
  if (!smooth) {
    if (held_x != 999 && along(false, 0, held_x)) goto done;   // straight left or right, near where the stick was: what players do
    if (along(false, y) || (y != 0 && along(false, 0))) goto done;
    const int bx = x; if (along(true, bx)) goto done;
    // The stick against its gate, where players mostly have it: all the way round, from here both ways.
    static std::vector<std::tuple<double, int, int>> rim;
    if (rim.empty()) for (int a = -80; a <= 80; ++a) for (int b = -80; b <= 80; ++b) if (const int q = a * a + b * b; q <= 6400 && q > 6178) rim.push_back({std::atan2(b, a), a, b});
    const double here = std::atan2(y, x);
    auto by = rim;
    std::sort(by.begin(), by.end(), [&](const auto& a, const auto& b) { return std::fabs(std::remainder(std::get<0>(a) - here, 6.283185307)) < std::fabs(std::remainder(std::get<0>(b) - here, 6.283185307)); });
    int bestx = x, besty = y;
    for (const auto& [angle, a, b] : by) { const double e = at(a, b); if (e < d) { d = e; bestx = a; besty = b; if (d == 0) break; } }
    x = bestx; y = besty;
    if (d == 0) goto done;
  }
  d = at(x, y);
  for (int round = 0; round < 2; ++round) {
    for (int s = round ? 6 : 24; s >= 1; s = s * 2 / 3) {
      for (bool better = true; better && d > 0;) {
        better = false;
        int bx = x, by = y;
        for (int dx = -1; dx <= 1; ++dx) for (int dy = -1; dy <= 1; ++dy) {
          int qx = x + dx * s, qy = y + dy * s; pull(qx, qy);
          const double e = at(qx, qy);
          if (e < d) { d = e; bx = qx; by = qy; better = true; if (d == 0) { x = bx; y = by; goto done; } }
        }
        x = bx; y = by;
      }
      if (s == 1) break;
    }
    for (int r = 2; r <= 5 && d > 0; ++r)
      for (int dx = -r; dx <= r; ++dx) for (int dy = -r; dy <= r; ++dy)
        if (std::max(std::abs(dx), std::abs(dy)) == r) { const double e = at(x + dx, y + dy); if (e < d) { d = e; if (d == 0) { x += dx; y += dy; goto done; } } }
  }
  if (smooth && d < 0.05) {
    // Many sticks give nearly the same flight (only the part across it steers), few the very same. Those lie on a straight
    // line: a second point of it, then everything beside the line, from here out.
    for (const bool upright : {false, true}) {
      const auto f = [&](int u, int v) { return upright ? at(v, u) : at(u, v); };
      const int u0 = upright ? y : x, v0 = upright ? x : y;
      for (const int u1 : {u0 > 0 ? u0 - 30 : u0 + 30, u0 / 2}) {
        const int most = (int)std::sqrt(6400.0 - u1 * u1);
        int lo = -most, hi = most;
        while (hi - lo > 4) { const int m = (lo + hi) / 2; if (f(u1, m) <= f(u1, m + 1)) hi = m; else lo = m; }
        int v1 = lo;
        for (int v = lo; v <= hi; ++v) if (f(u1, v) < f(u1, v1)) v1 = v;
        if (f(u1, v1) > 0.05 || u1 == u0) continue;
        const double slope = (double)(v1 - v0) / (u1 - u0);
        for (int n = 0; n <= 160; ++n) for (int sign = -1; sign <= 1; sign += 2) for (int off : {0, -1, 1, -2, 2}) {
          const int u = u0 + sign * n, v = (int)std::lround(v0 + slope * (u - u0)) + off;
          if (f(u, v) == 0) { d = 0; x = upright ? v : u; y = upright ? u : v; goto done; }
        }
        break;
      }
    }
  }
done:
  if (d != 0) return false;
  *found = from;
  (c_stick ? found->cx : found->x) = (int8_t)x; (c_stick ? found->cy : found->y) = (int8_t)y;
  return true;
}

static Result play(int i, const Pair& p) { go_to(state(i)); ++g_tries; return step(p); }

// This frame alone, for player k, the other doing `p`'s. True when an input was found (put in p).
static double g_best;   // how near the best came, for the report
static bool this_frame(int i, int k, Pair& p, size_t usual_n, bool all) {
  auto how = [&](const Input& c) { Pair q = p; q.p[k] = c; return far(play(i, q), i, k); };
  const Input held = i > 0 ? in[i - 1].p[k] : Input();
  List l;
  Input free = held; free.buttons = 0; free.trigger = 0; free.cx = free.cy = 0;
  l.add(held); l.add(free); l.add(Input());
  usual(l, i, k, usual_n);
  if (all) every(l, held);
  std::vector<std::pair<double, Input>> near;
  for (const Input& c : l.v) {
    const double d = how(c);
    if (d == 0) { p.p[k] = c; return true; }
    if (d < 1e5) near.push_back({d, c});
    g_best = std::min(g_best, d);
  }
  // The right action, the wrong place: narrow the stick, from the nearest few with different buttons.
  std::stable_sort(near.begin(), near.end(), [](auto& a, auto& b) { return a.first < b.first; });
  std::set<std::pair<int, int>> kinds;
  for (const auto& [d, c] : near) {
    if (!kinds.insert({c.buttons, c.trigger}).second || kinds.size() > 3) continue;
    Input f;
    if (narrow(c, d, how, &f, false, false, std::max(-80, std::min(80, (int)held.x)))) { p.p[k] = f; return true; }
    // An angle (air dodge, a special's flight).
    if (i > 0 && g.clue(i, k).action != g.clue(i - 1, k).action && narrow(c, d, how, &f, false, true)) { p.p[k] = f; return true; }
  }
  return false;
}

// Frames s to t - 1 again with in[] changed by `change` (from s on), then frame t: how far player k is there; 5e6 and more
// when a frame before t no longer fits.
static double again(int s, int t, const std::vector<Pair>& w, int k) {
  go_to(state(s));
  for (int j = s; j < t; ++j) {
    ++g_tries;
    const Result r = step(w[j - s]);
    if (far(r, j, 0) != 0 || far(r, j, 1) != 0) return 5e6 + (t - j);
  }
  ++g_tries;
  return far(step(w[t - s]), t, k);
}

// Puts w in place of the inputs from s on, and keeps the states along the way.
static void settle(int s, const std::vector<Pair>& w) {
  while (first_state + (int)states.size() > s + 1) states.pop_back();
  go_to(state(s));
  in.resize(s);
  for (size_t j = 0; j < w.size(); ++j) {
    in.push_back(w[j]);
    step(w[j]);
    states.push_back(keep());
  }
  while ((int)states.size() > kKeep) { states.pop_front(); ++first_state; }
}


static int g_back_most = 0;
static std::map<int, int> g_backs;

static bool frozen(int i, int k) { const Clue &a = g.clue(i - 1, k), &b = g.clue(i, k); return a.x == b.x && a.y == b.y; }

// Leaving a hit's freeze, or a throw: the stick of the frame before steers the flight and shifts the start. It must not
// have got there by a flick, or it would have moved the fighter during the freeze: it leaned that way for some frames.
static bool launched(int t, int k, Pair& p, int skip, bool shield) {
  // Held since the hit itself (what most players do), with nothing pressed, or as it was.
  int hit = t - 1;
  while (hit > 1 && have(hit - 1) && frozen(hit, k) && g.clue(hit - 1, k).action == g.clue(hit, k).action) --hit;
  // (On the hit's own frame something can have been pressed too: a jump that the hit cut short still turned them.)
  // (0x10000: as it was; 0x20000: the hit's own frame as it was, an air dodge that the hit cut short, and the rest without anything.)
  if (hit < t - 1) for (int first : {0, 0x10000, 0x20000, 0x400, 0x100, 0x200, 0x40, 0x10}) {
    const bool free = first != 0x10000;
    const int own = first == 0x20000;
    if (shield && free) continue;
    std::vector<Pair> w(in.begin() + hit, in.begin() + t);
    w.push_back(p);
    if (free) for (size_t j = own; j < w.size(); ++j) { Input& q = w[j].p[k]; q.buttons = 0; q.trigger = 0; q.cx = q.cy = 0; }
    if (free && !own) w[0].p[k].buttons = (uint16_t)first;
    const auto how = [&](const Input& c) { for (size_t j = own; j < w.size(); ++j) { w[j].p[k].x = c.x; w[j].p[k].y = c.y; } return again(hit, t, w, k); };
    double nearest = 1e5; Input near;
    for (const auto& v : kSticks) { const Input c = stick(w[own].p[k], v[0], v[1]); const double d = how(c); if (d < nearest) { nearest = d; near = c; } }
    Input f = near;
    if (g_talk) std::printf("  held since %d, first %x: nearest %.6f with %d,%d\n", hit - 123, first, nearest, near.x, near.y);
    if (nearest < 1e5 && (nearest == 0 || narrow(near, nearest, how, &f, false, !shield)) && skip-- <= 0) {
      how(f); p = w.back(); w.pop_back();
      settle(hit, w); g_backs[t - hit]++; g_back_most = std::max(g_back_most, t - hit);
      return true;
    }
  }
  // A shield held lightly is pushed further: how hard tells from the frame after (as below), then the stick's own shift.
  if (shield && t + 1 < g.frames() && hit > 1 && have(hit - 1)) {
    const Clue &c0 = g.clue(t, k), &c1 = g.clue(t + 1, k);
    int down = hit;   // when the shield went up
    while (down > 1 && have(down - 1) && g.clue(down - 1, k).action >= 178 && g.clue(down - 1, k).action <= 182) --down;
    struct Way { double e; int s, v, x, y; };
    std::vector<Way> ways; bool exact = false;
    std::vector<Pair> w;
    const auto hold = [&](const Way& a) {
      w.assign(in.begin() + a.s, in.begin() + t); w.push_back(p);
      for (Pair& q : w) {
        // Leaning since before the shield went up (or it would roll): there only the stick.
        if (a.s < down - 1 && &q - w.data() < down - a.s) { q.p[k].cx = q.p[k].cy = 0; q.p[k] = stick(q.p[k], a.x, a.y); continue; }
        q.p[k].trigger = a.v > 140 ? 0 : (uint8_t)a.v; q.p[k].buttons = (uint16_t)((q.p[k].buttons & ~0x60) | (a.v > 140 ? 0x40 : 0));
        if (a.x < 900) { q.p[k].buttons &= 0x60; q.p[k].cx = q.p[k].cy = 0; q.p[k] = stick(q.p[k], a.x, a.y); }
      }
    };
    const auto look = [&](Way a) {
      hold(a);
      go_to(state(a.s));
      Result r;
      for (int j = a.s; j <= t; ++j) { ++g_tries; r = step(w[j - a.s]); if (j < t && (far(r, j, 0) != 0 || far(r, j, 1) != 0)) return; }
      ++g_tries;
      const Result r1 = step(w.back());
      a.e = std::fabs((r1.p[k].x - r.p[k].x) - (c1.x - c0.x));
      if (g_talk && a.x < 900 && a.e < 1) std::printf("  from %d lean %d,%d held %d: %.6f off\n", a.s - 123, a.x, a.y, a.v, a.e);
      if (a.e < (a.x < 900 && !exact ? 0.5 : 0.003)) ways.push_back(a);
    };
    for (const int s : {hit, hit - 1}) if (ways.empty()) for (int v = 141; v > 42; --v) look({0, s, v, 999, 0});
    // Or it was held harder and leaned over all along, and so met the hit when it did.
    if (ways.empty()) for (const int s : {down, down - 1, down - 2, down - 3, down - 5, down - 8}) if (s > 0 && have(s)) for (const int v : {141, 140, 90, 60}) for (const auto& q : kSticks) look({0, s, v, q[0], q[1]});
    // Leaning fits: then how hard exactly.
    if (!ways.empty() && ways[0].x < 900) { std::stable_sort(ways.begin(), ways.end(), [](auto& a, auto& b) { return a.e < b.e; }); const std::vector<Way> some = ways; exact = true; std::set<std::tuple<int, int, int>> had; for (const Way& a : some) if (had.size() < 6 && had.insert({a.s, a.x, a.y}).second) for (int v = 139; v > 42; --v) look({0, a.s, v, a.x, a.y}); }
    std::stable_sort(ways.begin(), ways.end(), [](auto& a, auto& b) { return a.e < b.e; });
    if (g_talk) std::printf("  the shield: %zu ways to hold it fit\n", ways.size());
    if (ways.size() > 8) ways.resize(8);
    for (int lean : {-1, 0, 24, -24}) for (const Way& a : ways) {   // -1: the stick before as it was
      hold(a);
      if (lean != -1) for (int j = hit; j < t - 1; ++j) { w[j - a.s].p[k].x = (int8_t)lean; w[j - a.s].p[k].y = 0; }
      const auto how = [&](const Input& c) { for (int j = t - 1; j <= t; ++j) w[j - a.s].p[k] = stick(w[j - a.s].p[k], c.x, c.y); return again(a.s, t, w, k); };
      double nearest = 1e5; Input near;
      for (const auto& q : kSticks) { const Input c = stick(w.back().p[k], q[0], q[1]); const double d = how(c); if (d < nearest) { nearest = d; near = c; } if (d == 0) break; }
      Input f = near;
      if (nearest >= 1e5 || (nearest != 0 && !narrow(near, nearest, how, &f)) || skip-- > 0) continue;
      how(f); p = w.back(); w.pop_back();
      settle(a.s, w); g_backs[t - a.s]++;
      return true;
    }
  }
  // Both sticks: the C-stick shifts the start, the stick steers. The frame after tells the two apart: from t to t + 1 the
  // fighter goes by the steered speed alone.
  if (!shield && t + 1 < g.frames()) {
    const int s = hit < t - 1 && !frozen(t - 1, k) ? t - 1 : hit;   // (moved during the freeze: only its last frame is free)
    const Clue &c0 = g.clue(t, k), &c1 = g.clue(t + 1, k);
    if (have(s)) for (int from : {s, t - 1}) {
      std::vector<Pair> w(in.begin() + s, in.begin() + t);
      w.push_back(p);
      const auto set = [&](const Input& c) { for (int j = from; j <= t; ++j) w[j - s].p[k] = c; };
      std::vector<std::pair<double, Input>> sticks;
      Input base; base.cx = 57; base.cy = 57;   // (so that the stick itself doesn't shift the start)
      const auto speed = [&](const Input& c) {
        set(c);
        go_to(state(s));
        Result r;
        for (int j = s; j <= t; ++j) { ++g_tries; r = step(w[j - s]); if (j < t && (far(r, j, 0) != 0 || far(r, j, 1) != 0)) return 5e6; }
        ++g_tries;
        const Result r1 = step(w.back());
        if (r.p[k].action != c0.action || r1.p[k].action != c1.action) return 2e6;
        const double e = std::hypot((r1.p[k].x - r.p[k].x) - (c1.x - c0.x), (r1.p[k].y - r.p[k].y) - (c1.y - c0.y));
        if (e < 0.004) sticks.push_back({e, c});
        return e + 1e-7;
      };
      speed(stick(base, in[t - 1].p[k].x, in[t - 1].p[k].y));   // (a nudge on that very frame has already told the stick)
      for (int way = 0; way < 4 && sticks.empty(); ++way) {
        base.cx = way & 1 ? -57 : 57; base.cy = way & 2 ? -57 : 57;
        double nearest = 1e5; Input near;
        for (const auto& v : kSticks) { const Input c = stick(base, v[0], v[1]); const double d = speed(c); if (d < nearest) { nearest = d; near = c; } }
        if (g_talk) std::printf("    speeds: nearest %.6f with %d,%d\n", nearest, near.x, near.y);
        if (nearest >= 1e5) continue;
        for (int size = 16; size; size /= 2) for (bool better = true; better;) {
          better = false; const Input o = near;
          for (int dx = -1; dx <= 1; ++dx) for (int dy = -1; dy <= 1; ++dy) {
            int x = o.x + dx * size, y = o.y + dy * size; pull(x, y);
            const double d = speed(stick(base, x, y));
            if (d < nearest - 1e-9) { nearest = d; near = stick(base, x, y); better = true; }
          }
        }
      }
      if (g_talk) { std::printf("  both sticks: hit %d s %d from %d: %zu speeds fit\n", hit - 123, s - 123, from - 123, sticks.size()); }
      std::stable_sort(sticks.begin(), sticks.end(), [](auto& a, auto& b) { return a.first < b.first; });
      std::set<Input, Less> once; int n = 0;
      for (const auto& e : sticks) {
        if (!once.insert(e.second).second || ++n > 12) continue;
        const auto how = [&](const Input& c) { set(c); return again(s, t, w, k); };
        double nearest = 1e5; Input near;
        for (const auto& v : kSticks) { Input c = e.second; c.cx = (int8_t)v[0]; c.cy = (int8_t)v[1]; const double d = how(c); if (d < nearest) { nearest = d; near = c; } }
        Input f = near;
        if (g_talk) std::printf("    stick %d,%d off %.6f: nearest %.6f with C %d,%d\n", e.second.x, e.second.y, e.first, nearest, near.cx, near.cy);
        if (nearest >= 1e5 || (nearest != 0 && !narrow(near, nearest, how, &f, true, true)) || skip-- > 0) continue;
        how(f); p = w.back(); w.pop_back();
        settle(s, w); g_backs[t - s]++;
        return true;
      }
    }
  }
  for (int lean : {0, 1, 5, 9, 16}) for (int sx : {0, -1, 1}) for (int sy : {0, -1, 1}) {
    if (lean == 0 && (sx || sy)) continue;
    const int s = t - 1 - lean;
    if (s < 1 || !have(s)) return false;
    std::vector<Pair> w(in.begin() + s, in.begin() + t);
    for (int j = 0; j < lean; ++j) { w[j].p[k].x = (int8_t)(24 * sx); w[j].p[k].y = (int8_t)(24 * sy); }
    go_to(state(s));
    bool fits = true;
    for (int j = 0; j < lean && fits; ++j) { ++g_tries; const Result r = step(w[j]); fits = far(r, s + j, 0) == 0 && far(r, s + j, 1) == 0; }
    if (!fits) continue;
    const StateP there = keep();
    const auto how = [&](const Input& c) {
      go_to(there); Pair q = w.back(); q.p[k] = c; ++g_tries;
      const Result r = step(q);
      if (far(r, t - 1, 0) != 0 || far(r, t - 1, 1) != 0) return 5e6;
      q = p; q.p[k] = c; ++g_tries;
      return far(step(q), t, k);
    };
    double nearest = 1e5; Input near;
    for (const auto& v : kSticks) {
      if (lean && ((v[0] > 0) - (v[0] < 0) != sx || (v[1] > 0) - (v[1] < 0) != sy)) continue;
      const Input c = stick(w.back().p[k], v[0], v[1]);
      const double d = how(c);
      if (d < nearest) { nearest = d; near = c; }
    }
    if (nearest >= 1e5) continue;
    Input f = near;
    if (nearest != 0 && !narrow(near, nearest, how, &f, false, !shield)) continue;
    if (skip-- > 0) continue;
    w.back().p[k] = f; p.p[k] = f;
    settle(s, w); g_backs[t - s]++; g_back_most = std::max(g_back_most, t - s);
    return true;
  }
  return false;
}

// A V-cancel: L clicked as a hit lands on a fighter in the air makes it send them 5% less far, unless a shoulder was pressed in
// the 40 frames before. So those presses are Z where that does the same (an L-cancel).
static bool braced(int t, int k, Pair& p, int skip) {
  int hit = t - 1;
  while (hit > 1 && have(hit - 1) && frozen(hit, k) && g.clue(hit - 1, k).action == g.clue(hit, k).action) --hit;
  const int s = std::max({1, first_state, hit - 42});
  if (hit >= t - 1 || hit <= s) return false;
  for (int click = hit; click > hit - 3; --click) for (int other : {0x10, 0}) {
    std::vector<Pair> w(in.begin() + s, in.begin() + t);
    w.push_back(p);
    for (int j = s; j < click; ++j) { Input& q = w[j - s].p[k]; if (q.trigger || q.buttons & 0x60) q.buttons = (uint16_t)((q.buttons & ~0x60) | other); q.trigger = 0; }
    for (int j = click; j <= t; ++j) { Input& q = w[j - s].p[k]; if (j > hit) q = Input(); q.buttons = (uint16_t)((q.buttons & ~0x60) | 0x40); q.trigger = 0; }
    go_to(state(s));
    bool fits = true; Result r;
    for (int j = s; j <= hit && fits; ++j) { ++g_tries; r = step(w[j - s]); fits = far(r, j, 0) == 0 && far(r, j, 1) == 0; }
    if (!fits) continue;
    const StateP there = keep();
    const auto how = [&](const Input& c) {
      go_to(there);
      for (int j = hit + 1; j <= t; ++j) { w[j - s].p[k].x = c.x; w[j - s].p[k].y = c.y; ++g_tries; r = step(w[j - s]); if (j < t && (far(r, j, 0) != 0 || far(r, j, 1) != 0)) return 5e6; }
      return far(r, t, k);
    };
    double nearest = 1e5; Input near;
    for (const auto& q : kSticks) { const Input c = stick(w.back().p[k], q[0], q[1]); const double d = how(c); if (d < nearest) { nearest = d; near = c; } if (d == 0) break; }
    Input f = near;
    if (g_talk) std::printf("  a V-cancel at %d: nearest %.6f\n", click - 123, nearest);
    if (nearest >= 1e5 || (nearest != 0 && !narrow(near, nearest, how, &f, false, true)) || skip-- > 0) continue;
    how(f); p = w.back(); w.pop_back(); settle(s, w); g_backs[t - s]++; g_back_most = std::max(g_back_most, t - s);
    return true;
  }
  return false;
}

// Every place a stick pushed all the way can give: the pad's own numbers, cut down to 80 with the fractions dropped.
static const std::vector<Input>& rim() {
  static std::vector<Input> v;
  if (v.empty()) {
    std::set<std::pair<int, int>> had;
    for (int x = -110; x <= 110; ++x) for (int y = -110; y <= 110; ++y) {
      const double m = std::hypot(x, y);
      if (m < 80 || m > 112) continue;
      int a = x, b = y; pull(a, b);
      if (had.insert({a, b}).second) v.push_back(stick(Input(), a, b));
    }
  }
  return v;
}

// A hit's last frame steers the flight: every such place there, with the C-stick as it was, let go of and each way.
// (Or some frames ago: two of them can be alike at first, and part further on.)
static bool turned(int t, int k, Pair& p, int skip) {
  std::vector<int> from = {t - 1};
  for (int u = t - 2; u > t - 14 && u > 1 && have(u); --u) if (frozen(u, k) && !frozen(u + 1, k)) { from.push_back(u); break; }
  for (const int last : from) for (const bool all : {false, true}) {
    // There only, or held all through the hit (going there at its last frame would be a flick, which moves the fighter).
    int u = last;
    if (all) while (u > 1 && have(u - 1) && frozen(u, k) && g.clue(u - 1, k).action == g.clue(u, k).action) --u;
    if (!have(u) || (all && u == last)) continue;
    const Input was = in[u].p[k];
    std::vector<std::pair<int, int>> cs = {{was.cx, was.cy}};
    if (!all && (!g_near || u == t - 1)) for (const auto& c : {std::pair<int, int>{0, 0}, {0, -80}, {0, 80}, {80, 0}, {-80, 0}, {57, 56}, {-57, 56}, {57, -56}, {-57, -56}}) if (c != cs[0]) cs.push_back(c);
    for (const auto& c : cs) for (const Input& at : rim()) {
      std::vector<Pair> w(in.begin() + u, in.begin() + t);
      w.push_back(p);
      for (int j = u; j <= last; ++j) { Input& i = w[j - u].p[k]; i.x = at.x; i.y = at.y; i.cx = (int8_t)c.first; i.cy = (int8_t)c.second; }
      if (last == t - 1) w[t - u].p[k] = w[last - u].p[k];
      if (again(u, t, w, k) != 0 || skip-- > 0) continue;
      p = w.back(); w.pop_back(); settle(u, w); g_backs[t - u]++; g_back_most = std::max(g_back_most, t - u);
      return true;
    }
  }
  return false;
}

// The same with the C-stick anywhere: it moves the fighter by its place times 3 / 80 as the hit lets go, on top of the flight the
// stick gives. So for each stick, the C-stick is what is missing; it counts when that is a place the pad has.
static bool shifted(int t, int k, Pair& p, int skip) {
  if (!frozen(t - 1, k) || frozen(t, k)) return false;
  int hit = t - 1;
  while (hit > 1 && have(hit - 1) && frozen(hit, k) && g.clue(hit - 1, k).action == g.clue(hit, k).action) --hit;
  const Clue& c = g.clue(t, k);
  for (const int u : {t - 1, std::min(hit + 1, t - 1), hit}) for (const Input& at : rim()) {
    if (!have(u)) continue;
    std::vector<Pair> w(in.begin() + u, in.begin() + t);
    w.push_back(p);
    const auto with = [&](int cx, int cy) { for (Pair& q : w) { Input& i = q.p[k]; i.x = at.x; i.y = at.y; i.cx = (int8_t)cx; i.cy = (int8_t)cy; } };
    for (const int cy : {80, -80}) {
      with(0, cy);
      go_to(state(u));
      bool fits = true; Result r;
      for (int j = u; j <= t && fits; ++j) { ++g_tries; r = step(w[j - u]); fits = j == t || (far(r, j, 0) == 0 && far(r, j, 1) == 0); }
      if (!fits) break;
      const double x = (c.x - r.p[k].x) * 80 / 3, y = cy + (c.y - r.p[k].y) * 80 / 3;
      const int ix = (int)std::lround(x), iy = (int)std::lround(y);
      if (std::fabs(x - ix) > 0.05 || std::fabs(y - iy) > 0.05 || std::hypot(ix, iy) > 81) continue;
      with(ix, iy);
      if (again(u, t, w, k) != 0 || skip-- > 0) continue;
      p = w.back(); w.pop_back(); settle(u, w); g_backs[t - u]++; g_back_most = std::max(g_back_most, t - u);
      return true;
    }
  }
  return false;
}

// Teching a hit on the ground: L pressed once beforehand, the C-stick down so that the fighter stays there, the stick to roll.
static bool teched(int t, int k, Pair& p, int skip) {
  for (int cy : {-80, 0}) for (int s = t - 1; s > t - 20 && have(s) && s > 0; --s) {
    std::vector<Pair> w(in.begin() + s, in.begin() + t);
    w.push_back(p);
    for (Pair& q : w) { Input& i = q.p[k]; i.buttons = 0; i.trigger = 0; i.cx = i.cy = 0; }
    w[0].p[k].buttons = 0x40;
    for (int from : {t - 1, t}) {
      if (from < s) continue;
      const std::vector<Pair> kept = w;
      w[t - 1 - s].p[k].cy = w[t - s].p[k].cy = (int8_t)cy;
      const auto how = [&](const Input& c) { for (int j = from; j <= t; ++j) w[j - s].p[k] = stick(w[j - s].p[k], c.x, c.y); return again(s, t, w, k); };
      double nearest = 1e5; Input near;
      for (const auto& q : kSticks) { const Input c = stick(w.back().p[k], q[0], q[1]); const double d = how(c); if (d < nearest) { nearest = d; near = c; } if (d == 0) break; }
      Input f = near;
      if (nearest < 1e5 && (nearest == 0 || narrow(near, nearest, how, &f) || narrow(near, nearest, how, &f, false, true)) && skip-- <= 0) {
        how(f); p = w.back(); w.pop_back(); settle(s, w); g_backs[t - s]++; return true;
      }
      w = kept;
    }
  }
  return false;
}

// Getting out of a grab: each new press takes time off it. As many presses as make it end at t, spread over the hold.
static bool mashed(int t, int k, Pair& p, int skip) {
  const auto held = [](int x) { return x >= 223 && x <= 232 && x != 229; };
  int began = t;
  while (began > 1 && have(began - 1) && held(g.clue(began - 1, k).action)) --began;
  if (t - began < 3) return false;
  const int span = t - began;
  static const int turn[4][2] = {{80, 0}, {0, 80}, {-80, 0}, {0, -80}};
  for (int how = 0; how < 3; ++how) for (int m = 0; m <= span; ++m) {   // the stick turned; a button; both at once
    std::vector<Pair> w(in.begin() + began, in.begin() + t);
    w.push_back(p);
    int n = 0;
    for (int j = 0; j <= span; ++j) {
      Input& q = w[j].p[k]; q = Input();
      const int c = (int)((long long)(j + 1) * m / span);   // presses so far
      const bool now_one = c != n; n = c;
      if (how != 1 && c) { q.x = (int8_t)turn[c & 3][0]; q.y = (int8_t)turn[c & 3][1]; }
      if (how != 0 && now_one) q.buttons = c & 1 ? 0x100 : 0x200;
    }
    if (again(began, t, w, k) != 0 || skip-- > 0) continue;
    p = w.back(); w.pop_back();
    settle(began, w); g_backs[t - began]++; g_back_most = std::max(g_back_most, t - began);
    return true;
  }
  return false;
}

// Something before frame t was wrong for player k. p: the inputs of frame t as far as known.
// On success p has frame t's input too. `skip`: how many answers to pass over (those already tried and found wanting).
// Drifting: the stick a frame or two before sets the speed that the frame at t starts from, though the place before t is the
// same with many of them; and a stick that already pointed down can't start a fast fall. So the stick before (upright, or as
// it was), then every x at t, level or against the gate, for each speed that comes of it.
// Off the ground with an attack at once: the stick before gives the jump its speed, the one at t the attack and the drift.
static bool hopped(int t, int k, Pair& p, int skip) {
  const Pair before = p;
  {   // the attack: the C-stick its way, or A
    const int b = g.clue(t, k).action, f = g.clue(t, k).facing < 0 ? -1 : 1;
    Input& i = p.p[k];
    i = Input(); i.buttons = (uint16_t)(in[t - 1].p[k].buttons & 0xC00);
    if (b == 65) i.buttons |= 0x100; else if (b == 66) i.cx = (int8_t)(80 * f); else if (b == 67) i.cx = (int8_t)(-80 * f); else i.cy = b == 68 ? 80 : -80;
  }
  for (const bool low : {false, true}) {   // the jump held on to or let go of: a full or a short hop
  std::vector<std::tuple<double, int, int>> nears;
  Input was = in[t - 1].p[k];
  if (low) { was.buttons = 0; was.y = 0; }
  const auto look = [&](int x1, int y1, int x2) {
    Pair a = in[t - 1], b = p;
    if (low) { b.p[k].buttons &= 0x300; b.p[k].y = 0; }
    a.p[k] = stick(was, x1, y1); b.p[k] = stick(p.p[k], x2, b.p[k].y); { int x = x2, y = b.p[k].y; pull(x, y); b.p[k] = stick(b.p[k], x, y); }
    go_to(state(t - 1)); ++g_tries;
    const Result r = step(a);
    if (far(r, t - 1, 0) != 0 || far(r, t - 1, 1) != 0) return false;
    ++g_tries;
    const double d = far(step(b), t, k);
    if (d == 0 && skip-- <= 0) { p = b; settle(t - 1, {a}); g_backs[1]++; return true; }
    if (d < 3) nears.push_back({d, x1, x2});
    return false;
  };
  for (int x1 = -80; x1 <= 80; ++x1) for (int x2 : {(int)p.p[k].x, x1, 0, 80, -80}) if (look(x1, 0, x2)) return true;
  std::stable_sort(nears.begin(), nears.end());
  std::set<int> had;
  const auto some = nears;
  for (const auto& [d, x1, x2] : some) { if (!had.insert(x1).second) continue; if (had.size() > 24) break; for (int x = -80; x <= 80; ++x) if (look(x1, 0, x)) return true; }
  }
  p = before;
  return false;
}

// A speed built up while a wall held the fighter, so that nothing showed: one stick over the last few frames, then one at t.
static bool drifted(int t, int k, Pair& p, int skip) {
  struct Near { double d; int s, x; StateP there; };
  std::vector<Near> nears;
  const auto end = [&](const StateP& there, int x) { Pair q = p; q.p[k].x = (int8_t)x; q.p[k].y = 0; go_to(there); ++g_tries; return far(step(q), t, k); };
  const auto held = [&](int s, int x) { std::vector<Pair> w(in.begin() + s, in.begin() + t); for (Pair& q : w) { q.p[k].x = (int8_t)x; q.p[k].y = 0; } return w; };
  for (int s = t - 1; s > t - 12 && s > 0 && have(s); --s) for (int x = -80; x <= 80; x += 2) {
    const std::vector<Pair> w = held(s, x);
    go_to(state(s));
    bool fits = true;
    for (int j = s; j < t && fits; ++j) { ++g_tries; const Result r = step(w[j - s]); fits = far(r, j, 0) == 0 && far(r, j, 1) == 0; }
    if (!fits) continue;
    const StateP there = keep();
    nears.push_back({end(there, x), s, x, there});
  }
  std::stable_sort(nears.begin(), nears.end(), [](auto& a, auto& b) { return a.d < b.d; });
  if (g_talk) std::printf("  drifted: %zu ways, nearest %.6f\n", nears.size(), nears.empty() ? -1.0 : nears[0].d);
  for (size_t n = 0; n < nears.size() && n < 100; ++n) for (int x = -80; x <= 80; ++x) {
    if (end(nears[n].there, x) != 0 || skip-- > 0) continue;
    p.p[k].x = (int8_t)x; p.p[k].y = 0; settle(nears[n].s, held(nears[n].s, nears[n].x)); g_backs[t - nears[n].s]++; g_back_most = std::max(g_back_most, t - nears[n].s);
    return true;
  }
  return false;
}

static bool steered(int t, int k, Pair& p, int skip) {
  const auto gate = [](int x) { return (int)std::sqrt(6400.0 - x * x); };
  for (int s = t - 1; s >= t - 4 && s > 0 && have(s); --s) for (int upright : {1, 0}) {
    std::vector<Pair> w(in.begin() + s, in.begin() + t);
    w.push_back(p);
    const Input was = in[t - 1].p[k];
    if (upright) for (int j = s; j < t; ++j) { Input& i = w[j - s].p[k]; i.y = 0; if (in[j].p[k].cy) i.cy = 0; }
    std::set<std::pair<float, float>> seen;
    for (int n = 0; n <= 321; ++n) {
      const int x1 = n ? (n & 1 ? 1 : -1) * (n / 2) : was.x;   // the stick as it was, then from the middle out
      if (x1 > 80 || x1 < -80) continue;
      for (int j = std::max(s, t - 2); j < t; ++j) w[j - s].p[k].x = (int8_t)x1;
      if (s == t - 1 && !upright) w[0].p[k].y = (int8_t)std::max(-gate(x1), std::min(gate(x1), (int)was.y));
      go_to(state(s));
      bool fits = true;
      for (int j = s; j < t && fits; ++j) { ++g_tries; const Result r = step(w[j - s]); fits = far(r, j, 0) == 0 && far(r, j, 1) == 0; }
      if (!fits) continue;
      const StateP there = keep();
      const auto at = [&](int x, int y) { Pair q = p; q.p[k] = stick(q.p[k], x, y); go_to(there); ++g_tries; return step(q); };
      if (!seen.insert({at(0, 0).p[k].x, at(x1 < 0 ? -80 : 80, 0).p[k].x}).second) continue;
      for (int x = -80; x <= 80; ++x) for (int y : {0, -gate(x), gate(x)}) {
        if (far(at(x, y), t, k) != 0 || skip-- > 0) continue;
        p.p[k] = stick(p.p[k], x, y); w.pop_back(); settle(s, w); g_backs[t - s]++; g_back_most = std::max(g_back_most, t - s);
        return true;
      }
      if (seen.size() > 24) break;
    }
  }
  // Both sticks before, each its own: a speed for each first one, every second one, and the end let go, held or as it was.
  if (t < 3 || !have(t - 2)) return false;
  const double until = now() + 12;
  std::set<std::pair<float, float>> speeds;
  struct Near { double d; int x1, x2; };
  std::vector<Near> nears;
  std::vector<std::pair<int, StateP>> firsts;
  const auto put = [&](int i, int x) { Pair q = in[i]; q.p[k].x = (int8_t)x; q.p[k].y = 0; ++g_tries; return step(q); };
  const auto fit = [&](const Result& r, int i) { return far(r, i, 0) == 0 && far(r, i, 1) == 0; };
  const auto end = [&](int x) { Pair q = p; q.p[k] = stick(q.p[k], x, 0); ++g_tries; return step(q); };
  const auto done = [&](int x1, int x2, int x) {
    std::vector<Pair> w = {in[t - 2], in[t - 1]};
    w[0].p[k] = stick(w[0].p[k], x1, 0); w[1].p[k] = stick(w[1].p[k], x2, 0);
    p.p[k] = stick(p.p[k], x, 0); settle(t - 2, w); g_backs[2]++; g_back_most = std::max(g_back_most, 2);
    return true;
  };
  for (int x1 = -80; x1 <= 80; ++x1) {
    go_to(state(t - 2));
    if (!fit(put(t - 2, x1), t - 2)) continue;
    const StateP a = keep();
    const float low = put(t - 1, -80).p[k].x, l2 = end(0).p[k].x;
    go_to(a); put(t - 1, 80);
    if (speeds.insert({low + l2, end(0).p[k].x}).second) firsts.push_back({x1, a});
  }
  for (int e : {0, 1}) for (const auto& [x1, a] : firsts) for (int x2 = -80; x2 <= 80; ++x2) {
    if (now() > until) break;
    go_to(a);
    if (!fit(put(t - 1, x2), t - 1)) continue;
    const int x = e ? (x2 < 0 ? -80 : 80) : 0;
    const double d = far(end(x), t, k);
    if (d == 0 && skip-- <= 0) return done(x1, x2, x);
    nears.push_back({d, x1, x2});
  }
  if (g_talk) std::printf("  steered: %zu first sticks, %zu pairs, %.1f s over\n", firsts.size(), nears.size(), now() - until);
  std::stable_sort(nears.begin(), nears.end(), [](auto& a, auto& b) { return a.d < b.d; });
  for (size_t n = 0; n < nears.size() && n < 60 && now() < until + 4; ++n) {
    go_to(state(t - 2)); put(t - 2, nears[n].x1); put(t - 1, nears[n].x2);
    const StateP b = keep();
    for (int x = -80; x <= 80; ++x) { go_to(b); if (far(end(x), t, k) == 0 && skip-- <= 0) return done(nears[n].x1, nears[n].x2, x); }
  }
  return false;
}

// A walk or a dash straight out of an aerial's landing: the L-cancel decides when, the stick already held over or not decides
// which, and how far over how fast.
static bool landed(int t, int k, Pair& p, int began, int skip) {
  const int way = g.clue(t, k).x < g.clue(t - 1, k).x ? -1 : 1;
  for (int s = began; s > began - 9; --s) for (int press : {1, 0}) for (int over : {4, 0}) {
    if (s < 1 || !have(s) || s >= t - over) continue;
    std::vector<Pair> w(in.begin() + s, in.begin() + t);
    w.push_back(p); w.back().p[k] = Input();
    if (press) w[0].p[k].buttons |= 0x40;
    else if (s != began) continue;
    for (int j = t - over; j < t; ++j) w[j - s].p[k] = stick(Input(), 80 * way, 0);
    go_to(state(s));
    bool fits = true;
    for (int j = s; j < t && fits; ++j) { ++g_tries; const Result r = step(w[j - s]); fits = far(r, j, 0) == 0 && far(r, j, 1) == 0; }
    if (!fits) continue;
    const StateP there = keep();
    for (int x = 80; x > 21; --x) {
      Pair q = w.back(); q.p[k].x = (int8_t)(x * way);
      go_to(there); ++g_tries;
      if (far(step(q), t, k) != 0 || skip-- > 0) continue;
      p = q; w.pop_back(); settle(s, w); g_backs[t - s]++; g_back_most = std::max(g_back_most, t - s);
      return true;
    }
  }
  return false;
}

static bool earlier(int t, int k, Pair& p, int deepest, double limit, int skip) {
  const double until = now() + limit;
  const int a0 = g.clue(t - 1, k).action, b = g.clue(t, k).action;
  const auto hurt = [](int x) { return (x >= 75 && x <= 91) || x == 38; };
  if ((hurt(b) || (hurt(a0) && frozen(t - 1, k))) && launched(t, k, p, skip, false)) return true;
  if ((hurt(a0) || (a0 >= 341 && a0 == b)) && turned(t, k, p, skip)) return true;
  if (hurt(b) && shifted(t, k, p, skip)) return true;
  if (hurt(b) && frozen(t - 1, k) && !frozen(t, k) && braced(t, k, p, skip)) return true;
  if (a0 == 181 && frozen(t - 1, k) && !frozen(t, k) && launched(t, k, p, skip, true)) return true;
  for (int who : {k, 1 - k}) if (g.clue(t - 1, who).action >= 223 && g.clue(t - 1, who).action <= 232 && g.clue(t, who).action == 229 && mashed(t, who, p, skip)) return true;
  if (hurt(a0) && b >= 199 && b <= 204 && teched(t, k, p, skip)) return true;
  if (!hurt(b) && far(play(t, p), t, k) < 20 && !frozen(t, k) && g.clue(t - 1, k).action == b && (steered(t, k, p, skip) || drifted(t, k, p, skip))) return true;
  if (a0 == 24 && b >= 65 && b <= 69 && hopped(t, k, p, skip)) return true;
  List here;   // what to press at t itself
  Input held = in[t - 1].p[k], free = held; free.buttons = 0; free.trigger = 0; free.cx = free.cy = 0;
  here.add(p.p[k]);
  usual(here, t, k, 10);
  here.add(held); here.add(free); here.add(Input());
  if (b >= 15 && b <= 17) for (int x : {30, -30, 40, -40, 53, -53, 64, -64}) here.add(stick(Input(), x, 0));   // a walk's speed is the stick
  const int a = g.clue(t - 1, k).action;
  int began = t - 1;   // when the action before began
  while (began > 1 && have(began - 1) && g.clue(began - 1, k).action == a) --began;
  if (a >= 70 && a <= 74 && (b == 15 || b == 16 || b == 17 || b == 20) && landed(t, k, p, began, skip)) return true;
  // A shield that stays up after a hit was held all along: letting go of it for a frame is remembered.
  if (a >= 178 && a <= 182) {
    int up = t - 1;
    while (up > 1 && have(up - 1) && g.clue(up - 1, k).action >= 178 && g.clue(up - 1, k).action <= 182) --up;
    for (int from = up; from > up - 3 && from > 0 && have(from); --from) for (int v : {141, 140, 100, 70, 45}) for (bool level : {false, true}) {
      std::vector<Pair> w(in.begin() + from, in.begin() + t);
      w.push_back(p);
      for (Pair& q : w) { Input& i = q.p[k]; i.trigger = v > 140 ? 0 : (uint8_t)v; i.buttons = (uint16_t)((i.buttons & ~0x60) | (v > 140 ? 0x40 : 0)); if (level) { i.x = i.y = 0; } }
      if (again(from, t, w, k) == 0 && skip-- <= 0) { p = w.back(); w.pop_back(); settle(from, w); g_backs[t - from]++; g_back_most = std::max(g_back_most, t - from); return true; }
    }
  }
  // How hard a shield is held changes how far a hit pushes it: the trigger, for as long as it has been down.
  if ((in[t - 1].p[k].trigger || in[t - 1].p[k].buttons & 0x60) && ((a >= 178 && a <= 182) || (g.clue(t, k).action >= 178 && g.clue(t, k).action <= 182))) {
    int down = t - 1;
    while (down > 1 && have(down - 1) && (in[down - 1].p[k].trigger || in[down - 1].p[k].buttons & 0x60)) --down;
    // Leaning a shield moves it, too, so that it meets the hit sooner or later. (-1000: the stick as it was.)
    for (const auto& lean : {std::pair<int, int>{-1000, 0}, {0, 0}, {-80, 0}, {80, 0}, {0, -40}, {0, 40}, {-40, 0}, {40, 0}}) for (int s : {down, down - 1, std::max(down, began - 1)})
      for (int v = 141; v > 42; v -= (s <= down && t - down > 20) || std::abs(lean.first + lean.second) == 40 ? 33 : std::abs(lean.first) == 80 ? 3 : 1) {   // 141: clicked
        if (s < 1 || !have(s)) break;
        std::vector<Pair> w(in.begin() + s, in.begin() + t);
        w.push_back(p);
        for (Pair& q : w) { q.p[k].trigger = v > 140 ? 0 : (uint8_t)v; q.p[k].buttons = (uint16_t)((q.p[k].buttons & ~0x60) | (v > 140 ? 0x40 : 0)); if (lean.first != -1000) { q.p[k].x = (int8_t)lean.first; q.p[k].y = (int8_t)lean.second; } }
        if (again(s, t, w, k) == 0 && skip-- <= 0) { p = w.back(); settle(s, std::vector<Pair>(w.begin(), w.end() - 1)); g_backs[t - s]++; g_back_most = std::max(g_back_most, t - s); return true; }
      }
  }
  std::vector<int> order;
  if (a >= 70 && a <= 74) for (int s = began; s > began - 8; --s) order.push_back(s);   // a landing's length: the L-cancel before it
  for (int s = t - 1; s > t - deepest; --s) order.push_back(s);
  // First without narrowing anything down, which is a hundred times cheaper; then the nearest frames with it.
  struct Close { double d; int s, s0, kind; StateP there; std::vector<Pair> w; };
  std::vector<Close> closest;
  bool s_over = false;   // enough time on plain changes
  {   // the inputs as they are, first, for the narrowing below
    const double d = far(play(t, p), t, k);
    if (d < 20) for (int s = t - 1; s > t - 5 && s > 0 && have(s); --s) { std::vector<Pair> w(in.begin() + s, in.begin() + t); w.push_back(p); closest.push_back({d - 1e-9 * (5 - (t - s)), s, s, 1, state(t), w}); }
  }
  for (int pass = 0; pass < 2; ++pass) {
  if (pass == 1) {
    std::stable_sort(closest.begin(), closest.end(), [](auto& a, auto& b) { return a.d < b.d; });
    std::set<std::pair<int, double>> once;
    for (Close& c : closest) {
      if (now() > until - limit / 3 || once.size() > 40) break;
      if (!once.insert({c.s, c.d}).second) continue;
      Input f;
      const Input near = c.w.back().p[k], first = c.w[c.s - c.s0].p[k];
      const auto done_with = [&] { p = c.w.back(); c.w.pop_back(); settle(c.s0, c.w); g_backs[t - c.s]++; g_back_most = std::max(g_back_most, t - c.s); return true; };
      // The action is right but the place is not: the stick at t, at s, or from s on.
      const auto at_t = [&](const Input& h) { Pair q = c.w.back(); q.p[k] = h; go_to(c.there); ++g_tries; return far(step(q), t, k); };
      if (narrow(near, c.d, at_t, &f) && skip-- <= 0) { c.w.back().p[k] = f; return done_with(); }
      const auto at_s = [&](const Input& h) { Input& q = c.w[c.s - c.s0].p[k]; q.x = h.x; q.y = h.y; return again(c.s0, t, c.w, k); };
      if (narrow(first, c.d, at_s, &f) && skip-- <= 0) { at_s(f); return done_with(); }
      at_s(first);
      if (c.d < 0.02 && c.s < t - 1) {
        // Very near: two frames' sticks add up to it (a speed built up while a wall or a ledge held the fighter).
        const std::vector<Pair> kept = c.w;
        const int a = c.s - c.s0;
        for (int far_off = 0; far_off <= 14; ++far_off) for (int d1 = -far_off; d1 <= far_off; ++d1) for (int d2 = -far_off; d2 <= far_off; ++d2) {
          if (std::max(std::abs(d1), std::abs(d2)) != far_off) continue;
          c.w = kept;
          int x1 = kept[a].p[k].x + d1, y1 = kept[a].p[k].y, x2 = kept[a + 1].p[k].x + d2, y2 = kept[a + 1].p[k].y; pull(x1, y1); pull(x2, y2);
          c.w[a].p[k] = stick(c.w[a].p[k], x1, y1); c.w[a + 1].p[k] = stick(c.w[a + 1].p[k], x2, y2);
          if (again(c.s0, t, c.w, k) == 0 && skip-- <= 0) return done_with();
        }
        c.w = kept;
      }
      if (c.kind == 1) {
        const auto on = [&](const Input& h) { for (int j = c.s; j <= t; ++j) { Input& q = c.w[j - c.s0].p[k]; q.x = h.x; q.y = h.y; } return again(c.s0, t, c.w, k); };
        if (narrow(first, on(first), on, &f) && skip-- <= 0) { on(f); return done_with(); }
      }
    }
  }
  if (pass == 1) for (int len : {6, 12}) for (int sx : {-1, 1, 0}) for (int sy : {0, -1, 1}) {
    // The stick already leaning that way, so that going further is no flick.
    const int s = t - len;
    if ((!sx && !sy) || s < 1 || !have(s)) continue;
    std::vector<Pair> w(in.begin() + s, in.begin() + t);
    for (Pair& q : w) { q.p[k].x = (int8_t)(24 * sx); q.p[k].y = (int8_t)(24 * sy); }
    go_to(state(s));
    bool fits = true;
    for (int j = s; j < t && fits; ++j) { ++g_tries; const Result r = step(w[j - s]); fits = far(r, j, 0) == 0 && far(r, j, 1) == 0; }
    if (!fits) continue;
    const StateP there = keep();
    Pair q = p;
    const auto at_t = [&](const Input& h) { q.p[k] = h; go_to(there); ++g_tries; return far(step(q), t, k); };
    double nearest = 1e5; Input near;
    std::vector<Input> tries = here.v;
    for (const auto& v : kSticks) tries.push_back(stick(w.back().p[k], v[0], v[1]));
    for (const Input& h : tries) { const double d = at_t(h); if (d < nearest) { nearest = d; near = h; } if (d == 0) break; }
    Input f = near;
    if (nearest < 3 && (nearest == 0 || narrow(near, nearest, at_t, &f)) && skip-- <= 0) { p.p[k] = f; settle(s, w); g_backs[len]++; return true; }
  }
  if (pass == 1) break;
  // One part of the controller let go of, from s on: the C-stick, the buttons, both, the stick.
  for (int s = t - 1; s > t - deepest && have(s) && s > 0; --s) for (int part : {1, 2, 3, 4}) {
    const auto clear = [&](Input& q) { if (part & 1) q.cx = q.cy = 0; if (part & 2) { q.buttons = 0; q.trigger = 0; } if (part == 4) q.x = q.y = 0; };
    { Input q = in[s].p[k]; const Input o = q; clear(q); if (q == o) continue; }
    std::vector<Pair> w(in.begin() + s, in.begin() + t);
    for (Pair& q : w) clear(q.p[k]);
    go_to(state(s));
    bool fits = true;
    for (int j = s; j < t && fits; ++j) { ++g_tries; const Result r = step(w[j - s]); fits = far(r, j, 0) == 0 && far(r, j, 1) == 0; }
    if (!fits) continue;
    const StateP there = keep();
    std::vector<Input> tries = here.v;
    { Input q = p.p[k]; clear(q); tries.insert(tries.begin(), q); }
    for (const Input& h : tries) {
      Pair q = p; q.p[k] = h; go_to(there); ++g_tries;
      const double d = far(step(q), t, k);
      if (d == 0 && skip-- <= 0) { p = q; settle(s, w); g_backs[t - s]++; g_back_most = std::max(g_back_most, t - s); return true; }
      if (d < 20 && s >= t - 12) { std::vector<Pair> all = w; all.push_back(q); closest.push_back({d, s, s, 0, there, all}); }
    }
  }
  std::set<int> done;
  for (int s : order) {
    if (s < 1 || !have(s) || !done.insert(s).second) continue;
    const Input was = in[s].p[k];
    List l;
    { Input c = was; c.buttons = 0; c.trigger = 0; c.cx = c.cy = 0; l.add(c); c = was; c.x = c.y = 0; l.add(c); c = was; c.cx = c.cy = 0; l.add(c); l.add(Input()); }
    for (uint16_t b : {0x40, 0x100, 0x200, 0x400, 0x10}) { Input c = was; c.buttons |= b; l.add(c); c = was; c.buttons = (uint16_t)b; l.add(c); }
    for (const auto& q : {std::pair<int, int>{80, 0}, {-80, 0}, {0, 80}, {0, -80}, {57, 56}, {-57, 56}, {57, -56}, {-57, -56}, {40, 0}, {-40, 0}, {0, -40}}) { l.add(stick(was, q.first, q.second)); if (s >= t - 8) l.add(stick(Input(), q.first, q.second)); }
    if (g.clue(s, k).action != g.clue(s - 1, k).action) usual(l, s, k, 24);
    for (const Input& c : l.v) {
      if (c == was) continue;
      for (int kind = 0; kind < 4; ++kind) {   // at s only; from s up to t; a button let go of first, as long as it has been down; at s, then all let go of
        if ((kind & 1) && s == t - 1) continue;
        const uint16_t pressed = (uint16_t)(c.buttons & 0xF70);
        int s0 = s;
        if (kind == 2) {
          if (!pressed || pressed & (pressed - 1)) continue;
          const bool lr = pressed & 0x60;
          const auto down = [&](const Input& q) { return (q.buttons & (lr ? 0x60 : pressed)) || (lr && q.trigger); };
          if (!down(in[s - 1].p[k])) continue;
          while (s0 > 1 && have(s0 - 1) && down(in[s0 - 1].p[k])) --s0;
        }
        std::vector<Pair> w(in.begin() + s0, in.begin() + t);
        w.push_back(p);
        if (kind == 2) for (Pair& q : w) { Input& i = q.p[k]; i.buttons = (uint16_t)(i.buttons & ~(pressed & 0x60 ? 0x60 : pressed)); if (pressed & 0x60) i.trigger = 0; }
        for (int j = s; j < (kind == 1 ? t : s + 1); ++j) w[j - s0].p[k] = c;
        if (kind == 3) for (int j = s + 1; j < t; ++j) w[j - s0].p[k] = Input();
        // Up to t - 1 once, then t with each of its inputs.
        go_to(state(s0));
        bool fits = true;
        for (int j = s0; j < t && fits; ++j) { ++g_tries; const Result r = step(w[j - s0]); fits = far(r, j, 0) == 0 && far(r, j, 1) == 0; }
        if (!fits) continue;
        const StateP there = keep();
        std::vector<Input> tries = here.v;
        if (kind == 2) { Input i = w[(int)w.size() - 2].p[k]; tries.insert(tries.begin(), i); }
        if (kind == 1) tries.push_back(c);
        double nearest = 1e5; Input near;
        for (const Input& h : tries) {
          Pair q = p; q.p[k] = h;
          go_to(there); ++g_tries;
          const double d = far(step(q), t, k);
          if (d == 0 && skip-- <= 0) { p = q; settle(s0, std::vector<Pair>(w.begin(), w.end() - 1)); g_backs[t - s]++; g_back_most = std::max(g_back_most, t - s); return true; }
          if (d < nearest) { nearest = d; near = h; }
        }
        if (nearest < 20 && s >= t - 12) { w.back().p[k] = near; closest.push_back({nearest, s, s0, kind, there, w}); }
        if (now() > until - limit * 2 / 3) { s_over = true; break; }
      }
      if (s_over) break;
    }
    if (s_over) break;
  }
  }
  return false;
}

// Whether the other player is wrong there too.
static bool d_other(int i, const Pair& p, int k) { return far(play(i, p), i, k) != 0; }

static void save() {
  std::vector<Input> v;
  for (const Pair& p : in) { v.push_back(p.p[0]); v.push_back(p.p[1]); }
  write_inputs(g_out.c_str(), v);
  FILE* f = std::fopen((g_out + ".seeds").c_str(), "w");
  for (size_t i = 0; i < in.size(); ++i) if (in[i].seed) std::fprintf(f, "%d %08X\n", (int)i + g.setup.first, in[i].seed);
  std::fclose(f);
}

static void body() {
  in.push_back(Pair());   // frame -123, played before the search has its turn
  first_state = 1; states.push_back(keep());
  const int n = std::min(g.frames(), g_end - g.setup.first + 1);
  g_started_at = now();
  double said = g_started_at;
  int plain = 0, here_n = 0, back_n = 0;
  Pair hint; bool hinted = false; std::map<std::pair<int, int>, int> skips;
  int from = 1;
  if (g_resume) {   // on from an earlier run's inputs, as far as they fit
    const std::vector<Input> v = read_inputs(g_out.c_str());
    const auto seeds = read_seeds(g_out.c_str());
    const int upto = (int)v.size() / 2 - std::atoi(std::getenv("VSLP_RESUME"));   // (that many frames thrown away)
    for (; from < n && from < upto; ++from) {
      Pair p{{v[2 * from], v[2 * from + 1]}};
      if (const auto it = seeds.find(from + g.setup.first); it != seeds.end()) p.seed = it->second;
      const Result r = step(p);
      if (!g_near && std::max(far(r, from, 0), far(r, from, 1)) > 0 && std::max(far(r, from, 0), far(r, from, 1)) < kNear) { g_near = (float)kNear; std::printf("from frame %d on, places are taken as right within %g\n", from + g.setup.first, kNear); }
      if (far(r, from, 0) != 0 || far(r, from, 1) != 0) { go_to(states.back()); break; }
      in.push_back(p); states.push_back(keep());
      if ((int)states.size() > kKeep) { states.pop_front(); ++first_state; }
    }
    std::printf("on from frame %d\n", from + g.setup.first);
    g_started_at = said = now();
  }
  for (int i = from; i < n;) {
    if (now() - said > 10) { said = now(); std::printf("frame %d, %.0f s, %llu tries\n", i + g.setup.first, said - g_started_at, (unsigned long long)g_tries); std::fflush(stdout); save(); }
    if (now() - g_started_at > g_seconds) { std::printf("out of time at frame %d\n", i + g.setup.first); break; }
    Pair p;
    for (int k = 0; k < 2; ++k) { p.p[k] = in[i - 1].p[k]; }
    if (hinted) p = hint;
    hinted = false;
    Result r = play(i, p);
    double d[2] = {far(r, i, 0), far(r, i, 1)};
    bool ok = d[0] == 0 && d[1] == 0;
    if (ok) ++plain;
    int stuck = -1;
    for (int round = 0; round < 3 && !ok; ++round) {   // twice: one player's new input can change what the other needs
      stuck = -1;
      for (int k = 0; k < 2; ++k) {
        r = play(i, p);
        if (far(r, i, k) == 0) continue;
        g_best = 1e9;
        if (!this_frame(i, k, p, 40, true)) stuck = k;
      }
      if (stuck >= 0) break;
      r = play(i, p);
      ok = far(r, i, 0) == 0 && far(r, i, 1) == 0;
      if (ok) ++here_n;
    }
    if (ok) { settle(i, {p}); ++i; continue; }
    if (stuck < 0) stuck = far(r, i, 0) != 0 ? 0 : 1;
    // A roll of the dice (which way a hard hit spins a fighter, what is pulled out of the ground)? The game may have drawn a few
    // random numbers more or fewer than here. A replay holds each frame's seed, so it can be put right.
    const double best0 = g_best;
    {
      const uint32_t seed = state(i)->seed;
      Pair q = p;
      for (int n = 1; n <= 400 && !ok; ++n) {
        q.seed = after(seed, n & 1 ? (n + 1) / 2 : -n / 2);
        r = play(i, q);
        ok = far(r, i, 0) == 0 && far(r, i, 1) == 0;
        if (!ok && best0 >= 1e5 && far(r, i, 0) < 1e5 && far(r, i, 1) < 1e5) {   // the dice are right, the stick is not yet
          if (this_frame(i, stuck, q, 40, true)) { r = play(i, q); ok = far(r, i, 0) == 0 && far(r, i, 1) == 0; }
          if (!ok) break;
        }
      }
      if (ok) { ++g_dice; std::printf("frame %d P%d: %d -> %d, the random seed set\n", i + g.setup.first, stuck + 1, g.clue(i - 1, stuck).action, g.clue(i, stuck).action); settle(i, {q}); ++i; continue; }
    }
    const double t0 = now(), best = best0;
    const uint64_t tries0 = g_tries;
    g_saw = best < kNear;
    const int skip = skips[{i, stuck}]++;
    bool back = skip < 12 && earlier(i, stuck, p, 48, 25, skip);
    if (!back && skip < 12 && d_other(i, p, 1 - stuck)) back = earlier(i, stuck = 1 - stuck, p, 48, 25, skip);
    hint = p; hinted = back;
    std::printf("frame %d P%d: %d -> %d, nearest %.6g: %s (%.1f s, %llu tries)\n", i + g.setup.first, stuck + 1, g.clue(i - 1, stuck).action, g.clue(i, stuck).action, best,
                back ? "an earlier frame was changed" : "NOT FOUND", now() - t0, (unsigned long long)(g_tries - tries0));
    std::fflush(stdout);
    // Only a number's last digits are off (a sum added up in another order): near enough from here on, said so in the log.
    if (!back && g_saw && !g_near) { g_near = (float)kNear; std::printf("from frame %d on, places are taken as right within %g\n", i + g.setup.first, kNear); continue; }
    if (!back) {
      for (int j = std::max(1, i - 12); j <= i; ++j) {
        std::printf("  %5d", j + g.setup.first);
        for (int k = 0; k < 2; ++k) { const Clue& c = g.clue(j, k); const Input q = j < (int)in.size() ? in[j].p[k] : p.p[k]; std::printf(" | %3d %9.4f %9.4f %+.0f %6.2f [%d,%d %d,%d %d %x]", c.action, c.x, c.y, c.facing, c.percent, q.x, q.y, q.cx, q.cy, q.trigger, q.buttons); }
        std::printf("\n");
      }
      break;
    }
    ++back_n;   // frame i is tried again, from the changed past
  }
  save();
  std::printf("%zu of %d frames fit; %d with the inputs already held, %d changed at the frame, %d by changing an earlier one (at most %d back); %llu tries, %.1f s\n",
              in.size(), n, plain, here_n, back_n, g_back_most, (unsigned long long)g_tries, now() - g_started_at);
}

int main(int c, char** v) {
  if (c < 6) return 2;
  g.load(v[3]);
  if (g.blurred) { g_near = g.off + 1e-4f; g_whole = true; }
  g_out = v[5]; g_end = c > 6 && std::atoi(v[6]) ? std::atoi(v[6]) : g.last;
  if (c > 7) g_seconds = std::atof(v[7]);
  g_talk = std::getenv("VSLP_TALK") != nullptr;
  g_resume = std::getenv("VSLP_RESUME") != nullptr;
  std::ifstream f(v[4]); std::string line; std::vector<Input>* to = nullptr;
  while (std::getline(f, line)) {
    std::istringstream s(line);
    if (line[0] == 'p') { to = nullptr; continue; }   // (beam.cpp's)
    if (line[0] == 'k') { char ch; int a, b, d; s >> ch >> a >> b >> d; to = &g_habits[{a, b, d}]; continue; }
    if (!to) continue;
    int n, x, y, cx, cy, t, b; s >> n >> x >> y >> cx >> cy >> t >> b;
    Input i; i.x = (int8_t)x; i.y = (int8_t)y; i.cx = (int8_t)cx; i.cy = (int8_t)cy; i.trigger = (uint8_t)t; i.buttons = (uint16_t)b;
    to->push_back(i);
  }
  run(v[1], v[2], g.setup, body);
}
