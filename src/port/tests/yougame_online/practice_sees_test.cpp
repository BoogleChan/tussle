// What calls a practising player back, from a lobby's state (app/source/practice_sees.h).
//   g++ -std=c++17 -Ithird_party -Iruntime/online -Iapp/launcher -Iapp/source tests/yougame_online/practice_sees_test.cpp
//       runtime/online/lobby_*.cpp ... (as lobby_service_test)
#include <cstdio>
#include "practice_sees.h"
using namespace online::lobby;
static int bad = 0;
#define CHECK(x) do { if (!(x)) { ++bad; std::printf("line %d: %s\n", __LINE__, #x); } } while (0)

static Player player(const char* id, const char* name, int room, uint32_t joined, int character = kNone) {
  Player p; p.id = id; p.name = name; p.room = room; p.joined = joined; p.character = character; return p;
}
static Seat seat(SeatKind k, const char* who, int character = kNone) { Seat s; s.kind = k; s.player = who; s.character = character; return s; }

int main() {
  Lobby l;
  l.owner = "bob";
  l.players = {player("bob", "Bob", 1, 1, 9), player("kim", "Kim", 1, 2), player("me", "Me", 1, 3)};
  Room r;
  r.id = 1; r.name = "Room 1"; r.owner = "bob";
  r.seats = {seat(SeatKind::Human, "bob", 9), seat(SeatKind::Closed, "")};
  l.rooms = {r};
  auto see = [&] {
    service::Screen s = service::screen_of(l, "me");
    s.state = service::MenuState::Open;
    return source_port::lobby_sees(service::view_of(l, "me"), s);
  };
  // Only watching: no place in the line, even with a port free.
  CHECK(source_port::may_practise_in_room(service::view_of(l, "me")));
  auto v = see();
  CHECK(v.open && v.room == 1 && v.room_name == "Room 1" && !v.playing && v.line == 0);
  const auto spec = [&] { return source_port::spectates(service::view_of(l, "me"), service::screen_of(l, "me")); };
  CHECK(spec());
  // In line behind Kim, though Kim joined after; the screen lists them in the line's order.
  l.players[1].joined = 9;
  l.rooms[0].line = {"kim", "me"};
  v = see();
  CHECK(!spec());   // waiting for a port, not spectating
  CHECK(!v.playing && v.line == 2 && service::screen_of(l, "me").rooms[0].waiting[0].id == "kim");
  // Kim gets the port: next in line. Bob gives his up: the turn, against Kim.
  l.rooms[0].line = {"me"};
  l.rooms[0].seats[1] = seat(SeatKind::Human, "kim", 2);
  v = see();
  CHECK(!v.playing && v.line == 1);
  l.rooms[0].line = {"bob"};
  l.rooms[0].seats[0] = seat(SeatKind::Human, "me", 2);
  v = see();
  CHECK(v.playing && v.line == 0 && v.opponent.name == "Kim" && v.opponent.character == 2);
  l.rooms[0].line = {"me"};
  // While their match plays nobody is called.
  l.rooms[0].seats[0] = seat(SeatKind::Human, "bob", 9);
  l.rooms[0].phase = Phase::Match;
  l.rooms[0].setup.seats = l.rooms[0].seats;
  v = see();
  CHECK(!v.playing && v.line == 1);
  CHECK(v.match && !v.set);
  // Alone on a port: may practise; Bob joining is the match.
  l.rooms[0].phase = Phase::Css;
  l.players[0].room = l.players[1].room = -1;
  l.rooms[0].seats = {seat(SeatKind::Human, "me", 2), seat(SeatKind::Closed, "")};
  CHECK(source_port::may_practise_in_room(service::view_of(l, "me")));
  CHECK(source_port::practice_leaves(service::view_of(l, "me")).empty());   // they keep it
  v = see();
  CHECK(!v.playing && v.line == 0);
  l.players[0].room = 1;
  l.rooms[0].seats[1] = seat(SeatKind::Human, "bob", 9);
  // On a port with Bob there: may practise all the same, sitting out for it (the user, 2026-12-22).
  CHECK(source_port::may_practise_in_room(service::view_of(l, "me")));
  CHECK(source_port::practice_leaves(service::view_of(l, "me")) == std::vector<int>{0});
  v = see();
  CHECK(v.playing && v.opponent.name == "Bob" && v.opponent.character == 9);
  // His teammate is not who they play.
  l.rooms[0].rules.teams = true;
  l.rooms[0].seats[0].team = l.rooms[0].seats[1].team = 1;
  CHECK(!see().playing);
  // Kim, of their group, on their team: named; on the other team or another group's: not.
  l.players[1].room = 1;
  l.rooms[0].seats.push_back(seat(SeatKind::Human, "kim", 2));
  l.rooms[0].seats[1].team = 2; l.rooms[0].seats[2].team = 1;
  v = see();
  CHECK(v.playing && v.mate.empty() && !v.mate_in);
  l.players[2].group = "kim";
  v = see();
  CHECK(v.mate == "Kim" && v.mate_in && v.opponent.name == "Bob");
  l.rooms[0].seats[2].team = 2;
  v = see();
  CHECK(v.mate.empty() && v.mate_in);
  l.players[2].group.clear();
  l.players[1].room = -1;
  l.rooms[0].seats.pop_back();
  l.rooms[0].seats[1].team = 1;
  // Sitting out on their own port: not in line.
  l.rooms[0].rules.teams = false;
  l.rooms[0].seats[0] = seat(SeatKind::Out, "me");
  v = see();
  CHECK(!v.playing && v.line == 0 && source_port::may_practise_in_room(service::view_of(l, "me")));
  // Sitting out while the others play: the match is on without them (the user's log, 2026-12-22), and its end is told.
  {
    using launcher::practice::Caller;
    using launcher::practice::Notice;
    const Lobby keep = l;
    l.players[1].room = 1;
    l.rooms[0].seats[1] = seat(SeatKind::Human, "bob", 9);
    l.rooms[0].seats.push_back(seat(SeatKind::Human, "kim", 2));
    l.rooms[0].setup.seats = l.rooms[0].seats;
    l.rooms[0].phase = Phase::Match;
    CHECK(source_port::may_practise_in_room(service::view_of(l, "me")) && see().match);
    Caller c;
    for (int i = 0; i < 60; ++i) c.step(see(), false);
    l.rooms[0].phase = Phase::Css;
    CHECK(!see().match && !see().playing);
    for (int i = 0; i < 60; ++i) c.step(see(), false);
    CHECK(c.notice().kind == Notice::Over && c.notice().offers && c.window().slide() == 1);
    // Invited while in the room: told as in the lobby, but only offered.
    l.invites = {{"bob", "me"}};
    Caller d;
    for (int i = 0; i < 60; ++i) d.step(see(), false);
    CHECK(d.notice().kind == Notice::Invite && d.notice().offers && !d.notice().calls && d.window().slide() == 1);
    l = keep;
  }
  // Practising from a playing port: the port they still seem to hold until the room answers doesn't call them back; one
  // the room refused to free does, after 3 seconds. Then Bob's select says what they practise.
  {
    using launcher::practice::Caller;
    using launcher::practice::Notice;
    const Lobby keep = l;
    l.rooms[0].seats[0] = seat(SeatKind::Human, "me", 2);
    l.rooms[0].seats[1] = seat(SeatKind::Human, "bob", 9);
    const auto run = [&](Caller& c, source_port::SitOut& s, int from, int to) {
      for (int i = from; i < to; ++i) {
        auto o = see();
        if (s.waits(service::view_of(l, "me"), 100 + i / 60.0)) o.playing = false;
        c.step(o, false);
      }
    };
    Caller c;
    source_port::SitOut s;
    s.begin(100);
    run(c, s, 0, 30);
    CHECK(c.notice().kind == Notice::None);
    l.rooms[0].seats[0].kind = SeatKind::Out;
    l.players[2].practice = "Training Lab";
    run(c, s, 30, 400);
    CHECK(c.notice().kind == Notice::None && source_port::practice_leaves(service::view_of(l, "me")).empty());
    const service::View bob = service::view_of(l, "bob");
    CHECK(bob.port[0].kind == (int)SeatKind::Out && bob.port[0].practice == "Training Lab" && bob.port[1].practice.empty());
    // Put back on the port by Bob: their match.
    l.rooms[0].seats[0].kind = SeatKind::Human;
    run(c, s, 400, 460);
    CHECK(c.notice().kind == Notice::Turn && c.notice().calls);
    Caller d;
    source_port::SitOut refused;
    refused.begin(100);
    run(d, refused, 0, 170);
    CHECK(d.notice().kind == Notice::None);
    run(d, refused, 170, 240);
    CHECK(d.notice().kind == Notice::Turn);
    // In the room's match, or on its stage select: not from there.
    l.rooms[0].phase = Phase::StageSelect;
    CHECK(!source_port::may_practise_in_room(service::view_of(l, "me")));
    l.rooms[0].phase = Phase::Match;
    l.rooms[0].setup.seats = l.rooms[0].seats;
    CHECK(!source_port::may_practise_in_room(service::view_of(l, "me")));
    l = keep;
  }
  // In the lobby, invited: Bob's face. A kicked player isn't in a room.
  l.players[2].room = -1;
  l.rooms.clear();
  l.invites = {{"bob", "me"}};
  v = see();
  CHECK(v.room == -1 && v.invite == "bob" && v.invite_name == "Bob" && v.invite_face.character == 9 && v.join.empty());
  // The window's label: the seats' names in the game's port order, and who won.
  {
    replay::Summary g;
    launcher::practice::LiveSees w;
    auto in = [&](int i, int team = 0) { g.players[i].present = true; g.players[i].team = team; };
    in(0); in(2);
    source_port::live_words(g, {"Ann", "Bob"}, w);
    CHECK(w.names == "Ann vs Bob" && w.won == "Match over");
    g.winner = 2;
    source_port::live_words(g, {"Ann", "Bob"}, w);
    CHECK(w.won == "Bob wins");
    source_port::live_words(g, {"Ann"}, w);   // the seats changed meanwhile: not somebody else's name
    CHECK(w.names == "Player 1 vs Player 3" && w.won == "Player 3 wins");
    in(1); in(3);
    source_port::live_words(g, {"Ann", "Bob", "Cy", "Di"}, w);
    CHECK(w.names == "Free-for-all" && w.won == "Cy wins");
    g.teams = true; g.winner = 1;
    in(0, 0); in(1, 1); in(2, 0); in(3, 1);
    source_port::live_words(g, {"Ann", "Bob", "Cy", "Di"}, w);
    CHECK(w.names == "Ann & Cy vs Bob & Di" && w.won == "Bob & Di win");
  }
  {   // a tournament's called match
    using namespace online::lobby;
    service::View v; service::Screen s;
    s.state = service::MenuState::Open; s.now = 5000;
    auto who = [&](const char* id, bool me) { service::ScreenPlayer p; p.id = id; p.name = id; p.me = me; s.players.push_back(p); tour::Entrant e; e.id = id; e.name = id; return e; };
    auto t = std::make_shared<service::TourView>();
    t->t.list = {who("a", true), who("b", false), who("c", false)};
    t->t.started = true; t->at = 1000;
    t->t.set.format = 2;   // round robin of three: a match for two of them each round
    t->b = tour::Bracket::follow(nullptr, 3, t->t.set, t->t.log);
    int mine = -1, other = -1;
    for (const tour::Match& m : t->b->all) if (m.who[0] >= 0 && m.who[1] >= 0) (m.who[0] == 0 || m.who[1] == 0 ? mine : other) = m.id;
    CHECK(mine >= 0 && other >= 0);
    tour::Call c; c.match = other; c.room = 4; c.left = 60;
    t->t.calls = {c}; s.tour = t;
    CHECK(source_port::lobby_sees(v, s).tour == -1);
    c.match = mine; t->t.calls = {c};
    launcher::practice::LobbySees o = source_port::lobby_sees(v, s);
    CHECK(o.tour == mine && o.tour_left == 56 && !o.tour_face.name.empty() && o.tour_face.name != "a");
    v.in_room = true; v.room = 4; CHECK(source_port::lobby_sees(v, s).tour == -1);   // there already
    v.room = 2; CHECK(source_port::lobby_sees(v, s).tour == mine);
    c.playing = true; t->t.calls = {c}; CHECK(source_port::lobby_sees(v, s).tour == -1);
  }
  // Ready, then practising (the user, 2026-12-25): the port and the ready stay, nothing calls them until the room starts,
  // and then they go at once. A changed rule that takes the ready away calls them as anyone.
  {
    using launcher::practice::Caller;
    using launcher::practice::Notice;
    const Lobby keep = l;
    l = Lobby();
    l.owner = "bob";
    l.players = {player("bob", "Bob", 1, 1, 9), player("me", "Me", 1, 3)};
    Room q;
    q.id = 1; q.name = "Room 1"; q.owner = "bob";
    q.seats = {seat(SeatKind::Human, "me", 2), seat(SeatKind::Human, "bob", 9)};
    q.seats[0].ready = true;
    l.rooms = {q};
    CHECK(source_port::may_practise_in_room(service::view_of(l, "me")));
    CHECK(source_port::practice_leaves(service::view_of(l, "me")).empty());
    Caller c;
    for (int i = 0; i < 300; ++i) CHECK(c.step(see(), false) == Caller::Stay);
    CHECK(c.notice().kind == Notice::None);
    const Lobby waiting = l;
    l.rooms[0].seats[0].ready = false;
    for (int i = 0; i < 30; ++i) CHECK(c.step(see(), false) == Caller::Stay);
    CHECK(c.notice().kind == Notice::Turn && c.notice().calls);
    l = waiting;
    Caller d;
    d.step(see(), false);
    l.rooms[0].seats[1].ready = true;
    l.rooms[0].phase = Phase::StageSelect;
    CHECK(see().start && d.step(see(), false) == Caller::Room && d.leaving() == Caller::Room);
    l.rooms[0].phase = Phase::Match;   // the stage was picked before they were back
    l.rooms[0].setup.seats = l.rooms[0].seats;
    Caller e;
    CHECK(see().start && e.step(see(), false) == Caller::Room);
    // A guest on this PC who isn't ready sits out; the player doesn't.
    l = waiting;
    Player g = player("me/g2", "Guest 1", 1, 4, 5);
    l.players.push_back(g);
    if (guest_host("me/g2") == "me") {
      l.rooms[0].seats.push_back(seat(SeatKind::Human, "me/g2", 5));
      CHECK(source_port::practice_leaves(service::view_of(l, "me")) == std::vector<int>{2});
    } else CHECK(!"the guest's id");
    l = keep;
  }
  // L+R+A and L+R+B: the port taken back, ready, not ready.
  {
    using source_port::ReadyUp;
    Lobby k;
    k.owner = "bob";
    k.players = {player("bob", "Bob", 1, 1, 9), player("kim", "Kim", 1, 2, 2), player("me", "Me", 1, 3, 4)};
    Room q;
    q.id = 1; q.name = "Room 1"; q.owner = "bob";
    q.seats = {seat(SeatKind::Human, "bob", 9), seat(SeatKind::Out, "me", 4)};
    k.rooms = {q};
    auto view = [&] { return service::view_of(k, "me"); };
    auto screen = [&] { return service::screen_of(k, "me"); };
    Seat& mine = k.rooms[0].seats[1];
    ReadyUp u;
    CHECK(u.press(view(), screen(), true, 10) == ReadyUp::Nothing && u.on && u.quiet());
    CHECK(u.step(view(), 10.0) == ReadyUp::Take && u.port == 1);
    CHECK(u.step(view(), 10.1) == ReadyUp::Nothing);          // asked once
    mine.kind = SeatKind::Human;
    CHECK(u.step(view(), 10.2) == ReadyUp::Ready);            // as soon as the port is theirs
    CHECK(u.step(view(), 10.3) == ReadyUp::Nothing);
    mine.ready = true;
    CHECK(u.step(view(), 10.4) == ReadyUp::Nothing && !u.on && !u.quiet());
    CHECK(u.press(view(), screen(), true, 11) == ReadyUp::Nothing && !u.on);   // already
    CHECK(u.press(view(), screen(), false, 12) == ReadyUp::NotReady && u.quiet());
    mine.ready = false;
    CHECK(u.step(view(), 12.5) == ReadyUp::Nothing && u.quiet());   // kept: not called back for it
    // The room says no: told after 3 seconds.
    CHECK(u.press(view(), screen(), true, 20) == ReadyUp::Nothing);
    int asked = 0; ReadyUp::Do last = ReadyUp::Nothing;
    for (double t = 20; t < 23.5; t += 0.1) { const ReadyUp::Do d = u.step(view(), t); asked += d == ReadyUp::Ready; if (d == ReadyUp::Say) last = d; }
    CHECK(asked >= 2 && asked <= 4 && last == ReadyUp::Say && !u.on && !u.line.empty());
    // During a match without them: kept until the room is on its select.
    k.rooms[0].phase = Phase::Match; k.rooms[0].setup.seats = {seat(SeatKind::Human, "bob", 9), seat(SeatKind::Human, "kim", 2)};
    CHECK(u.press(view(), screen(), true, 30) == ReadyUp::Say && u.on);
    CHECK(u.step(view(), 60) == ReadyUp::Nothing && u.on);
    k.rooms[0].phase = Phase::Css;
    CHECK(u.step(view(), 61) == ReadyUp::Ready);
    mine = seat(SeatKind::Closed, "");                        // the port went
    CHECK(u.step(view(), 62) == ReadyUp::Nothing && !u.on);
    CHECK(u.press(view(), screen(), true, 63) == ReadyUp::Say && u.line == "You have no port");
    k.rooms[0].line = {"kim", "me"};
    CHECK(u.press(view(), screen(), true, 63) == ReadyUp::Say && u.line == "Not yet: 2nd in line");
    mine = seat(SeatKind::Human, "me");                       // no character picked
    CHECK(u.press(view(), screen(), true, 64) == ReadyUp::Say && u.line == "Pick a character first" && !u.on);
  }
  std::printf(bad ? "%d failed\n" : "practice_sees: all good\n", bad);
  return bad != 0;
}
