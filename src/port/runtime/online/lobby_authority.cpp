// The lobby, module lobby_authority (see lobby_authority.h).
// SPDX-License-Identifier: GPL-2.0-or-later
#include "lobby_authority.h"

#include <algorithm>
#include <cstdio>

namespace online::lobby {
namespace {

// Request fields: an integer in [lo, hi], or a string.
bool get_int(const json& m, const char* key, int lo, int hi, int* out) {
  const auto it = m.find(key);
  if (it == m.end() || !it->is_number_integer()) return false;
  const int64_t v = it->get<int64_t>();
  if (v < lo || v > hi) return false;
  *out = (int)v;
  return true;
}
bool get_text(const json& m, const char* key, size_t max, std::string* out) {
  const auto it = m.find(key);
  if (it == m.end() || !it->is_string()) return false;
  const std::string& s = it->get_ref<const std::string&>();
  if (s.size() > max) return false;
  for (unsigned char c : s) if (c < 0x20 || c == 0x7F) return false;
  *out = s;
  return true;
}
bool stages_ok(const Rules& r) {
  for (int s : r.random_stages) if (!vs_stage(s)) return false;
  return true;
}
// A seat that belongs to the player: playing, their Phillip, their own CPU, or sitting out on it.
bool owns(const Seat& s, const std::string& id) { return s.kind != SeatKind::Closed && !s.player.empty() && s.player == id; }
void no_phillip(Seat& s) { s.ai.clear(); s.like.clear(); s.ai_by.clear(); s.ai_for.clear(); s.ai_pct = 0; }
constexpr int kSheik = 19;   // the CSS has no Sheik: Random never gives her, as in vanilla (Zelda changes in the match)

}  // namespace

bool vs_stage(int stage) { return stage >= 2 && stage <= 32 && stage != 21 && stage != 26; }

void Authority::create(const std::string& code, const std::string& owner, const std::string& owner_name, int max_players,
                       const std::string& mode) {
  lobby_ = Lobby();
  lobby_.code = code;
  lobby_.owner = owner;
  lobby_.max_players = std::clamp(max_players, 2, kPlayersMax);
  lobby_.mode = mode;
  lobby_.file_sync = true;   // on in a new lobby (the user, 2026-12-26); Lobby's own default stays off: a state says it only when on
  Player p;
  p.id = owner;
  p.name = owner_name.substr(0, kNameMax);
  p.joined = lobby_.next_join++;
  lobby_.players.push_back(p);
  lobby_.rev = 1;
}

void Authority::adopt(const Lobby& l, const std::string& me) {
  lobby_ = l;
  lobby_.owner = me;
  ++lobby_.rev;
}

bool Authority::may_edit(const Room& r, const std::string& from) const {
  const Player* p = lobby_.player(from);
  if (!p || p->room != r.id) return false;
  return r.rules.editors == Editors::Anyone || r.owner == from;
}

void Authority::close_empty_room(int room_id) {
  if (const Room* r = lobby_.room(room_id); r && r->match >= 0) return;   // a tournament's: tour_settle closes it
  for (const Player& p : lobby_.players) if (p.room == room_id) return;
  lobby_.rooms.erase(std::remove_if(lobby_.rooms.begin(), lobby_.rooms.end(), [&](const Room& r) { return r.id == room_id; }),
                     lobby_.rooms.end());
}

// The player leaves their room: their port closes, the room passes to the earliest-joined player left in it,
// and an empty room goes away.
void Authority::leave_room(Player& p) {
  // A host's guests leave the room with them (the user, 2026-12-20: leaving takes your guests with you).
  if (p.room >= 0 && !is_guest(p.id))
    for (Player& q : lobby_.players)
      if (q.room == p.room && guest_host(q.id) == p.id) leave_room(q);
  Room* r = lobby_.room(p.room);
  const int id = p.room;
  p.room = -1;
  if (p.status == Status::InMatch) p.status = Status::Here;
  if (!r) return;
  r->results.erase(std::remove(r->results.begin(), r->results.end(), p.id), r->results.end());
  r->line.erase(std::remove(r->line.begin(), r->line.end(), p.id), r->line.end());
  r->leaving.erase(std::remove(r->leaving.begin(), r->leaving.end(), p.id), r->leaving.end());
  r->passed.erase(std::remove(r->passed.begin(), r->passed.end(), p.id), r->passed.end());
  r->runs.erase(std::remove_if(r->runs.begin(), r->runs.end(), [&](const Room::Run& x) { return x.id == p.id; }), r->runs.end());
  if (r->runner == p.id) { r->runner.clear(); if (r->phase == Phase::StageSelect) r->phase = Phase::Css; }
  if (r->match >= 0) {   // a tournament's match: its set waits as it stands
    if (r->phase == Phase::StageSelect && room_port(*r, p.id) >= 0) { r->phase = Phase::Css; r->strike = Strike(); r->set.steps.clear(); }
  } else if (r->set.seat_of(p.id) >= 0) {   // a set's player left: the set is over, unfinished
    r->set = SetPlay();
    if (r->phase == Phase::StageSelect) r->phase = Phase::Css;
  }
  for (Seat& s : r->seats)
    if (owns(s, p.id)) s = Seat();   // their port, their own CPU and their Phillip go with them
    else if (s.ai_by == p.id && r->match < 0) no_phillip(s);   // the Phillip they chose on another port: Melee's CPU again
  if (r->owner == p.id) {
    const Player* best = nullptr;
    for (const Player& q : lobby_.players)
      if (q.room == id && (!best || q.joined < best->joined)) best = &q;
    r->owner = best ? best->id : std::string();
  }
  end_match_if_all_back(*r);   // a match no longer waits for a player who left
  close_empty_room(id);
}

// The room leaves its match once every human seated in it is back at the select (matchEnd) or out of the room.
void Authority::end_match_if_all_back(Room& r) {
  if (r.phase != Phase::Match) return;
  if (!r.runner.empty() && std::find(r.back.begin(), r.back.end(), r.runner) == r.back.end()) return;   // two Phillips play
  for (const Seat& x : r.setup.seats) {
    if (x.kind != SeatKind::Human || x.player.empty()) continue;
    const Player* p = lobby_.player(x.player);
    if (!p || p->room != r.id) continue;   // gone: not waited for
    if (stood_by(r, x.player)) continue;   // set to stand by on the results: not waited for
    if (std::find(r.back.begin(), r.back.end(), x.player) == r.back.end()) return;
  }
  // Who is still on its results (stood by there) is remembered past it, for their door and Start.
  r.results.clear();
  for (const Seat& x : r.setup.seats) {
    if (x.kind != SeatKind::Human || x.player.empty()) continue;
    const Player* p = lobby_.player(x.player);
    if (!p || p->room != r.id) continue;
    if (std::find(r.back.begin(), r.back.end(), x.player) == r.back.end()) r.results.push_back(x.player);
  }
  rotate(r);
  r.phase = Phase::Css;
  r.strike = Strike();
  r.setup = Setup();
  r.back.clear();
  for (Player& p : lobby_.players)
    if (p.room == r.id && p.status == Status::InMatch) p.status = Status::Here;
}

// ---- Who plays next (Room Rules; the user, 2026-12-21: each choice does what its name says) ----
// The first report of a match decides who leaves; their ports change hands when the room is back on the select, so no
// door changes under a player still on the results. Nobody leaves while nobody waits, and only as many as wait do.

// winners: the players who won it (empty with `decided`: a CPU did). Not decided: a tie, or a match nobody won.
void Authority::end_round(Room& r, const std::vector<std::string>& winners, bool decided, const std::vector<Seat>* played) {
  const auto won = [&](const std::string& id) { return std::find(winners.begin(), winners.end(), id) != winners.end(); };
  std::vector<Room::Run> runs;
  for (const Seat& s : played ? *played : r.setup.seats) {
    if ((s.kind != SeatKind::Human && s.kind != SeatKind::Cpu) || s.player.empty()) continue;
    if (const Player* p = lobby_.player(s.player); !p || p->room != r.id) continue;   // gone meanwhile: their port is free
    Room::Run x;
    x.id = s.player;
    for (const Room::Run& was : r.runs) if (was.id == x.id) x = was;
    x.games = std::min(x.games + 1, 9999);
    if (decided) x.wins = won(x.id) ? std::min(x.wins + 1, 9999) : 0;
    runs.push_back(x);
  }
  r.runs = runs;
  r.leaving.clear();
  // Of those who leave alike, who has played the longest without a break goes first.
  std::stable_sort(runs.begin(), runs.end(), [](const Room::Run& a, const Room::Run& b) { return a.games > b.games; });
  const auto leave = [&](const auto& who) {
    for (const Room::Run& x : runs)
      if (who(x) && std::find(r.leaving.begin(), r.leaving.end(), x.id) == r.leaving.end()) r.leaving.push_back(x.id);
  };
  const auto loser = [&](const Room::Run& x) { return decided && !won(x.id); };
  switch (r.rules.rotation) {
  case Rotation::WinnerStays: leave(loser); break;
  case Rotation::WinnerLeaves: leave([&](const Room::Run& x) { return decided && won(x.id); }); break;
  case Rotation::LeavesAfterWins:
    leave([&](const Room::Run& x) { return decided && won(x.id) && x.wins >= r.rules.rotation_wins; });
    leave(loser);
    break;
  case Rotation::OwnerStays: leave([&](const Room::Run& x) { return x.id != r.owner; }); break;
  }
}

// (id is a copy: it may be the line's own entry, erased here.)
void Authority::give_port(Room& r, int port, std::string id) {
  const Seat was = r.seats[(size_t)port];
  for (std::vector<std::string>* l : {&r.line, &r.passed}) l->erase(std::remove(l->begin(), l->end(), id), l->end());
  seat_player(r, port, id);
  if (!r.rules.teams) return;
  int& team = r.seats[(size_t)port].team;
  if (was.kind != SeatKind::Closed) { team = was.team; return; }
  // A port left empty: the smaller of the teams there are, their group's when it is no bigger; a second team when
  // there is only one.
  int count[kTeams] = {}, teams = 0, mates = -1;
  for (size_t i = 0; i < r.seats.size(); ++i) {
    const Seat& o = r.seats[i];
    if ((int)i == port || !fights(o.kind)) continue;
    if (count[o.team]++ == 0) ++teams;
    if (o.kind == SeatKind::Human && group_of(lobby_, o.player) == group_of(lobby_, id)) mates = o.team;
  }
  int best = -1;
  for (int t = 0; t < kTeams; ++t)
    if (teams < 2 ? count[t] == 0 : count[t] > 0) if (best < 0 || count[t] < count[best]) best = t;
  if (mates >= 0 && teams >= 2 && count[mates] == count[best]) best = mates;
  if (best >= 0) team = best;
}

// The players for n ports of one team (the user, 2026-12-21: doubles rotate teams that are together in a group). The
// first group in line with that many goes, before whoever stands alone ahead of it, but nobody is passed over twice.
// Without such a group: the first in line and the next who stand alone; fewer than n rather than half of a group.
std::vector<std::string> Authority::next_team(Room& r, size_t n) {
  std::vector<std::string> out;
  if (r.line.empty() || n == 0) return out;
  const auto group = [&](const std::string& of) {
    std::vector<std::string> g;
    for (const std::string& id : r.line) if (group_of(lobby_, id) == group_of(lobby_, of)) g.push_back(id);
    return g;
  };
  if (n > 1 && r.rules.teams) {
    for (size_t i = 0; i < r.line.size(); ++i) {
      std::vector<std::string> g = group(r.line[i]);
      if (g.size() >= n) {
        for (size_t k = 0; k < i; ++k) r.passed.push_back(r.line[k]);
        g.resize(n);
        return g;
      }
      if (std::find(r.passed.begin(), r.passed.end(), r.line[i]) != r.passed.end()) break;   // their turn now
    }
    out = group(r.line.front());
    for (const std::string& id : r.line)
      if (out.size() < n && std::find(out.begin(), out.end(), id) == out.end() && group(id).size() == 1) out.push_back(id);
    if (out.size() > n) out.resize(n);
    return out;
  }
  out.assign(r.line.begin(), r.line.begin() + (std::ptrdiff_t)std::min(n, r.line.size()));
  return out;
}

void Authority::rotate(Room& r) {
  std::vector<std::string> leaving, again;
  leaving.swap(r.leaving);
  const auto seat_of = [&](const std::string& id) {
    for (size_t i = 0; i < r.seats.size(); ++i)
      if (r.seats[i].player == id && (r.seats[i].kind == SeatKind::Human || r.seats[i].kind == SeatKind::Cpu || r.seats[i].kind == SeatKind::Out)) return (int)i;
    return -1;
  };
  // A port changes hands. Its player waits in line again; one who chose to sit out watches (one set to stand by on the
  // results played the match, so they wait).
  const auto change = [&](int port, const std::string& next) {
    const Seat was = r.seats[(size_t)port];
    if (was.kind != SeatKind::Out || (stood_by(r, was.player) && std::find(r.back.begin(), r.back.end(), was.player) == r.back.end()))
      again.push_back(was.player);
    r.runs.erase(std::remove_if(r.runs.begin(), r.runs.end(), [&](const Room::Run& x) { return x.id == was.player; }), r.runs.end());
    give_port(r, port, next);
  };
  // Ports whose player sits out go first: nobody plays on them.
  for (size_t i = 0; i < r.seats.size() && !r.line.empty(); ++i)
    if (r.seats[i].kind == SeatKind::Out && std::find(leaving.begin(), leaving.end(), r.seats[i].player) == leaving.end())
      change((int)i, r.line.front());
  // Who leaves together: a team in Team Battle (the match's colours), else each alone, in the order they were decided.
  struct Unit { int team; std::vector<std::string> ids; int games; };
  std::vector<Unit> units;
  const bool teams = r.setup.rules.teams;
  int owner_team = -1;
  for (const Seat& s : r.setup.seats) if (teams && !s.player.empty() && s.player == r.owner) owner_team = s.team;
  for (const std::string& id : leaving) {
    if (seat_of(id) < 0) continue;
    int team = -1, games = 0;
    for (const Seat& s : r.setup.seats) if (teams && s.player == id) team = s.team;
    for (const Room::Run& x : r.runs) if (x.id == id) games = x.games;
    // Owner stays: a partner in the owner's group stays with them.
    if (r.rules.rotation == Rotation::OwnerStays && team >= 0 && team == owner_team && group_of(lobby_, id) == group_of(lobby_, r.owner)) continue;
    auto it = std::find_if(units.begin(), units.end(), [&](const Unit& u) { return team >= 0 && u.team == team; });
    if (it == units.end()) units.push_back({team, {id}, games});
    else { it->ids.push_back(id); it->games = std::min(it->games, games); }
  }
  // Owner stays: whoever has played the longest first, the other team before the owner's partner when alike. With too
  // few waiting for a whole team, one at a time.
  if (r.rules.rotation == Rotation::OwnerStays && teams) {
    std::stable_sort(units.begin(), units.end(), [](const Unit& x, const Unit& y) {
      return x.games != y.games ? x.games > y.games : x.ids.size() > y.ids.size();
    });
  }
  for (size_t u = 0; u < units.size() && !r.line.empty(); ++u) {
    const std::vector<std::string>& ids = units[u].ids;
    if (u > 0 && r.line.size() < ids.size()) continue;   // only the first may change in part
    const std::vector<std::string> next = next_team(r, ids.size());
    for (size_t k = 0; k < next.size(); ++k) change(seat_of(ids[k]), next[k]);
  }
  r.line.insert(r.line.end(), again.begin(), again.end());
}

// Not on the stage select: its match is being set.
void Authority::fill_from_line(Room& r) {
  if (r.phase == Phase::StageSelect || r.match >= 0) return;
  while (!r.line.empty()) {
    std::vector<int> free;
    for (size_t i = 0; i < r.seats.size(); ++i) if (r.seats[i].kind == SeatKind::Closed) free.push_back((int)i);
    // Someone waits while the rest of their group choose their ports here (a new room with fewer than the group): those
    // ports are kept for them.
    size_t kept = 0;
    for (const GroupJoin& j : lobby_.joins)
      if (j.room == r.id && std::any_of(r.line.begin(), r.line.end(), [&](const std::string& id) { return group_of(lobby_, id) == j.leader; }))
        kept += j.members.size();
    if (free.size() <= kept) return;
    free.resize(free.size() - kept);
    const std::vector<std::string> next = next_team(r, free.size());
    for (size_t k = 0; k < next.size(); ++k) give_port(r, free[k], next[k]);
  }
}

// The player goes to the room that asked them, onto the port kept for them (taken meanwhile: another, else its line);
// their PC's guests come along onto the free ports.
void Authority::enter_asked(Player& p, int room, int port) {
  const std::string id = p.id;
  std::vector<std::string> guests;
  for (const Player& q : lobby_.players) if (guest_host(q.id) == id) guests.push_back(q.id);
  leave_room(p);
  const auto enter = [&](const std::string& who, int want) {
    Room* r = lobby_.room(room);
    if (!r) return;
    lobby_.player(who)->room = room;
    r->asked.erase(std::remove_if(r->asked.begin(), r->asked.end(), [&](const Asked& a) { return a.player == who; }), r->asked.end());
    const auto free = [&](int i) { return r->seats[(size_t)i].kind == SeatKind::Closed; };
    const auto kept = [&](int i) { return std::any_of(r->asked.begin(), r->asked.end(), [&](const Asked& a) { return a.port == i && !a.no; }); };
    int at = want >= 0 && free(want) ? want : -1;
    for (int i = 0; at < 0 && i < (int)r->seats.size(); ++i) if (free(i) && !kept(i)) at = i;
    if (at >= 0 && r->phase != Phase::StageSelect) seat_player(*r, at, who);
    else r->line.push_back(who);
  };
  enter(id, port);
  for (const std::string& g : guests) enter(g, -1);
}

void Authority::settle_asked() {
  for (Room& r : lobby_.rooms)
    r.asked.erase(std::remove_if(r.asked.begin(), r.asked.end(), [&](const Asked& a) {
                    const Player* p = lobby_.player(a.player);
                    return !p || p->room == r.id || a.port >= (int)r.seats.size() || r.seats[(size_t)a.port].kind != SeatKind::Closed;
                  }), r.asked.end());
}

void Authority::settle_lines() {
  settle_asked();
  for (Room& r : lobby_.rooms) {
    fill_from_line(r);
    iron_settle(r);
  }
  advance_ready_rooms();
  // Still on the select with everyone who plays ready: held by a port whose player sits out (one player left in a room
  // of two ports). The line takes it; until then the player may come back to it.
  for (Room& r : lobby_.rooms) {
    if (r.phase != Phase::Css || r.set.on() || r.line.empty()) continue;
    bool ready = true;
    int fighters = 0;
    for (const Seat& s : r.seats) {
      if (s.kind == SeatKind::Human && !s.ready) ready = false;
      if (fights(s.kind)) ++fighters;
    }
    if (!ready || fighters >= 2) continue;
    for (size_t i = 0; i < r.seats.size() && !r.line.empty(); ++i)
      if (r.seats[i].kind == SeatKind::Out) give_port(r, (int)i, r.line.front());
  }
}

// xorshift32 over the match seed: the same draws on every game that reads the setup.
// The room's stage select by its Stage Selection (the user, 2026-12-20: the room follows vanilla's, and Strike is one
// of its values). Any: the first pick wins. Random: the room draws from its Random Stage Select list. Ordered: the next
// stage of that list (every stage when it has none), in its order. Turns: the players pick in turn, in port order.
// Loser's pick: one who didn't win the room's last match picks (none yet: a random player). Strike: begin_strike. The
// room's own choice (Random, Ordered) goes to the games as the stage to start; every game's pick then starts it.
void Authority::begin_stage(Room& r) {
  r.pick_port = -1;
  r.forced_stage = -1;
  if (special_stage(r.rules.special) >= 0) {   // its own: nobody picks or strikes, sets included
    r.strike = Strike();
    r.forced_stage = special_stage(r.rules.special);
    return;
  }
  if (const EventKind* e = event_kind(r.rules.event); e && e->stage >= 0) {   // the event's own
    r.strike = Strike();
    r.forced_stage = e->stage;
    return;
  }
  begin_strike(r);
  std::vector<int> humans;   // ports of playing humans, in order
  for (size_t i = 0; i < r.seats.size(); ++i)
    if (r.seats[i].kind == SeatKind::Human && !r.seats[i].player.empty() && seat_plays(r, i)) humans.push_back((int)i);
  switch (r.rules.stage_select) {
  case 1: {
    std::vector<int> list;
    for (int s : r.rules.random_stages) if (vs_stage(s) && stage_fits(r.rules.special, s)) list.push_back(s);
    if (list.empty()) for (int s = 2; s <= 32; ++s) if (vs_stage(s) && stage_fits(r.rules.special, s)) list.push_back(s);
    r.forced_stage = list[(size_t)(random_() % (uint32_t)list.size())];
    break;
  }
  case 2: {
    std::vector<int> list;
    for (int s : r.rules.random_stages) if (vs_stage(s) && stage_fits(r.rules.special, s)) list.push_back(s);
    if (list.empty()) for (int s = 2; s <= 32; ++s) if (vs_stage(s) && stage_fits(r.rules.special, s)) list.push_back(s);
    r.forced_stage = list[(size_t)((r.ordered + 1) % (int)list.size())];
    break;
  }
  case 3:
    if (!humans.empty()) {
      r.pick_port = humans.front();
      for (int p : humans)
        if (p > r.turn_port) { r.pick_port = p; break; }
    }
    break;
  case 4: {
    std::vector<int> losers;
    if (!r.last_winners.empty())
      for (int p : humans)
        if (std::find(r.last_winners.begin(), r.last_winners.end(), r.seats[(size_t)p].player) == r.last_winners.end())
          losers.push_back(p);
    if (!losers.empty()) r.pick_port = losers.front();
    else if (!humans.empty()) r.pick_port = humans[(size_t)(random_() % (uint32_t)humans.size())];
    break;
  }
  default: break;
  }
}

void Authority::begin_strike(Room& r) {
  r.strike = Strike();
  if (r.rules.stage_select != 5) return;
  // Two sides: two fighting ports, or (Team Battle) two teams.
  std::vector<int> sides[2];
  std::vector<int> teams;
  for (size_t i = 0; i < r.seats.size(); ++i) {
    const Seat& s = r.seats[i];
    if (!seat_plays(r, i)) continue;
    if (!r.rules.teams) {
      if (teams.size() >= 2) return;   // more than two players: no striking (the first pick wins)
      teams.push_back((int)i);
      sides[teams.size() - 1].push_back((int)i);
      continue;
    }
    auto it = std::find(teams.begin(), teams.end(), s.team);
    if (it == teams.end()) {
      if (teams.size() >= 2) return;   // three teams
      teams.push_back(s.team);
      it = teams.end() - 1;
    }
    sides[it - teams.begin()].push_back((int)i);
  }
  if (sides[0].empty() || sides[1].empty()) return;
  Strike s;
  s.on = true;
  s.sides[0] = sides[0];
  s.sides[1] = sides[1];
  for (int st : r.rules.random_stages)
    if (vs_stage(st) && stage_fits(r.rules.special, st) && std::find(s.stages.begin(), s.stages.end(), st) == s.stages.end()) s.stages.push_back(st);
  if (s.stages.size() < 2) s.stages.assign(std::begin(kStarterStages), std::end(kStarterStages));
  // Who strikes first: Room Rules' First strike, from the room's last match; none yet: random.
  int winner = -1;
  for (int k = 0; k < 2 && winner < 0; ++k)
    for (int port : s.sides[k]) {
      const Seat& x = r.seats[(size_t)port];
      if (!x.player.empty() && std::find(r.last_winners.begin(), r.last_winners.end(), x.player) != r.last_winners.end()) {
        winner = k;
        break;
      }
    }
  if (r.rules.first_strike == FirstStrike::Winner && winner >= 0) s.turn = winner;
  else if (r.rules.first_strike == FirstStrike::Loser && winner >= 0) s.turn = 1 - winner;
  else s.turn = (int)(random_() & 1);
  s.left = 1;
  r.strike = s;
}

void Authority::freeze_match(Room& r, int stage) {
  const bool court = special_stage(r.rules.special) >= 0;
  if (court) stage = special_stage(r.rules.special);
  if (const EventKind* e = event_kind(r.rules.event); e && e->stage >= 0) stage = e->stage;
  if (r.rules.stage_select == 3 && r.pick_port >= 0) r.turn_port = r.pick_port;   // the next turn is the next port's
  if (r.rules.stage_select == 2 && r.forced_stage >= 0 && !court) {
    std::vector<int> list;
    for (int s : r.rules.random_stages) if (vs_stage(s) && stage_fits(r.rules.special, s)) list.push_back(s);
    if (list.empty()) for (int s = 2; s <= 32; ++s) if (vs_stage(s) && stage_fits(r.rules.special, s)) list.push_back(s);
    for (size_t k = 0; k < list.size(); ++k) if (list[k] == r.forced_stage) r.ordered = (int)k;
  }
  r.pick_port = -1;
  r.forced_stage = -1;
  Setup setup;
  setup.seed = random_();
  uint32_t dice = setup.seed;
  char id[48];
  std::snprintf(id, sizeof id, "%s-%d-%u-%08x", lobby_.code.c_str(), r.id, ++matches_, setup.seed);
  setup.match_id = id;
  setup.rules = r.rules;
  if (stage != kRandomStage && !stage_fits(r.rules.special, stage)) stage = kRandomStage;
  if (stage == kRandomStage) {
    std::vector<int> list;
    for (int s : r.rules.random_stages) if (stage_fits(r.rules.special, s)) list.push_back(s);
    if (list.empty()) for (int s = 2; s <= 32; ++s) if (vs_stage(s) && stage_fits(r.rules.special, s)) list.push_back(s);
    stage = list[(size_t)draw(&dice, (int)list.size())];
  }
  setup.stage = stage;
  setup.seats = r.seats;
  if (r.rules.special == Special::Ironman) {   // those in the run
    for (size_t i = 0; i < r.seats.size(); ++i) {
      if (!seat_plays(r, i)) { setup.seats[i] = Seat(); continue; }
      if (r.rules.mode == Mode::Stock) setup.seats[i].stocks = std::min(r.iron.rows[i].stocks, r.rules.stocks);
      setup.seats[i].percent = r.iron.rows[i].percent;
    }
    r.iron.playing = r.iron.serial;
  }
  for (Seat& s : setup.seats) s.ready = false;
  for (Seat& s : setup.seats)   // sitting out: not in the match (Stadium's turns are players' alone)
    if (s.kind == SeatKind::Out || (r.rules.special == Special::Stadium && s.kind != SeatKind::Human)) s = Seat();
  if (r.set.on()) {   // a set's game: its players alone, one against one or its two teams
    for (Seat& s : setup.seats)
      if (r.set.seat_of(s.player) < 0 || (s.kind != SeatKind::Human && r.match < 0)) s = Seat();   // (a tournament's Phillip plays his)
    if (!r.set.teams()) {
      setup.rules.teams = false;
      setup.rules.friendly_fire = false;
    }
  }
  for (Seat& s : setup.seats) {
    if (s.kind == SeatKind::Closed || s.character != kRandom) continue;
    int ch = draw(&dice, kCharacters - 1);   // 25 fighters: skip Sheik
    if (ch >= kSheik) ++ch;
    s.character = ch;
    s.costume = 0;
  }
  if (!r.runner.empty()) setup.rules.skip_results = true;   // two Phillips: nobody there to leave the results
  r.setup = setup;
  for (Seat& s : r.seats) s.ready = false;   // the next round readies again
  r.phase = Phase::Match;
  r.strike = Strike();
  r.set_winner.clear();
  // The last set's end stays as it is until the next set ends: a player still on the results when the others went on
  // (stood by, so the room didn't wait for them) sees it when they come back (the user, 2026-12-21). Each game plays it
  // once, by its serial, and only after seeing the set under way or playing in it (mncharsel.c mu_set_frame).
  for (Player& p : lobby_.players) {
    if (p.room != r.id) continue;
    for (const Seat& x : r.setup.seats)
      if ((x.kind == SeatKind::Human && x.player == p.id) || p.id == r.runner) p.status = Status::InMatch;
  }
}

int Authority::draw(uint32_t* state, int n) {
  uint32_t x = *state ? *state : 0x9E3779B9u;
  x ^= x << 13; x ^= x >> 17; x ^= x << 5;
  *state = x;
  return (int)(x % (uint32_t)n);
}

Outcome Authority::remove_player(const std::string& id) {
  Player* p = lobby_.player(id);
  if (!p) return {};
  // Their guests go with them (they play on that PC).
  std::vector<std::string> guests;
  for (const Player& q : lobby_.players) if (guest_host(q.id) == id) guests.push_back(q.id);
  for (const std::string& g : guests) remove_player(g);
  p = lobby_.player(id);
  forget(id);
  leave_room(*p);
  lobby_.players.erase(std::remove_if(lobby_.players.begin(), lobby_.players.end(), [&](const Player& q) { return q.id == id; }),
                       lobby_.players.end());
  if (lobby_.owner == id) lobby_.owner = next_owner(lobby_, id);   // usually another game takes over (adopt)
  tour_settle();
  settle_lines();   // their port to the line; the last one not ready left
  return changed();
}

// The set's two sides (two players, or two teams' players), seat 0 striking first in game 1: Room Rules' First strike,
// from the room's last match.
bool Authority::begin_set(Room& r, const std::vector<std::string> sides[2], const int team[2]) {
  if (sides[0].empty() || sides[1].empty()) return false;
  SetPlay p;
  for (int k = 0; k < 2; ++k) {
    p.members[k] = sides[k];
    p.players[k] = sides[k].front();
    p.team[k] = team[k];
  }
  int winner = -1;   // the side that won the room's last match, if either did
  for (int k = 0; k < 2 && winner < 0; ++k)
    for (const std::string& id : p.members[k])
      if (std::find(r.last_winners.begin(), r.last_winners.end(), id) != r.last_winners.end()) winner = k;
  int first = (int)(random_() & 1);
  if (r.rules.first_strike == FirstStrike::Winner && winner >= 0) first = winner;
  else if (r.rules.first_strike == FirstStrike::Loser && winner >= 0) first = 1 - winner;
  if (first == 1) {
    std::swap(p.players[0], p.players[1]);
    std::swap(p.members[0], p.members[1]);
    std::swap(p.team[0], p.team[1]);
  }
  r.set = p;
  return true;
}

std::string Authority::set_names(const SetPlay& p, int side) const {
  std::string out;
  for (const std::string& id : p.members[side]) {
    const Player* q = lobby_.player(id);
    if (!out.empty()) out += " & ";
    out += q ? q->name : id;
  }
  return out.empty() ? p.players[side] : out;
}

// Slippi's packet, its two stages in the pool's order (GameSetup.c:904), as every game's model checks it.
void Authority::take_step(Room& r, const SetStep& step, std::vector<int> picked) {
  SetPlay& p = r.set;
  const std::vector<int> pool = set_pool(r.rules, p);
  const auto at = [&](int s) { return std::find(pool.begin(), pool.end(), s) - pool.begin(); };
  if (picked.size() == 2 && at(picked[0]) > at(picked[1])) std::swap(picked[0], picked[1]);
  p.steps.push_back({step.index, 0, 0, picked.size() > 0 ? picked[0] : 0, picked.size() > 1 ? picked[1] : 0});
  if (p.steps.size() < set_steps(r.rules.set, p).size()) { tour_strikes(r); return; }
  // The last step: game 1, the starter no one struck; later games, the loser's pick.
  int stage = step.kind == SetStepKind::Stage && !picked.empty() ? picked[0] : -1;
  if (stage < 0) {
    const std::vector<int> left = set_open(r.rules, p);
    stage = left.empty() ? pool.front() : left[0];   // (game 1's strikes leave one)
  }
  freeze_match(r, stage);
}

// What holds a set's next game: only its players count (the others wait on the select), but for the menus (in_menus).
std::string Authority::set_blocker(const Room& r, const SetPlay& sp) const {
  std::vector<std::string> ids = sp.members[0];
  ids.insert(ids.end(), sp.members[1].begin(), sp.members[1].end());
  for (const std::string& id : ids) {
    const Player* p = lobby_.player(id);
    if (!p || p->room != r.id) return "a set's player left";
    const int port = lobby_.port_of(id);
    if (port < 0 || r.seats[(size_t)port].kind != SeatKind::Human) return p->name + " is not playing";
    if (r.seats[(size_t)port].character == kNone) return p->name + " has no character";
    if (on_results(r, id)) return "waiting for " + p->name + " to leave the results";
    if (blocks_start(p->status) && !(p->status == Status::Phillip && p->adjusts >= 0))
      return p->name + (p->status == Status::Loading ? " is loading" : " is in the settings");
  }
  for (const Player& p : lobby_.players)   // the rules, the game mode or a CPU: anybody's hold it, playing the set or not
    if (in_menus(r, p)) return p.name + " is in the settings";
  return {};
}

// A set's game won by seat w: its score, the stage it was won on (DSR), the next game; the set ends at its target.
void Authority::score_set(Room& r, int w) {
  SetPlay& p = r.set;
  if (!p.on() || w < 0 || w > 1) return;
  ++p.wins[w];
  p.won[w].push_back(r.setup.stage);
  p.results.push_back(w);
  p.prev_winner = w;
  p.steps.clear();
  if (p.wins[w] >= set_target(r.rules.set)) {
    r.set_winner = set_names(p, w);
    // The set's end for the select (each side's ports as they are now: its members, else its first player).
    Room::SetEnd& e = r.set_end;
    ++e.serial;
    e.win = e.lose = 0;
    for (int k = 0; k < 2; ++k) {
      std::vector<std::string> ids = p.members[k];
      if (ids.empty()) ids.push_back(p.players[k]);
      for (const std::string& id : ids) {
        const int port = room_port(r, id);
        if (port >= 0 && port < 32) (k == w ? e.win : e.lose) |= 1u << port;
      }
    }
    e.wins[0] = p.wins[w];
    e.wins[1] = p.wins[1 - w];
    e.target = set_target(r.rules.set);
    p = SetPlay();
    return;
  }
  ++p.game;
}

void Authority::advance_ready_rooms() {
  for (Room& r : lobby_.rooms) {
    if (r.phase != Phase::Css) continue;
    if (r.match >= 0) { tour_room(r); continue; }
    if (r.rules.set != SetLength::Off) {
      // A set: two players, the first two to ready (the user, 2026-12-20); the rest wait their turn. With Team Battle
      // on, two teams: every human playing on a port ready, on exactly two colours (any number a side: 1 against 2
      // counts; three colours never). A set under way goes on when all of its players are ready again; one no longer
      // playing on their port, or on another colour, ends it.
      if (r.set.on()) {
        bool still = true, all_ready = true;
        for (int k = 0; k < 2; ++k)
          for (const std::string& id : r.set.members[k]) {
            const int port = lobby_.port_of(id);
            if (port < 0 || r.seats[(size_t)port].kind != SeatKind::Human ||
                (r.set.teams() && r.seats[(size_t)port].team != r.set.team[k])) {
              still = false;
            } else if (!r.seats[(size_t)port].ready) {
              all_ready = false;
            }
          }
        if (!still) {
          r.set = SetPlay();
          continue;
        }
        if (!all_ready || !set_blocker(r, r.set).empty()) continue;
        r.set.steps.clear();
        r.phase = Phase::StageSelect;
        r.strike = Strike();
        if (special_stage(r.rules.special) >= 0) begin_stage(r);   // its own, not the set's strikes
        continue;
      }
      std::vector<std::string> sides[2];
      int team[2] = {-1, -1};
      if (r.rules.teams) {
        bool all = true, ok = true;
        for (const Seat& s : r.seats) {
          if (s.kind != SeatKind::Human) continue;
          if (!s.ready) all = false;
          int k = s.team == team[0] ? 0 : s.team == team[1] ? 1 : team[0] < 0 ? 0 : team[1] < 0 ? 1 : -1;
          if (k < 0) { ok = false; break; }
          team[k] = s.team;
          sides[k].push_back(s.player);
        }
        if (!all || !ok || sides[0].empty() || sides[1].empty()) continue;
      } else {
        std::vector<std::string> ready;
        for (const Seat& s : r.seats) if (s.kind == SeatKind::Human && s.ready) ready.push_back(s.player);
        if (ready.size() != 2) continue;
        sides[0] = {ready[0]};
        sides[1] = {ready[1]};
      }
      SetPlay trial;
      trial.members[0] = sides[0];
      trial.members[1] = sides[1];
      if (!set_blocker(r, trial).empty()) continue;
      if (begin_set(r, sides, team)) {
        r.phase = Phase::StageSelect;
        r.strike = Strike();
        if (special_stage(r.rules.special) >= 0) begin_stage(r);   // its own, not the set's strikes
      }
      continue;
    }
    int humans = 0;
    bool all = true;
    for (size_t i = 0; i < r.seats.size(); ++i) {
      const Seat& s = r.seats[i];
      if (s.kind != SeatKind::Human || !seat_plays(r, i)) continue;
      ++humans;
      if (!s.ready) all = false;
    }
    if (humans == 0 || !all || !start_blocker(lobby_, r).empty()) continue;
    r.phase = Phase::StageSelect;
    begin_stage(r);
  }
}

Outcome Authority::apply(const std::string& from, const json& m) {
  // A request on a guest's behalf ("as": its id) comes through its host's connection: only its host sends one.
  const auto as = m.find("as");
  Outcome o = as != m.end() ? as_guest(from, m) : request(from, m);
  if (o.changed) settle();
  return o;
}

void Authority::settle() {
  finish_group_joins();
  tour_settle();
  settle_lines();
}

Outcome Authority::as_guest(const std::string& from, const json& m) {
  const auto as = m.find("as");
  if (!as->is_string()) return refuse("bad guest");
  const std::string id = as->get<std::string>();
  if (guest_host(id) != from || !lobby_.player(id)) return refuse("not your guest");
  const std::string op = m.value("op", std::string());
  // A guest does what a player does in a room and with their card; the lobby itself (its settings, rooms made, groups,
  // kicking, chat) stays its host's.
  static const char* const kGuestOps[] = {"profile", "seat", "pick", "tag", "ready", "unstart", "stage", "strike",
                                          "setStep", "matchEnd", "matchOff", "status", "groupPort", "rules",
                                          "forfeit", "ironLine", "tourEnter", "tourStand", "tourDrop"};
  bool ok = false;
  for (const char* k : kGuestOps) ok |= op == k;
  if (!ok) return refuse("a guest can't do that");
  json inner = m;
  inner.erase("as");
  return request(id, inner);
}

// A human on port `port` of room `r` (joining, making a room, taking a free port): their card's character and costume
// (the costume the next one free when another port has it: the select never shows two the same), and with Team Battle
// on, their group's team (the user, 2026-12-20: a group starts as one team).
void Authority::seat_player(Room& r, int port, const std::string& id) {
  Seat& s = r.seats[(size_t)port];
  s = Seat();
  s.kind = SeatKind::Human;
  s.player = id;
  const Player* p = lobby_.player(id);
  if (p && p->character >= 0 && p->character < kCharacters) {
    const int n = costumes_of(p->character);
    int c = std::clamp(p->costume, 0, n + kAddedCostumes - 1);
    for (int tries = 0; tries < n; ++tries) {
      bool taken = false;
      for (size_t i = 0; i < r.seats.size(); ++i)
        if ((int)i != port && fights(r.seats[i].kind) && r.seats[i].character == p->character && r.seats[i].costume == c)
          taken = true;
      if (!taken) break;
      c = (c + 1) % n;
    }
    s.character = p->character;
    s.costume = c;
  }
  // The group's team: a member already seated in the room gives it; else the team with the fewest players.
  const std::string g = group_of(lobby_, id);
  int team = -1, count[kTeams] = {};
  for (size_t i = 0; i < r.seats.size(); ++i) {
    const Seat& o = r.seats[i];
    if ((int)i == port || !fights(o.kind)) continue;
    ++count[o.team];
    if (o.kind == SeatKind::Human && group_of(lobby_, o.player) == g && team < 0) team = o.team;
  }
  if (team < 0) {
    team = 0;
    for (int t = 1; t < kTeams; ++t) if (count[t] < count[team]) team = t;
  }
  s.team = team;
}

// Out of their group (a player leaving it, or the lobby): their guests go with them; the group's next member leads.
void Authority::leave_group(const std::string& id) {
  if (is_guest(id)) return;   // a guest goes with its host
  Player* p = lobby_.player(id);
  if (!p) return;
  const std::string leader = group_of(lobby_, id);
  p->group.clear();
  // A group choosing its ports without one of its members: the join is off (as in forget).
  lobby_.joins.erase(std::remove_if(lobby_.joins.begin(), lobby_.joins.end(), [&](const GroupJoin& j) { return j.leader == leader; }),
                     lobby_.joins.end());
  if (leader != id) return;
  // They led it: the members left (not their guests) follow the earliest joined of them.
  std::string next;
  for (const std::string& m : group_members(lobby_, id))
    if (m != id && !is_guest(m) && guest_host(m) != id) { next = m; break; }
  for (Player& q : lobby_.players) {
    if (q.id == id || is_guest(q.id) || q.group != id) continue;
    q.group = q.id == next ? std::string() : next;
  }
  for (Invite& i : lobby_.invites) if (i.from == id) i.from = next;
  lobby_.invites.erase(std::remove_if(lobby_.invites.begin(), lobby_.invites.end(),
                                      [](const Invite& i) { return i.from.empty(); }), lobby_.invites.end());
}

void Authority::forget(const std::string& id) {
  leave_group(id);
  lobby_.invites.erase(std::remove_if(lobby_.invites.begin(), lobby_.invites.end(),
                                      [&](const Invite& i) { return i.from == id || i.to == id; }), lobby_.invites.end());
  // A group joining a room without one of its members: the join is off (the others pick again from the lobby).
  lobby_.joins.erase(std::remove_if(lobby_.joins.begin(), lobby_.joins.end(), [&](const GroupJoin& j) {
                       return j.leader.empty() || j.leader == id || std::find(j.members.begin(), j.members.end(), id) != j.members.end();
                     }), lobby_.joins.end());
}

// A group joins room `room_id` together: every member picks a port (each with their own controller, on their own
// screen), then all go in (finish_group_joins). first_port: the starter's pick, made with the request (-1: none yet).
// waiting: members who go in without a port (a new room's line), so not asked for one.
Outcome Authority::begin_group_join(const std::string& from, int room_id, int first_port, const std::vector<std::string>* waiting) {
  Room* r = lobby_.room(room_id);
  if (!r) return refuse("no such room");
  const std::string leader = group_of(lobby_, from);
  std::vector<std::string> members = group_members(lobby_, leader);
  if (waiting)
    members.erase(std::remove_if(members.begin(), members.end(), [&](const std::string& m) { return std::find(waiting->begin(), waiting->end(), m) != waiting->end(); }),
                  members.end());
  // Members already in that room keep their ports; the rest need one each.
  int need = 0, open = 0;
  for (const std::string& m : members) if (const Player* p = lobby_.player(m); p && p->room != room_id) ++need;
  for (const Seat& s : r->seats) if (s.kind == SeatKind::Closed) ++open;
  if (need > open) return refuse("full for your group");
  if (r->phase == Phase::StageSelect) return refuse("the room is choosing its stage");
  lobby_.joins.erase(std::remove_if(lobby_.joins.begin(), lobby_.joins.end(),
                                    [&](const GroupJoin& j) { return j.leader == leader; }), lobby_.joins.end());
  GroupJoin j;
  j.leader = leader;
  j.room = room_id;
  for (const std::string& m : members) {
    const Player* p = lobby_.player(m);
    if (p && p->room == room_id) continue;
    j.members.push_back(m);
    j.ports.push_back(m == from && first_port >= 0 && r->seats[(size_t)first_port].kind == SeatKind::Closed ? first_port : -1);
  }
  if (j.members.empty()) return {};
  lobby_.joins.push_back(j);
  return changed();
}

bool Authority::finish_group_joins() {
  bool any = false;
  for (size_t k = 0; k < lobby_.joins.size();) {
    GroupJoin& j = lobby_.joins[k];
    Room* r = lobby_.room(j.room);
    if (!r) { lobby_.joins.erase(lobby_.joins.begin() + (long)k); any = true; continue; }
    // A pick another player has since taken is gone: that member picks again.
    for (size_t i = 0; i < j.ports.size(); ++i)
      if (j.ports[i] >= (int)r->seats.size() || (j.ports[i] >= 0 && r->seats[(size_t)j.ports[i]].kind != SeatKind::Closed)) j.ports[i] = -1;
    const bool all = std::all_of(j.ports.begin(), j.ports.end(), [](int p) { return p >= 0; });
    if (!all || r->phase == Phase::StageSelect) { ++k; continue; }
    const GroupJoin done = j;
    lobby_.joins.erase(lobby_.joins.begin() + (long)k);
    for (size_t i = 0; i < done.members.size(); ++i) {
      Player* p = lobby_.player(done.members[i]);
      if (!p) continue;
      leave_room(*p);
      Room* rr = lobby_.room(done.room);
      if (!rr) break;
      p->room = done.room;
      seat_player(*rr, done.ports[i], p->id);
    }
    any = true;
  }
  return any;
}

Outcome Authority::request(const std::string& from, const json& m) {
  const auto op_it = m.find("op");
  if (op_it == m.end() || !op_it->is_string()) return refuse("not a request");
  const std::string op = op_it->get<std::string>();
  Player* me = lobby_.player(from);

  if (op == "hello") {
    std::string name;
    if (!get_text(m, "name", kNameMax, &name)) return refuse("bad name");
    if (is_guest(from)) return refuse("bad player");
    if (me) {
      if (me->name == name) { Outcome o; o.sync = true; return o; }
      me->name = name;
      Outcome o = changed();
      o.sync = true;
      return o;
    }
    if ((int)lobby_.players.size() >= lobby_.max_players) return refuse("the lobby is full");
    Player p;
    p.id = from;
    p.name = name;
    p.joined = lobby_.next_join++;
    lobby_.players.push_back(p);
    Outcome o = changed();
    o.sync = true;
    return o;
  }
  if (!me) return refuse("say hello first");
  if (op == "sync") { Outcome o; o.sync = true; return o; }

  if (op == "status") {
    std::string text;
    Status s;
    if (!get_text(m, "status", 16, &text) || !status_from(text, &s)) return refuse("bad status");
    std::string practice = me->practice;   // the event they practise ("": back); without the field it stays
    if (m.count("practice") && !get_text(m, "practice", kPracticeMax, &practice)) return refuse("bad practice");
    int adjusts = -1;   // the port whose CPU they adjust
    if (m.count("adjusts") && !get_int(m, "adjusts", 0, kPortsMax - 1, &adjusts)) return refuse("bad adjusts");
    if (s != Status::Phillip && s != Status::Profile) adjusts = -1;
    if (me->status == s && me->practice == practice && me->adjusts == adjusts) return {};
    me->status = s;
    me->adjusts = adjusts;
    me->practice = practice;
    return changed();
  }

  if (op == "lobbySettings") {
    if (from != lobby_.owner) return refuse("only the lobby's owner can change its settings");
    Lobby next = lobby_;
    const auto flag = [&](const char* key, bool* out) {
      const auto it = m.find(key);
      if (it == m.end()) return true;
      if (!it->is_boolean()) return false;
      *out = it->get<bool>();
      return true;
    };
    if (m.count("name") && !get_text(m, "name", kNameMax, &next.name)) return refuse("bad lobby name");
    if (m.count("max") && !get_int(m, "max", 2, kPlayersMax, &next.max_players)) return refuse("bad player count");
    if (m.count("music")) {   // a disc song's file name ("menu3.hps") or empty
      if (!get_text(m, "music", kMusicMax, &next.music)) return refuse("bad lobby music");
      const std::string& s = next.music;
      // (or a player's own song: "@", its file's SHA-256 in hex, then a space and its name of up to 20 plain letters)
      const bool own = s.size() >= 65 && s[0] == '@' && std::all_of(s.begin() + 1, s.begin() + 65, [](char ch) { return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f'); }) &&
                       (s.size() == 65 || (s[65] == ' ' && s.size() > 66 && s.size() <= 86 && std::all_of(s.begin() + 66, s.end(), [](char ch) { return ch >= 32 && ch < 127 && ch != '"' && ch != '\\'; })));
      const bool ok = s.empty() || own || (s.size() > 4 && s.compare(s.size() - 4, 4, ".hps") == 0 &&
                      std::all_of(s.begin(), s.end() - 4, [](char ch) { return (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '_'; }));
      if (!ok) return refuse("bad lobby music");
    }
    if (!flag("roomsByOwner", &next.rooms_by_owner) || !flag("rulesByAnyone", &next.rules_by_anyone) || !flag("chat", &next.chat) || !flag("fileSync", &next.file_sync))
      return refuse("bad lobby settings");
    if (next.max_players < (int)lobby_.players.size()) return refuse("more players are in the lobby already");
    if (m.count("mode")) {   // Free rooms, or a tournament
      if (!get_text(m, "mode", 32, &next.mode) || (next.mode != "casual" && next.mode != "tournament")) return refuse("bad lobby mode");
      if (next.mode != lobby_.mode && lobby_.tour.started && !bracket()->over) return refuse("the tournament is still going");
      if (next.mode != lobby_.mode) next.tour.started = false, next.tour.log.clear(), next.tour.calls.clear();
    }
    if (next.mode == lobby_.mode && next.name == lobby_.name && next.max_players == lobby_.max_players && next.rooms_by_owner == lobby_.rooms_by_owner &&
        next.rules_by_anyone == lobby_.rules_by_anyone && next.chat == lobby_.chat && next.music == lobby_.music && next.file_sync == lobby_.file_sync)
      return {};
    lobby_ = std::move(next);
    return changed();
  }

  if (op.compare(0, 4, "tour") == 0) return tour_request(op, from, m);

  // ---- the player's card, guests, groups ----
  if (op == "profile") {
    // Their card (sent on joining the lobby and on every change): the player colour, the character and costume put on
    // their port; a guest's name too (the host's own name is their account's).
    int color = me->color, ch = me->character, costume = me->costume;
    std::string name = me->name, user = me->user;
    if (m.count("user") && (is_guest(from) || !get_text(m, "user", kUserMax, &user) || !username_ok(user))) return refuse("bad username");
    if (m.count("color")) {
      if (!m["color"].is_number_integer()) return refuse("bad colour");
      const int64_t c = m["color"].get<int64_t>();
      if (c != kNoColor && (c < 0 || c > 0xFFFFFF)) return refuse("bad colour");
      color = (int)c;
    }
    if (m.count("char") && (!get_int(m, "char", kNone, kCharacters - 1, &ch) || ch == kRandom)) return refuse("bad character");
    if (m.count("costume") && !get_int(m, "costume", 0, kCostumes + kAddedCostumes - 1, &costume)) return refuse("bad costume");
    if (ch >= 0) costume = std::min(costume, costumes_of(ch) + kAddedCostumes - 1); else costume = 0;
    if (m.count("name")) {
      if (!is_guest(from)) return refuse("your name is your account's");
      if (!get_text(m, "name", kNameMax, &name) || name.find_first_not_of(' ') == std::string::npos) return refuse("bad name");
    }
    if (color == me->color && ch == me->character && costume == me->costume && name == me->name && user == me->user) return {};
    me->user = user;
    me->color = color;
    me->character = ch;
    me->costume = costume;
    me->name = name;
    return changed();
  }

  if (op == "addGuest") {
    // Start on another controller of this PC (the Group window, the user 2026-12-20): a guest on this PC, in its group,
    // and in its room with it when it is in one: on the port they chose on its select ("port"; taken meanwhile: the
    // next free one, as whoever was first has it), else the first free one, else in the room's line (the user, 2026-12-23).
    int n = 0;
    std::string name;
    if (is_guest(from)) return refuse("a guest can't add guests");
    if (!get_int(m, "n", 2, kGuestsMax + 1, &n)) return refuse("bad guest");
    if (!get_text(m, "name", kNameMax, &name) || name.find_first_not_of(' ') == std::string::npos) return refuse("bad name");
    const std::string id = guest_id(from, n);
    if (lobby_.player(id)) return refuse("that controller has a guest");
    int want = 0;
    if (m.count("port") && !get_int(m, "port", 0, kPortsMax - 1, &want)) return refuse("bad port");
    if ((int)lobby_.players.size() >= lobby_.max_players) return refuse("the lobby is full");
    if ((int)group_members(lobby_, group_of(lobby_, from)).size() >= kGroupMax) return refuse("your group is full");
    Player g;
    g.id = id;
    g.name = name;
    g.joined = lobby_.next_join++;
    if (m.count("color") && m["color"].is_number_integer()) {
      const int64_t c = m["color"].get<int64_t>();
      if (c >= 0 && c <= 0xFFFFFF) g.color = (int)c;
    }
    int ch = kNone, costume = 0;
    if (m.count("char") && get_int(m, "char", kNone, kCharacters - 1, &ch) && ch >= 0) {
      g.character = ch;
      if (m.count("costume") && get_int(m, "costume", 0, kCostumes + kAddedCostumes - 1, &costume))
        g.costume = std::min(costume, costumes_of(ch) + kAddedCostumes - 1);
    }
    const int room = me->room;   // (me is gone once the list grows)
    lobby_.players.push_back(g);
    if (Room* r = lobby_.room(room)) {
      Player& gp = lobby_.players.back();
      gp.room = r->id;
      const int ports = (int)r->seats.size();
      if (r->match < 0 && r->phase != Phase::StageSelect && r->line.empty())
        for (const bool kept : {false, true})   // (a port kept for someone asked to it: only when no other is free)
          for (int k = 0; k < ports && lobby_.port_of(id) < 0; ++k) {
            const int i = (want + k) % ports;
            const bool is = std::any_of(r->asked.begin(), r->asked.end(), [&](const Asked& a) { return a.port == i && !a.no; });
            if (r->seats[(size_t)i].kind == SeatKind::Closed && is == kept) seat_player(*r, i, id);
          }
      if (r->match < 0 && lobby_.port_of(id) < 0) r->line.push_back(id);   // (a tournament's match: they watch)
    }
    return changed();
  }

  if (op == "removeGuest") {
    std::string id;
    if (!get_text(m, "guest", 128, &id) || guest_host(id) != from || !lobby_.player(id)) return refuse("not your guest");
    return remove_player(id);
  }

  if (op == "invite") {
    // Into the sender's group: anyone in the lobby but a guest, not in it already. Only its leader invites.
    std::string to;
    if (is_guest(from)) return refuse("a guest can't invite");
    if (!get_text(m, "to", 128, &to)) return refuse("bad player");
    const Player* p = lobby_.player(to);
    if (!p || to == from || is_guest(to)) return refuse("no such player");
    const std::string leader = group_of(lobby_, from);
    if (leader != from) return refuse("only your group's leader can invite");
    if (group_of(lobby_, to) == leader) return refuse("already in your group");
    // The invitee brings their guests.
    int coming = 1;
    for (const Player& q : lobby_.players) if (guest_host(q.id) == to) ++coming;
    if ((int)group_members(lobby_, leader).size() + coming > kGroupMax) return refuse("your group is full");
    for (const Invite& i : lobby_.invites) if (i.from == from && i.to == to) return {};
    lobby_.invites.push_back({from, to});
    return changed();
  }

  if (op == "inviteAnswer") {
    std::string leader;
    if (!get_text(m, "from", 128, &leader) || !m.count("yes") || !m["yes"].is_boolean()) return refuse("bad answer");
    const auto it = std::find_if(lobby_.invites.begin(), lobby_.invites.end(),
                                 [&](const Invite& i) { return i.from == leader && i.to == from; });
    if (it == lobby_.invites.end()) return refuse("that invitation is gone");
    lobby_.invites.erase(it);
    if (!m["yes"].get<bool>()) return changed();
    if (!lobby_.player(leader) || group_of(lobby_, leader) != leader) return refuse("that group is gone");
    int coming = 1;
    for (const Player& q : lobby_.players) if (guest_host(q.id) == from) ++coming;
    if ((int)group_members(lobby_, leader).size() + coming > kGroupMax) return refuse("that group is full");
    leave_group(from);
    lobby_.player(from)->group = leader;
    // Every invitation to them is answered by joining one group.
    lobby_.invites.erase(std::remove_if(lobby_.invites.begin(), lobby_.invites.end(), [&](const Invite& i) { return i.to == from; }),
                         lobby_.invites.end());
    return changed();
  }

  if (op == "leaveGroup") {
    if (is_guest(from)) return refuse("a guest goes with its host");
    const std::string leader = group_of(lobby_, from);
    bool others = false;
    for (const std::string& x : group_members(lobby_, leader)) others |= x != from && guest_host(x) != from;
    if (!others) return {};
    leave_group(from);
    return changed();
  }

  if (op == "groupPort") {
    // A member's port for their group's join (the port picker, their own controller); -1 takes it back.
    int port = -1;
    const std::string leader = group_of(lobby_, from);
    const auto j = std::find_if(lobby_.joins.begin(), lobby_.joins.end(), [&](const GroupJoin& x) { return x.leader == leader; });
    if (j == lobby_.joins.end()) return refuse("your group isn't joining a room");
    const auto k = std::find(j->members.begin(), j->members.end(), from);
    if (k == j->members.end()) return refuse("you are in that room already");
    const Room* r = lobby_.room(j->room);
    if (!r || !get_int(m, "port", -1, (int)r->seats.size() - 1, &port)) return refuse("bad port");
    if (port >= 0 && r->seats[(size_t)port].kind != SeatKind::Closed) return refuse("that port is taken");
    for (size_t i = 0; i < j->ports.size(); ++i)
      if (j->members[i] != from && port >= 0 && j->ports[i] == port) return refuse("your group has that port");
    int& mine = j->ports[(size_t)(k - j->members.begin())];
    if (mine == port) return {};
    mine = port;
    return changed();
  }

  if (op == "groupCancel") {
    const std::string leader = group_of(lobby_, from);
    const size_t before = lobby_.joins.size();
    // Guests already waiting in that room's line don't stay there without the player whose PC they are on.
    for (const GroupJoin& j : lobby_.joins) {
      if (j.leader != leader) continue;
      for (Player& p : lobby_.players)
        if (p.room == j.room && is_guest(p.id) && std::find(j.members.begin(), j.members.end(), guest_host(p.id)) != j.members.end()) leave_room(p);
    }
    lobby_.joins.erase(std::remove_if(lobby_.joins.begin(), lobby_.joins.end(), [&](const GroupJoin& j) { return j.leader == leader; }),
                       lobby_.joins.end());
    if (lobby_.joins.size() == before) return {};
    return changed();
  }

  if (op == "createRoom") {
    std::string name;
    Rules rules;
    std::string why;
    if (lobby_.tournament() && lobby_.tour.started && !lobby_.tour.set.free_rooms && !bracket()->over) return refuse("no other rooms during the tournament");
    if (lobby_.rooms_by_owner && from != lobby_.owner) return refuse("only the lobby's owner makes rooms");
    if (!get_text(m, "name", kNameMax, &name)) return refuse("bad room name");
    if (!m.count("rules") || !rules_from(m["rules"], &rules, &why)) return refuse("bad rules: " + why);
    if (!stages_ok(rules)) return refuse("bad rules: stages");
    if (rules.special == Special::Ironman) rules.set = SetLength::Off;
    if ((int)lobby_.rooms.size() >= kRoomsMax) return refuse("no more rooms");
    // The port the maker chose (the lobby screen's port picker, the user 2026-12-20); none: port 1.
    int port = 0;
    if (m.count("port") && !get_int(m, "port", 0, rules.ports - 1, &port)) return refuse("bad port");
    rules.editors = lobby_.rules_by_anyone ? Editors::Anyone : Editors::Owner;   // the lobby's setting
    leave_room(*me);
    Room r;
    r.id = (int)lobby_.next_room++;
    r.name = name;
    r.owner = from;
    r.rules = rules;
    r.seats.assign((size_t)rules.ports, Seat());
    lobby_.rooms.push_back(r);
    me->room = r.id;
    seat_player(lobby_.rooms.back(), port, from);
    if (const EventKind* e = event_kind(rules.event)) {
      // An event, made from its own select: the maker's guests on the ports of their controllers, the CPUs already
      // there, and whoever was asked. (Their group comes when asked, not by itself.)
      Room& made = lobby_.rooms.back();
      const auto list = [&](const char* key) {
        const auto it = m.find(key);
        return it != m.end() && it->is_array() && it->size() <= (size_t)kPortsMax ? *it : json(json::array());
      };
      const auto free_port = [&](const json& x, int* at) {
        return x.is_object() && get_int(x, "port", 0, rules.ports - 1, at) && made.seats[(size_t)*at].kind == SeatKind::Closed;
      };
      int at = 0;
      for (const json& x : list("guests")) {
        std::string id;
        if (!free_port(x, &at) || !get_text(x, "id", 128, &id) || guest_host(id) != from || !lobby_.player(id)) continue;
        if (lobby_.player(id)->room >= 0) continue;
        lobby_.player(id)->room = r.id;
        seat_player(made, at, id);
      }
      int cpus = 0;
      for (const json& x : list("cpus")) {
        int level = 9, fighter = kNone, costume = 0;
        if (cpus >= e->cpus || !free_port(x, &at) || !get_int(x, "level", 1, 9, &level)) continue;
        if (!get_int(x, "char", kNone, kCharacters - 1, &fighter) || !get_int(x, "costume", 0, kCostumes + kAddedCostumes - 1, &costume)) continue;
        Seat& s = made.seats[(size_t)at];
        s = Seat();
        s.kind = SeatKind::Cpu;
        s.cpu_level = level;
        s.character = fighter;
        s.costume = fighter == kNone ? 0 : costume;
        ++cpus;
      }
      for (const json& x : list("asks")) {
        std::string to;
        if (!free_port(x, &at) || !get_text(x, "to", 128, &to) || !lobby_.player(to) || is_guest(to) || to == from) continue;
        made.asked.push_back({to, from, at, false});
      }
      return changed();
    }
    // The maker's group (their guests, their partners) follows into it, each picking a port.
    // Fewer ports than the group (the user, 2026-12-21: a preset for two): the maker's guests take the free ones, then
    // the others who aren't in a room; the rest wait in its line.
    if (const std::vector<std::string> group = group_members(lobby_, group_of(lobby_, from)); group.size() > 1) {
      std::vector<std::string> waiting;
      if ((int)group.size() > rules.ports) {
        int open = rules.ports - 1;
        for (const bool guests : {true, false})
          for (const std::string& g : group) {
            const Player* p = lobby_.player(g);
            if (!p || g == from || (guest_host(g) == from) != guests) continue;
            if (!guests && p->room >= 0) { waiting.push_back(g); continue; }   // playing elsewhere: stays there
            if (open > 0) { --open; continue; }
            waiting.push_back(g);
            leave_room(*lobby_.player(g));
            Room* made = lobby_.room(r.id);
            lobby_.player(g)->room = r.id;
            made->line.push_back(g);
          }
      }
      const Outcome o = begin_group_join(from, r.id, -1, &waiting);
      if (!o.refused.empty()) return changed();
    }
    return changed();
  }

  if (op == "joinRoom") {
    int id = 0;
    if (!get_int(m, "room", 1, 0x7FFFFFFF, &id) || !lobby_.room(id)) return refuse("no such room");
    if (me->room == id) return {};
    // Spectating (the lobby screen's Y, the user 2026-12-20): in the room without a port, watching its matches
    // (lobby_watch.h); Room Rules' Spectators must be on. Alone (a group's members spectate each on their own), and
    // a closed room still takes spectators. On the room's select a free port can still be taken, as any sitting out.
    if (m.count("watch")) {
      if (!lobby_.room(id)->rules.spectators) return refuse("the room has no spectators");
      leave_room(*me);
      if (!lobby_.room(id)) return refuse("no such room");
      me->room = id;
      return changed();
    }
    if (lobby_.room(id)->match >= 0) return refuse("only its two players go in");
    if (!lobby_.room(id)->rules.joining) return refuse("the room is closed");   // Room Rules' Joining: Closed
    // The port the joiner chose (the lobby screen's port picker, the user 2026-12-20); none: the first free one.
    int want = -1;
    if (m.count("port")) {
      const Room* r0 = lobby_.room(id);
      if (!r0 || !get_int(m, "port", 0, (int)r0->seats.size() - 1, &want)) return refuse("bad port");
      if (r0->phase == Phase::StageSelect) return refuse("the room is choosing its stage");
      if (r0->seats[(size_t)want].kind != SeatKind::Closed) return refuse("that port is taken");
    }
    // A group goes in together, each member on a port they pick (the user, 2026-12-20). Without a port for each of them
    // they wait in line together (2026-12-21): this player and whoever of the group isn't in another room.
    if (const std::vector<std::string> group = group_members(lobby_, group_of(lobby_, from)); group.size() > 1) {
      std::vector<std::string> coming = {from};
      int need = 0, open = 0;
      for (const std::string& g : group) {
        const Player* p = lobby_.player(g);
        if (!p || p->room == id) continue;
        ++need;
        if (g != from && (p->room < 0 || guest_host(g) == from)) coming.push_back(g);
      }
      for (const Seat& s : lobby_.room(id)->seats) if (s.kind == SeatKind::Closed) ++open;
      if (need <= open || want >= 0) return begin_group_join(from, id, want);
      const std::string leader = group_of(lobby_, from);
      lobby_.joins.erase(std::remove_if(lobby_.joins.begin(), lobby_.joins.end(), [&](const GroupJoin& j) { return j.leader == leader; }),
                         lobby_.joins.end());
      for (const std::string& g : coming) {
        Player* p = lobby_.player(g);
        leave_room(*p);
        Room* r = lobby_.room(id);
        if (!r) return refuse("no such room");
        p->room = id;
        r->line.push_back(g);
      }
      return changed();
    }
    leave_room(*me);
    Room* r = lobby_.room(id);
    if (!r) return refuse("no such room");
    me->room = id;
    // A free port, as a controller plugged into VS mode; none free: sitting out until one opens. While the match plays
    // too (its setup is frozen; the joiner waits on the select), not on the stage select (the match is being set).
    if (want >= 0 && r->seats[(size_t)want].kind == SeatKind::Closed) {
      seat_player(*r, want, from);
    } else if (r->phase != Phase::StageSelect)
      for (const bool kept : {false, true})   // (a port kept for someone asked to it: only when no other is free)
        for (size_t i = 0; i < r->seats.size() && lobby_.port_of(from) < 0; ++i) {
          const bool is = std::any_of(r->asked.begin(), r->asked.end(), [&](const Asked& a) { return a.port == (int)i && !a.no; });
          if (r->seats[i].kind == SeatKind::Closed && is == kept) seat_player(*r, (int)i, from);
        }
    if (lobby_.port_of(from) < 0) r->line.push_back(from);   // no port free: in line (Room Rules' Who plays next)
    return changed();
  }

  // ---- asking a player of the lobby to a port of this room (the user, 2026-12-22 an event's, 2026-12-23 any) ----
  if (op == "ask") {
    std::string to;
    int port = 0;
    Room* r = lobby_.room(me->room);
    if (!r) return refuse("not in a room");
    if (r->match >= 0 || (!r->rules.joining && r->owner != from)) return refuse("the room is closed");   // Room Rules' Joining: its owner may
    if (set_waiting(*r, from)) return refuse("waiting for the set to end");
    if (!get_text(m, "to", 128, &to) || !lobby_.player(to) || is_guest(to)) return refuse("no such player");
    if (!get_int(m, "port", 0, (int)r->seats.size() - 1, &port)) return refuse("bad port");
    if (lobby_.player(to)->room == r->id) return refuse("already here");
    if (r->phase != Phase::Css) return refuse("not on the character select");
    if (r->seats[(size_t)port].kind != SeatKind::Closed) return refuse("that port is taken");
    for (const Asked& a : r->asked) if (a.port == port && a.player == to && !a.no) return {};
    r->asked.erase(std::remove_if(r->asked.begin(), r->asked.end(), [&](const Asked& a) { return a.port == port || a.player == to; }),
                   r->asked.end());
    r->asked.push_back({to, from, port, false});
    return changed();
  }

  if (op == "unask") {
    int port = 0;
    Room* r = lobby_.room(me->room);
    if (!r || !get_int(m, "port", 0, (int)r->seats.size() - 1, &port)) return refuse("bad port");
    const size_t before = r->asked.size();
    r->asked.erase(std::remove_if(r->asked.begin(), r->asked.end(), [&](const Asked& a) { return a.port == port; }), r->asked.end());
    if (r->asked.size() == before) return {};
    return changed();
  }

  if (op == "askAnswer") {
    int id = 0;
    if (!get_int(m, "room", 1, 0x7FFFFFFF, &id) || !m.count("yes") || !m["yes"].is_boolean()) return refuse("bad answer");
    Room* r = lobby_.room(id);
    const auto it = r ? std::find_if(r->asked.begin(), r->asked.end(), [&](const Asked& a) { return a.player == from && !a.no; })
                      : std::vector<Asked>::iterator();
    if (!r || it == r->asked.end()) return refuse("that invitation is gone");
    if (!m["yes"].get<bool>()) { it->no = true; return changed(); }
    enter_asked(*me, id, it->port);
    return changed();
  }

  // The spectate window's Y (the user, 2026-12-23): someone in the room without a port gets in its line, or out of it
  // again (still watching). A port that is free is theirs at once, as anyone's who waits (fill_from_line).
  if (op == "line") {
    if (!m.count("on") || !m["on"].is_boolean()) return refuse("bad line");
    Room* r = lobby_.room(me->room);
    if (!r) return refuse("not in a room");
    const auto at = std::find(r->line.begin(), r->line.end(), from);
    if (!m["on"].get<bool>()) {
      if (at == r->line.end()) return {};
      r->line.erase(at);
      return changed();
    }
    if (at != r->line.end() || lobby_.port_of(from) >= 0) return {};
    if (!r->rules.joining) return refuse("the room is closed");   // Room Rules' Joining: Closed
    r->line.push_back(from);
    return changed();
  }

  if (op == "leaveRoom") {
    if (me->room < 0) return {};
    leave_room(*me);
    return changed();
  }

  if (op == "kick") {
    std::string who;
    if (!get_text(m, "player", 128, &who)) return refuse("bad player");
    Player* p = lobby_.player(who);
    if (!p || p->id == from) return refuse("no such player");
    if (from == lobby_.owner) return remove_player(who);              // out of the lobby
    Room* r = lobby_.room(p->room);
    if (!r || r->owner != from) return refuse("only the room's owner can do that");
    leave_room(*p);                                                    // out of the room, back to the lobby
    return changed();
  }

  if (op == "promote") {
    // The room's owner hands the room to another player in it (the select's player window, the user 2026-12-20).
    std::string who;
    if (!get_text(m, "player", 128, &who)) return refuse("bad player");
    const Player* p = lobby_.player(who);
    if (!p || p->id == from) return refuse("no such player");
    Room* r = lobby_.room(p->room);
    if (!r || r->owner != from || me->room != p->room) return refuse("only the room's owner can do that");
    r->owner = who;
    return changed();
  }

  // ---- in a room ----
  if (op != "rules" && op != "renameRoom" && op != "seat" && op != "pick" && op != "tag" && op != "ready" && op != "unstart" && op != "stage" && op != "strike" && op != "setStep" && op != "matchEnd" && op != "matchOff" && op != "forfeit" && op != "ironLine")
    return refuse("unknown request");
  int room_id = 0;
  if (!get_int(m, "room", 1, 0x7FFFFFFF, &room_id)) return refuse("no room given");
  Room* r = lobby_.room(room_id);
  if (!r || me->room != room_id) return refuse("not in that room");

  if (op == "renameRoom") {   // Room Rules' Room name: the room's owner's
    std::string name;
    if (r->owner != from) return refuse("only the room's owner can rename it");
    if (!get_text(m, "name", kNameMax, &name) || name.find_first_not_of(' ') == std::string::npos)
      return refuse("bad room name");
    if (name == r->name) return {};
    r->name = name;
    return changed();
  }

  // A player back on the select from the match while another is still on its results is on the select too: their
  // rule and pick changes stand (they used to be refused, and the select put them back when the room left the match:
  // the user's report, 2026-12-20). The match played from the frozen setup, so nothing of it changes.
  // So is anyone not in the match (sitting out, joined during it): they stay on the select while it plays.
  // So is anyone not in a set's game while its two players set it up (Slippi's screen).
  const bool on_select = r->phase == Phase::Css || (r->phase == Phase::Match && !plays_now(*r, from)) ||
                         (r->phase == Phase::StageSelect && r->set.on() && !plays_now(*r, from));

  // Waiting for the room's set to end: nothing of the room's setup is theirs to change (ready says who plays the set).
  if (r->runner != from && set_waiting(*r, from) && (op == "rules" || op == "tag" || op == "seat" || op == "pick"))
    return refuse("waiting for the set to end");

  if (r->match >= 0) {   // a tournament's match: its ports, its rules and its Phillip are the tournament's
    std::string action;
    if (op == "rules" || op == "renameRoom") return refuse("the tournament's rules stay");
    if (op == "seat" && (!get_text(m, "action", 16, &action) || (action != "aiState" && action != "take"))) return refuse("this is a tournament's match");
    int at = 0;
    if ((op == "pick" || op == "seat") && action != "aiState" && (!get_int(m, "port", 0, 1, &at) || r->seats[(size_t)at].player != from))
      return refuse("this is a tournament's match");
  }

  if (op == "rules") {
    Rules rules;
    std::string why;
    if (!may_edit(*r, from)) return refuse("only the room's owner can change the rules");
    if (!on_select) return refuse("not on the character select");
    if (!m.count("rules") || !rules_from(m["rules"], &rules, &why)) return refuse("bad rules: " + why);
    if (!stages_ok(rules)) return refuse("bad rules: stages");
    if (rules.editors != r->rules.editors && r->owner != from) return refuse("only the room's owner can change who edits the rules");
    if (rules.ports_by != r->rules.ports_by && r->owner != from) return refuse("only the room's owner can change who closes ports");
    if (rules.event != r->rules.event) return refuse("the room's event stays");
    if (rules.special == Special::Ironman) rules.set = SetLength::Off;   // the run is what is won there
    if (rules.joining != r->rules.joining && r->owner != from) return refuse("only the room's owner can open or close the room");
    for (size_t i = (size_t)rules.ports; i < r->seats.size(); ++i)
      if (r->seats[i].kind != SeatKind::Closed) return refuse("port " + std::to_string(i + 1) + " is in use");
    r->seats.resize((size_t)rules.ports);
    if (rules_json(rules) == rules_json(r->rules)) return {};
    // Any change during a set ends it (the user, 2026-12-20): its games were played under the rules it began with.
    // (VS rules, game mode, Team Battle, Room Rules and the Random Stage Select list all come here.)
    r->set = SetPlay();
    // Another game mode, other teams or one of Ironman's own settings: new lines (iron_settle).
    if (rules.special != r->rules.special || rules.teams != r->rules.teams || rules.iron_loser != r->rules.iron_loser ||
        rules.iron_hidden != r->rules.iron_hidden || rules.iron_count != r->rules.iron_count || rules.iron_pick != r->rules.iron_pick)
      r->iron.rows.clear();
    r->rules = rules;
    for (Seat& s : r->seats) s.ready = false;   // the match everyone readied for changed
    return changed();
  }

  if (op == "tag") {   // the name tag a player chose on the select, for over their fighter
    if (!on_select) return refuse("not on the character select");
    int port = 0;
    std::string tag;
    if (!get_int(m, "port", 0, (int)r->seats.size() - 1, &port)) return refuse("bad port");
    if (!get_text(m, "tag", 32, &tag) || !tag_hex_ok(tag)) return refuse("bad tag");
    Seat& s = r->seats[(size_t)port];
    if (s.kind != SeatKind::Human || s.player != from) return refuse("not your port");
    if (s.tag == tag) return {};
    s.tag = tag;
    s.ready = false;
    return changed();
  }

  // An event's room: as many CPUs as the event takes; a player's own port is theirs or free (no own CPU on it).
  if (const EventKind* e = op == "seat" ? event_kind(r->rules.event) : nullptr) {
    const std::string action = m.count("action") && m["action"].is_string() ? m["action"].get<std::string>() : std::string();
    if (action == "cpu" || action == "tab") {
      int at = 0, cpus = 0;
      if (!get_int(m, "port", 0, (int)r->seats.size() - 1, &at)) return refuse("bad port");
      for (size_t i = 0; i < r->seats.size(); ++i) if ((int)i != at && r->seats[i].kind == SeatKind::Cpu) ++cpus;
      const Seat& s = r->seats[(size_t)at];
      if (action == "tab" && owns(s, from) && s.kind != SeatKind::Phillip) {
        json other = m;
        other["action"] = s.kind == SeatKind::Human ? "leave" : "take";
        return request(from, other);
      }
      if (owns(s, from)) return refuse("this is your port");
      if (cpus >= e->cpus) return refuse(e->cpus ? "no more CPUs" : "this event has no CPUs");
    }
  }

  if (op == "seat" || op == "pick") {
    if (!on_select) return refuse("not on the character select");
    int port = 0;
    if (!get_int(m, "port", 0, (int)r->seats.size() - 1, &port)) return refuse("bad port");
    Seat& s = r->seats[(size_t)port];
    const bool mine = owns(s, from);

    if (op == "pick") {
      // Your own port, your Phillip, or any CPU (anyone sets a CPU's character in VS mode).
      if (!mine && s.kind != SeatKind::Cpu) return refuse("not your port");
      int ch = 0, costume = 0, team = 0, handicap = s.handicap;
      if (!get_int(m, "char", kRandom, kCharacters - 1, &ch) || !get_int(m, "costume", 0, kCostumes + kAddedCostumes - 1, &costume) ||
          !get_int(m, "team", 0, kTeams - 1, &team))
        return refuse("bad pick");
      if (m.count("handicap") && !get_int(m, "handicap", 0, 9, &handicap)) return refuse("bad handicap");
      if (r->rules.handicap != Handicap::On) handicap = 0;
      if (r->rules.special == Special::Ironman && r->match < 0) {   // the line says who plays: only their costume is chosen
        if (iron_sits(*r, (size_t)port) || ch != s.character) return {};
      }
      // A team set's player keeps their colour until the set ends (the user, 2026-12-20): cancel it first.
      if (team != s.team && r->set.on() && r->set.teams() && r->set.seat_of(s.player) >= 0)
        return refuse("playing a set: cancel it to change teams");
      if (s.character == ch && s.costume == costume && s.team == team && s.handicap == handicap) return {};
      s.character = ch;
      s.costume = costume;
      s.team = team;
      s.handicap = handicap;
      s.ready = false;   // a new pick readies again (B on a ready port takes the coin back: its pick goes)
      return changed();
    }

    std::string action;
    if (!get_text(m, "action", 16, &action)) return refuse("bad action");
    // The player's own port: playing (HMN), sitting out on it (N/A, the port kept), their own CPU.
    const auto to_human = [&] { s.kind = SeatKind::Human; s.player = from; s.cpu_level = 0; s.ready = false; no_phillip(s); };
    const auto to_cpu = [&](int level) { s.kind = SeatKind::Cpu; s.player = from; s.cpu_level = level; s.ready = false; no_phillip(s); };
    const auto to_out = [&] { s.kind = SeatKind::Out; s.player = from; s.cpu_level = 0; s.ready = false; no_phillip(s); };
    if (action == "take") {
      if (mine && s.kind == SeatKind::Human) return {};
      if (mine && (s.kind == SeatKind::Out || s.kind == SeatKind::Cpu)) { to_human(); return changed(); }   // back in
      if (s.kind != SeatKind::Closed) return refuse("that port is taken");
      for (Seat& o : r->seats)   // move ports: the old one goes (with their own CPU)
        if (owns(o, from) && o.kind != SeatKind::Phillip) o = Seat();
      seat_player(*r, port, from);
      return changed();
    }
    if (action == "leave") {   // sit out on the port
      if (!mine || s.kind == SeatKind::Phillip) return refuse("not your port");
      if (s.kind == SeatKind::Out) return {};
      to_out();
      return changed();
    }
    if (action == "tab") {
      if (!mine || s.kind == SeatKind::Phillip) return refuse("not your port");
      // Playing or sitting out, never by way of their CPU: that needs no ready, so the others being ready started the
      // match on the way (the user, 2026-12-23). Their CPU is "cpu", the button held.
      if (s.kind == SeatKind::Human) to_out();
      else to_human();
      return changed();
    }
    if (action == "close") {
      if (s.kind == SeatKind::Closed) return {};
      // Any port, another player's too (they sit out in the room), for those Close ports by allows (the user, 2026-12-20).
      if (!mine && r->owner != from && r->rules.ports_by == Editors::Owner) return refuse("only the room's owner can close ports");
      // Another player's port cycles between playing and sitting out, the player kept on it (the user, 2026-12-20: it
      // played the door's leaving instead); a CPU's port closes.
      if (!mine && s.kind == SeatKind::Human) { s.kind = SeatKind::Out; s.ready = false; return changed(); }
      if (!mine && s.kind == SeatKind::Out) { s.kind = SeatKind::Human; s.ready = false; return changed(); }
      s = Seat();
      return changed();
    }
    if (action == "cpu") {
      int level = 9;
      if (m.count("level") && !get_int(m, "level", 1, 9, &level)) return refuse("bad level");
      if (mine && (s.kind == SeatKind::Human || s.kind == SeatKind::Out)) { to_cpu(level); return changed(); }   // their own CPU
      if (s.kind != SeatKind::Closed && s.kind != SeatKind::Cpu) return refuse("that port is taken");
      // Opening a port follows the same rule as closing one (the user: anyone could open a CPU they then couldn't close).
      if (s.kind == SeatKind::Closed && r->owner != from && r->rules.ports_by == Editors::Owner)
        return refuse("only the room's owner can open ports");
      if (s.kind == SeatKind::Cpu && s.cpu_level == level) return {};
      if (s.kind == SeatKind::Closed) s = Seat();
      s.kind = SeatKind::Cpu;
      s.cpu_level = level;
      s.ready = false;
      return changed();
    }
    if (action == "standby") {
      // A player still on the match's results, set to stand by by someone who may close ports (the user, 2026-12-20):
      // their port sits out and the room stops waiting for them, so the others can play on.
      if (r->phase != Phase::Match || r->back.empty()) return refuse("nobody is on the results");
      if (s.kind != SeatKind::Human || s.player == from || !plays_now(*r, s.player)) return refuse("that player isn't on the results");
      if (r->owner != from && r->rules.ports_by == Editors::Owner) return refuse("only the room's owner can close ports");
      s.kind = SeatKind::Out;
      s.cpu_level = 0;
      s.ready = false;
      end_match_if_all_back(*r);
      return changed();
    }
    if (action == "phillip") {
      // Phillip's AI plays a CPU's port (the user, 2026-12-22), or Melee's CPU again (no "ai"). "ai" and "like" are the
      // choice, which the PC that runs him reads (Seat::ai).
      std::string ai, like;
      if ((m.count("ai") && !get_text(m, "ai", 64, &ai)) || (m.count("like") && !get_text(m, "like", 23, &like)) || !phillip_text_ok(ai, like))
        return refuse("bad AI");
      if (s.kind != SeatKind::Cpu) return refuse("not a CPU's port");
      if (!s.player.empty() && !mine) return refuse("not your CPU");
      if (is_phillip(s) && s.ai_by != from && r->owner != from) return refuse("not your Phillip");
      if (s.ai == ai && s.like == like) return {};
      no_phillip(s);
      if (!ai.empty()) { s.ai = ai; s.like = like; s.ai_by = from; }
      return changed();
    }
    if (action == "aiState") {   // the PC that runs him says how far his AI is
      std::string key;
      int pct = 0;
      if (!is_phillip(s) || !get_text(m, "for", 256, &key) || !get_int(m, "pct", -1, 100, &pct)) return refuse("bad AI state");
      if (phillip_machine(r->seats, s) != from) return refuse("not on this PC");
      if (key != phillip_key(r->seats, s)) return {};   // about an older choice
      if (s.ai_for == key && s.ai_pct == pct) return {};
      s.ai_for = key;
      s.ai_pct = pct;
      return changed();
    }
    return refuse("bad action");
  }

  if (op == "ready") {
    // Start on the select readies the player's own port; B takes it back (the user, 2026-12-20). The room goes to the
    // stage select once every playing human is ready (advance_ready_rooms): a player's own changes and their ready come
    // from their game in the order they made them, so nobody is taken on with a pick they had already dropped.
    if (!m.count("on") || !m["on"].is_boolean()) return refuse("bad ready");
    const bool on = m["on"].get<bool>();
    if (!on_select) return refuse("not on the character select");
    const int port = lobby_.port_of(from);
    if (port < 0 || r->seats[(size_t)port].kind != SeatKind::Human || r->seats[(size_t)port].player != from)
      return refuse("not playing");
    Seat& s = r->seats[(size_t)port];
    if (on && iron_sits(*r, (size_t)port)) return refuse("not in this run");
    if (on && r->rules.special == Special::Ironman && r->match < 0 && r->iron.picking) return refuse("the lines are being picked");
    if (on && s.character == kNone) return refuse("pick a character first");
    if (on)
      for (const Player& p : lobby_.players)
        if (p.id != from && in_menus(*r, p)) return refuse(p.name + " is changing the match");
    if (on && r->rules.set != SetLength::Off) {
      // A set is between two players: the first two to ready; while one is under way, only its players.
      if (r->set.on() && r->set.seat_of(from) < 0)
        return refuse(set_names(r->set, 0) + " and " + set_names(r->set, 1) + " are playing a set");
      if (!r->set.on() && r->rules.teams) {
        // Two teams: a third colour among the ready can't make a set.
        int colours[kTeams] = {};
        for (const Seat& x : r->seats) if (x.kind == SeatKind::Human && x.ready && x.player != from) colours[x.team] = 1;
        colours[s.team] = 1;
        int n = 0;
        for (int c : colours) n += c;
        if (n > 2) return refuse("a set is two teams");
      } else if (!r->set.on()) {
        int others = 0;
        for (const Seat& x : r->seats) if (x.kind == SeatKind::Human && x.ready && x.player != from) ++others;
        if (others >= 2) return refuse("two players are ready for a set");
      }
    }
    if (s.ready == on) return {};
    s.ready = on;
    return changed();
  }

  if (op == "forfeit") return iron_forfeit(*r, from);   // Ironman: out of the run
  if (op == "ironLine") return iron_line(*r, from, m);   // Ironman: how far their own line is, and the line once confirmed

  if (op == "unstart") {
    // B on the stage select: the room goes back to the character select, and only who backed out is no longer ready
    // (the others stay ready: once that player readies again, back to the stage select). B from another player whose
    // game was still on the stage select when the room had already gone back: they are no longer ready either.
    const int port = lobby_.port_of(from);
    if (port < 0 || r->seats[(size_t)port].kind != SeatKind::Human || r->seats[(size_t)port].player != from)
      return refuse("not playing");
    Seat& s = r->seats[(size_t)port];
    if (r->phase == Phase::Css) {
      if (!s.ready) return {};
      s.ready = false;
      return changed();
    }
    if (r->phase != Phase::StageSelect) return refuse("not on the stage select");
    r->phase = Phase::Css;
    r->strike = Strike();
    r->pick_port = -1;
    r->forced_stage = -1;
    r->set.steps.clear();
    if (r->match < 0 && r->set.on() && r->set.results.empty()) r->set = SetPlay();   // backed out before its first game: no set yet
    s.ready = false;
    return changed();
  }

  if (op == "strike") {
    // Room Rules' Stage choice: Strike. The striking side hides one stage; one left: the match's.
    if (r->phase != Phase::StageSelect) return refuse("not on the stage select");
    if (!r->strike.on) return refuse("this room picks its stage");
    Strike& s = r->strike;
    // A side with nobody's port on it (CPUs alone): anyone strikes for it.
    auto held = [&](int side) {
      for (int port : s.sides[side]) if (!r->seats[(size_t)port].player.empty()) return true;
      return false;
    };
    bool mine = !held(s.turn);
    for (int port : s.sides[s.turn]) mine = mine || owns(r->seats[(size_t)port], from);
    if (!mine) return refuse("not your strike");
    int stage = 0;
    if (!get_int(m, "stage", 0, 64, &stage)) return refuse("bad stage");
    const auto it = std::find(s.stages.begin(), s.stages.end(), stage);
    if (it == s.stages.end()) return refuse("that stage is struck");
    for (const Player& p : lobby_.players)
      if (p.room == r->id && blocks_start(p.status)) return refuse(p.name + " is in the settings");
    s.stages.erase(it);
    if (s.stages.size() == 1) {
      freeze_match(*r, s.stages.front());
      return changed();
    }
    if (--s.left <= 0) {
      s.turn = 1 - s.turn;
      s.left = std::min(2, (int)s.stages.size() - 1);
    } else {
      s.left = std::min(s.left, (int)s.stages.size() - 1);
    }
    tour_strikes(*r);
    return changed();
  }

  if (op == "setStep") {
    // A set's game setup (Slippi's ranked screen): the step's player takes its stages; the last step decides the stage.
    if (r->phase != Phase::StageSelect) return refuse("not on the stage select");
    if (!r->set.on()) return refuse("this room is not playing a set");
    SetPlay& p = r->set;
    const std::vector<SetStep> steps = set_steps(r->rules.set, p);
    if (p.steps.size() >= steps.size()) return refuse("the stage is already chosen");
    const SetStep& step = steps[p.steps.size()];
    int index = -1;
    if (!get_int(m, "step", 0, 4, &index)) return refuse("bad step");
    if (index != step.index) return refuse("that step is over");
    if (p.seat_of(from) != step.seat) return refuse("not your turn");
    const auto st = m.find("stages");
    if (st == m.end() || !st->is_array() || (int)st->size() != step.count) return refuse("bad stages");
    const std::vector<int> open = set_open(r->rules, p);
    std::vector<int> picked;
    for (const auto& x : *st) {
      if (!x.is_number_integer()) return refuse("bad stages");
      const int stage = (int)x.get<int64_t>();
      if (std::find(open.begin(), open.end(), stage) == open.end()) return refuse("that stage can't be chosen");
      if (std::find(picked.begin(), picked.end(), stage) != picked.end()) return refuse("bad stages");
      picked.push_back(stage);
    }
    for (const Player& q : lobby_.players)
      if (q.room == r->id && p.seat_of(q.id) >= 0 && blocks_start(q.status)) return refuse(q.name + " is in the settings");
    take_step(*r, step, picked);
    return changed();
  }

  if (op == "stage") {
    // A casual room: the first stage chosen wins (the design); a later one finds the room already playing.
    if (r->phase != Phase::StageSelect) return refuse(r->phase == Phase::Match ? "the stage is already chosen" : "not on the stage select");
    int stage = 0;
    if (!get_int(m, "stage", kRandomStage, 0xFFFF, &stage)) return refuse("bad stage");
    if (stage != kRandomStage && !vs_stage(stage)) return refuse("bad stage");
    // Anyone may have changed their status since Start (a player opened the settings on the stage select).
    if (r->strike.on) return refuse("strike stages with X");
    if (r->set.on() && special_stage(r->rules.special) < 0 && r->runner.empty()) return refuse("this room is playing a set");
    if (r->pick_port >= 0 && r->pick_port < (int)r->seats.size()) {
      const Seat& ps = r->seats[(size_t)r->pick_port];
      if (ps.kind == SeatKind::Human && !ps.player.empty() && ps.player != from) return refuse("not your pick");
    }
    if (r->forced_stage >= 0) stage = r->forced_stage;   // Random, Ordered: the room's
    for (const Player& p : lobby_.players)
      if (p.room == r->id && blocks_start(p.status)) return refuse(p.name + " is in the settings");
    freeze_match(*r, stage);
    return changed();
  }

  if (op == "matchOff") {
    // A match whose games could not connect yet (the window on the stage select; the user, 2026-12-23): one of its
    // players pressed B there. The room goes back to its character select as if the match had never been frozen:
    // nobody won, nobody rotates, the set's score stays, and everyone readies again.
    std::string match;
    if (!get_text(m, "match", 64, &match)) return refuse("bad match");
    if (r->phase != Phase::Match || r->setup.match_id != match) return {};
    if (!plays_now(*r, from)) return refuse("not playing");
    if (!r->back.empty()) return refuse("the match was played");   // someone is back from it: it connected
    r->phase = Phase::Css;
    r->strike = Strike();
    r->setup = Setup();
    r->back.clear();
    for (Player& p : lobby_.players)
      if (p.room == r->id && p.status == Status::InMatch) p.status = Status::Here;
    return changed();
  }

  if (op == "matchEnd") {
    // Every game in the match reports its Game End as it comes back to the select. The first report scores the
    // match; the room leaves it once every human in it is back (or gone), so no one reaches the stage select while
    // another is still on the results screen (the first two-PC test: the first back started alone and was stuck).
    std::string match;
    if (!get_text(m, "match", 64, &match)) return refuse("bad match");
    // Back from a match the room already left (stood by on its results): no longer on them.
    // (One game reports for its player and their guests.)
    if (const auto it = std::remove_if(r->results.begin(), r->results.end(),
                                       [&](const std::string& id) { return id == from || guest_host(id) == from; });
        it != r->results.end()) {
      r->results.erase(it, r->results.end());
      if (r->phase != Phase::Match || r->setup.match_id != match) return changed();
    }
    if (r->phase != Phase::Match || r->setup.match_id != match) return {};
    // Only its players: one who wasn't in it (sitting out, joined during it, stood by on an earlier match's results)
    // comes to the select while it plays and must neither score it nor count as back.
    // One game reports for everyone who played on it: its player and their guests.
    std::vector<std::string> coming;
    for (const Player& p : lobby_.players)
      if ((p.id == from || guest_host(p.id) == from) && plays_now(*r, p.id) &&
          std::find(r->back.begin(), r->back.end(), p.id) == r->back.end())
        coming.push_back(p.id);
    if (coming.empty()) return {};
    const bool first = r->back.empty();
    for (const std::string& id : coming) r->back.push_back(id);
    for (Player& p : lobby_.players)
      if (std::find(coming.begin(), coming.end(), p.id) != coming.end() && p.status == Status::InMatch) p.status = Status::Here;
    if (first && r->rules.event < 0) {   // (an event has no winner, and nobody gives up their port)
      const SetPlay set_was = r->set;
      int set_seat = -1;   // the side that won this game of the set
      // Who won (ports in "winners"): the next Start's First strike (Winner, Loser) reads it.
      r->last_winners.clear();
      if (m.count("winners") && m["winners"].is_array())
        for (const auto& w : m["winners"]) {
          if (!w.is_number_integer()) continue;
          const int64_t port = w.get<int64_t>();
          if (port < 0 || port >= (int64_t)r->setup.seats.size()) continue;
          const std::string& id = r->setup.seats[(size_t)port].player;
          if (!id.empty() && std::find(r->last_winners.begin(), r->last_winners.end(), id) == r->last_winners.end())
            r->last_winners.push_back(id);
        }
      // The set (Room Rules' Set row): "winners" lists the ports that won (a team: every port on it).
      // Each human or own-CPU winner scores a game; the first to the set's target takes the set.
      // A set's game (the match held only its two players): one winner scores it; a tie or none leaves it unscored.
      if (r->set.on() && m.count("winners") && m["winners"].is_array()) {
        int seat = -1, winners = 0;
        for (const auto& w : m["winners"]) {
          if (!w.is_number_integer()) continue;
          const int64_t port = w.get<int64_t>();
          if (port < 0 || port >= (int64_t)r->setup.seats.size()) continue;
          const int k = r->set.seat_of(r->setup.seats[(size_t)port].player);
          if (k < 0) continue;
          if (seat >= 0 && seat != k) { winners = 0; break; }   // both sides listed: a tie, unscored
          seat = k;
          ++winners;
        }
        if (winners >= 1) { set_seat = seat; score_set(*r, seat); }   // one player, or a team (every port on it)
      }
      // A set player who quit (L+R+A+Start; "quit": their port) forfeits the game: the other one wins it.
      if (r->set.on() && m.count("quit") && m["quit"].is_number_integer() &&
          (!m.count("winners") || !m["winners"].is_array() || m["winners"].empty())) {
        const int64_t port = m["quit"].get<int64_t>();
        if (port >= 0 && port < (int64_t)r->setup.seats.size()) {
          const int k = r->set.seat_of(r->setup.seats[(size_t)port].player);
          if (k >= 0) { set_seat = 1 - k; score_set(*r, 1 - k); }
        }
      }
      if (r->match >= 0) {   // a tournament's: the port that won, or the other's when one quit
        int side = -1, sides = 0;
        if (m.count("winners") && m["winners"].is_array())
          for (int k = 0; k < 2; ++k) for (const auto& w : m["winners"]) if (w.is_number_integer() && w.get<int64_t>() == k) { side = k; ++sides; break; }
        if (sides == 0 && m.count("quit") && m["quit"].is_number_integer() && (m["quit"] == 0 || m["quit"] == 1)) { side = m["quit"] == 0 ? 1 : 0; sides = 1; }
        if (sides == 1) tour_game(*r, side);
      }
      // Who plays next: by the match, or by the set or run once it ends (a set nobody finished moves nobody).
      if (r->rules.special == Special::Ironman && r->match < 0) {
        // Its run: the match's winner, or who came last ("last": the ports in last place). Who quit lost: with two sides the
        // other one won.
        const auto ports = [&](const char* key) {
          std::vector<int> out;
          if (m.count(key) && m[key].is_array())
            for (const auto& w : m[key])
              if (w.is_number_integer() && w.get<int64_t>() >= 0 && w.get<int64_t>() < (int64_t)r->setup.seats.size() && fights(r->setup.seats[(size_t)w.get<int>()].kind))
                out.push_back(w.get<int>());
          return out;
        };
        std::vector<int> won = ports("winners"), last = ports("last"), others;
        std::vector<int> sides;
        const auto side = [&](int p) { return r->setup.rules.teams ? r->setup.seats[(size_t)p].team : p; };
        for (int p = 0; p < (int)r->setup.seats.size(); ++p)
          if (fights(r->setup.seats[(size_t)p].kind) && std::find(sides.begin(), sides.end(), side(p)) == sides.end()) sides.push_back(side(p));
        int out = -1;
        if (won.empty() && get_int(m, "quit", 0, (int)r->setup.seats.size() - 1, &out) && fights(r->setup.seats[(size_t)out].kind)) {
          last = {out};
          if (sides.size() == 2)
            for (int p = 0; p < (int)r->setup.seats.size(); ++p) if (fights(r->setup.seats[(size_t)p].kind) && side(p) != side(out)) won.push_back(p);
        } else if (sides.size() == 2 && !won.empty()) {   // the other side: no places needed
          last.clear();
          for (int p = 0; p < (int)r->setup.seats.size(); ++p) if (fights(r->setup.seats[(size_t)p].kind) && side(p) != side(won.front())) last.push_back(p);
          for (int p : won) if (side(p) != side(won.front())) last.clear();   // both: a tie
        }
        // "kept": a port's stocks and percent as the match ended, null for one that was out.
        std::vector<Kept> kept(r->setup.seats.size());
        if (m.count("kept") && m["kept"].is_array())
          for (size_t p = 0; p < kept.size() && p < m["kept"].size(); ++p) {
            const auto& k = m["kept"][p];
            if (k.is_array() && k.size() == 2 && k[0].is_number_integer() && k[1].is_number_integer())
              kept[p] = {(int)std::clamp<int64_t>(k[0].get<int64_t>(), 0, 99), (int)std::clamp<int64_t>(k[1].get<int64_t>(), 0, 999)};
          }
        iron_result(*r, won, last, kept);
      } else if (set_was.on()) {
        if (set_seat >= 0 && !r->set.on()) end_round(*r, set_was.members[set_seat], true);
      } else if (r->rules.set == SetLength::Off) {
        std::vector<std::string> won = r->last_winners;
        std::string quitter;
        bool decided = m.count("winners") && m["winners"].is_array() && !m["winners"].empty();
        if (!decided && m.count("quit") && m["quit"].is_number_integer()) {
          // Left by L+R+A+Start: who quit lost. With two sides the other one won; with more, nobody did.
          const int64_t port = m["quit"].get<int64_t>();
          if (port >= 0 && port < (int64_t)r->setup.seats.size() && fights(r->setup.seats[(size_t)port].kind)) {
            const Seat& q = r->setup.seats[(size_t)port];
            const bool teams = r->setup.rules.teams;
            std::vector<int> sides;
            for (size_t i = 0; i < r->setup.seats.size(); ++i) {
              const Seat& s = r->setup.seats[i];
              if (!fights(s.kind) || (int64_t)i == port || (teams && s.team == q.team)) continue;
              const int side = teams ? s.team : (int)i;
              if (std::find(sides.begin(), sides.end(), side) == sides.end()) sides.push_back(side);
              if (!s.player.empty()) won.push_back(s.player);
            }
            decided = sides.size() == 1;
            if (!decided) { won.clear(); quitter = q.player; }
          }
        }
        end_round(*r, won, decided);
        if (!quitter.empty() && lobby_.player(quitter) && lobby_.player(quitter)->room == r->id &&
            (r->rules.rotation == Rotation::WinnerStays || r->rules.rotation == Rotation::LeavesAfterWins)) {
          r->leaving = {quitter};
          for (Room::Run& x : r->runs) if (x.id == quitter) x.wins = 0;
        }
      }
    }
    end_match_if_all_back(*r);
    return changed();
  }

  return refuse("unknown request");
}

}  // namespace online::lobby
