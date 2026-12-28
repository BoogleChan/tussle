// Offline test of Ironman's lines picked by their players (runtime/online/lobby_picks, lobby_iron): several games over an
// in-memory hub that reads every message: while lines are picked nobody is sent one that isn't theirs or a teammate's but the
// room's owner, who gets it once it is confirmed; then the run starts with what was picked, whoever comes, goes or takes over.
// Run (from src/port): g++ -std=c++17 -Ithird_party tests/yougame_online/lobby_picks_test.cpp runtime/online/lobby_{picks,state,wire,authority,iron,tour,bracket,session}.cpp -o lobby_picks_test && ./lobby_picks_test
// SPDX-License-Identifier: GPL-2.0-or-later
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <map>
#include <memory>
#include <set>
#include <string>
#include "../../runtime/online/lobby_picks.h"
#include "../../runtime/online/lobby_session.h"

using namespace online::lobby;

static int g_checks = 0;
#define CHECK(x) do { ++g_checks; if (!(x)) { std::printf("FAILED line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)

static uint32_t g_dice = 1;
static uint32_t dice() { g_dice ^= g_dice << 13; g_dice ^= g_dice >> 17; g_dice ^= g_dice << 5; return g_dice; }

struct Hub;
struct Wire : Transport {
  Hub* hub = nullptr;
  std::string id;
  bool up = true;
  std::deque<Event> inbox;
  std::string me() const override { return id; }
  bool send(const std::string& to, const json& d) override;
  bool poll(Event& out) override {
    if (inbox.empty()) return false;
    out = std::move(inbox.front());
    inbox.pop_front();
    return true;
  }
  bool open() const override { return up; }
};
struct Sent { std::string from, to; json d; };
struct Hub {
  std::map<std::string, std::unique_ptr<Wire>> games;
  std::vector<Sent> log;
  void deliver(const std::string& from, const std::string& to, const json& d) {
    CHECK(json({{"t", "msg"}, {"from", from}, {"d", d}}).dump().size() <= wire::kFrameMax);
    log.push_back({from, to, json::parse(d.dump())});
    for (auto& [id, g] : games)
      if (id != from && g->up && (to.empty() || to == id)) g->inbox.push_back({Transport::Event::Message, from, log.back().d});
  }
};
bool Wire::send(const std::string& to, const json& d) {
  if (up) hub->deliver(id, to, d);
  return up;
}

// One PC, as lobby_service runs it.
struct Game {
  std::unique_ptr<Session> s;
  picks::Picks p;
  std::string owner;
  const Room* room() const {
    if (!s->has_state()) return nullptr;
    const Player* q = s->state().player(s->me());
    return q && q->room >= 0 ? s->state().room(q->room) : nullptr;
  }
  void step(uint64_t now) {
    s->pump(now);
    if (!s->has_state()) return;
    const Room* r = room();
    p.follow(r, s->me(), s->state().owner != owner);
    owner = s->state().owner;
    Session::Note n;
    while (s->take_note(n)) if (n.op == "ironPicks") p.got(r, s->me(), n.from, n.d);
    std::vector<json> out;
    p.step(r, s->me(), now, [&](const std::string& as, json f) { f["room"] = r->id; if (!as.empty()) f["as"] = as; out.push_back(f); },
           [&](const std::string& m, const json& f) { s->tell(m, "ironPicks", f); });
    for (json& f : out) s->send("ironLine", f);
  }
  Iron sees() const {   // what its select is given
    Iron n = room()->iron;
    picks::hide(&n, room()->rules.iron_hidden);
    p.show(*room(), s->me(), &n);
    return n;
  }
};
struct World {
  Hub hub;
  std::map<std::string, Game> pc;
  uint64_t now = 0;
  std::string last;
  void run(int steps = 8) {
    for (int k = 0; k < steps; ++k) { now += 16; for (auto& e : pc) if (hub.games[e.first]->up) e.second.step(now); }
  }
  Transport& wire(const std::string& id) {
    auto w = std::make_unique<Wire>();
    w->hub = &hub; w->id = id;
    Transport& t = *w;
    hub.games[id] = std::move(w);
    return t;
  }
  void create(const std::string& id, const Rules& r) {
    pc[id].s = Session::create(wire(id), "ABC234", id, 16, dice);
    pc[id].s->send("createRoom", {{"name", "i"}, {"rules", rules_json(r)}});
    run();
  }
  void join(const std::string& id) {
    pc[id].s = Session::join(wire(id), id, dice);
    run();
    pc[id].s->send("joinRoom", {{"room", 1}});
    run();
  }
  void drop(const std::string& id) {
    hub.games[id]->up = false;
    for (auto& [other, g] : hub.games) if (other != id && g->up) g->inbox.push_back({Transport::Event::Left, id, json()});
    pc.erase(id);
    run(40);
  }
  void send(const std::string& id, const char* op, json f) { f["room"] = 1; pc[id].s->send(op, f); run(); }
  bool act(const std::string& id, int what, int c = 0) { return pc[machine_of(id)].p.act(id, what, c, dice); }
  const Room& room(const std::string& id = "A") { return *pc[id].room(); }
};
static Rules rules(int count, bool teams = false, bool hidden = false) {
  Rules r;
  r.mode = Mode::Stock; r.stocks = 4; r.ports = 4;
  r.special = Special::Ironman;
  r.iron_pick = true; r.iron_count = count; r.iron_hidden = hidden; r.teams = teams;
  r.editors = r.ports_by = Editors::Anyone;
  return r;
}
static int port_of(const Room& r, const std::string& who) { return room_port(r, who); }
static const IronRow& row(const Iron& n, const Room& r, const std::string& who) { return n.rows[(size_t)port_of(r, who)]; }

// Every message since the last look: who was sent whose picks?
static void nobody_told(World& w, const std::set<std::pair<std::string, std::string>>& may, const std::string& owner) {
  std::map<std::string, std::string> whole;   // the state's pieces hold its JSON in base64: put together again
  wire::Assembler all;
  for (const Sent& m : w.hub.log) {
    const std::string op = wire::op_of(m.d);
    if (op == "ironPicks") {
      CHECK(!m.to.empty() && may.count({m.d["who"].get<std::string>(), m.to}));   // to one game, that of a teammate
      CHECK(machine_of(m.d["who"].get<std::string>()) == m.from);
    } else if (op == "ironLine") {
      CHECK(m.to == owner && m.d.count("line") == (m.d["done"].get<bool>() ? 1u : 0u));
    } else if (op == "state") {
      Lobby l;
      std::string why;
      if (all.add(m.d, &l, &why))
        for (const Room& r : l.rooms)
          if (r.iron.picking) {
            for (const IronRow& x : r.iron.rows) CHECK(x.line.empty());
            for (const Seat& s : r.seats) CHECK(s.character == kNone);
          }
    } else {
      CHECK(m.d.dump().find("\"line\":[") == std::string::npos);
    }
  }
  w.hub.log.clear();
}

static void test_two() {
  World w;
  w.create("A", rules(3));
  CHECK(w.room().iron.picking && w.act("A", picks::Add, 2));   // alone already
  w.join("B");
  w.join("S");   // a third PC, then only watching
  w.send("S", "seat", {{"port", port_of(w.room(), "S")}, {"action", "tab"}});
  const Room r = w.room();
  CHECK(r.iron.picking && r.iron.rows[1].on && !r.iron.rows[2].on && !start_blocker(w.pc["A"].s->state(), r).empty());
  // Theirs to pick, none twice, no more than the line takes; at once on their own PC.
  CHECK(!w.act("A", picks::Add, 2) && !w.act("A", picks::Add, 19) && !w.act("A", picks::Done) && !w.act("A", picks::Add, 26));
  CHECK(w.act("A", picks::Add, 9) && row(w.pc["A"].sees(), r, "A").line == std::vector<int>({2, 9}));
  CHECK(w.act("A", picks::Undo) && w.act("A", picks::Add, 20) && w.act("A", picks::Add, 0) && !w.act("A", picks::Add, 1) && !w.act("A", picks::Fill));
  CHECK(w.act("B", picks::Add, 12));
  w.run();
  nobody_told(w, {}, "A");
  for (const char* at : {"A", "B", "S"}) {
    const Iron n = w.pc[at].sees();
    CHECK(row(n, r, "A").picked == 3 && row(n, r, "B").picked == 1 && !row(n, r, "A").done);
    CHECK(row(n, r, "A").line.size() == (at[0] == 'A' ? 3u : 0u) && row(n, r, "B").line.size() == (at[0] == 'B' ? 1u : 0u));
  }
  // Nobody readies, forfeits or picks otherwise.
  w.send("A", "ready", {{"on", true}});
  w.send("A", "forfeit", json::object());
  w.send("A", "pick", {{"port", 0}, {"char", 2}, {"costume", 0}, {"team", 0}});
  CHECK(w.room().iron.picking && !w.room().seats[0].ready && w.room().seats[0].character == kNone && w.room().iron.end_serial == 0);
  // Confirmed: the owner's game has it, its screen and everybody else's not. Taken back, and confirmed again.
  CHECK(w.act("B", picks::Fill) && w.act("B", picks::Done) && !w.act("B", picks::Add, 3));
  w.run();
  nobody_told(w, {}, "A");
  CHECK(row(w.pc["A"].sees(), w.room(), "B").line.empty() && row(w.pc["A"].sees(), w.room(), "B").done && w.room().iron.picking);
  CHECK(w.act("B", picks::Undo));
  w.run();
  CHECK(!row(w.room().iron, w.room(), "B").done && row(w.room().iron, w.room(), "B").line.empty() && row(w.room().iron, w.room(), "B").picked == 3);
  CHECK(w.act("B", picks::Done) && w.act("A", picks::Done));
  w.run();
  // Dealt as picked, for everybody.
  for (const char* at : {"A", "B", "S"}) {
    const Iron n = w.pc[at].sees();
    CHECK(!n.picking && row(n, w.room(), "A").line == std::vector<int>({2, 20, 0}) && row(n, w.room(), "B").line[0] == 12 && row(n, w.room(), "B").line.size() == 3);
  }
  CHECK(w.room().seats[0].character == 2 && w.room().seats[1].character == 12 && start_blocker(w.pc["A"].s->state(), w.room()).empty());
  CHECK(!w.act("A", picks::Undo) && !w.act("A", picks::Add, 5));
  // Before the first match somebody else comes: picked again until theirs is in, the others' stay confirmed and are hidden.
  w.send("S", "seat", {{"port", 2}, {"action", "take"}});
  CHECK(w.room().iron.picking && w.room().iron.rows[2].on && w.room().iron.rows[0].done && w.pc["S"].sees().rows[0].line.empty());
  CHECK(w.act("S", picks::Fill) && w.act("S", picks::Done));
  w.run();
  CHECK(!w.room().iron.picking && w.pc["B"].sees().rows[0].line == std::vector<int>({2, 20, 0}));
  // Other settings: all over again.
  w.send("A", "rules", {{"rules", rules_json(rules(25))}});
  CHECK(w.room().iron.picking && w.pc["A"].sees().rows[0].line.empty() && w.act("A", picks::Fill));
  w.run();
  CHECK(w.pc["A"].sees().rows[0].line.size() == 25 && w.pc["B"].sees().rows[0].picked == 25 && w.pc["B"].sees().rows[0].line.empty());
}

// Teammates see each other's, the other side doesn't; guests of one PC all of theirs.
static void test_teams_guests() {
  World w;
  w.create("A", rules(4, true, true));
  for (const char* id : {"B", "C", "D"}) w.join(id);
  const auto team = [&](const std::string& id, int t) { w.send(id, "pick", {{"port", port_of(w.room(), id)}, {"char", kNone}, {"costume", 0}, {"team", t}}); };
  team("A", 0); team("B", 0); team("C", 1); team("D", 1);
  CHECK(w.room().seats[(size_t)port_of(w.room(), "D")].team == 1 && w.room().seats[(size_t)port_of(w.room(), "B")].team == 0);
  w.hub.log.clear();
  for (const char* id : {"A", "B", "C", "D"}) { CHECK(w.act(id, picks::Add, id[0] - 'A' + 1) && w.act(id, picks::Fill)); if (id[0] != 'D') CHECK(w.act(id, picks::Done)); }
  w.run();
  nobody_told(w, {{"A", "B"}, {"B", "A"}, {"C", "D"}, {"D", "C"}}, "A");
  const std::string side[2] = {"AB", "CD"};
  for (const char* at : {"A", "B", "C", "D"})
    for (const char* of : {"A", "B", "C", "D"})
      CHECK(row(w.pc[at].sees(), w.room(), of).line.size() == ((side[0].find(at) == side[0].find(of) || (side[0].find(at) == std::string::npos) == (side[0].find(of) == std::string::npos)) ? 4u : 0u));
  // Changing sides: the new teammates see it from then on, the old ones no longer.
  team("D", 0);
  w.run();
  nobody_told(w, {{"A", "B"}, {"B", "A"}, {"A", "D"}, {"B", "D"}, {"D", "A"}, {"D", "B"}}, "A");
  CHECK(row(w.pc["C"].sees(), w.room(), "D").line.empty() && row(w.pc["A"].sees(), w.room(), "D").line.size() == 4 && row(w.pc["D"].sees(), w.room(), "C").line.empty());
  team("D", 1);
  CHECK(w.act("D", picks::Done));
  w.run();
  // Lines hidden: what a PC saw picked stays known to it, the rest is hidden; no message has it.
  CHECK(!w.room().iron.picking && row(w.pc["C"].sees(), w.room(), "C").line.size() == 4 && row(w.pc["C"].sees(), w.room(), "D").line.size() == 4 && row(w.pc["C"].sees(), w.room(), "A").line.size() == 1);
  // Free for all: nobody else's.
  w.send("A", "rules", {{"rules", rules_json(rules(4))}});
  w.hub.log.clear();
  for (const char* id : {"A", "B", "C"}) CHECK(w.act(id, picks::Fill));
  w.run();
  nobody_told(w, {}, "A");
  // A guest on B's PC: both see both, and only they.
  w.drop("D");
  w.pc["B"].s->send("addGuest", {{"n", 2}, {"name", "Guest"}, {"color", kNoColor}, {"char", kNone}, {"costume", 0}});
  w.run();
  const std::string g = guest_id("B", 2);
  w.send("B", "joinRoom", {{"room", 1}, {"as", g}});
  if (port_of(w.room(), g) < 0) w.send("B", "seat", {{"port", 3}, {"action", "take"}, {"as", g}});
  CHECK(port_of(w.room(), g) >= 0 && w.room().iron.rows[(size_t)port_of(w.room(), g)].on);
  CHECK(w.act(g, picks::Fill) && w.act(g, picks::Done));
  w.run();
  nobody_told(w, {}, "A");
  CHECK(row(w.pc["B"].sees(), w.room(), g).line.size() == 4 && row(w.pc["B"].sees(), w.room(), "B").line.size() == 4 && row(w.pc["A"].sees(), w.room(), g).line.empty());
  for (const char* id : {"A", "B", "C"}) CHECK(w.act(id, picks::Done));
  w.run();
  CHECK(!w.room().iron.picking);
}

// The lobby's owner goes: while the lines are picked, and after they were dealt hidden.
static void test_take_over() {
  World w;
  w.create("A", rules(5, false, true));
  w.join("B"); w.join("C");
  CHECK(w.act("B", picks::Fill) && w.act("B", picks::Done) && w.act("C", picks::Add, 7));
  w.run();
  const std::vector<int> b = w.pc["B"].sees().rows[1].line;
  w.drop("A");
  CHECK(w.pc["B"].s->owner() && w.room("B").iron.picking);
  CHECK(row(w.room("B").iron, w.room("B"), "B").line == b && row(w.room("B").iron, w.room("B"), "C").picked == 1);
  CHECK(w.act("C", picks::Fill) && w.act("C", picks::Done));
  w.run(100);
  CHECK(!w.room("B").iron.picking && row(w.room("B").iron, w.room("B"), "B").line == b);
  w.join("D");
  CHECK(w.act("D", picks::Fill) && w.act("D", picks::Done));
  w.run();
  const std::vector<int> c = row(w.pc["C"].sees(), w.room("C"), "C").line, d = row(w.pc["D"].sees(), w.room("D"), "D").line;
  CHECK(!w.room("C").iron.picking && c.size() == 5 && row(w.pc["C"].sees(), w.room("C"), "D").line.size() == 1);
  w.drop("B");   // C owns it now, and was never told D's: D's game says
  w.run(100);
  CHECK(w.pc["C"].s->owner() && row(w.room("C").iron, w.room("C"), "C").line == c && row(w.room("C").iron, w.room("C"), "D").line == d);
}

// What the owner is told may be anything: only a whole line of fighters there are, of the player's own, is taken.
static void test_bad() {
  World w;
  w.create("A", rules(3));
  w.join("B");
  const auto line = [&](json f) { const uint64_t rev = w.pc["A"].s->state().rev; f["room"] = 1; w.pc["B"].s->send("ironLine", f); w.pc["A"].s->pump(w.now += 1); return w.pc["A"].s->state().rev != rev; };
  const int run = w.room().iron.serial;
  CHECK(!line({{"run", run}, {"n", 3}, {"done", true}}) && !line({{"run", run}, {"n", 3}, {"done", true}, {"line", {1, 1, 2}}}));
  CHECK(!line({{"run", run}, {"n", 3}, {"done", true}, {"line", {1, 19, 2}}}) && !line({{"run", run}, {"n", 3}, {"done", true}, {"line", {1, "x", 2}}}));
  CHECK(!line({{"run", run}, {"n", 4}, {"done", false}}) && !line({{"run", run}, {"n", -1}, {"done", false}}) && !line({{"run", run + 1}, {"n", 2}, {"done", false}}));
  CHECK(!line({{"run", run}, {"n", 2}, {"done", true}, {"line", {1, 2}}}) && !line({{"n", 2}}) && !line({{"run", "x"}, {"n", 2}, {"done", false}}));
  CHECK(line({{"run", run}, {"n", 2}, {"done", false}}));
  // B's own game says otherwise (nothing picked), and has the last word.
  w.run(200);
  CHECK(w.room().iron.rows[1].picked == 0);
  // A note about somebody else's line, or from somebody else.
  picks::Picks p;
  Room r = w.room();
  r.rules.teams = true;
  r.seats[0].team = r.seats[1].team = 0;
  p.follow(&r, "A");
  p.got(&r, "A", "C", {{"who", "B"}, {"run", run}, {"line", {1, 2}}});
  Iron n = r.iron;
  p.show(r, "A", &n);
  CHECK(n.rows[1].line.empty());
  p.got(&r, "A", "B", {{"who", "B"}, {"run", run}, {"line", {1, 2}}});
  p.show(r, "A", &n);
  CHECK(n.rows[1].line.size() == 2);
  r.seats[1].team = 1;
  n = r.iron;
  p.show(r, "A", &n);
  CHECK(n.rows[1].line.empty());
}

// Anything at all: whoever comes, goes, sits out, changes sides or settings, every line that is dealt is the one picked.
static void test_any() {
  int dealt = 0;
  for (uint32_t seed = 1; seed <= 60; ++seed) {
    g_dice = seed * 104729;
    World w;
    w.create("A", rules(1 + (int)(seed % 6), seed % 2, seed % 3 == 0));
    for (const char* id : {"B", "C", "D"}) w.join(id);
    bool was = true;
    for (int k = 0; k < 160; ++k) {
      std::vector<std::string> ids;
      for (auto& e : w.pc) ids.push_back(e.first);
      const std::string id = ids[dice() % ids.size()];
      const Room* r = w.pc[id].room();
      const int what = (int)(dice() % 40), port = r ? port_of(*r, id) : -1;
      if (!r) w.send(id, "joinRoom", json::object());
      else if (what < 14) w.act(id, picks::Add, (int)(dice() % 26));
      else if (what < 17) w.act(id, picks::Undo);
      else if (what < 22) w.act(id, picks::Fill);
      else if (what < 33) w.act(id, picks::Done);
      else if (what == 33 && port >= 0) w.send(id, "seat", {{"port", port}, {"action", "tab"}});
      else if (what == 34) w.send(id, "seat", {{"port", (int)(dice() % 4)}, {"action", "take"}});
      else if (what == 35 && port >= 0 && r->seats[(size_t)port].kind == SeatKind::Human) w.send(id, "pick", {{"port", port}, {"char", r->seats[(size_t)port].character}, {"costume", 0}, {"team", (int)(dice() % 2)}});
      else if (what == 36 && dice() % 4 == 0) { Rules n = r->rules; n.iron_count = 1 + (int)(dice() % 25); w.send(id, "rules", {{"rules", rules_json(n)}}); }
      else if (what == 37 && dice() % 12 == 0 && ids.size() > 2) w.drop(id);
      else if (what == 38) w.send(id, "leaveRoom", json::object());
      w.run(1 + (int)(dice() % 4));
      // Settled: every PC's own lines are the owner's, once dealt.
      if (k % 8) continue;
      w.run(80);
      std::string owner;
      for (auto& e : w.pc) if (e.second.s->owner()) owner = e.first;
      const Room* o = w.pc[owner].s->state().rooms.empty() ? nullptr : &w.pc[owner].s->state().rooms[0];
      if (!o) break;
      if (was && !o->iron.picking) ++dealt;
      was = o->iron.picking;
      for (auto& e : w.pc) {
        const Room* q = e.second.room();
        if (!q || port_of(*q, e.first) < 0) continue;
        const IronRow& mine = row(e.second.sees(), *q, e.first);
        const IronRow& real = row(o->iron, *o, e.first);
        if (!mine.on) continue;
        CHECK(mine.picked == real.picked || !o->iron.picking);
        CHECK(mine.done == real.done || !o->iron.picking);
        if (!o->iron.picking) CHECK(mine.line == real.line && (int)real.line.size() == o->rules.iron_count);
      }
    }
  }
  CHECK(dealt > 60);
  std::printf("lines dealt %d times\n", dealt);
}

int main() {
  test_two();
  test_teams_guests();
  test_take_over();
  test_bad();
  test_any();
  std::printf("lobby_picks_test: %d checks passed\n", g_checks);
}
