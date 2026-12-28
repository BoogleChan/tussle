#pragma once
// Combos as SSBM Nucleus's combo finder tells them apart (docs/replay-timeline-2026-12-21.md, "Combos and highlights"):
// stricter than Slippi's conversions, which go on until the other player has been in control for 45 frames in a row.
// - It begins with a hit that stuns, or a grab.
// - It goes on while the other player can't act: hitstun, tumble, a knockdown, a tech, a grab, a throw, shield stun.
// - The frames they could act add up from one hit to the next. More than kFree of them end it.
// - Losing the stock ends it (a KO). So does hitting back.
// - The hits of one attack are one move. Any hit after they could act makes it a string, not a combo.
// Written from that description; no code of Nucleus's or slippi-js's is in it. With three or four players (Nucleus reads two
// only) a combo belongs to who last hit them, begins with its first damage, and somebody else's hit ends it.
// SPDX-License-Identifier: GPL-2.0-or-later
#include <cstdint>
#include <functional>
#include <vector>

namespace replay {

struct ComboMove { int32_t frame = 0; int move = 0; int hits = 0; float damage = 0; };   // move: the game's number (Move::move)
struct Combo {
  int attacker = 0, defender = 0;     // ports
  int32_t start = 0, end = 0;         // frames
  float start_percent = 0, end_percent = 0;
  std::vector<ComboMove> moves;
  bool killed = false;
  bool combo = true;                  // false: a string, they could act between two of its hits
  int hits() const { int n = 0; for (const ComboMove& m : moves) n += m.hits; return n; }
  // One worth stopping at: a KO, or four moves (what Nucleus counts and shares).
  bool highlight() const { return killed || moves.size() >= 4; }
};
// What a frame says of one player. stun: in hitstun, -1 when the replay doesn't tell (before Slippi 2.0).
struct ComboFrame {
  bool have = false;
  int action = 0;
  float percent = 0;
  int stocks = 0, last_attack = 0, last_hit_by = 6, stun = -1;
};
inline constexpr int kComboFree = 20;   // a third of a second

namespace combo_detail {
inline bool in(int a, int lo, int hi) { return a >= lo && a <= hi; }
inline bool grabbed(int a) { return in(a, 0xDF, 0xE8) || in(a, 0x10A, 0x124) || in(a, 0x12D, 0x130); }   // and carried, inhaled
inline bool thrown(int a) { return in(a, 0xEF, 0xF3); }
inline bool hurt(int a) { return in(a, 0x4B, 0x5B) || a == 0x26 || a == 0xB9 || a == 0xC1; }
inline bool can_act(const ComboFrame& f) {
  const int a = f.action;
  if (f.stun < 0 ? hurt(a) : f.stun > 0) return false;
  return !(grabbed(a) || thrown(a) || in(a, 0, 0x0A) || a == 0xB5 /* shield stun */ || in(a, 0xB7, 0xD3) /* down, tech, dizzy */ ||
           in(a, 0x57, 0x5B) /* tumble */ || a == 0x26 || a == 0xF7 || a == 0xF8 || a == 0x14F);
}
}  // namespace combo_detail

// Every combo in the match, in its order. players[port][i] is port's frame first + i; allies says who can't hit whom.
inline std::vector<Combo> find_combos(const std::vector<ComboFrame> (&players)[4], const std::vector<int>& ports, int32_t first,
                                      const std::function<bool(int, int)>& allies) {
  using namespace combo_detail;
  std::vector<Combo> out;
  const bool two = ports.size() == 2;
  for (int d : ports) {
    const std::vector<ComboFrame>& him = players[d];
    Combo now;
    bool on = false;
    int free = 0;
    int swing = -1;   // the attacker's action since the last hit, while it hasn't changed: the same move goes on
    const auto close = [&](size_t i, bool killed) {
      now.end = first + (int32_t)i;
      now.killed = killed;
      bool hit = false;   // damage with no attack behind it is the stage's
      for (const ComboMove& m : now.moves) hit |= m.move != 0;
      if (hit && now.end_percent > now.start_percent) out.push_back(now);
      on = false;
    };
    size_t last = 0;
    for (size_t i = 1; i < him.size(); ++i) {
      const ComboFrame &f = him[i], &was = him[i - 1];
      if (!f.have || !was.have) continue;
      last = i;
      const float taken = f.percent - was.percent;
      const bool held = grabbed(f.action), hit = taken > 0 && (f.stun > 0 || hurt(f.action) || thrown(f.action) || held);
      int by = -1;
      if (two) by = ports[0] == d ? ports[1] : ports[0];
      else if (f.last_hit_by < 4 && f.last_hit_by != d && !allies(f.last_hit_by, d)) by = f.last_hit_by;
      if (on && hit && by >= 0 && by != now.attacker) close(i, false);
      if (!on && by >= 0 && (hit || (held && two))) {
        now = Combo{};
        now.attacker = by; now.defender = d;
        now.start = first + (int32_t)i;
        now.start_percent = now.end_percent = was.percent;
        on = true; free = 0; swing = -1;
      }
      if (!on) continue;
      const std::vector<ComboFrame>& his = players[now.attacker];
      if (i >= his.size() || !his[i].have || !his[i - 1].have) continue;
      const ComboFrame &a = his[i], &a0 = his[i - 1];
      if (hit) {
        if (!now.moves.empty() && free) now.combo = false;
        free = 0;
        if (swing < 0 || now.moves.empty()) now.moves.push_back({first + (int32_t)i, a.last_attack, 0, 0});
        ++now.moves.back().hits;
        now.moves.back().damage += taken;
        swing = a.action;
      } else if (can_act(f)) ++free;
      if (f.percent > now.end_percent) now.end_percent = f.percent;
      const bool lost = f.stocks < was.stocks;
      const bool back = a.stocks < a0.stocks || (a.last_hit_by == d && a.percent > a0.percent);
      if (lost || back || free > kComboFree) close(i, lost);
      if (a.action != swing) swing = -1;
    }
    if (on) close(last, false);
  }
  for (size_t i = 1; i < out.size(); ++i)   // by their start, each player's kept in order
    for (size_t k = i; k > 0 && out[k].start < out[k - 1].start; --k) std::swap(out[k], out[k - 1]);
  return out;
}

}  // namespace replay
