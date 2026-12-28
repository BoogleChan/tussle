// The lobby, module lobby_service (see lobby_service.h).
// SPDX-License-Identifier: GPL-2.0-or-later
#include "lobby_service.h"
#include "lobby_driver.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <random>
#include <thread>
#include "lobby_authority.h"
#include "lobby_relay.h"
#include "lobby_session.h"
#include "lobby_skins.h"
#include "lobby_file_cache.h"
#include "lobby_file_link.h"
#include "sha256.h"
#include "lobby_picks.h"
#include "lobby_watch.h"
#include "lobby_yg.h"
#include "net_connect.h"
#include "yg_log.h"
#include <future>

namespace online::lobby::service {
namespace log = online::yg::log;

View view_of(const Lobby& l, const std::string& me) {
  View v;
  const auto here = [&](const std::string& id) { return !id.empty() && machine_of(id) == me; };   // this PC's: me, my guests
  v.rev = l.rev;
  const Player* p = l.player(me);
  if (!p || p->room < 0) return v;
  const Room* r = l.room(p->room);
  if (!r) return v;
  v.in_room = true;
  v.room = r->id;
  v.ports = (int)r->seats.size();
  v.phase = (int)r->phase;
  v.event = r->rules.event;
  v.teams = r->rules.teams;
  v.rules = r->rules;
  v.may_edit = (r->rules.editors == Editors::Anyone || r->owner == me) && !set_waiting(*r, me);
  v.set_wait = set_waiting(*r, me);
  v.is_owner = r->owner == me;
  v.room_name = r->name;
  if (r->phase == Phase::StageSelect && r->strike.on) {
    const Strike& s = r->strike;
    v.strike = true;
    for (int st : s.stages) if (st >= 0 && st < 64) v.strike_stages |= 1ull << st;
    v.strike_left = s.left;
    v.strike_port = s.sides[s.turn].empty() ? -1 : s.sides[s.turn].front();
    bool held = false;
    for (int port : s.sides[s.turn]) {
      const Seat& x = r->seats[(size_t)port];
      if (!x.player.empty()) held = true;
      if (x.kind != SeatKind::Closed && here(x.player)) {
        v.strike_mine = true;
        if (v.strike_local_port < 0) v.strike_local_port = port;
      }
    }
    if (!held) v.strike_mine = true;   // a side of CPUs alone: anyone strikes for it (as the owner's check)
  }
  const bool runs = r->runner == me;   // this PC plays two Phillips' match (a tournament's): no set to set up here, the room picks
  if (r->phase == Phase::StageSelect && !r->strike.on && (!r->set.on() || runs)) {
    v.forced_stage = r->forced_stage;
    if (r->pick_port >= 0 && r->pick_port < (int)r->seats.size()) {
      const Seat& ps = r->seats[(size_t)r->pick_port];
      if (ps.kind == SeatKind::Human && !ps.player.empty()) {   // gone or sitting out: anyone picks
        v.pick_port = r->pick_port;
        v.pick_mine = here(ps.player);
      }
    }
  }
  v.runback = runback_allowed(r->rules, r->set.on());
  v.set_end_serial = r->set_end.serial;
  v.set_end_mask[0] = r->set_end.win;
  v.set_end_mask[1] = r->set_end.lose;
  v.set_end_wins[0] = r->set_end.wins[0];
  v.set_end_wins[1] = r->set_end.wins[1];
  v.set_end_target = r->set_end.target;
  if (r->rules.special == Special::Ironman && r->match < 0) {
    v.iron_on = true;
    v.iron = r->iron;
    picks::hide(&v.iron, r->rules.iron_hidden);
    for (size_t i = 0; i < v.iron.rows.size(); ++i) {
      const IronRow& w = v.iron.rows[i];
      if (v.iron.picking && w.on && i < r->seats.size() && r->seats[i].kind == SeatKind::Human && here(r->seats[i].player)) v.iron_mine |= 1u << i;
      if (i < r->seats.size() && here(r->seats[i].player) && iron_can_forfeit(*r, r->seats[i].player)) v.iron_forfeit |= 1u << i;
    }
  }
  v.skip_results = (r->phase == Phase::Match ? r->setup.rules : r->rules).skip_results;
  if (runs) v.set_wait = v.may_edit = false;
  if (r->set.on() && !runs) {
    const SetPlay& s = r->set;
    v.set_on = true;
    v.set_seat = s.seat_of(me);
    // Each seat played on this PC (this player, or a guest on another controller: the user, 2026-12-20, a guest could
    // not strike): its room port, for that seat's controller and for its steps to go on the guest's behalf.
    for (int k = 0; k < 2; ++k) {
      std::vector<std::string> ids = s.members[k];
      ids.insert(ids.begin(), s.players[k]);
      for (const std::string& id : ids) {
        if (id != me && guest_host(id) != me) continue;
        const int port = l.port_of(id);
        if (port < 0 || port >= (int)r->seats.size() || r->seats[(size_t)port].player != id) continue;
        if (v.set_local_port[k] < 0 || id == me) v.set_local_port[k] = port;
      }
    }
    if (v.set_seat < 0) v.set_seat = v.set_local_port[0] >= 0 ? 0 : v.set_local_port[1] >= 0 ? 1 : -1;
    for (int k = 0; k < 2; ++k) {
      v.set_port[k] = room_port(*r, s.players[k]);
      v.set_wins[k] = s.wins[k];
      std::vector<std::string> ids = s.members[k];
      if (ids.empty()) ids.push_back(s.players[k]);
      for (const std::string& id : ids) {
        const int port = room_port(*r, id);
        if (port >= 0 && port < 32) v.set_mask[k] |= 1u << port;
      }
    }
    v.set_game = s.game;
    v.set_prev = s.prev_winner;
    v.set_bans = set_bans(r->rules.set);
    v.set_target = set_target(r->rules.set);
    v.set_barred = set_barred(r->rules, s);
    SetPlay first = s;
    first.game = 1;
    const std::vector<int> starters = set_pool(r->rules, first);
    for (int k = 0; k < 5; ++k) v.set_starters[k] = starters[(size_t)k];
    for (int k = 0; k < 6; ++k) v.set_stages[k] = kSetStages[k];
    v.set_results = s.results;
    v.set_steps = s.steps;
  }
  v.local_port = -1;
  for (size_t i = 0; i < r->seats.size(); ++i)
    if (r->seats[i].kind == SeatKind::Human && r->seats[i].player == me) v.local_port = (int)i;
  if (v.set_wait) v.local_port = -1;   // their door sits out until the set ends (below)
  v.own_port = l.port_of(me);
  v.hand_port = v.local_port;
  if (v.hand_port < 0) v.hand_port = v.own_port < 4 ? v.own_port : -1;   // their sitting-out port or own CPU: to come back
  if (v.hand_port < 0)
    for (size_t i = 0; i < r->seats.size() && i < 4; ++i)
      if (r->seats[i].kind == SeatKind::Closed) { v.hand_port = (int)i; break; }
  v.blocker = r->phase == Phase::Css ? start_blocker(l, *r) : std::string();
  for (const Player& p : l.players) v.menus = v.menus || (p.id != me && in_menus(*r, p));
  if (v.blocker.empty() && r->phase == Phase::Css) {
    // A match between PCs carries humans and Phillip, whose pads one PC sends; Melee's own CPUs not yet. (On one PC all
    // of them play.)
    int humans = 0, cpus = 0;
    std::vector<std::string> pcs;
    for (const Seat& s : r->seats) {
      if (s.kind == SeatKind::Human) {
        ++humans;
        const std::string m = machine_of(s.player);
        if (std::find(pcs.begin(), pcs.end(), m) == pcs.end()) pcs.push_back(m);
      } else if ((s.kind == SeatKind::Cpu && !is_phillip(s)) || s.kind == SeatKind::Phillip) ++cpus;
    }
    // (An event's CPUs play on every PC alike: they are part of the game its netplay keeps together.)
    if (pcs.size() >= 2 && cpus > 0 && r->rules.event < 0) v.blocker = "Melee's CPUs can't join online matches yet";
  }
  if (r->phase == Phase::Match && !r->back.empty()) {
    // Back from the match while others are still on the results screen: the room waits for them.
    std::string wait;
    for (const Seat& s : r->setup.seats) {
      if (s.kind != SeatKind::Human || s.player.empty()) continue;
      if (std::find(r->back.begin(), r->back.end(), s.player) != r->back.end()) continue;
      if (stood_by(*r, s.player)) continue;
      const Player* p = l.player(s.player);
      if (!p || p->room != r->id) continue;
      wait += (wait.empty() ? "" : ", ") + p->name;
    }
    if (!wait.empty()) v.blocker = "waiting for " + wait + " to leave the results";
  }
  // The match's players: its frozen setup. Everyone on the select (back from it, sitting out, joined during it): the
  // room's own seats, where their picks and joins go (the setup's showed there put a back player's new pick back and
  // hid a joiner until everyone was back: the user's reports, 2026-12-20).
  // One game plays for everyone on this PC: a guest's match is its match too, with its own player sitting out (it
  // stayed on the select while the guest's match connected: the user's report, 2026-12-21).
  for (const Player& q : l.players) v.playing = v.playing || (here(q.id) && plays_now(*r, q.id));
  if (r->phase == Phase::Match)
    for (size_t i = 0; i < r->setup.seats.size() && v.match_port < 0; ++i)
      if (r->setup.seats[i].kind == SeatKind::Human && here(r->setup.seats[i].player)) v.match_port = (int)i;
  v.owner_port = l.port_of(r->owner);
  v.owner_machine = machine_of(r->owner);
  v.file_sync = l.file_sync;
  if (v.event >= 0)
    for (const Seat& s : r->seats)
      if (const Player* q = s.kind == SeatKind::Human ? l.player(s.player) : nullptr) v.seats.push_back({q->id, q->name, s.character, s.costume});
  const std::vector<Seat>& seats = r->phase == Phase::Match && v.playing ? r->setup.seats : r->seats;
  if (r->phase == Phase::Match) {
    v.stage = r->setup.stage;
    v.seed = r->setup.seed;
    v.match_id = r->setup.match_id;
    // Players keep their room ports in a match; with one past port 4 between PCs it has the netplay's numbers (no port
    // map: source_host.cpp h_lobby_view).
    const auto who = [&](const Seat& s) {
      MatchPort p;
      p.plays = fights(s.kind);
      p.name = "CPU";
      if (s.kind != SeatKind::Human) return p;
      p.id = s.player;
      if (const Player* q = l.player(s.player)) { p.name = q->name; p.color = q->color; }
      return p;
    };
    const std::vector<Seat>& set = r->setup.seats;
    bool far = false;
    for (size_t i = 4; i < set.size(); ++i) far = far || set[i].kind == SeatKind::Human || is_phillip(set[i]);
    if (far && match_machines(r->setup).size() >= 2) {
      for (const bool his : {false, true})
        for (const Seat& s : set) if (his ? is_phillip(s) : s.kind == SeatKind::Human && !s.player.empty()) v.recorded.push_back(who(s));
    } else for (const Seat& s : set) v.recorded.push_back(who(s));
  }
  const bool between_pcs = r->phase == Phase::Match && v.playing && match_machines(r->setup).size() >= 2;
  for (const Seat& s : seats) {
    PortView pv;
    pv.kind = (int)s.kind;
    pv.character = s.character;
    pv.costume = s.costume;
    pv.team = s.team;
    pv.cpu_level = s.cpu_level;
    pv.handicap = s.handicap;
    pv.stocks = s.stocks;
    pv.percent = s.percent;
    pv.ready = s.kind == SeatKind::Human && s.ready;
    if (s.kind == SeatKind::Human)
      for (size_t k = 0; k + 1 < s.tag.size(); k += 2) pv.tag += (char)std::stoi(s.tag.substr(k, 2), nullptr, 16);
    // This PC's players: its own and its guests (each on their own controller).
    if (!s.player.empty() && s.kind != SeatKind::Closed) {
      if (s.player == me) pv.local = 0;
      else if (guest_host(s.player) == me) pv.local = s.player.back() - '0';
    }
    pv.mine = (s.kind == SeatKind::Human || s.kind == SeatKind::Phillip) && pv.local >= 0;
    if (s.kind == SeatKind::Human || s.kind == SeatKind::Out || (s.kind == SeatKind::Cpu && !s.player.empty()))
      if (const Player* holder = l.player(s.player)) {
        pv.busy = (int)holder->status;
        if ((holder->status == Status::Phillip || holder->status == Status::Profile) && holder->adjusts >= 0) pv.busy = 0;   // it says so on that port's door
        const Player* host = l.player(machine_of(s.player));   // (a guest's profile is chosen on their host's PC)
        if (host && host->status == Status::Profile && host->adjusts == (int)v.port.size()) pv.busy = kBusyProfile;
        pv.name = holder->name;
        pv.id = holder->id;
        if (s.kind != SeatKind::Cpu) { pv.color = holder->color; pv.practice = holder->practice; }
      }
    if (s.kind == SeatKind::Cpu || s.kind == SeatKind::Phillip)
      for (const Player& p : l.players)
        if (p.id != me && p.adjusts == (int)v.port.size() && in_menus(*r, p) && p.status == Status::Phillip) { pv.adjuster = p.name; break; }
    // A player the room's match holds: IN MATCH on their door (MuLobbyPort::busy 12); once someone is back on the
    // select from it, those not back yet are on its results (IN RESULTS, 11).
    if (fights(s.kind) && !s.player.empty() && plays_now(*r, s.player))
      pv.busy = r->phase == Phase::Match && !r->back.empty() ? 11 : 12;
    else if ((s.kind == SeatKind::Human || s.kind == SeatKind::Out) && on_results(*r, s.player))
      pv.busy = 11;   // set to stand by (or back to playing) while still on the results: IN RESULTS all the same
    // Waiting for the room's set to end: their door sits out (closed in play, so the select gives them nothing to
    // change) with WAITING FOR SET (MuLobbyPort::busy 13), on every game, theirs too.
    if ((s.kind == SeatKind::Human || s.kind == SeatKind::Out) && !s.player.empty() && set_waiting(*r, s.player)) {
      pv.kind = (int)SeatKind::Out;
      pv.ready = false;
      pv.busy = 13;
    }
    pv.ai_may = s.kind == SeatKind::Cpu && r->phase != Phase::StageSelect && (s.player.empty() || here(s.player)) &&
                (!is_phillip(s) || here(s.ai_by) || r->owner == me);
    if (is_phillip(s)) {
      pv.ai = s.ai;
      pv.like = s.like;
      pv.ai_mine = here(s.ai_by);
      pv.ai_pct = phillip_ready(seats, s);
      if (between_pcs) {
        pv.kind = (int)SeatKind::Human;
        pv.local = phillip_machine(seats, s) == me ? kPhillipHere : -1;
        pv.mine = false;
        pv.name = "Phillip";
        pv.busy = 12;
      }
      if (const int e = r->match >= 0 ? l.tour.entrant(s.player) : -1; e >= 0) pv.name = l.tour.list[(size_t)e].name;   // "Phillip 3"
    }
    if (r->phase == Phase::Css || !v.playing)
      for (const Asked& a : r->asked)
        if (a.port == (int)v.port.size() && pv.kind == (int)SeatKind::Closed)
          if (const Player* q = l.player(a.player)) {
            pv.asked = a.no ? 2 : 1;
            pv.asked_name = q->name;
            pv.asked_id = q->id;
            pv.asked_character = q->character;
            pv.asked_costume = q->costume;
            pv.asked_color = q->color;
          }
    v.port.push_back(pv);
  }
  return v;
}

std::vector<std::string> match_players(const Setup& s) {
  std::vector<std::string> out;
  for (const Seat& seat : s.seats)
    if (seat.kind == SeatKind::Human && !seat.player.empty()) out.push_back(seat.player);
  // Phillip's after them, so each PC's first is a player of its own and carries its connection (match_ticket).
  for (size_t i = 0; i < s.seats.size(); ++i)
    if (is_phillip(s.seats[i])) out.push_back(phillip_id(phillip_machine(s.seats, s.seats[i]), (int)i));
  return out;
}

std::vector<int> net_ports(const std::vector<PortView>& ports) {
  std::vector<int> out;
  for (const bool his : {false, true})
    for (size_t i = 0; i < ports.size(); ++i)
      if (ports[i].kind == (int)SeatKind::Human && !ports[i].ai.empty() == his) out.push_back((int)i);
  return out;
}

std::vector<std::string> match_machines(const Setup& s) {
  std::vector<std::string> out;
  for (const std::string& id : match_players(s)) {
    const std::string m = machine_of(id);
    if (std::find(out.begin(), out.end(), m) == out.end()) out.push_back(m);
  }
  return out;
}

json match_ticket(const Setup& s, const std::string& me, const std::map<std::string, Addr>& addrs) {
  const std::vector<std::string> humans = match_players(s);
  const std::vector<std::string> machines = match_machines(s);
  if (machines.size() < 2 || humans.size() > 4 || std::find(machines.begin(), machines.end(), me) == machines.end()) return json();
  json players = json::array();
  for (size_t i = 0; i < humans.size(); ++i) {
    const std::string m = machine_of(humans[i]);
    const auto a = addrs.find(m);
    if (a == addrs.end() || (a->second.lan.empty() && a->second.ext.empty())) return json();
    const std::string ext = a->second.ext.empty() ? a->second.lan : a->second.ext;
    const std::string lan = a->second.lan.empty() ? ext : a->second.lan;
    // The PC's first human carries its connection; the others are its partners.
    size_t first = i;
    for (size_t k = 0; k < i; ++k) if (machine_of(humans[k]) == m) { first = k; break; }
    json p = {{"uid", humans[i]}, {"displayName", guest_host(humans[i]).empty() && m != humans[i] ? std::string("Phillip") : a->second.name}, {"connectCode", ""}, {"port", (int)i + 1},
              {"isLocalPlayer", first == i && m == me}, {"ipAddress", ext}, {"ipAddressLan", lan}};
    if (first != i) p["partnerOf"] = (int)first + 1;
    players.push_back(p);
  }
  return json{{"type", "get-ticket-resp"}, {"matchId", "crtlobby." + s.match_id}, {"players", players},
              {"isHost", machines.front() == me}, {"stages", json::array({s.stage})}};
}

std::shared_ptr<const TourView> tour_view(const Lobby& l, const std::shared_ptr<const TourView>& was, uint64_t now_ms) {
  if (!l.tournament()) return nullptr;
  if (was && was->rev == l.rev) return was;
  auto v = std::make_shared<TourView>();
  v->t = l.tour;
  v->rev = l.rev;
  v->at = now_ms;
  if (l.tour.started) v->b = tour::Bracket::follow(was ? was->b : nullptr, (int)l.tour.list.size(), l.tour.set, l.tour.log);
  return v;
}

Screen screen_of(const Lobby& l, const std::string& me) {
  Screen s;
  s.state = MenuState::Open;
  s.code = l.code;
  s.rev = l.rev;
  s.owner = l.owner == me;
  s.settings.name = l.name;
  s.settings.max_players = l.max_players;
  s.settings.rooms_by_owner = l.rooms_by_owner;
  s.settings.rules_by_anyone = l.rules_by_anyone;
  s.settings.chat = l.chat;
  s.settings.music = l.music;
  s.settings.file_sync = l.file_sync;
  s.settings.tournament = l.tournament();
  auto seat_of = [&](const Seat& seat, int port) {
    ScreenSeat out;
    out.port = port;
    out.there = seat.kind != SeatKind::Closed;
    if (!out.there) return out;
    if (seat.kind == SeatKind::Human || seat.kind == SeatKind::Out) {   // (Out: sitting out on their port)
      const Player* p = l.player(seat.player);
      out.name = p ? p->name : std::string("Player");
      out.id = seat.player;
      if (p) out.color = p->color;
    } else {
      out.name = seat.kind == SeatKind::Phillip || is_phillip(seat) ? "Phillip" : "CPU";
      if (const int e = l.tour.entrant(seat.player); l.tournament() && e >= 0) out.name = l.tour.list[(size_t)e].name;
    }
    out.character = seat.character;
    out.costume = seat.costume;
    out.team = seat.team;
    out.me = (seat.kind == SeatKind::Human || seat.kind == SeatKind::Out || seat.kind == SeatKind::Phillip) && seat.player == me;
    return out;
  };
  std::vector<std::string> playing_ids;
  const Player* self = l.player(me);
  for (const Room& r : l.rooms) {
    ScreenRoom sr;
    sr.id = r.id;
    sr.name = r.name;
    sr.phase = (int)r.phase;
    sr.match = r.match;
    sr.wins[0] = sr.wins[1] = 0;
    if (const tour::Call* c = r.match >= 0 ? l.tour.call(r.match) : nullptr) for (int k = 0; k < 2; ++k) sr.wins[k] = c->games[k];
    sr.rules = r.rules;
    std::vector<std::string> in_match;
    if (r.phase == Phase::Match)
      for (size_t i = 0; i < r.setup.seats.size(); ++i) {
        const Seat& seat = r.setup.seats[i];
        if (seat.kind == SeatKind::Closed) continue;
        sr.playing.push_back(seat_of(seat, (int)i));
        if (seat.kind == SeatKind::Human) in_match.push_back(seat.player);
      }
    for (const Player& p : l.players) {
      if (p.room != r.id) continue;
      ++sr.players;
      if (std::find(in_match.begin(), in_match.end(), p.id) != in_match.end()) continue;
      ScreenSeat w;
      w.name = p.name;
      w.me = p.id == me;
      w.id = p.id;
      w.color = p.color;
      w.line = line_place(r, p.id);
      for (size_t i = 0; i < r.seats.size(); ++i) {
        const Seat& seat = r.seats[i];
        if ((seat.kind == SeatKind::Human || seat.kind == SeatKind::Out) && seat.player == p.id) { w.character = seat.character; w.costume = seat.costume; w.team = seat.team; w.port = (int)i; }
      }
      w.watching = w.port < 0 && w.line == 0;
      sr.waiting.push_back(w);
    }
    // The line in its order, then whoever only watches or sits out on a port.
    std::stable_sort(sr.waiting.begin(), sr.waiting.end(), [](const ScreenSeat& a, const ScreenSeat& b) {
      return (a.line ? a.line : 1000) < (b.line ? b.line : 1000);
    });
    if (r.phase != Phase::StageSelect)
      for (const Seat& seat : r.seats) if (seat.kind == SeatKind::Closed) { sr.open = true; break; }
    for (size_t i = 0; i < r.seats.size(); ++i) {
      sr.ports.push_back((int)r.seats[i].kind);
      sr.seats.push_back(seat_of(r.seats[i], (int)i));
    }
    sr.over = r.phase != Phase::Match || !r.back.empty();
    if (sr.over) sr.winners = r.last_winners;
    sr.mine = self && self->room == r.id;
    if (sr.mine) s.my_room = r.id;
    playing_ids.insert(playing_ids.end(), in_match.begin(), in_match.end());
    s.rooms.push_back(std::move(sr));
  }
  std::vector<const Player*> order;
  for (const Player& p : l.players) order.push_back(&p);
  std::stable_sort(order.begin(), order.end(), [&](const Player* a, const Player* b) {
    if ((a->id == l.owner) != (b->id == l.owner)) return a->id == l.owner;
    return a->joined < b->joined;
  });
  const Player* self_p = l.player(me);
  for (const Player* p : order) {
    ScreenPlayer sp;
    sp.id = p->id;
    sp.name = p->name;
    if (self_p && p->id != me) {
      if (l.owner == me) sp.kick = 2;
      else if (const Room* pr = l.room(p->room)) sp.kick = pr->owner == me ? 1 : 0;
    }
    sp.room = p->room;
    sp.status = (int)p->status;
    sp.practice = p->practice;
    sp.user = p->user;
    sp.character = p->character;
    sp.costume = p->costume;
    sp.owner = p->id == l.owner;
    sp.me = p->id == me;
    if (const Room* pr = l.room(p->room)) { sp.port = l.port_of(p->id); sp.line = line_place(*pr, p->id); }
    sp.playing = std::find(playing_ids.begin(), playing_ids.end(), p->id) != playing_ids.end();
    sp.guest = is_guest(p->id);
    sp.group = group_of(l, p->id);
    for (const Invite& i : l.invites) sp.invited |= i.from == me && i.to == p->id;
    if (sp.guest) sp.kick = 0;   // a guest goes with its host
    s.players.push_back(sp);
  }
  // This player's group, its invitations, and its join.
  if (self_p) {
    const std::string leader = group_of(l, me);
    s.group_leader = leader == me;
    for (const std::string& id : group_members(l, leader)) {
      const Player* p = l.player(id);
      if (!p) continue;
      GroupMember gm;
      gm.id = id;
      gm.name = p->name;
      gm.leader = id == leader;
      gm.me = id == me;
      gm.local = id == me ? 0 : guest_host(id) == me ? id.back() - '0' : -1;
      gm.color = p->color;
      gm.character = p->character;
      gm.costume = p->costume;
      gm.room = p->room;
      s.group.push_back(gm);
    }
    for (const Invite& i : l.invites)
      if (i.to == me)
        if (const Player* from = l.player(i.from)) s.invites.push_back({i.from, from->name});
    for (const Room& r : l.rooms)   // into a room, a Training CE event's or any
      for (const Asked& a : r.asked)
        if (a.player == me && !a.no) {
          const Player* by = l.player(a.by);
          const EventKind* e = event_kind(r.rules.event);
          s.invites.push_back({a.by, by ? by->name : r.name, r.id, e ? std::string(e->name) : r.name, a.port, e != nullptr});
        }
    for (const GroupJoin& j : l.joins) {
      if (j.leader != leader) continue;
      const Room* r = l.room(j.room);
      if (!r) continue;
      s.join.on = true;
      s.join.room = j.room;
      s.join.room_name = r->name;
      for (const Seat& seat : r->seats) s.join.taken.push_back(seat.kind == SeatKind::Closed ? 0 : 1);
      for (size_t k = 0; k < j.members.size(); ++k) {
        GroupJoinView::Pick pk;
        pk.id = j.members[k];
        pk.port = j.ports[k];
        if (const Player* p = l.player(pk.id)) pk.name = p->name;
        pk.local = pk.id == me ? 0 : guest_host(pk.id) == me ? pk.id.back() - '0' : -1;
        s.join.picks.push_back(pk);
      }
    }
  }
  return s;
}

namespace {

struct Request {
  std::string op;
  json fields;
};

std::mutex g_mx;
int g_game_adjusts = -1;              // and the port whose CPU they adjust
std::string g_practice;               // practising: the event, "" none
std::string g_username;               // set_username
std::vector<std::string> g_friends_out;   // tell_friend: who to tell
std::function<void()> g_friend_hook;      // set_friend_hook, set_seen_hook: set once, before a lobby opens
std::function<void(const SeenLobby&)> g_seen_hook;
Status g_game_status = Status::Here;   // game_status: the status the game itself last sent
json status_fields(Status st, int adjusts) {   // the "status" request's
  json f = {{"status", status_name(st)}};
  if ((st == Status::Phillip || st == Status::Profile) && adjusts >= 0) f["adjusts"] = adjusts;
  return f;
}
SkinHooks g_skin_hooks;                 // set_skin_hooks
std::atomic<bool> g_skins_coming{false};
FileHooks g_file_hooks;                 // set_file_hooks
std::function<void(int, bool, int, const std::string&, const std::string&)> g_song_hook;   // set_song_hook
struct SongNote { int stage = -1; bool held = false; int kind = 0; std::string hash, name; };
std::vector<SongNote> g_songs_out;      // under g_mx: tell_song's, for the lobby's thread to send
// The players' victory songs (a profile's, docs/room-file-sync-2026-12-22.md): this PC's players' by local number (0 the
// player, 2-4 guests), the others' by player id as their games said, and the last match's players by port.
struct VictoryOwn { std::string hash, path; };
VictoryOwn g_victory_mine[kGuestsMax + 2];             // under g_mx
std::map<std::string, std::string> g_victory_theirs;   // under g_mx: player id -> hash
std::vector<std::string> g_victory_ports;              // under g_mx: the room's match's players, a port each ("" none)
Contest g_contest_mine;                 // under g_mx: tell_contest's
std::string g_lobby_pick;               // under g_mx: tell_lobby_pick's: this player's Lobby list's song now (a hash, "" none)
std::string g_lobby_said;               // under g_mx: lobby_song_said(): the lobby owner's, for this game to play ("" none)
std::vector<FileComing> g_files_coming; // under g_mx: files_coming()
std::map<std::string, int> g_sync_pct;  // under g_mx: sync_percent(); "" this PC's; absent: all there
std::map<std::string, std::vector<std::string>> g_files_offered;   // under g_mx: files_of()
double (*g_idle_clock)() = nullptr;    // set_idle_clock
// The open lobby: its run's number (a newer run, or leave(), makes an older one's writes go nowhere), its
// stop flag, the menu's status.
uint64_t g_run = 0;
bool g_open = false;
bool g_leaving_room = false;   // this player asked to leave their room (not kicked)
bool g_put_out = false;        // kicked out of their room: MenuStatus::put_out
std::shared_ptr<std::atomic<bool>> g_stop;
MenuStatus g_menu;
View g_view;
picks::Picks g_picks;    // Ironman's lines being picked on this PC and by its players' teammates
Room g_picks_room;       // the room they were last followed in
std::deque<Request> g_requests;
Rules g_room_rules;     // the room's rules as last seen (a Team Battle switch sends them all back changed)
bool g_have_match = false;
// The shared striking cursor: this player's (to send while striking) and the striker's (received).
struct CursorOut { int x = 0, y = 0; bool set = false; };
CursorOut g_cursor_out;
struct CursorIn { int x = 0, y = 0; uint64_t at = 0; bool set = false; };
CursorIn g_cursor_in;
MatchStart g_match;     // the match's start, until the game thread takes it
// The match's connection as this game's netplay has it (link_report), and B pressed on its window (match_off).
struct LinkMine { int try_no = 0; uint32_t connected = 0; int pcs = 0; };
LinkMine g_link_mine;
bool g_off_asked = false;
struct RelayMine { std::string match; int say = 0; };   // relay_answer
RelayMine g_relay_mine;
bool g_net_alive = false;   // net_alive
Screen g_screen;        // the lobby screen's view of the state (screen_of)
std::deque<ChatLine> g_chat;
std::string g_refused;  // the last refusal, and how many have come
uint32_t g_refused_n = 0;
bool g_go_select = false;   // the screen sent the player into a room: the game goes to its select
// This PC's players: its connection id (the session's), each one's card (0 its own player, 2-4 guests), and the
// controller each guest plays with (-1: no guest with that number).
std::string g_me;
Card g_cards[kGuestsMax + 2];
int g_guest_ctrl[kGuestsMax + 2] = {-1, -1, -1, -1, -1};
int g_driver = -1;          // the controller that opened the lobby; it stays when the lobby closes (set_driver)
bool g_guest_adding[kGuestsMax + 2] = {};   // asked for, not in the lobby's state yet
uint32_t g_guest_req[kGuestsMax + 2] = {};  // the request that asked (a refusal forgets the guest)
bool g_card_sent = false;   // the own card went with this lobby
Wear g_wear[kGuestsMax + 2];                // wear(): 0 this PC's player, 2-4 guests
int g_wear_room[kGuestsMax + 2] = {-1, -1, -1, -1, -1}, g_wear_port[kGuestsMax + 2] = {-1, -1, -1, -1, -1};
void wear_card(int n, bool pick) {          // (under g_mx) their card goes on their port
  const Card& c = g_cards[n];
  Wear& w = g_wear[n];
  if (++w.serial == 0) w.serial = 1;
  w.pick = pick && c.character >= 0;
  w.character = c.character;
  w.costume = c.costume;
  w.tag = c.tag;
}
json card_json(const Card& c, bool with_name) {
  json f = {{"color", c.color}, {"char", c.character}, {"costume", c.character >= 0 ? c.costume : 0}};
  if (with_name) f["name"] = c.name.substr(0, kNameMax);
  return f;
}
// The guest holding a port of this PC's room, for a request on its behalf ("as"); empty: this PC's own player.
std::string as_of_port(int port) {
  if (port < 0 || port >= (int)g_view.port.size()) return {};
  const PortView& p = g_view.port[(size_t)port];
  return p.local >= 2 ? p.id : std::string();
}

int (*g_phillip_host)(const std::string&, int, int) = nullptr;   // set_phillip_host

// The Phillips this PC runs, in the room as it stands: how far their AIs are, told to the lobby when it changes (in steps
// of five while one downloads).
struct PhillipStep { uint64_t at = 0; };
void phillip_step(PhillipStep& k, Session& s, const Room* room, uint64_t now) {
  if (!room || room->phase != Phase::Css || !g_phillip_host || now - k.at < 250) return;
  k.at = now;
  for (size_t i = 0; i < room->seats.size(); ++i) {
    const Seat& seat = room->seats[i];
    if (!is_phillip(seat) || seat.character < 0 || phillip_machine(room->seats, seat) != s.me()) continue;
    int foe = -1;
    for (size_t j = 0; j < room->seats.size() && foe < 0; ++j)
      if (j != i && fights(room->seats[j].kind) && room->seats[j].character >= 0 && (!room->rules.teams || room->seats[j].team != seat.team))
        foe = room->seats[j].character;
    int pct = g_phillip_host(seat.ai, seat.character, foe);
    if (pct > 0 && pct < 100) pct -= pct % 5;
    const std::string key = phillip_key(room->seats, seat);
    if (seat.ai_for == key && seat.ai_pct == pct) continue;
    s.send("seat", {{"room", room->id}, {"port", (int)i}, {"action", "aiState"}, {"for", key}, {"pct", pct}});
  }
}

// A no to an event stands on its port for 150 frames, then this PC's player, who asked, takes it away.
void asked_step(std::map<std::string, uint64_t>& since, Session& s, const Room* room, uint64_t now) {
  std::map<std::string, uint64_t> still;
  if (room)
    for (const Asked& a : room->asked) {
      if (!a.no || a.by != s.me()) continue;
      const std::string key = std::to_string(room->id) + ":" + std::to_string(a.port) + ":" + a.player;
      const auto it = since.find(key);
      uint64_t from = it != since.end() ? it->second : now;
      if (now - from >= 2500) { s.send("unask", {{"port", a.port}}); from = now; }
      still[key] = from;
    }
  since.swap(still);
}

// One match's connection (see match_ticket).
struct Link {
  std::string match;
  int state = 0;                       // View::net
  std::string error;
  std::future<online::net::Local> prepare;
  online::net::Local local;
  bool prepared = false;
  std::map<std::string, Addr> addrs;
  uint64_t started = 0, last_sent = 0;
  // How the other PCs' connections are going ("link" notes), and when this PC last told its own.
  struct Peer { int try_no = 0; bool done = false; uint64_t at = 0; int relay = 0; };   // relay: their answer (View::relay_say)
  std::map<std::string, Peer> peers;
  uint64_t link_sent = 0;
  bool link_told = false;
  int relay_told = 0;                  // this PC's answer as last told
};
// The stand-ins of the PCs reached through the relay (lobby_relay.h). They outlive the Link: the netplay's connection
// goes on through them for as long as the game keeps it (the match, its Sudden Death, a runback).
struct Relays {
  std::map<std::string, std::unique_ptr<relay::StandIn>> to;
  uint64_t flushed = 0, idle_from = 0, notes_out = 0, notes_in = 0;
};
constexpr uint64_t kLinkEveryMs = 1000, kLinkFreshMs = 4000;
// A match called off from its connection window: the last match linked here, who called it off, how many times.
struct Off { std::string last, done, by; uint32_t serial = 0; };

// The other PCs of a match, in the order the netplay connects to them (match_ticket: each PC's first human).
std::vector<std::string> other_machines(const Setup& setup, const std::string& me) {
  std::vector<std::string> out;
  for (const std::string& h : match_players(setup)) {
    const std::string m = machine_of(h);
    if (m != me && std::find(out.begin(), out.end(), m) == out.end()) out.push_back(m);
  }
  return out;
}

// Before link_step (which forgets a match the room has left): B on the window here, or on another PC's.
void off_step(Off& off, const Link& k, Session& s, const std::string& name, const std::vector<Session::Note>& notes) {
  if (!k.match.empty()) off.last = k.match;
  bool asked;
  {
    std::lock_guard<std::mutex> lock(g_mx);
    asked = g_off_asked;
    g_off_asked = false;
  }
  if (asked && !off.last.empty() && off.done != off.last) {
    s.tell_all("matchOff", {{"match", off.last}, {"name", name}});
    off.done = off.last;
    off.by.clear();
    ++off.serial;
    log::line("lobby: match %s: called off here, before it connected", off.last.c_str());
  }
  for (const Session::Note& n : notes) {
    if (n.op != "matchOff" || !n.d.count("match") || !n.d["match"].is_string()) continue;
    const std::string match = n.d["match"].get<std::string>();
    if (off.last.empty() || match != off.last || off.done == match) continue;
    off.done = match;
    off.by = n.d.count("name") && n.d["name"].is_string() ? n.d["name"].get<std::string>().substr(0, 31) : std::string();
    if (off.by.empty()) off.by = "A player";
    ++off.serial;
    log::line("lobby: match %s: called off by another player, before it connected", match.c_str());
  }
}

// The relay, once a turn of the lobby's loop: opens a stand-in for each PC not reached once both sides said yes, carries
// the netplay's datagrams to that PC as "rl" notes (a flush every 16 ms, two notes at most) and that PC's back. True
// while a stand-in is open.
bool relay_step(Relays& R, const Link& k, Session& s, const Room* room, uint64_t now, const std::vector<Session::Note>& notes) {
  for (const Session::Note& n : notes) {
    if (n.op != "rl" || !n.d.count("p")) continue;
    const auto r = R.to.find(n.from);
    if (r == R.to.end()) continue;
    ++R.notes_in;
    for (const std::string& d : relay::unpack(n.d["p"])) r->second->deliver(d);
  }
  LinkMine mine;
  int say = 0;
  bool alive;
  {
    std::lock_guard<std::mutex> lock(g_mx);
    mine = g_link_mine;
    if (!k.match.empty() && g_relay_mine.match == k.match) say = g_relay_mine.say;
    alive = g_net_alive;
  }
  if (k.state == 2 && say == 1 && mine.try_no > 0 && room) {
    const std::vector<std::string> others = other_machines(room->setup, s.me());
    for (size_t i = 0; i < others.size() && i < 32; ++i) {
      if ((mine.connected >> i & 1) || R.to.count(others[i])) continue;
      const auto p = k.peers.find(others[i]);
      if (p == k.peers.end() || p->second.relay != 1 || now - p->second.at > kLinkFreshMs) continue;
      auto stand = std::make_unique<relay::StandIn>();
      if (!stand->open()) { log::line("lobby: match %s: the relay's stand-in could not be opened", k.match.c_str()); continue; }
      log::line("lobby: match %s: both said yes to the relay; PC %zu of %zu is reached through the room (stand-in on port %u)",
                k.match.c_str(), i + 1, others.size(), (unsigned)stand->port());
      R.to[others[i]] = std::move(stand);
    }
  }
  if (R.to.empty()) return false;
  const bool flush = now - R.flushed >= relay::kFlushMs;
  for (auto& r : R.to) {
    r.second->pump();
    if (!flush) continue;
    for (int n = 0; n < relay::kNotesPerFlush && !r.second->queue().empty(); ++n) {
      s.tell(r.first, "rl", {{"p", relay::pack(r.second->queue())}});
      ++R.notes_out;
    }
  }
  if (flush) R.flushed = now;
  // Closed a little after the game has dropped the connection and the room is out of the match.
  const bool wanted = alive || (room && room->phase == Phase::Match);
  if (wanted) R.idle_from = 0;
  else if (!R.idle_from) R.idle_from = now;
  else if (now - R.idle_from > 3000) {
    uint64_t out = 0, in = 0, lost = 0;
    for (const auto& r : R.to) { out += r.second->sent; in += r.second->received; lost += r.second->dropped; }
    log::line("lobby: the relay is closed: %llu datagrams out in %llu notes, %llu in from %llu notes, %llu dropped here",
              (unsigned long long)out, (unsigned long long)R.notes_out, (unsigned long long)in, (unsigned long long)R.notes_in,
              (unsigned long long)lost);
    R = Relays();
    return false;
  }
  return true;
}

// The window's picture of the connection: this PC's own tries first; when it has reached everyone, the others'.
void link_view(View& v, const Link& k, const Relays& relays, const Setup& setup, const std::string& me, uint64_t now) {
  v.link.assign(v.port.size(), 0);
  if (k.state != 2) return;
  LinkMine mine;
  {
    std::lock_guard<std::mutex> lock(g_mx);
    mine = g_link_mine;
    if (g_relay_mine.match == k.match) v.relay_say = g_relay_mine.say;
  }
  const std::vector<std::string> others = other_machines(setup, me);
  std::vector<std::string> far;
  int t = mine.try_no;
  if (mine.try_no > 0)
    for (size_t i = 0; i < others.size() && i < 32; ++i)
      if (!(mine.connected >> i & 1)) far.push_back(others[i]);
  v.link_from = far.empty() ? 0 : 1;
  // The relay: between this PC and the ones it has not reached.
  v.relay_can = !far.empty();
  for (const std::string& m : far) {
    const auto p = k.peers.find(m);
    const bool fresh = p != k.peers.end() && now - p->second.at <= kLinkFreshMs;
    if (!fresh || p->second.relay < 0) { v.relay_can = false; continue; }
    const auto a = k.addrs.find(m);
    const std::string name = a != k.addrs.end() && !a->second.name.empty() ? a->second.name : std::string("A player");
    if (p->second.relay == 1 && v.relay_ask.empty()) v.relay_ask = name;
    if (p->second.relay == 2 && v.relay_no.empty()) v.relay_no = name;
  }
  v.relay_port.assign(others.size(), 0);
  for (size_t i = 0; i < others.size(); ++i) {
    const auto r = relays.to.find(others[i]);
    if (r != relays.to.end()) v.relay_port[i] = r->second->port();
  }
  for (const auto& p : k.peers) {
    if (p.second.done || now - p.second.at > kLinkFreshMs) continue;
    t = std::max(t, p.second.try_no);
    if (v.link_from != 1) { far.push_back(p.first); v.link_from = 2; }
  }
  v.link_try = t;
  for (size_t i = 0; i < v.port.size(); ++i) {
    const PortView& p = v.port[i];
    if (p.kind != (int)SeatKind::Human || p.id.empty()) continue;
    v.link[i] = std::find(far.begin(), far.end(), machine_of(p.id)) != far.end() ? 2 : 1;
  }
}
constexpr uint64_t kAddrEveryMs = 1000, kAddrLimitMs = 30000, kAddrSendForMs = 60000;

// The match's connection, once a frame of the lobby loop: the room's frozen setup (or none).
void link_step(uint64_t run_id, Link& k, Session& s, const Room* room, const std::string& name, uint64_t now,
               const std::vector<Session::Note>& notes) {
  const bool match = room && room->phase == Phase::Match && !room->setup.match_id.empty();
  if (!match) {
    if (!k.match.empty()) k = Link();
    return;
  }
  const Setup& setup = room->setup;
  if (k.match != setup.match_id) {
    k = Link();
    k.match = setup.match_id;
    k.started = now;
    const std::vector<std::string> pcs = match_machines(setup);
    if (pcs.size() >= 2 && std::find(pcs.begin(), pcs.end(), s.me()) != pcs.end()) {
      k.state = 1;
      k.prepare = std::async(std::launch::async, [] { return online::net::prepare(); });
      log::line("lobby: match %s: finding the %zu PCs' addresses", k.match.c_str(), pcs.size());
    } else {
      const bool here = std::find(pcs.begin(), pcs.end(), s.me()) != pcs.end();
      log::line("lobby: match %s: played on %s (%zu human player%s)", k.match.c_str(),
                here ? "this PC" : pcs.size() == 1 ? "one other PC" : "other PCs", match_players(setup).size(),
                match_players(setup).size() == 1 ? "" : "s");
    }
  }
  if (k.state != 1 && k.state != 2) return;
  if (!k.prepared && k.prepare.valid() && k.prepare.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
    k.local = k.prepare.get();
    k.prepared = true;
    if (!k.local.ok) {
      k.state = 3;
      k.error = k.local.error.empty() ? "No match port" : k.local.error;
      log::line("lobby: match %s: %s", k.match.c_str(), k.error.c_str());
      return;
    }
    k.addrs[s.me()] = Addr{k.local.lan, k.local.ext, name};
    log::line("lobby: match %s: my address: LAN %s, internet %s, port %u", k.match.c_str(), k.local.lan.c_str(),
              k.local.ext.empty() ? "(none)" : k.local.ext.c_str(), (unsigned)k.local.port);
  }
  for (const Session::Note& n : notes) {
    if (n.op != "addr" || !n.d.count("match") || !n.d["match"].is_string() || n.d["match"].get<std::string>() != k.match) continue;
    const std::vector<std::string> pcs = match_machines(setup);
    if (std::find(pcs.begin(), pcs.end(), n.from) == pcs.end()) continue;
    auto text = [&](const char* key) { return n.d.count(key) && n.d[key].is_string() ? n.d[key].get<std::string>() : std::string(); };
    Addr a{text("lan"), text("ext"), text("name").substr(0, 31)};
    if (!a.lan.empty() && !online::net::valid_endpoint(a.lan)) a.lan.clear();
    if (!a.ext.empty() && !online::net::valid_endpoint(a.ext)) a.ext.clear();
    if (a.lan.empty() && a.ext.empty()) continue;
    if (!k.addrs.count(n.from)) log::line("lobby: match %s: %s's address came", k.match.c_str(), a.name.c_str());
    k.addrs[n.from] = a;
  }
  if (!k.prepared) return;
  // Every second, for a while after the ticket too: a player who came late still needs ours.
  if (now - k.started < kAddrSendForMs && (k.last_sent == 0 || now - k.last_sent >= kAddrEveryMs)) {
    s.tell_all("addr", {{"match", k.match}, {"lan", k.local.lan}, {"ext", k.local.ext}, {"name", name}});
    k.last_sent = now;
  }
  if (k.state == 1) {
    const json ticket = match_ticket(setup, s.me(), k.addrs);
    if (!ticket.is_null()) {
      MatchStart m;
      m.match_id = k.match;
      m.ticket = ticket.dump();
      m.port = k.local.port;
      m.teams = setup.rules.teams;
      m.stage = setup.stage;
      m.seed = setup.seed;
      // This PC's first human is its player; the others are its guests (match_ticket's partnerOf), by netplay port.
      {
        const std::vector<std::string> humans = match_players(setup);
        bool first = true;
        for (size_t i = 0; i < humans.size(); ++i) {
          if (machine_of(humans[i]) != s.me()) continue;
          for (size_t k = 0; k < setup.seats.size(); ++k) {
            const Seat& seat = setup.seats[k];
            if (is_phillip(seat) ? phillip_id(s.me(), (int)k) != humans[i] : seat.kind != SeatKind::Human || seat.player != humans[i]) continue;
            if (first) { m.character = seat.character; m.costume = seat.costume; m.team = seat.team; }
            else m.guests.push_back({(int)i, seat.character, seat.costume, seat.team});
            break;
          }
          first = false;
        }
      }
      {
        std::lock_guard<std::mutex> lock(g_mx);
        if (run_id != g_run) return;   // this lobby was left
        g_match = std::move(m);
        g_have_match = true;
      }
      k.state = 2;
      log::line("lobby: match %s: every address known; the match connects", k.match.c_str());
    } else if (now - k.started > kAddrLimitMs) {
      k.state = 3;
      k.error = "Not every player's address came";
      log::line("lobby: match %s: %s", k.match.c_str(), k.error.c_str());
    }
  }
  // While the games connect: each PC tells the others which try it is on, so a PC that has reached everyone still
  // shows who is being waited for (the window on the stage select). Only between games of our build, through the room.
  if (k.state == 2) {
    for (const Session::Note& n : notes) {
      if (n.op != "link" || !n.d.count("match") || !n.d["match"].is_string() || n.d["match"].get<std::string>() != k.match) continue;
      const std::vector<std::string> pcs = match_machines(setup);
      if (n.from == s.me() || std::find(pcs.begin(), pcs.end(), n.from) == pcs.end()) continue;
      Link::Peer p;
      p.try_no = n.d.count("try") && n.d["try"].is_number_integer() ? (int)std::clamp<int64_t>(n.d["try"].get<int64_t>(), 0, 9999) : 0;
      p.done = n.d.count("done") && n.d["done"].is_boolean() && n.d["done"].get<bool>();
      p.relay = n.d.count("relay") && n.d["relay"].is_number_integer() ? (int)std::clamp<int64_t>(n.d["relay"].get<int64_t>(), -1, 2) : -1;   // -1: a build without it
      p.at = now;
      k.peers[n.from] = p;
    }
    LinkMine mine;
    int say = 0;
    {
      std::lock_guard<std::mutex> lock(g_mx);
      mine = g_link_mine;
      if (g_relay_mine.match == k.match) say = g_relay_mine.say;
    }
    if (mine.try_no > 0 && (k.link_sent == 0 || now - k.link_sent >= kLinkEveryMs || say != k.relay_told)) {
      s.tell_all("link", {{"match", k.match}, {"try", mine.try_no}, {"done", false}, {"relay", say}});
      k.link_sent = now;
      k.link_told = true;
      k.relay_told = say;
    } else if (mine.try_no == 0 && k.link_told) {
      s.tell_all("link", {{"match", k.match}, {"try", 0}, {"done", true}});
      k.link_told = false;
    }
  }
}

// The menu's status, only while `run` is still the open lobby's.
void set_menu(uint64_t run, const MenuStatus& m) {
  std::lock_guard<std::mutex> lock(g_mx);
  if (run == g_run && g_open) g_menu = m;
}

void queue(const char* op, json fields) {
  std::lock_guard<std::mutex> lock(g_mx);
  if (!g_open || !g_view.in_room) return;
  fields["room"] = g_view.room;
  g_requests.push_back({op, std::move(fields)});
}
// A request about a port of the room: on behalf of the guest holding it, when one does.
void queue_port(const char* op, int port, json fields) {
  std::lock_guard<std::mutex> lock(g_mx);
  if (!g_open || !g_view.in_room) return;
  fields["room"] = g_view.room;
  const std::string as = as_of_port(port);
  if (!as.empty()) fields["as"] = as;
  g_requests.push_back({op, std::move(fields)});
}

// A request about the lobby itself (not the player's room). "!chat": a chat line for every game.
void queue_lobby(const char* op, json fields) {
  std::lock_guard<std::mutex> lock(g_mx);
  if (!g_open || g_menu.state != MenuState::Open) return;
  g_requests.push_back({op, std::move(fields)});
}

json settings_json(const Settings& st) {
  return {{"name", st.name.substr(0, kNameMax)}, {"max", std::max(2, std::min(kPlayersMax, st.max_players))},
          {"roomsByOwner", st.rooms_by_owner}, {"rulesByAnyone", st.rules_by_anyone}, {"chat", st.chat}, {"fileSync", st.file_sync},
          {"music", st.music.substr(0, kMusicMax)}, {"mode", st.tournament ? "tournament" : "casual"}};
}
json tour_choice_json(const TourChoice& c) {
  json f = {{"set", tour_settings_json(c.set)}};
  if (!c.rules_name.empty()) { f["rules"] = rules_json(rules_of(c.rules)); f["rulesName"] = c.rules_name.substr(0, kNameMax); }
  return f;
}

// A chat line as kept (under g_mx): the sender's name and at most kChatMax bytes, control characters made spaces.
void add_chat(const std::string& name, std::string text) {
  text = text.substr(0, kChatMax);
  for (char& c : text) if ((unsigned char)c < 0x20 || c == 0x7F) c = ' ';
  if (text.find_first_not_of(' ') == std::string::npos) return;
  g_chat.push_back({name.substr(0, kNameMax), text});
  while (g_chat.size() > kChatLines) g_chat.pop_front();
}

// A joiner gives up when no state comes from the lobby's owner in this time (no lobby with that code).
constexpr uint64_t kJoinAnswerMs = 20000;

// The players' own skins, between the room's games (lobby_skins.h): ours for what this PC's players have picked.
struct SkinsRun {
  skins::Node node;
  std::vector<std::pair<int, int>> picks;   // what `mine` was made from
  uint64_t generation = 0;
  bool wide = false;                        // the lobby's File sync: to every game of the lobby, every skin in use
  std::vector<std::string> mine;
};
void skins_step(SkinsRun& k, Session& s, const Room* room, const std::string& me, uint64_t now, const std::vector<Session::Note>& notes) {
  std::vector<std::string> others;
  std::vector<std::pair<int, int>> picks;
  // With the lobby's File sync on the skins go to every game of the lobby, in a room or not, so they are there
  // before anyone joins a room (the user, 2026-12-24); with it off, between the games of one room as before.
  const bool wide = s.state().file_sync;
  if (room || wide)
    for (const Player& p : s.state().players) {
      const std::string m = machine_of(p.id);
      if ((wide || p.room == room->id) && m != me && std::find(others.begin(), others.end(), m) == others.end()) others.push_back(m);
    }
  if (room)
    for (const Seat& seat : room->seats)
      if (seat.kind == SeatKind::Human && machine_of(seat.player) == me && seat.character >= 0 && seat.character <= 25)
        picks.push_back({seat.character, seat.costume});
  const uint64_t generation = g_skin_hooks.generation ? g_skin_hooks.generation() : 0;
  if (picks != k.picks || generation != k.generation || wide != k.wide) {
    k.picks = picks;
    k.generation = generation;
    k.wide = wide;
    k.mine.clear();
    for (const auto& p : picks) for (std::string& t : g_skin_hooks.mine(p.first, p.second)) k.mine.push_back(std::move(t));
    if (wide && g_skin_hooks.all)   // every fighter's skin in use, after the picks' (the list is cut at kHasMax)
      for (std::string& t : g_skin_hooks.all()) if (std::find(k.mine.begin(), k.mine.end(), t) == k.mine.end()) k.mine.push_back(std::move(t));
    if (g_skin_hooks.room && room) for (std::string& t : g_skin_hooks.room()) k.mine.push_back(std::move(t));   // (after the picks': the list is cut at kHasMax)
  }
  // Who only watches the match asks on, and its players answer: a few KB, a piece at a time.
  std::vector<std::string> pcs;
  if (room && room->phase == Phase::Match) pcs = match_machines(room->setup);
  const bool plays = std::find(pcs.begin(), pcs.end(), me) != pcs.end(), want = !g_skin_hooks.want || g_skin_hooks.want();
  k.node.step(others, k.mine, want, plays, now, notes,
              [&](const std::string& to, const char* op, const json& d) { s.tell(to, op, d); },
              [](const std::string& m, const std::vector<std::string>& t) { if (g_skin_hooks.got) g_skin_hooks.got(m, t); });
  g_skins_coming = want && !plays && k.node.waiting(pcs);
}

// The players' own files, between the room's games (lobby_files.h), in a lobby whose File sync is on: what the hooks
// say this PC's part of the room needs from it goes on offer; what the others offer is fetched and kept.
struct FilesRun {
  files::Node node;
  files::Link link;
  bool on = false, owner = false;
  int stage = -2;
  uint64_t generation = ~0ull;
  std::string song;                       // the lobby's own song this PC offers ("" none)
  std::vector<files::Offer> mine;
  int pct = 100, told_pct = -1;           // how far this PC is with the room's files, and what the room was last told
  uint64_t told_at = 0;
  std::vector<std::string> told_to;
  std::map<std::string, int> theirs;      // the others', as they said
  // For the log: what each game offered when last said, the files on their way, since when one waits for a connection.
  std::map<std::string, size_t> logged_offers;
  std::vector<std::string> logged_coming;
  uint64_t wait_since = 0, wait_said = 0;
  bool no_take_said = false;
  std::string victory_key;                // this PC's players' victory songs as offered and told
  std::vector<std::string> victory_to;
  uint64_t victory_at = 0;
  std::string pick_told;                  // the Lobby list's song as the others were last told ("-": not yet)
  std::vector<std::string> pick_to;
  std::string said_by;                    // the lobby's owner whose word lobby_song_said() holds
  uint64_t pick_at = 0;
  std::string off_song;                   // the lobby's own song the log said nobody else gets (File sync off)
};
void files_publish(const FilesRun* k, const std::vector<std::string>& others) {
  std::vector<FileComing> coming;
  std::map<std::string, std::vector<std::string>> offered;
  if (k) {
    for (const files::Coming& c : k->node.coming()) coming.push_back({c.file.hash, c.file.kind, c.file.size, c.have});
    for (const std::string& o : others) for (const files::Offer& f : k->node.offered(o)) offered[o].push_back(f.hash);
  }
  std::lock_guard<std::mutex> lock(g_mx);
  g_files_coming.swap(coming);
  g_files_offered.swap(offered);
}
void files_step(FilesRun& k, Session& s, const Room* room, const std::string& me, uint64_t now, const std::vector<Session::Note>& notes) {
  // In every game of a lobby whose File sync is on, in a room or not: the lobby's own song is everyone's, and what a
  // room needs is there before its match.
  const bool on = g_file_hooks.mine && s.state().file_sync;
  if (!on) {
    // The lobby's music is a player's own song and File sync is off: only its owner's game has the file.
    const std::string& m = s.state().music;
    if (m.size() >= 65 && m[0] == '@' && !s.state().file_sync) {
      if (k.off_song != m) { k.off_song = m; log::line("lobby: files: the lobby's music is a player's own song, and File sync is off: only that player's game plays it"); }
    } else k.off_song.clear();
    if (k.on) { k.node.stop(); k.link.stop(); k.on = false; k.owner = false; k.stage = -2; k.generation = ~0ull; k.song.clear(); k.mine.clear(); k.pct = 100; k.told_pct = -1; k.told_to.clear(); k.theirs.clear();
      k.logged_offers.clear(); k.logged_coming.clear(); k.wait_since = k.wait_said = 0; k.no_take_said = false;
      k.pick_told = "-"; k.pick_to.clear(); k.pick_at = 0;
      k.victory_key.clear(); k.victory_to.clear(); k.victory_at = 0;
      { std::lock_guard<std::mutex> lock(g_mx); g_lobby_said.clear(); g_victory_theirs.clear(); }
      { std::lock_guard<std::mutex> lock(g_mx); g_sync_pct.clear(); }
      files_publish(nullptr, {}); log::line("lobby: files: off (the lobby's File sync is off)"); }
    return;
  }
  k.off_song.clear();
  if (!k.on) { k.on = true; log::line("lobby: files: on in this lobby"); }
  std::vector<std::string> others;
  for (const Player& p : s.state().players) {
    const std::string m = machine_of(p.id);
    if (m != me && std::find(others.begin(), others.end(), m) == others.end()) others.push_back(m);
  }
  const bool owner = room && machine_of(room->owner) == me;
  const bool match = room && room->phase == Phase::Match;
  const int stage = match ? room->setup.stage : -1;
  const std::string& music = s.state().music;
  // The lobby's own song: offered by whichever game has it among its player's songs. That is the player who chose it,
  // who may no longer be the lobby's owner (the lobby passes on when its owner leaves, and the song stays).
  std::string song = music.size() >= 65 && music[0] == '@' ? music.substr(1, 64) : std::string();
  // The lobby's music left to the game: its owner's Lobby list picks (Cosmetics > Audio), and with File sync on that
  // pick is everyone's. The owner's game says which song (note "lobbySong") and offers it; the others play it once it
  // is here (lobby_song_said). Said again when someone joins, and every 10 s for a game that was not listening yet.
  {
    const std::string lobby_owner = machine_of(s.state().owner);
    if (lobby_owner == me) {
      std::string pick;
      if (music.empty()) { std::lock_guard<std::mutex> lock(g_mx); pick = g_lobby_pick; }
      if (song.empty()) song = pick;
      if (pick != k.pick_told || others != k.pick_to || now - k.pick_at >= 10000) {
        if (pick != k.pick_told) log::line(pick.empty() ? "lobby: files: the lobby's music is the game's own" : "lobby: files: the lobby hears this player's Lobby list song (%.8s)", pick.c_str());
        for (const std::string& o : others) s.tell(o, "lobbySong", json{{"hash", pick}});
        k.pick_told = pick; k.pick_to = others; k.pick_at = now;
      }
      std::lock_guard<std::mutex> lock(g_mx);
      g_lobby_said.clear();
    } else {
      k.pick_told = "-";
      if (lobby_owner != k.said_by) { k.said_by = lobby_owner; std::lock_guard<std::mutex> lock(g_mx); g_lobby_said.clear(); }   // (the lobby passed on)
      for (const Session::Note& n : notes) {
        if (n.op != "lobbySong" || n.from != lobby_owner || !n.d.is_object()) continue;
        const auto h = n.d.find("hash");
        if (h == n.d.end() || !h->is_string()) continue;
        std::string hash = h->get<std::string>();
        Sha256::Digest dg;
        if (!hash.empty() && !Sha256::from_hex(hash, dg)) continue;
        std::lock_guard<std::mutex> lock(g_mx);
        if (hash != g_lobby_said) log::line(hash.empty() ? "lobby: files: the lobby's owner plays the game's own music" : "lobby: files: the lobby's owner plays a song of theirs (%.8s)", hash.c_str());
        g_lobby_said = std::move(hash);
      }
      if (!music.empty()) { std::lock_guard<std::mutex> lock(g_mx); g_lobby_said.clear(); }
    }
  }
  const uint64_t generation = g_file_hooks.generation ? g_file_hooks.generation() : 0;
  // The victory songs of this PC's players (their profiles'): offered to the lobby, and each player's named to the
  // other games (note "victory"), so the song is there by the time a room's select has been sat at. Told again when
  // it changes, when someone joins, and every 10 s. What the others name is kept by player; a match's players by port.
  std::vector<files::cache::Own> victory_files;
  bool victory_changed = false;
  {
    json mine = json::object();
    std::string key;
    {
      std::lock_guard<std::mutex> lock(g_mx);
      for (int n = 0; n <= kGuestsMax + 1; ++n) {
        if (n == 1 || g_victory_mine[n].hash.empty()) continue;
        const std::string id = n ? guest_id(me, n) : me;
        if (!s.state().player(id)) continue;   // (a guest who is not in the lobby)
        mine[id] = g_victory_mine[n].hash;
        key += id + "=" + g_victory_mine[n].hash + ";";
        victory_files.push_back({g_victory_mine[n].path, (uint8_t)files::kSong});
      }
      if (room && room->phase == Phase::Match) {
        g_victory_ports.clear();
        for (const Seat& seat : room->setup.seats) g_victory_ports.push_back(seat.kind == SeatKind::Human ? seat.player : std::string());
      }
      for (auto it = g_victory_theirs.begin(); it != g_victory_theirs.end();)
        if (std::find(others.begin(), others.end(), machine_of(it->first)) == others.end()) it = g_victory_theirs.erase(it); else ++it;
    }
    victory_changed = key != k.victory_key;
    if (victory_changed || others != k.victory_to || now - k.victory_at >= 10000) {
      if (victory_changed) log::line("lobby: files: %zu victory song(s) of this PC's players named to the lobby", mine.size());
      if (!(key.empty() && k.victory_key.empty()))   // (nothing to say, and nothing to take back)
        for (const std::string& o : others) s.tell(o, "victory", json{{"songs", mine}});
      if (key.empty()) k.victory_key.clear();
      k.victory_to = others; k.victory_at = now;
    }
    for (const Session::Note& n : notes) {
      if (n.op != "victory" || std::find(others.begin(), others.end(), n.from) == others.end() || !n.d.is_object()) continue;
      const auto songs = n.d.find("songs");
      if (songs == n.d.end() || !songs->is_object() || songs->size() > (size_t)kGuestsMax + 1) continue;
      std::lock_guard<std::mutex> lock(g_mx);
      for (auto it = g_victory_theirs.begin(); it != g_victory_theirs.end();) if (machine_of(it->first) == n.from) it = g_victory_theirs.erase(it); else ++it;
      for (auto it = songs->begin(); it != songs->end(); ++it) {
        Sha256::Digest dg;
        if (machine_of(it.key()) != n.from || !it.value().is_string() || !Sha256::from_hex(it.value().get<std::string>(), dg)) continue;
        g_victory_theirs[it.key()] = it.value().get<std::string>();
      }
    }
    if (!key.empty() || victory_changed) k.victory_key = key;
  }
  if (owner != k.owner || stage != k.stage || generation != k.generation || song != k.song || victory_changed) {
    k.owner = owner; k.stage = stage; k.generation = generation; k.song = song;
    std::vector<files::cache::Own> own = victory_files;
    for (const FileOwn& f : g_file_hooks.mine(owner, stage, song)) own.push_back({f.path, f.kind});
    k.mine = files::cache::offer(own);   // (hashes each file once: a moment for a large one, on this thread)
    if (!k.mine.empty()) log::line("lobby: files: %zu of this PC's on offer to the lobby", k.mine.size());
  }
  // This PC plays the room's match: it sends and takes nothing meanwhile.
  bool quiet = false;
  if (match) { const std::vector<std::string> pcs = match_machines(room->setup); quiet = std::find(pcs.begin(), pcs.end(), me) != pcs.end(); }
  const uint32_t take = !g_skin_hooks.want || g_skin_hooks.want() ? 1u << files::kSong : 0;   // "Other skins: Only mine" takes no files either
  const files::Tell tell = [&](const std::string& to, const char* op, const json& d) { s.tell(to, op, d); };
  k.link.step(me, others, k.node.links(), now, notes, tell);
  k.node.step(others, k.mine, take, quiet, now, notes, k.link.take(), tell,
              [&](const std::string& to, const std::vector<uint8_t>& b) { return k.link.send(to, b); }, files::cache::store());
  k.link.flush();
  files_publish(&k, others);
  // The log tells each stage of a file's way, so one run shows where it stopped.
  {
    const files::Store store = files::cache::store();
    for (const std::string& o : others) {
      const size_t n = k.node.offered(o).size();
      const auto was = k.logged_offers.find(o);
      if (was == k.logged_offers.end() ? n != 0 : was->second != n) log::line("lobby: files: a game of the lobby offers %zu", n);
      k.logged_offers[o] = n;
    }
    for (auto it = k.logged_offers.begin(); it != k.logged_offers.end();) if (std::find(others.begin(), others.end(), it->first) == others.end()) it = k.logged_offers.erase(it); else ++it;
    if (take == 0 && !k.no_take_said) { k.no_take_said = true; log::line("lobby: files: none taken on this PC (Other skins is Only mine)"); }
    if (take != 0) k.no_take_said = false;
    std::vector<std::string> now_coming;
    bool linked = false, started = false;
    for (const files::Coming& c : k.node.coming()) {
      now_coming.push_back(c.file.hash);
      started = started || c.have > 0;
      if (std::find(k.logged_coming.begin(), k.logged_coming.end(), c.file.hash) == k.logged_coming.end())
        log::line("lobby: files: fetching %.8s (%u bytes, %d game(s) have it)", c.file.hash.c_str(), c.file.size, c.sources);
    }
    for (const std::string& h : k.logged_coming)
      if (std::find(now_coming.begin(), now_coming.end(), h) == now_coming.end())
        log::line(store.have(h) ? "lobby: files: %.8s is here" : "lobby: files: %.8s was dropped (refused by this PC's check, or no longer offered)", h.c_str());
    k.logged_coming.swap(now_coming);
    for (const std::string& o : k.node.links()) linked = linked || k.link.connected(o);
    // Something is wanted and no game that has it is connected: said after 10 s, then every 30 s.
    if (k.logged_coming.empty() || linked || started || quiet) { k.wait_since = 0; k.wait_said = 0; }
    else {
      if (!k.wait_since) k.wait_since = now;
      if (now - k.wait_since >= 10000 && (!k.wait_said || now - k.wait_said >= 30000)) {
        k.wait_said = now;
        const std::string why = k.link.trouble();
        log::line("lobby: files: no direct connection to a game that has them after %llu s%s%s", (unsigned long long)((now - k.wait_since) / 1000),
                  why.empty() ? "" : ": ", why.c_str());
      }
    }
  }
  // How far this PC is: of everything the others offer that it takes, what is here (whole files, and the pieces of
  // those coming). The room is told when it changes, twice a second at most; the others' come the same way.
  {
    uint64_t total = 0, have = 0;
    std::vector<std::string> seen;
    const files::Store store = files::cache::store();
    const std::vector<files::Coming> coming = k.node.coming();
    for (const std::string& o : others)
      for (const files::Offer& f : k.node.offered(o)) {
        if (!(take >> f.kind & 1) || std::find(seen.begin(), seen.end(), f.hash) != seen.end()) continue;
        seen.push_back(f.hash);
        total += f.size;
        if (store.have(f.hash)) { have += f.size; continue; }
        for (const files::Coming& c : coming) if (c.file.hash == f.hash) have += c.have;
      }
    k.pct = total == 0 || have >= total ? 100 : (int)(have * 100 / total);
    for (const Session::Note& n : notes) {
      if (n.op != "fileAt" || std::find(others.begin(), others.end(), n.from) == others.end() || !n.d.is_object()) continue;
      const auto p = n.d.find("pct");
      if (p == n.d.end() || !p->is_number_integer()) continue;
      const int64_t v = p->get<int64_t>();
      if (v >= 100 || v < 0) k.theirs.erase(n.from); else k.theirs[n.from] = (int)v;
    }
    for (auto it = k.theirs.begin(); it != k.theirs.end();) if (std::find(others.begin(), others.end(), it->first) == others.end()) it = k.theirs.erase(it); else ++it;
    if ((k.pct != k.told_pct && now - k.told_at >= 500) || (others != k.told_to && (k.pct < 100 || k.told_pct < 100))) {
      if (k.pct < 100 || (k.told_pct >= 0 && k.told_pct < 100)) for (const std::string& o : others) s.tell(o, "fileAt", json{{"pct", k.pct}});
      k.told_pct = k.pct; k.told_at = now; k.told_to = others;
    }
    std::map<std::string, int> all = k.theirs;
    if (k.pct < 100) all[""] = k.pct;
    std::lock_guard<std::mutex> lock(g_mx);
    g_sync_pct.swap(all);
  }
}

// The song a File sync room plays: the owner's game tells the room's other games, they hand it to the hook.
void song_step(Session& s, const Room* room, const std::string& me, const std::vector<Session::Note>& notes) {
  std::vector<SongNote> out;
  {
    std::lock_guard<std::mutex> lock(g_mx);
    out.swap(g_songs_out);
  }
  const bool on = room && s.state().file_sync;
  const std::string owner = on ? machine_of(room->owner) : std::string();
  if (on && owner == me && !out.empty()) {
    std::vector<std::string> others;
    for (const Player& p : s.state().players) {
      const std::string m = machine_of(p.id);
      if (p.room == room->id && m != me && std::find(others.begin(), others.end(), m) == others.end()) others.push_back(m);
    }
    const SongNote& n = out.back();   // (several in one frame: the last is the stage being loaded)
    for (const std::string& o : others) s.tell(o, "song", json{{"stage", n.stage}, {"held", n.held}, {"kind", n.kind}, {"hash", n.hash}, {"name", n.name}});
  }
  if (!on || owner == me || !g_song_hook) return;
  for (const Session::Note& n : notes) {
    if (n.op != "song" || n.from != owner || !n.d.is_object()) continue;
    const json& d = n.d;
    if (!d.count("stage") || !d["stage"].is_number_integer() || !d.count("kind") || !d["kind"].is_number_integer()) continue;
    const int64_t stage = d["stage"].get<int64_t>(), kind = d["kind"].get<int64_t>();
    const bool held = d.count("held") && d["held"].is_boolean() && d["held"].get<bool>();
    std::string hash = d.count("hash") && d["hash"].is_string() ? d["hash"].get<std::string>() : std::string();
    if (stage < -1 || stage > 1000 || kind < 0 || kind > 3) continue;
    if (kind == 3) { Sha256::Digest dg; if (!Sha256::from_hex(hash, dg)) continue; } else hash.clear();
    // The song's name, for "Song name in a match": text to show only, cut to what a song's name can be.
    std::string name = kind == 3 && d.count("name") && d["name"].is_string() ? d["name"].get<std::string>() : std::string();
    if (name.size() > 64) name.clear();
    g_song_hook((int)stage, held, (int)kind, hash, name);
  }
}

// The room's contest (lobby_service.h Contest): the first of its PCs still in it tells the room's others, at each change
// and every 5 s for who came since; they show it while that match is on.
struct ContestSaid {
  std::string match, told;          // the match it is about; what was told last
  std::vector<std::string> to;
  uint64_t at = 0;
  Contest known;
};
void contest_step(ContestSaid& k, Session& s, const Room* room, const std::string& me, uint64_t now, const std::vector<Session::Note>& notes, View& v) {
  if (!room || room->phase != Phase::Match || room->rules.special != Special::Stadium || room->setup.match_id.empty()) { k = ContestSaid(); return; }
  const std::string& match = room->setup.match_id;
  if (k.match != match) { k = ContestSaid(); k.match = match; }
  std::vector<std::string> in = match_machines(room->setup);
  const auto gone = [&](const std::string& m) {   // out of the lobby, or back at the select
    if (!s.state().player(m)) return true;
    return std::any_of(room->back.begin(), room->back.end(), [&](const std::string& id) { return machine_of(id) == m; });
  };
  for (const Session::Note& n : notes) {
    if (n.op != "contest" || !n.d.is_object() || std::find(in.begin(), in.end(), n.from) == in.end()) continue;
    const auto id = n.d.find("match");
    Contest c;
    if (id != n.d.end() && id->is_string() && *id == match && contest_from(n.d, c)) k.known = c;
  }
  in.erase(std::remove_if(in.begin(), in.end(), gone), in.end());
  if (!in.empty() && in.front() == me) {
    Contest c;
    { std::lock_guard<std::mutex> lock(g_mx); c = g_contest_mine; }
    if (c.on) {
      std::vector<std::string> others;
      for (const Player& p : s.state().players) {
        const std::string m = machine_of(p.id);
        if (p.room == room->id && std::find(in.begin(), in.end(), m) == in.end() && std::find(others.begin(), others.end(), m) == others.end()) others.push_back(m);
      }
      json d = contest_json(c);
      d["room"] = room->id;
      d["match"] = match;
      const std::string text = d.dump();
      if (text != k.told || others != k.to || now - k.at >= 5000) {
        for (const std::string& o : others) s.tell(o, "contest", d);
        k.told = text; k.to = others; k.at = now;
      }
    }
  }
  v.contest = k.known;
  for (size_t i = 0; i < 4 && i < room->setup.seats.size(); ++i)
    if (const Player* p = s.state().player(room->setup.seats[i].player)) { v.contest.row[i].name = p->name; v.contest.row[i].color = p->color; }
}

// auto_room: the environment's test lobbies (MELEE_LOBBY): the creator makes a room, everyone else joins the
// first one. settings: a created lobby's, sent as its first request.
void run(uint64_t run_id, std::shared_ptr<std::atomic<bool>> stop, bool create, std::string code, std::string name,
         int seats, bool auto_room, std::shared_ptr<Settings> settings, bool own_code) {
  MenuStatus menu;
  menu.state = MenuState::Opening;
  menu.code = code;
  auto stopped = [&](const std::string& why) {
    log::line("lobby: stopped: %s", why.c_str());
    menu.state = MenuState::Stopped;
    menu.message = why;
    set_menu(run_id, menu);
  };
  log::line("lobby: %s lobby %s (a YouGame room of %d seats)", create ? "creating" : "joining", code.c_str(), seats);
  yg::Opened o = yg::open_room(code, seats, stop.get());
  if (stop->load()) { if (o.transport) o.transport->leave(); log::line("lobby: left"); return; }
  if (!o.transport) { stopped(o.error.empty() ? "YouGame did not open the lobby's room" : o.error); return; }
  std::random_device rd;
  auto random = [&rd] { return (uint32_t)rd(); };
  const std::string me = name.empty() ? std::string("Player") : name;
  std::unique_ptr<Session> s;
  if (create && own_code) {
    const auto asked = std::chrono::steady_clock::now();
    s = Session::join_or_create(*o.transport, code, me, 16, random, o.others, [&]() -> int64_t {
      std::this_thread::sleep_for(std::chrono::milliseconds(16));
      if (stop->load()) return -1;
      return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - asked).count();
    }, &create);
    if (!create && s->error().empty()) log::line("lobby: your lobby is up already: joined it");
  } else {
    s = create ? Session::create(*o.transport, code, me, 16, random) : Session::join(*o.transport, me, random);
  }
  if (create) log::line("lobby: code %s", code.c_str());
  if (create && settings) s->send("lobbySettings", settings_json(*settings));
  if (create && settings && settings->tour) s->send("tourSettings", tour_choice_json(*settings->tour));
  const auto t0 = std::chrono::steady_clock::now();
  auto ms = [&] { return (uint64_t)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count(); };
  uint64_t seen_rev = 0;
  std::shared_ptr<const TourView> tour_kept;
  bool asked_room = false, was_owner = s->owner();
  Link link;
  Off off;
  Relays relays;
  bool relaying = false;
  std::map<std::string, uint64_t> asked_no;
  PhillipStep phillip;
  int sent_cx = 0x7FFFFFFF, sent_cy = 0x7FFFFFFF;   // the shared striking cursor as this game last sent it
  uint64_t sent_c_at = 0;
  std::string practice_sent;   // practising: what was last sent, and when (again after 10 s if the lobby hasn't it: rejoined)
  uint64_t practice_at = 0;
  SkinsRun skins_of;
  FilesRun files_of_room;
  std::string picks_owner;        // the lobby's owner the picks were last told to
  ContestSaid contest_said;
  std::vector<json> queue_line;   // "ironLine" to send once the state is no longer looked at
  std::optional<SeenLobby> seen;   // what the history hook was last given
  uint64_t idle_at = 0;   // the idle mark: when it last asked for a status (once every 2 s at most)
  for (;;) {
    if (stop->load()) { log::line("lobby: left"); break; }
    s->pump(ms() + 1);
    if (!s->error().empty()) { stopped(s->error()); break; }
    if (!create && !s->has_state() && ms() > kJoinAnswerMs) { stopped("No lobby with code " + code + " answered"); break; }
    if (s->owner() != was_owner) { was_owner = s->owner(); if (was_owner) log::line("lobby: took the lobby over"); }
    Refusal r;
    while (s->take_refusal(r)) {
      log::line("lobby: request %u refused: %s", r.req, r.why.c_str());
      std::lock_guard<std::mutex> lock(g_mx);
      if (run_id == g_run) { g_refused = r.why; ++g_refused_n; }
      for (int n = 2; n <= kGuestsMax + 1; ++n)
        if (g_guest_adding[n] && g_guest_req[n] == r.req) { g_guest_adding[n] = false; g_guest_ctrl[n] = -1; }
    }
    std::vector<Session::Note> notes;
    {
      Session::Note note;
      while (s->take_note(note)) notes.push_back(std::move(note));
    }
    if (s->has_state()) {
      const Lobby& l = s->state();
      const Player* p = l.player(s->me());
      for (const Session::Note& n : notes) {
        if (n.op != "chat" || !l.chat || !n.d.count("text") || !n.d["text"].is_string()) continue;
        const Player* from = l.player(n.from);
        if (!from) continue;   // only the lobby's own players
        std::lock_guard<std::mutex> lock(g_mx);
        if (run_id == g_run) add_chat(from->name, n.d["text"].get<std::string>());
      }
      if (p && g_seen_hook && (!seen || seen->name != l.name)) {
        if (!seen) {
          seen.emplace();
          seen->code = code;
          if (const Player* o = l.player(l.owner); o && l.owner != s->me()) { seen->owner = o->name; seen->owner_user = o->user; seen->character = o->character; seen->costume = o->costume; }
        }
        seen->name = l.name;
        if (!seen->owner.empty()) g_seen_hook(*seen);
      }
      {
        std::vector<std::string> told;
        {
          std::lock_guard<std::mutex> lock(g_mx);
          told.swap(g_friends_out);
        }
        for (const std::string& id : told) if (l.player(id) && id != s->me()) s->tell(id, "friend");
        for (const Session::Note& n : notes) if (n.op == "friend" && l.player(n.from) && g_friend_hook) g_friend_hook();
      }
      if (auto_room && p && p->room < 0 && !asked_room) {
        if (create && l.rooms.empty()) {
          Rules rules;
          rules.mode = Mode::Stock; rules.stocks = 4; rules.time_minutes = 8;
          s->send("createRoom", {{"name", "Room 1"}, {"rules", rules_json(rules)}});
          asked_room = true;
        } else if (!l.rooms.empty()) {
          s->send("joinRoom", {{"room", l.rooms.front().id}});
          asked_room = true;
        }
      }
      if (p && p->room >= 0) asked_room = false;
      // The idle mark (set_idle_clock): Away after kAwaySeconds without a touch while free; a touch brings the
      // game's own status back. The owner's state says what the status is now.
      if (p && g_idle_clock && ms() - idle_at >= 2000) {
        const IdleStep step = idle_step(g_idle_clock(), p->status);
        if (step != IdleStep::None) {
          Status back;
          int adjusts;
          {
            std::lock_guard<std::mutex> lock(g_mx);
            adjusts = g_game_adjusts;
            back = g_game_status == Status::Away ? Status::Here : g_game_status;
          }
          s->send("status", status_fields(step == IdleStep::Away ? Status::Away : back, adjusts));
          idle_at = ms();
          log::line("lobby: %s", step == IdleStep::Away ? "away (no controller touched)" : "back");
        }
      }
      if (p) {
        std::string want;
        {
          std::lock_guard<std::mutex> lock(g_mx);
          want = g_practice;
        }
        if (p->practice != want && (want != practice_sent || ms() - practice_at >= 10000)) {
          json f = status_fields(p->status, p->adjusts);
          f["practice"] = want;
          s->send("status", f);
          practice_sent = want;
          practice_at = ms();
        }
      }
      View v = view_of(l, s->me());
      const Room* room = v.in_room ? l.room(v.room) : nullptr;
      {
        // The lines being picked: under the lock, as the select's presses change them; sent after it.
        std::vector<std::pair<std::string, json>> to_owner, to_mates;
        {
          std::lock_guard<std::mutex> lock(g_mx);
          if (run_id == g_run) {
            g_picks.follow(room, s->me(), l.owner != picks_owner);
            picks_owner = l.owner;
            for (const Session::Note& n : notes) if (n.op == "ironPicks") g_picks.got(room, s->me(), n.from, n.d);
            g_picks.step(room, s->me(), ms(), [&](const std::string& as, const json& f) { to_owner.push_back({as, f}); },
                         [&](const std::string& m, const json& f) { to_mates.push_back({m, f}); });
            if (v.iron_on && room->rules.iron_pick) {
              g_picks_room.id = room->id;
              g_picks_room.rules = room->rules;
              g_picks_room.seats = room->seats;
              g_picks_room.match = room->match;
            }
          }
        }
        for (auto& q : to_mates) s->tell(q.first, "ironPicks", std::move(q.second));
        for (auto& q : to_owner) {
          q.second["room"] = room->id;
          if (!q.first.empty()) q.second["as"] = q.first;
          queue_line.push_back(std::move(q.second));
        }
      }
      {
        // This PC's card goes with the lobby once it is in it (and again when it changes: set_card); guests whose
        // player the lobby no longer has (removed, or the lobby taken over) are forgotten.
        std::lock_guard<std::mutex> lock(g_mx);
        g_me = s->me();
        if (p && !g_card_sent) {
          g_card_sent = true;
          json f = card_json(g_cards[0], false);
          if (username_ok(g_username)) f["user"] = g_username;
          g_requests.push_back({"profile", std::move(f)});
        }
        for (int n = 2; n <= kGuestsMax + 1; ++n) {
          const bool there = l.player(guest_id(s->me(), n)) != nullptr;
          if (there) g_guest_adding[n] = false;
          else if (!g_guest_adding[n]) g_guest_ctrl[n] = -1;
        }
        for (int n = 0; n <= kGuestsMax + 1; ++n) {   // on a port they had not: their preferred tag goes on it
          if (n == 1) continue;
          const std::string id = n ? guest_id(s->me(), n) : s->me();
          const Player* q = l.player(id);
          const int at = q && q->room >= 0 ? l.port_of(id) : -1, in = at >= 0 ? q->room : -1;
          if (at >= 0 && (at != g_wear_port[n] || in != g_wear_room[n])) wear_card(n, false);
          g_wear_port[n] = at;
          g_wear_room[n] = in;
        }
        for (PortView& pv : v.port)
          if (pv.local >= 2 && pv.local <= kGuestsMax + 1) pv.controller = g_guest_ctrl[pv.local];
      }
      // The shared striking cursor: the striker's place, from the striking side only; this player's, when it strikes.
      for (const Session::Note& n : notes) {
        if (n.op != "cursor" || !v.in_room || !n.d.count("room") || !n.d["room"].is_number_integer()) continue;
        if (!n.d.count("x") || !n.d["x"].is_number_integer() || !n.d.count("y") || !n.d["y"].is_number_integer()) continue;
        if (n.d["room"].get<int64_t>() != v.room || !cursor_from_striker(l, s->me(), n.from, v.room)) continue;
        const int64_t x = n.d["x"].get<int64_t>(), y = n.d["y"].get<int64_t>();
        if (x < -40000 || x > 40000 || y < -40000 || y > 40000) continue;
        std::lock_guard<std::mutex> lock(g_mx);
        g_cursor_in = {(int)x, (int)y, ms(), true};
      }
      {
        std::lock_guard<std::mutex> lock(g_mx);
        const bool lead = v.strike || v.pick_port >= 0;   // one cursor: the striker's or the picker's
        const bool lead_mine = v.strike ? v.strike_mine : v.pick_mine;
        if (!lead) g_cursor_in.set = false;
        if (lead && !lead_mine && g_cursor_in.set && ms() - g_cursor_in.at < 3000) {
          v.strike_cursor = true;
          v.strike_cx = g_cursor_in.x;
          v.strike_cy = g_cursor_in.y;
        }
      }
      if ((v.strike && v.strike_mine) || v.pick_mine) {
        CursorOut out;
        {
          std::lock_guard<std::mutex> lock(g_mx);
          out = g_cursor_out;
        }
        if (out.set && cursor_due(out.x != sent_cx || out.y != sent_cy, ms(), sent_c_at)) {
          s->tell_all("cursor", {{"room", v.room}, {"x", out.x}, {"y", out.y}});
          sent_cx = out.x;
          sent_cy = out.y;
          sent_c_at = ms();
        }
      }
      off_step(off, link, *s, me, notes);
      link_step(run_id, link, *s, room, me, ms(), notes);
      relaying = relay_step(relays, link, *s, room, ms(), notes);
      phillip_step(phillip, *s, room, ms());
      asked_step(asked_no, *s, room, ms());
      // (this game's id, s->me(): `me` above is the player's name, which no player id or note's sender equals. With the
      // name here no game ever found itself the lobby's or a room's owner, so no song was ever offered: 2026-12-26)
      if (g_skin_hooks.mine) skins_step(skins_of, *s, room, s->me(), ms(), notes);
      files_step(files_of_room, *s, room, s->me(), ms(), notes);
      song_step(*s, room, s->me(), notes);
      contest_step(contest_said, *s, room, s->me(), ms(), notes, v);
      {
        // Watching the room's match (lobby_watch.h): its first PC casts the match's recording to the room's other PCs.
        bool current;
        {
          std::lock_guard<std::mutex> lock(g_mx);
          current = run_id == g_run;
        }
        const bool m = current && room && room->phase == Phase::Match && !room->setup.match_id.empty();
        // (a contest goes on without who left: the next PC casts then)
        std::vector<std::string> pcs = m ? match_machines(room->setup) : std::vector<std::string>();
        pcs.erase(std::remove_if(pcs.begin(), pcs.end(), [&](const std::string& id) { return !l.player(id); }), pcs.end());
        if (current)
          watch::node().step(s->me(), m ? room->setup.match_id : std::string(), pcs, room && room->rules.spectators,
                             ms(), notes, [&](const char* op, const json& d) { s->tell_all(op, d); });
      }
      v.net = link.state;
      v.net_error = link.error;
      if (room && room->phase == Phase::Match) link_view(v, link, relays, room->setup, s->me(), ms());
      v.off_by = off.by;
      v.off_serial = off.serial;
      menu.state = MenuState::Open;
      menu.players = (int)l.players.size();
      menu.in_room = v.in_room;
      std::deque<Request> todo;
      {
        std::lock_guard<std::mutex> lock(g_mx);
        if (run_id != g_run) break;   // left (or another lobby opened): this one only closes now
        // Out of the room without asking to leave it: kicked (the select goes back to the lobby's screen).
        if (g_menu.in_room && !menu.in_room && !g_leaving_room) g_put_out = true;
        if (menu.in_room || !g_menu.in_room) g_leaving_room = false;
        if (menu.in_room) g_put_out = false;
        menu.put_out = g_put_out;
        g_menu = menu;
        g_view = v;
        if (room) g_room_rules = room->rules;
        g_screen = screen_of(l, s->me());
        g_screen.tour = tour_kept = tour_view(l, tour_kept, ms());
        g_screen.now = ms();
        for (GroupMember& gm : g_screen.group)
          if (gm.local >= 2 && gm.local <= kGuestsMax + 1) gm.controller = g_guest_ctrl[gm.local];
        for (GroupJoinView::Pick& pk : g_screen.join.picks)
          if (pk.local >= 2 && pk.local <= kGuestsMax + 1) pk.controller = g_guest_ctrl[pk.local];
        todo.swap(g_requests);
      }
      const int in_room = room ? room->id : -1;
      for (json& q : queue_line) if (q["room"] == in_room) s->send("ironLine", std::move(q));   // (the state may change under `room`)
      queue_line.clear();
      for (Request& q : todo) {
        if (q.op == "!chat") {
          if (!l.chat) continue;
          s->tell_all("chat", q.fields);
          const Player* self = l.player(s->me());
          const std::string text = q.fields.value("text", std::string());
          std::lock_guard<std::mutex> lock(g_mx);
          if (run_id == g_run) add_chat(self ? self->name : me, text);
          continue;
        }
        const int guest_n = q.op == "addGuest" ? q.fields.value("n", 0) : 0;
        const uint32_t req = s->send(q.op.c_str(), std::move(q.fields));
        if (guest_n >= 2 && guest_n <= kGuestsMax + 1) {
          std::lock_guard<std::mutex> lock(g_mx);
          g_guest_req[guest_n] = req;
        }
      }
      if (l.rev != seen_rev) {
        seen_rev = l.rev;
        log::line("lobby: rev %llu: %s, port %d, phase %d%s%s", (unsigned long long)l.rev, v.in_room ? "in a room" : "not in a room",
                  v.local_port + 1, v.phase, v.blocker.empty() ? "" : ", start blocked: ", v.blocker.c_str());
      }
    }
    // (a relayed match's packets wait here: looked at four times a frame while one runs)
    std::this_thread::sleep_for(std::chrono::milliseconds(relaying ? 4 : 16));
  }
  if (g_skin_hooks.got) skins_of.node.stop(g_skin_hooks.got);
  g_skins_coming = false;
  files_of_room.node.stop();
  files_of_room.link.stop();
  { std::lock_guard<std::mutex> lock(g_mx); g_sync_pct.clear(); }
  files_publish(nullptr, {});
  {
    std::lock_guard<std::mutex> lock(g_mx);
    if (run_id == g_run) {
      g_view = View();
      g_requests.clear();
      g_have_match = false;
      if (g_menu.state != MenuState::Stopped) g_open = false;   // a stopped lobby keeps its message for the menu
      watch::node().stop();
    }
  }
  o.transport->leave();
}

}  // namespace

namespace {
bool start_lobby(const std::string& what, const std::string& name, int seats, const Settings* settings, bool auto_room,
                 const std::string& own) {
  const bool create = what == "create";
  const bool own_code = create && !own.empty();
  const std::string code = own_code ? yg::typed_code(own) : create ? yg::new_code() : yg::typed_code(what);
  if (code.empty()) { log::line("lobby: \"%s\" is neither \"create\" nor a lobby code", what.c_str()); return false; }
  std::shared_ptr<std::atomic<bool>> stop = std::make_shared<std::atomic<bool>>(false);
  uint64_t id;
  {
    std::lock_guard<std::mutex> lock(g_mx);
    if (g_open && g_menu.state != MenuState::Stopped) return false;
    id = ++g_run;
    g_open = true;
    g_stop = stop;
    g_menu = MenuStatus();
    g_leaving_room = g_put_out = false;
    g_menu.state = MenuState::Opening;
    g_menu.code = code;
    g_view = View();
    g_requests.clear();
    g_have_match = false;
    g_screen = Screen();
    g_chat.clear();
    g_refused.clear();
    g_go_select = false;
    g_card_sent = false;
    for (int& w : g_wear_port) w = -1;
    for (int n = 0; n <= kGuestsMax + 1; ++n) { g_guest_ctrl[n] = -1; g_guest_adding[n] = false; }
  }
  std::shared_ptr<Settings> st = create && settings ? std::make_shared<Settings>(*settings) : nullptr;
  std::thread(run, id, stop, create, code, name, std::max(2, std::min(64, seats)), auto_room, st, own_code).detach();
  return true;
}
}  // namespace

bool start(const std::string& what, const std::string& name, int seats, const Settings* settings, const std::string& own_code) {
  return start_lobby(what, name, seats, settings, false, own_code);
}

void leave() {
  std::lock_guard<std::mutex> lock(g_mx);
  if (!g_open) return;
  if (g_stop) g_stop->store(true);
  g_stop.reset();
  ++g_run;
  g_open = false;
  g_menu = MenuStatus();
  g_view = View();
  g_requests.clear();
  g_have_match = false;
  g_screen = Screen();
  g_chat.clear();
  g_refused.clear();
  g_go_select = false;
  g_card_sent = false;
  for (int& w : g_wear_port) w = -1;
  for (int n = 0; n <= kGuestsMax + 1; ++n) { g_guest_ctrl[n] = -1; g_guest_adding[n] = false; }
}

MenuStatus menu_status() {
  std::lock_guard<std::mutex> lock(g_mx);
  return g_open ? g_menu : MenuStatus();
}

void start_from_environment(const std::string& name) {
  const char* what = std::getenv("MELEE_LOBBY");
  if (!what || !*what) return;
  int seats = 4;
  if (const char* n = std::getenv("MELEE_LOBBY_SEATS")) seats = std::atoi(n);
  start_lobby(what, name, seats, nullptr, true, {});
}

Screen screen() {
  std::lock_guard<std::mutex> lock(g_mx);
  if (!g_open) return Screen();
  Screen s = g_menu.state == MenuState::Open ? g_screen : Screen();
  s.state = g_menu.state;
  if (s.code.empty()) s.code = g_menu.code;
  s.message = g_menu.message;
  s.chat.assign(g_chat.begin(), g_chat.end());
  s.refused = g_refused;
  s.refused_n = g_refused_n;
  return s;
}

Rules rules_of(const NewRoomRules& chosen) {
  Rules rules;
  rules.mode = Mode::Stock; rules.stocks = 4; rules.time_minutes = 8;
  // The New room window's choices, each kept to what the lobby accepts (rules_valid); out of range: the default.
  if (chosen.special >= 0 && chosen.special < kSpecials) rules.special = (Special)chosen.special;
  if (chosen.mode >= 0 && chosen.mode <= 3) rules.mode = (Mode)chosen.mode;
  if (chosen.stocks >= 1 && chosen.stocks <= 99) rules.stocks = chosen.stocks;
  if (chosen.goals >= 1 && chosen.goals <= 99) rules.goals = chosen.goals;
  if (chosen.hold >= 1 && chosen.hold <= 99) rules.hold = chosen.hold;
  if (chosen.minutes >= 0 && chosen.minutes <= 99) rules.time_minutes = chosen.minutes;
  rules.teams = chosen.teams;
  if (chosen.ports >= 2 && chosen.ports <= kPortsMax) rules.ports = chosen.ports;
  if (chosen.stage_select >= 0 && chosen.stage_select <= 5) rules.stage_select = chosen.stage_select;
  if (chosen.set >= 0 && chosen.set <= (int)SetLength::FirstTo10) rules.set = (SetLength)chosen.set;
  if (chosen.handicap >= 0 && chosen.handicap <= 2) rules.handicap = (Handicap)chosen.handicap;
  if (chosen.damage_tenths >= 5 && chosen.damage_tenths <= 20) rules.damage_ratio_tenths = chosen.damage_tenths;
  rules.random_stages.clear();
  for (int s : chosen.random_stages)
    if (s >= 0 && s <= 63 && std::find(rules.random_stages.begin(), rules.random_stages.end(), s) == rules.random_stages.end())
      rules.random_stages.push_back(s);
  rules.skip_results = chosen.skip_results;
  rules.ports_by = chosen.ports_by == 1 ? Editors::Anyone : Editors::Owner;
  if (chosen.rotation >= 0 && chosen.rotation <= (int)Rotation::OwnerStays) rules.rotation = (Rotation)chosen.rotation;
  if (chosen.rotation_wins >= 2 && chosen.rotation_wins <= 9) rules.rotation_wins = chosen.rotation_wins;
  rules.stage_choice = chosen.stage_choice == 1 ? StageChoice::Strike : StageChoice::Pick;
  if (chosen.first_strike >= 0 && chosen.first_strike <= 2) rules.first_strike = (FirstStrike)chosen.first_strike;
  rules.spectators = chosen.spectators;
  rules.joining = chosen.joining;
  rules.set_ps_starter = chosen.set_ps_starter;
  if (chosen.runback >= 0 && chosen.runback <= 2) rules.runback = (Runback)chosen.runback;
  return rules;
}
void create_room(int port, const NewRoomRules& chosen) {
  const Rules rules = rules_of(chosen);
  std::string name;
  {
    std::lock_guard<std::mutex> lock(g_mx);
    for (int n = 1; n <= kRoomsMax + 1 && name.empty(); ++n) {   // "Room N": the first number no room has
      const std::string candidate = "Room " + std::to_string(n);
      bool used = false;
      for (const ScreenRoom& r : g_screen.rooms) used = used || r.name == candidate;
      if (!used) name = candidate;
    }
  }
  if (chosen.name.find_first_not_of(' ') != std::string::npos) name = chosen.name;   // the New room window's name
  json f = {{"name", name}, {"rules", rules_json(rules)}};
  if (port >= 0) f["port"] = port;
  queue_lobby("createRoom", std::move(f));
}
void join_room(int room, int port) {
  json f = {{"room", room}};
  if (port >= 0) f["port"] = port;
  if (port == -2) f["watch"] = true;   // spectating: in the room without a port
  queue_lobby("joinRoom", std::move(f));
}
void get_in_line(bool on) { queue_lobby("line", {{"on", on}}); }
void kick(const std::string& player) { queue_lobby("kick", {{"player", player}}); }
void port_action(int port, int action) {
  std::string id;
  {
    std::lock_guard<std::mutex> lock(g_mx);
    if (port >= 0 && port < (int)g_view.port.size()) id = g_view.port[(size_t)port].id;
  }
  if (id.empty()) return;
  if (action == 0) kick(id);
  else if (action == 1) queue_lobby("promote", {{"player", id}});
}
void leave_room() {
  {
    std::lock_guard<std::mutex> lock(g_mx);
    g_leaving_room = g_menu.in_room;
    g_put_out = false;
    g_menu.put_out = false;
  }
  queue_lobby("leaveRoom", json::object());
}
void lobby_settings(const Settings& st) {
  queue_lobby("lobbySettings", settings_json(st));
  if (st.tour) queue_lobby("tourSettings", tour_choice_json(*st.tour));
}
void tour_settings(const TourChoice& c) { queue_lobby("tourSettings", tour_choice_json(c)); }
void tour(const char* op) { queue_lobby(op, json::object()); }
void tour_who(const char* op, const std::string& who) { queue_lobby(op, {{"who", who}}); }
void tour_enter(const std::string& who, bool on) { queue_lobby("tourEnter", {{"who", who}, {"on", on}}); }
void tour_move(const std::string& who, int to) { queue_lobby("tourMove", {{"who", who}, {"to", to}}); }
void tour_phillip(const std::string& who, const std::string& preset, int character, int costume, int how_many) {
  json f = {{"preset", preset}, {"char", character}, {"costume", costume}};
  if (who.empty()) f["n"] = how_many; else f["who"] = who;
  queue_lobby("tourPhillip", std::move(f));
}
void tour_stand(int match, bool on, const std::string& as) {
  json f = {{"match", match}, {"on", on}};
  if (is_guest(as)) f["as"] = as;   // a guest of this PC
  queue_lobby("tourStand", std::move(f));
}
void tour_result(int match, int side) { queue_lobby("tourResult", {{"match", match}, {"side", side}}); }
void tour_undo(int match) { queue_lobby("tourUndo", {{"match", match}}); }
void say(const std::string& text) { queue_lobby("!chat", {{"text", text.substr(0, kChatMax)}}); }

void enter_select() {
  std::lock_guard<std::mutex> lock(g_mx);
  if (g_open) g_go_select = true;
}
bool take_go_select() {
  std::lock_guard<std::mutex> lock(g_mx);
  const bool go = g_go_select;
  g_go_select = false;
  return go;
}

bool take_match(MatchStart& out) {
  std::lock_guard<std::mutex> lock(g_mx);
  if (!g_have_match) return false;
  out = std::move(g_match);
  g_have_match = false;
  return true;
}

View view() {
  std::lock_guard<std::mutex> lock(g_mx);
  View v = g_view;
  if (v.iron_on && v.rules.iron_pick) {   // with the lines this PC may see, as they are this moment
    v.iron_known = g_picks.show(g_picks_room, g_me, &v.iron);
  }
  return v;
}

void name_tag(int port, const std::string& bytes) {
  static const char* const hexd = "0123456789abcdef";
  std::string hex;
  for (size_t k = 0; k < bytes.size() && k < 16; ++k) {
    hex += hexd[(unsigned char)bytes[k] >> 4];
    hex += hexd[(unsigned char)bytes[k] & 15];
  }
  queue_port("tag", port, {{"port", port}, {"tag", hex}});
}

void pick(int port, int character, int costume, int team, int handicap) {
  queue_port("pick", port, {{"port", port}, {"char", character}, {"costume", costume}, {"team", team}, {"handicap", handicap}});
}

void seat(int port, const std::string& action, int cpu_level) {
  json f = {{"port", port}, {"action", action}};
  if (action == "cpu") f["level"] = std::max(1, std::min(9, cpu_level));
  // A guest's own port: on its behalf (its tab, sitting out); "take" of a free port: by whoever's port it was moved
  // from is unknown here, so this PC's own player.
  if (action == "take") queue("seat", std::move(f));
  else queue_port("seat", port, std::move(f));
}

void phillip(int port, const std::string& ai, const std::string& like) {
  if (!phillip_text_ok(ai, like)) return;
  json f = {{"port", port}, {"action", "phillip"}};
  if (!ai.empty()) { f["ai"] = ai; f["like"] = like; }
  queue_port("seat", port, std::move(f));
}

void set_phillip_host(int (*state)(const std::string&, int, int)) { g_phillip_host = state; }

void set_ready(bool on, int port) {
  if (port < 0) { queue("ready", {{"on", on}}); return; }
  queue_port("ready", port, {{"on", on}});
}

// ---- cards, guests, groups ----
void set_card(int local, const Card& c) {
  if (local != 0 && (local < 2 || local > kGuestsMax + 1)) return;
  std::lock_guard<std::mutex> lock(g_mx);
  const Card was = g_cards[local];
  g_cards[local] = c;
  if (g_open && g_wear_port[local] >= 0 && (was.character != c.character || was.costume != c.costume || was.tag != c.tag || was.name != c.name))
    wear_card(local, was.character != c.character || was.costume != c.costume || was.name != c.name);
  if (!g_open || g_menu.state != MenuState::Open) return;   // sent when the lobby opens
  json f = card_json(c, local != 0);
  if (local != 0) {
    if (g_guest_ctrl[local] < 0 || g_me.empty()) return;
    f["as"] = guest_id(g_me, local);
  }
  g_requests.push_back({"profile", std::move(f)});
}

Wear wear(int local) {
  std::lock_guard<std::mutex> lock(g_mx);
  return local == 0 || (local >= 2 && local <= kGuestsMax + 1) ? g_wear[local] : Wear();
}

int add_guest(int controller, const Card& c, int port) {
  std::lock_guard<std::mutex> lock(g_mx);
  if (!g_open || g_menu.state != MenuState::Open || controller < 0 || controller > 3) return 0;
  for (int n = 2; n <= kGuestsMax + 1; ++n) if (g_guest_ctrl[n] == controller) return 0;   // already one
  for (int n = 2; n <= kGuestsMax + 1; ++n) {
    if (g_guest_ctrl[n] >= 0) continue;
    g_guest_ctrl[n] = controller;
    g_guest_adding[n] = true;
    g_cards[n] = c;
    json f = card_json(c, true);
    f["n"] = n;
    if (port >= 0) f["port"] = port;
    g_requests.push_back({"addGuest", std::move(f)});
    return n;
  }
  return 0;
}

void remove_guest(int controller) {
  std::lock_guard<std::mutex> lock(g_mx);
  for (int n = 2; n <= kGuestsMax + 1; ++n) {
    if (g_guest_ctrl[n] != controller) continue;
    g_guest_ctrl[n] = -1;
    g_guest_adding[n] = false;
    if (g_open && !g_me.empty()) g_requests.push_back({"removeGuest", {{"guest", guest_id(g_me, n)}}});
  }
}

int guest_controller(int n) {
  std::lock_guard<std::mutex> lock(g_mx);
  return n >= 2 && n <= kGuestsMax + 1 ? g_guest_ctrl[n] : -1;
}

void set_driver(int controller) {
  std::lock_guard<std::mutex> lock(g_mx);
  g_driver = controller >= 0 && controller < 4 ? controller : -1;
}
int driver() {
  std::lock_guard<std::mutex> lock(g_mx);
  return g_driver;
}
int main_controller(uint8_t on) {
  std::lock_guard<std::mutex> lock(g_mx);
  uint8_t guests = 0;
  for (int n = 2; n <= kGuestsMax + 1; ++n) if (g_guest_ctrl[n] >= 0 && g_guest_ctrl[n] < 4) guests |= (uint8_t)(1u << g_guest_ctrl[n]);
  return online::lobby::main_controller(g_driver, on, guests);
}

bool controller_rumbles(int c) {
  std::lock_guard<std::mutex> lock(g_mx);
  if (!g_open) return true;
  for (int n = 2; n <= kGuestsMax + 1; ++n) if (g_guest_ctrl[n] >= 0 && g_guest_ctrl[n] == c) return g_cards[n].rumble;
  return g_cards[0].rumble;
}

void invite(const std::string& player) { queue_lobby("invite", {{"to", player}}); }
void answer_invite(const std::string& leader, bool yes, int room) {
  if (room > 0) queue_lobby("askAnswer", {{"room", room}, {"yes", yes}});
  else queue_lobby("inviteAnswer", {{"from", leader}, {"yes", yes}});
}

bool event_room(int event, int port, const std::vector<EventCpu>& cpus, const std::vector<EventAsk>& asks) {
  const EventKind* e = event_kind(event);
  if (!e) return false;
  Rules rules;
  rules.mode = Mode::Time;   // (the event sets its own match)
  rules.ports = e->ports;
  rules.event = event;
  rules.spectators = false;
  rules.ports_by = Editors::Anyone;
  json f = {{"name", e->name}, {"rules", rules_json(rules)}, {"port", std::max(0, std::min(e->ports - 1, port))}};
  json c = json::array(), a = json::array(), g = json::array();
  for (const EventCpu& x : cpus) c.push_back({{"port", x.port}, {"level", x.level}, {"char", x.character}, {"costume", x.costume}});
  for (const EventAsk& x : asks) a.push_back({{"to", x.to}, {"port", x.port}});
  std::lock_guard<std::mutex> lock(g_mx);
  if (!g_open || g_menu.state != MenuState::Open) return false;
  for (int n = 2; n <= kGuestsMax + 1; ++n)
    if (g_guest_ctrl[n] >= 0 && !g_me.empty()) g.push_back({{"id", guest_id(g_me, n)}, {"port", g_guest_ctrl[n]}});
  f["cpus"] = c;
  f["asks"] = a;
  f["guests"] = g;
  g_requests.push_back({"createRoom", std::move(f)});
  g_practice.clear();   // in a room's event now, not practising alone
  return true;
}
void ask(const std::string& player, int port) { queue("ask", {{"to", player}, {"port", port}}); }
void unask(int port) { queue("unask", {{"port", port}}); }
void leave_group() { queue_lobby("leaveGroup", json::object()); }
void group_port(int local, int port) {
  json f = {{"port", port}};
  {
    std::lock_guard<std::mutex> lock(g_mx);
    if (local >= 2 && local <= kGuestsMax + 1) {
      if (g_me.empty()) return;
      f["as"] = guest_id(g_me, local);
    }
  }
  queue_lobby("groupPort", std::move(f));
}
void group_cancel() { queue_lobby("groupCancel", json::object()); }
void stage(int id) {
  int port;
  {
    std::lock_guard<std::mutex> lock(g_mx);
    port = g_view.pick_port;
  }
  queue_port("stage", port, {{"stage", id}});   // a guest's pick: on its behalf ("as")
}
// B on the stage select: this PC's player takes back their ready, or its guest when the player isn't playing.
void relay_answer(int say) {
  std::lock_guard<std::mutex> lock(g_mx);
  g_relay_mine = {g_view.match_id, std::clamp(say, 0, 2)};
}
void net_alive(bool on) {
  std::lock_guard<std::mutex> lock(g_mx);
  g_net_alive = on;
}
void link_report(int try_no, uint32_t connected, int pcs) {
  std::lock_guard<std::mutex> lock(g_mx);
  g_link_mine = {try_no, connected, pcs};
}
void match_off() {
  std::string match;
  int port = -1;
  {
    std::lock_guard<std::mutex> lock(g_mx);
    if (!g_open || !g_view.in_room || g_view.phase != (int)Phase::Match || g_view.match_id.empty()) return;
    match = g_view.match_id;
    port = g_view.match_port;
    g_off_asked = true;
  }
  queue_port("matchOff", port, {{"match", match}});
}

void stage_back() {
  int port;
  {
    std::lock_guard<std::mutex> lock(g_mx);
    port = g_view.local_port;
    if (port < 0 && g_view.set_on) port = g_view.set_local_port[0] >= 0 ? g_view.set_local_port[0] : g_view.set_local_port[1];
    for (size_t i = 0; i < g_view.port.size() && port < 0; ++i)
      if (g_view.port[i].local >= 2 && g_view.port[i].kind == (int)SeatKind::Human) port = (int)i;
  }
  queue_port("unstart", port, json::object());
}

void strike_cursor(int x, int y) {
  std::lock_guard<std::mutex> lock(g_mx);
  g_cursor_out.x = x;
  g_cursor_out.y = y;
  g_cursor_out.set = true;
}

bool cursor_from_striker(const Lobby& l, const std::string& me, const std::string& from, int room) {
  const Player* p = l.player(me);
  const Room* r = l.room(room);
  if (!p || !r || p->room != room || from == me || r->phase != Phase::StageSelect) return false;
  if (!r->strike.on)   // Turns, Loser's pick: the picker's cursor
    return r->pick_port >= 0 && r->pick_port < (int)r->seats.size() && machine_of(r->seats[(size_t)r->pick_port].player) == from;
  for (int port : r->strike.sides[r->strike.turn])
    if (port >= 0 && port < (int)r->seats.size() && machine_of(r->seats[(size_t)port].player) == from) return true;
  return false;
}

bool cursor_due(bool moved, uint64_t now_ms, uint64_t last_ms) {
  const uint64_t gap = now_ms - last_ms;
  return moved ? gap >= 100 : gap >= 1000;
}
void strike(int id) {
  int port;
  {
    std::lock_guard<std::mutex> lock(g_mx);
    port = g_view.strike_local_port;
  }
  queue_port("strike", port, {{"stage", id}});   // a guest's strike: on its behalf ("as")
}
void set_step(int index, const std::vector<int>& stages, int port) {
  queue_port("setStep", port, {{"step", index}, {"stages", stages}});   // a guest's seat: on its behalf ("as")
}

void teams(bool on) {
  Rules rules;
  {
    std::lock_guard<std::mutex> lock(g_mx);
    rules = g_room_rules;
  }
  rules.teams = on;
  queue("rules", {{"rules", rules_json(rules)}});
}

void game_mode(int special, bool teams) {
  if (special < 0 || special >= kSpecials) return;
  Rules rules;
  {
    std::lock_guard<std::mutex> lock(g_mx);
    rules = g_room_rules;
  }
  rules.special = (Special)special;
  rules.teams = teams;
  queue("rules", {{"rules", rules_json(rules)}});
}

void ironman(int special, bool teams, bool loser, bool hidden, int count, bool keep_stocks, bool keep_percent, bool pick) {
  if (special < 0 || special >= kSpecials) return;
  Rules rules;
  {
    std::lock_guard<std::mutex> lock(g_mx);
    rules = g_room_rules;
  }
  rules.special = (Special)special;
  rules.teams = teams;
  rules.iron_loser = loser;
  rules.iron_hidden = hidden;
  rules.iron_count = count;
  rules.iron_keep_stocks = keep_stocks;
  rules.iron_keep_percent = keep_percent;
  rules.iron_pick = pick;
  if (!rules_valid(rules, nullptr)) return;
  queue("rules", {{"rules", rules_json(rules)}});
}

void iron_pick(int port, int what, int character) {
  std::lock_guard<std::mutex> lock(g_mx);
  if (!g_open || !g_view.in_room || !g_view.iron_on || port < 0 || port >= (int)g_view.port.size()) return;
  static std::random_device rd;
  g_picks.act(g_view.port[(size_t)port].id, what, character, [] { return (uint32_t)rd(); });   // lobby's thread sends it on
}
void forfeit(int port) { queue_port("forfeit", port, json::object()); }

void vs_rules(int mode, int time_minutes, int stocks, int handicap, int damage_tenths, int stage_select) {
  Rules rules;
  {
    std::lock_guard<std::mutex> lock(g_mx);
    rules = g_room_rules;
  }
  // Smashketball and Soccer (King of the Hill, its seconds): the game shows the goals as a Stock match's stocks (source_host.cpp); the room's own mode
  // and stocks stay as they were for its other game modes.
  // Another mode chosen on that row means nothing here, nor does its time limit.
  if (!goals_mode(rules.special) && !hold_mode(rules.special)) {
    rules.mode = (Mode)mode;
    rules.stocks = stocks;
    rules.time_minutes = time_minutes;
  } else if ((Mode)mode == Mode::Stock) {
    (hold_mode(rules.special) ? rules.hold : rules.goals) = stocks;
    rules.time_minutes = time_minutes;
  }
  rules.handicap = (Handicap)handicap;
  rules.damage_ratio_tenths = damage_tenths;
  rules.stage_select = stage_select;
  if (!rules_valid(rules, nullptr)) return;
  queue("rules", {{"rules", rules_json(rules)}});
}

void random_stages(const std::vector<int>& stages) {
  Rules rules;
  {
    std::lock_guard<std::mutex> lock(g_mx);
    rules = g_room_rules;
  }
  rules.random_stages = stages;
  if (!rules_valid(rules, nullptr)) return;
  queue("rules", {{"rules", rules_json(rules)}});
}

void skip_results(bool on) {
  Rules rules;
  {
    std::lock_guard<std::mutex> lock(g_mx);
    rules = g_room_rules;
  }
  if (rules.skip_results == on) return;
  rules.skip_results = on;
  queue("rules", {{"rules", rules_json(rules)}});
}

void room_rules(const RoomRows& w) {
  Rules rules;
  {
    std::lock_guard<std::mutex> lock(g_mx);
    rules = g_room_rules;
  }
  rules.ports = w.ports;
  rules.editors = (Editors)w.editors;
  rules.ports_by = (Editors)w.ports_by;
  rules.set = (SetLength)w.set;
  rules.rotation = (Rotation)w.rotation;
  rules.rotation_wins = w.rotation_wins;
  rules.stage_choice = rules.stage_select == 5 ? StageChoice::Strike : StageChoice::Pick;   // Stage Selection's Strike
  rules.first_strike = (FirstStrike)w.first_strike;
  rules.spectators = w.spectators;
  rules.joining = w.joining;
  rules.set_ps_starter = w.set_ps;
  rules.runback = (Runback)(w.runback >= 0 && w.runback <= (int)Runback::Off ? w.runback : 0);
  if (!rules_valid(rules, nullptr)) return;
  queue("rules", {{"rules", rules_json(rules)}});
}

void rename_room(const std::string& name) { queue("renameRoom", {{"name", name.substr(0, kNameMax)}}); }

// The game's thread fills it before match_end, which sends it. No stocks: none told.
static std::pair<int, int> g_kept[kPortsMax];
void match_kept(int port, int stocks, int percent) {
  if (port >= 0 && port < kPortsMax) g_kept[port] = {std::clamp(stocks, 0, 99), std::clamp(percent, 0, 999)};
}

void match_end(const std::string& match_id, unsigned winners, bool room_ports, int quit, unsigned last) {
  json f = {{"match", match_id}};
  std::pair<int, int> kept[kPortsMax];
  std::swap(kept, g_kept);
  {
    // The game reports its own slots. Over the network the players played as ports 1..n in the netplay's order
    // (net_ports); on this PC alone the slots are the room's ports.
    std::lock_guard<std::mutex> lock(g_mx);
    if (g_view.net != 0 && !room_ports)
      for (unsigned* mask : {&winners, &last}) {
        unsigned seats = 0;
        const std::vector<int> order = net_ports(g_view.port);
        for (size_t k = 0; k < order.size(); ++k)
          if (*mask & (1u << k)) seats |= 1u << order[k];
        *mask = seats;
      }
    if (quit >= 0 && g_view.net != 0 && !room_ports) {
      const std::vector<int> order = net_ports(g_view.port);
      quit = quit < (int)order.size() ? order[(size_t)quit] : -1;
    }
    if (g_view.net != 0 && !room_ports) {
      const std::vector<int> order = net_ports(g_view.port);
      std::pair<int, int> seats[kPortsMax];
      for (size_t k = 0; k < order.size() && k < (size_t)kPortsMax; ++k) seats[order[k]] = kept[k];
      std::swap(kept, seats);
    }
  }
  if (quit >= 0 && quit < kPortsMax) f["quit"] = quit;
  const auto ports_of = [](unsigned mask) {
    json ports = json::array();
    for (int i = 0; i < kPortsMax; ++i) if (mask & (1u << i)) ports.push_back(i);
    return ports;
  };
  if (winners) f["winners"] = ports_of(winners);
  if (last) f["last"] = ports_of(last);
  if (std::any_of(std::begin(kept), std::end(kept), [](const auto& k) { return k.first > 0; })) {
    json list = json::array();
    for (const auto& k : kept) list.push_back(k.first > 0 ? json{k.first, k.second} : json());
    f["kept"] = list;
  }
  queue("matchEnd", f);
}

void game_status(Status st, int adjusts) {
  std::lock_guard<std::mutex> lock(g_mx);
  g_game_status = st;
  g_game_adjusts = adjusts;
  if (g_view.in_room) g_requests.push_back({"status", status_fields(st, adjusts)});
}

void set_skin_hooks(SkinHooks h) { g_skin_hooks = std::move(h); }
bool skins_coming() { return g_skins_coming.load(); }
void set_file_hooks(FileHooks h) {
  g_file_hooks = std::move(h);
  if (!g_file_hooks.cache.empty()) files::cache::open(g_file_hooks.cache, files::cache::kCapDefault, g_file_hooks.check);
}
std::string file_path(const std::string& hash) { return files::cache::path(hash); }
std::string file_hash(const std::string& path) { return files::cache::hash_of(path); }
int sync_percent(const std::string& machine) {
  std::lock_guard<std::mutex> lock(g_mx);
  const auto it = g_sync_pct.find(machine);
  return it == g_sync_pct.end() ? -1 : it->second;
}
void set_username(const std::string& user) {
  std::lock_guard<std::mutex> lock(g_mx);
  g_username = user;
}
void tell_friend(const std::string& player) {
  std::lock_guard<std::mutex> lock(g_mx);
  if (g_open && g_friends_out.size() < 8) g_friends_out.push_back(player);
}
void set_friend_hook(std::function<void()> told) { g_friend_hook = std::move(told); }
void set_seen_hook(std::function<void(const SeenLobby&)> seen) { g_seen_hook = std::move(seen); }
void set_victory_song(int local, const std::string& hash, const std::string& path) {
  if (local != 0 && (local < 2 || local > kGuestsMax + 1)) return;
  std::lock_guard<std::mutex> lock(g_mx);
  g_victory_mine[local] = hash.size() == 64 && !path.empty() ? VictoryOwn{hash, path} : VictoryOwn{};
}
std::string victory_song_path(int port) {
  std::string id, hash;
  {
    std::lock_guard<std::mutex> lock(g_mx);
    if (port < 0 || port >= (int)g_victory_ports.size() || g_victory_ports[(size_t)port].empty()) return {};
    id = g_victory_ports[(size_t)port];
    if (machine_of(id) == g_me) {   // one of this PC's players: their own file
      for (int n = 0; n <= kGuestsMax + 1; ++n)
        if (n != 1 && id == (n ? guest_id(g_me, n) : g_me)) return g_victory_mine[n].path;
      return {};
    }
    const auto it = g_victory_theirs.find(id);
    if (it == g_victory_theirs.end()) return {};
    hash = it->second;
  }
  return files::cache::path(hash);   // "" until File sync has brought it
}
void tell_contest(const Contest& c) { std::lock_guard<std::mutex> lock(g_mx); g_contest_mine = c; }
json contest_json(const Contest& c) {
  json points = json::array(), chars = json::array(), costumes = json::array(), scores = json::array();
  for (const Contest::Row& r : c.row) { points.push_back(r.points); chars.push_back(r.character); costumes.push_back(r.costume); scores.push_back(r.score); }
  return {{"state", c.state}, {"who", c.who}, {"round", c.round}, {"rounds", c.rounds}, {"tries", c.tries}, {"vote", c.vote}, {"event", c.event},
          {"points", points}, {"chars", chars}, {"costumes", costumes}, {"scores", scores}};
}
bool contest_from(const json& d, Contest& out) {
  const auto number = [](const json& v, int lo, int hi, int& to) {
    if (!v.is_number_integer()) return false;
    const int64_t n = v.get<int64_t>();
    if (n < lo || n > hi) return false;
    to = (int)n;
    return true;
  };
  const auto text = [](const json& v, size_t most, std::string& to) {   // to show only: plain letters, no longer than the game's own
    if (!v.is_string()) return false;
    to = v.get<std::string>();
    return to.size() <= most && std::all_of(to.begin(), to.end(), [](char c) { return c >= 32 && c < 127; });
  };
  const auto has = [&](const char* k, bool list) { const auto it = d.find(k); return it != d.end() && (!list || (it->is_array() && it->size() == 4)); };
  if (!d.is_object()) return false;
  for (const char* k : {"state", "who", "round", "rounds", "tries", "vote", "event"}) if (!has(k, false)) return false;
  for (const char* k : {"points", "chars", "costumes", "scores"}) if (!has(k, true)) return false;
  Contest c;
  if (!number(d["state"], 0, 7, c.state) || !number(d["who"], -1, 3, c.who) || !number(d["round"], 0, 99, c.round) || !number(d["rounds"], 0, 99, c.rounds) ||
      !number(d["tries"], 1, 9, c.tries) || !d["vote"].is_boolean() || !text(d["event"], 31, c.event)) return false;
  c.vote = d["vote"].get<bool>();
  for (size_t i = 0; i < 4; ++i) {
    Contest::Row& r = c.row[i];
    if (!number(d["points"][i], 0, 9999, r.points) || !number(d["chars"][i], -1, 32, r.character) || !number(d["costumes"][i], 0, 255, r.costume) || !text(d["scores"][i], 23, r.score)) return false;
  }
  c.on = true;
  out = c;
  return true;
}
void tell_lobby_pick(const std::string& hash) { std::lock_guard<std::mutex> lock(g_mx); g_lobby_pick = hash; }
std::string lobby_song_said() { std::lock_guard<std::mutex> lock(g_mx); return g_lobby_said; }
void tell_song(int stage, bool held, int kind, const std::string& hash, const std::string& name) {
  std::lock_guard<std::mutex> lock(g_mx);
  if (g_songs_out.size() < 8) g_songs_out.push_back({stage, held, kind, hash, name.size() <= 64 ? name : std::string()});
}
void set_song_hook(std::function<void(int, bool, int, const std::string&, const std::string&)> got) { g_song_hook = std::move(got); }
std::vector<FileComing> files_coming() { std::lock_guard<std::mutex> lock(g_mx); return g_files_coming; }
std::vector<std::string> files_of(const std::string& machine) {
  std::lock_guard<std::mutex> lock(g_mx);
  const auto it = g_files_offered.find(machine);
  return it == g_files_offered.end() ? std::vector<std::string>() : it->second;
}
void set_idle_clock(double (*idle_seconds)()) { g_idle_clock = idle_seconds; }

IdleStep idle_step(double idle_seconds, Status current) {
  if (current == Status::Here && idle_seconds >= kAwaySeconds) return IdleStep::Away;
  if (current == Status::Away && idle_seconds < 2.0) return IdleStep::Back;
  return IdleStep::None;
}

void restore_status() {
  std::lock_guard<std::mutex> lock(g_mx);
  if (g_view.in_room) g_requests.push_back({"status", status_fields(g_game_status, g_game_adjusts)});
}

void practising(const std::string& event) {
  std::lock_guard<std::mutex> lock(g_mx);
  g_practice = event.substr(0, kPracticeMax);
}

void status(Status st) {
  std::lock_guard<std::mutex> lock(g_mx);
  if (!g_view.in_room) return;
  g_requests.push_back({"status", {{"status", status_name(st)}}});
}

}  // namespace online::lobby::service
