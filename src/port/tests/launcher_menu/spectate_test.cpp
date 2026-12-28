// The spectate window's steps (app/launcher/lobby_spectate.h).
//   g++ -std=c++17 -static -Iapp/launcher tests/launcher_menu/spectate_test.cpp app/launcher/lobby_spectate.cpp -o spectate_test
// SPDX-License-Identifier: GPL-2.0-or-later
#include <cstdio>
#include "lobby_spectate.h"
using namespace launcher::spectate;
static int bad = 0;
#define CHECK(x) do { if (!(x)) { ++bad; std::printf("line %d: %s\n", __LINE__, #x); } } while (0)

// A match played as the host does: it follows the window's order.
struct Host {
  Sees s;
  uint32_t done = 0;
  int busy = 0;            // frames until it is where it was told to be
  bool on = false;
  Ask last = Ask::None;
  int asks = 0;
  void start(uint32_t m, int32_t live, int load) { s.match = m; s.live = live; s.loaded = false; busy = load; on = true; }
  void tick(Show& w, const Keys& k = Keys()) {
    if (on) {
      ++s.live;
      const Order& o = w.order();
      if (o.n != done) { done = o.n; busy = 5; s.loaded = false; if (!o.follow) s.now = o.to; }
      if (busy > 0 && --busy == 0) s.loaded = true;
      if (s.loaded) s.now = o.follow ? s.live : o.paused ? s.now : s.now + 1;
    }
    const Ask a = w.step(k, s);
    if (a != Ask::None) { last = a; ++asks; }
  }
  void run(Show& w, int n) { for (int i = 0; i < n; ++i) tick(w); }
};
static Keys key(bool Keys::*m) { Keys k; k.*m = true; return k; }

int main() {
  {   // It opens, boots at least kReady frames, and shows the match once it is loaded.
    Show w; Host h; h.start(1, 1700, 10); w.open();
    h.run(w, kOpen); CHECK(w.state() == Show::On && w.opened() == 1 && w.playing());
    h.run(w, kReady - kOpen - 2); CHECK(w.lock() == 0);
    h.run(w, kLock + 3); CHECK(w.shows() && w.usable() && w.now() == w.live() && !w.behind());
  }
  {   // A slow load: the scan goes on until it is there.
    Show w; Host h; h.start(1, 1700, 400); w.open();
    h.run(w, 399); CHECK(w.lock() == 0 && w.tune() > 300);
    h.run(w, kLock + 2); CHECK(w.shows());
  }
  {   // Nobody plays yet: the wait; then the match, booted; then its end, and the wait again.
    Show w; Host h; w.open(); h.run(w, 60); CHECK(w.waits() && w.waited() > 30);
    h.start(1, 0, 20); h.run(w, 1); CHECK(w.playing() && w.dark() > 0); h.run(w, 200); CHECK(w.shows());
    h.s.match = 0; h.on = false; h.run(w, 1); CHECK(w.off() > 0 && !w.usable()); h.run(w, 30); CHECK(w.waits());
    h.s.match = 1; h.run(w, 30); CHECK(w.waits());   // the same match isn't shown again
    h.start(2, 0, 5); h.run(w, 200); CHECK(w.shows());
  }
  {   // B closes it: the match is switched off first, then the window, then the host is told.
    Show w; Host h; h.start(1, 1700, 5); w.open(); h.run(w, 200);
    h.tick(w, key(&Keys::b)); CHECK(w.state() == Show::Shutting); h.run(w, kOff + kShut); CHECK(h.asks == 0);
    h.run(w, 3); CHECK(!w.on() && h.last == Ask::Close && h.asks == 1);
    Show v; Host g; v.open(); g.run(v, 40); g.tick(v, key(&Keys::b)); g.run(v, kShut + 1); CHECK(!v.on() && g.last == Ask::Close);
  }
  {   // The timeline: back in steps of 5 s, on from there as it was played, and back to the players with B.
    Show w; Host h; h.start(1, 3000, 5); w.open(); h.run(w, 200);
    h.tick(w, key(&Keys::left)); CHECK(!w.behind());   // closed: nothing
    h.tick(w, key(&Keys::x)); CHECK(w.bar_open()); h.run(w, 10); CHECK(w.bar() == 1);
    const int32_t at = w.now();
    h.tick(w, key(&Keys::left)); CHECK(w.behind() && w.now() == at + 1 - kStep && !w.order().follow);
    h.tick(w, key(&Keys::left)); CHECK(w.now() == at + 1 - 2 * kStep);   // from the target, not from where the match still is
    h.run(w, 60); CHECK(w.now() > at - 2 * kStep + 40 && w.now() < at - 2 * kStep + 70 && w.shows());
    h.tick(w, key(&Keys::a)); CHECK(w.paused()); const int32_t p = w.now(); h.run(w, 100); CHECK(w.now() == p && w.live() > p + 600);
    h.tick(w, key(&Keys::a)); h.run(w, 10); CHECK(!w.paused() && w.now() > p && w.behind());
    h.tick(w, key(&Keys::b)); CHECK(w.order().follow && !w.behind() && w.on()); h.run(w, 20); CHECK(w.now() == w.live());
    h.tick(w, key(&Keys::b)); CHECK(!w.bar_open() && w.state() == Show::On); h.tick(w, key(&Keys::b)); CHECK(w.state() == Show::Shutting);
  }
  {   // Paused at the players' and let go: back to them. X on a pause closes it too. A step on from near them is them.
    Show w; Host h; h.start(1, 3000, 5); w.open(); h.run(w, 200); h.tick(w, key(&Keys::x));
    h.tick(w, key(&Keys::a)); h.run(w, 10); h.tick(w, key(&Keys::a)); CHECK(w.order().follow && !w.paused());
    h.tick(w, key(&Keys::left)); h.run(w, 10); h.tick(w, key(&Keys::right)); CHECK(w.order().follow);
    h.run(w, 10); h.tick(w, key(&Keys::a)); h.run(w, 100); h.tick(w, key(&Keys::x)); CHECK(!w.paused() && !w.bar_open() && w.behind());
    h.run(w, 12); h.tick(w, key(&Keys::b)); CHECK(!w.behind() && w.on());
  }
  {   // A jump that takes long: the scan again.
    Show w; Host h; h.start(1, 9000, 5); w.open(); h.run(w, 200);
    h.s.loaded = false; h.busy = 200; h.run(w, 60); CHECK(!w.shows() && w.state() == Show::On); h.run(w, 250); CHECK(w.shows());
  }
  {   // The mouse: it brings the timeline up, says the frame under it, and goes there when let go; Live at its end.
    Show w; Host h; h.start(1, 5000, 5); w.open(); h.run(w, 200);
    Keys k; k.mouse = true; k.mx = 300; k.my = 200; h.tick(w, k); k.mx = 310; for (int i = 0; i < 10; ++i) h.tick(w, k);
    CHECK(w.bar() == 1 && w.hover() == INT32_MIN);
    for (int i = 0; i < 200; ++i) h.tick(w, k);
    CHECK(w.bar() == 0);   // it rests: gone
    k.mx = (kTrackX0 + kTrackX1) / 2; k.my = 400; h.tick(w, k); CHECK(w.hover() > w.live() / 2 - 200 && w.hover() < w.live() / 2 + 100);
    k.down = true; h.tick(w, k); CHECK(w.dragging()); k.mx = kTrackX0 + 30; h.tick(w, k); const uint32_t n = w.order().n;
    k.down = false; h.tick(w, k); CHECK(w.order().n == n + 1 && w.behind() && !w.dragging());
    h.run(w, 10); k.mx = 540; k.down = true; h.tick(w, k); CHECK(w.order().follow && !w.dragging());
  }
  {   // Y, a clip, the practice buttons (not while a notice wants them), which fade to black first.
    Show w; Host h; h.start(1, 3000, 5); w.open(); h.run(w, 200);
    h.tick(w, key(&Keys::y)); CHECK(h.asks == 0); h.s.can_line = true; h.tick(w, key(&Keys::y)); CHECK(h.last == Ask::Line);
    h.tick(w, key(&Keys::clip)); CHECK(h.last == Ask::Clip); h.s.clips = 1; h.s.clip = 2500; h.run(w, 1); CHECK(w.clips().size() == 1 && w.clips()[0] == 2500 && w.saved() > 100);
    h.s.asked = true; h.tick(w, key(&Keys::train)); h.run(w, 40); CHECK(h.asks == 2); h.s.asked = false;
    h.tick(w, key(&Keys::train)); CHECK(h.asks == 2); h.run(w, kFade + kBlack); CHECK(h.last == Ask::Train && h.asks == 3 && w.black() == 1);
    h.run(w, 60); CHECK(h.asks == 3 && w.black() == 1);
  }
  {   // The match's end with a winner: the victory, while its players are on their results, four seconds at least; then the wait.
    Show w; Host h; h.start(1, 3000, 5); w.open(); h.run(w, 200); CHECK(w.shows());
    h.s.match = 0; h.s.won = h.s.on_results = true; h.run(w, 21); CHECK(w.victory() == 0); h.run(w, 5); CHECK(w.victory() > 0 && w.waits());
    h.run(w, 600); CHECK(w.victory() > kVictory && w.victory_seen() == 1);
    h.s.can_line = true; h.tick(w, key(&Keys::y)); CHECK(h.last == Ask::Line);
    h.s.on_results = false; h.run(w, 6); CHECK(w.victory() > 0 && w.victory_seen() < 1); h.run(w, 10);
    CHECK(w.victory() == 0 && w.waits() && w.waited() < 10 && w.before() > 600);
    h.start(2, 100, 5); h.run(w, 200); CHECK(w.shows() && w.before() == 0);
    // Back at once: the four seconds all the same. The next match goes before it. Nobody won: none.
    h.s.match = 0; h.s.won = true; h.run(w, 30); CHECK(w.victory() > 0); h.run(w, 200); CHECK(w.victory() > 0); h.run(w, 60); CHECK(w.victory() == 0);
    h.start(3, 100, 5); h.run(w, 200); h.s.match = 0; h.run(w, 60); CHECK(w.victory() > 0);
    h.start(4, 100, 5); h.run(w, 3); CHECK(w.playing() && w.dark() > 0 && w.victory() > 0); h.run(w, 200); CHECK(w.shows() && w.victory() == 0);
    h.s.match = 0; h.s.won = false; h.run(w, 40); CHECK(w.victory() == 0 && w.waits() && w.before() == 0);
    h.start(5, 100, 5); h.run(w, 200); h.s.match = 0; h.s.won = true; h.run(w, 60); h.tick(w, key(&Keys::b)); h.run(w, 30); CHECK(!w.on());
  }
  {   // The room's words.
    Room r; CHECK(status(r) == "Waiting for players");
    r.ports.resize(2); r.ports[0].name = "Ann"; r.ports[1].name = "Bob"; CHECK(status(r) == "Waiting for 2 players");
    r.ports[0].ready = true; CHECK(status(r) == "Waiting for Bob"); r.ports[1].ready = true; CHECK(status(r) == "The match is starting");
    r.phase = 1; CHECK(status(r) == "Picking the stage"); r.strikes = 3; CHECK(status(r) == "Picking the stage, 3 left");
    CHECK(clock(kFirst) == "0:00" && clock(kFirst + 65 * 60) == "1:05");
  }
  {   // cut off from a match that goes on; a contest has no match to start
    Room r; r.phase = 2;
    CHECK(status(r) == "The match is starting");
    r.lost = true; CHECK(status(r) == "Reconnecting to the match");
    r.lost = false; r.special = 15; CHECK(status(r) == "A Stadium contest is on");
    // and once its state is known, that
    r.contest.on = true; CHECK(status(r) == "The contest is being set up" && contest_title(r.contest) == "Choosing the events");
    r.contest.rows.resize(2); r.contest.rows[0].who.name = "Ann"; r.contest.rows[0].who.port = 2; r.contest.rows[1].who.name = "Bob";
    r.contest.event = "Tennis"; r.contest.state = 4; r.contest.who = 2; CHECK(status(r) == "Ann's turn" && contest_title(r.contest) == "Tennis");
    r.contest.who = -1; CHECK(status(r) == "The next turn is coming");
    r.contest.state = 5; r.on_results = true; CHECK(status(r) == "Everyone is playing");
    r.contest.state = 7; r.contest.who = 0; CHECK(contest_title(r.contest) == "Bob wins"); r.contest.who = -1; CHECK(contest_title(r.contest) == "The contest is over");
    r.lost = true; r.on_results = false; CHECK(status(r) == "Reconnecting to the match");
  }
  std::printf(bad ? "%d failed\n" : "spectate: all good\n", bad);
  return bad != 0;
}
