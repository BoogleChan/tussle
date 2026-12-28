// Early inputs: the rules shared by every transport. Which controller changes are worth telling the
// other player about before the next frame, the pad form they travel in, and the small buffer the
// receiving side predicts from. Header only, no host services: the unit test includes it alone.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cmath>
#include <cstdlib>
#include <cstdint>
#include <cstring>
#include <vector>

namespace host::early_input {

// The pad as it travels: Slippi's eight data bytes (buttons big-endian, main stick, C-stick, the
// two analog triggers). The four bytes the game adds (analog A/B, error, padding) are zero online.
constexpr int kPadBytes = 8;
// Entries kept per remote player. A rollback window is seven frames; more early pads than that for
// frames still to confirm would mean the confirmed pads have stopped arriving.
constexpr int kMaxEntries = 8;
// What travels, whichever network carries it: the pad frame the change will first appear in (big
// endian), the sender's in-game port, the pad.
constexpr int kMessageBytes = 4 + 1 + kPadBytes;

// Resting sticks read as exactly zero, as the online pad code does before a pad is sent, so stick
// noise around neutral never counts as a change.
inline void clamp_rest(uint8_t pad[kPadBytes]) {
  const int8_t sx = (int8_t)pad[2], sy = (int8_t)pad[3], cx = (int8_t)pad[4], cy = (int8_t)pad[5];
  if (sx >= -2 && sx <= 2 && sy >= -2 && sy <= 2) pad[2] = pad[3] = 0;
  if (cx >= -2 && cx <= 2 && cy >= -2 && cy <= 2) pad[4] = pad[5] = 0;
}

// The lines a stick axis crosses that the game acts on, in the controller's own units (the game
// divides by 80): walk and tilt at 0.2875 (23), dash and smash at 0.8 (64), tap jump at 0.6625
// (53), crouch at 0.7 (56). A change inside one zone is noise or a slow drift the next frame's pad
// carries anyway; a change across a line is a press the other side will mispredict without.
// Lines are sorted; a negative line is crossed at or below it, a positive one at or above it.
struct AxisLines { int8_t v[6]; int n; };
constexpr AxisLines kMainX{{-64, -23, 23, 64}, 4};
constexpr AxisLines kMainY{{-56, -23, 23, 53}, 4};
constexpr AxisLines kCStickX{{-64, -23, 23, 64}, 4};
constexpr AxisLines kCStickY{{-53, -23, 23, 53}, 4};
// Shield drop: main stick Y at -0.6625 (-53) counts while a shield input is held.
constexpr int8_t kShieldDropLine = -53;
// The analog trigger value the game reads as a light shield (the online code treats everything at
// or below 42 as released).
constexpr uint8_t kTriggerLine = 43;

// Buttons the game acts on when pressed (A B Start) and buttons held for a state (X Y, Z R L).
// The D-pad is left out.
constexpr uint16_t kPressButtons = 0x1300;
constexpr uint16_t kHeldButtons = 0x0C70;

// Two rule sets, chosen per sampler for measurement:
//   kAllEdges   every line both ways, every button both ways (the confirmed pad differs either way).
//   kPresses    only moves outward across a line and button presses (plus X Y Z R L releases);
//               fewer sends, each one the start of an action.
enum class Rules : uint8_t { kAllEdges = 0, kPresses = 1 };

inline bool crossed(int8_t now, int8_t before, int8_t line, bool outward_only) {
  const bool in_now = line < 0 ? now <= line : now >= line;
  const bool in_before = line < 0 ? before <= line : before >= line;
  return outward_only ? (in_now && !in_before) : (in_now != in_before);
}
inline bool axis_changed(int8_t now, int8_t before, const AxisLines& z, bool outward_only) {
  for (int i = 0; i < z.n; ++i)
    if (crossed(now, before, z.v[i], outward_only)) return true;
  return false;
}

// True when `now` differs from `before` in a way that changes what the game does this frame. Both
// pads must already be rest-clamped.
inline bool matters(const uint8_t now[kPadBytes], const uint8_t before[kPadBytes], Rules rules = Rules::kAllEdges) {
  const bool out = rules == Rules::kPresses;
  const uint16_t bn = (uint16_t)((now[0] << 8) | now[1]), bb = (uint16_t)((before[0] << 8) | before[1]);
  if ((bn ^ bb) & kHeldButtons) return true;
  if (out ? (bn & ~bb & kPressButtons) : ((bn ^ bb) & kPressButtons)) return true;
  if (axis_changed((int8_t)now[2], (int8_t)before[2], kMainX, out)) return true;
  if (axis_changed((int8_t)now[3], (int8_t)before[3], kMainY, out)) return true;
  if (axis_changed((int8_t)now[4], (int8_t)before[4], kCStickX, out)) return true;
  if (axis_changed((int8_t)now[5], (int8_t)before[5], kCStickY, out)) return true;
  const bool shielding = (bn & 0x0070) || now[6] >= kTriggerLine || now[7] >= kTriggerLine;
  if (shielding && crossed((int8_t)now[3], (int8_t)before[3], kShieldDropLine, out)) return true;
  if ((now[6] >= kTriggerLine) != (before[6] >= kTriggerLine)) return true;
  if ((now[7] >= kTriggerLine) != (before[7] >= kTriggerLine)) return true;
  return false;
}

// True when the other side would count a guess of `before` wrong for a real pad `now`: any byte, except the triggers
// while both are below the light-shield line (the online pad code sends those as released). Both rest-clamped.
inline bool moved(const uint8_t now[kPadBytes], const uint8_t before[kPadBytes]) {
  if (std::memcmp(now, before, 6) != 0) return true;
  for (int t = 6; t < 8; ++t)
    if (now[t] != before[t] && (now[t] >= kTriggerLine || before[t] >= kTriggerLine)) return true;
  return false;
}

// The stick guess (ours, 2026-12-24; rewritten 2026-12-26). An early pad leaves some milliseconds before the reading
// the game takes, and a stick caught on its way reads as somewhere it never stops: half back on a release (B then shows
// a side special where a neutral one comes). So a stick seen on its way is sent where it is going.
//
// The first rule carried any stick moving at 1,500 units a second on in a straight line. Testers' logs (26 December)
// showed what that cost: early pads worse than repeating the last pad went from under 1% to almost 6%, and more
// actions and sounds were shown that were never played. Two faults: a stick that had just reached the centre was
// carried on through it to the far rim for 3 ms (the test only stopped a stick still short of the centre), and a
// stick on its way to a tilt was sent as a full push. A late action is hard to see; one that never comes is not. So
// the rule now only says what it is sure of:
//   a release: the stick heads for the centre at 5,000 units a second or more, on a line that passes within 15 units
//              of it, and gets there before the poll at that speed: sent at the centre. A stick already there is
//              sent as read.
//   a flick:   the stick leaves the dead zone at 5,000 units a second or more, on the side it was on, and is within
//              4 ms of the dash and smash line at that speed: sent at the rim along its own direction (an axis still
//              inside the dead zone stays as read). Measured, and sent only when asked (set_guess 2): a quick tilt
//              can look the same for a moment.
// Anything else is sent as read. x, y: the reading; rx, ry: a reading `dt` seconds before it; `ahead`: seconds until
// the next poll. Returns which guess was made.
constexpr uint8_t kGuessNone = 0, kGuessRelease = 1, kGuessFlick = 2;
constexpr double kReleaseSpeed = 5000.0;   // units a second toward the centre: a stick let go; a hand bringing it back is slower
constexpr double kAimedAtCentre = 15.0;    // how near the centre a release's line passes
constexpr double kFlickSpeed = 5000.0;     // units a second away from the centre
constexpr double kFlickAhead = 0.004;      // a flick must reach the dash and smash line within this
constexpr double kFlickLine = 64.0;
constexpr double kDeadZone = 23.0;
constexpr double kGuessRim = 80.0;         // the game reads nothing past it
inline uint8_t guess_stick(int8_t x, int8_t y, int8_t rx, int8_t ry, double dt, double ahead, int8_t out[2]) {
  out[0] = x; out[1] = y;
  if (dt <= 0.0 || ahead <= 0.0) return kGuessNone;
  const double here = std::sqrt((double)x * x + (double)y * y), there = std::sqrt((double)rx * rx + (double)ry * ry);
  const double radial = (here - there) / dt;
  if (radial <= -kReleaseSpeed) {
    if (x == 0 && y == 0) return kGuessNone;   // it is there
    const double dx = x - rx, dy = y - ry, moved = std::sqrt(dx * dx + dy * dy);
    if (moved <= 0.0) return kGuessNone;
    if (std::fabs((double)rx * y - (double)ry * x) / moved > kAimedAtCentre) return kGuessNone;   // across the gate, not home
    if (here > -radial * ahead) return kGuessNone;   // not there by the poll
    out[0] = out[1] = 0;
    return kGuessRelease;
  }
  if (radial >= kFlickSpeed) {
    if (here < kDeadZone || here >= kGuessRim) return kGuessNone;
    if ((double)x * rx + (double)y * ry < 0.0) return kGuessNone;   // it came through the centre: an overshoot, or a turn still under way
    if (here + radial * (ahead < kFlickAhead ? ahead : kFlickAhead) < kFlickLine) return kGuessNone;
    const double scale = kGuessRim / here;
    const int gx = std::abs((int)x) < (int)kDeadZone ? x : (int)std::lround(x * scale);
    const int gy = std::abs((int)y) < (int)kDeadZone ? y : (int)std::lround(y * scale);
    if (gx == x && gy == y) return kGuessNone;
    out[0] = (int8_t)gx; out[1] = (int8_t)gy;
    return kGuessFlick;
  }
  return kGuessNone;
}
// Both sticks of `now` guessed from `ref`, a pad read `dt` seconds before; buttons and triggers are left as read.
// `released`: the pad with its release guesses; `flicked`: with its flick guesses as well. Returns the kinds made.
inline uint8_t guess_pad(const uint8_t now[kPadBytes], const uint8_t ref[kPadBytes], double dt, double ahead,
                         uint8_t released[kPadBytes], uint8_t flicked[kPadBytes]) {
  std::memcpy(released, now, kPadBytes);
  std::memcpy(flicked, now, kPadBytes);
  uint8_t kinds = 0;
  for (int stick = 0; stick < 2; ++stick) {
    const int at = 2 + stick * 2;
    int8_t s[2];
    const uint8_t kind = guess_stick((int8_t)now[at], (int8_t)now[at + 1], (int8_t)ref[at], (int8_t)ref[at + 1], dt, ahead, s);
    kinds |= kind;
    if (kind == kGuessRelease) { released[at] = (uint8_t)s[0]; released[at + 1] = (uint8_t)s[1]; }
    if (kind != kGuessNone) { flicked[at] = (uint8_t)s[0]; flicked[at + 1] = (uint8_t)s[1]; }
  }
  clamp_rest(released);
  clamp_rest(flicked);
  return kinds;
}

// A pad that would match every idle controller: no button, sticks at rest, triggers released.
inline bool neutral(const uint8_t pad[kPadBytes]) {
  return (pad[0] & 0x1F) == 0 && (pad[1] & 0x7F) == 0 && pad[2] == 0 && pad[3] == 0 && pad[4] == 0 && pad[5] == 0 &&
         pad[6] < kTriggerLine && pad[7] < kTriggerLine;
}

inline void encode(int32_t target, uint8_t port, const uint8_t pad[kPadBytes], uint8_t out[kMessageBytes]) {
  const uint32_t t = (uint32_t)target;
  out[0] = (uint8_t)(t >> 24); out[1] = (uint8_t)(t >> 16); out[2] = (uint8_t)(t >> 8); out[3] = (uint8_t)t;
  out[4] = port;
  std::memcpy(out + 5, pad, kPadBytes);
}
inline void decode(const uint8_t in[kMessageBytes], int32_t& target, uint8_t& port, uint8_t pad[kPadBytes]) {
  target = (int32_t)(((uint32_t)in[0] << 24) | ((uint32_t)in[1] << 16) | ((uint32_t)in[2] << 8) | in[3]);
  port = in[4];
  std::memcpy(pad, in + 5, kPadBytes);
}

struct Entry {
  int32_t target = 0;          // the pad frame this change first appears in
  uint8_t pad[kPadBytes] = {};
  uint32_t seq = 0;            // the sender's count when it has one (lobby matches); 0: none
};

// The early pads held for one remote player, oldest target first, at most kMaxEntries. Only
// prediction reads it: a confirmed pad for a frame always replaces whatever was guessed for it.
class Buffer {
 public:
  // Adds or replaces (the newest word about one target frame stands). A full buffer drops its
  // oldest entry for a newer target and ignores a target older than everything it holds.
  // seq: the sender's count (0: it sends none). An older word about a target that arrives after a newer one is left out.
  void add(int32_t target, const uint8_t pad[kPadBytes], uint32_t seq = 0) {
    for (Entry& e : entries_) {
      if (e.target != target) continue;
      if (seq && e.seq && (int32_t)(seq - e.seq) < 0) return;
      std::memcpy(e.pad, pad, kPadBytes);
      e.seq = seq;
      return;
    }
    if ((int)entries_.size() >= kMaxEntries) {
      if (target < entries_.front().target) return;
      entries_.erase(entries_.begin());
    }
    size_t at = entries_.size();
    while (at > 0 && entries_[at - 1].target > target) --at;
    Entry e;
    e.target = target;
    e.seq = seq;
    std::memcpy(e.pad, pad, kPadBytes);
    entries_.insert(entries_.begin() + (std::ptrdiff_t)at, e);
  }
  // The confirmed pads now reach `latest`: every early pad for a frame at or before it is spent.
  void drop_through(int32_t latest) {
    size_t n = 0;
    while (n < entries_.size() && entries_[n].target <= latest) ++n;
    if (n) entries_.erase(entries_.begin(), entries_.begin() + (std::ptrdiff_t)n);
  }
  // The pad to predict `frame` with when the confirmed pads only reach `latest` (latest < frame):
  // the newest early pad for a frame after `latest` and not after `frame`, or none.
  const Entry* best(int32_t frame, int32_t latest) const {
    const Entry* found = nullptr;
    for (const Entry& e : entries_) {
      if (e.target > latest && e.target <= frame) found = &e;
      if (e.target > frame) break;
    }
    return found;
  }
  const std::vector<Entry>& entries() const { return entries_; }
  void clear() { entries_.clear(); }

 private:
  std::vector<Entry> entries_;
};

}  // namespace host::early_input
