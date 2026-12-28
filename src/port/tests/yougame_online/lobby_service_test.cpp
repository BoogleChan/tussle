// The lobby service's view (lobby_service.h view_of): what VS mode's select reads of the room, for each player.
// Run (from src/port, Windows MinGW or Linux): g++ -std=c++17 -Ithird_party tests/yougame_online/lobby_service_test.cpp
//   runtime/online/lobby_state.cpp runtime/online/lobby_wire.cpp runtime/online/lobby_authority.cpp runtime/online/lobby_iron.cpp
//   runtime/online/lobby_session.cpp runtime/online/lobby_service.cpp runtime/online/lobby_yg.cpp
//   runtime/online/net_connect.cpp runtime/online/yg_rooms.cpp runtime/online/yg_ws.cpp runtime/online/yg_http.cpp
//   runtime/online/lobby_watch.cpp runtime/online/lobby_skins.cpp <ENet's objects: gcc -c third_party/enet/*.c -Ithird_party/enet/include>
//   -Ithird_party/enet/include -lwinhttp -lws2_32 -lwinmm -liphlpapi -static -o lobby_service_test
// SPDX-License-Identifier: GPL-2.0-or-later
#include <cstdio>
#include <cstdlib>
#include "../../runtime/online/lobby_authority.h"
#include "../../runtime/online/lobby_driver.h"
#include "../../runtime/online/lobby_service.h"
#include "../../runtime/online/lobby_wire.h"
#include "../../runtime/online/yg_ticket.h"

namespace online::yg::ticket {
Ticket request(const Search&) { Ticket t; t.error = "offline"; return t; }   // the test never asks YouGame
}

using namespace online::lobby;
namespace svc = online::lobby::service;

static int g_checks = 0;
#define CHECK(x) do { ++g_checks; if (!(x)) { std::printf("FAILED line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)

static json req(const char* op, json fields = json::object()) {
  json m = wire::request(op, 1);
  for (auto it = fields.begin(); it != fields.end(); ++it) m[it.key()] = it.value();
  return json::parse(m.dump());
}
// Start from every human on the room's select not ready yet (the ready-up); true when each was taken.
static bool ready_all(Authority& a, int room_id) {
  std::vector<std::string> ids;
  for (const Seat& s : a.state().room(room_id)->seats)
    if (s.kind == SeatKind::Human && !s.ready) ids.push_back(s.player);
  bool ok = !ids.empty();
  for (const std::string& id : ids) ok = a.apply(id, req("ready", {{"room", room_id}, {"on", true}})).changed && ok;
  return ok;
}


// Stage Selection reaches the game's view: who picks (Turns, Loser's pick), the room's stage (Random, Ordered), and
// the picker's cursor is shared as the striker's.
static void test_pick_view() {
  Authority a([] { return 12345u; });
  a.create("PICK", "A", "Ann", 16);
  CHECK(a.apply("B", req("hello", {{"name", "Bob"}})).changed);
  Rules rules;
  rules.mode = Mode::Stock;
  rules.stage_select = 3;   // Turns
  CHECK(a.apply("A", req("createRoom", {{"name", "R"}, {"rules", rules_json(rules)}})).changed);
  const int room = a.state().rooms.front().id;
  CHECK(a.apply("B", req("joinRoom", {{"room", room}})).changed);
  CHECK(a.apply("A", req("pick", {{"room", room}, {"port", 0}, {"char", 2}, {"costume", 0}, {"team", 0}})).changed);
  CHECK(a.apply("B", req("pick", {{"room", room}, {"port", 1}, {"char", 9}, {"costume", 0}, {"team", 0}})).changed);
  CHECK(svc::view_of(a.state(), "A").pick_port == -1);   // not on the stage select yet
  CHECK(ready_all(a, room));
  svc::View va = svc::view_of(a.state(), "A"), vb = svc::view_of(a.state(), "B");
  CHECK(va.pick_port == 0 && va.pick_mine && vb.pick_port == 0 && !vb.pick_mine && va.forced_stage == -1 && !va.strike);
  CHECK(svc::cursor_from_striker(a.state(), "B", "A", room) && !svc::cursor_from_striker(a.state(), "A", "B", room));
  CHECK(a.apply("A", req("stage", {{"room", room}, {"stage", 31}})).changed);
  CHECK(svc::view_of(a.state(), "B").pick_port == -1 && !svc::cursor_from_striker(a.state(), "B", "A", room));
}

// Striking reaches the game's view: the stages still in, whose turn, a port on the striking side.
static void test_strike_view() {
  Authority a([] { return 12345u; });   // odd: port 2's side strikes first
  a.create("STRIKE", "A", "Ann", 16);
  CHECK(a.apply("B", req("hello", {{"name", "Bob"}})).changed);
  Rules rules;
  rules.mode = Mode::Stock;
  rules.stage_select = 5;
  rules.random_stages.clear();   // no list of the room's: the starters (a new room's list is the legal stages)
  CHECK(a.apply("A", req("createRoom", {{"name", "R"}, {"rules", rules_json(rules)}})).changed);
  const int room = a.state().rooms.front().id;
  CHECK(a.apply("B", req("joinRoom", {{"room", room}})).changed);
  CHECK(a.apply("A", req("pick", {{"room", room}, {"port", 0}, {"char", 2}, {"costume", 0}, {"team", 0}})).changed);
  CHECK(a.apply("B", req("pick", {{"room", room}, {"port", 1}, {"char", 9}, {"costume", 0}, {"team", 0}})).changed);
  CHECK(!svc::view_of(a.state(), "A").strike);
  CHECK(ready_all(a, room));
  svc::View va = svc::view_of(a.state(), "A"), vb = svc::view_of(a.state(), "B");
  const uint64_t starters = 1ull << 2 | 1ull << 8 | 1ull << 28 | 1ull << 31 | 1ull << 32;
  CHECK(va.strike && vb.strike && va.strike_stages == starters && va.strike_left == 1);
  CHECK(!va.strike_mine && vb.strike_mine && va.strike_port == 1 && vb.strike_port == 1);
  CHECK(a.apply("B", req("strike", {{"room", room}, {"stage", 32}})).changed);
  va = svc::view_of(a.state(), "A");
  CHECK(va.strike_mine && va.strike_left == 2 && va.strike_port == 0 && va.strike_stages == (starters & ~(1ull << 32)));
  CHECK(!va.strike_cursor && !svc::view_of(a.state(), "B").strike_cursor);   // no cursor note in the view by itself

  // The shared cursor: only the striking side's notes move it (now A's), and only in the receiver's own room.
  CHECK(svc::cursor_from_striker(a.state(), "B", "A", room));
  CHECK(!svc::cursor_from_striker(a.state(), "A", "B", room));    // B is not striking now
  CHECK(!svc::cursor_from_striker(a.state(), "A", "A", room));    // never one's own
  CHECK(!svc::cursor_from_striker(a.state(), "B", "A", room + 1));
  CHECK(!svc::cursor_from_striker(a.state(), "nobody", "A", room));
  // Sent about 10 times a second while it moves, once a second while it stays.
  CHECK(svc::cursor_due(true, 1100, 1000) && !svc::cursor_due(true, 1050, 1000));
  CHECK(!svc::cursor_due(false, 1500, 1000) && svc::cursor_due(false, 2000, 1000));
  // Striking over: nobody's cursor counts.
  CHECK(a.apply("A", req("strike", {{"room", room}, {"stage", 31}})).changed);
  CHECK(a.apply("A", req("strike", {{"room", room}, {"stage", 28}})).changed);
  CHECK(a.apply("B", req("strike", {{"room", room}, {"stage", 8}})).changed);
  CHECK(a.state().room(room)->phase == Phase::Match);
  CHECK(!svc::cursor_from_striker(a.state(), "A", "B", room) && !svc::cursor_from_striker(a.state(), "B", "A", room));
}

// A set reaches the game's view: its seats, this player's, game 1's starters, the steps taken, DSR after a game.
static void test_set_view() {
  Authority a([] { return 12345u; });   // odd: the second to ready strikes first
  a.create("SETV", "A", "Ann", 16);
  CHECK(a.apply("B", req("hello", {{"name", "Bob"}})).changed);
  Rules rules;
  rules.mode = Mode::Stock;
  rules.set = SetLength::BestOf3;
  rules.set_ps_starter = true;
  CHECK(a.apply("A", req("createRoom", {{"name", "R"}, {"rules", rules_json(rules)}})).changed);
  const int room = a.state().rooms.front().id;
  CHECK(a.apply("B", req("joinRoom", {{"room", room}})).changed);
  CHECK(a.apply("A", req("pick", {{"room", room}, {"port", 0}, {"char", 2}, {"costume", 0}, {"team", 0}})).changed);
  CHECK(a.apply("B", req("pick", {{"room", room}, {"port", 1}, {"char", 9}, {"costume", 0}, {"team", 0}})).changed);
  // Cid is in the room on his own port, no character yet: he can't ready, and waits once the set starts.
  CHECK(a.apply("C", req("hello", {{"name", "Cid"}})).changed);
  CHECK(a.apply("C", req("joinRoom", {{"room", room}})).changed && a.state().port_of("C") >= 0);
  CHECK(!svc::view_of(a.state(), "A").set_on && svc::view_of(a.state(), "A").runback);
  CHECK(a.apply("A", req("ready", {{"room", room}, {"on", true}})).changed);
  CHECK(a.apply("B", req("ready", {{"room", room}, {"on", true}})).changed);
  CHECK(!svc::view_of(a.state(), "A").runback);   // Salty runback: off in a set by default
  {   // Skip results: the room's rule on the select; while a match is played, the match's (frozen with it)
    Room* q = const_cast<Room*>(a.state().room(room));
    q->rules.skip_results = true;
    CHECK(svc::view_of(a.state(), "A").skip_results);
    const Phase was = q->phase;
    q->phase = Phase::Match;
    q->setup.rules.skip_results = false;
    CHECK(!svc::view_of(a.state(), "A").skip_results);
    q->phase = was;
    q->rules.skip_results = false;
  }
  // Cid waits for the set to end: his door sitting out with WAITING FOR SET (busy 13).
  {
    const svc::View vc = svc::view_of(a.state(), "C");
    const int pc = a.state().port_of("C");
    CHECK(vc.set_wait && vc.local_port == -1 && vc.own_port == pc && !vc.may_edit);
    CHECK(vc.port[(size_t)pc].kind == (int)SeatKind::Out && vc.port[(size_t)pc].busy == 13);
    CHECK(!svc::view_of(a.state(), "A").set_wait && svc::view_of(a.state(), "A").port[(size_t)pc].busy == 13);
  }
  svc::View va = svc::view_of(a.state(), "A"), vb = svc::view_of(a.state(), "B");
  CHECK(va.set_on && vb.set_on && va.phase == (int)Phase::StageSelect && va.set_seat == 1 && vb.set_seat == 0);
  CHECK(va.set_port[0] == 1 && va.set_port[1] == 0 && va.set_game == 1 && va.set_bans == 1 && va.set_target == 2);
  CHECK(va.set_starters[3] == 3 && va.set_stages[5] == 3 && va.set_steps.empty());   // Stadium in FD's place
  CHECK(a.apply("B", req("setStep", {{"room", room}, {"step", 2}, {"stages", {2}}})).changed);
  va = svc::view_of(a.state(), "A");
  CHECK(va.set_steps.size() == 1 && va.set_steps[0] == std::vector<int>({2, 0, 0, 2, 0}));
}

// Ironman's run as each game sees it: a hidden line goes no further than it has been played, on the owner's game too; a
// port's player may give the run up on the PC they play on.
static void test_ironman_view() {
  Authority a([] { static uint32_t n = 7; return n = n * 1664525u + 1013904223u; });
  a.create("IRON", "A", "Ann", 16);
  CHECK(a.apply("B", req("hello", {{"name", "Bob"}})).changed);
  Rules rules;
  rules.mode = Mode::Stock;
  rules.special = Special::Ironman;
  rules.iron_hidden = true;
  rules.iron_count = 5;
  CHECK(a.apply("A", req("createRoom", {{"name", "R"}, {"rules", rules_json(rules)}})).changed);
  const int room = a.state().rooms.front().id;
  CHECK(a.apply("B", req("joinRoom", {{"room", room}})).changed);
  const int pa = a.state().port_of("A"), pb = a.state().port_of("B");
  for (const char* who : {"A", "B"}) {
    const svc::View v = svc::view_of(a.state(), who);
    CHECK(v.iron_on && v.iron.serial >= 1 && v.iron.rows.size() == v.port.size());
    for (int p : {pa, pb}) {
      const IronRow& w = v.iron.rows[(size_t)p];
      CHECK(w.on && w.count == 5 && w.at == 0 && w.line.size() == 1 && w.line[0] == v.port[(size_t)p].character);
    }
    CHECK(v.iron_forfeit == 1u << (who[0] == 'A' ? pa : pb));
  }
  CHECK(a.state().rooms.front().iron.rows[(size_t)pa].line.size() == 5);   // the owner's game holds it all
  CHECK(a.apply("B", req("forfeit", {{"room", room}})).changed);
  const svc::View v = svc::view_of(a.state(), "B");
  CHECK(v.iron.end_serial == 1 && v.iron.end_how == 2 && v.iron.win == 1u << pa && v.iron.lose == 1u << pb);
  CHECK(v.iron.serial == v.iron.end_run + 1);
}

// A player and their guest play a set against each other on one PC (the user, 2026-12-20: the guest couldn't strike):
// both seats are this PC's, each with its room port, and the guest's step goes on its behalf.
static void test_set_guest() {
  Authority a([] { return 12345u; });
  a.create("SETG", "A", "Ann", 16);
  Rules rules;
  rules.mode = Mode::Stock;
  rules.set = SetLength::BestOf3;
  CHECK(a.apply("A", req("createRoom", {{"name", "R"}, {"rules", rules_json(rules)}})).changed);
  const int room = a.state().rooms.front().id;
  CHECK(a.apply("A", req("addGuest", {{"n", 2}, {"name", "Kid"}})).changed);   // in its host's room, on a free port
  const std::string g = guest_id("A", 2);
  const int pa = a.state().port_of("A"), pg = a.state().port_of(g);
  CHECK(pa >= 0 && pg >= 0 && pa != pg);
  CHECK(a.apply("A", req("pick", {{"room", room}, {"port", pa}, {"char", 2}, {"costume", 0}, {"team", 0}})).changed);
  CHECK(a.apply("A", req("pick", {{"as", g}, {"room", room}, {"port", pg}, {"char", 9}, {"costume", 0}, {"team", 0}})).changed);
  CHECK(a.apply("A", req("ready", {{"room", room}, {"on", true}})).changed);
  CHECK(a.apply("A", req("ready", {{"as", g}, {"room", room}, {"on", true}})).changed);
  const Room* r = a.state().room(room);
  CHECK(r->set.on() && r->phase == Phase::StageSelect);
  const svc::View va = svc::view_of(a.state(), "A");
  const int sg = r->set.seat_of(g), sa = r->set.seat_of("A");
  CHECK(va.set_on && va.set_seat == sa && sg == 1 - sa);
  CHECK(va.set_local_port[sa] == pa && va.set_local_port[sg] == pg);
  // Game 1's first strike is seat 0's: whoever has it, sent from this PC (the guest's "as").
  const json first = {{"room", room}, {"step", 2}, {"stages", {2}}};
  json m = first;
  if (sg == 0) m["as"] = g;
  CHECK(a.apply("A", req("setStep", m)).changed && r->set.steps.size() == 1);
  // Another PC sees no seat of its own.
  CHECK(a.apply("B", req("hello", {{"name", "Bob"}})).changed);
  const svc::View vb = svc::view_of(a.state(), "B");
  CHECK(vb.set_local_port[0] == -1 && vb.set_local_port[1] == -1);
}

// A guest plays another PC while this PC's own player sits out (the user, 2026-12-21: their game stayed on the select,
// and the guest could not sit out).
static void test_guest_plays_other_pc(int mode, bool strike) {
  Authority a([] { return 12345u; });
  a.create("GUES", "A", "Ann", 16);
  CHECK(a.apply("B", req("hello", {{"name", "Bob"}})).changed);
  Rules rules;
  rules.mode = Mode::Stock;
  rules.stage_select = mode;
  if (strike) rules.stage_choice = StageChoice::Strike;
  CHECK(a.apply("A", req("createRoom", {{"name", "R"}, {"rules", rules_json(rules)}})).changed);
  const int room = a.state().rooms.front().id;
  CHECK(a.apply("B", req("joinRoom", {{"room", room}})).changed);
  CHECK(a.apply("A", req("addGuest", {{"n", 2}, {"name", "Kid"}})).changed);
  const std::string g = guest_id("A", 2);
  const int pa = a.state().port_of("A"), pb = a.state().port_of("B"), pg = a.state().port_of(g);
  CHECK(pa >= 0 && pb >= 0 && pg >= 0);
  const Room* r = a.state().room(room);
  auto tab = [&](int port, bool guest, const char* action = "tab") {
    json m = {{"room", room}, {"port", port}, {"action", action}};
    if (guest) m["as"] = g;
    return a.apply("A", req("seat", m)).changed;
  };
  // The guest's button: held a CPU, playing again, tapped sitting out, playing again; the port stays theirs on this PC's view all along.
  CHECK(tab(pg, true, "cpu") && r->seats[(size_t)pg].kind == SeatKind::Cpu);
  CHECK(tab(pg, true) && r->seats[(size_t)pg].kind == SeatKind::Human);
  CHECK(svc::view_of(a.state(), "A").port[(size_t)pg].local == 2);
  CHECK(tab(pg, true) && r->seats[(size_t)pg].kind == SeatKind::Out);
  CHECK(svc::view_of(a.state(), "A").port[(size_t)pg].local == 2);
  CHECK(tab(pg, true) && r->seats[(size_t)pg].kind == SeatKind::Human);
  CHECK(tab(pa, false) && r->seats[(size_t)pa].kind == SeatKind::Out);   // the host sits out
  CHECK(a.apply("A", req("pick", {{"as", g}, {"room", room}, {"port", pg}, {"char", 9}, {"costume", 0}, {"team", 0}})).changed);
  CHECK(a.apply("B", req("pick", {{"room", room}, {"port", pb}, {"char", 2}, {"costume", 0}, {"team", 0}})).changed);
  CHECK(!svc::view_of(a.state(), "A").playing);
  CHECK(a.apply("A", req("ready", {{"as", g}, {"room", room}, {"on", true}})).changed);
  CHECK(a.apply("B", req("ready", {{"room", room}, {"on", true}})).changed);
  CHECK(r->phase == Phase::StageSelect);
  svc::View va = svc::view_of(a.state(), "A"), vb = svc::view_of(a.state(), "B");
  CHECK(va.playing && va.local_port == -1 && vb.playing);   // this PC goes to the stage select for its guest
  if (strike) {
    CHECK(va.strike_mine != vb.strike_mine && va.strike_local_port == (va.strike_mine ? pg : -1));
    while (r->phase == Phase::StageSelect) {
      va = svc::view_of(a.state(), "A");
      const int st = r->strike.stages.front();
      if (va.strike_mine) {
        CHECK(svc::cursor_from_striker(a.state(), "B", "A", room));
        CHECK(a.apply("A", req("strike", {{"as", g}, {"room", room}, {"stage", st}})).changed);
      } else {
        CHECK(a.apply("B", req("strike", {{"room", room}, {"stage", st}})).changed);
      }
    }
  } else {
    if (va.pick_port == pg) {
      CHECK(va.pick_mine && !vb.pick_mine && svc::cursor_from_striker(a.state(), "B", "A", room));
      CHECK(a.apply("A", req("stage", {{"as", g}, {"room", room}, {"stage", 3}})).changed);
    } else {
      CHECK(!va.pick_mine || va.pick_port < 0);
      CHECK(a.apply("B", req("stage", {{"room", room}, {"stage", 3}})).changed);
    }
  }
  CHECK(r->phase == Phase::Match);
  va = svc::view_of(a.state(), "A");
  vb = svc::view_of(a.state(), "B");
  CHECK(va.playing && va.match_port == pg && va.hand_port == pa);   // the netplay reads the guest's controller
  CHECK(vb.playing && vb.match_port == pb);
  CHECK((int)va.recorded.size() > std::max(pg, pb) && va.recorded[(size_t)pg].id == g && va.recorded[(size_t)pb].id == "B");
  CHECK(va.recorded[(size_t)pg].plays && !va.recorded[(size_t)pa].plays && va.recorded[(size_t)pa].id.empty());   // A sits out: not a player of it
  // Back from it: this PC reports for its guest, who may then sit out.
  CHECK(a.apply("A", req("matchEnd", {{"room", room}, {"match", r->setup.match_id}, {"winners", {pg}}})).changed);
  CHECK(!svc::view_of(a.state(), "A").playing);
  CHECK(tab(pg, true) && r->seats[(size_t)pg].kind == SeatKind::Out);
}

// The controller that opened the lobby is this PC's player's, whatever port it is in (lobby_driver.h).
// A Training CE event's room in the view (docs/training-ce-multiplayer-2026-12-22.md, "Online"): which event, who was
// asked to which port, their answer, and the match's CPU and stage.
static void test_event_view() {
  Authority a([] { return 12345u; });
  a.create("EVNT", "A", "Ann", 16);
  CHECK(a.apply("B", req("hello", {{"name", "Bob"}})).changed);
  CHECK(!svc::view_of(a.state(), "A").in_room);
  Rules r;
  r.mode = Mode::Time;
  r.event = event_code(1, 6);
  r.spectators = false;
  CHECK(a.apply("A", req("createRoom", {{"name", "Attack on Shield"}, {"rules", rules_json(r)}, {"port", 1},
      {"cpus", {{{"port", 0}, {"level", 3}, {"char", 2}, {"costume", 1}}}}, {"asks", {{{"to", "B"}, {"port", 3}}}}})).changed);
  const int room = a.state().rooms.front().id;
  svc::View v = svc::view_of(a.state(), "A");
  CHECK(v.in_room && v.event == event_code(1, 6) && v.port[1].mine && v.port[0].cpu_level == 3);
  CHECK(v.port[3].kind == 0 && v.port[3].asked == 1 && v.port[3].asked_id == "B" && v.port[2].asked == 0);
  CHECK(a.apply("B", req("askAnswer", {{"room", room}, {"yes", false}})).changed);
  CHECK(svc::view_of(a.state(), "A").port[3].asked == 2);
  CHECK(a.apply("A", req("unask", {{"port", 3}})).changed);
  CHECK(svc::view_of(a.state(), "A").port[3].asked == 0);
  CHECK(a.apply("A", req("ask", {{"to", "B"}, {"port", 2}})).changed);
  CHECK(a.apply("B", req("askAnswer", {{"room", room}, {"yes", true}})).changed);
  v = svc::view_of(a.state(), "B");
  CHECK(v.in_room && v.event == event_code(1, 6) && v.port[2].mine && v.port[2].asked == 0);
}

static void test_driver() {
  // Only controller 3 plugged in; the keyboard makes port 1 read as plugged in too.
  CHECK(main_controller(2, 0b0101, 0) == 2);
  CHECK(main_controller(-1, 0b0101, 0) == 0);        // not known: the first one, as before
  CHECK(main_controller(2, 0b0001, 0) == 0);         // unplugged: another
  CHECK(main_controller(2, 0b0101, 0) == 2);         // and back
  CHECK(main_controller(2, 0b0111, 0b0011) == 2);    // guests on 1 and 2
  CHECK(main_controller(-1, 0b0111, 0b0011) == 2);
  CHECK(main_controller(2, 0b0111, 0b0100) == 0);    // never a guest's
  CHECK(main_controller(3, 0, 0) == -1);
  CHECK(svc::driver() == -1);
  svc::set_driver(2);
  CHECK(svc::driver() == 2 && svc::main_controller(0b0101) == 2);
  svc::set_driver(7);
  CHECK(svc::driver() == -1 && svc::main_controller(0b0101) == 0);
}

int main() {
  test_driver();
  test_event_view();
  test_guest_plays_other_pc(0, false);   // anyone picks
  test_guest_plays_other_pc(3, false);   // Turns
  test_guest_plays_other_pc(5, true);    // Strike
  test_strike_view();
  test_pick_view();
  test_set_view();
  test_ironman_view();
  test_set_guest();
  Authority a([] { return 12345u; });
  a.create("ABCDEF", "A", "Ann", 16);
  CHECK(a.apply("B", req("hello", {{"name", "Bob"}})).changed);
  CHECK(a.apply("C", req("hello", {{"name", "Cid"}})).changed);

  // Nobody in a room: no view (the select stays vanilla's).
  CHECK(!svc::view_of(a.state(), "A").in_room);
  CHECK(!svc::view_of(a.state(), "nobody").in_room);

  Rules rules;
  rules.mode = Mode::Stock;
  CHECK(a.apply("A", req("createRoom", {{"name", "R"}, {"rules", rules_json(rules)}})).changed);
  const int room = a.state().rooms.front().id;
  CHECK(a.apply("B", req("joinRoom", {{"room", room}})).changed);

  svc::View va = svc::view_of(a.state(), "A"), vb = svc::view_of(a.state(), "B");
  CHECK(va.in_room && vb.in_room && va.room == room);
  CHECK(va.local_port == 0 && va.hand_port == 0);
  CHECK(vb.local_port == 1 && vb.hand_port == 1);
  CHECK(va.ports == 4 && (int)va.port.size() == 4);
  CHECK(va.port[0].mine && !va.port[1].mine && vb.port[1].mine && !vb.port[0].mine);
  CHECK(va.port[0].kind == (int)SeatKind::Human && va.port[2].kind == (int)SeatKind::Closed);
  CHECK(va.phase == 0 && !va.blocker.empty());   // nobody has picked
  // The room's rules reach the game, with who may change them (the owner, while Rules & mode by is Owner).
  CHECK(va.rules.mode == a.state().room(room)->rules.mode && va.rules.stocks == a.state().room(room)->rules.stocks);
  CHECK(va.may_edit && !vb.may_edit);
  CHECK(va.is_owner && !vb.is_owner && va.room_name == "R" && vb.room_name == "R");
  CHECK(va.rules.joining && va.rules.stage_choice == StageChoice::Pick);
  CHECK(!svc::view_of(a.state(), "C").in_room);   // in the lobby, not the room

  // Picks show on every player's view; Start opens up once both have one.
  CHECK(a.apply("A", req("pick", {{"room", room}, {"port", 0}, {"char", 2}, {"costume", 1}, {"team", 0}})).changed);
  vb = svc::view_of(a.state(), "B");
  CHECK(vb.port[0].character == 2 && vb.port[0].costume == 1 && !vb.blocker.empty());
  CHECK(a.apply("B", req("pick", {{"room", room}, {"port", 1}, {"char", 19}, {"costume", 0}, {"team", 1}})).changed);
  va = svc::view_of(a.state(), "A");
  CHECK(va.port[1].character == 19 && va.port[1].team == 1 && va.blocker.empty());

  // A CPU on port 3 (opened by the room's owner, as Close ports by says): anyone's to change.
  CHECK(a.apply("A", req("seat", {{"room", room}, {"port", 2}, {"action", "cpu"}, {"level", 5}})).changed);
  va = svc::view_of(a.state(), "A");
  CHECK(va.port[2].kind == (int)SeatKind::Cpu && va.port[2].cpu_level == 5 && !va.port[2].mine);
  CHECK(!va.blocker.empty());   // the CPU has no character yet
  CHECK(a.apply("A", req("pick", {{"room", room}, {"port", 2}, {"char", 9}, {"costume", 0}, {"team", 0}})).changed);
  // Between PCs Melee's CPUs hold Start (lobby match link); Phillip on that port doesn't, once his AI is there.
  CHECK(svc::view_of(a.state(), "B").blocker == "Melee's CPUs can't join online matches yet");
  CHECK(svc::view_of(a.state(), "B").port[2].ai_may);
  CHECK(a.apply("B", req("seat", {{"room", room}, {"port", 2}, {"action", "phillip"}, {"ai", "@gm"}, {"like", "Zain"}})).changed);
  vb = svc::view_of(a.state(), "B");
  CHECK(vb.port[2].kind == (int)SeatKind::Cpu && vb.port[2].ai == "@gm" && vb.port[2].ai_mine && vb.port[2].ai_may && vb.port[2].ai_pct == 0);
  va = svc::view_of(a.state(), "A");
  CHECK(!va.port[2].ai_mine && va.port[2].ai_may);   // the room's owner may change it
  CHECK(vb.blocker == "Phillip's AI is downloading");
  CHECK(a.apply("B", req("seat", {{"room", room}, {"port", 2}, {"action", "aiState"}, {"for", phillip_key(a.state().room(room)->seats, a.state().room(room)->seats[2])}, {"pct", 100}})).changed);
  CHECK(svc::view_of(a.state(), "B").blocker.empty() && svc::view_of(a.state(), "B").port[2].ai_pct == 100);
  {   // the match he'd play: he comes after the humans, on Bob's PC (Bob chose him and plays)
    Authority m = a;
    const Room& q = *m.state().room(room);
    Setup setup;
    setup.match_id = "m";
    setup.stage = 3;
    setup.seats = q.seats;
    std::swap(setup.seats[1], setup.seats[2]);   // A on port 1, Phillip on 2, B on 3
    CHECK((svc::match_players(setup) == std::vector<std::string>{"A", "B", "B/p2"}));
    CHECK((svc::match_machines(setup) == std::vector<std::string>{"A", "B"}));
    std::map<std::string, svc::Addr> at;
    at["A"] = {"192.168.1.5:41000", "", "Ann"};
    at["B"] = {"192.168.1.6:45000", "", "Bob"};
    const json t = svc::match_ticket(setup, "B", at);
    CHECK(t["players"].size() == 3 && t["players"][2]["displayName"] == "Phillip" && t["players"][2]["partnerOf"] == 2);
    CHECK(t["players"][1]["isLocalPlayer"] == true && t["players"][2]["isLocalPlayer"] == false);
    // The one who chose him sits out: he runs on the PC of the one who plays, alone there.
    setup.seats[2] = Seat();
    CHECK((svc::match_players(setup) == std::vector<std::string>{"A", "A/p2"}) && svc::match_machines(setup).size() == 1);
    CHECK(svc::match_ticket(setup, "A", at).is_null());
    // The netplay's order of the ports, as the game reports them back.
    std::vector<svc::PortView> ports(4);
    ports[0].kind = ports[1].kind = ports[2].kind = (int)SeatKind::Human;
    ports[1].ai = "@gm";
    CHECK((svc::net_ports(ports) == std::vector<int>{0, 2, 1}));
  }
  CHECK(a.apply("A", req("seat", {{"room", room}, {"port", 2}, {"action", "close"}})).changed);
  CHECK(svc::view_of(a.state(), "B").blocker.empty());

  // A player in the settings holds Start; the view shows that player busy.
  CHECK(a.apply("B", req("status", {{"status", "portSettings"}})).changed);
  va = svc::view_of(a.state(), "A");
  CHECK(!va.blocker.empty() && va.port[1].busy == (int)Status::PortSettings && va.port[0].busy == 0);
  CHECK(a.apply("B", req("status", {{"status", "here"}})).changed);
  CHECK(!va.menus);
  // Bob adjusts a CPU: its door names him to Ann, not to himself, and his own door doesn't say it twice.
  CHECK(a.apply("A", req("seat", {{"room", room}, {"port", 2}, {"action", "cpu"}, {"level", 9}})).changed);
  CHECK(a.apply("B", req("status", {{"status", "phillip"}, {"adjusts", 2}})).changed);
  va = svc::view_of(a.state(), "A");
  vb = svc::view_of(a.state(), "B");
  CHECK(va.menus && va.port[2].adjuster == va.port[1].name && !va.port[2].adjuster.empty() && va.port[1].busy == 0);
  CHECK(!vb.menus && vb.port[2].adjuster.empty());
  CHECK(a.apply("A", req("seat", {{"room", room}, {"port", 2}, {"action", "close"}})).changed);
  va = svc::view_of(a.state(), "A");
  CHECK(!va.menus && va.port[2].adjuster.empty());
  CHECK(a.apply("B", req("status", {{"status", "gameMode"}})).changed && svc::view_of(a.state(), "A").menus);
  CHECK(a.apply("B", req("status", {{"status", "here"}})).changed);
  CHECK(a.apply("B", req("status", {{"status", "here"}, {"practice", "Training Lab"}})).changed);
  for (const svc::ScreenPlayer& p : svc::screen_of(a.state(), "A").players) CHECK(p.practice == (p.id == "B" ? "Training Lab" : ""));
  CHECK(a.apply("B", req("status", {{"status", "here"}, {"practice", ""}})).changed);

  // Sitting out: the port is kept with the player's name, the hand stays on it to come back.
  CHECK(a.apply("B", req("seat", {{"room", room}, {"port", 1}, {"action", "leave"}})).changed);
  vb = svc::view_of(a.state(), "B");
  CHECK(vb.in_room && vb.local_port == -1 && vb.own_port == 1 && vb.hand_port == 1 && vb.port[1].kind == (int)SeatKind::Out);
  CHECK(svc::view_of(a.state(), "A").port[1].name == a.state().player("B")->name);
  CHECK(a.apply("B", req("seat", {{"room", room}, {"port", 1}, {"action", "take"}})).changed);
  CHECK(svc::view_of(a.state(), "B").local_port == 1);
  // No port at all (they gave theirs up): the hand goes to the first closed port, to take it.
  CHECK(a.apply("B", req("seat", {{"room", room}, {"port", 1}, {"action", "close"}})).changed);
  vb = svc::view_of(a.state(), "B");
  CHECK(vb.local_port == -1 && vb.hand_port == 1);
  CHECK(a.apply("B", req("seat", {{"room", room}, {"port", 3}, {"action", "take"}})).changed);
  vb = svc::view_of(a.state(), "B");
  CHECK(vb.local_port == 3 && vb.hand_port == 3);
  CHECK(a.apply("B", req("pick", {{"room", room}, {"port", 3}, {"char", 19}, {"costume", 0}, {"team", 1}})).changed);

  // Start, the stage, the match: the view carries the frozen setup.
  CHECK(ready_all(a, room));
  CHECK(svc::view_of(a.state(), "B").phase == 1);
  CHECK(a.apply("B", req("stage", {{"room", room}, {"stage", 3}})).changed);
  vb = svc::view_of(a.state(), "B");
  CHECK(vb.phase == 2 && vb.stage == 3 && !vb.match_id.empty() && vb.seed == 12345u);
  CHECK(vb.port.size() == 4 && vb.port[0].character == 2 && vb.port[3].character == 19 && vb.port[3].mine);
  va = svc::view_of(a.state(), "A");
  CHECK(va.match_id == vb.match_id);

  // The match's ticket: the humans in port order on ports 1..n, each game its own isLocalPlayer, the first the decider.
  const Setup& setup = a.state().room(room)->setup;
  CHECK((svc::match_players(setup) == std::vector<std::string>{"A", "B"}));
  std::map<std::string, svc::Addr> addrs;
  addrs["A"] = {"192.168.1.5:41000", "203.0.113.7:41000", "Ann"};
  CHECK(svc::match_ticket(setup, "A", addrs).is_null());   // B's address not there yet
  addrs["B"] = {"192.168.1.6:45000", "", "Bob"};
  const json ta = svc::match_ticket(setup, "A", addrs), tb = svc::match_ticket(setup, "B", addrs);
  CHECK(ta["type"] == "get-ticket-resp" && ta["matchId"] == "crtlobby." + va.match_id && ta["matchId"] == tb["matchId"]);
  CHECK(ta["isHost"] == true && tb["isHost"] == false);
  CHECK(ta["players"].size() == 2 && ta["players"][0]["port"] == 1 && ta["players"][1]["port"] == 2);
  CHECK(ta["players"][0]["isLocalPlayer"] == true && ta["players"][1]["isLocalPlayer"] == false);
  CHECK(tb["players"][0]["isLocalPlayer"] == false && tb["players"][1]["isLocalPlayer"] == true);
  CHECK(ta["players"][1]["ipAddress"] == "192.168.1.6:45000");   // no internet address: the LAN one
  CHECK(ta["players"][0]["ipAddress"] == "203.0.113.7:41000" && ta["players"][0]["ipAddressLan"] == "192.168.1.5:41000");
  CHECK(ta["stages"].size() == 1 && ta["stages"][0] == 3);
  CHECK(svc::match_ticket(setup, "C", addrs).is_null());   // not playing
  // Slippi's own reading of it (slippi_net parse_ticket) is checked in the netplay's tests.
  // Back from the match: the room leaves it once both are back; the first back waits (and can't start).
  {
    // In the match: IN MATCH (busy 12) on its players' doors for anyone on the select; the players follow it.
    const svc::View vm = svc::view_of(a.state(), "A");
    CHECK(vm.playing && vm.port[(size_t)vm.local_port].busy == 12);
  }
  CHECK(a.apply("A", req("matchEnd", {{"room", room}, {"match", va.match_id}})).changed);
  CHECK(svc::view_of(a.state(), "A").phase == 2 && svc::view_of(a.state(), "A").blocker.find("to leave the results") != std::string::npos);
  {
    // A, back on the select, picks again while B is still on the results: A's view shows the new pick (the room's
    // seats, not the match's frozen setup, which put it back), and B's door says IN RESULTS.
    const int pa = svc::view_of(a.state(), "A").local_port;
    CHECK(a.apply("A", req("pick", {{"room", room}, {"port", pa}, {"char", 22}, {"costume", 0}, {"team", 0}})).changed);
    const svc::View back = svc::view_of(a.state(), "A");
    CHECK(back.port[(size_t)pa].character == 22);
    CHECK(back.port[(size_t)svc::view_of(a.state(), "B").local_port].busy == 11);
  }
  CHECK(!svc::view_of(a.state(), "A").playing && svc::view_of(a.state(), "B").playing);   // A back, B on the results
  CHECK(a.apply("B", req("matchEnd", {{"room", room}, {"match", va.match_id}})).changed);
  CHECK(svc::view_of(a.state(), "B").phase == 0 && svc::view_of(a.state(), "B").match_id.empty());

  // The lobby screen's view (screen_of): the owner first, rooms with who plays and who waits.
  {
    Authority s([] { return 777u; });
    s.create("KLMNPQ", "A", "Ann", 16);
    CHECK(s.apply("B", req("hello", {{"name", "Bob"}})).changed);
    CHECK(s.apply("C", req("hello", {{"name", "Cid"}})).changed);
    CHECK(s.apply("D", req("hello", {{"name", "Dee"}})).changed);
    // Lobby settings: the owner only, the player count never below who is in.
    CHECK(!s.apply("B", req("lobbySettings", {{"name", "Mine"}})).refused.empty());
    CHECK(!s.apply("A", req("lobbySettings", {{"max", 3}})).refused.empty());
    CHECK(!s.apply("A", req("lobbySettings", {{"chat", 1}})).refused.empty());
    CHECK(s.apply("A", req("lobbySettings", {{"name", "Friday Netplay"}, {"max", 8}, {"roomsByOwner", true},
                                             {"rulesByAnyone", true}, {"chat", false}})).changed);
    CHECK(!s.apply("A", req("lobbySettings", {{"name", "Friday Netplay"}})).changed);   // nothing new
    CHECK(s.state().name == "Friday Netplay" && s.state().max_players == 8 && s.state().rooms_by_owner && !s.state().chat);
    Lobby back;
    std::string why;
    CHECK(lobby_from(lobby_json(s.state()), &back, &why) && back.name == "Friday Netplay" && back.rules_by_anyone && !back.chat);
    // Lobby music: a disc song's file name or empty; anything else refused.
    CHECK(!s.apply("A", req("lobbySettings", {{"music", "../x.hps"}})).refused.empty());
    CHECK(!s.apply("A", req("lobbySettings", {{"music", "menu3.ssm"}})).refused.empty());
    CHECK(s.apply("A", req("lobbySettings", {{"music", "menu3.hps"}})).changed && s.state().music == "menu3.hps");
    CHECK(lobby_from(lobby_json(s.state()), &back, &why) && back.music == "menu3.hps");
    CHECK(s.apply("A", req("lobbySettings", {{"music", ""}})).changed && s.state().music.empty());
    // Only the owner makes rooms now; its room lets anyone change the rules (the lobby's setting).
    Rules r2;
    r2.mode = Mode::Stock;
    CHECK(!s.apply("B", req("createRoom", {{"name", "B's"}, {"rules", rules_json(r2)}})).refused.empty());
    CHECK(s.apply("A", req("createRoom", {{"name", "Room 1"}, {"rules", rules_json(r2)}})).changed);
    const int id = s.state().rooms.front().id;
    CHECK(s.state().rooms.front().rules.editors == Editors::Anyone);
    CHECK(s.apply("B", req("joinRoom", {{"room", id}})).changed);
    CHECK(s.apply("C", req("joinRoom", {{"room", id}})).changed);
    svc::Screen sc = svc::screen_of(s.state(), "C");
    CHECK(sc.players.size() == 4 && sc.players[0].name == "Ann" && sc.players[0].owner && !sc.owner);
    CHECK(sc.players[2].me && sc.players[2].room == id && sc.players[3].room == -1);
    CHECK(sc.rooms.size() == 1 && sc.rooms[0].players == 3 && sc.rooms[0].mine && sc.my_room == id);
    CHECK(sc.rooms[0].playing.empty() && sc.rooms[0].waiting.size() == 3 && sc.rooms[0].open);   // one port still free
    CHECK(sc.settings.name == "Friday Netplay" && sc.settings.rooms_by_owner && sc.code == "KLMNPQ");
    CHECK(svc::screen_of(s.state(), "A").owner && svc::screen_of(s.state(), "D").my_room == -1);
    // A match: Ann and Bob play, Cid (sitting out) waits.
    CHECK(s.apply("C", req("seat", {{"room", id}, {"port", 2}, {"action", "leave"}})).changed);
    CHECK(s.apply("A", req("pick", {{"room", id}, {"port", 0}, {"char", 2}, {"costume", 0}, {"team", 0}})).changed);
    CHECK(s.apply("B", req("pick", {{"room", id}, {"port", 1}, {"char", 9}, {"costume", 0}, {"team", 0}})).changed);
    CHECK(ready_all(s, id));
    CHECK(s.apply("A", req("stage", {{"room", id}, {"stage", 3}})).changed);
    sc = svc::screen_of(s.state(), "D");
    // A free port stays open while the match plays: a joiner takes it and waits on the select (2026-12-20).
    {
      bool any_free = false;
      for (int k : sc.rooms[0].ports) any_free = any_free || k == 0;
      CHECK(sc.rooms[0].phase == (int)Phase::Match && sc.rooms[0].playing.size() == 2 && sc.rooms[0].open == any_free);
      CHECK((int)sc.rooms[0].ports.size() == s.state().room(id)->rules.ports || sc.rooms[0].ports.size() == s.state().room(id)->seats.size());
    }
    CHECK(sc.rooms[0].playing[0].name == "Ann" && sc.rooms[0].playing[0].character == 2 && sc.rooms[0].playing[1].character == 9);
    CHECK(sc.rooms[0].waiting.size() == 1 && sc.rooms[0].waiting[0].name == "Cid");
    CHECK(sc.players[0].playing && sc.players[1].playing && !sc.players[2].playing);
    // What the lobby page draws and moves (2026-12-21): every port in order, and who won once the match is over.
    CHECK(sc.rooms[0].seats.size() == sc.rooms[0].ports.size());
    CHECK(sc.rooms[0].seats[0].there && sc.rooms[0].seats[0].id == "A" && sc.rooms[0].seats[0].port == 0);
    CHECK(sc.rooms[0].seats[1].id == "B" && sc.rooms[0].playing[1].port == 1 && sc.rooms[0].playing[1].id == "B");
    CHECK(sc.rooms[0].seats[2].there && sc.rooms[0].seats[2].name == "Cid");   // sitting out on port 3: still his
    CHECK(sc.rooms[0].waiting[0].port == 2);
    CHECK(!sc.rooms[0].seats[3].there && sc.rooms[0].seats[3].name.empty());
    CHECK(!sc.rooms[0].over && sc.rooms[0].winners.empty());
    const std::string match = s.state().room(id)->setup.match_id;
    CHECK(s.apply("A", req("matchEnd", {{"room", id}, {"match", match}, {"winners", json::array({1})}})).changed);
    sc = svc::screen_of(s.state(), "D");
    CHECK(sc.rooms[0].over && sc.rooms[0].winners.size() == 1 && sc.rooms[0].winners[0] == "B");   // one back: known already
    CHECK(s.apply("B", req("matchEnd", {{"room", id}, {"match", match}, {"winners", json::array({1})}})).changed);
    sc = svc::screen_of(s.state(), "D");
    CHECK(sc.rooms[0].phase != (int)Phase::Match && sc.rooms[0].over && sc.rooms[0].winners.size() == 1);
  }

  // Owner tools on the screen: who may kick whom (screen_of's kick), the kick itself, and the idle mark's rule.
  {
    Authority s([] { return 778u; });
    s.create("KLMNPR", "A", "Ann", 16);
    CHECK(s.apply("B", req("hello", {{"name", "Bob"}})).changed);
    CHECK(s.apply("C", req("hello", {{"name", "Cid"}})).changed);
    CHECK(s.apply("D", req("hello", {{"name", "Dee"}})).changed);
    Rules r;
    r.mode = Mode::Stock;
    CHECK(s.apply("B", req("createRoom", {{"name", "Bob's"}, {"rules", rules_json(r)}})).changed);
    const int id = s.state().rooms.front().id;
    CHECK(s.apply("C", req("joinRoom", {{"room", id}})).changed);
    svc::Screen a = svc::screen_of(s.state(), "A");   // the lobby's owner: anyone out of the lobby
    CHECK(a.players[0].id == "A" && a.players[0].kick == 0);
    CHECK(a.players[1].kick == 2 && a.players[2].kick == 2 && a.players[3].kick == 2);
    svc::Screen b = svc::screen_of(s.state(), "B");   // the room's owner: its players out of the room
    int cid = -1, dee = -1, ann = -1;
    for (size_t i = 0; i < b.players.size(); ++i) {
      if (b.players[i].id == "C") cid = (int)i;
      if (b.players[i].id == "D") dee = (int)i;
      if (b.players[i].id == "A") ann = (int)i;
    }
    CHECK(cid >= 0 && dee >= 0 && ann >= 0);
    CHECK(b.players[(size_t)cid].kick == 1 && b.players[(size_t)dee].kick == 0 && b.players[(size_t)ann].kick == 0);
    svc::Screen c = svc::screen_of(s.state(), "C");   // nobody's owner: no kicks
    bool none = true;
    for (const svc::ScreenPlayer& p : c.players) none = none && p.kick == 0;
    CHECK(none);
    CHECK(!s.apply("C", req("kick", {{"player", "B"}})).refused.empty());
    CHECK(s.apply("B", req("kick", {{"player", "C"}})).changed);
    CHECK(s.state().player("C") && s.state().player("C")->room == -1);   // out of the room, still in the lobby
    CHECK(s.apply("A", req("kick", {{"player", "D"}})).changed);
    CHECK(!s.state().player("D"));                                      // out of the lobby
    // The idle mark: a free player is marked Away after kAwaySeconds, a busy one never; a touch brings them back.
    CHECK(svc::idle_step(svc::kAwaySeconds - 1, Status::Here) == svc::IdleStep::None);
    CHECK(svc::idle_step(svc::kAwaySeconds, Status::Here) == svc::IdleStep::Away);
    CHECK(svc::idle_step(svc::kAwaySeconds * 2, Status::PortSettings) == svc::IdleStep::None);
    CHECK(svc::idle_step(svc::kAwaySeconds * 2, Status::InMatch) == svc::IdleStep::None);
    CHECK(svc::idle_step(svc::kAwaySeconds * 2, Status::Away) == svc::IdleStep::None);
    CHECK(svc::idle_step(0.5, Status::Away) == svc::IdleStep::Back);
    CHECK(svc::idle_step(0.5, Status::Here) == svc::IdleStep::None);
  }

  // Online > Lobby, what needs no YouGame: no lobby at first, a typed code that is not one refused,
  // leaving with none open does nothing.
  CHECK(svc::menu_status().state == svc::MenuState::None);
  CHECK(!svc::start("O0I1!", "Ann", 4));
  svc::leave();
  CHECK(svc::menu_status().state == svc::MenuState::None && svc::menu_status().code.empty());
  CHECK(!svc::view().in_room);
  std::printf("lobby_service_test: %d checks passed\n", g_checks);
  return 0;
}
