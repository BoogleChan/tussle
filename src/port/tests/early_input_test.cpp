// From Melee Unlocked 1.0.95 (GPL-2.0-or-later).
// Early inputs: every threshold the judge acts on, both ways; the rest clamp; the receiver's buffer
// (order, replacement, the cap, what prediction picks); the wire encoding.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "early_input_rules.h"
#include <cstdio>
#include <cstring>
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #x); return 1; } } while (0)

using namespace host::early_input;

static void pad(uint8_t out[kPadBytes], uint16_t buttons = 0, int sx = 0, int sy = 0, int cx = 0, int cy = 0, int l = 0, int r = 0) {
  out[0] = (uint8_t)(buttons >> 8); out[1] = (uint8_t)buttons;
  out[2] = (uint8_t)(int8_t)sx; out[3] = (uint8_t)(int8_t)sy; out[4] = (uint8_t)(int8_t)cx; out[5] = (uint8_t)(int8_t)cy;
  out[6] = (uint8_t)l; out[7] = (uint8_t)r;
}

int main() {
  uint8_t a[kPadBytes], b[kPadBytes];

  // Buttons. All edges: A B Start and X Y Z R L both ways. Presses: A B Start pressed only, X Y Z R L
  // both ways. The D-pad and unread bits never count.
  pad(a); pad(b);
  CHECK(!matters(a, b)); CHECK(!matters(a, b, Rules::kPresses));
  for (uint16_t bit : {0x0100, 0x0200, 0x1000}) {
    pad(a, bit); pad(b, 0);
    CHECK(matters(a, b)); CHECK(matters(b, a));
    CHECK(matters(a, b, Rules::kPresses)); CHECK(!matters(b, a, Rules::kPresses));
  }
  for (uint16_t bit : {0x0400, 0x0800, 0x0010, 0x0020, 0x0040}) {
    pad(a, bit); pad(b, 0);
    CHECK(matters(a, b)); CHECK(matters(b, a));
    CHECK(matters(a, b, Rules::kPresses)); CHECK(matters(b, a, Rules::kPresses));
  }
  for (uint16_t bit : {0x0001, 0x0002, 0x0004, 0x0008, 0x2000}) {
    pad(a, bit); pad(b, 0);
    CHECK(!matters(a, b)); CHECK(!matters(b, a)); CHECK(!matters(a, b, Rules::kPresses));
  }

  // Stick lines. `out` = the move from `from` to `to` goes outward across a line (counts in both
  // rule sets); a crossing back inward counts only with all edges.
  struct Line { int from, to; bool crosses, out; };
  auto check_axis = [&](const Line* lines, size_t n, int field) {
    for (size_t i = 0; i < n; ++i) {
      const Line& l = lines[i];
      int v[4] = {0, 0, 0, 0};
      v[field] = l.from; pad(a, 0, v[0], v[1], v[2], v[3]);
      v[field] = l.to;   pad(b, 0, v[0], v[1], v[2], v[3]);
      if (matters(b, a) != l.crosses) return (int)i + 1;
      if (matters(b, a, Rules::kPresses) != (l.crosses && l.out)) return (int)i + 101;
      if (matters(a, b) != l.crosses) return (int)i + 201;
    }
    return 0;
  };
  // Main stick X: walk at 23, dash at 64.
  const Line x_lines[] = {{0, 22, false, false}, {0, 23, true, true}, {23, 0, true, false}, {23, 63, false, false},
                          {23, 64, true, true}, {64, 23, true, false}, {64, 127, false, false}, {0, -22, false, false},
                          {0, -23, true, true}, {-23, 0, true, false}, {-23, -64, true, true}, {-64, -128, false, false},
                          {22, -22, false, false}, {0, 64, true, true}};
  CHECK(check_axis(x_lines, sizeof x_lines / sizeof *x_lines, 0) == 0);
  // Main stick Y: tilt at 23, tap jump at 53, crouch at -56; -53 only while shielding (below).
  const Line y_lines[] = {{0, 22, false, false}, {0, 23, true, true}, {23, 52, false, false}, {23, 53, true, true},
                          {53, 23, true, false}, {0, -23, true, true}, {-23, -53, false, false}, {-23, -55, false, false},
                          {-23, -56, true, true}, {-56, -23, true, false}, {-56, -128, false, false}};
  CHECK(check_axis(y_lines, sizeof y_lines / sizeof *y_lines, 1) == 0);
  // C-stick X: 23 and 64. C-stick Y: 23 and 53 both signs.
  const Line cx_lines[] = {{0, 22, false, false}, {0, 23, true, true}, {23, 63, false, false}, {23, 64, true, true},
                           {0, -23, true, true}, {-23, -64, true, true}, {-23, -63, false, false}, {-64, 0, true, false}};
  CHECK(check_axis(cx_lines, sizeof cx_lines / sizeof *cx_lines, 2) == 0);
  const Line cy_lines[] = {{0, 22, false, false}, {0, 23, true, true}, {23, 52, false, false}, {23, 53, true, true},
                           {0, -23, true, true}, {-23, -52, false, false}, {-23, -53, true, true}, {-53, -23, true, false}};
  CHECK(check_axis(cy_lines, sizeof cy_lines / sizeof *cy_lines, 3) == 0);
  // Shield drop: main Y down across -53 counts while L, R, Z or a trigger at the shield line is held.
  pad(a, 0x0040, 0, -23); pad(b, 0x0040, 0, -53);
  CHECK(matters(b, a)); CHECK(matters(b, a, Rules::kPresses)); CHECK(!matters(a, b, Rules::kPresses)); CHECK(matters(a, b));
  pad(a, 0, 0, -23, 0, 0, 43); pad(b, 0, 0, -53, 0, 0, 43);
  CHECK(matters(b, a, Rules::kPresses));
  pad(a, 0, 0, -23, 0, 0, 42); pad(b, 0, 0, -53, 0, 0, 42);
  CHECK(!matters(b, a)); CHECK(!matters(b, a, Rules::kPresses));
  // Triggers: the light-shield line at 43; values on one side of it are the same press.
  pad(a, 0, 0, 0, 0, 0, 42); pad(b, 0, 0, 0, 0, 0, 43); CHECK(matters(a, b)); CHECK(matters(b, a));
  pad(a, 0, 0, 0, 0, 0, 0); pad(b, 0, 0, 0, 0, 0, 42); CHECK(!matters(a, b));
  pad(a, 0, 0, 0, 0, 0, 43); pad(b, 0, 0, 0, 0, 0, 255); CHECK(!matters(a, b));
  pad(a, 0, 0, 0, 0, 0, 0, 42); pad(b, 0, 0, 0, 0, 0, 0, 43); CHECK(matters(a, b));

  // Rest clamp: within two of neutral on both axes of a stick is zero; one axis out keeps both.
  pad(a, 0, 2, -2, 1, 2); clamp_rest(a); CHECK(a[2] == 0 && a[3] == 0 && a[4] == 0 && a[5] == 0);
  pad(a, 0, 3, -2, 0, 3); clamp_rest(a); CHECK((int8_t)a[2] == 3 && (int8_t)a[3] == -2 && a[4] == 0 && (int8_t)a[5] == 3);
  pad(a); CHECK(neutral(a));
  pad(a, 0x0100); CHECK(!neutral(a));
  pad(a, 0, 0, 0, 0, 0, 43); CHECK(!neutral(a));
  pad(a, 0, 0, 0, 0, 0, 42); CHECK(neutral(a));

  // Wire form round trip.
  uint8_t msg[kMessageBytes], out[kPadBytes]; int32_t target = 0; uint8_t port = 0;
  pad(a, 0x0110, -64, 53, 0, 0, 43, 0);
  encode(123456, 3, a, msg);
  decode(msg, target, port, out);
  CHECK(target == 123456 && port == 3 && std::memcmp(out, a, kPadBytes) == 0);
  encode(-5, 0, a, msg); decode(msg, target, port, out); CHECK(target == -5);

  // The receiver's buffer.
  Buffer buf;
  uint8_t p1[kPadBytes], p2[kPadBytes], p3[kPadBytes];
  pad(p1, 0x0100); pad(p2, 0x0200); pad(p3, 0x0400);
  buf.add(12, p1);
  buf.add(10, p2);
  buf.add(11, p3);
  CHECK(buf.entries().size() == 3 && buf.entries()[0].target == 10 && buf.entries()[1].target == 11 && buf.entries()[2].target == 12);
  // Prediction: the newest entry after `latest` and not after `frame`.
  CHECK(buf.best(9, 8) == nullptr);                                   // nothing for frame 9
  CHECK(buf.best(10, 9) && buf.best(10, 9)->target == 10);
  CHECK(buf.best(11, 9) && buf.best(11, 9)->target == 11);
  CHECK(buf.best(20, 9) && buf.best(20, 9)->target == 12);
  CHECK(buf.best(20, 11) && buf.best(20, 11)->target == 12);           // frames 10 and 11 are confirmed
  CHECK(buf.best(20, 12) == nullptr);                                  // everything confirmed
  CHECK(buf.best(11, 11) == nullptr);
  // The newest word about a target replaces the older one.
  buf.add(11, p1);
  CHECK(buf.entries().size() == 3 && std::memcmp(buf.entries()[1].pad, p1, kPadBytes) == 0);
  // Confirmed through 11: 10 and 11 are spent.
  buf.drop_through(11);
  CHECK(buf.entries().size() == 1 && buf.entries()[0].target == 12);
  // The cap: the oldest goes for a newer target; a target older than everything held is ignored.
  buf.clear();
  for (int t = 1; t <= kMaxEntries; ++t) buf.add(t * 2, p1);
  CHECK((int)buf.entries().size() == kMaxEntries && buf.entries().front().target == 2);
  buf.add(100, p2);
  CHECK((int)buf.entries().size() == kMaxEntries && buf.entries().front().target == 4 && buf.entries().back().target == 100);
  buf.add(1, p3);
  CHECK((int)buf.entries().size() == kMaxEntries && buf.entries().front().target == 4);
  buf.add(5, p3);                                                      // in the middle: the oldest (4) goes
  CHECK((int)buf.entries().size() == kMaxEntries && buf.entries().front().target == 5 && buf.entries()[1].target == 6);

  std::puts("early input rules: buttons, stick lines both rule sets, shield drop, triggers, rest clamp, wire form, buffer passed");
  // Movement updates (ours): any byte the other side would count wrong, with no line crossed; not the triggers' play
  // below the light-shield line, and not noise round the stick's rest (clamped before the judge).
  {
    uint8_t p[kPadBytes] = {}, q[kPadBytes] = {};
    CHECK(!moved(p, q));
    q[2] = 30; p[2] = 31;
    CHECK(moved(p, q) && !matters(p, q));          // one unit of stick inside a zone
    p[2] = 30; p[5] = (uint8_t)-10;
    CHECK(moved(p, q));                            // the C-stick
    p[5] = 0; p[6] = 20; q[6] = 5;
    CHECK(!moved(p, q));                           // both triggers released: sent as released either way
    p[6] = 60; q[6] = 50;
    CHECK(moved(p, q) && !matters(p, q));          // a shield's depth
    p[6] = q[6] = 0; p[1] = 0x08;
    CHECK(moved(p, q));                            // the D-pad, which no line judges
    uint8_t r[kPadBytes] = {}, s2[kPadBytes] = {};
    r[2] = 2; s2[2] = (uint8_t)-2;
    clamp_rest(r); clamp_rest(s2);
    CHECK(!moved(r, s2));
  }
  // The stick guess: a stick let go is sent at the centre while it is still on its way; everything else as read.
  {
    int8_t g[2];
    // A release read every millisecond (80 60 30 5 0), each against the reading 3 ms before, 10 ms before the poll.
    CHECK(guess_stick(60, 0, 80, 0, 0.003, 0.010, g) == kGuessRelease && g[0] == 0 && g[1] == 0);
    CHECK(guess_stick(30, 0, 80, 0, 0.003, 0.010, g) == kGuessRelease && g[0] == 0);
    CHECK(guess_stick(5, 0, 80, 0, 0.003, 0.010, g) == kGuessRelease && g[0] == 0);
    // The fault of the first rule (testers' logs, 26 December): once the stick is at the centre it was carried on
    // through it, to the far rim. It is there: sent as read.
    CHECK(guess_stick(0, 0, 60, 0, 0.003, 0.010, g) == kGuessNone && g[0] == 0 && g[1] == 0);
    CHECK(guess_stick(0, 0, 30, 0, 0.003, 0.010, g) == kGuessNone && g[0] == 0);
    CHECK(guess_stick(0, 0, 5, 0, 0.003, 0.010, g) == kGuessNone && g[0] == 0);
    // Past the centre on the spring's swing back: still a release, never a push the other way.
    CHECK(guess_stick(-12, 0, 30, 0, 0.003, 0.010, g) == kGuessRelease && g[0] == 0);
    CHECK(guess_stick(-18, 0, 5, 0, 0.003, 0.010, g) == kGuessNone && g[0] == -18);
    CHECK(guess_stick(-10, 0, -18, 0, 0.003, 0.010, g) == kGuessNone && g[0] == -10);
    // A diagonal release, and one on a stock adapter (a reading every 8 ms).
    CHECK(guess_stick(30, 30, 56, 56, 0.003, 0.010, g) == kGuessRelease && g[0] == 0 && g[1] == 0);
    CHECK(guess_stick(40, 0, 90, 0, 0.008, 0.008, g) == kGuessRelease && g[0] == 0);
    // Not a release: brought back slowly, too far out to be home by the poll, or moving across the gate.
    CHECK(guess_stick(70, 0, 80, 0, 0.003, 0.010, g) == kGuessNone && g[0] == 70);
    CHECK(guess_stick(60, 0, 80, 0, 0.003, 0.004, g) == kGuessNone && g[0] == 60);
    CHECK(guess_stick(40, -40, 0, -80, 0.002, 0.010, g) == kGuessNone && g[0] == 40 && g[1] == -40);
    // The first rule's other fault: a stick on its way to a tilt (0 8 18 28 36 41 44 45, a reading a millisecond)
    // was sent as a full push. What is sent (the pad with its releases) is now the reading at every step. A quick
    // tilt like this one still looks like a flick for some of its way, which is why flicks are measured and not sent.
    {
      const int tilt[] = {0, 0, 0, 0, 8, 18, 28, 36, 41, 44, 45, 45, 45, 45};
      int taken_for_a_flick = 0;
      for (int i = 3; i < 14; ++i) {
        uint8_t n[kPadBytes] = {}, r[kPadBytes] = {}, rel2[kPadBytes], flk2[kPadBytes];
        n[2] = (uint8_t)tilt[i]; r[2] = (uint8_t)tilt[i - 3];
        clamp_rest(n); clamp_rest(r);
        const uint8_t kinds = guess_pad(n, r, 0.003, 0.010, rel2, flk2);
        CHECK(std::memcmp(rel2, n, kPadBytes) == 0);
        CHECK(!(kinds & kGuessRelease));
        if (kinds & kGuessFlick) ++taken_for_a_flick;
      }
      CHECK(taken_for_a_flick > 0);
      CHECK(guess_stick(8, 0, 0, 0, 0.003, 0.010, g) == kGuessNone && g[0] == 8);     // inside the dead zone
      CHECK(guess_stick(45, 0, 36, 0, 0.003, 0.010, g) == kGuessNone && g[0] == 45);  // slowing down
    }
    // A flick: out of the dead zone, fast, within 4 ms of the dash line.
    CHECK(guess_stick(50, 0, 14, 0, 0.003, 0.010, g) == kGuessFlick && g[0] == 80 && g[1] == 0);
    CHECK(guess_stick(50, 10, 14, 3, 0.003, 0.010, g) == kGuessFlick && g[0] == 78 && g[1] == 10);   // an axis in the dead zone stays
    CHECK(guess_stick(40, 40, 10, 10, 0.003, 0.010, g) == kGuessFlick && g[0] == 57 && g[1] == 57);
    CHECK(guess_stick(-30, 0, 20, 0, 0.003, 0.010, g) == kGuessNone && g[0] == -30);   // through the centre: a turn still under way
    CHECK(guess_stick(90, 0, 50, 0, 0.003, 0.010, g) == kGuessNone && g[0] == 90);     // past the rim already
    // Nothing to measure against, or no time left before the poll.
    CHECK(guess_stick(30, 0, 80, 0, 0.0, 0.010, g) == kGuessNone && g[0] == 30);
    CHECK(guess_stick(30, 0, 80, 0, 0.003, 0.0, g) == kGuessNone && g[0] == 30);
    // The case the user saw: B with the stick still on its way back from the side. As read it is a side special
    // (past the walk line); guessed, it is a neutral one, which is what the poll then reads.
    uint8_t now[kPadBytes] = {}, ref[kPadBytes] = {}, real[kPadBytes] = {}, rel[kPadBytes], flk[kPadBytes];
    now[0] = 0x02; now[2] = 35; ref[2] = 75; real[0] = 0x02;
    CHECK(guess_pad(now, ref, 0.004, 0.008, rel, flk) == kGuessRelease);
    CHECK(rel[0] == 0x02 && rel[2] == 0 && rel[3] == 0 && std::memcmp(rel, flk, kPadBytes) == 0);
    CHECK(matters(real, now) && !matters(real, rel));
    // A flick is in the second pad only; the C-stick is guessed too; triggers and buttons are left alone.
    uint8_t c[kPadBytes] = {}, cref[kPadBytes] = {};
    c[2] = 50; cref[2] = 14; c[4] = 30; cref[4] = 80; c[6] = 90; c[1] = 0x10;
    CHECK(guess_pad(c, cref, 0.003, 0.010, rel, flk) == (kGuessRelease | kGuessFlick));
    CHECK(rel[2] == 50 && rel[4] == 0 && flk[2] == 80 && flk[4] == 0 && rel[6] == 90 && flk[1] == 0x10);
  }
  // Numbered early pads (ours, lobby matches): an older one that arrives after a newer one for the same frame is left
  // out; without numbers (other builds) the last to arrive stands, as before.
  {
    Buffer b;
    uint8_t x[kPadBytes] = {}, y[kPadBytes] = {}, z[kPadBytes] = {};
    x[2] = 10; y[2] = 20; z[2] = 30;
    b.add(50, y, 7);
    b.add(50, x, 6);                               // late and older
    CHECK(b.entries().size() == 1 && b.entries()[0].pad[2] == 20 && b.entries()[0].seq == 7);
    b.add(50, z, 8);
    CHECK(b.entries()[0].pad[2] == 30);
    b.add(50, x);                                  // no number: stands
    CHECK(b.entries()[0].pad[2] == 10 && b.entries()[0].seq == 0);
    b.add(50, y, 3);                               // a number after none: stands
    CHECK(b.entries()[0].pad[2] == 20);
    b.add(51, x, 2);                               // another frame: its own word
    CHECK(b.entries().size() == 2 && b.best(51, 49)->pad[2] == 10);
    Buffer w;
    w.add(9, x, 0xFFFFFFFFu);
    w.add(9, y, 1);                                // the count wrapped round: newer
    CHECK(w.entries()[0].pad[2] == 20);
  }
  return 0;
}
