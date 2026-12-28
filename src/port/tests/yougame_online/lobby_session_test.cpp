// Offline test of the lobby sessions (runtime/online/lobby_session): several games in one lobby over an
// in-memory hub, as they'd be over a YouGame room: joining, requests and refusals, a race for the stage,
// the owner dropping out and the next player taking over, a forged state ignored.
// Run (from src/port): g++ -std=c++17 -Ithird_party tests/yougame_online/lobby_session_test.cpp runtime/online/lobby_state.cpp runtime/online/lobby_wire.cpp runtime/online/lobby_authority.cpp runtime/online/lobby_iron.cpp runtime/online/lobby_tour.cpp runtime/online/lobby_bracket.cpp runtime/online/lobby_session.cpp -o lobby_session_test && ./lobby_session_test
// SPDX-License-Identifier: GPL-2.0-or-later
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <map>
#include <memory>
#include <string>
#include "../../runtime/online/lobby_session.h"

using namespace online::lobby;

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

// Opening the player's own code again (join_or_create): made when nobody answers, joined when it is up.
static void test_own_code() {
  Hub hub;
  Game a, b, a2;
  a.t = &hub.add("conn-a");
  b.t = &hub.add("conn-b");
  bool created = false;
  int64_t now = 0;
  a.s = Session::join_or_create(*a.t, "QWERTY", "Alice", 8, seeds(), false, [&] { return now += 16; }, &created);
  CHECK(created && a.s->owner() && now >= 1500 && now < 1600);
  b.s = Session::join(*b.t, "Bob", seeds());
  pump({&a, &b});
  hub.drop("conn-a");   // she leaves; Bob stays and holds the lobby
  pump({&b});
  CHECK(b.s->owner());
  a2.t = &hub.add("conn-a2");
  now = 0;
  a2.s = Session::join_or_create(*a2.t, "QWERTY", "Alice", 8, seeds(), true, [&] { b.s->pump((uint64_t)(100000 + now)); return now += 16; }, &created);
  CHECK(!created && !a2.s->owner() && now < 200);
  pump({&b, &a2});
  CHECK(a2.s->state().players.size() == 2 && a2.s->state().owner == "conn-b" && state_text(a2) == state_text(b));
  // A seat is held but nobody answers (a dropped player's): made after the longer wait. Cancelled: no hang.
  Hub empty;
  Game c;
  c.t = &empty.add("conn-c");
  now = 0;
  c.s = Session::join_or_create(*c.t, "QWERTY", "Cid", 8, seeds(), true, [&] { return now += 16; }, &created);
  CHECK(created && c.s->owner() && now >= 5000);
  c.s = Session::join_or_create(*c.t, "QWERTY", "Cid", 8, seeds(), true, [] { return (int64_t)-1; }, &created);
  CHECK(c.s != nullptr);
}

int main() {
  test_own_code();
  Hub hub;
  Game a, b, c;
  a.t = &hub.add("conn-a");
  b.t = &hub.add("conn-b");
  c.t = &hub.add("conn-c");
  a.s = Session::create(*a.t, "QWERTY", "Alice", 8, seeds());
  CHECK(a.s->owner() && a.s->has_state());
  b.s = Session::join(*b.t, "Bob", seeds());
  pump({&a, &b});
  c.s = Session::join(*c.t, "Cid", seeds());
  pump({&a, &b, &c});
  for (Game* g : {&a, &b, &c}) {
    CHECK(g->s->has_state());
    CHECK(g->s->state().players.size() == 3);
    CHECK(g->s->state().owner == "conn-a");
    CHECK(state_text(*g) == state_text(a));
  }
  CHECK(!b.s->owner() && !c.s->owner());

  // A room: Bob makes it, Cid joins, Alice joins.
  Rules rules;
  rules.mode = Mode::Stock;
  rules.stocks = 4;
  rules.time_minutes = 8;
  b.s->send("createRoom", {{"name", "Bob's room"}, {"rules", rules_json(rules)}});
  pump({&a, &b, &c});
  CHECK(b.s->state().rooms.size() == 1);
  const int room = b.s->state().rooms[0].id;
  c.s->send("joinRoom", {{"room", room}});
  a.s->send("joinRoom", {{"room", room}});   // the owner's own request, decided at once: before Cid's arrives
  pump({&a, &b, &c});
  CHECK(c.s->state().port_of("conn-b") == 0 && c.s->state().port_of("conn-a") == 1 && c.s->state().port_of("conn-c") == 2);

  // Notes between the games: each kind reaches every other game as it was sent, and is no request to the owner.
  {
    const uint64_t rev = a.s->rev();
    for (const char* op : wire::kNotes) c.s->tell_all(op, {{"match", "m"}, {"lan", "10.0.0.5:1"}});
    pump({&a, &b, &c});
    for (Game* g : {&a, &b}) {
      Session::Note n;
      for (const char* op : wire::kNotes) CHECK(g->s->take_note(n) && n.op == op && n.from == "conn-c" && n.d["lan"] == "10.0.0.5:1");
      CHECK(!g->s->take_note(n));
    }
    Refusal none;
    CHECK(!c.s->take_refusal(none) && a.s->rev() == rev);
  }

  // A refusal comes back to its sender with its number, and only to its sender.
  const uint32_t req = c.s->send("pick", {{"room", room}, {"port", 0}, {"char", 1}, {"costume", 0}, {"team", 0}});
  pump({&a, &b, &c});
  Refusal r;
  CHECK(c.s->take_refusal(r) && r.req == req && r.why == "not your port");
  CHECK(!c.s->take_refusal(r) && !b.s->take_refusal(r) && !a.s->take_refusal(r));

  for (auto& [g, port, ch] : std::vector<std::tuple<Game*, int, int>>{{&b, 0, 2}, {&a, 1, kRandom}, {&c, 2, 9}})
    g->s->send("pick", {{"room", room}, {"port", port}, {"char", ch}, {"costume", 0}, {"team", 0}});
  pump({&a, &b, &c});
  for (Game* g : {&a, &b, &c}) g->s->send("ready", {{"room", room}, {"on", true}});   // every one ready
  pump({&a, &b, &c});
  CHECK(a.s->state().room(room)->phase == Phase::StageSelect);

  // Both pick a stage before either is decided: the first the owner reads wins, the other is told.
  c.s->send("stage", {{"room", room}, {"stage", 31}});
  b.s->send("stage", {{"room", room}, {"stage", 32}});
  pump({&a, &b, &c});
  CHECK(a.s->state().room(room)->setup.stage == 31);
  CHECK(b.s->take_refusal(r) && r.why == "the stage is already chosen");
  for (Game* g : {&b, &c}) CHECK(setup_json(g->s->state().room(room)->setup) == setup_json(a.s->state().room(room)->setup));
  const Seat drawn = a.s->state().room(room)->setup.seats[1];
  CHECK(drawn.character >= 0 && drawn.character != 19);

  // The owner drops out mid-match: Bob (joined next) takes over from the state he had.
  const uint64_t before = b.s->rev();
  hub.drop("conn-a");
  pump({&b, &c});
  CHECK(b.s->owner() && !c.s->owner());
  CHECK(c.s->state().owner == "conn-b" && c.s->rev() > before);
  CHECK(!c.s->state().player("conn-a") && c.s->state().room(room)->seats[1].kind == SeatKind::Closed);
  CHECK(state_text(b) == state_text(c));
  // The match goes on; its end, reported to the new owner by both games left in it, returns the room to the select
  // (one back alone leaves it waiting).
  const std::string match = c.s->state().room(room)->setup.match_id;
  c.s->send("matchEnd", {{"room", room}, {"match", match}});
  pump({&b, &c});
  CHECK(b.s->state().room(room)->phase == Phase::Match && c.s->state().room(room)->phase == Phase::Match);
  b.s->send("matchEnd", {{"room", room}, {"match", match}});
  pump({&b, &c});
  CHECK(b.s->state().room(room)->phase == Phase::Css && c.s->state().room(room)->phase == Phase::Css);

  // A stranger in the room sends a state claiming Bob owns it: ignored (only the named owner's counts).
  Game x;
  x.t = &hub.add("conn-x");
  Lobby forged = c.s->state();
  forged.rev += 100;
  forged.max_players = 2;
  for (const json& piece : wire::state_pieces(forged)) x.t->send("", piece);
  pump({&b, &c});
  CHECK(c.s->state().max_players == 8 && b.s->owner());

  // Someone joining late gets the whole state; leaving the room and the lobby.
  Game d;
  d.t = &hub.add("conn-d");
  d.s = Session::join(*d.t, "Dee", seeds());
  pump({&b, &c, &d});
  CHECK(d.s->has_state() && state_text(d) == state_text(b) && d.s->state().players.size() == 3);
  hub.drop("conn-c");
  pump({&b, &d});
  CHECK(d.s->state().players.size() == 2 && d.s->state().rooms.size() == 1);
  b.s->send("leaveRoom");
  pump({&b, &d});
  CHECK(d.s->state().rooms.empty());
  // A request before the state arrives is refused at home.
  Game e;
  e.t = &hub.add("conn-e");
  e.s = Session::join(*e.t, "Eve", seeds());
  const uint32_t early = e.s->send("createRoom", {{"name", "x"}, {"rules", rules_json(rules)}});
  CHECK(e.s->take_refusal(r) && r.req == early && r.why == "not in the lobby yet");
  // The transport going away is an error the screen can show.
  e.t->up = false;
  e.s->pump(g_now);
  CHECK(!e.s->error().empty());

  std::printf("lobby_session_test: %d checks passed (%zu frames, the biggest %zu bytes)\n", g_checks, hub.frames, hub.biggest);
  return 0;
}
