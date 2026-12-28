// The lobby's room as the spectate window's wait shows it (app/launcher/lobby_spectate.h Room), and the stocks lost in the
// match for its timeline. Pure. A part of the host's lobby reading, beside practice_sees.h.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <algorithm>
#include <string>
#include <vector>
#include "lobby_service.h"
#include "lobby_spectate.h"
#include "practice_sees.h"
#include "replay_library.h"

namespace source_port {

// This PC plays on a port of the room (its player or a guest), in the match now or in the next.
inline bool plays_here(const online::lobby::service::View& v) {
  for (const online::lobby::service::PortView& p : v.port)
    if (p.local >= 0 && p.kind == (int)online::lobby::SeatKind::Human) return true;
  return false;
}
// May the player open the window from the room's select (Y): nobody here plays, and the room lets people watch.
inline bool may_spectate(const online::lobby::service::View& v) {
  if (!v.in_room || v.playing || v.event >= 0 || !v.rules.spectators || plays_here(v)) return false;
  return v.own_port < 0 || v.own_port >= (int)v.port.size() || v.port[(size_t)v.own_port].kind == (int)online::lobby::SeatKind::Out;
}
// What Y does in the window (Room::Seat).
inline launcher::spectate::Room::Seat window_seat(const online::lobby::service::View& v) {
  using Room = launcher::spectate::Room;
  if (!v.in_room || v.set_wait) return Room::Fixed;
  const int port = v.local_port >= 0 ? v.local_port : v.own_port;
  if (port < 0) return Room::InLine;
  if (port >= (int)v.port.size() || v.phase == 1) return Room::Fixed;   // (the room takes no seats while a stage is picked)
  return v.port[(size_t)port].kind == (int)online::lobby::SeatKind::Human ? Room::Plays : Room::SitsOut;
}

// watched: the match on now is the one that was watched to its end (its players are on its results). won: who won the last.
inline launcher::spectate::Room spectate_room(const online::lobby::service::View& v, const online::lobby::service::Screen& s,
                                              bool watched, const std::string& won) {
  using online::lobby::SeatKind;
  launcher::spectate::Room r;
  r.name = v.room_name;
  r.won = won;
  r.phase = v.phase;
  r.special = (int)v.rules.special;
  r.mode = (int)v.rules.mode;
  r.stocks = v.rules.stocks;
  r.goals = online::lobby::goals_mode(v.rules.special) ? v.rules.goals : 0;
  r.hold = online::lobby::hold_mode(v.rules.special) ? v.rules.hold : 0;
  r.minutes = v.rules.time_minutes;
  r.set = (int)v.rules.set;
  r.stage_select = v.rules.stage_select;
  r.game = v.set_on ? v.set_game : 0;
  r.teams = v.teams;
  r.on_results = v.phase == 2 && watched;
  r.seat = window_seat(v);
  r.strikes = v.phase == 1 && v.strike ? v.strike_left : -1;
  for (size_t i = 0; i < v.port.size(); ++i) {
    const online::lobby::service::PortView& p = v.port[i];
    if (!online::lobby::fights((SeatKind)p.kind)) continue;
    launcher::spectate::Room::Port o;
    o.name = p.name.empty() ? "CPU" : p.name;
    o.port = (int)i;
    o.character = p.character;
    o.costume = p.costume;
    o.color = p.kind == (int)SeatKind::Human && p.color >= 0 && p.color <= 0xFFFFFF ? p.color : -1;
    o.team = p.team;
    o.ready = p.ready || p.kind != (int)SeatKind::Human;   // nobody waits for a CPU
    o.me = p.local == 0;
    r.ports.push_back(std::move(o));
  }
  if (v.iron_on && !v.iron.picking) {
    r.iron.loser = v.rules.iron_loser;
    r.iron.count = v.rules.iron_count;
    for (size_t i = 0; i < 6 && i < v.iron.rows.size(); ++i) {
      const online::lobby::IronRow& w = v.iron.rows[i];
      launcher::spectate::Room::Iron::Row& o = r.iron.row[i];
      o.in = w.on;
      o.out = w.out;
      o.quit = w.quit;
      o.line = w.line;
      o.count = std::max(w.count, (int)w.line.size());
      o.at = w.at;
      r.iron.on = r.iron.on || w.on;
    }
  }
  if (const online::lobby::service::Contest& c = v.contest; c.on && v.phase == 2) {
    launcher::spectate::Room::Contest& o = r.contest;
    o.on = true;
    o.state = c.state; o.who = c.who; o.round = c.round; o.rounds = c.rounds; o.tries = c.tries; o.vote = c.vote;
    o.event = c.event;
    for (int i = 0; i < 4; ++i) {
      const online::lobby::service::Contest::Row& w = c.row[i];
      if (w.character < 0) continue;
      launcher::spectate::Room::Contest::Row q;
      q.who.name = w.name.empty() ? "Player " + std::to_string(i + 1) : w.name;
      q.who.port = i;
      q.who.character = w.character;
      q.who.costume = w.costume;
      q.who.color = w.color >= 0 && w.color <= 0xFFFFFF ? w.color : -1;
      q.points = w.points;
      q.score = w.score;
      for (const online::lobby::service::Contest::Row& x : c.row) if (x.character >= 0 && x.points > w.points) ++q.rank;
      o.rows.push_back(std::move(q));
    }
    std::stable_sort(o.rows.begin(), o.rows.end(), [](const auto& a, const auto& b) { return a.points > b.points; });
  }
  for (const online::lobby::service::ScreenRoom& room : s.rooms) {
    if (!room.mine) continue;
    std::vector<const online::lobby::service::ScreenSeat*> line;
    for (const online::lobby::service::ScreenSeat& x : room.waiting) {
      if (x.watching) ++r.watching;
      if (x.line > 0) line.push_back(&x);
      if (x.me && x.line > 0) r.in_line = true;
    }
    std::sort(line.begin(), line.end(), [](const auto* a, const auto* b) { return a->line < b->line; });
    for (const online::lobby::service::ScreenSeat* x : line) r.line.push_back({x->name, x->character, x->costume, x->me});
  }
  return r;
}

// The watched match's end for the window: its players as its recording has them, `line` the match's ports (View::recorded, taken
// while it was on), `names` match_seats'. No ports when nobody won.
inline launcher::spectate::Room::Finish finish_of(const replay::Summary& s, const std::vector<online::lobby::service::MatchPort>& line,
                                                  const std::vector<std::string>& names, int game, uint32_t n) {
  launcher::spectate::Room::Finish f;
  const int winner = won_by(s);
  if (winner < 0) return f;
  size_t present = 0, at = 0;
  for (const replay::PlayerSummary& p : s.players) present += p.present ? 1 : 0;
  std::vector<std::pair<launcher::spectate::Room::Port, bool>> all;
  for (int i = 0; i < 4; ++i) {
    const replay::PlayerSummary& p = s.players[i];
    if (!p.present) continue;
    launcher::spectate::Room::Port o;
    o.name = names.size() == present ? names[at] : !p.name.empty() ? p.name : "Player " + std::to_string(i + 1);
    ++at;
    o.port = i;
    o.character = p.character;
    o.costume = p.color;
    o.team = p.team;
    if (i < (int)line.size() && line[(size_t)i].plays && line[(size_t)i].color >= 0 && line[(size_t)i].color <= 0xFFFFFF) o.color = line[(size_t)i].color;
    all.push_back({o, s.teams ? p.team == s.players[winner].team : i == winner});
  }
  f.left = ((int)all.size() + 1) / 2;
  if (s.teams) {   // teams stand together, the first port's on the left
    const int first = all.front().first.team;
    const auto mid = std::stable_partition(all.begin(), all.end(), [&](const auto& x) { return x.first.team == first; });
    if (mid != all.end()) f.left = (int)(mid - all.begin());
  }
  for (auto& x : all) { f.ports.push_back(std::move(x.first)); f.won.push_back(x.second ? 1 : 0); }
  f.teams = s.teams;
  f.game = game;
  f.n = n;
  return f;
}

// The stocks lost in the frames after `from` up to `to`.
inline void find_deaths(const replay::Frames& f, const replay::Summary& s, int32_t from, int32_t to, std::vector<launcher::spectate::Death>& out) {
  for (int port = 0; port < 4; ++port) {
    if (!s.players[port].present) continue;
    for (int32_t at = std::max(from + 1, f.first + 1); at <= to; ++at) {
      const replay::FighterFrame *a = f.at(port, 0, at - 1), *b = f.at(port, 0, at);
      if (a && b && b->stocks < a->stocks) out.push_back({at, s.players[port].character, s.players[port].color});
    }
  }
}

}  // namespace source_port
