// Offline test of the lobby core (runtime/online/lobby_*): the state's JSON, the state in pieces under YouGame's
// 1,024-byte frames, and the owner's checks through a VS-mode room from join to the match and back.
// Run (from src/port): g++ -std=c++17 -Ithird_party tests/yougame_online/lobby_test.cpp runtime/online/lobby_*.cpp -o lobby_test && ./lobby_test
// SPDX-License-Identifier: GPL-2.0-or-later
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <set>
#include <string>
#include "../../runtime/online/lobby_authority.h"
#include "../../runtime/online/lobby_wire.h"

using namespace online::lobby;

static int g_checks = 0;
#define CHECK(x) do { ++g_checks; if (!(x)) { std::printf("FAILED line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)

static uint32_t g_seed = 0x12345678u;
static Authority make() { return Authority([] { return g_seed; }); }

static json req(const char* op, json fields = json::object()) {
  json m = wire::request(op, 1);
  for (auto it = fields.begin(); it != fields.end(); ++it) m[it.key()] = it.value();
  return m;
}
static Rules rules4() { Rules r; r.mode = Mode::Stock; r.stocks = 4; r.time_minutes = 8; return r; }
// The requests must survive their own trip through JSON text, as they do over the network.
static Outcome send(Authority& a, const std::string& from, const json& m) { return a.apply(from, json::parse(m.dump())); }
// Start from every human on the room's select not ready yet (the ready-up, the user 2026-12-20); the last request's
// outcome (once all are ready, the room goes to the stage select unless something holds the Start).
static Outcome ready_all(Authority& a, int room_id) {
  Outcome last;
  std::vector<std::string> ids;
  for (const Seat& s : a.state().room(room_id)->seats)
    if (s.kind == SeatKind::Human && !s.ready) ids.push_back(s.player);
  for (const std::string& id : ids) last = send(a, id, req("ready", {{"room", room_id}, {"on", true}}));
  return last;
}
// Every human in the room's match comes back to the select; true when the room has left the match.
static bool all_back(Authority& a, int room_id, json winners = nullptr) {
  const Room* r = a.state().room(room_id);
  if (!r || r->phase != Phase::Match) return false;
  const std::string id = r->setup.match_id;
  std::vector<std::string> who;
  for (const Seat& s : r->setup.seats)
    if (s.kind == SeatKind::Human && !s.player.empty()) who.push_back(s.player);
  for (const std::string& w : who) {
    json m = {{"room", room_id}, {"match", id}};
    if (!winners.is_null()) m["winners"] = winners;
    if (!send(a, w, req("matchEnd", m)).changed) return false;
  }
  return a.state().room(room_id)->phase == Phase::Css;
}

static void test_base64() {
  std::string all;
  for (int i = 0; i < 256; ++i) all += (char)i;
  for (size_t n = 0; n <= all.size(); n += 37) {
    std::string back;
    CHECK(wire::unbase64(wire::base64(all.substr(0, n)), &back));
    CHECK(back == all.substr(0, n));
  }
  std::string out;
  CHECK(!wire::unbase64("abc", &out));
  CHECK(!wire::unbase64("ab=c", &out));
  CHECK(!wire::unbase64("a*cd", &out));
}

// Who practises in Training CE: set and cleared with the status, through the state's JSON, absent when there is none.
static void test_practice() {
  Authority a = make();
  a.create("ABC", "A", "Ann", 4);
  CHECK(send(a, "B", req("hello", {{"name", "Bob"}})).changed);
  CHECK(lobby_json(a.state()).dump().find("practice") == std::string::npos);
  CHECK(send(a, "B", req("status", {{"status", "here"}, {"practice", "Wavedash Training"}})).changed);
  CHECK(!send(a, "B", req("status", {{"status", "here"}, {"practice", "Wavedash Training"}})).changed);
  CHECK(send(a, "B", req("status", {{"status", "away"}})).changed);   // the idle mark leaves it
  CHECK(a.state().player("B")->practice == "Wavedash Training" && a.state().player("A")->practice.empty());
  Lobby got;
  std::string why;
  CHECK(lobby_from(lobby_json(a.state()), &got, &why) && got.player("B")->practice == "Wavedash Training");
  CHECK(!send(a, "B", req("status", {{"status", "here"}, {"practice", std::string(kPracticeMax + 1, 'x')}})).refused.empty());
  CHECK(!send(a, "B", req("status", {{"status", "here"}, {"practice", 3}})).refused.empty());
  CHECK(send(a, "B", req("status", {{"status", "here"}, {"practice", ""}})).changed);
  CHECK(lobby_json(a.state()).dump().find("practice") == std::string::npos);
}

// A Training CE event's room (docs/training-ce-multiplayer-2026-12-22.md, "Online"): made from the event's select, the
// players asked to its ports, the CPUs it takes, its own stage, no winner.
static void test_event_room() {
  Rules r;
  r.mode = Mode::Time;
  r.event = event_code(1, 6);   // Attack on Shield: 4 ports, 1 CPU, Final Destination
  r.spectators = false;
  Rules back;
  CHECK(rules_from(json::parse(rules_json(r).dump()), &back, nullptr) && back.event == r.event);
  CHECK(rules_json(Rules()).dump().find("event") == std::string::npos);
  Rules bad = r;
  bad.event = event_code(2, 3);
  CHECK(!rules_valid(bad, nullptr));
  bad = r;
  bad.ports = 2;
  CHECK(!rules_valid(bad, nullptr));
  Authority a = make();
  a.create("EV", "A", "Ann", 16);
  for (const char* id : {"B", "C", "D"}) CHECK(send(a, id, req("hello", {{"name", id}})).changed);
  CHECK(send(a, "A", req("invite", {{"to", "D"}})).changed);
  CHECK(send(a, "D", req("inviteAnswer", {{"from", "A"}, {"yes", true}})).changed);   // Ann's group: not taken along by itself
  CHECK(send(a, "A", req("createRoom", {{"name", "Attack on Shield"}, {"rules", rules_json(r)}, {"port", 1},
      {"cpus", {{{"port", 0}, {"level", 3}, {"char", 2}, {"costume", 1}}, {{"port", 2}, {"level", 9}, {"char", 2}, {"costume", 0}}}},
      {"asks", {{{"to", "B"}, {"port", 3}}, {{"to", "A"}, {"port", 2}}, {{"to", "C"}, {"port", 1}}}}})).changed);
  const int id = a.state().rooms[0].id;
  const auto room = [&]() -> const Room& { return *a.state().room(id); };
  CHECK(a.state().joins.empty() && a.state().player("D")->room == -1);
  CHECK(room().seats[1].player == "A" && room().seats[0].kind == SeatKind::Cpu && room().seats[0].cpu_level == 3 && room().seats[0].character == 2);
  CHECK(room().seats[2].kind == SeatKind::Closed);   // one CPU, no more
  CHECK(!send(a, "A", req("seat", {{"room", id}, {"port", 2}, {"action", "cpu"}, {"level", 3}})).refused.empty());
  CHECK(room().asked.size() == 1 && room().asked[0].player == "B" && room().asked[0].port == 3);
  Lobby got;
  std::string why;
  CHECK(lobby_from(json::parse(lobby_json(a.state()).dump()), &got, &why) && got.rooms[0].asked.size() == 1 && got.rooms[0].asked[0].by == "A");
  // A no stands until it is taken away; the port can be asked again.
  CHECK(!send(a, "C", req("askAnswer", {{"room", id}, {"yes", true}})).refused.empty());
  CHECK(send(a, "B", req("askAnswer", {{"room", id}, {"yes", false}})).changed && room().asked[0].no);
  CHECK(!send(a, "B", req("askAnswer", {{"room", id}, {"yes", true}})).refused.empty());
  CHECK(send(a, "A", req("unask", {{"port", 3}})).changed && room().asked.empty());
  CHECK(send(a, "A", req("ask", {{"to", "B"}, {"port", 2}})).changed);
  CHECK(send(a, "A", req("ask", {{"to", "B"}, {"port", 3}})).changed && room().asked.size() == 1 && room().asked[0].port == 3);   // moved
  CHECK(!send(a, "A", req("ask", {{"to", "C"}, {"port", 0}})).refused.empty());
  CHECK(!send(a, "C", req("ask", {{"to", "D"}, {"port", 2}})).refused.empty());   // not in the event
  // Someone joining from the lobby's page takes the port nobody was asked to.
  CHECK(send(a, "C", req("joinRoom", {{"room", id}})).changed && a.state().port_of("C") == 2);
  CHECK(send(a, "B", req("askAnswer", {{"room", id}, {"yes", true}})).changed);
  CHECK(a.state().port_of("B") == 3 && room().asked.empty());
  CHECK(!send(a, "A", req("ask", {{"to", "B"}, {"port", 3}})).refused.empty());
  CHECK(send(a, "C", req("leaveRoom")).changed);
  CHECK(send(a, "B", req("leaveRoom")).changed);
  // Alone it can start (someone to practise on is there); its stage is its own. The match ends with no winner.
  CHECK(send(a, "A", req("pick", {{"room", id}, {"port", 1}, {"char", 9}, {"costume", 0}, {"team", 0}, {"handicap", 9}})).changed);
  CHECK(send(a, "A", req("ask", {{"to", "B"}, {"port", 3}})).changed);
  CHECK(send(a, "A", req("ready", {{"room", id}, {"on", true}})).changed);
  a.advance_ready_rooms();
  CHECK(room().phase == Phase::StageSelect && room().forced_stage == 32);
  CHECK(room().asked.size() == 1);   // an invitation doesn't hold the start up
  CHECK(send(a, "A", req("stage", {{"room", id}, {"stage", 32}})).changed);
  CHECK(room().phase == Phase::Match && room().setup.stage == 32);
  CHECK(send(a, "B", req("askAnswer", {{"room", id}, {"yes", true}})).changed && a.state().port_of("B") == 3);   // waits on the select
  CHECK(!plays_now(room(), "B"));
  CHECK(send(a, "A", req("matchEnd", {{"room", id}, {"match", room().setup.match_id}, {"winners", json::array()}})).changed);
  CHECK(room().phase == Phase::Css && a.state().port_of("A") == 1 && a.state().port_of("B") == 3 && room().last_winners.empty());
  // The Lab needs someone to practise on.
  CHECK(send(a, "C", req("createRoom", {{"name", "Lab"}, {"rules", [] { Rules l; l.mode = Mode::Time; l.event = event_code(1, 0); return rules_json(l); }()}})).changed);
  const int lab = a.state().player("C")->room;
  CHECK(send(a, "C", req("pick", {{"room", lab}, {"port", 0}, {"char", 9}, {"costume", 0}, {"team", 0}, {"handicap", 9}})).changed);
  CHECK(!start_blocker(a.state(), *a.state().room(lab)).empty());
  CHECK(send(a, "C", req("seat", {{"room", lab}, {"port", 1}, {"action", "cpu"}, {"level", 3}})).changed);
  CHECK(!send(a, "C", req("rules", {{"room", lab}, {"rules", rules_json(rules4())}})).refused.empty());
}

static void test_pieces() {
  // A big lobby: 64 players, 16 rooms of 6 ports, long names.
  Authority a = make();
  a.create("ABC", "conn-0000", "Owner", 64);
  for (int i = 1; i < 64; ++i) {
    char id[32], name[32];
    std::snprintf(id, sizeof id, "conn-%04d", i);
    std::snprintf(name, sizeof name, "Player number %02d xx", i);
    CHECK(send(a, id, req("hello", {{"name", name}})).changed);
  }
  CHECK(!send(a, "conn-9999", req("hello", {{"name", "late"}})).refused.empty());   // full
  for (int k = 0; k < 16; ++k) {
    char id[32];
    std::snprintf(id, sizeof id, "conn-%04d", k * 4);
    Rules r = rules4();
    r.ports = 6;
    r.random_stages = {2, 3, 8, 28, 31, 32};
    CHECK(send(a, id, req("createRoom", {{"name", "Room with a long name"}, {"rules", rules_json(r)}})).changed);
  }
  CHECK(send(a, "conn-0000", req("createRoom", {{"name", "x"}, {"rules", rules_json(rules4())}})).refused == "no more rooms");
  const std::vector<json> pieces = wire::state_pieces(a.state());
  CHECK(pieces.size() > 1);
  for (const json& p : pieces) {
    // As sent: YouGame's room frame to one connection, the longest kind.
    const json frame = {{"t", "msg"}, {"to", "conn-0000-a-long-connection-id-0123456789"}, {"d", p}};
    CHECK(frame.dump().size() <= wire::kFrameMax);
  }
  // Out of order, completes once.
  wire::Assembler as;
  Lobby got;
  std::string why;
  for (size_t i = pieces.size(); i-- > 1;) CHECK(!as.add(pieces[i], &got, &why) && why.empty());
  CHECK(as.add(pieces[0], &got, &why));
  CHECK(lobby_json(got) == lobby_json(a.state()));
  CHECK(got.players.size() == 64 && got.rooms.size() == 16);
  // The same revision again, or an older one: dropped.
  for (const json& p : pieces) CHECK(!as.add(p, &got, &why));
  // A newer revision in progress replaces an older one in progress.
  CHECK(send(a, "conn-0001", req("status", {{"status", "away"}})).changed);
  const std::vector<json> newer = wire::state_pieces(a.state());
  CHECK(send(a, "conn-0001", req("status", {{"status", "here"}})).changed);
  const std::vector<json> newest = wire::state_pieces(a.state());
  CHECK(!as.add(newer[0], &got, &why));
  for (size_t i = 0; i + 1 < newest.size(); ++i) CHECK(!as.add(newest[i], &got, &why));
  for (size_t i = 1; i < newer.size(); ++i) CHECK(!as.add(newer[i], &got, &why));   // older now: dropped
  CHECK(as.add(newest.back(), &got, &why));
  CHECK(got.rev == a.state().rev);
  // A damaged piece is refused with a reason.
  json bad = newest[0];
  bad["data"] = "@@@@";
  wire::Assembler as2;
  CHECK(!as2.add(bad, &got, &why) && !why.empty());
}

static void test_room_flow() {
  Authority a = make();
  a.create("XYZ", "A", "Alice", 8);
  CHECK(!send(a, "B", req("joinRoom", {{"room", 1}})).refused.empty());   // no hello yet
  CHECK(send(a, "B", req("hello", {{"name", "Bob"}})).sync);
  CHECK(send(a, "C", req("hello", {{"name", "Cid"}})).changed);
  CHECK(send(a, "D", req("hello", {{"name", "Dee"}})).changed);
  CHECK(!send(a, "D", req("hello", {{"name", "bad\nname"}})).refused.empty());

  CHECK(send(a, "A", req("createRoom", {{"name", "Friendlies"}, {"rules", rules_json(rules4())}})).changed);
  const int room = a.state().rooms.at(0).id;
  CHECK(a.state().port_of("A") == 0);
  CHECK(send(a, "B", req("joinRoom", {{"room", room}})).changed);
  CHECK(send(a, "C", req("joinRoom", {{"room", room}})).changed);
  CHECK(a.state().port_of("B") == 1 && a.state().port_of("C") == 2);

  // Ready (Start): only with a character.
  CHECK(send(a, "A", req("ready", {{"room", room}, {"on", true}})).refused == "pick a character first");
  CHECK(start_blocker(a.state(), *a.state().room(room)) == "Alice has no character");
  CHECK(send(a, "A", req("pick", {{"room", room}, {"port", 0}, {"char", 2}, {"costume", 1}, {"team", 0}})).changed);
  CHECK(send(a, "B", req("pick", {{"room", room}, {"port", 1}, {"char", kRandom}, {"costume", 0}, {"team", 0}})).changed);
  CHECK(send(a, "C", req("pick", {{"room", room}, {"port", 0}, {"char", 3}, {"costume", 0}, {"team", 0}})).refused == "not your port");
  CHECK(send(a, "C", req("pick", {{"room", room}, {"port", 2}, {"char", 26}, {"costume", 0}, {"team", 0}})).refused == "bad pick");
  CHECK(send(a, "C", req("pick", {{"room", room}, {"port", 2}, {"char", 9}, {"costume", 5 + 15}, {"team", 0}})).changed);              // the last costume a player can add
  CHECK(send(a, "C", req("pick", {{"room", room}, {"port", 2}, {"char", 9}, {"costume", 6 + 16}, {"team", 0}})).refused == "bad pick");
  CHECK(send(a, "C", req("pick", {{"room", room}, {"port", 2}, {"char", 9}, {"costume", 0}, {"team", 0}})).changed);
  // The name tag a player chose: their own port only, hex of up to 16 bytes, kept in the state's JSON.
  CHECK(send(a, "C", req("tag", {{"room", room}, {"port", 2}, {"tag", "82618261"}})).changed);
  CHECK(send(a, "C", req("tag", {{"room", room}, {"port", 2}, {"tag", "82618261"}})).changed == false);
  CHECK(send(a, "C", req("tag", {{"room", room}, {"port", 0}, {"tag", "41"}})).refused == "not your port");
  CHECK(send(a, "C", req("tag", {{"room", room}, {"port", 2}, {"tag", "4"}})).refused == "bad tag");
  CHECK(send(a, "C", req("tag", {{"room", room}, {"port", 2}, {"tag", "zz"}})).refused == "bad tag");
  CHECK(a.state().room(room)->seats[2].tag == "82618261");
  {
    Seat back;
    CHECK(seat_from(seat_json(a.state().room(room)->seats[2]), &back, nullptr) && back.tag == "82618261");
  }
  // A CPU on port 4: opening a port follows Close ports by (Owner here), so Bob can't, Alice can; its character by
  // Cid (anyone sets a CPU's, as in VS mode).
  CHECK(send(a, "B", req("seat", {{"room", room}, {"port", 3}, {"action", "cpu"}, {"level", 3}})).refused == "only the room's owner can open ports");
  CHECK(send(a, "A", req("seat", {{"room", room}, {"port", 3}, {"action", "cpu"}, {"level", 3}})).changed);
  CHECK(start_blocker(a.state(), *a.state().room(room)) == "A CPU has no character");
  CHECK(send(a, "C", req("pick", {{"room", room}, {"port", 3}, {"char", 16}, {"costume", 2}, {"team", 0}})).changed);

  // Someone in the settings holds the Start, even a player sitting out.
  CHECK(send(a, "D", req("joinRoom", {{"room", room}})).changed);
  CHECK(a.state().port_of("D") == -1);                                 // the room is full: sitting out
  CHECK(send(a, "D", req("status", {{"status", "portSettings"}})).changed);
  // Everyone ready: Dee in the settings still holds it.
  CHECK(ready_all(a, room).changed);
  CHECK(a.state().room(room)->phase == Phase::Css && a.state().room(room)->seats[0].ready);
  CHECK(start_blocker(a.state(), *a.state().room(room)) == "Dee is in the settings");
  // A pick takes that player's ready back; readying again.
  CHECK(send(a, "C", req("pick", {{"room", room}, {"port", 2}, {"char", 9}, {"costume", 1}, {"team", 0}})).changed);
  CHECK(!a.state().room(room)->seats[2].ready && a.state().room(room)->seats[0].ready);
  CHECK(send(a, "C", req("ready", {{"room", room}, {"on", true}})).changed);
  CHECK(send(a, "C", req("ready", {{"room", room}, {"on", true}})).changed == false);   // once

  // Closing a port: your own (sit out) yes; another player's only as the room's owner.
  CHECK(send(a, "C", req("seat", {{"room", room}, {"port", 1}, {"action", "close"}})).refused == "only the room's owner can close ports");

  // Dee leaves the settings: nothing holds the Start, everyone is ready: the stage select.
  CHECK(send(a, "D", req("status", {{"status", "here"}})).changed);
  CHECK(a.state().room(room)->phase == Phase::StageSelect);
  CHECK(send(a, "A", req("pick", {{"room", room}, {"port", 0}, {"char", 3}, {"costume", 0}, {"team", 0}})).refused == "not on the character select");
  CHECK(send(a, "C", req("stage", {{"room", room}, {"stage", 21}})).refused == "bad stage");
  CHECK(send(a, "C", req("stage", {{"room", room}, {"stage", 31}})).changed);   // Cid's pick arrives first
  CHECK(send(a, "A", req("stage", {{"room", room}, {"stage", 32}})).refused == "the stage is already chosen");
  const Room* r = a.state().room(room);
  CHECK(r->phase == Phase::Match && r->setup.stage == 31 && r->setup.seed == g_seed);
  CHECK(r->setup.seats.size() == 4 && r->setup.seats[3].kind == SeatKind::Cpu && r->setup.seats[3].cpu_level == 3);
  CHECK(r->setup.seats[1].character >= 0 && r->setup.seats[1].character < kCharacters && r->setup.seats[1].character != 19);
  CHECK(r->seats[1].character == kRandom);                              // the room keeps Random for the next game
  CHECK(a.state().player("A")->status == Status::InMatch && a.state().player("D")->status == Status::Here);
  // The setup survives the trip as everyone receives it.
  Lobby copy;
  std::string why;
  CHECK(lobby_from(json::parse(lobby_json(a.state()).dump()), &copy, &why));
  CHECK(setup_json(copy.room(room)->setup) == setup_json(r->setup));

  // Game End: each game reports as it comes back; the room leaves the match once every human is back, so the first
  // back can't start the next match while another is still on the results.
  const std::string match = r->setup.match_id;
  std::vector<std::string> humans;
  for (const Seat& s : r->setup.seats)
    if (s.kind == SeatKind::Human) humans.push_back(s.player);
  CHECK(humans.size() >= 2);
  CHECK(!send(a, "B", req("matchEnd", {{"room", room}, {"match", "someone-else"}})).changed);
  CHECK(send(a, humans[0], req("matchEnd", {{"room", room}, {"match", match}})).changed);
  CHECK(!send(a, humans[0], req("matchEnd", {{"room", room}, {"match", match}})).changed);   // once each
  CHECK(a.state().room(room)->phase == Phase::Match);
  CHECK(a.state().player(humans[0])->status == Status::Here && a.state().player(humans[1])->status == Status::InMatch);
  // Back on the select first: may ready (the room still waits for the others' results).
  CHECK(send(a, humans[0], req("ready", {{"room", room}, {"on", true}})).changed && a.state().room(room)->phase == Phase::Match);
  {
    // Back on the select while another is still on the results: picks and rules stand (they used to be put back).
    const int p0 = a.state().port_of(humans[0]), p1 = a.state().port_of(humans[1]);
    CHECK(p0 >= 0 && p1 >= 0);
    CHECK(send(a, humans[0], req("pick", {{"room", room}, {"port", p0}, {"char", 20}, {"costume", 0}, {"team", 0}})).changed);
    CHECK(send(a, humans[1], req("pick", {{"room", room}, {"port", p1}, {"char", 20}, {"costume", 0}, {"team", 0}})).refused ==
          "not on the character select");
    if (a.state().room(room)->owner == humans[0]) {
      Rules rr = a.state().room(room)->rules;
      rr.stocks = 2;
      CHECK(send(a, humans[0], req("rules", {{"room", room}, {"rules", rules_json(rr)}})).changed);
      CHECK(a.state().room(room)->rules.stocks == 2 && a.state().room(room)->setup.rules.stocks != 2);
    }
  }
  for (size_t i = 1; i < humans.size(); ++i)
    CHECK(send(a, humans[i], req("matchEnd", {{"room", room}, {"match", match}})).changed);
  CHECK(a.state().room(room)->phase == Phase::Css && a.state().room(room)->back.empty());
  for (const std::string& h : humans) CHECK(a.state().player(h)->status == Status::Here);
  CHECK(a.state().room(room)->seats[(size_t)a.state().port_of(humans[0])].character == 20);   // kept past the match

  // Random stage: drawn from the room's list.
  CHECK(ready_all(a, room).changed);
  g_seed = 7;
  CHECK(send(a, "A", req("stage", {{"room", room}, {"stage", kRandomStage}})).changed);
  CHECK(vs_stage(a.state().room(room)->setup.stage));
  // A player who leaves the room isn't waited for.
  {
    const Room* m = a.state().room(room);
    std::vector<std::string> hs;
    for (const Seat& s : m->setup.seats)
      if (s.kind == SeatKind::Human) hs.push_back(s.player);
    CHECK(send(a, hs[0], req("matchEnd", {{"room", room}, {"match", m->setup.match_id}})).changed);
    for (size_t i = 1; i + 1 < hs.size(); ++i)
      CHECK(send(a, hs[i], req("matchEnd", {{"room", room}, {"match", a.state().room(room)->setup.match_id}})).changed);
    CHECK(a.state().room(room)->phase == Phase::Match);
    CHECK(send(a, hs.back(), req("leaveRoom")).changed);
    CHECK(a.state().room(room)->phase == Phase::Css);
  }
}

// A match whose games could not connect (the window on the stage select): one of its players calls it off, and the
// room is back on its select as if the match had not been frozen.
static void test_match_off() {
  Authority a = make();
  a.create("XYZ", "A", "Alice", 8);
  CHECK(send(a, "B", req("hello", {{"name", "Bob"}})).sync);
  CHECK(send(a, "C", req("hello", {{"name", "Cid"}})).changed);
  CHECK(send(a, "A", req("createRoom", {{"name", "Friendlies"}, {"rules", rules_json(rules4())}})).changed);
  const int room = a.state().rooms.at(0).id;
  CHECK(send(a, "B", req("joinRoom", {{"room", room}})).changed);
  CHECK(send(a, "A", req("pick", {{"room", room}, {"port", 0}, {"char", 2}, {"costume", 0}, {"team", 0}})).changed);
  CHECK(send(a, "B", req("pick", {{"room", room}, {"port", 1}, {"char", 9}, {"costume", 0}, {"team", 0}})).changed);
  CHECK(send(a, "A", req("matchOff", {{"room", room}, {"match", "none"}})).changed == false);   // no match yet
  CHECK(ready_all(a, room).changed);
  if (a.state().room(room)->phase == Phase::StageSelect) CHECK(send(a, "A", req("stage", {{"room", room}, {"stage", 3}})).changed);
  CHECK(a.state().room(room)->phase == Phase::Match);
  const std::string match = a.state().room(room)->setup.match_id;
  const auto runs = a.state().room(room)->runs.size();
  CHECK(send(a, "C", req("matchOff", {{"room", room}, {"match", match}})).refused == "not in that room");
  CHECK(!send(a, "B", req("matchOff", {{"room", room}, {"match", "another"}})).changed);
  CHECK(a.state().room(room)->phase == Phase::Match);
  CHECK(send(a, "B", req("matchOff", {{"room", room}, {"match", match}})).changed);
  const Room* r = a.state().room(room);
  CHECK(r->phase == Phase::Css && r->setup.match_id.empty() && r->back.empty() && r->runs.size() == runs);
  CHECK(a.state().port_of("A") == 0 && a.state().port_of("B") == 1);   // nobody rotated
  CHECK(!r->seats[0].ready && !r->seats[1].ready);                      // everyone readies again
  CHECK(a.state().player("A")->status == Status::Here && a.state().player("B")->status == Status::Here);
  CHECK(!send(a, "A", req("matchOff", {{"room", room}, {"match", match}})).changed);   // once
  // A late Game End for it (an older build that gave up) changes nothing.
  CHECK(!send(a, "A", req("matchEnd", {{"room", room}, {"match", match}})).changed);
  // The next start is a new match; one that was played can't be called off.
  CHECK(ready_all(a, room).changed);
  if (a.state().room(room)->phase == Phase::StageSelect) CHECK(send(a, "A", req("stage", {{"room", room}, {"stage", 3}})).changed);
  CHECK(a.state().room(room)->phase == Phase::Match && a.state().room(room)->setup.match_id != match);
  const std::string next = a.state().room(room)->setup.match_id;
  CHECK(send(a, "A", req("matchEnd", {{"room", room}, {"match", next}})).changed);
  CHECK(send(a, "B", req("matchOff", {{"room", room}, {"match", next}})).refused == "the match was played");
}

static void test_rules_and_owners() {
  Authority a = make();
  a.create("R", "A", "Alice", 8);
  send(a, "B", req("hello", {{"name", "Bob"}}));
  send(a, "C", req("hello", {{"name", "Cid"}}));
  send(a, "A", req("createRoom", {{"name", "Doubles"}, {"rules", rules_json(rules4())}}));
  const int room = a.state().rooms.at(0).id;
  send(a, "B", req("joinRoom", {{"room", room}}));
  send(a, "C", req("joinRoom", {{"room", room}}));

  Rules teams = rules4();
  teams.teams = true;
  CHECK(send(a, "B", req("rules", {{"room", room}, {"rules", rules_json(teams)}})).refused == "only the room's owner can change the rules");
  teams.editors = Editors::Anyone;
  CHECK(send(a, "A", req("rules", {{"room", room}, {"rules", rules_json(teams)}})).changed);
  teams.friendly_fire = true;
  CHECK(send(a, "B", req("rules", {{"room", room}, {"rules", rules_json(teams)}})).changed);   // anyone now
  teams.editors = Editors::Owner;
  CHECK(send(a, "B", req("rules", {{"room", room}, {"rules", rules_json(teams)}})).refused == "only the room's owner can change who edits the rules");
  Rules bad = teams;
  bad.random_stages = {21};
  CHECK(send(a, "A", req("rules", {{"room", room}, {"rules", rules_json(bad)}})).refused == "bad rules: stages");
  bad = teams;
  bad.ports = 2;
  CHECK(send(a, "A", req("rules", {{"room", room}, {"rules", rules_json(bad)}})).refused == "port 3 is in use");
  json broken = rules_json(teams);
  broken["damage"] = 50;
  CHECK(send(a, "A", req("rules", {{"room", room}, {"rules", broken}})).refused.rfind("bad rules", 0) == 0);

  // Team Battle: everyone on one team can't start.
  for (int p = 0; p < 3; ++p) {
    const char* who = p == 0 ? "A" : p == 1 ? "B" : "C";
    CHECK(send(a, who, req("pick", {{"room", room}, {"port", p}, {"char", p + 1}, {"costume", 0}, {"team", 0}})).changed);
  }
  CHECK(ready_all(a, room).changed && a.state().room(room)->phase == Phase::Css);
  CHECK(start_blocker(a.state(), *a.state().room(room)) == "two teams are needed");
  CHECK(send(a, "C", req("pick", {{"room", room}, {"port", 2}, {"char", 3}, {"costume", 0}, {"team", 1}})).changed);
  CHECK(start_blocker(a.state(), *a.state().room(room)).empty());

  // Phillip on a CPU's port (the user, 2026-12-22): Cid chose him, so he runs on Cid's PC while Cid plays.
  CHECK(send(a, "C", req("seat", {{"room", room}, {"port", 2}, {"action", "phillip"}, {"ai", "*"}})).refused == "not a CPU's port");
  CHECK(send(a, "A", req("seat", {{"room", room}, {"port", 3}, {"action", "cpu"}, {"level", 9}})).changed);
  CHECK(send(a, "C", req("seat", {{"room", room}, {"port", 3}, {"action", "phillip"}, {"ai", "a\nb"}})).refused == "bad AI");
  CHECK(send(a, "C", req("seat", {{"room", room}, {"port", 3}, {"action", "phillip"}, {"ai", "@gm"}, {"like", "Zain"}})).changed);
  CHECK(send(a, "B", req("seat", {{"room", room}, {"port", 3}, {"action", "phillip"}, {"ai", "*"}})).refused == "not your Phillip");
  CHECK(send(a, "C", req("pick", {{"room", room}, {"port", 3}, {"char", 2}, {"costume", 0}, {"team", 1}})).changed);
  {
    const Room& q = *a.state().room(room);
    CHECK(is_phillip(q.seats[3]) && q.seats[3].ai_by == "C" && q.seats[3].like == "Zain");
    CHECK(phillip_machine(q.seats, q.seats[3]) == "C");
    CHECK(start_blocker(a.state(), q) == "Phillip's AI is downloading");
    std::vector<Seat> seats = q.seats;
    seats[2].kind = SeatKind::Out;                  // Cid sits out: the first fighter's PC runs him
    CHECK(phillip_machine(seats, seats[3]) == "A");
    seats[1].player = "C/g2";                       // a guest of Cid's plays: Cid's PC again
    CHECK(phillip_machine(seats, seats[3]) == "C");
    const std::string key = phillip_key(q.seats, q.seats[3]);
    CHECK(send(a, "A", req("seat", {{"room", room}, {"port", 3}, {"action", "aiState"}, {"for", key}, {"pct", 100}})).refused == "not on this PC");
    CHECK(!send(a, "C", req("seat", {{"room", room}, {"port", 3}, {"action", "aiState"}, {"for", "C|*|2"}, {"pct", 100}})).changed);
    CHECK(send(a, "C", req("seat", {{"room", room}, {"port", 3}, {"action", "aiState"}, {"for", key}, {"pct", -1}})).changed);
    CHECK(start_blocker(a.state(), *a.state().room(room)) == "Phillip's AI didn't download");
    CHECK(send(a, "C", req("seat", {{"room", room}, {"port", 3}, {"action", "aiState"}, {"for", key}, {"pct", 100}})).changed);
    CHECK(start_blocker(a.state(), *a.state().room(room)).empty());
    Lobby back;                                     // over the wire and back
    std::string why;
    CHECK(lobby_from(lobby_json(a.state()), &back, &why) && lobby_json(back) == lobby_json(a.state()));
  }
  CHECK(machine_of("C/p4") == "C" && machine_of("C/g2") == "C" && machine_of("C") == "C" && phillip_id("C", 3) == "C/p4");
  // Another fighter for him: his AI is asked about again.
  CHECK(send(a, "C", req("pick", {{"room", room}, {"port", 3}, {"char", 9}, {"costume", 0}, {"team", 1}})).changed);
  CHECK(start_blocker(a.state(), *a.state().room(room)) == "Phillip's AI is downloading");
  for (const char* who : {"A", "B"}) CHECK(send(a, who, req("ready", {{"room", room}, {"on", false}})).changed);   // (or the room starts without Cid)
  CHECK(send(a, "C", req("leaveRoom")).changed);
  // He leaves with Cid: Melee's CPU has the port again.
  CHECK(a.state().room(room)->seats[3].kind == SeatKind::Cpu && !is_phillip(a.state().room(room)->seats[3]) && a.state().room(room)->seats[2].kind == SeatKind::Closed);
  CHECK(send(a, "A", req("seat", {{"room", room}, {"port", 3}, {"action", "close"}})).changed);

  // Moving ports and sitting out.
  CHECK(send(a, "B", req("seat", {{"room", room}, {"port", 3}, {"action", "take"}})).changed);
  CHECK(a.state().port_of("B") == 3 && a.state().room(room)->seats[1].kind == SeatKind::Closed);
  CHECK(send(a, "B", req("seat", {{"room", room}, {"port", 0}, {"action", "take"}})).refused == "that port is taken");
  CHECK(send(a, "B", req("seat", {{"room", room}, {"port", 3}, {"action", "leave"}})).changed);
  CHECK(a.state().port_of("B") == 3 && a.state().room(room)->seats[3].kind == SeatKind::Out);   // sitting out keeps the port
  CHECK(send(a, "B", req("seat", {{"room", room}, {"port", 3}, {"action", "take"}})).changed);
  CHECK(a.state().room(room)->seats[3].kind == SeatKind::Human);

  // The room's owner leaves the room: the next player owns it. The lobby's owner leaves: the next owns it.
  CHECK(send(a, "A", req("leaveRoom")).changed);
  CHECK(a.state().room(room)->owner == "B");
  CHECK(send(a, "C", req("kick", {{"player", "B"}})).refused == "only the room's owner can do that");
  CHECK(next_owner(a.state(), "A") == "B");
  CHECK(a.remove_player("A").changed);
  CHECK(a.state().owner == "B" && a.state().players.size() == 2);
  // B's game takes over from the last state it received.
  Authority b = make();
  b.adopt(a.state(), "B");
  CHECK(b.state().owner == "B" && b.state().rev == a.state().rev + 1);
  CHECK(send(b, "B", req("kick", {{"player", "C"}})).changed);           // the lobby's owner: out of the lobby
  CHECK(b.state().players.size() == 1);
  CHECK(b.state().rooms.size() == 1);                                     // B still in the room
  CHECK(send(b, "B", req("leaveRoom")).changed);
  CHECK(b.state().rooms.empty());                                         // an empty room goes away
}

static void test_bad_input() {
  Authority a = make();
  a.create("Q", "A", "Alice", 4);
  CHECK(!send(a, "A", json::object()).refused.empty());
  CHECK(send(a, "A", req("dance")).refused == "unknown request");
  CHECK(!send(a, "A", req("status", {{"status", "napping"}})).refused.empty());
  CHECK(send(a, "A", req("ready", {{"room", 99}, {"on", true}})).refused == "not in that room");
  CHECK(wire::op_of(json{{"t", "crt.lobby"}, {"v", 2}, {"op", "state"}}).empty());
  CHECK(wire::op_of(json{{"t", "yg.mu.lobby"}, {"v", 1}, {"op", "state"}}).empty());
  // A state naming a seat player who isn't in the lobby is refused.
  send(a, "A", req("createRoom", {{"name", "r"}, {"rules", rules_json(rules4())}}));
  json s = lobby_json(a.state());
  s["rooms"][0]["seats"][1] = {{"kind", "human"}, {"player", "ghost"}, {"char", 1}, {"costume", 0}, {"team", 0}};
  Lobby l;
  std::string why;
  CHECK(!lobby_from(s, &l, &why) && why == "seat player unknown");
  s = lobby_json(a.state());
  s["owner"] = "nobody";
  CHECK(!lobby_from(s, &l, &why) && why == "owner");
}

// Room Rules (the mockup, 2026-12-19): the tab's cycle, who closes ports, the game mode and sets.
static void test_room_rules() {
  Authority a = make();
  a.create("R", "A", "Alice", 8);
  send(a, "B", req("hello", {{"name", "Bob"}}));
  send(a, "C", req("hello", {{"name", "Cid"}}));
  Rules r0 = rules4();
  CHECK(send(a, "A", req("createRoom", {{"name", "r"}, {"rules", rules_json(r0)}})).changed);
  const int room = a.state().rooms[0].id;
  CHECK(send(a, "B", req("joinRoom", {{"room", room}})).changed);
  CHECK(send(a, "C", req("joinRoom", {{"room", room}})).changed);
  const auto seat = [&](int port) { return a.state().room(room)->seats[(size_t)port]; };

  // Custom Rules' Stage Selection (0-4) and an endless time, as vanilla's rules screen allows.
  {
    Rules t = rules4();
    t.stage_select = 3;
    t.mode = Mode::Time;
    t.time_minutes = 0;
    CHECK(rules_valid(t, nullptr));
    Rules back;
    CHECK(rules_from(rules_json(t), &back, nullptr) && back.stage_select == 3 && back.time_minutes == 0);
    t.stage_select = 6;
    CHECK(!rules_valid(t, nullptr));
    json old = rules_json(rules4());
    old.erase("stageSel");   // rules from before the field: Any
    CHECK(rules_from(old, &back, nullptr) && back.stage_select == 0);
    // Only the room's editors change them: here the owner (Rules & mode by: Owner).
    Rules u = rules4();
    u.stage_select = 2;
    CHECK(!send(a, "B", req("rules", {{"room", room}, {"rules", rules_json(u)}})).changed);
    CHECK(send(a, "A", req("rules", {{"room", room}, {"rules", rules_json(u)}})).changed);
    CHECK(a.state().room(room)->rules.stage_select == 2);
    // The time limit follows the same rule in Tennis Mode too (the user, 2026-12-22: "it should respect the room rules").
    Rules w = u;
    w.special = Special::Tennis;
    CHECK(send(a, "A", req("rules", {{"room", room}, {"rules", rules_json(w)}})).changed);
    w.time_minutes = 5;
    CHECK(!send(a, "B", req("rules", {{"room", room}, {"rules", rules_json(w)}})).changed);
    CHECK(send(a, "A", req("rules", {{"room", room}, {"rules", rules_json(w)}})).changed);
    w.editors = Editors::Anyone;
    CHECK(send(a, "A", req("rules", {{"room", room}, {"rules", rules_json(w)}})).changed);
    w.time_minutes = 6;
    CHECK(send(a, "B", req("rules", {{"room", room}, {"rules", rules_json(w)}})).changed);
    CHECK(send(a, "A", req("rules", {{"room", room}, {"rules", rules_json(u)}})).changed);
  }

  // Room Rules' own rows: stage choice, first strike, spectators, joining (2026-12-20).
  {
    Rules t = rules4();
    CHECK(t.stage_choice == StageChoice::Pick && t.first_strike == FirstStrike::Random && t.spectators && t.joining);
    t.stage_select = 5;
    t.first_strike = FirstStrike::Loser;
    t.spectators = false;
    t.joining = false;
    Rules back;
    CHECK(rules_from(rules_json(t), &back, nullptr) && back.stage_select == 5 &&
          back.first_strike == FirstStrike::Loser && !back.spectators && !back.joining);
    json bad = rules_json(t);
    bad["firstStrike"] = 3;
    CHECK(!rules_from(bad, &back, nullptr));
    bad = rules_json(t);
    bad["joining"] = 1;   // not a boolean
    CHECK(!rules_from(bad, &back, nullptr));
    json old = rules_json(rules4());
    for (const char* k : {"stageChoice", "firstStrike", "spectators", "joining"}) old.erase(k);
    CHECK(rules_from(old, &back, nullptr) && back.stage_choice == StageChoice::Pick && back.spectators && back.joining);

    const Rules before = a.state().room(room)->rules;
    Rules anyone = before;
    anyone.editors = Editors::Anyone;
    CHECK(send(a, "A", req("rules", {{"room", room}, {"rules", rules_json(anyone)}})).changed);
    // An editor who isn't the room's owner changes the set and the stage choice, not who may join.
    Rules u = anyone;
    u.set = SetLength::BestOf3;
    u.stage_select = 5;
    CHECK(send(a, "B", req("rules", {{"room", room}, {"rules", rules_json(u)}})).changed);
    CHECK(a.state().room(room)->rules.set == SetLength::BestOf3 && a.state().room(room)->rules.stage_select == 5);
    u.joining = false;
    CHECK(send(a, "B", req("rules", {{"room", room}, {"rules", rules_json(u)}})).refused == "only the room's owner can open or close the room");
    // The owner closes the room: nobody else gets in, those inside stay.
    CHECK(send(a, "A", req("rules", {{"room", room}, {"rules", rules_json(u)}})).changed);
    send(a, "D", req("hello", {{"name", "Dee"}}));
    CHECK(send(a, "D", req("joinRoom", {{"room", room}})).refused == "the room is closed");
    CHECK(a.state().player("D") != nullptr && a.state().player("D")->room == -1);
    CHECK(a.state().player("B")->room == room);
    CHECK(send(a, "A", req("rules", {{"room", room}, {"rules", rules_json(before)}})).changed);
    // Room name: the room's owner's; never blank or too long.
    CHECK(send(a, "B", req("renameRoom", {{"room", room}, {"name", "Mine"}})).refused == "only the room's owner can rename it");
    CHECK(send(a, "A", req("renameRoom", {{"room", room}, {"name", "   "}})).refused == "bad room name");
    CHECK(send(a, "A", req("renameRoom", {{"room", room}, {"name", std::string(25, 'x')}})).refused == "bad room name");
    CHECK(send(a, "A", req("renameRoom", {{"room", room}, {"name", "Friday Netplay"}})).changed);
    CHECK(a.state().room(room)->name == "Friday Netplay");
    CHECK(send(a, "D", req("renameRoom", {{"room", room}, {"name", "x"}})).refused == "not in that room");
    CHECK(a.state().room(room)->rules.joining && a.state().room(room)->rules.editors == before.editors);
  }

  // The HMN button: tapped, sitting out (the pick kept) and back; held, their own CPU; from it, back to playing.
  CHECK(send(a, "B", req("pick", {{"room", room}, {"port", 1}, {"char", 9}, {"costume", 1}, {"team", 0}})).changed);
  CHECK(send(a, "B", req("seat", {{"room", room}, {"port", 1}, {"action", "cpu"}, {"level", 9}})).changed);
  CHECK(seat(1).kind == SeatKind::Cpu && seat(1).player == "B" && seat(1).cpu_level == 9 && seat(1).character == 9);
  CHECK(a.state().port_of("B") == 1);
  CHECK(send(a, "B", req("seat", {{"room", room}, {"port", 1}, {"action", "tab"}})).changed);
  CHECK(seat(1).kind == SeatKind::Human && seat(1).player == "B" && seat(1).character == 9);
  CHECK(send(a, "B", req("seat", {{"room", room}, {"port", 1}, {"action", "tab"}})).changed);
  CHECK(seat(1).kind == SeatKind::Out && seat(1).player == "B" && seat(1).character == 9);
  CHECK(send(a, "B", req("seat", {{"room", room}, {"port", 1}, {"action", "tab"}})).changed);
  CHECK(seat(1).kind == SeatKind::Human && seat(1).player == "B");
  CHECK(send(a, "C", req("seat", {{"room", room}, {"port", 1}, {"action", "tab"}})).refused == "not your port");
  // The game's own order today: leave (sit out), then cpu on it: their own CPU.
  CHECK(send(a, "B", req("seat", {{"room", room}, {"port", 1}, {"action", "leave"}})).changed);
  CHECK(send(a, "B", req("seat", {{"room", room}, {"port", 1}, {"action", "cpu"}, {"level", 4}})).changed);
  CHECK(seat(1).kind == SeatKind::Cpu && seat(1).player == "B" && seat(1).cpu_level == 4);
  CHECK(send(a, "B", req("seat", {{"room", room}, {"port", 1}, {"action", "take"}})).changed);

  // A sitting-out port is not in the match and doesn't block Start.
  CHECK(send(a, "A", req("pick", {{"room", room}, {"port", 0}, {"char", 2}, {"costume", 0}, {"team", 0}})).changed);
  CHECK(send(a, "C", req("pick", {{"room", room}, {"port", 2}, {"char", 3}, {"costume", 0}, {"team", 0}})).changed);
  CHECK(send(a, "C", req("seat", {{"room", room}, {"port", 2}, {"action", "leave"}})).changed);
  CHECK(start_blocker(a.state(), *a.state().room(room)).empty());

  // Close ports by: Owner. Cid can't close the room owner's CPU; Alice (the room's owner) can.
  CHECK(send(a, "C", req("seat", {{"room", room}, {"port", 3}, {"action", "cpu"}})).refused == "only the room's owner can open ports");
  CHECK(send(a, "A", req("seat", {{"room", room}, {"port", 3}, {"action", "cpu"}})).changed);
  // A CPU added on a free port is nobody's: only the room's owner closes it while the room says Owner.
  CHECK(send(a, "C", req("seat", {{"room", room}, {"port", 3}, {"action", "close"}})).refused == "only the room's owner can close ports");
  CHECK(send(a, "B", req("seat", {{"room", room}, {"port", 3}, {"action", "close"}})).refused == "only the room's owner can close ports");
  CHECK(send(a, "B", req("seat", {{"room", room}, {"port", 2}, {"action", "close"}})).refused == "only the room's owner can close ports");
  CHECK(send(a, "A", req("seat", {{"room", room}, {"port", 3}, {"action", "close"}})).changed);
  CHECK(send(a, "A", req("seat", {{"room", room}, {"port", 3}, {"action", "cpu"}})).changed);
  // Only the room's owner changes who closes ports; then anyone may.
  Rules r1 = a.state().room(room)->rules;
  r1.ports_by = Editors::Anyone;
  r1.editors = Editors::Anyone;
  CHECK(send(a, "A", req("rules", {{"room", room}, {"rules", rules_json(r1)}})).changed);
  CHECK(send(a, "B", req("seat", {{"room", room}, {"port", 3}, {"action", "close"}})).changed);
  Rules r2 = r1;
  r2.ports_by = Editors::Owner;
  CHECK(send(a, "B", req("rules", {{"room", room}, {"rules", rules_json(r2)}})).refused == "only the room's owner can change who closes ports");

  // Rules & mode by: Anyone lets Bob change the game mode and the room's rows.
  Rules r3 = r1;
  r3.special = Special::Giant;
  r3.set = SetLength::BestOf3;
  r3.rotation = Rotation::OwnerStays;
  CHECK(send(a, "B", req("rules", {{"room", room}, {"rules", rules_json(r3)}})).changed);
  CHECK(a.state().room(room)->rules.special == Special::Giant && a.state().room(room)->rules.rotation == Rotation::OwnerStays);
  // The new fields survive the state's JSON; a rules object without them keeps the defaults.
  Lobby back;
  std::string why;
  CHECK(lobby_from(json::parse(lobby_json(a.state()).dump()), &back, &why));
  CHECK(back.room(room)->rules.set == SetLength::BestOf3 && back.room(room)->seats[2].kind == SeatKind::Out);
  json old = rules_json(r0);
  for (const char* k : {"portsBy", "special", "set", "next", "nextWins"}) old.erase(k);
  Rules plain;
  CHECK(rules_from(old, &plain, &why) && plain.special == Special::Melee && plain.set == SetLength::Off);
  json bad = rules_json(r3);
  bad["special"] = 10;   // War Mode
  CHECK(rules_from(bad, &plain, &why) && plain.special == Special::War);
  bad["special"] = 11;   // Tennis Mode
  CHECK(rules_from(bad, &plain, &why) && plain.special == Special::Tennis);
  bad["special"] = 13;   // Turbo Mode
  CHECK(rules_from(bad, &plain, &why) && plain.special == Special::Turbo);
  bad["special"] = 14;   // Volleyball Mode
  CHECK(rules_from(bad, &plain, &why) && plain.special == Special::Volleyball);
  bad["special"] = 15;   // Stadium
  CHECK(rules_from(bad, &plain, &why) && plain.special == Special::Stadium);
  // Smashketball and Soccer: played to Rules::goals, 10 when an older message has none; the stocks are their own.
  CHECK(plain.goals == 10 && !rules_json(plain).count("goals") && !goals_mode(plain.special));
  for (Special s : {Special::Smashketball, Special::Soccer}) {
    Rules g = r3;
    g.special = s;
    g.goals = 7;
    CHECK(rules_from(json::parse(rules_json(g).dump()), &plain, &why) && goals_mode(plain.special) && plain.special == s);
    CHECK(plain.goals == 7 && plain.stocks == r3.stocks && plain.mode == r3.mode);
    for (int wrong : {0, 100}) {
      json w = rules_json(g);
      w["goals"] = wrong;
      CHECK(!rules_from(w, &plain, &why));
    }
  }
  // King of the Hill: held for Rules::hold seconds, 30 when an older message has none; on any stage.
  {
    Rules g = r3;
    g.special = Special::KingOfTheHill;
    CHECK(rules_from(json::parse(rules_json(g).dump()), &plain, &why) && plain.hold == 30 && !rules_json(g).count("hold"));
    CHECK(hold_mode(plain.special) && !goals_mode(plain.special) && special_stage(plain.special) < 0);
    g.hold = 45;
    CHECK(rules_from(json::parse(rules_json(g).dump()), &plain, &why) && plain.hold == 45 && plain.stocks == r3.stocks && plain.goals == r3.goals);
    for (int wrong : {0, 100}) {
      json w = rules_json(g);
      w["hold"] = wrong;
      CHECK(!rules_from(w, &plain, &why));
    }
  }
  // Random Knockback: the room's own rules, on any stage.
  bad["special"] = 20;
  CHECK(rules_from(bad, &plain, &why) && plain.special == Special::RandomKnockback);
  CHECK(!hold_mode(plain.special) && !goals_mode(plain.special) && special_stage(plain.special) < 0);
  // Hazard Mode: Tennis's points, on any stage it has a place for.
  bad["special"] = 21;
  CHECK(rules_from(bad, &plain, &why) && plain.special == Special::Hazard);
  CHECK(!hold_mode(plain.special) && !goals_mode(plain.special) && special_stage(plain.special) < 0);
  bad["special"] = kSpecials;
  CHECK(!rules_from(bad, &plain, &why));
  bad = rules_json(r3);
  bad["nextWins"] = 1;
  CHECK(!rules_from(bad, &plain, &why));

  // Close ports by: Anyone lets Bob close another player's port too; they stay in the room, sitting out.
  CHECK(a.state().room(room)->rules.ports_by == Editors::Anyone);
  // Another player's port cycles between sitting out and playing, the player kept on it (Cid sits out here).
  CHECK(a.state().room(room)->seats[2].kind == SeatKind::Out && a.state().room(room)->seats[2].player == "C");
  CHECK(send(a, "B", req("seat", {{"room", room}, {"port", 2}, {"action", "close"}})).changed);
  CHECK(a.state().room(room)->seats[2].kind == SeatKind::Human && a.state().room(room)->seats[2].player == "C" &&
        a.state().player("C")->room == room);
  CHECK(send(a, "B", req("seat", {{"room", room}, {"port", 2}, {"action", "close"}})).changed);
  CHECK(a.state().room(room)->seats[2].kind == SeatKind::Out);

  // Status: the new screens block Start; Away doesn't.
  CHECK(send(a, "B", req("status", {{"status", "gameMode"}})).changed);
  CHECK(start_blocker(a.state(), *a.state().room(room)) == "Bob is in the settings");
  CHECK(send(a, "B", req("status", {{"status", "away"}})).changed);
  CHECK(start_blocker(a.state(), *a.state().room(room)).empty());
  CHECK(send(a, "B", req("status", {{"status", "here"}})).changed);

  // Sets: test_sets.

  // Leaving takes their own CPU and their sitting-out port with them.
  CHECK(send(a, "B", req("seat", {{"room", room}, {"port", 1}, {"action", "cpu"}})).changed);
  CHECK(send(a, "B", req("leaveRoom")).changed);
  CHECK(send(a, "C", req("leaveRoom")).changed);
  CHECK(seat(1).kind == SeatKind::Closed && seat(2).kind == SeatKind::Closed);
}


// Striking (Room Rules' Stage choice: Strike, 2026-12-20): two sides take turns hiding stages, 1 then 2 each.
// Stage Selection in a room (the user, 2026-12-20): the room runs vanilla's Random, Ordered, Turns and Loser's pick.
static void test_stage_selection() {
  Authority a = make();
  a.create("S", "A", "Alice", 8);
  send(a, "B", req("hello", {{"name", "Bob"}}));
  send(a, "C", req("hello", {{"name", "Cid"}}));
  Rules r0 = rules4();
  r0.stage_select = 3;   // Turns
  CHECK(send(a, "A", req("createRoom", {{"name", "t"}, {"rules", rules_json(r0)}})).changed);
  const int room = a.state().rooms[0].id;
  CHECK(send(a, "B", req("joinRoom", {{"room", room}})).changed);
  CHECK(send(a, "C", req("joinRoom", {{"room", room}})).changed);
  for (const char* p : {"A", "B", "C"})
    CHECK(send(a, p, req("pick", {{"room", room}, {"port", a.state().port_of(p)}, {"char", 2}, {"costume", 0}, {"team", 0}})).changed);
  const Room* r = a.state().room(room);
  const int pa = a.state().port_of("A"), pb = a.state().port_of("B"), pc = a.state().port_of("C");
  CHECK(pa < pb && pb < pc);
  // Turns: the first port picks, then the next each match, round again.
  CHECK(ready_all(a, room).changed && r->phase == Phase::StageSelect && r->pick_port == pa && r->forced_stage < 0);
  CHECK(send(a, "B", req("stage", {{"room", room}, {"stage", 31}})).refused == "not your pick");
  {
    Lobby copy;   // everyone sees who picks
    CHECK(lobby_from(json::parse(lobby_json(a.state()).dump()), &copy, nullptr) && copy.room(room)->pick_port == pa);
  }
  CHECK(send(a, "A", req("stage", {{"room", room}, {"stage", 31}})).changed && r->phase == Phase::Match && r->setup.stage == 31);
  CHECK(r->pick_port == -1 && r->turn_port == pa);
  CHECK(all_back(a, room, json::array({pa})));
  CHECK(ready_all(a, room).changed && r->pick_port == pb);
  CHECK(send(a, "B", req("stage", {{"room", room}, {"stage", 32}})).changed && r->setup.stage == 32);
  CHECK(all_back(a, room, json::array({pa})));
  CHECK(ready_all(a, room).changed && r->pick_port == pc);
  CHECK(send(a, "C", req("stage", {{"room", room}, {"stage", 8}})).changed);
  CHECK(all_back(a, room, json::array({pc})));
  CHECK(ready_all(a, room).changed && r->pick_port == pa);   // round again
  // B backs out: no one picks until the room is on the stage select again.
  CHECK(send(a, "B", req("unstart", {{"room", room}})).changed && r->pick_port == -1);
  // Loser's pick: one who didn't win the last match (C won the last above).
  Rules r1 = r->rules;
  r1.stage_select = 4;
  CHECK(send(a, "A", req("rules", {{"room", room}, {"rules", rules_json(r1)}})).changed);
  CHECK(ready_all(a, room).changed && r->pick_port == pa);   // A and B lost; the first of them
  CHECK(send(a, "C", req("stage", {{"room", room}, {"stage", 8}})).refused == "not your pick");
  CHECK(send(a, "A", req("stage", {{"room", room}, {"stage", 8}})).changed);
  CHECK(all_back(a, room, json::array({pa})));
  CHECK(ready_all(a, room).changed && r->pick_port == pb);   // A won: B is the first loser
  CHECK(send(a, "B", req("stage", {{"room", room}, {"stage", 2}})).changed);
  CHECK(all_back(a, room, json::array({pb})));
  // Random: the room draws from its list; anyone's pick starts the room's stage.
  r1.stage_select = 1;
  r1.random_stages = {31, 32};
  CHECK(send(a, "A", req("rules", {{"room", room}, {"rules", rules_json(r1)}})).changed);
  CHECK(ready_all(a, room).changed && r->pick_port == -1 && (r->forced_stage == 31 || r->forced_stage == 32));
  const int drawn = r->forced_stage;
  CHECK(send(a, "C", req("stage", {{"room", room}, {"stage", 2}})).changed && r->setup.stage == drawn);
  CHECK(all_back(a, room));
  // Ordered: the list in order, from where the room was, round again.
  r1.stage_select = 2;
  r1.random_stages = {2, 8, 31};
  CHECK(send(a, "A", req("rules", {{"room", room}, {"rules", rules_json(r1)}})).changed);
  int want[4] = {2, 8, 31, 2};
  for (int k = 0; k < 4; ++k) {
    CHECK(ready_all(a, room).changed && r->forced_stage == want[k]);
    CHECK(send(a, "B", req("stage", {{"room", room}, {"stage", 32}})).changed && r->setup.stage == want[k]);
    CHECK(all_back(a, room));
  }
  // Volleyball, Smashketball and Soccer have one court: whatever the Stage Selection, nobody picks or strikes, and
  // Ordered's place stays.
  const int ordered = r->ordered;
  for (int k = 0; k < 12; ++k) {
    r1.stage_select = std::vector<int>{2, 0, 3, 5}[(size_t)k % 4];
    r1.special = k < 4 ? Special::Volleyball : k < 8 ? Special::Smashketball : Special::Soccer;
    CHECK(send(a, "A", req("rules", {{"room", room}, {"rules", rules_json(r1)}})).changed);
    CHECK(ready_all(a, room).changed && r->pick_port == -1 && r->forced_stage == kVolleyballStage && !r->strike.on);
    CHECK(send(a, "C", req("stage", {{"room", room}, {"stage", 2}})).changed && r->setup.stage == kVolleyballStage);
    CHECK(all_back(a, room) && r->ordered == ordered);
  }
  r1.special = Special::Melee;
  // Hazard Mode: never one of the five stages that go past, whether the room draws, orders or a player picks it.
  r1.special = Special::Hazard;
  for (int k = 0; k < 40; ++k) {
    r1.stage_select = std::vector<int>{0, 1, 2, 0}[(size_t)k % 4];
    r1.random_stages = k < 20 ? std::vector<int>{10, 11, 23, 31, 24, 25, 2} : std::vector<int>{};
    send(a, "A", req("rules", {{"room", room}, {"rules", rules_json(r1)}}));
    CHECK(ready_all(a, room).changed);
    CHECK(send(a, "C", req("stage", {{"room", room}, {"stage", k & 1 ? 10 : -1}})).changed);
    CHECK(vs_stage(r->setup.stage) && stage_fits(Special::Hazard, r->setup.stage));
    CHECK(all_back(a, room));
  }
  r1.special = Special::Melee;
  r1.random_stages = rules4().random_stages;
  // Any: the first pick wins, as before.
  r1.stage_select = 0;
  CHECK(send(a, "A", req("rules", {{"room", room}, {"rules", rules_json(r1)}})).changed);
  CHECK(ready_all(a, room).changed && r->pick_port == -1 && r->forced_stage == -1 && !r->strike.on);
  CHECK(send(a, "C", req("stage", {{"room", room}, {"stage", 3}})).changed && r->setup.stage == 3);
  // Strike is Stage Selection's 5; Room Rules' old Stage choice reads as it.
  Rules back;
  json old = rules_json(rules4());
  old.erase("stageSel");
  old["stageChoice"] = 1;
  CHECK(rules_from(old, &back, nullptr) && back.stage_select == 5 && back.stage_choice == StageChoice::Strike);
}

// Stadium: people alone take turns. CPUs sit out, it needs two people, its stage is its own.
static void test_stadium() {
  Authority a = make();
  a.create("T", "A", "Ann", 8);
  send(a, "B", req("hello", {{"name", "Bob"}}));
  Rules r0 = rules4();
  r0.special = Special::Stadium;
  r0.stage_select = 5;
  r0.teams = true;   // means nothing here: both on one team can still start
  CHECK(send(a, "A", req("createRoom", {{"name", "t"}, {"rules", rules_json(r0)}})).changed);
  const int room = a.state().rooms[0].id;
  const Room* r = a.state().room(room);
  CHECK(send(a, "A", req("pick", {{"room", room}, {"port", 0}, {"char", 2}, {"costume", 0}, {"team", 0}})).changed);
  CHECK(send(a, "A", req("seat", {{"room", room}, {"port", 2}, {"action", "cpu"}, {"level", 3}})).changed);
  CHECK(r->seats[2].kind == SeatKind::Cpu && start_blocker(a.state(), *r) == "two players are needed");
  CHECK(send(a, "B", req("joinRoom", {{"room", room}})).changed);
  CHECK(send(a, "B", req("pick", {{"room", room}, {"port", 1}, {"char", 9}, {"costume", 0}, {"team", 0}})).changed);
  CHECK(start_blocker(a.state(), *r).empty());
  CHECK(ready_all(a, room).changed);
  CHECK(r->phase == Phase::StageSelect && r->forced_stage == kStadiumStage && !r->strike.on);
  CHECK(send(a, "B", req("stage", {{"room", room}, {"stage", 2}})).changed);
  CHECK(r->phase == Phase::Match && r->setup.stage == kStadiumStage && r->setup.seats[2].kind == SeatKind::Closed);
  CHECK(r->setup.seats[0].kind == SeatKind::Human && r->setup.seats[1].kind == SeatKind::Human);
  CHECK(all_back(a, room, json::array({1})));
}

// Ironman: the lines, the run and its end, whoever comes and goes (docs/ironman-mode-2026-12-24.md).
static Lobby trip(const Lobby& l) {
  Lobby out;
  std::string why;
  if (!lobby_from(json::parse(lobby_json(l).dump()), &out, &why)) { std::printf("lobby_from: %s\n", why.c_str()); std::exit(1); }
  return out;
}
static void iron_sane(const Lobby& l, const Room& r) {
  CHECK(r.iron.rows.size() == r.seats.size());
  for (size_t i = 0; i < r.seats.size(); ++i) {
    const IronRow& w = r.iron.rows[i];
    if (!w.on) continue;
    CHECK(fights(r.seats[i].kind) && w.who == r.seats[i].player && w.count == r.rules.iron_count && (int)w.line.size() == w.count);
    CHECK(std::set<int>(w.line.begin(), w.line.end()).size() == w.line.size() && !std::count(w.line.begin(), w.line.end(), 19));
    CHECK(w.at < w.count || w.out);
    if (w.live()) CHECK(r.seats[i].character == w.line[(size_t)w.at]);
    for (size_t k = 0; k < i; ++k)
      if (w.live() && r.iron.rows[k].live()) CHECK(r.seats[i].character != r.seats[k].character || r.seats[i].costume != r.seats[k].costume);
  }
  const Lobby seen = trip(l);
  const Room* s = seen.room(r.id);
  for (size_t i = 0; i < r.seats.size(); ++i)
    if (r.iron.rows[i].on)
      CHECK((int)s->iron.rows[i].line.size() == (r.rules.iron_hidden ? std::min(r.iron.rows[i].at + 1, r.rules.iron_count) : r.rules.iron_count) &&
            s->iron.rows[i].count == r.rules.iron_count);
}
static uint32_t g_dice = 1;
static uint32_t dice() { g_dice ^= g_dice << 13; g_dice ^= g_dice >> 17; g_dice ^= g_dice << 5; return g_dice; }
static bool play(Authority& a, int room, std::vector<int> won, std::vector<int> last, int quit = -1, const json& kept = json()) {
  const Room* r = a.state().room(room);
  ready_all(a, room);
  if (r->phase != Phase::StageSelect) return false;
  std::string who;
  for (const Seat& s : r->seats) if (who.empty() && s.kind == SeatKind::Human && plays_now(*r, s.player)) who = s.player;
  CHECK(send(a, who, req("stage", {{"room", room}, {"stage", 31}})).changed && r->phase == Phase::Match);
  const std::string id = r->setup.match_id;
  std::vector<std::string> in;
  for (const Seat& s : r->setup.seats) if (s.kind == SeatKind::Human) in.push_back(s.player);
  for (const std::string& w : in) {
    json m = {{"room", room}, {"match", id}};
    if (!won.empty()) m["winners"] = won;
    if (!last.empty()) m["last"] = last;
    if (quit >= 0) m["quit"] = quit;
    if (!kept.is_null()) m["kept"] = kept;
    CHECK(send(a, w, req("matchEnd", m)).changed);
  }
  CHECK(r->phase == Phase::Css);
  return true;
}
static void test_ironman() {
  Authority a(dice);
  a.create("I", "A", "Ann", 16);
  for (const char* id : {"B", "C", "D", "E"}) send(a, id, req("hello", {{"name", id}}));
  Rules r0 = rules4();
  r0.special = Special::Ironman;
  r0.set = SetLength::BestOf3;
  r0.iron_count = 5;
  CHECK(send(a, "A", req("createRoom", {{"name", "i"}, {"rules", rules_json(r0)}})).changed);
  const int room = a.state().rooms[0].id;
  const Room* r = a.state().room(room);
  CHECK(r->rules.set == SetLength::Off && r->iron.serial == 1);
  CHECK(send(a, "B", req("joinRoom", {{"room", room}})).changed);
  iron_sane(a.state(), *r);
  // Winner advances: the winner alone goes on, a tie nobody; who quits loses.
  CHECK(play(a, room, {0}, {}) && r->iron.rows[0].at == 1 && r->iron.rows[1].at == 0 && r->iron.started);
  CHECK(play(a, room, {0, 1}, {}) && r->iron.rows[0].at == 1 && r->iron.rows[1].at == 0);
  CHECK(play(a, room, {}, {}, 0) && r->iron.rows[1].at == 1);
  // Against a CPU alone, quitting (the user, 2026-12-26): the CPU goes on; with Loser advances, who quit does.
  for (const bool loser : {false, true}) {
    Authority c(dice);
    c.create("J", "A", "Ann", 16);
    Rules rc = r0;
    rc.iron_loser = loser;
    CHECK(send(c, "A", req("createRoom", {{"name", "j"}, {"rules", rules_json(rc)}})).changed);
    const int one = c.state().rooms[0].id;
    const Room* q = c.state().room(one);
    CHECK(send(c, "A", req("seat", {{"room", one}, {"port", 1}, {"action", "cpu"}, {"level", 9}})).changed);
    CHECK(play(c, one, {}, {}, 0) && q->iron.rows[0].at == (loser ? 1 : 0) && q->iron.rows[1].at == (loser ? 0 : 1));
    CHECK(play(c, one, {}, {}, 0) && q->iron.rows[0].at == (loser ? 2 : 0) && q->iron.rows[1].at == (loser ? 0 : 2));
  }
  // The fighter isn't theirs to choose, the costume is.
  const Seat was = r->seats[0];
  CHECK(!send(a, "A", req("pick", {{"room", room}, {"port", 0}, {"char", (was.character + 1) % 19}, {"costume", 0}, {"team", 0}})).changed);
  CHECK(send(a, "A", req("pick", {{"room", room}, {"port", 0}, {"char", was.character}, {"costume", (was.costume + 1) % 4}, {"team", 0}})).changed);
  // Here since it began: the next run. They hold nobody up.
  CHECK(send(a, "C", req("joinRoom", {{"room", room}})).changed && !r->iron.rows[2].on && iron_sits(*r, 2));
  CHECK(!send(a, "C", req("ready", {{"room", room}, {"on", true}})).changed && !send(a, "C", req("forfeit", {{"room", room}})).changed);
  CHECK(play(a, room, {1}, {}) && r->iron.rows[1].at == 2 && !r->iron.rows[2].on);
  // The first one through their line wins; the next run deals everyone in.
  const int serial = r->iron.serial;
  for (int k = 0; k < 3; ++k) CHECK(play(a, room, {1}, {}));
  CHECK(r->iron.end_serial == 1 && r->iron.end_run == serial && r->iron.end_how == 0 && r->iron.win == 2 && r->iron.lose == 1);
  CHECK(r->iron.serial == serial + 1 && !r->iron.started && r->iron.rows[2].live() && r->iron.rows[1].at == 0);
  // Another setting: new lines. Loser advances: the last place goes on, then out; hidden ones are not sent.
  Rules r1 = r->rules;
  r1.iron_loser = r1.iron_hidden = true;
  CHECK(send(a, "A", req("rules", {{"room", room}, {"rules", rules_json(r1)}})).changed && r->iron.serial == serial + 2);
  iron_sane(a.state(), *r);
  CHECK(play(a, room, {0}, {2}) && r->iron.rows[2].at == 1 && r->iron.rows[0].at == 0 && r->iron.rows[1].at == 0);
  CHECK(play(a, room, {0}, {1, 2}) && r->iron.rows[2].at == 1 && r->iron.rows[1].at == 0);   // two of them last: nobody
  CHECK(play(a, room, {}, {}, 2) && r->iron.rows[2].at == 2);
  // The lobby's owner goes: the next one deals what they were never told.
  {
    const Lobby told = trip(a.state());
    Authority b(dice);
    b.adopt(told, "B");
    CHECK(b.remove_player("A").changed);
    const Room* n = b.state().room(room);
    iron_sane(b.state(), *n);
    CHECK(n->iron.rows[2].at == 2 && n->iron.rows[2].line[0] == r->iron.rows[2].line[0] && n->iron.rows[2].line[2] == r->iron.rows[2].line[2] && !n->iron.rows[0].on);
  }
  for (int k = 0; k < 3; ++k) CHECK(play(a, room, {0}, {2}));
  CHECK(r->iron.rows[2].out && !r->iron.rows[2].quit && r->iron.started && r->iron.end_serial == 1 && start_blocker(a.state(), *r).empty());
  CHECK(!send(a, "C", req("ready", {{"room", room}, {"on", true}})).changed);
  // Giving up: with two left, the other one wins.
  CHECK(send(a, "B", req("forfeit", {{"room", room}})).changed && r->iron.end_serial == 2 && r->iron.end_how == 2 && r->iron.win == 1 && r->iron.lose == 6);
  // One leaves the run under way with one other in it: over, nobody's.
  CHECK(play(a, room, {0}, {2}));
  const int now = r->iron.serial;
  CHECK(send(a, "C", req("leaveRoom")).changed && r->iron.serial == now && !r->iron.rows[2].on);
  CHECK(send(a, "B", req("seat", {{"room", room}, {"port", 1}, {"action", "tab"}})).changed && r->iron.serial == now + 1 && r->iron.end_serial == 2);
  CHECK(send(a, "B", req("seat", {{"room", room}, {"port", 1}, {"action", "tab"}})).changed && r->iron.rows[1].live());
  // Moving to another port takes the line along.
  CHECK(play(a, room, {0}, {}) && r->iron.rows[1].at == 1);
  const std::vector<int> line = r->iron.rows[1].line;
  CHECK(send(a, "B", req("seat", {{"room", room}, {"port", 3}, {"action", "take"}})).changed && r->iron.rows[3].line == line && r->iron.rows[3].at == 1);
  // Only CPUs left: the one with the most fighters to go has won.
  CHECK(send(a, "A", req("seat", {{"room", room}, {"port", 1}, {"action", "cpu"}, {"level", 9}})).changed && !r->iron.rows[1].on);
  CHECK(send(a, "B", req("forfeit", {{"room", room}})).changed && r->iron.end_serial == 3);
  CHECK(send(a, "A", req("seat", {{"room", room}, {"port", 2}, {"action", "cpu"}, {"level", 9}})).changed);
  CHECK(send(a, "B", req("leaveRoom")).changed && play(a, room, {2}, {1}));
  CHECK(send(a, "A", req("forfeit", {{"room", room}})).changed && r->iron.end_serial == 4 && r->iron.win == 4 && r->iron.lose == 3);
  // Teams: a side goes on together, and wins together.
  CHECK(send(a, "B", req("joinRoom", {{"room", room}})).changed);
  Rules r2 = r->rules;
  r2.teams = true; r2.iron_loser = r2.iron_hidden = false;
  CHECK(send(a, "A", req("rules", {{"room", room}, {"rules", rules_json(r2)}})).changed);
  for (int p : {0, 1, 2, 3})
    if (r->seats[(size_t)p].team != p / 2)
      CHECK(send(a, r->seats[(size_t)p].kind == SeatKind::Human ? r->seats[(size_t)p].player : "A", req("pick", {{"room", room}, {"port", p}, {"char", r->seats[(size_t)p].character}, {"costume", r->seats[(size_t)p].costume}, {"team", p / 2}})).changed);
  for (int k = 0; k < 4; ++k) CHECK(play(a, room, {2, 3}, {}) && r->iron.rows[2].at == k + 1 && r->iron.rows[3].at == k + 1 && r->iron.rows[0].at == 0);
  CHECK(play(a, room, {2, 3}, {}) && r->iron.end_serial == 5 && r->iron.win == 12 && r->iron.lose == 3);
  // Whoever waits in line comes in when a run ends, not between its matches.
  Rules r3 = r->rules;
  r3.teams = false; r3.ports = 4;
  CHECK(send(a, "A", req("rules", {{"room", room}, {"rules", rules_json(r3)}})).changed);
  CHECK(send(a, "C", req("joinRoom", {{"room", room}})).changed && line_place(*r, "C") == 1);
  for (int k = 0; k < 4; ++k) CHECK(play(a, room, {0}, {}) && line_place(*r, "C") == 1);
  CHECK(play(a, room, {0}, {}) && line_place(*r, "C") == 0 && room_port(*r, "C") >= 0 && r->iron.rows[(size_t)room_port(*r, "C")].live());
}
// Ironman's kept stocks and percent: who was alive starts the next match with them, whoever goes on.
static void test_ironman_keep() {
  Authority a(dice);
  a.create("K", "A", "Ann", 16);
  for (const char* id : {"B", "C"}) send(a, id, req("hello", {{"name", id}}));
  Rules r0 = rules4();
  r0.special = Special::Ironman; r0.iron_count = 5; r0.iron_loser = true;
  CHECK(send(a, "A", req("createRoom", {{"name", "k"}, {"rules", rules_json(r0)}})).changed);
  const int room = a.state().rooms[0].id;
  CHECK(send(a, "B", req("joinRoom", {{"room", room}})).changed && send(a, "C", req("joinRoom", {{"room", room}})).changed);
  const Room* r = a.state().room(room);
  const auto row = [&](int p) -> const IronRow& { return r->iron.rows[(size_t)p]; };
  // Off: nothing is kept.
  CHECK(play(a, room, {0}, {2}, -1, {{2, 84}, {1, 30}, nullptr}) && row(0).stocks == 0 && row(0).percent == 0 && row(2).at == 1);
  const int serial = r->iron.serial;
  Rules k = r->rules;
  k.iron_keep_stocks = k.iron_keep_percent = true;
  CHECK(send(a, "A", req("rules", {{"room", room}, {"rules", rules_json(k)}})).changed && r->iron.serial == serial && row(2).at == 1);   // the run goes on
  CHECK(play(a, room, {0}, {2}, -1, {{2, 84}, {1, 30}, nullptr}));
  CHECK(row(0).stocks == 2 && row(0).percent == 84 && row(1).stocks == 1 && row(1).percent == 30 && row(2).stocks == 0 && row(2).percent == 0 && row(2).at == 2);
  const Lobby copy = trip(a.state());   // every game reads them
  CHECK(copy.room(room)->iron.rows[0].stocks == 2 && copy.room(room)->iron.rows[0].percent == 84 && copy.room(room)->rules.iron_keep_stocks && copy.room(room)->rules.iron_keep_percent);
  // The next match starts with them.
  ready_all(a, room);
  CHECK(send(a, "A", req("stage", {{"room", room}, {"stage", 31}})).changed && r->phase == Phase::Match);
  Setup s;
  std::string why;
  CHECK(setup_from(json::parse(setup_json(r->setup).dump()), &s, &why));
  CHECK(s.seats[0].stocks == 2 && s.seats[0].percent == 84 && s.seats[1].stocks == 1 && s.seats[1].percent == 30 && s.seats[2].stocks == 0 && s.seats[2].percent == 0);
  for (const char* w : {"A", "B", "C"}) CHECK(send(a, w, req("matchEnd", {{"room", room}, {"match", r->setup.match_id}, {"winners", {1}}, {"last", {0}}, {"kept", {nullptr, {1, 140}, {3, 12}}}})).changed);
  CHECK(row(0).at == 1 && row(0).stocks == 0 && row(1).percent == 140 && row(2).stocks == 3);
  // No more than the rules' stocks; a tie or a quit keeps them too; nonsense keeps nothing.
  k = r->rules; k.stocks = 2;
  CHECK(send(a, "A", req("rules", {{"room", room}, {"rules", rules_json(k)}})).changed);
  ready_all(a, room);
  CHECK(send(a, "A", req("stage", {{"room", room}, {"stage", 31}})).changed && r->setup.seats[2].stocks == 2);
  for (const char* w : {"A", "B", "C"}) CHECK(send(a, w, req("matchEnd", {{"room", room}, {"match", r->setup.match_id}, {"quit", 0}, {"kept", {nullptr, {1, 5000}, {"x", 3}}}})).changed);
  CHECK(row(0).at == 2 && row(0).stocks == 0 && row(1).percent == 999 && row(2).stocks == 0);
  CHECK(play(a, room, {}, {}, -1, {{1, 7}, {2, 0}, nullptr}) && row(0).at == 2 && row(0).percent == 7 && row(1).stocks == 2 && row(1).percent == 0);
  // One alone; and one turned off is gone from the lines at once.
  k = r->rules; k.iron_keep_stocks = false;
  CHECK(send(a, "A", req("rules", {{"room", room}, {"rules", rules_json(k)}})).changed && row(0).stocks == 0 && row(0).percent == 7);
  // They go with the player to another port, and not into the next run.
  CHECK(send(a, "A", req("seat", {{"room", room}, {"port", 3}, {"action", "take"}})).changed && row(3).percent == 7);
  k = r->rules; k.iron_count = 10;
  CHECK(send(a, "A", req("rules", {{"room", room}, {"rules", rules_json(k)}})).changed && row(3).percent == 0 && row(3).at == 0);
}
// Anything at all, thousands of times: the run stays whole, and every game reads it.
static void test_ironman_any() {
  int ends = 0, matches = 0;
  for (uint32_t seed = 1; seed <= 40; ++seed) {
    g_dice = seed * 7919;
    Authority a(dice);
    a.create("I", "A", "Ann", 16);
    const std::vector<std::string> ids = {"A", "B", "C", "D", "E", "F"};
    for (size_t k = 1; k < ids.size(); ++k) send(a, ids[k], req("hello", {{"name", ids[k]}}));
    Rules r0 = rules4();
    r0.special = Special::Ironman;
    r0.iron_count = 5;
    r0.iron_loser = seed & 1; r0.iron_hidden = seed & 2; r0.teams = seed % 5 == 0;
    r0.editors = r0.ports_by = Editors::Anyone;
    r0.rotation = (Rotation)(seed % 4);
    send(a, "A", req("createRoom", {{"name", "i"}, {"rules", rules_json(r0)}}));
    const int room = a.state().rooms[0].id;
    for (int step = 0; step < 250; ++step) {
      const Room* r = a.state().room(room);
      const std::string id = ids[dice() % ids.size()];
      const int port = (int)(dice() % 4), what = (int)(dice() % 24);
      if (what == 0) send(a, id, req("joinRoom", {{"room", room}}));
      else if (what == 1 && dice() % 3 == 0 && id != "A") send(a, id, req("leaveRoom"));
      else if (what == 2) send(a, id, req("seat", {{"room", room}, {"port", port}, {"action", "tab"}}));
      else if (what == 3) send(a, "A", req("seat", {{"room", room}, {"port", port}, {"action", "cpu"}, {"level", 9}}));
      else if (what == 4) send(a, "A", req("seat", {{"room", room}, {"port", port}, {"action", "close"}}));
      else if (what == 5) send(a, id, req("seat", {{"room", room}, {"port", port}, {"action", "take"}}));
      else if (what == 6 && dice() % 3 == 0) send(a, id, req("forfeit", {{"room", room}}));
      else if (what == 7 && dice() % 6 == 0) { Rules n = r->rules; n.iron_loser = !n.iron_loser; send(a, "A", req("rules", {{"room", room}, {"rules", rules_json(n)}})); }
      else if (what == 8 && dice() % 8 == 0) { const Lobby told = trip(a.state()); a = Authority(dice); a.adopt(told, "A"); a.apply("A", req("status", {{"status", "loading"}})); a.apply("A", req("status", {{"status", "here"}})); }
      else if (what > 8 && r->phase == Phase::Css) {
        std::vector<int> in;
        for (int i = 0; i < 4; ++i) if (seat_plays(*r, (size_t)i)) in.push_back(i);
        if (in.size() < 2) continue;
        const int w = in[dice() % in.size()]; int l = w; while (l == w) l = in[dice() % in.size()];
        std::vector<int> won = {w}, last = {l};
        if (r->rules.teams) { won.clear(); last.clear(); for (int i : in) { if (r->seats[(size_t)i].team == r->seats[(size_t)w].team) won.push_back(i); if (r->seats[(size_t)i].team == r->seats[(size_t)l].team) last.push_back(i); } }
        const int before = r->iron.end_serial;
        if (play(a, room, won, last)) ++matches;
        ends += r->iron.end_serial - before;
      }
      iron_sane(a.state(), *a.state().room(room));
    }
  }
  CHECK(matches > 2000 && ends > 100);
  std::printf("ironman: %d matches, %d runs to their end\n", matches, ends);
}

// Volleyball in a set: its games go to the court at once, nothing struck.
static void test_volleyball_set() {
  Authority a = make();
  a.create("V", "A", "Ann", 8);
  send(a, "B", req("hello", {{"name", "Bob"}}));
  Rules r0 = rules4();
  r0.set = SetLength::BestOf3;
  r0.special = Special::Volleyball;
  CHECK(send(a, "A", req("createRoom", {{"name", "v"}, {"rules", rules_json(r0)}})).changed);
  const int room = a.state().rooms[0].id;
  CHECK(send(a, "B", req("joinRoom", {{"room", room}})).changed);
  CHECK(send(a, "A", req("pick", {{"room", room}, {"port", 0}, {"char", 2}, {"costume", 0}, {"team", 0}})).changed);
  CHECK(send(a, "B", req("pick", {{"room", room}, {"port", 1}, {"char", 9}, {"costume", 0}, {"team", 0}})).changed);
  const Room* r = a.state().room(room);
  for (int game = 0; game < 2; ++game) {
    CHECK(ready_all(a, room).changed);
    CHECK(r->set.on() && r->phase == Phase::StageSelect && r->forced_stage == kVolleyballStage && !r->strike.on);
    CHECK(send(a, "B", req("stage", {{"room", room}, {"stage", kVolleyballStage}})).changed);
    CHECK(r->phase == Phase::Match && r->setup.stage == kVolleyballStage);
    CHECK(all_back(a, room, json::array({0})));
  }
  CHECK(!r->set.on() && r->set_winner == "Ann");
}

static void test_striking() {
  Authority a = make();
  a.create("S", "A", "Alice", 8);
  send(a, "B", req("hello", {{"name", "Bob"}}));
  Rules r0 = rules4();
  // A new room's Random Stage Select list: the six legal stages (the user, 2026-12-20), and a message's list replaces it.
  CHECK(r0.random_stages == std::vector<int>({2, 3, 8, 28, 31, 32}));
  {
    Rules back;
    CHECK(rules_from(json::parse(rules_json(r0).dump()), &back, nullptr) && back.random_stages == r0.random_stages);
    Rules two = r0;
    two.random_stages = {31, 32};
    CHECK(rules_from(json::parse(rules_json(two).dump()), &back, nullptr) && back.random_stages == two.random_stages);
  }
  r0.random_stages.clear();   // below: no list of the room's, so striking uses the starters
  r0.stage_select = 5;
  r0.first_strike = FirstStrike::Winner;
  CHECK(send(a, "A", req("createRoom", {{"name", "s"}, {"rules", rules_json(r0)}})).changed);
  const int room = a.state().rooms[0].id;
  CHECK(send(a, "B", req("joinRoom", {{"room", room}})).changed);
  CHECK(send(a, "A", req("pick", {{"room", room}, {"port", 0}, {"char", 2}, {"costume", 0}, {"team", 0}})).changed);
  CHECK(send(a, "B", req("pick", {{"room", room}, {"port", 1}, {"char", 9}, {"costume", 0}, {"team", 0}})).changed);
  const Room* r = a.state().room(room);
  CHECK(ready_all(a, room).changed);
  CHECK(r->phase == Phase::StageSelect && r->strike.on);
  CHECK(r->strike.stages == std::vector<int>({2, 8, 28, 31, 32}));   // no list of the room's: the starters
  CHECK(r->strike.sides[0] == std::vector<int>({0}) && r->strike.sides[1] == std::vector<int>({1}));
  CHECK(r->strike.left == 1 && r->strike.turn == (int)(g_seed & 1));   // no match yet: random
  // B on the stage select: the room goes back to the select (strikes dropped); only who backed out is not ready.
  CHECK(send(a, "B", req("unstart", {{"room", room}})).changed);
  CHECK(r->phase == Phase::Css && !r->strike.on && r->seats[0].ready && !r->seats[1].ready);
  CHECK(!send(a, "B", req("unstart", {{"room", room}})).changed);   // nothing more to take back
  // A's B arriving after B's (A's game was still on the stage select): A is not ready either.
  CHECK(send(a, "A", req("unstart", {{"room", room}})).changed);
  CHECK(r->phase == Phase::Css && !r->seats[0].ready);
  CHECK(send(a, "B", req("ready", {{"room", room}, {"on", true}})).changed && r->phase == Phase::Css);
  CHECK(send(a, "A", req("ready", {{"room", room}, {"on", false}})).changed == false);   // not ready already
  CHECK(send(a, "A", req("ready", {{"room", room}, {"on", true}})).changed);
  CHECK(r->phase == Phase::StageSelect && r->strike.on && r->strike.stages.size() == 5);
  const char* first = r->strike.turn == 0 ? "A" : "B";
  const char* second = r->strike.turn == 0 ? "B" : "A";
  CHECK(send(a, second, req("strike", {{"room", room}, {"stage", 31}})).refused == "not your strike");
  CHECK(send(a, first, req("stage", {{"room", room}, {"stage", 31}})).refused == "strike stages with X");
  CHECK(send(a, first, req("strike", {{"room", room}, {"stage", 3}})).refused == "that stage is struck");   // not in
  CHECK(send(a, first, req("strike", {{"room", room}, {"stage", 32}})).changed);
  CHECK(r->strike.left == 2 && r->strike.turn != (int)(g_seed & 1) && r->strike.stages.size() == 4);
  CHECK(send(a, first, req("strike", {{"room", room}, {"stage", 31}})).refused == "not your strike");
  CHECK(send(a, second, req("strike", {{"room", room}, {"stage", 32}})).refused == "that stage is struck");
  // Everyone sees the strikes: the state's JSON carries them.
  {
    Lobby copy;
    CHECK(lobby_from(json::parse(lobby_json(a.state()).dump()), &copy, nullptr));
    const Room* c = copy.room(room);
    CHECK(c && c->strike.on && c->strike.stages == r->strike.stages && c->strike.turn == r->strike.turn &&
          c->strike.left == 2 && c->strike.sides[1] == r->strike.sides[1]);
  }
  CHECK(send(a, second, req("strike", {{"room", room}, {"stage", 31}})).changed);
  CHECK(send(a, second, req("strike", {{"room", room}, {"stage", 2}})).changed);
  CHECK(r->strike.left == 1 && r->strike.stages == std::vector<int>({8, 28}));   // the last turn: one, leaving one
  CHECK(send(a, first, req("strike", {{"room", room}, {"stage", 28}})).changed);
  CHECK(r->phase == Phase::Match && r->setup.stage == 8 && !r->strike.on);   // Yoshi's Story is the match's

  // B wins: First strike Winner gives B's side the first strike next time, Loser gives A's.
  CHECK(all_back(a, room, {1}));
  CHECK(r->phase == Phase::Css && r->last_winners == std::vector<std::string>({"B"}));
  CHECK(ready_all(a, room).changed);
  CHECK(r->strike.turn == 1);
  CHECK(send(a, "B", req("strike", {{"room", room}, {"stage", 2}})).changed);
  CHECK(send(a, "A", req("matchEnd", {{"room", room}, {"match", "none"}})).refused.empty());   // no match: nothing
  // Back to the select through a match: draw the rest quickly.
  while (r->phase == Phase::StageSelect) {
    const int side = r->strike.turn;
    const char* who = side == 0 ? "A" : "B";
    CHECK(send(a, who, req("strike", {{"room", room}, {"stage", r->strike.stages.front()}})).changed);
  }
  CHECK(all_back(a, room, {1}));
  Rules r1 = r->rules;
  r1.first_strike = FirstStrike::Loser;
  r1.random_stages = {3, 31, 32};
  CHECK(send(a, "A", req("rules", {{"room", room}, {"rules", rules_json(r1)}})).changed);
  CHECK(ready_all(a, room).changed);
  CHECK(r->strike.turn == 0 && r->strike.stages == std::vector<int>({3, 31, 32}));
  CHECK(send(a, "A", req("strike", {{"room", room}, {"stage", 3}})).changed);
  CHECK(r->strike.turn == 1 && r->strike.left == 1);   // three stages: 1, then 1 leaves one
  CHECK(send(a, "B", req("strike", {{"room", room}, {"stage", 31}})).changed);
  CHECK(r->phase == Phase::Match && r->setup.stage == 32);
  CHECK(all_back(a, room));

  // Three players: no two sides, so the first pick wins as in a casual room.
  send(a, "C", req("hello", {{"name", "Cid"}}));
  CHECK(send(a, "C", req("joinRoom", {{"room", room}})).changed);
  CHECK(send(a, "C", req("pick", {{"room", room}, {"port", 2}, {"char", 4}, {"costume", 0}, {"team", 0}})).changed);
  CHECK(ready_all(a, room).changed);
  CHECK(r->phase == Phase::StageSelect && !r->strike.on);
  CHECK(send(a, "C", req("strike", {{"room", room}, {"stage", 31}})).refused == "this room picks its stage");
  CHECK(send(a, "C", req("stage", {{"room", room}, {"stage", 31}})).changed);
}

// Sitting out and joining while the room plays, IN MATCH, and standing by a player left on the results (the user's
// reports, 2026-12-20).
// Two ready, a third taps the HMN button to sit out (the user, 2026-12-23: it became a CPU on the way, and as a CPU needs
// no ready the match started with it). Held, it is their CPU and plays.
static void test_hmn_button() {
  for (const bool held : {false, true}) {
    Authority a = make();
    a.create("HMN", "A", "Alice", 8);
    for (const char* id : {"B", "C"}) CHECK(send(a, id, req("hello", {{"name", std::string("P") + id}})).changed);
    CHECK(send(a, "A", req("createRoom", {{"name", "R"}, {"rules", rules_json(rules4())}})).changed);
    const int room = a.state().rooms.at(0).id;
    for (const char* id : {"B", "C"}) CHECK(send(a, id, req("joinRoom", {{"room", room}})).changed);
    for (const char* id : {"A", "B", "C"})
      CHECK(send(a, id, req("pick", {{"room", room}, {"port", a.state().port_of(id)}, {"char", 2}, {"costume", 0}, {"team", 0}})).changed);
    for (const char* id : {"A", "B"}) CHECK(send(a, id, req("ready", {{"room", room}, {"on", true}})).changed);
    CHECK(a.state().room(room)->phase == Phase::Css);   // C isn't ready
    const int pc = a.state().port_of("C");
    CHECK(send(a, "C", req("seat", {{"room", room}, {"port", pc}, {"action", held ? "cpu" : "tab"}})).changed);
    CHECK(a.state().room(room)->phase == Phase::StageSelect);
    CHECK(a.state().room(room)->seats[(size_t)pc].kind == (held ? SeatKind::Cpu : SeatKind::Out));
    // Sitting out, the button held: their CPU, straight from it.
    if (!held) {
      CHECK(send(a, "A", req("unstart", {{"room", room}})).changed);   // back on the select
      CHECK(send(a, "C", req("seat", {{"room", room}, {"port", pc}, {"action", "cpu"}, {"level", 9}})).changed);
      CHECK(a.state().room(room)->seats[(size_t)pc].kind == SeatKind::Cpu && a.state().room(room)->seats[(size_t)pc].player == "C");
    }
  }
}

static void test_sitting_out() {
  Authority a = make();
  a.create("SIT", "A", "Alice", 8);
  for (const char* id : {"B", "C", "D"}) CHECK(send(a, id, req("hello", {{"name", std::string("P") + id}})).changed);
  CHECK(send(a, "A", req("createRoom", {{"name", "R"}, {"rules", rules_json(rules4())}})).changed);
  const int room = a.state().rooms.at(0).id;
  CHECK(send(a, "B", req("joinRoom", {{"room", room}})).changed);
  CHECK(send(a, "C", req("joinRoom", {{"room", room}})).changed);
  for (const char* id : {"A", "B", "C"}) {
    const int p = a.state().port_of(id);
    CHECK(send(a, id, req("pick", {{"room", room}, {"port", p}, {"char", 2}, {"costume", 0}, {"team", 0}})).changed);
  }
  const int pc = a.state().port_of("C");
  CHECK(send(a, "C", req("seat", {{"room", room}, {"port", pc}, {"action", "leave"}})).changed);   // sits out
  CHECK(ready_all(a, room).changed);
  CHECK(plays_now(*a.state().room(room), "A") && !plays_now(*a.state().room(room), "C"));   // C stays on the select
  CHECK(send(a, "A", req("stage", {{"room", room}, {"stage", 31}})).changed);
  const Room* r = a.state().room(room);
  const std::string match = r->setup.match_id;
  CHECK(r->phase == Phase::Match && r->setup.seats[(size_t)pc].kind == SeatKind::Closed);
  CHECK(!plays_now(*r, "C") && plays_now(*r, "A") && plays_now(*r, "B"));
  // Not in the match: on the select. Picks and ports stand; their matchEnd neither scores nor counts.
  CHECK(send(a, "C", req("pick", {{"room", room}, {"port", pc}, {"char", 9}, {"costume", 0}, {"team", 0}})).changed);
  CHECK(send(a, "C", req("seat", {{"room", room}, {"port", pc}, {"action", "take"}})).changed);   // back in
  CHECK(!send(a, "C", req("matchEnd", {{"room", room}, {"match", match}, {"winners", {0}}})).changed);
  CHECK(a.state().room(room)->back.empty());
  CHECK(send(a, "A", req("pick", {{"room", room}, {"port", 0}, {"char", 3}, {"costume", 0}, {"team", 0}})).refused ==
        "not on the character select");   // still in the match
  // Joining while it plays: a port of the room at once.
  CHECK(send(a, "D", req("joinRoom", {{"room", room}})).changed);
  CHECK(a.state().port_of("D") >= 0);
  // Standing by: only someone back while that player is on the results, and only as Close ports by allows.
  const int pb = a.state().port_of("B");
  CHECK(send(a, "A", req("seat", {{"room", room}, {"port", pb}, {"action", "standby"}})).refused == "not on the character select");   // Alice plays
  CHECK(send(a, "D", req("seat", {{"room", room}, {"port", pb}, {"action", "standby"}})).refused == "nobody is on the results");
  CHECK(send(a, "A", req("matchEnd", {{"room", room}, {"match", match}})).changed);
  CHECK(send(a, "A", req("seat", {{"room", room}, {"port", 0}, {"action", "standby"}})).refused == "that player isn't on the results");
  if (a.state().room(room)->rules.ports_by == Editors::Owner)
    CHECK(send(a, "C", req("seat", {{"room", room}, {"port", pb}, {"action", "standby"}})).refused == "only the room's owner can close ports");
  CHECK(send(a, "A", req("seat", {{"room", room}, {"port", pb}, {"action", "standby"}})).changed);
  r = a.state().room(room);
  CHECK(r->phase == Phase::Css);   // nobody else to wait for
  CHECK(r->seats[(size_t)pb].kind == SeatKind::Out && r->seats[(size_t)pb].player == "B");
  // Still on the results after the room left the match: remembered, IN RESULTS on their door (the user, 2026-12-20).
  CHECK(on_results(*a.state().room(room), "B") && !on_results(*a.state().room(room), "A"));
  CHECK(start_blocker(a.state(), *a.state().room(room)).find("results") == std::string::npos);   // sitting out: no hold
  CHECK(send(a, "A", req("seat", {{"room", room}, {"port", pb}, {"action", "close"}})).changed);   // back to playing
  CHECK(a.state().room(room)->seats[(size_t)pb].kind == SeatKind::Human);
  CHECK(on_results(*a.state().room(room), "B"));
  CHECK(start_blocker(a.state(), *a.state().room(room)) == "waiting for PB to leave the results");
  {
    Lobby copy;   // carried in the room's state to the other games
    CHECK(lobby_from(lobby_json(a.state()), &copy, nullptr) && on_results(*copy.room(room), "B"));
  }
  CHECK(send(a, "B", req("matchEnd", {{"room", room}, {"match", match}})).changed);   // their late report: back
  CHECK(!on_results(*a.state().room(room), "B") && a.state().room(room)->results.empty());
  CHECK(!send(a, "B", req("matchEnd", {{"room", room}, {"match", match}})).changed);   // again: nothing
  CHECK(send(a, "A", req("seat", {{"room", room}, {"port", pb}, {"action", "close"}})).changed);   // sits out again
  // The owner's player window: make another player the room's leader; only the owner can, never to themselves.
  CHECK(a.state().room(room)->owner == "A");
  CHECK(send(a, "C", req("promote", {{"player", "D"}})).refused == "only the room's owner can do that");
  CHECK(send(a, "A", req("promote", {{"player", "A"}})).refused == "no such player");
  CHECK(send(a, "A", req("promote", {{"player", "C"}})).changed);
  CHECK(a.state().room(room)->owner == "C");
  CHECK(send(a, "A", req("promote", {{"player", "B"}})).refused == "only the room's owner can do that");   // no longer
  CHECK(send(a, "C", req("kick", {{"player", "D"}})).changed);   // and kick from the window
  CHECK(a.state().player("D")->room < 0);
  // Joining on a chosen port (the lobby screen's port picker): a taken one is refused, a free one is theirs.
  CHECK(send(a, "E", req("hello", {{"name", "PE"}})).changed);
  {
    const Room* rr = a.state().room(room);
    int free_port = -1;
    for (size_t k = 0; k < rr->seats.size(); ++k) if (rr->seats[k].kind == SeatKind::Closed) { free_port = (int)k; break; }
    CHECK(free_port >= 0);
    CHECK(send(a, "E", req("joinRoom", {{"room", room}, {"port", a.state().port_of("C")}})).refused == "that port is taken");
    CHECK(a.state().player("E")->room < 0);   // refused: not in the room
    CHECK(send(a, "E", req("joinRoom", {{"room", room}, {"port", 9}})).refused == "bad port");
    CHECK(send(a, "E", req("joinRoom", {{"room", room}, {"port", free_port}})).changed);
    CHECK(a.state().port_of("E") == free_port);
  }
  // B on the stage select arriving while the room is on the character select: nothing to take back (E isn't ready).
  {
    const std::string fid = "E";
    const Outcome o = send(a, fid, req("unstart", {{"room", room}}));
    CHECK(!o.changed && o.refused.empty() && a.state().room(room)->phase == Phase::Css);
  }
  // Making a room on a chosen port (the port picker): the maker sits there; a port past the room's is refused.
  {
    CHECK(send(a, "F", req("hello", {{"name", "PF"}})).changed);
    json rules = rules_json(a.state().room(room)->rules);
    CHECK(send(a, "F", req("createRoom", {{"name", "F's"}, {"rules", rules}, {"port", 9}})).refused == "bad port");
    CHECK(send(a, "F", req("createRoom", {{"name", "F's"}, {"rules", rules}, {"port", 2}})).changed);
    CHECK(a.state().port_of("F") == 2);
  }
}

// Sets (Room Rules' Set row; the user, 2026-12-20): Slippi's ranked game setup between the first two players to ready.
// Team sets (the user, 2026-12-20): with Team Battle on, every human on a port ready on exactly two colours makes a
// set, any number a side (1 against 2 counts, three colours never); a set player keeps their colour; anyone not in it
// waits; every player on a side strikes for it; a team's win scores the game.
static void test_team_sets() {
  Authority a = make();
  a.create("TEAMS", "A", "Ann", 8);
  for (const char* p : {"B", "C", "D"}) CHECK(send(a, p, req("hello", {{"name", std::string(p) == "B" ? "Bob" : std::string(p) == "C" ? "Cid" : "Dee"}})).changed);
  Rules r0 = rules4();
  r0.set = SetLength::BestOf3;
  r0.teams = true;
  CHECK(send(a, "A", req("createRoom", {{"name", "t"}, {"rules", rules_json(r0)}})).changed);
  const int room = a.state().rooms[0].id;
  const Room* r = a.state().room(room);
  for (const char* p : {"B", "C", "D"}) CHECK(send(a, p, req("joinRoom", {{"room", room}})).changed);
  const auto pick = [&](const char* id, int team) {
    return send(a, id, req("pick", {{"room", room}, {"port", a.state().port_of(id)}, {"char", 2}, {"costume", 0}, {"team", team}}));
  };
  const auto ready = [&](const char* id, bool on = true) { return send(a, id, req("ready", {{"room", room}, {"on", on}})); };
  // Ann red, Bob and Cid blue, Dee green: three colours never make a set.
  CHECK(pick("A", 0).changed && pick("B", 1).changed && pick("C", 1).changed && pick("D", 2).changed);
  CHECK(ready("A").changed && ready("B").changed && ready("C").changed);
  CHECK(ready("D").refused == "a set is two teams" && r->phase == Phase::Css && !r->set.on());
  // Dee sits out: red against blue, 1 against 2, is a set; Dee waits.
  CHECK(send(a, "D", req("seat", {{"room", room}, {"port", a.state().port_of("D")}, {"action", "leave"}})).changed);
  CHECK(r->set.on() && r->set.teams() && r->phase == Phase::StageSelect);
  const int red = r->set.team[0] == 0 ? 0 : 1, blue = 1 - red;
  CHECK(r->set.members[red] == std::vector<std::string>({"A"}) && r->set.members[blue] == std::vector<std::string>({"B", "C"}));
  CHECK(set_waiting(*r, "D") && !set_waiting(*r, "C"));
  CHECK(!ready("D").changed);
  CHECK(send(a, "D", req("seat", {{"room", room}, {"port", a.state().port_of("D")}, {"action", "take"}})).refused == "waiting for the set to end");
  {   // the state's JSON keeps the sides and colours
    Lobby copy;
    CHECK(lobby_from(json::parse(lobby_json(a.state()).dump()), &copy, nullptr));
    CHECK(copy.room(room)->set.members[blue].size() == 2 && copy.room(room)->set.team[blue] == 1);
  }
  // Game 1's strikes: any player of a side strikes for it (Cid for blue).
  const std::string first = r->set.members[0].back(), second = r->set.members[1].back();
  const auto step = [&](const std::string& id, int index, std::vector<int> stages) {
    return send(a, id, req("setStep", {{"room", room}, {"step", index}, {"stages", stages}}));
  };
  CHECK(step(first, 2, {2}).changed && step(second, 3, {31, 28}).changed && step(first, 4, {8}).changed);
  CHECK(r->phase == Phase::Match && r->setup.stage == 32 && r->setup.rules.teams);
  int in_match = 0;
  for (const Seat& s : r->setup.seats) in_match += s.kind == SeatKind::Human;
  CHECK(in_match == 3);   // Ann, Bob, Cid; Dee sits out
  // Blue wins: both of its ports listed, one game to blue.
  CHECK(all_back(a, room, json::array({a.state().port_of("B"), a.state().port_of("C")})));
  CHECK(r->set.on() && r->set.wins[blue] == 1 && r->set.wins[red] == 0);
  // A set player can't change colour: cancel the set first.
  CHECK(pick("C", 0).refused == "playing a set: cancel it to change teams");
  CHECK(pick("C", 1).refused.empty());
  // Cid sits out: the set ends, Dee waits no more.
  CHECK(send(a, "C", req("seat", {{"room", room}, {"port", a.state().port_of("C")}, {"action", "leave"}})).changed);
  CHECK(!r->set.on() && !set_waiting(*r, "D"));
}

// The rules, the game mode and a CPU's window hold the room (the user, 2026-12-23): nobody else can ready while
// somebody is in one, sitting out or not, and players already ready wait; turning the CPU off ends its hold.
static void test_menus_hold() {
  for (const int sets : {0, 1}) {
    Authority a = make();
    a.create("HOLD", "A", "Ann", 8);
    CHECK(send(a, "B", req("hello", {{"name", "Bob"}})).changed);
    CHECK(send(a, "C", req("hello", {{"name", "Cid"}})).changed);
    Rules r0 = rules4();
    if (sets) r0.set = SetLength::BestOf3;
    CHECK(send(a, "A", req("createRoom", {{"name", "s"}, {"rules", rules_json(r0)}})).changed);
    const int room = a.state().rooms[0].id;
    const Room* r = a.state().room(room);
    CHECK(send(a, "B", req("joinRoom", {{"room", room}})).changed);
    CHECK(send(a, "C", req("joinRoom", {{"room", room}})).changed);
    for (int p = 0; p < 2; ++p)
      CHECK(send(a, std::string(1, (char)('A' + p)), req("pick", {{"room", room}, {"port", p}, {"char", 2 + p}, {"costume", 0}, {"team", 0}})).changed);
    CHECK(send(a, "C", req("seat", {{"room", room}, {"port", 2}, {"action", "leave"}})).changed);   // sits out
    const auto ready = [&](const char* id, bool on = true) { return send(a, id, req("ready", {{"room", room}, {"on", on}})); };
    const auto status = [&](const char* id, json f) { return send(a, id, req("status", f)); };
    for (const char* menu : {"gameSettings", "roomRules", "gameMode", "phillip"}) {
      CHECK(status("C", {{"status", menu}}).changed);
      CHECK(ready("A").refused == "Cid is changing the match" && !r->seats[0].ready);
      CHECK(status("C", {{"status", "here"}}).changed);
      // Ready first, then the menu: the last one's ready is refused, and nothing starts until it closes.
      CHECK(ready("A").changed && status("C", {{"status", menu}}).changed);
      CHECK(!ready("B").refused.empty() && r->phase == Phase::Css && r->seats[0].ready);
      CHECK(ready("A", false).changed && status("C", {{"status", "here"}}).changed);
    }
    CHECK(status("C", {{"status", "portSettings"}}).changed);   // their own settings change nothing here
    CHECK(ready("A").changed && ready("A", false).changed);
    CHECK(status("C", {{"status", "here"}}).changed);
    // A CPU on port 4; Cid adjusts it.
    CHECK(send(a, "A", req("seat", {{"room", room}, {"port", 3}, {"action", "cpu"}, {"level", 9}})).changed);
    CHECK(send(a, "A", req("pick", {{"room", room}, {"port", 3}, {"char", 9}, {"costume", 0}, {"team", 0}})).changed);
    CHECK(!status("C", {{"status", "phillip"}, {"adjusts", kPortsMax}}).refused.empty());
    CHECK(ready("A").changed);
    CHECK(status("C", {{"status", "phillip"}, {"adjusts", 3}}).changed);
    CHECK(!status("C", {{"status", "phillip"}, {"adjusts", 3}}).changed);
    CHECK(start_blocker(a.state(), *r) == "Cid is adjusting a CPU" && !ready("B").refused.empty());
    Lobby back;
    CHECK(lobby_from(lobby_json(a.state()), &back, nullptr) && back.player("C")->adjusts == 3);
    if (!sets) {
      // The fail-safe: Bob is ready too (from before the window), and Ann turns the CPU off.
      CHECK(status("C", {{"status", "here"}}).changed && status("C", {{"status", "phillip"}, {"adjusts", 3}}).changed);
      CHECK(ready("A", false).changed && status("C", {{"status", "here"}}).changed);
      CHECK(ready("A").changed && status("C", {{"status", "portSettings"}}).changed && ready("B").changed);
      CHECK(status("C", {{"status", "phillip"}, {"adjusts", 3}}).changed && r->phase == Phase::Css);
    }
    CHECK(send(a, "A", req("seat", {{"room", room}, {"port", 3}, {"action", "close"}})).changed);
    if (sets) CHECK(ready("B").changed);   // Cid's window has nothing left to adjust: no hold
    CHECK(r->phase == Phase::StageSelect);
  }
}

static void test_sets() {
  Authority a = make();
  a.create("SETS", "A", "Ann", 8);
  CHECK(send(a, "B", req("hello", {{"name", "Bob"}})).changed);
  CHECK(send(a, "C", req("hello", {{"name", "Cid"}})).changed);
  Rules r0 = rules4();
  r0.set = SetLength::BestOf3;
  CHECK(send(a, "A", req("createRoom", {{"name", "s"}, {"rules", rules_json(r0)}})).changed);
  const int room = a.state().rooms[0].id;
  const Room* r = a.state().room(room);
  CHECK(send(a, "B", req("joinRoom", {{"room", room}})).changed);
  CHECK(send(a, "C", req("joinRoom", {{"room", room}})).changed);
  for (int p = 0; p < 3; ++p)
    CHECK(send(a, std::string(1, (char)('A' + p)), req("pick", {{"room", room}, {"port", p}, {"char", 2 + p}, {"costume", 0}, {"team", 0}})).changed);
  const auto ready = [&](const char* id, bool on = true) { return send(a, id, req("ready", {{"room", room}, {"on", on}})); };
  const auto step = [&](const std::string& id, int index, std::vector<int> stages) {
    return send(a, id, req("setStep", {{"room", room}, {"step", index}, {"stages", stages}}));
  };

  // Only two may ready: Bob is in the settings, so Ann and Bob ready without the set starting; Cid is refused.
  CHECK(send(a, "B", req("status", {{"status", "portSettings"}})).changed);
  CHECK(ready("A").changed && ready("B").changed && r->phase == Phase::Css && !r->set.on());
  CHECK(ready("C").refused == "two players are ready for a set");
  CHECK(ready("B", false).changed);
  CHECK(send(a, "B", req("status", {{"status", "here"}})).changed);
  // Cid readies second: the set is Ann's and Cid's, Bob waits (and can't ready while it lasts).
  CHECK(ready("C").changed && r->phase == Phase::StageSelect && r->set.on());
  CHECK(r->set.seat_of("A") >= 0 && r->set.seat_of("C") >= 0 && r->set.seat_of("B") < 0);
  CHECK(ready("B").refused == "Ann and Cid are playing a set" || ready("B").refused == "Cid and Ann are playing a set");
  CHECK(plays_now(*r, "A") && plays_now(*r, "C") && !plays_now(*r, "B"));
  CHECK(send(a, "A", req("stage", {{"room", room}, {"stage", 31}})).refused == "this room is playing a set");
  const std::string s0 = r->set.players[0], s1 = r->set.players[1];
  CHECK((int)(g_seed & 1) == (s0 == "C" ? 1 : 0));   // First strike Random: seat 0 is who strikes first

  // Game 1: 1-2-1 from Slippi's starters (FoD, DL, YS, FD, BF).
  CHECK(set_pool(r->rules, r->set) == std::vector<int>({2, 28, 8, 32, 31}));
  CHECK(step(s1, 2, {2}).refused == "not your turn");
  CHECK(step(s0, 3, {2}).refused == "that step is over");
  CHECK(step(s0, 2, {3}).refused == "that stage can't be chosen");   // Stadium is no starter
  CHECK(step(s0, 2, {2, 8}).refused == "bad stages");
  CHECK(step(s0, 2, {2}).changed && r->set.steps.back() == std::vector<int>({2, 0, 0, 2, 0}));
  CHECK(step(s1, 3, {2, 8}).refused == "that stage can't be chosen");   // struck already
  CHECK(step(s1, 3, {31, 28}).changed && r->set.steps.back() == std::vector<int>({3, 0, 0, 28, 31}));   // the pool's order
  {   // the state's JSON keeps the set
    Lobby copy;
    CHECK(lobby_from(json::parse(lobby_json(a.state()).dump()), &copy, nullptr));
    const Room* c = copy.room(room);
    CHECK(c->set.players[0] == s0 && c->set.steps == r->set.steps && c->set.game == 1);
  }
  CHECK(step(s0, 4, {8}).changed);
  CHECK(r->phase == Phase::Match && r->setup.stage == 32);   // FD left
  CHECK(r->setup.seats[(size_t)a.state().port_of("B")].kind == SeatKind::Closed);   // Bob waits
  const auto port = [&](const std::string& id) { return a.state().port_of(id); };
  CHECK(all_back(a, room, json::array({port(s0)})));
  CHECK(r->set.wins[0] == 1 && r->set.game == 2 && r->set.prev_winner == 0 && r->set.won[0] == std::vector<int>({32}));

  // Game 2: the winner bans one (Best of 3, Slippi's), the loser picks from all six.
  CHECK(ready("B").refused.find("are playing a set") != std::string::npos);
  // Bob waits for the set to end: nothing of the room is his to change.
  CHECK(set_waiting(*r, "B") && !set_waiting(*r, s0));
  CHECK(send(a, "B", req("pick", {{"room", room}, {"port", port("B")}, {"char", 5}, {"costume", 0}, {"team", 0}})).refused ==
        "waiting for the set to end");
  CHECK(send(a, "B", req("seat", {{"room", room}, {"port", port("B")}, {"action", "tab"}})).refused == "waiting for the set to end");
  CHECK(send(a, "B", req("rules", {{"room", room}, {"rules", rules_json(r->rules)}})).refused == "waiting for the set to end");
  CHECK(ready(s0.c_str()).changed && ready(s1.c_str()).changed && r->phase == Phase::StageSelect);
  CHECK(set_steps(r->rules.set, r->set).size() == 2 && set_pool(r->rules, r->set).size() == 6);
  CHECK(step(s1, 0, {31}).refused == "not your turn");
  CHECK(step(s0, 0, {31}).changed);
  CHECK(step(s1, 1, {31}).refused == "that stage can't be chosen");
  CHECK(step(s1, 1, {3}).changed && r->phase == Phase::Match && r->setup.stage == 3);
  CHECK(all_back(a, room, json::array({port(s1)})));
  CHECK(r->set.wins[0] == 1 && r->set.wins[1] == 1 && r->set.game == 3 && r->set.prev_winner == 1);

  // Game 3: DSR: the loser (seat 0) may not take FD, their last win's stage; nor may the winner ban it (Slippi's).
  CHECK(set_barred(r->rules, r->set) == 1ull << 32);
  CHECK(ready(s0.c_str()).changed && ready(s1.c_str()).changed);
  CHECK(step(s1, 0, {32}).refused == "that stage can't be chosen");
  CHECK(step(s1, 0, {2}).changed);
  CHECK(step(s0, 1, {32}).refused == "that stage can't be chosen");
  CHECK(step(s0, 1, {28}).changed && r->setup.stage == 28);
  CHECK(all_back(a, room, json::array({port(s0)})));
  const Player* champ = a.state().player(s0);
  CHECK(!r->set.on() && r->set_winner == champ->name);
  // The set's end for the select's moment: once, with each side's ports and games; saved and loaded with the room.
  CHECK(r->set_end.serial == 1 && r->set_end.win == 1u << port(s0) && r->set_end.lose == 1u << port(s1));
  CHECK(r->set_end.wins[0] == 2 && r->set_end.wins[1] == 1 && r->set_end.target == 2);
  {
    Lobby copy;
    CHECK(lobby_from(json::parse(lobby_json(a.state()).dump()), &copy, nullptr));
    const Room* c = copy.room(room);
    CHECK(c->set_end.serial == 1 && c->set_end.win == r->set_end.win && c->set_end.lose == r->set_end.lose &&
          c->set_end.wins[0] == 2 && c->set_end.wins[1] == 1 && c->set_end.target == 2);
  }
  // The set is over: anyone may ready again; Bob and Ann make the next one.
  CHECK(ready("B").changed);

  // Backing out of game 1's setup before any game: no set yet. Leaving mid-set ends it.
  {
    Authority b = make();
    b.create("S2", "A", "Ann", 8);
    CHECK(send(b, "B", req("hello", {{"name", "Bob"}})).changed);
    Rules r5 = rules4();
    r5.set = SetLength::BestOf5;
    CHECK(send(b, "A", req("createRoom", {{"name", "s"}, {"rules", rules_json(r5)}})).changed);
    const int id = b.state().rooms[0].id;
    CHECK(send(b, "B", req("joinRoom", {{"room", id}})).changed);
    for (const char* p : {"A", "B"})
      CHECK(send(b, p, req("pick", {{"room", id}, {"port", p[0] - 'A'}, {"char", 2}, {"costume", 0}, {"team", 0}})).changed);
    for (const char* p : {"A", "B"}) send(b, p, req("ready", {{"room", id}, {"on", true}}));
    CHECK(b.state().room(id)->set.on());
    CHECK(send(b, "A", req("unstart", {{"room", id}})).changed && !b.state().room(id)->set.on());
    CHECK(send(b, "A", req("ready", {{"room", id}, {"on", true}})).changed && b.state().room(id)->set.on());
    CHECK(send(b, "B", req("leaveRoom")).changed && !b.state().room(id)->set.on());
    // A set player sitting out (their own tab: their CPU, then out) cancels it; the others wait no more.
    CHECK(send(b, "B", req("joinRoom", {{"room", id}})).changed);
    const int pb = b.state().port_of("B");
    CHECK(send(b, "B", req("pick", {{"room", id}, {"port", pb}, {"char", 2}, {"costume", 0}, {"team", 0}})).changed);
    CHECK(send(b, "B", req("ready", {{"room", id}, {"on", true}})).changed && b.state().room(id)->set.on());
    {
      // Back on the select mid-set (as after a game): Ann sits out on her own port.
      Room* q = const_cast<Room*>(b.state().room(id));
      q->phase = Phase::Css;
      q->set.results.push_back(0);
      CHECK(send(b, "A", req("seat", {{"room", id}, {"port", b.state().port_of("A")}, {"action", "leave"}})).changed);
      CHECK(!b.state().room(id)->set.on());
    }
    // Any setting changed during a set ends it: a VS rule (stocks), the game mode, a Room Rules row.
    for (int k = 0; k < 3; ++k) {
      Room* q = const_cast<Room*>(b.state().room(id));
      CHECK(send(b, "A", req("seat", {{"room", id}, {"port", b.state().port_of("A")}, {"action", "take"}})).changed ||
            q->seats[(size_t)b.state().port_of("A")].kind == SeatKind::Human);
      for (const char* p : {"A", "B"}) send(b, p, req("ready", {{"room", id}, {"on", true}}));
      CHECK(q->set.on() && q->phase == Phase::StageSelect);
      q->phase = Phase::Css;   // back on the select between games
      for (Seat& s : q->seats) s.ready = false;
      Rules changed = q->rules;
      if (k == 0) changed.stocks = changed.stocks == 4 ? 3 : 4;
      if (k == 1) changed.special = Special::Giant;
      if (k == 2) changed.runback = Runback::On;
      CHECK(send(b, "A", req("rules", {{"room", id}, {"rules", rules_json(changed)}})).changed);
      CHECK(!q->set.on());
      // Sending the same rules again changes nothing: no set to end, and none is ended.
      CHECK(send(b, "A", req("rules", {{"room", id}, {"rules", rules_json(changed)}})).refused.empty());
    }
  }

  // A quit (L+R+A+Start) in a set's game forfeits it: the report names who quit, the other one wins the game.
  {
    Authority b = make();
    b.create("S3", "A", "Ann", 8);
    CHECK(send(b, "B", req("hello", {{"name", "Bob"}})).changed);
    Rules r3 = rules4();
    r3.set = SetLength::BestOf3;
    CHECK(send(b, "A", req("createRoom", {{"name", "q"}, {"rules", rules_json(r3)}})).changed);
    const int id = b.state().rooms[0].id;
    CHECK(send(b, "B", req("joinRoom", {{"room", id}})).changed);
    for (const char* p : {"A", "B"})
      CHECK(send(b, p, req("pick", {{"room", id}, {"port", p[0] - 'A'}, {"char", 2}, {"costume", 0}, {"team", 0}})).changed);
    for (const char* p : {"A", "B"}) send(b, p, req("ready", {{"room", id}, {"on", true}}));
    const Room* q = b.state().room(id);
    CHECK(q->set.on());
    const std::string t0 = q->set.players[0], t1 = q->set.players[1];
    const auto st = [&](const std::string& who, int index, std::vector<int> stages) {
      return send(b, who, req("setStep", {{"room", id}, {"step", index}, {"stages", stages}}));
    };
    CHECK(st(t0, 2, {2}).changed && st(t1, 3, {28, 8}).changed && st(t0, 4, {31}).changed);
    CHECK(q->phase == Phase::Match && q->setup.stage == 32);
    const std::string match = q->setup.match_id;
    const int quitter = b.state().port_of(t1);
    // A quit that names no set player, or comes with a winner, scores nothing of it.
    Authority c = b;
    CHECK(send(c, t0, req("matchEnd", {{"room", id}, {"match", match}, {"quit", 5}})).changed);
    CHECK(c.state().room(id)->set.wins[0] == 0 && c.state().room(id)->set.wins[1] == 0);
    CHECK(send(b, t0, req("matchEnd", {{"room", id}, {"match", match}, {"quit", quitter}})).changed);
    CHECK(q->set.wins[0] == 1 && q->set.wins[1] == 0 && q->set.game == 2 && q->set.prev_winner == 0);
    CHECK(send(b, t1, req("matchEnd", {{"room", id}, {"match", match}, {"quit", quitter}})).changed);
    CHECK(q->set.wins[0] == 1 && q->phase == Phase::Css);   // the second report scores nothing more
  }
  // Salty runback: off in a set by default, On keeps it, Off drops it everywhere; the rules' JSON keeps it.
  {
    Rules rb;
    CHECK(rb.runback == Runback::NotInSets && runback_allowed(rb, false) && !runback_allowed(rb, true));
    rb.runback = Runback::On;
    CHECK(runback_allowed(rb, true));
    rb.runback = Runback::Off;
    CHECK(!runback_allowed(rb, false));
    Rules back;
    CHECK(rules_from(json::parse(rules_json(rb).dump()), &back, nullptr) && back.runback == Runback::Off);
    json bad = rules_json(rb);
    bad["runback"] = 3;
    CHECK(!rules_from(bad, &back, nullptr));
  }

  // Best of 5 and First to N: no bans; DSR every stage the loser won on (Best of 5) or their last (First to).
  {
    SetPlay p;
    p.players[0] = "x"; p.players[1] = "y";
    p.game = 4; p.prev_winner = 1; p.won[0] = {31, 2}; p.won[1] = {28};
    Rules bo5; bo5.set = SetLength::BestOf5;
    Rules ft5; ft5.set = SetLength::FirstTo5;
    CHECK(set_steps(bo5.set, p).size() == 1 && set_steps(bo5.set, p)[0].kind == SetStepKind::Stage && set_steps(bo5.set, p)[0].seat == 0);
    CHECK(set_steps(ft5.set, p).size() == 1 && set_steps(SetLength::FirstTo10, p)[0].index == 0);
    CHECK(set_barred(bo5, p) == (1ull << 31 | 1ull << 2) && set_barred(ft5, p) == 1ull << 2);
    CHECK(set_open(bo5, p) == std::vector<int>({28, 8, 32, 3}));
  }
  // Set stages: Stadium a starter in FD's place; the rules' JSON keeps it (and a state without it reads FD's).
  {
    Rules ps = rules4();
    ps.set_ps_starter = true;
    SetPlay p;
    CHECK(set_pool(ps, p) == std::vector<int>({2, 28, 8, 3, 31}));
    Rules back;
    CHECK(rules_from(json::parse(rules_json(ps).dump()), &back, nullptr) && back.set_ps_starter);
    json old = rules_json(ps);
    old.erase("setPs");
    CHECK(rules_from(old, &back, nullptr) && !back.set_ps_starter);
  }
}

// Groups, guests and the player's card (docs/lobby-design-2026-12-18.md, "Groups, guests and profiles").
static void test_groups() {
  Authority a = make();
  a.create("G", "A", "Alice", 8);
  send(a, "B", req("hello", {{"name", "Bob"}}));
  send(a, "C", req("hello", {{"name", "Cid"}}));
  const Lobby& l = a.state();
  // The card: colour, character and costume (the costume kept within the character's).
  CHECK(send(a, "A", req("profile", {{"color", 0x3366FF}, {"char", 2}, {"costume", 3}})).changed);
  CHECK(l.player("A")->color == 0x3366FF && l.player("A")->character == 2 && l.player("A")->costume == 3);
  CHECK(send(a, "B", req("profile", {{"char", 2}, {"costume", 3}})).changed);   // Fox: 4 costumes
  CHECK(l.player("B")->costume == 3);
  CHECK(!send(a, "A", req("profile", {{"color", 0x1000000}})).changed);
  CHECK(!send(a, "A", req("profile", {{"name", "Al"}})).changed);   // an account's name is its own
  CHECK(!send(a, "A", req("profile", {{"char", kRandom}})).changed);
  // Their YouGame username, for friend requests: kept in the state, only what a username can be.
  CHECK(send(a, "A", req("profile", {{"user", "ann-6530"}})).changed && !send(a, "A", req("profile", {{"user", "ann-6530"}})).changed);
  CHECK(!send(a, "A", req("profile", {{"user", "a b"}})).changed && !send(a, "A", req("profile", {{"user", std::string(41, 'a')}})).changed);
  {
    Lobby back;
    std::string why;
    const json told = lobby_json(a.state());
    CHECK(lobby_from(told, &back, &why) && back.player("A")->user == "ann-6530" && back.player("B")->user.empty());
    json bad = told;
    for (json& x : bad["players"]) x["user"] = "a\"b";
    CHECK(!lobby_from(bad, &back, &why));
  }

  // A guest on A's PC: in A's group, follows A.
  CHECK(send(a, "A", req("addGuest", {{"n", 2}, {"name", "Kid"}, {"color", 0xFF0000}, {"char", 2}, {"costume", 3}})).changed);
  const std::string g = guest_id("A", 2);
  CHECK(l.player(g) && l.player(g)->name == "Kid" && group_of(l, g) == "A");
  CHECK(group_members(l, "A").size() == 2 && group_members(l, "A")[0] == "A");
  CHECK(!send(a, "A", req("addGuest", {{"n", 2}, {"name", "Kid2"}})).changed);    // that controller has one
  CHECK(!send(a, "A", req("addGuest", {{"n", 5}, {"name", "X"}})).changed);
  CHECK(!send(a, g, req("addGuest", {{"n", 3}, {"name", "X"}})).changed);          // guests don't add guests
  CHECK(!send(a, "B", req("profile", {{"as", g}, {"color", 1}})).changed);       // only its host speaks for it
  CHECK(send(a, "A", req("profile", {{"as", g}, {"name", "Kiddo"}})).changed && l.player(g)->name == "Kiddo");
  CHECK(!send(a, "A", req("invite", {{"as", g}, {"to", "B"}})).changed);         // a guest can't invite

  // Invites: only the leader; the answer joins the group.
  CHECK(!send(a, "A", req("invite", {{"to", g}})).changed);
  CHECK(send(a, "A", req("invite", {{"to", "B"}})).changed && l.invites.size() == 1);
  CHECK(!send(a, "C", req("inviteAnswer", {{"from", "A"}, {"yes", true}})).changed);   // not invited
  CHECK(send(a, "B", req("inviteAnswer", {{"from", "A"}, {"yes", false}})).changed && l.invites.empty());
  CHECK(group_of(l, "B") == "B");
  CHECK(send(a, "A", req("invite", {{"to", "B"}})).changed);
  CHECK(send(a, "B", req("inviteAnswer", {{"from", "A"}, {"yes", true}})).changed);
  CHECK(group_of(l, "B") == "A" && group_members(l, "A").size() == 3);
  CHECK(!send(a, "B", req("invite", {{"to", "C"}})).changed);   // only the leader invites

  // The state's JSON keeps all of it.
  {
    Lobby copy;
    std::string why;
    CHECK(lobby_from(json::parse(lobby_json(l).dump()), &copy, &why));
    CHECK(lobby_json(copy) == lobby_json(l));
    json bad = lobby_json(l);
    for (auto& p : bad["players"]) if (p["id"] == "B") p["group"] = g;   // a guest can't lead
    CHECK(!lobby_from(bad, &copy, &why));
  }

  // A room: a group joins together, each picking a port; the room with too few ports for it says so.
  Rules r2 = rules4();
  r2.ports = 2;
  CHECK(send(a, "C", req("createRoom", {{"name", "small"}, {"rules", rules_json(r2)}})).changed);
  const int small = l.rooms.back().id;
  CHECK(send(a, "C", req("createRoom", {{"name", "big"}, {"rules", rules_json(rules4())}})).changed);   // C moves
  const int big = l.rooms.back().id;
  CHECK(!l.room(small));   // the empty room went
  const std::string why_full = send(a, "A", req("joinRoom", {{"room", big}})).refused;
  CHECK(why_full.empty());
  CHECK(l.joins.size() == 1 && l.joins[0].members.size() == 3 && l.player("A")->room < 0);
  CHECK(send(a, "A", req("groupPort", {{"port", 2}})).changed);
  CHECK(!send(a, "B", req("groupPort", {{"port", 2}})).changed);   // the group's own pick
  CHECK(!send(a, "B", req("groupPort", {{"port", 0}})).changed);   // C's
  CHECK(send(a, "B", req("groupPort", {{"port", 1}})).changed);
  CHECK(l.player("B")->room < 0);
  CHECK(send(a, "A", req("groupPort", {{"as", g}, {"port", 3}})).changed);
  // Everyone picked: all in, on their ports, with their cards' characters, the costume the next free one.
  CHECK(l.joins.empty());
  const Room* r = l.room(big);
  CHECK(r && l.player("A")->room == big && l.player("B")->room == big && l.player(g)->room == big);
  CHECK(r->seats[2].player == "A" && r->seats[1].player == "B" && r->seats[3].player == g);
  CHECK(r->seats[2].character == 2 && r->seats[1].character == 2 && r->seats[3].character == 2);
  CHECK(r->seats[1].costume != r->seats[2].costume && r->seats[3].costume != r->seats[2].costume &&
        r->seats[3].costume != r->seats[1].costume);
  // Team Battle: a group starts on one team.
  {
    Rules t = r->rules;
    t.teams = true;
    CHECK(send(a, "C", req("rules", {{"room", big}, {"rules", rules_json(t)}})).changed);
  }
  CHECK(send(a, "A", req("leaveRoom")).changed);   // takes the guest
  CHECK(l.player(g)->room < 0 && l.player("B")->room == big);
  CHECK(send(a, "B", req("leaveRoom")).changed);
  CHECK(send(a, "A", req("joinRoom", {{"room", big}, {"port", 0}})).refused == "that port is taken");
  CHECK(send(a, "A", req("joinRoom", {{"room", big}})).refused.empty());
  CHECK(!send(a, "A", req("groupPort", {{"port", 0}})).changed);
  CHECK(send(a, "B", req("groupPort", {{"port", 1}})).changed);
  CHECK(send(a, "A", req("groupPort", {{"as", g}, {"port", 2}})).changed);
  CHECK(l.joins.size() == 1);   // A hasn't picked yet
  CHECK(send(a, "A", req("groupPort", {{"port", 3}})).changed && l.joins.empty());
  r = l.room(big);
  CHECK(r->seats[3].team == r->seats[1].team && r->seats[2].team == r->seats[1].team && r->seats[0].team != r->seats[1].team);
  // A group too big for a room: all go in, the first on the free port and the others in its line.
  CHECK(send(a, "A", req("leaveRoom")).changed && send(a, "B", req("leaveRoom")).changed);
  CHECK(send(a, "C", req("createRoom", {{"name", "duo"}, {"rules", rules_json(r2)}})).changed);
  CHECK(send(a, "A", req("joinRoom", {{"room", l.rooms.back().id}})).changed);
  r = &l.rooms.back();
  CHECK(l.joins.empty() && r->seats[1].player == "A" && line_place(*r, "B") > 0 && line_place(*r, g) > 0);
  CHECK(send(a, "A", req("leaveRoom")).changed);   // takes the guest; B is next
  CHECK(l.rooms.back().seats[1].player == "B" && l.rooms.back().line.empty());
  CHECK(send(a, "B", req("leaveRoom")).changed);
  CHECK(send(a, "C", req("leaveRoom")).changed);
  // A new room with fewer ports than its maker's group: their guest picks the free one, the partner waits in the line,
  // and doesn't take the port while the guest is choosing.
  CHECK(send(a, "A", req("createRoom", {{"name", "pair"}, {"rules", rules_json(r2)}, {"port", 1}})).changed);
  {
    const int pair = l.rooms.back().id;
    CHECK(l.room(pair)->seats[1].player == "A" && line_place(*l.room(pair), "B") > 0 && l.player("B")->room == pair);
    CHECK(l.joins.size() == 1 && l.joins[0].members == std::vector<std::string>{g} && l.room(pair)->seats[0].kind == SeatKind::Closed);
    a.advance_ready_rooms();
    CHECK(send(a, "A", req("groupPort", {{"as", g}, {"port", 0}})).changed && l.joins.empty());
    CHECK(l.room(pair)->seats[0].player == g && line_place(*l.room(pair), "B") == 1);
    CHECK(send(a, "A", req("leaveRoom")).changed && l.room(pair) && l.port_of("B") >= 0);
    CHECK(send(a, "B", req("leaveRoom")).changed && !l.room(pair));
  }
  // The partner without a guest to come first: they pick the port, nobody waits.
  CHECK(send(a, "B", req("createRoom", {{"name", "pair2"}, {"rules", rules_json(r2)}})).changed);
  {
    const int pair = l.rooms.back().id;
    CHECK(l.joins.size() == 1 && l.joins[0].members.size() == 1 && l.room(pair)->line.size() == 1);
    CHECK(send(a, "B", req("groupCancel")).changed);
    if (l.player("A")->room >= 0) CHECK(send(a, "A", req("leaveRoom")).changed);
    if (l.player("B")->room >= 0) CHECK(send(a, "B", req("leaveRoom")).changed);
    CHECK(!l.room(pair) && l.player(g)->room < 0);
  }

  // A guest's own ready, its port's requests.
  CHECK(send(a, "C", req("createRoom", {{"name", "q"}, {"rules", rules_json(rules4())}})).changed);
  const int q = l.rooms.back().id;
  CHECK(send(a, "A", req("joinRoom", {{"room", q}})).refused.empty());
  CHECK(send(a, "A", req("groupPort", {{"port", 1}})).changed);
  CHECK(send(a, "B", req("groupPort", {{"port", 2}})).changed);
  CHECK(send(a, "A", req("groupPort", {{"as", g}, {"port", 3}})).changed && l.joins.empty());
  CHECK(send(a, "A", req("pick", {{"as", g}, {"room", q}, {"port", 3}, {"char", 9}, {"costume", 0}, {"team", 0}})).changed);
  CHECK(!send(a, "A", req("pick", {{"as", g}, {"room", q}, {"port", 1}, {"char", 9}, {"costume", 0}, {"team", 0}})).changed);
  CHECK(send(a, "A", req("ready", {{"as", g}, {"room", q}, {"on", true}})).changed && l.room(q)->seats[3].ready);

  // Leaving the group: the guest goes with its host; the next member leads.
  CHECK(send(a, "A", req("leaveGroup")).changed);
  CHECK(group_of(l, "B") == "B" && group_of(l, g) == "A" && group_of(l, "A") == "A");
  // Removing a guest; a player gone takes their guests, invitations and joins.
  CHECK(send(a, "A", req("invite", {{"to", "C"}})).changed);
  CHECK(send(a, "A", req("removeGuest", {{"guest", g}})).changed && !l.player(g));
  CHECK(l.room(q)->seats[3].kind == SeatKind::Closed);
  CHECK(send(a, "A", req("addGuest", {{"n", 3}, {"name", "Two"}})).changed);
  CHECK(l.player(guest_id("A", 3))->room == q);   // in its host's room, on a free port
  a.remove_player("A");
  CHECK(!l.player("A") && !l.player(guest_id("A", 3)) && l.invites.empty());
  CHECK(send(a, "C", req("addGuest", {{"n", 2}, {"name", "Cg"}})).changed);
  CHECK(next_owner(l, "B") == "C");   // never a guest
}

// Spectating (the lobby screen's Y): in the room without a port; Room Rules' Spectators, not Joining, decides.
static void test_spectating() {
  Authority a = make();
  a.create("SPC", "A", "Alice", 8);
  for (const char* id : {"B", "D", "E", "F"}) CHECK(send(a, id, req("hello", {{"name", std::string("P") + id}})).changed);
  CHECK(send(a, "A", req("createRoom", {{"name", "R"}, {"rules", rules_json(rules4())}})).changed);
  const int room = a.state().rooms.at(0).id;
  CHECK(send(a, "B", req("joinRoom", {{"room", room}})).changed);
  CHECK(send(a, "D", req("joinRoom", {{"room", room}, {"watch", true}})).changed);
  CHECK(a.state().player("D")->room == room && a.state().port_of("D") < 0);   // in the room, no port
  Rules closed = rules4();
  closed.joining = false;
  CHECK(send(a, "A", req("rules", {{"room", room}, {"rules", rules_json(closed)}})).changed);
  CHECK(send(a, "E", req("joinRoom", {{"room", room}})).refused == "the room is closed");
  CHECK(send(a, "E", req("joinRoom", {{"room", room}, {"watch", true}})).changed);   // spectators still welcome
  CHECK(a.state().port_of("E") < 0);
  for (const char* id : {"A", "B"}) {
    const int p = a.state().port_of(id);
    CHECK(send(a, id, req("pick", {{"room", room}, {"port", p}, {"char", 2}, {"costume", 0}, {"team", 0}})).changed);
  }
  CHECK(ready_all(a, room).changed);   // the spectators don't hold the room's start
  CHECK(send(a, "A", req("stage", {{"room", room}, {"stage", 31}})).changed);
  const Room* r = a.state().room(room);
  CHECK(r->phase == Phase::Match && plays_now(*r, "A") && plays_now(*r, "B") && !plays_now(*r, "D") &&
        !plays_now(*r, "E"));
  CHECK(!send(a, "D", req("matchEnd", {{"room", room}, {"match", r->setup.match_id}, {"winners", {0}}})).changed);
  CHECK(send(a, "F", req("joinRoom", {{"room", room}, {"watch", true}})).changed);   // while it plays too
  Rules none = closed;
  none.spectators = false;
  CHECK(send(a, "F", req("leaveRoom", json::object())).changed);
  for (const char* id : {"A", "B"})
    CHECK(send(a, id, req("matchEnd", {{"room", room}, {"match", a.state().room(room)->setup.match_id}, {"winners", {0}}})).changed ||
          a.state().room(room)->phase != Phase::Match);
  CHECK(a.state().room(room)->phase == Phase::Css);
  // Two ports are free, and still nobody who came to spectate is in the line or on a port.
  CHECK(a.state().room(room)->line.empty() && a.state().port_of("D") < 0 && a.state().port_of("E") < 0);
  // The spectate window's Y: into the line (here a free port at once), out of it again, never twice, not when closed.
  CHECK(send(a, "D", req("line", {{"on", true}})).refused == "the room is closed");
  CHECK(!send(a, "D", req("line", json::object())).refused.empty());
  closed.joining = true;
  CHECK(send(a, "A", req("rules", {{"room", room}, {"rules", rules_json(closed)}})).changed);
  CHECK(send(a, "D", req("line", {{"on", true}})).changed && a.state().port_of("D") >= 0);
  CHECK(!send(a, "D", req("line", {{"on", true}})).changed);
  CHECK(send(a, "E", req("line", {{"on", true}})).changed && a.state().port_of("E") >= 0);
  CHECK(send(a, "F", req("joinRoom", {{"room", room}, {"watch", true}})).changed);
  CHECK(send(a, "F", req("line", {{"on", true}})).changed && line_place(*a.state().room(room), "F") == 1);
  CHECK(!send(a, "F", req("line", {{"on", true}})).changed);
  CHECK(send(a, "F", req("line", {{"on", false}})).changed && line_place(*a.state().room(room), "F") == 0 && a.state().player("F")->room == room);
  CHECK(!send(a, "F", req("line", {{"on", false}})).changed);
  CHECK(send(a, "F", req("leaveRoom", json::object())).changed);
  CHECK(send(a, "A", req("rules", {{"room", room}, {"rules", rules_json(none)}})).changed);
  CHECK(send(a, "F", req("joinRoom", {{"room", room}, {"watch", true}})).refused == "the room has no spectators");
}

// Room Rules' Who plays next: the line, and who gives up their port for each of its values (the user, 2026-12-21).
struct Rot {
  Authority a = make();
  int room = 0;
  Rot(int ports, Rotation rotation, int wins, std::initializer_list<const char*> ids, bool teams = false, SetLength set = SetLength::Off) {
    a.create("ROT", "A", "PA", 10);
    Rules r = rules4();
    r.ports = ports; r.rotation = rotation; r.rotation_wins = wins; r.teams = teams; r.set = set;
    CHECK(send(a, "A", req("createRoom", {{"name", "R"}, {"rules", rules_json(r)}})).changed);
    room = a.state().rooms.at(0).id;
    for (const char* id : ids) {
      CHECK(send(a, id, req("hello", {{"name", std::string("P") + id}})).changed);
      CHECK(send(a, id, req("joinRoom", {{"room", room}})).changed);
    }
  }
  const Room& r() const { return *a.state().room(room); }
  // The ports' players, "-" free, small letters sitting out; then the line: "AB C".
  std::string at() const {
    std::string s, l;
    for (const Seat& x : r().seats) s += x.kind == SeatKind::Closed ? "-" : x.kind == SeatKind::Out ? std::string(1, (char)(x.player[0] + 32)) : x.player;
    for (const std::string& id : r().line) l += id;
    Lobby copy;   // every game reads the same
    std::string why;
    CHECK(lobby_from(lobby_json(a.state()), &copy, &why) && lobby_json(copy) == lobby_json(a.state()));
    return s + " " + l;
  }
  Outcome seat(const std::string& who, const std::string& of, const char* action) {
    return send(a, who, req("seat", {{"room", room}, {"port", a.state().port_of(of)}, {"action", action}}));
  }
  void start() {
    for (size_t i = 0; i < r().seats.size(); ++i) {
      const Seat s = r().seats[i];
      if (s.kind == SeatKind::Human && s.character == kNone)
        CHECK(send(a, s.player, req("pick", {{"room", room}, {"port", (int)i}, {"char", 2}, {"costume", (int)i % 4}, {"team", s.team}})).changed);
    }
    ready_all(a, room);
    CHECK(r().phase == Phase::StageSelect);
    CHECK(send(a, "A", req("stage", {{"room", room}, {"stage", 31}})).changed || r().phase == Phase::StageSelect);
    if (r().phase != Phase::Match) CHECK(send(a, r().seats[0].player, req("stage", {{"room", room}, {"stage", 31}})).changed);
    CHECK(r().phase == Phase::Match);
  }
  int port(const std::string& id) const {
    for (size_t i = 0; i < r().setup.seats.size(); ++i) if (r().setup.seats[i].player == id) return (int)i;
    return -1;
  }
  // A match won by `won` (none: a tie).
  std::string play(std::initializer_list<const char*> won) {
    start();
    json w = json::array();
    for (const char* id : won) w.push_back(port(id));
    CHECK(all_back(a, room, w));
    return at();
  }
};

static void test_rotation() {
  {   // Winner stays: the loser to the end of the line, the next one onto their port; a tie moves nobody.
    Rot t(2, Rotation::WinnerStays, 3, {"B", "C", "D"});
    CHECK(t.at() == "AB CD" && line_place(t.r(), "C") == 1 && line_place(t.r(), "D") == 2 && line_place(t.r(), "A") == 0);
    CHECK(t.play({"A"}) == "AC DB");
    CHECK(t.play({}) == "AC DB");
    CHECK(t.play({"C"}) == "DC BA");
    // Someone leaving the room, from the line and from a port.
    CHECK(send(t.a, "B", req("leaveRoom", json::object())).changed);
    CHECK(t.at() == "DC A");
    CHECK(send(t.a, "D", req("leaveRoom", json::object())).changed);
    CHECK(t.at() == "AC ");
    CHECK(t.play({"C"}) == "AC ");   // nobody waits: nobody leaves
    // Watching isn't waiting: a free port isn't theirs.
    CHECK(send(t.a, "D", req("joinRoom", {{"room", t.room}, {"watch", true}})).changed);
    CHECK(t.play({"C"}) == "AC " && line_place(t.r(), "D") == 0);
  }
  {   // The ports change only once everyone is back; a player gone during the match frees their port at once.
    Rot t(2, Rotation::WinnerStays, 3, {"B", "C", "D"});
    t.start();
    const std::string m = t.r().setup.match_id;
    CHECK(send(t.a, "A", req("matchEnd", {{"room", t.room}, {"match", m}, {"winners", {0}}})).changed);
    CHECK(t.at() == "AB CD" && t.r().leaving == std::vector<std::string>{"B"});
    Authority other = make();   // the lobby's owner goes meanwhile: the next one carries on
    other.adopt(t.a.state(), "B");
    CHECK(send(other, "B", req("matchEnd", {{"room", t.room}, {"match", m}, {"winners", {0}}})).changed);
    CHECK(other.state().room(t.room)->seats[1].player == "C" && other.state().room(t.room)->line == (std::vector<std::string>{"D", "B"}));
    t.a.remove_player("B");
    CHECK(t.at() == "AC D" && t.r().phase == Phase::Css);
  }
  {   // Winner leaves.
    Rot t(2, Rotation::WinnerLeaves, 3, {"B", "C"});
    CHECK(t.play({"A"}) == "CB A");
    CHECK(t.play({"B"}) == "CA B");
  }
  {   // Leaves after 2 wins: the loser each time, the winner too at two in a row; one waiting: the winner alone.
    Rot t(2, Rotation::LeavesAfterWins, 2, {"B", "C", "D"});
    CHECK(t.play({"A"}) == "AC DB");
    CHECK(t.play({"A"}) == "DB AC");
    Rot u(2, Rotation::LeavesAfterWins, 2, {"B", "C"});
    CHECK(u.play({"A"}) == "AC B");
    CHECK(u.play({"A"}) == "BC A");
    CHECK(u.play({"B"}) == "BA C");   // A's wins started over
    CHECK(u.play({"A"}) == "CA B");
    CHECK(u.play({"C"}) == "CB A");
  }
  {   // Owner stays: the owner whether they win or not, the others in turn.
    Rot t(2, Rotation::OwnerStays, 3, {"B", "C"});
    CHECK(t.play({"B"}) == "AC B");
    CHECK(t.play({"A"}) == "AB C");
    CHECK(t.play({}) == "AC B");
  }
  {   // Four ports, one waiting: one loser leaves, the one who has played longest.
    Rot t(4, Rotation::WinnerStays, 3, {"B", "C", "D", "E"});
    CHECK(t.at() == "ABCD E");
    CHECK(t.play({"A"}) == "AECD B");
    CHECK(t.play({"A"}) == "AEBD C");
    CHECK(t.play({"E"}) == "CEBD A");
  }
  {   // Teams: the newcomers on the losers' team.
    Rot t(4, Rotation::WinnerStays, 3, {"B", "C", "D", "E", "F"}, true);
    const auto team = [&](const char* id) { return t.r().seats[(size_t)t.a.state().port_of(id)].team; };
    // Two colours: A and C against B and D.
    for (const char* id : {"A", "B", "C", "D"})
      send(t.a, id, req("pick", {{"room", t.room}, {"port", t.a.state().port_of(id)}, {"char", 2}, {"costume", 0}, {"team", id[0] == 'A' || id[0] == 'C' ? 0 : 1}}));
    CHECK(t.play({"A", "C"}) == "AECF BD");
    CHECK(team("A") == 0 && team("C") == 0 && team("E") == 1 && team("F") == 1);
  }
  {   // A set: only at its end.
    Rot t(2, Rotation::WinnerStays, 3, {"B", "C"}, false, SetLength::BestOf3);
    for (int game = 1; game <= 2; ++game) {
      for (size_t i = 0; i < 2; ++i)
        if (t.r().seats[i].character == kNone)
          CHECK(send(t.a, t.r().seats[i].player, req("pick", {{"room", t.room}, {"port", (int)i}, {"char", 2}, {"costume", (int)i}, {"team", 0}})).changed);
      ready_all(t.a, t.room);
      CHECK(t.r().phase == Phase::StageSelect);
      while (t.r().phase == Phase::StageSelect) {
        const SetPlay& p = t.r().set;
        const SetStep step = set_steps(t.r().rules.set, p)[p.steps.size()];
        const std::vector<int> open = set_open(t.r().rules, p);
        json stages = json::array();
        for (int k = 0; k < step.count; ++k) stages.push_back(open[(size_t)k]);
        CHECK(send(t.a, p.players[step.seat], req("setStep", {{"room", t.room}, {"step", step.index}, {"stages", stages}})).changed);
      }
      CHECK(all_back(t.a, t.room, json::array({t.port("B")})));
      CHECK(t.at() == (game == 1 ? "AB C" : "CB A"));
    }
  }
  {   // L+R+A+Start: who quit lost.
    Rot t(2, Rotation::WinnerStays, 3, {"B", "C"});
    t.start();
    const std::string m = t.r().setup.match_id;
    for (const char* id : {"A", "B"}) CHECK(send(t.a, id, req("matchEnd", {{"room", t.room}, {"match", m}, {"quit", 0}})).changed);
    CHECK(t.at() == "CB A");
    // With more than two, nobody but them.
    Rot u(3, Rotation::WinnerStays, 3, {"B", "C", "D", "E"});
    u.start();
    const std::string n = u.r().setup.match_id;
    for (const char* id : {"A", "B", "C"}) CHECK(send(u.a, id, req("matchEnd", {{"room", u.room}, {"match", n}, {"quit", 2}})).changed);
    CHECK(u.at() == "ABD EC");
  }
  {   // Sitting out with someone waiting: the port is kept until the others are ready, or the match ends.
    Rot t(2, Rotation::WinnerStays, 3, {"B", "C"});
    CHECK(send(t.a, "A", req("pick", {{"room", t.room}, {"port", 0}, {"char", 2}, {"costume", 0}, {"team", 0}})).changed);
    CHECK(t.seat("B", "B", "leave").changed);
    CHECK(t.at() == "Ab C");
    CHECK(t.seat("B", "B", "take").changed && t.at() == "AB C");
    CHECK(t.seat("B", "B", "leave").changed);
    CHECK(send(t.a, "A", req("ready", {{"room", t.room}, {"on", true}})).changed);
    CHECK(t.at() == "AC " && t.r().phase == Phase::Css);   // C picks and readies first; B watches
    Rot u(3, Rotation::WinnerStays, 3, {"B", "C", "D"});
    CHECK(u.seat("C", "C", "leave").changed && u.at() == "ABc D");
    CHECK(u.play({"A"}) == "ABD ");   // the port nobody played on goes first
  }
  {   // Set to stand by on the results: their port to the line, and they wait again.
    Rot t(2, Rotation::WinnerStays, 3, {"B", "C"});
    t.start();
    CHECK(send(t.a, "A", req("matchEnd", {{"room", t.room}, {"match", t.r().setup.match_id}, {"winners", {0}}})).changed);
    CHECK(t.seat("A", "B", "standby").changed);
    CHECK(t.at() == "AC B" && t.r().phase == Phase::Css && on_results(t.r(), "B"));
  }
  {   // A guest waits and plays as any player; a state that names nobody is refused.
    Rot t(2, Rotation::WinnerStays, 3, {"B", "C"});
    json bad = lobby_json(t.a.state());
    bad["rooms"][0]["line"] = json::array({"nobody"});
    Lobby out;
    std::string why;
    CHECK(!lobby_from(bad, &out, &why) && why == "line");
    bad["rooms"][0].erase("line");   // a game from before the line
    CHECK(lobby_from(bad, &out, &why) && out.rooms[0].line.empty());
  }
}

// Doubles (the user, 2026-12-21): with two waiting a whole team changes, a group kept together; with one, one player.
static void test_rotation_doubles() {
  const auto pair_up = [](Rot& t, const char* x, const char* y) {
    CHECK(send(t.a, x, req("invite", {{"to", y}})).changed);
    CHECK(send(t.a, y, req("inviteAnswer", {{"from", x}, {"yes", true}})).changed);
  };
  // A and C against B and D.
  const auto colours = [](Rot& t) {
    for (const char* id : {"A", "B", "C", "D"})
      send(t.a, id, req("pick", {{"room", t.room}, {"port", t.a.state().port_of(id)}, {"char", 2}, {"costume", 0}, {"team", id[0] == 'A' || id[0] == 'C' ? 0 : 1}}));
  };
  const auto hello = [](Rot& t, std::initializer_list<const char*> ids) {
    for (const char* id : ids) CHECK(send(t.a, id, req("hello", {{"name", id}})).changed);
  };
  const auto team = [](Rot& t, const char* id) { return t.r().seats[(size_t)t.a.state().port_of(id)].team; };
  {   // Five players: one loser. Six: the losing team.
    Rot t(4, Rotation::WinnerStays, 3, {"B", "C", "D", "E"}, true);
    colours(t);
    CHECK(t.play({"A", "C"}) == "AECD B" && team(t, "E") == 1);
    CHECK(send(t.a, "F", req("hello", {{"name", "F"}})).changed && send(t.a, "F", req("joinRoom", {{"room", t.room}})).changed);
    CHECK(t.play({"A", "C"}) == "AFCB DE" || t.at() == "ABCF ED" || t.at() == "ABCF DE" || t.at() == "AFCB ED");
    CHECK(team(t, "B") == 1 && team(t, "F") == 1);
  }
  {   // A group gets in line together and goes in together, before one who waits alone; never twice before them.
    Rot t(4, Rotation::WinnerStays, 3, {"B", "C", "D", "E"}, true);
    colours(t);
    pair_up(t, "B", "D");
    hello(t, {"F", "G"});
    pair_up(t, "F", "G");
    CHECK(send(t.a, "F", req("joinRoom", {{"room", t.room}})).changed);   // both come
    CHECK(t.at() == "ABCD EFG" && t.a.state().player("G")->room == t.room);
    CHECK(t.play({"A", "C"}) == "AFCG EBD" && t.r().passed == std::vector<std::string>{"E"});
    CHECK(team(t, "F") == 1 && team(t, "G") == 1);
    // E's turn: alone, so one of the losers, and the group behind them stays whole.
    CHECK(t.play({"A", "C"}) == "AECG BDF" && t.r().passed.empty());
    CHECK(t.play({"A", "C"}) == "ABCD FGE" || t.at() == "ADCB FGE" || t.at() == "ABCD FEG" || t.at() == "ABCD GEF" || t.at() == "ABCD FGE");
    CHECK(team(t, "B") == 1 && team(t, "D") == 1);
  }
  {   // Leaves after 2 wins: the winning team first; three waiting never split the other one.
    Rot t(4, Rotation::LeavesAfterWins, 2, {"B", "C", "D", "E", "F", "G"}, true);
    colours(t);
    CHECK(t.play({"A", "C"}) == "AECF GBD");
    CHECK(t.play({"A", "C"}) == "GEBF DAC");
    CHECK(team(t, "G") == 0 && team(t, "B") == 0 && team(t, "E") == 1);
  }
  {   // Winner leaves: the whole winning team.
    Rot t(4, Rotation::WinnerLeaves, 3, {"B", "C", "D", "E", "F"}, true);
    colours(t);
    CHECK(t.play({"B", "D"}) == "AECF BD");
  }
  {   // Owner stays: the partner in the owner's group too; one who isn't takes their turn.
    Rot t(4, Rotation::OwnerStays, 3, {"B", "C", "D", "E", "F"}, true);
    colours(t);
    pair_up(t, "A", "C");
    CHECK(t.play({"B", "D"}) == "AECF BD");
    CHECK(t.play({"A", "C"}) == "ABCD EF");
    Rot u(4, Rotation::OwnerStays, 3, {"B", "C", "D", "E", "F"}, true);
    colours(u);
    CHECK(u.play({"A", "C"}) == "AECF BD");
    CHECK(u.play({"A", "C"}) == "AEBF DC" && team(u, "B") == 0);
  }
  {   // The leader leaves while the group chooses its ports: the join goes too, and the state is still one others take.
    Rot t(4, Rotation::WinnerStays, 3, {}, true);
    hello(t, {"F", "G"});
    pair_up(t, "F", "G");
    CHECK(send(t.a, "F", req("joinRoom", {{"room", t.room}})).changed && t.a.state().joins.size() == 1);
    CHECK(send(t.a, "F", req("leaveGroup", json::object())).changed && t.a.state().joins.empty());
    Lobby copy;
    std::string why;
    CHECK(lobby_from(lobby_json(t.a.state()), &copy, &why));
  }
  {   // A team that leaves the room: the next two are the second team.
    Rot t(4, Rotation::WinnerStays, 3, {"B", "C", "D"}, true);
    colours(t);
    t.start();
    for (const char* id : {"E", "F"}) CHECK(send(t.a, id, req("hello", {{"name", id}})).changed && send(t.a, id, req("joinRoom", {{"room", t.room}})).changed);
    CHECK(send(t.a, "B", req("leaveRoom", json::object())).changed && send(t.a, "D", req("leaveRoom", json::object())).changed);
    CHECK(t.at() == "AECF " && team(t, "E") == 1 && team(t, "F") == 1);
  }
}

// Random requests from eight players in one room, whatever they answer: everyone has one place, the line never waits
// beside a free port, every state reads back, and matches keep being played.
static void test_rotation_random() {
  uint32_t x = 2463534242u;
  const auto rnd = [&](int n) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return (int)(x % (uint32_t)n); };
  int matches = 0, waited = 0, none = 0;
  for (int run = 0; run < 100; ++run) {
    const int matches_before = matches;
    const SetLength set = run % 5 == 4 ? SetLength::BestOf3 : SetLength::Off;
    Rot t(2 + run % 3, (Rotation)(run % 4), 2, {"B", "C", "D", "E"}, run % 7 == 3, set);
    for (const char* id : {"F", "G"}) CHECK(send(t.a, id, req("hello", {{"name", id}})).changed);
    for (int k = 0; k < 400 && t.a.state().room(t.room); ++k) {
      const std::string who(1, (char)('A' + rnd(7)));
      const Room before = t.r();
      const int ports = (int)before.seats.size(), port = t.a.state().port_of(who);
      const json at = {{"room", t.room}, {"port", port < 0 ? rnd(ports) : port}};
      const auto with = [&](json f) { for (auto it = at.begin(); it != at.end(); ++it) if (!f.count(it.key())) f[it.key()] = it.value(); return f; };
      const int what = rnd(21);
      if (what == 20) {   // groups made and left
        const std::string to(1, (char)('A' + rnd(7)));
        if (rnd(4) == 0) send(t.a, who, req("leaveGroup", json::object()));
        else if (send(t.a, who, req("invite", {{"to", to}})).changed) send(t.a, to, req("inviteAnswer", {{"from", group_of(t.a.state(), who)}, {"yes", true}}));
        continue;
      }
      // Every member of a group that is joining picks a port, most of the time.
      if (rnd(3)) for (const GroupJoin j : std::vector<GroupJoin>(t.a.state().joins))
        for (const std::string& m : j.members) for (int k = 0; k < 8; ++k)
          if (send(t.a, m, req("groupPort", {{"port", rnd(ports)}})).changed) break;
      if (what == 0) send(t.a, who, req("leaveRoom", json::object()));
      else if (what <= 2) send(t.a, who, req("joinRoom", rnd(4) ? json{{"room", t.room}} : json{{"room", t.room}, {"watch", true}}));
      else if (what == 3) send(t.a, who, req("seat", with({{"action", rnd(2) ? "tab" : "leave"}})));
      else if (what == 4) send(t.a, who, req("seat", with({{"action", "take"}})));
      else if (what == 5) send(t.a, who, req("seat", with({{"port", rnd(ports)}, {"action", rnd(2) ? "standby" : "close"}})));
      else if (what <= 8) send(t.a, who, req("pick", with({{"char", 2}, {"costume", rnd(4)}, {"team", rnd(2)}})));
      else if (what <= 13) send(t.a, who, req("ready", with({{"on", true}})));
      else if (before.phase == Phase::StageSelect && before.set.on()) {
        const SetStep step = set_steps(before.rules.set, before.set)[before.set.steps.size()];
        const std::vector<int> open = set_open(before.rules, before.set);
        json stages = json::array();
        for (int i = 0; i < step.count; ++i) stages.push_back(open[(size_t)i]);
        send(t.a, before.set.players[step.seat], req("setStep", {{"room", t.room}, {"step", step.index}, {"stages", stages}}));
      } else if (before.phase == Phase::StageSelect) send(t.a, who, req("stage", {{"room", t.room}, {"stage", 31}}));
      else if (before.phase == Phase::Match)
        send(t.a, who, req("matchEnd", rnd(6) ? json{{"room", t.room}, {"match", before.setup.match_id}, {"winners", {rnd(ports)}}}
                                              : json{{"room", t.room}, {"match", before.setup.match_id}, {"quit", rnd(ports)}}));
      const Room* r = t.a.state().room(t.room);
      if (!r) break;
      if (before.phase != Phase::Match && r->phase == Phase::Match) ++matches;
      if (!r->line.empty()) ++waited;
      std::set<std::string> seen;
      bool open_port = false;
      for (const Seat& s : r->seats) {
        if (s.kind == SeatKind::Closed) open_port = true;
        if (s.player.empty()) continue;
        CHECK(seen.insert(s.player).second && t.a.state().player(s.player)->room == t.room);
      }
      for (const std::string& id : r->line) CHECK(seen.insert(id).second && t.a.state().player(id)->room == t.room);
      for (const std::string& id : r->passed) CHECK(line_place(*r, id) > 0);
      CHECK(!open_port || r->line.empty() || r->phase == Phase::StageSelect);
      Lobby copy;
      std::string why;
      if (!lobby_from(lobby_json(t.a.state()), &copy, &why)) { std::printf("refused: %s\n", why.c_str()); CHECK(false); }
    }
    if (matches == matches_before) ++none;
  }
  std::printf("random rooms: %d matches, %d steps with a line, %d rooms without a match\n", matches, waited, none);
  CHECK(matches > 100 && waited > 1000 && none < 50);
}

// Guests from the room's select (the user, 2026-12-23): on the port they chose, the next free one when somebody was
// first, in the room's line when none is free; players asked to a port of any room; the profile maker holds the match.
static void room_ports() {
  Authority a = make();
  a.create("PORTS1", "A", "Ann", 16);
  for (const char* id : {"B", "C", "D"}) CHECK(send(a, id, req("hello", {{"name", id}})).changed);
  CHECK(send(a, "A", req("createRoom", {{"name", "Room"}, {"rules", rules_json(rules4())}})).changed);
  const int id = a.state().rooms[0].id;
  const auto room = [&]() -> const Room& { return *a.state().room(id); };
  const std::string g2 = guest_id("A", 2), g3 = guest_id("A", 3), g4 = guest_id("A", 4);
  CHECK(!send(a, "A", req("addGuest", {{"n", 2}, {"name", "Two"}, {"port", 9}})).refused.empty() && !a.state().player(g2));
  CHECK(send(a, "A", req("addGuest", {{"n", 2}, {"name", "Two"}, {"port", 2}})).changed && a.state().port_of(g2) == 2);
  CHECK(send(a, "A", req("addGuest", {{"n", 3}, {"name", "Three"}, {"port", 2}})).changed && a.state().port_of(g3) == 3);   // taken: the next
  // Asked to the last free port, in a room that plays VS mode.
  CHECK(!send(a, "C", req("ask", {{"to", "D"}, {"port", 1}})).refused.empty());   // not in the room
  CHECK(send(a, "A", req("ask", {{"to", "B"}, {"port", 1}})).changed && room().asked.size() == 1);
  CHECK(send(a, "B", req("askAnswer", {{"room", id}, {"yes", true}})).changed && a.state().port_of("B") == 1 && room().asked.empty());
  // Every port taken: in the line, and onto the port somebody leaves.
  CHECK(send(a, "A", req("addGuest", {{"n", 4}, {"name", "Four"}, {"port", 0}})).changed);
  CHECK(a.state().port_of(g4) < 0 && line_place(room(), g4) == 1);
  CHECK(send(a, "A", req("removeGuest", {{"guest", g3}})).changed && a.state().port_of(g4) == 3 && room().line.empty());
  // A guest waiting who goes leaves the line.
  CHECK(send(a, "A", req("addGuest", {{"n", 3}, {"name", "Three"}})).changed && line_place(room(), g3) == 1);
  CHECK(send(a, "A", req("removeGuest", {{"guest", g3}})).changed && room().line.empty());
  // A room closed to joiners: only its owner asks.
  Rules shut = room().rules;
  shut.joining = false;
  CHECK(send(a, "B", req("leaveRoom")).changed);
  CHECK(send(a, "A", req("rules", {{"room", id}, {"rules", rules_json(shut)}})).changed);
  CHECK(send(a, "A", req("ask", {{"to", "B"}, {"port", 1}})).changed && send(a, "A", req("unask", {{"port", 1}})).changed);
  // The profile maker: its port goes with it, and nobody readies meanwhile.
  CHECK(send(a, "A", req("status", {{"status", "profile"}, {"adjusts", 2}})).changed);
  CHECK(a.state().player("A")->status == Status::Profile && a.state().player("A")->adjusts == 2 && in_menus(room(), *a.state().player("A")));
  Lobby back;
  std::string why;
  CHECK(lobby_from(json::parse(lobby_json(a.state()).dump()), &back, &why) && back.player("A")->adjusts == 2 && back.player("A")->status == Status::Profile);
  CHECK(send(a, "A", req("pick", {{"room", id}, {"port", 2}, {"char", 2}, {"costume", 0}, {"team", 0}, {"as", g2}})).changed);
  CHECK(!send(a, "A", req("ready", {{"room", id}, {"on", true}, {"as", g2}})).refused.empty());
  CHECK(send(a, "A", req("status", {{"status", "here"}})).changed && a.state().player("A")->adjusts == -1);
  CHECK(send(a, "A", req("ready", {{"room", id}, {"on", true}, {"as", g2}})).changed);
}

// File sync is on in a new lobby, and off, once the owner says so, is off in every game (the state leaves it out then).
static void test_file_sync_default() {
  Authority a([] { return 1u; });
  a.create("FSYN", "A", "Ann", 8);
  Lobby seen;
  std::string why;
  CHECK(lobby_from(lobby_json(a.state()), &seen, &why) && seen.file_sync);
  CHECK(a.apply("A", {{"op", "lobbySettings"}, {"fileSync", false}}).changed);
  CHECK(!a.state().file_sync && lobby_from(lobby_json(a.state()), &seen, &why) && !seen.file_sync);
}

int main() {
  test_file_sync_default();
  room_ports();
  test_rotation_random();
  test_base64();
  test_rotation();
  test_rotation_doubles();
  test_spectating();
  test_groups();
  test_practice();
  test_event_room();
  test_pieces();
  test_room_flow();
  test_match_off();
  test_rules_and_owners();
  test_room_rules();
  test_volleyball_set();
  test_stadium();
  test_ironman();
  test_ironman_keep();
  test_ironman_any();
  test_striking();
  test_stage_selection();
  test_menus_hold();
  test_sets();
  test_team_sets();
  {   // Additional Rules' Skip results: kept in the rules' JSON, off when an older message lacks it
    Rules r;
    r.skip_results = true;
    Rules back;
    CHECK(rules_from(json::parse(rules_json(r).dump()), &back, nullptr) && back.skip_results);
    json old = rules_json(Rules());
    old.erase("skipResults");
    CHECK(rules_from(old, &back, nullptr) && !back.skip_results);
  }
  test_hmn_button();
  test_sitting_out();
  test_bad_input();
  std::printf("lobby_test: %d checks passed\n", g_checks);
  return 0;
}
