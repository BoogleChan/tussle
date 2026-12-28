// How a room's Stadium contest goes, told by a PC in it to those who watch (lobby_service.cpp contest_step), over an in-memory hub.
// Run (from src/port): as lobby_service_test.cpp's line, with this file and without runtime/online/lobby_service.cpp, which it includes.
// SPDX-License-Identifier: GPL-2.0-or-later
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <map>
#include <memory>
#include <string>
#include "../../runtime/online/lobby_service.cpp"

namespace online::yg::ticket {
Ticket request(const Search&) { Ticket t; t.error = "offline"; return t; }   // the test never asks YouGame
}
using namespace online::lobby;
using service::Contest;

static int g_checks = 0;
#define CHECK(x) do { ++g_checks; if (!(x)) { std::printf("FAILED line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)

// Messages travel as text, as over YouGame, and each frame is checked against the 1,024-byte limit.
struct Hub;
struct Fake : Transport {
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
struct Hub {
  std::map<std::string, std::unique_ptr<Fake>> games;
  size_t frames = 0, biggest = 0;
  Fake& add(const std::string& id) {
    auto f = std::make_unique<Fake>();
    f->hub = this;
    f->id = id;
    Fake& ref = *f;
    games[id] = std::move(f);
    return ref;
  }
  void deliver(const std::string& from, const std::string& to, const json& d) {
    const json frame = {{"t", "msg"}, {"from", from}, {"d", d}};
    const std::string text = frame.dump();
    ++frames;
    biggest = std::max(biggest, text.size());
    CHECK(text.size() <= wire::kFrameMax);
    const json back = json::parse(text);
    for (auto& [id, g] : games) {
      if (id == from || !g->up || (!to.empty() && to != id)) continue;
      g->inbox.push_back({Transport::Event::Message, from, back["d"]});
    }
  }
  void drop(const std::string& id) {
    games[id]->up = false;
    for (auto& [other, g] : games)
      if (other != id && g->up) g->inbox.push_back({Transport::Event::Left, id, json()});
  }
};
bool Fake::send(const std::string& to, const json& d) {
  if (!up) return false;
  hub->deliver(id, to, d);
  return true;
}

static uint32_t g_seed = 99;
static std::function<uint32_t()> seeds() { return [] { return g_seed++; }; }

struct Game {
  Fake* t = nullptr;
  std::unique_ptr<Session> s;
};

static uint64_t g_now = 1000;
static void pump(std::vector<Game*> games, int rounds = 8) {
  for (int i = 0; i < rounds; ++i) {
    g_now += 100;
    for (Game* g : games) if (g->t->up) g->s->pump(g_now);
  }
}
static std::string state_text(const Game& g) { return lobby_json(g.s->state()).dump(); }


struct Pc : Game {
  service::ContestSaid said;
  service::View v;
  Contest mine;      // what its own game tells
};
static size_t g_sent = 0;
// Every game once, as run() does: the notes that came, then the step.
static void turn(std::vector<Pc*> all, uint64_t pass = 100) {
  g_now += pass;
  for (Pc* p : all) {
    if (!p->t->up) continue;
    p->s->pump(g_now);
    std::vector<Session::Note> notes;
    Session::Note n;
    while (p->s->take_note(n)) notes.push_back(n);
    const Player* q = p->s->state().player(p->s->me());
    const Room* room = q ? p->s->state().room(q->room) : nullptr;
    service::tell_contest(p->mine);
    p->v = service::View();
    const size_t before = p->t->hub->frames;
    service::contest_step(p->said, *p->s, room, p->s->me(), g_now, notes, p->v);
    g_sent += p->t->hub->frames - before;
  }
}

int main() {
  {   // the note's text: as long as it gets it fits a frame; anything odd is no contest
    Contest c, d;
    c.on = true; c.state = 7; c.who = 3; c.round = c.rounds = 99; c.tries = 3; c.vote = true; c.event = std::string(31, 'W');
    for (auto& r : c.row) { r.character = 32; r.costume = 255; r.points = 9999; r.score = std::string(23, 'W'); }
    json j = json::parse(service::contest_json(c).dump());
    CHECK(service::contest_from(j, d) && d.on && d.who == 3 && d.event == c.event && d.row[3].score == c.row[3].score && d.row[2].points == 9999);
    CHECK(j.dump().size() < 700);
    for (const auto& bad : std::vector<std::pair<const char*, json>>{{"state", 8}, {"who", 4}, {"who", "x"}, {"round", -1}, {"vote", 1}, {"event", std::string(32, 'W')},
             {"event", "a\nb"}, {"points", json::array({1, 2, 3})}, {"chars", json::array({1, 2, 3, 99})}, {"scores", json::array({1, 2, 3, 4})}, {"tries", 1e300}}) {
      json k = j; k[bad.first] = bad.second; CHECK(!service::contest_from(k, d));
      k.erase(bad.first); CHECK(!service::contest_from(k, d));
    }
    CHECK(!service::contest_from(json(), d) && !service::contest_from(json::array(), d));
  }
  Hub hub;
  Pc a, b, c, x;
  a.t = &hub.add("conn-a"); b.t = &hub.add("conn-b"); c.t = &hub.add("conn-c"); x.t = &hub.add("conn-x");
  a.s = Session::create(*a.t, "QWERTY", "Ann", 8, seeds());
  b.s = Session::join(*b.t, "Bob", seeds());
  c.s = Session::join(*c.t, "Cid", seeds());
  x.s = Session::join(*x.t, "Xia", seeds());
  pump({&a, &b, &c, &x});
  Rules rules;
  rules.special = Special::Stadium;
  a.s->send("createRoom", {{"name", "R"}, {"rules", rules_json(rules)}});
  pump({&a, &b, &c, &x});
  const int room = a.s->state().rooms.front().id;
  b.s->send("joinRoom", {{"room", room}});
  pump({&a, &b, &c, &x});
  c.s->send("joinRoom", {{"room", room}, {"watch", true}});
  pump({&a, &b, &c, &x});
  CHECK(c.s->state().player("conn-c")->room == room);
  if (c.s->state().port_of("conn-c") >= 0) { c.s->send("seat", {{"room", room}, {"port", c.s->state().port_of("conn-c")}, {"action", "out"}}); pump({&a, &b, &c, &x}); }
  a.s->send("pick", {{"room", room}, {"port", 0}, {"char", 2}, {"costume", 1}, {"team", 0}});
  b.s->send("pick", {{"room", room}, {"port", 1}, {"char", 9}, {"costume", 0}, {"team", 0}});
  pump({&a, &b, &c, &x});
  for (Pc* p : {&a, &b}) p->s->send("ready", {{"room", room}, {"on", true}});
  pump({&a, &b, &c, &x});
  a.s->send("start", {{"room", room}});
  pump({&a, &b, &c, &x});
  if (a.s->state().room(room)->phase == Phase::StageSelect) { a.s->send("stage", {{"room", room}, {"stage", 31}}); pump({&a, &b, &c, &x}); }
  const Room* r = a.s->state().room(room);
  std::printf("phase %d, blocker %s, C on port %d\n", (int)r->phase, service::view_of(a.s->state(), "conn-a").blocker.c_str(), a.s->state().port_of("conn-c"));
  CHECK(r->phase == Phase::Match && !r->setup.match_id.empty() && service::match_machines(r->setup).size() == 2);

  const std::vector<Pc*> all{&a, &b, &c, &x};
  Contest now;
  now.on = true; now.state = 4; now.who = 1; now.round = 1; now.rounds = 5; now.event = "Home-Run Contest";
  now.row[0].character = 2; now.row[1].character = 9; now.row[0].score = "1187.4 ft"; now.row[1].points = 2;
  a.mine = b.mine = now;
  hub.frames = 0; g_sent = 0;
  for (int i = 0; i < 20; ++i) turn(all);
  CHECK(c.v.contest.on && c.v.contest.who == 1 && c.v.contest.event == "Home-Run Contest" && c.v.contest.row[0].score == "1187.4 ft" && c.v.contest.row[1].points == 2);
  CHECK(c.v.contest.row[0].name == "Ann" && c.v.contest.row[1].name == "Bob" && c.v.contest.row[2].name.empty());
  CHECK(!x.v.contest.on);                       // in the lobby, not the room
  CHECK(g_sent == 1);                           // once, from one PC, to one
  a.mine.state = b.mine.state = 6;
  turn(all); turn(all); CHECK(c.v.contest.state == 6 && g_sent == 2);
  for (int i = 0; i < 60; ++i) turn(all);
  CHECK(g_sent >= 3 && g_sent <= 4);            // again every 5 s
  // Somebody not in the match has nothing to say about it.
  json lie = service::contest_json(now);
  lie["room"] = room; lie["match"] = r->setup.match_id; lie["state"] = 1;
  x.s->tell("conn-c", "contest", lie);
  turn(all); turn(all); CHECK(c.v.contest.state == 6);
  // The one who tells leaves: the other goes on.
  hub.drop("conn-a"); a.t->up = false;
  b.mine.state = 7; b.mine.who = 1;
  for (int i = 0; i < 40; ++i) turn(all);
  CHECK(c.v.contest.on && c.v.contest.state == 7 && c.v.contest.who == 1);
  std::printf("lobby_contest_test: %d checks passed\n", g_checks);
  return 0;
}
