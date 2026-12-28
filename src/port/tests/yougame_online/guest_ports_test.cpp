// Guests taking ports on the lobby room's select (app/source/guest_ports.h).
// Run (from src/port): g++ -std=c++17 tests/yougame_online/guest_ports_test.cpp -static -o guest_ports_test
// SPDX-License-Identifier: GPL-2.0-or-later
#include <cstdio>
#include <cstdlib>
#include <random>
#include "../../app/source/guest_ports.h"
using namespace source_port;
using G = GuestPorts;
static int g_checks = 0;
#define CHECK(x) do { ++g_checks; if (!(x)) { std::printf("FAILED line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)

// A room that seats who asks, `lag` frames later, as the lobby's host does.
struct Room {
  G g;
  G::Sees s;
  int owner[4] = {0, -1, -1, -1};   // the controller on each port; 9 somebody else
  std::vector<int> line;
  struct Ask { int at, k, port; };
  std::vector<Ask> asks;
  int now = 0, lag = 5, full = 0, max_ports = 4;
  Room() { s.on = true; s.main = 0; s.plugged[0] = true; }
  std::vector<G::Act> tick(int k = -1, uint16_t press = 0) {
    for (auto& h : s.held) h = 0;
    if (k >= 0) s.held[k] = press;
    ++now;
    for (size_t i = 0; i < asks.size();) {
      if (asks[i].at > now) { ++i; continue; }
      const Ask a = asks[i];
      asks.erase(asks.begin() + (long)i);
      int p = a.port >= 0 && owner[a.port] < 0 ? a.port : -1;
      for (int q = 0; q < max_ports && p < 0; ++q) if (owner[q] < 0) p = q;
      if (p >= 0 && line.empty()) owner[p] = a.k; else line.push_back(a.k);
    }
    for (int q = 0; q < max_ports && !line.empty(); ++q) if (owner[q] < 0) { owner[q] = line.front(); line.erase(line.begin()); }
    s.members = 1;
    for (int c = 0; c < 4; ++c) {
      s.port[c] = -1; s.line[c] = 0;
      for (int q = 0; q < 4; ++q) if (owner[q] == c) s.port[c] = q;
      for (size_t i = 0; i < line.size(); ++i) if (line[i] == c) s.line[c] = (int)i + 1;
      s.guest[c] = c && (s.port[c] >= 0 || s.line[c]) ? c + 1 : 0;
      s.members += s.guest[c] != 0;
    }
    s.waiting = (int)line.size();
    for (int q = 0; q < 4; ++q) s.free[q] = q < max_ports && owner[q] < 0;
    const auto out = g.step(s);
    for (const G::Act& a : out) {
      if (a.kind == G::Act::Add) asks.push_back({now + lag, a.controller, a.port});
      if (a.kind == G::Act::Full) ++full;
      if (a.kind == G::Act::Remove) {
        for (int& q : owner) if (q == a.controller) q = -1;
        for (size_t i = 0; i < line.size(); ++i) if (line[i] == a.controller) { line.erase(line.begin() + (long)i); break; }
      }
    }
    return out;
  }
  void run(int n) { while (n--) tick(); }
};

int main() {
  {   // choose, move over a taken port, take
    Room r;
    r.tick();
    CHECK(r.g.spare == 0);
    r.s.plugged[1] = true;
    r.tick();
    CHECK(r.g.spare == 1 && r.g.looks[1] < 0);
    r.owner[2] = 9;
    r.tick();
    r.tick(1, G::kStart);
    CHECK(r.g.looks[1] == 1 && r.g.name[1] == "Guest 1");
    r.tick(1, G::kStart);              // still held: not a second press
    CHECK(r.g.looks[1] == 1);
    r.tick(1, G::kRight);
    CHECK(r.g.looks[1] == 3);          // over port 3, taken
    r.tick(); r.tick(1, G::kRight);
    CHECK(r.g.looks[1] == 1);
    r.tick(); r.tick(1, G::kLeft);
    CHECK(r.g.looks[1] == 3);
    r.tick(); r.tick(1, G::kB);
    CHECK(r.g.looks[1] < 0);
    r.tick(); r.tick(1, G::kStart); r.tick();
    const auto a = r.tick(1, G::kA);
    CHECK(a.size() == 1 && a[0].kind == G::Act::Add && a[0].port == 1 && r.g.quiet(1));
    r.tick(1, G::kA);
    CHECK(r.g.quiet(1));
    r.run(10);
    CHECK(!r.g.quiet(1) && r.owner[1] == 1 && r.g.spare == 0 && r.g.said.empty());
  }
  {   // two on one port: the first takes it, the other moves on; the last port gone: into the line
    Room r;
    for (int k = 1; k < 4; ++k) r.s.plugged[k] = true;
    r.owner[3] = 9;
    r.tick();
    r.tick(1, G::kStart); r.tick(2, G::kStart); r.tick(3, G::kStart);
    CHECK(r.g.looks[1] == 1 && r.g.looks[2] == 1 && r.g.looks[3] == 1 && r.g.spare == 3);
    CHECK(r.g.name[1] == "Guest 1" && r.g.name[2] == "Guest 2" && r.g.name[3] == "Guest 3");
    r.tick(2, G::kA);
    CHECK(r.g.looks[2] < 0);
    r.tick();
    CHECK(r.g.looks[1] == 2 && r.g.looks[3] == 2);
    r.tick(3, G::kA);
    r.run(20);
    CHECK(r.owner[1] == 2 && r.owner[2] == 3 && r.line.size() == 1 && r.line[0] == 1);
    CHECK(r.g.said.size() == 1 && r.g.said[0].a == "Guest 1 added to the queue" && r.g.said[0].b == "1st in line");
    r.tick(1, G::kStart);
    CHECK(r.g.said.size() == 2);   // again
    r.g.shown(); r.g.shown();
    r.owner[3] = -1;
    r.run(3);
    CHECK(r.owner[3] == 1 && r.g.said.size() == 1 && r.g.said[0].a == "Guest 1 is in" && r.g.said[0].b == "Port 4");
  }
  {   // every port taken: straight into the line; B leaves it; unplugging leaves it
    Room r;
    r.s.plugged[1] = r.s.plugged[2] = true;
    r.s.name[2] = "Kid";
    for (int p = 1; p < 4; ++p) r.owner[p] = 9;
    r.tick();
    r.tick(2, G::kStart);
    r.run(10);
    CHECK(r.line.size() == 1 && r.g.said.front().a == "Kid added to the queue");
    r.g.shown();
    r.tick(1, G::kStart);
    r.run(10);
    CHECK(r.line.size() == 2 && r.g.said.front().b == "2nd in line");
    r.g.shown();
    r.tick(2, G::kB);
    CHECK(r.line.size() == 1 && r.g.said.back().a == "Kid left the queue");
    r.run(5);
    CHECK(r.g.said.size() == 1);
    r.s.plugged[1] = false;
    r.run(40);
    CHECK(r.line.empty());
  }
  {   // the group is full; off the select everything shuts
    Room r;
    for (int k = 1; k < 4; ++k) r.s.plugged[k] = true;
    r.tick();
    r.tick(1, G::kStart);
    CHECK(r.g.looks[1] == 1);
    r.s.on = false;
    r.tick();
    CHECK(r.g.looks[1] < 0 && r.g.spare == 0);
    G g;
    G::Sees s = r.s;
    s.on = true; s.members = 4; s.held[1] = 0;
    g.step(s);
    s.held[1] = G::kStart;
    const auto a = g.step(s);
    CHECK(a.size() == 1 && a[0].kind == G::Act::Full && g.looks[1] < 0);
  }
  {   // random presses, plugs and players coming and going: nobody on two ports, nobody looks at a taken port for long
    std::mt19937 rnd(7);
    Room r;
    for (int i = 0; i < 200000; ++i) {
      static const uint16_t keys[] = {G::kLeft, G::kRight, G::kA, G::kB, G::kStart, G::kStart, 0, 0};
      const int k = (int)(rnd() % 4);
      if (rnd() % 300 == 0 && k) r.s.plugged[k] = !r.s.plugged[k];
      if (rnd() % 150 == 0) { int& o = r.owner[1 + rnd() % 3]; if (o < 0) o = 9; else if (o == 9) o = -1; }
      if (rnd() % 400 == 0) { for (int& o : r.owner) if (o == k && k) o = -1; }
      r.tick(k, keys[rnd() % 8]);
      for (int c = 1; c < 4; ++c) {
        int n = 0;
        for (int o : r.owner) n += o == c;
        for (int o : r.line) n += o == c;
        CHECK(n <= 1);
        if (r.g.looks[c] >= 0) CHECK(r.s.free[r.g.looks[c]] && !r.s.guest[c] && r.s.plugged[c]);
      }
      if (r.g.said.size() > 3) r.g.shown();
    }
  }
  {
    QueueNotice q;
    int n = 0;
    while (!q.step(false)) { ++n; CHECK(q.open() >= 0 && q.open() <= 10); }
    CHECK(n == 169);
    n = 0;
    while (!q.step(true)) ++n;
    CHECK(n < 75);
    n = 0;
    while (!q.step(true, true)) ++n;   // an invitation stands twice as long, whatever waits
    CHECK(n == 319);
  }
  {   // invitations: each told once while it stands
    InviteNews i;
    const InviteNews::One group{"k", "Kim", ""}, room{"k", "Kim", "Room 2"};
    CHECK(i.step({}).empty());
    auto s = i.step({group});
    CHECK(s.size() == 1 && s[0].a == "Kim invites you to their group" && s[0].long_);
    CHECK(i.step({group}).empty());
    s = i.step({group, room});
    CHECK(s.size() == 1 && s[0].a == "Kim invites you to Room 2");
    CHECK(i.step({}).empty());
    CHECK(i.step({room}).size() == 1);   // taken back and asked again
    G g;
    g.notify(s[0].a, s[0].b);
    CHECK(g.said.size() == 1);
    g.shown();
    CHECK(g.said.empty());
  }
  std::printf("guest_ports_test: %d checks passed\n", g_checks);
}
