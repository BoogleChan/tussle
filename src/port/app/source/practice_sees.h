// The lobby as the solo practice notice sees it (app/launcher/lobby_practice.h Caller), read from the lobby service's
// view and screen. The room gives them a port when their turn comes (Room Rules' Who plays next). Pure: tests/yougame_online/practice_sees_test.cpp.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <string>
#include <vector>
#include "lobby_practice.h"
#include "lobby_service.h"
#include "replay_library.h"

namespace source_port {

// May the player of this PC practise from the room's select: anyone on it who isn't in its match (a player who holds a
// port sits out for it, below; the user, 2026-12-22).
inline bool may_practise_in_room(const online::lobby::service::View& v) {
  return v.in_room && !v.playing && v.phase != 1;
}

// In the room to spectate: no port of theirs, and not in its line.
inline bool spectates(const online::lobby::service::View& v, const online::lobby::service::Screen& s) {
  if (!v.in_room || v.playing || v.own_port >= 0 || v.local_port >= 0) return false;
  for (const online::lobby::service::ScreenRoom& r : s.rooms)
    if (r.mine) for (const online::lobby::service::ScreenSeat& x : r.waiting) if (x.me) return x.watching;
  return false;
}

// The ports of this PC's players that sit out as the practice begins: theirs, with another PC's player there, unless they
// are ready: a ready player keeps the port and the ready, and goes to the stage select with the room (the user,
// 2026-12-25). Alone in the room they keep it: someone who joins calls them back (Caller's Turn), which a port that sits
// out never does.
inline std::vector<int> practice_leaves(const online::lobby::service::View& v) {
  using online::lobby::SeatKind;
  std::vector<int> mine;
  bool others = false;
  for (size_t i = 0; i < v.port.size(); ++i) {
    if (v.port[i].kind != (int)SeatKind::Human) continue;
    if (v.port[i].local < 0) others = true;
    else if (!v.port[i].ready) mine.push_back((int)i);
  }
  return others ? mine : std::vector<int>();
}

// The room hasn't their sitting out yet: until it has, the port they still seem to play on doesn't call them back. Not
// for more than 3 seconds (the room refused it), nor once the room has gone on to a match with them in it.
struct SitOut {
  double until = 0;
  void begin(double now) { until = now + 3.0; }
  bool waits(const online::lobby::service::View& v, double now) {
    if (now >= until) return false;
    if (practice_leaves(v).empty() || v.playing) until = 0;
    return until > 0;
  }
};

// L+R+A and L+R+B while they practise (the user, 2026-12-26): the room is asked until it has it, for 3 seconds. A port they
// sit out on is taken back first. Readied during a match: as soon as the room is on its select again.
struct ReadyUp {
  enum Do { Nothing = 0, Take, Ready, NotReady, Say };
  bool on = false;                       // ready is wanted, and the room hasn't it yet
  bool kept = false;                     // they took it back: they keep their port, and aren't called for it
  std::string line, news;                // Say: in the room's line, or as two lines over a match
  int port = -1;                         // Take: which

  Do press(const online::lobby::service::View& v, const online::lobby::service::Screen& s, bool ready, double now) {
    using online::lobby::SeatKind;
    const int at = seat(v);
    if (!ready) {
      const bool had = on || (at >= 0 && v.port[(size_t)at].kind == (int)SeatKind::Human && v.port[(size_t)at].ready);
      on = false;
      if (had) kept = true;
      return had && v.phase == 0 ? NotReady : Nothing;
    }
    if (at < 0) {
      int n = 0;
      for (const online::lobby::service::ScreenRoom& r : s.rooms)
        if (r.mine) for (const online::lobby::service::ScreenSeat& x : r.waiting) if (x.me) n = x.line;
      const int t = n % 100;
      const std::string place = std::to_string(n) + (t >= 11 && t <= 13 ? "th" : n % 10 == 1 ? "st" : n % 10 == 2 ? "nd" : n % 10 == 3 ? "rd" : "th");
      line = n <= 0 ? "You have no port" : n == 1 ? "Not yet: you're next" : "Not yet: " + place + " in line";
      news = n <= 0 ? "You have\nno port." : n == 1 ? "Not yet. You're\nnext in line." : "Not yet. You're\n" + place + " in line.";
      return Say;
    }
    const online::lobby::service::PortView& p = v.port[(size_t)at];
    if (p.kind == (int)SeatKind::Human && p.ready) return Nothing;
    if (p.character < 0) return tell("Pick a character first", "Pick a character\nin the room first.");
    if (v.set_wait) return tell("A set is being played", "A set is\nbeing played.");
    on = true;
    kept = false;
    until = now + 3.0;
    again = now;
    sent = Nothing;
    return v.phase == 2 ? tell("Ready for the next match", "You're ready for\nthe next match.") : Nothing;
  }
  Do step(const online::lobby::service::View& v, double now) {
    using online::lobby::SeatKind;
    const int at = seat(v);
    if (at < 0 || v.playing) { on = kept = false; return Nothing; }
    if (!on) return Nothing;
    const online::lobby::service::PortView& p = v.port[(size_t)at];
    const bool human = p.kind == (int)SeatKind::Human;
    if (human && p.ready) { on = false; return Nothing; }
    if (v.phase != 0) { until = now + 3.0; sent = Nothing; return Nothing; }
    if (now >= until) {
      on = false;
      return v.menus ? tell("The match is being changed", "The match is\nbeing changed.") : tell("Not ready: try again", "Not ready:\ntry again.");
    }
    const Do want = human ? Ready : Take;
    if (want == sent && now < again) return Nothing;
    sent = want;
    again = now + 1.0;
    port = at;
    return want;
  }
  bool quiet() const { return on || kept; }   // nothing calls them back to the port they have

 private:
  double until = 0, again = 0;
  Do sent = Nothing;
  Do tell(const char* a, const char* b) { line = a; news = b; return Say; }
  static int seat(const online::lobby::service::View& v) {   // this player's own port, whatever is on it; -1 none
    using online::lobby::SeatKind;
    const int at = !v.in_room ? -1 : v.local_port >= 0 ? v.local_port : v.own_port;
    if (at < 0 || at >= (int)v.port.size()) return -1;
    const int kind = v.port[(size_t)at].kind;
    return kind == (int)SeatKind::Human || kind == (int)SeatKind::Out || kind == (int)SeatKind::Cpu ? at : -1;
  }
};

inline launcher::practice::LobbySees lobby_sees(const online::lobby::service::View& v, const online::lobby::service::Screen& s) {
  using online::lobby::SeatKind;
  launcher::practice::LobbySees o;
  o.open = s.state == online::lobby::service::MenuState::Open;
  o.room = v.in_room ? v.room : -1;
  o.start = v.in_room && v.playing;
  if (v.in_room) {
    o.room_name = v.room_name;
    o.port = v.own_port >= 0 || v.local_port >= 0;
    const int team = v.local_port >= 0 && v.local_port < (int)v.port.size() ? v.port[(size_t)v.local_port].team : -1;
    // Their group: the member on their team, and whether any of them holds a port.
    std::string group;
    for (const online::lobby::service::ScreenPlayer& p : s.players) if (p.me) group = p.group;
    const auto in_group = [&](const std::string& id) {
      for (const online::lobby::service::ScreenPlayer& p : s.players) if (p.id == id) return !p.me && !group.empty() && p.group == group;
      return false;
    };
    for (size_t i = 0; i < v.port.size(); ++i) {
      const online::lobby::service::PortView& p = v.port[i];
      if (p.kind != (int)SeatKind::Human || (int)i == v.local_port || !in_group(p.id)) continue;
      o.mate_in = true;
      if (v.teams && v.local_port >= 0 && p.team == team) o.mate = p.name;
    }
    o.match = v.phase == 2 && !v.playing;
    o.set = v.set_on;
    bool found = false;
    for (const online::lobby::service::PortView& p : v.port) {
      if (found || p.kind != (int)SeatKind::Human || p.local >= 0 || (v.teams && p.team == team)) continue;
      found = true;
      o.opponent = {p.character, p.costume, p.name};
    }
    if (v.local_port >= 0) {
      // (Ready, there is nothing to come back for until the room starts. A changed rule that takes the ready away calls.)
      const bool ready = v.local_port < (int)v.port.size() && v.port[(size_t)v.local_port].ready;
      o.playing = v.playing || (v.phase == 0 && found && !ready);
    } else if (v.own_port < 0) {   // no port: their place in the room's line, 0 for one who only watches
      for (const online::lobby::service::ScreenRoom& r : s.rooms)
        if (r.mine) for (const online::lobby::service::ScreenSeat& x : r.waiting) if (x.me) o.line = x.line;
    }
  }
  if (!s.invites.empty()) {
    o.invite = s.invites[0].from;
    o.invite_name = s.invites[0].name;
    o.invite_event = s.invites[0].event;
    for (const online::lobby::service::ScreenPlayer& p : s.players)
      if (p.id == o.invite) o.invite_face = {p.character, p.costume, p.name};
  }
  if (s.tour && s.tour->t.started && s.tour->b) {   // their match, or a guest's of theirs, called while they aren't in it
    const auto& list = s.tour->t.list;
    std::string me;
    for (const online::lobby::service::ScreenPlayer& p : s.players) if (p.me) me = p.id;
    for (const online::lobby::tour::Call& c : s.tour->t.calls) {
      if (me.empty() || c.playing || (v.in_room && v.room == c.room) || c.match < 0 || c.match >= (int)s.tour->b->all.size()) continue;
      const online::lobby::tour::Match& m = s.tour->b->all[(size_t)c.match];
      for (int k = 0; k < 2; ++k) {
        if (m.who[k] < 0 || m.who[1 - k] < 0 || c.stood[k]) continue;
        const std::string& id = list[(size_t)m.who[k]].id;
        if (id != me && online::lobby::guest_host(id) != me) continue;
        const online::lobby::tour::Entrant& against = list[(size_t)m.who[1 - k]];
        o.tour = c.match;
        o.tour_left = s.tour->left(c, s.now);
        o.tour_face = {against.character, against.costume, against.name};
        for (const online::lobby::service::ScreenPlayer& p : s.players)
          if (p.id == against.id) o.tour_face = {p.character, p.costume, p.name};
        break;
      }
      if (o.tour >= 0) break;
    }
  }
  if (s.join.on)
    for (const online::lobby::service::GroupJoinView::Pick& p : s.join.picks)
      if (p.local == 0 && p.port < 0) o.join = s.join.room_name;
  return o;
}

// The tab's words for the room's match: who plays ("Ann vs Bob"; teams "Ann & Kim vs Gus & Hal"), and once it is over who
// won. seats: the match's players in port order, by the lobby's names (the recording numbers its ports in that order,
// without the room's empty ones); with another count the recording's own names are used.
inline std::vector<std::string> match_seats(const online::lobby::service::View& v) {
  std::vector<std::string> names;
  // (the match's own: seats taken in the room while it plays aren't its players)
  for (const online::lobby::service::MatchPort& p : v.recorded) if (p.plays) names.push_back(p.name.empty() ? "CPU" : p.name);
  if (!names.empty()) return names;
  for (const online::lobby::service::PortView& p : v.port)
    if (online::lobby::fights((online::lobby::SeatKind)p.kind)) names.push_back(p.name.empty() ? "CPU" : p.name);
  return names;
}
// Who won it, as the room counts it: a player who quits has lost, whatever place the recording has them in.
inline int won_by(const replay::Summary& s) {
  const int quit = s.end_method == 7 ? s.lras : -1;
  const auto there = [&](int i) { return i >= 0 && i < 4 && s.players[i].present; };
  if (!there(quit)) return there(s.winner) ? s.winner : -1;
  const auto theirs = [&](int i) { return i == quit || (s.teams && s.players[i].team == s.players[quit].team); };
  if (there(s.winner) && !theirs(s.winner)) return s.winner;
  int best = -1, count = 0;   // the best placed of the others; the only side left
  bool one_side = true;
  for (int i = 0; i < 4; ++i) {
    if (!there(i) || theirs(i)) continue;
    if (best >= 0 && !(s.teams && s.players[i].team == s.players[best].team)) one_side = false;
    if (best < 0 || s.players[i].placement < s.players[best].placement) { best = i; count = 1; }
    else if (s.players[i].placement == s.players[best].placement) ++count;
  }
  return best >= 0 && (one_side || (count == 1 && s.players[best].placement >= 0)) ? best : -1;
}
inline void live_words(const replay::Summary& s, const std::vector<std::string>& seats, launcher::practice::LiveSees& o) {
  struct Side { int team; std::string names; int players; bool won; };
  std::vector<Side> sides;
  size_t present = 0, at = 0;
  for (const replay::PlayerSummary& p : s.players) present += p.present ? 1 : 0;
  const int winner = won_by(s), won_team = winner >= 0 ? s.players[winner].team : -1;
  for (int i = 0; i < 4; ++i) {
    const replay::PlayerSummary& p = s.players[i];
    if (!p.present) continue;
    const std::string name = seats.size() == present ? seats[at] : !p.name.empty() ? p.name : "Player " + std::to_string(i + 1);
    ++at;
    Side* side = nullptr;
    if (s.teams) for (Side& x : sides) if (x.team == p.team) side = &x;
    if (side) { side->names += " & " + name; ++side->players; }
    else sides.push_back({p.team, name, 1, winner >= 0 && (s.teams ? p.team == won_team : i == winner)});
  }
  o.names.clear();
  o.won = "Match over";   // nobody won: quit, or not known
  if (sides.size() > 2) o.names = "Free-for-all";
  else for (const Side& x : sides) o.names += (o.names.empty() ? "" : " vs ") + x.names;
  for (const Side& x : sides) if (x.won) o.won = x.names + (x.players > 1 ? " win" : " wins");
}

}  // namespace source_port
