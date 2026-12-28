// What the spectate window's wait reads of the lobby's room (app/source/spectate_room.h spectate_room).
//   g++ -std=c++17 -Ithird_party -Iruntime/online -Iapp/launcher -Iapp/source tests/yougame_online/spectate_room_test.cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include <cstdio>
#include "spectate_room.h"
using namespace online::lobby;
static int bad = 0;
#define CHECK(x) do { if (!(x)) { ++bad; std::printf("line %d: %s\n", __LINE__, #x); } } while (0)

int main() {
  service::View v;
  service::Screen s;
  v.room_name = "Room 1";
  v.port.resize(4);
  for (size_t i = 0; i < v.port.size(); ++i) v.port[i].kind = (int)SeatKind::Closed;
  v.port[0].kind = (int)SeatKind::Human; v.port[0].name = "Ann"; v.port[0].ready = true; v.port[0].color = 0x123456;
  v.port[2].kind = (int)SeatKind::Cpu;   // no name, never ready by itself
  v.set_on = true; v.set_game = 2;
  service::ScreenRoom other, mine;
  other.waiting.push_back({}); other.waiting[0].line = 1; other.waiting[0].name = "Zed"; other.waiting[0].watching = true;
  mine.mine = true;
  mine.waiting.resize(4);
  mine.waiting[0].name = "Jo"; mine.waiting[0].line = 2;
  mine.waiting[1].name = "Me"; mine.waiting[1].me = true; mine.waiting[1].watching = true;
  mine.waiting[2].name = "Dee"; mine.waiting[2].line = 1;
  mine.waiting[3].name = "Out";
  s.rooms = {other, mine};

  launcher::spectate::Room r = source_port::spectate_room(v, s, false, "");
  CHECK(r.name == "Room 1" && r.game == 2 && r.strikes == -1 && !r.on_results);
  CHECK(r.ports.size() == 2);                              // open ports aren't shown
  CHECK(r.ports[0].name == "Ann" && r.ports[0].port == 0 && r.ports[0].ready && r.ports[0].color == 0x123456);
  CHECK(r.ports[1].name == "CPU" && r.ports[1].port == 2 && r.ports[1].ready && r.ports[1].color == -1);
  CHECK(r.watching == 1 && !r.in_line);                    // only my room's
  CHECK(r.line.size() == 2 && r.line[0].name == "Dee" && r.line[1].name == "Jo");
  s.rooms[1].waiting[1].line = 3;
  r = source_port::spectate_room(v, s, false, "");
  CHECK(r.in_line && r.line.size() == 3 && r.line[2].me);
  v.phase = 1; v.strike = true; v.strike_left = 5; v.set_on = false;
  r = source_port::spectate_room(v, s, true, "Ann wins");
  CHECK(r.strikes == 5 && r.game == 0 && r.won == "Ann wins" && !r.on_results);
  v.phase = 2;
  CHECK(source_port::spectate_room(v, s, true, "").on_results);
  CHECK(!source_port::spectate_room(v, s, false, "").on_results);
  // The watched match's end: its own players, its sides, who won.
  {
    replay::Summary q;
    const auto in = [&](int i, int ch, int color, int team) { auto& p = q.players[i]; p.present = true; p.port = i; p.character = ch; p.color = color; p.team = team; };
    in(0, 2, 3, 0); in(3, 12, 1, 0);
    std::vector<service::MatchPort> line(4);
    line[0].plays = line[3].plays = true; line[3].color = 0x123456;
    CHECK(source_port::finish_of(q, line, {"Ann", "Bob"}, 2, 7).n == 0);   // nobody won
    q.winner = 3;
    auto f = source_port::finish_of(q, line, {"Ann", "Bob"}, 2, 7);
    CHECK(f.n == 7 && f.game == 2 && f.left == 1 && f.ports.size() == 2 && !f.teams);
    CHECK(f.ports[1].name == "Bob" && f.ports[1].port == 3 && f.ports[1].character == 12 && f.ports[1].color == 0x123456 && f.ports[0].color == -1);
    CHECK(f.won == (std::vector<uint8_t>{0, 1}));
    in(1, 5, 0, 1); in(2, 6, 0, 1); q.players[3].team = 0; q.teams = true;   // 1 and 4 against 2 and 3
    f = source_port::finish_of(q, line, {"Ann", "Cid", "Dee", "Bob"}, 0, 8);
    CHECK(f.left == 2 && f.teams && f.ports[0].name == "Ann" && f.ports[1].name == "Bob" && f.ports[2].name == "Cid");
    CHECK(f.won == (std::vector<uint8_t>{1, 1, 0, 0}));
    q.teams = false; q.players[2].present = false;   // three on their own
    f = source_port::finish_of(q, line, {"Ann", "Cid", "Bob"}, 0, 9);
    CHECK(f.left == 2 && f.won == (std::vector<uint8_t>{0, 0, 1}));
  }
  {   // a player who quits has lost, wherever the recording has them
    replay::Summary q;
    q.end_method = 7; q.lras = 0; q.winner = 0;
    q.players[0].present = q.players[1].present = true;
    q.players[0].placement = 0; q.players[1].placement = 1;
    CHECK(source_port::won_by(q) == 1);
    CHECK(source_port::finish_of(q, {}, {"Ann", "Bob"}, 0, 1).won == (std::vector<uint8_t>{0, 1}));
    launcher::practice::LiveSees words;
    source_port::live_words(q, {"Ann", "Bob"}, words);
    CHECK(words.won == "Bob wins");
    q.lras = 1; CHECK(source_port::won_by(q) == 0);
    q.winner = -1; q.lras = 0; q.players[1].placement = -1; CHECK(source_port::won_by(q) == 1);   // no places: the only other side
    q.players[2].present = true; CHECK(source_port::won_by(q) == -1);                              // two others, no places
    q.players[1].placement = 2; q.players[2].placement = 1; CHECK(source_port::won_by(q) == 2);
    q.players[1].placement = 1; CHECK(source_port::won_by(q) == -1);                               // the others are level
    q.teams = true; q.players[0].team = q.players[2].team = 0; q.players[1].team = 1; q.winner = 2;
    CHECK(source_port::won_by(q) == 1);                                                            // their team has lost with them
    q.end_method = 2; q.lras = 0; CHECK(source_port::won_by(q) == 2);                              // nobody quit
  }
  {   // Ironman's lines and Stadium's standings
    service::View i;
    i.port.resize(4);
    i.iron_on = true; i.rules.iron_loser = true; i.rules.iron_count = 10;
    i.iron.rows.resize(4);
    i.iron.rows[1].on = true; i.iron.rows[1].line = {2, 9}; i.iron.rows[1].count = 10; i.iron.rows[1].at = 1;   // hidden: as far as shown
    auto q = source_port::spectate_room(i, s, false, "");
    CHECK(q.iron.on && q.iron.loser && q.iron.count == 10 && q.iron.row[1].in && !q.iron.row[0].in && q.iron.row[1].count == 10 && q.iron.row[1].line.size() == 2 && q.iron.row[1].at == 1);
    i.iron.picking = true; CHECK(!source_port::spectate_room(i, s, false, "").iron.on);
    i.iron_on = false; i.contest.on = true; i.contest.state = 4; i.contest.who = 3;
    const int points[4] = {1, 5, 5, 9};
    for (int k = 0; k < 4; ++k) { i.contest.row[k].points = points[k]; i.contest.row[k].character = k == 3 ? -1 : k; }   // the fourth has left
    i.contest.row[1].name = "Bob";
    CHECK(!source_port::spectate_room(i, s, false, "").contest.on);   // no match on
    i.phase = 2;
    q = source_port::spectate_room(i, s, false, "");
    CHECK(q.contest.on && q.contest.rows.size() == 3 && q.contest.rows[0].who.port == 1 && q.contest.rows[1].who.port == 2 && q.contest.rows[2].who.port == 0);
    CHECK(q.contest.rows[0].rank == 1 && q.contest.rows[1].rank == 1 && q.contest.rows[2].rank == 3 && q.contest.rows[0].who.name == "Bob" && q.contest.rows[1].who.name == "Player 3");
  }
  // Y in the window, and who may open it from the select.
  using R = launcher::spectate::Room;
  service::View w;
  w.port.resize(4);
  for (auto& p : w.port) { p.kind = (int)SeatKind::Closed; p.local = -1; }
  CHECK(source_port::window_seat(w) == R::Fixed && !source_port::may_spectate(w));   // out of a room
  w.in_room = true; w.phase = 2; w.rules.spectators = true;
  CHECK(source_port::window_seat(w) == R::InLine && source_port::may_spectate(w));   // no port
  w.port[1].kind = (int)SeatKind::Out; w.port[1].local = 0; w.own_port = 1;
  CHECK(source_port::window_seat(w) == R::SitsOut && source_port::may_spectate(w));
  w.set_wait = true; CHECK(source_port::window_seat(w) == R::Fixed && source_port::may_spectate(w)); w.set_wait = false;
  w.phase = 1; CHECK(source_port::window_seat(w) == R::Fixed); w.phase = 2;
  w.port[2].kind = (int)SeatKind::Human; w.port[2].local = 2; CHECK(!source_port::may_spectate(w)); w.port[2].local = -1;   // a guest plays; another PC's player
  CHECK(source_port::may_spectate(w));
  w.port[1].kind = (int)SeatKind::Cpu; CHECK(!source_port::may_spectate(w));   // their own CPU: Y is its costume
  w.port[1].kind = (int)SeatKind::Human; w.local_port = 1;
  CHECK(source_port::window_seat(w) == R::Plays && !source_port::may_spectate(w));
  w.port[1].kind = (int)SeatKind::Out; w.local_port = -1; w.rules.spectators = false; CHECK(!source_port::may_spectate(w));
  std::printf(bad ? "spectate_room: %d bad\n" : "spectate_room: all good\n", bad);
  return bad != 0;
}
