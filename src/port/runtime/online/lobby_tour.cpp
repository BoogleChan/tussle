// The lobby's tournament, the owner's side (lobby_authority.h, docs/lobby-tournament-mode-2026-12-23.md): who is entered,
// the matches' rooms, who is called to them and how long they have, the results. The rules are lobby_bracket.h's.
//
// A match whose two players are known and free gets a room (Room::match) and a call. Its players stand by at its doors in
// the lobby's screen; once both do they go in together, and the room plays the set as any room does (tour_room starts its
// games, its two ports being nobody else's to change). When the set is decided they are put out, back to the bracket.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "lobby_authority.h"

#include <algorithm>

namespace online::lobby {
namespace {
constexpr int kFill[] = {2, 20, 9, 25, 16, 0, 8, 12, 14, 22};   // the fighters of the Phillips who fill the bracket, in turn
bool text(const json& m, const char* key, size_t max, std::string* out) {
  const auto it = m.find(key);
  if (it == m.end() || !it->is_string() || it->get_ref<const std::string&>().size() > max) return false;
  *out = it->get<std::string>();
  return std::none_of(out->begin(), out->end(), [](unsigned char c) { return c < 0x20 || c == 0x7F; });
}
bool number(const json& m, const char* key, int lo, int hi, int* out) {
  const auto it = m.find(key);
  if (it == m.end() || !it->is_number_integer() || it->get<int64_t>() < lo || it->get<int64_t>() > hi) return false;
  *out = (int)it->get<int64_t>();
  return true;
}
bool flag(const json& m, const char* key, bool* out) {
  const auto it = m.find(key);
  if (it == m.end() || !it->is_boolean()) return false;
  *out = it->get<bool>();
  return true;
}
}  // namespace

std::shared_ptr<const tour::Bracket> Authority::bracket() {
  const Tournament& t = lobby_.tour;
  return bracket_ = tour::Bracket::follow(bracket_, (int)t.list.size(), t.set, t.log);
}

// Who is on the list before it starts: everyone in the lobby, those who came last after the others and before the
// Phillips; those who sit out at its end.
void Authority::tour_list() {
  Tournament& t = lobby_.tour;
  std::vector<tour::Entrant>& l = t.list;
  l.erase(std::remove_if(l.begin(), l.end(), [&](const tour::Entrant& e) { return !e.ai && !lobby_.player(e.id); }), l.end());
  std::vector<const Player*> order;
  for (const Player& p : lobby_.players) order.push_back(&p);
  std::stable_sort(order.begin(), order.end(), [](const Player* a, const Player* b) { return a->joined < b->joined; });
  for (const Player* p : order) {
    const int at = t.entrant(p->id);
    if (at >= 0) { l[(size_t)at].name = p->name; continue; }
    tour::Entrant e;
    e.id = p->id;
    e.name = p->name;
    e.sits = t.set.by_entering && p->id != lobby_.owner;
    l.insert(std::find_if(l.begin(), l.end(), [](const tour::Entrant& x) { return x.ai; }), e);
  }
  const auto in = [&](bool fill) { return (int)std::count_if(l.begin(), l.end(), [&](const tour::Entrant& e) { return !e.sits && e.fill == fill; }); };
  const int want = std::max(0, std::min(t.set.fill, tour::kEntrantsMax) - in(false));
  for (size_t i = l.size(); i-- > 0 && in(true) > want;) if (l[i].fill) l.erase(l.begin() + (long)i);
  while (in(true) < want) {
    tour::Entrant e;
    e.id = "ai:" + std::to_string(t.next_ai++);
    e.ai = e.fill = true;
    e.preset = "*";
    e.character = kFill[(size_t)in(true) % std::size(kFill)];
    l.push_back(e);
  }
  int k = 0;
  for (tour::Entrant& e : l) if (e.ai) e.name = "Phillip " + std::to_string(++k);
  std::stable_partition(l.begin(), l.end(), [](const tour::Entrant& e) { return !e.sits; });
}

bool Authority::tour_report(int match, int side, int g0, int g1, bool drawn) {
  const auto b = bracket();
  if (match < 0 || match >= (int)b->all.size() || side < 0 || side > 1 || !b->all[(size_t)match].ready()) return false;
  lobby_.tour.log.push_back({match, side, {g0, g1}, drawn});
  return true;
}

bool Authority::tour_there(const Room& r, int side) const {
  const Seat& s = r.seats[(size_t)side];
  if (s.kind == SeatKind::Cpu) return true;
  const Player* p = lobby_.player(s.player);
  return s.kind == SeatKind::Human && p && p->room == r.id;
}

// The match's player goes in, onto their port; everyone else on their PC comes along to watch (one game, one room).
void Authority::tour_enter(Room& room, int side) {
  const int id = room.id;
  const auto b = bracket();
  const std::string who = lobby_.tour.list[(size_t)b->all[(size_t)room.match].who[side]].id, host = machine_of(who);
  Player* h = lobby_.player(host);
  if (!h) return;
  if (h->room != id) leave_room(*h);
  for (Player& p : lobby_.players)
    if (machine_of(p.id) == host && p.room != id) { if (p.room >= 0) leave_room(p); p.room = id; p.practice.clear(); }
  if (Room* r = lobby_.room(id)) {
    seat_player(*r, side, who);
    r->seats[(size_t)side].team = side;
  }
}

// all: every room that isn't a tournament's too (Rooms while you wait: Off).
void Authority::tour_leave_rooms(bool all) {
  for (size_t i = 0; i < lobby_.rooms.size();) {
    const int id = lobby_.rooms[i].id;
    const bool mine = lobby_.rooms[i].match >= 0;
    const bool done = mine ? !lobby_.tour.call(lobby_.rooms[i].match) || lobby_.tour.call(lobby_.rooms[i].match)->room != id : all;
    if (!done) { ++i; continue; }
    if (Room& r = lobby_.rooms[i]; mine && r.phase == Phase::StageSelect) { r.phase = Phase::Css; r.strike = Strike(); }   // decided meanwhile
    std::vector<std::string> pcs;
    for (const Player& p : lobby_.players)
      if (p.room == id && !is_guest(p.id)) {
        bool busy = false;
        for (const Player& q : lobby_.players) if (machine_of(q.id) == p.id) busy |= plays_now(lobby_.rooms[i], q.id) || on_results(lobby_.rooms[i], q.id);
        if (!busy) pcs.push_back(p.id);
      }
    for (const std::string& pc : pcs) leave_room(*lobby_.player(pc));
    const bool empty = std::none_of(lobby_.players.begin(), lobby_.players.end(), [&](const Player& p) { return p.room == id; });
    if (mine && empty) lobby_.rooms.erase(std::remove_if(lobby_.rooms.begin(), lobby_.rooms.end(), [&](const Room& r) { return r.id == id; }), lobby_.rooms.end());
    if (i < lobby_.rooms.size() && lobby_.rooms[i].id == id) ++i;
  }
}

void Authority::tour_settle() {
  Tournament& t = lobby_.tour;
  if (!lobby_.tournament() || !t.started) {
    t.calls.clear();
    tour_leave_rooms(false);
    if (lobby_.tournament()) tour_list();
    return;
  }
  for (size_t i = 0; i < t.list.size(); ++i)
    if (!t.list[i].ai && !lobby_.player(t.list[i].id) && !bracket()->out((int)i) && !bracket()->over) t.log.push_back({-1, (int)i, {0, 0}, false});
  const std::shared_ptr<const tour::Bracket> b = bracket();
  const auto id_of = [&](const tour::Match& m, int k) -> const std::string& { return t.list[(size_t)m.who[k]].id; };
  // Calls that are over: decided, or put back.
  t.calls.erase(std::remove_if(t.calls.begin(), t.calls.end(), [&](const tour::Call& c) {
                  const Room* r = lobby_.room(c.room);
                  if (!r || r->match != c.match || c.match >= (int)b->all.size() || !b->all[(size_t)c.match].ready()) return true;
                  for (int k = 0; k < 2; ++k)   // (put back and decided otherwise meanwhile: other players)
                    if (!r->seats[(size_t)k].player.empty() && r->seats[(size_t)k].player != id_of(b->all[(size_t)c.match], k)) return true;
                  return false;
                }), t.calls.end());
  tour_leave_rooms(!t.set.free_rooms && !b->over);
  // New ones, in the matches' order: both free, and one match at a time on a PC.
  std::vector<const tour::Match*> ready;
  for (const tour::Match& m : b->all) if (m.ready() && !t.call(m.id)) ready.push_back(&m);
  std::sort(ready.begin(), ready.end(), [](const tour::Match* x, const tour::Match* y) { return x->no < y->no; });
  for (const tour::Match* m : ready) {
    const bool ai = t.list[(size_t)m->who[0]].ai && t.list[(size_t)m->who[1]].ai;
    if (ai && !t.set.play_ai) continue;   // decided in a second (second())
    if ((t.set.at_once && (int)t.calls.size() >= t.set.at_once) || (int)lobby_.rooms.size() >= kRoomsMax) break;
    bool busy = false;
    for (const tour::Call& c : t.calls)
      for (int k = 0; k < 2; ++k)
        for (int j = 0; j < 2; ++j) busy |= machine_of(id_of(b->all[(size_t)c.match], k)) == machine_of(id_of(*m, j));
    if (busy) continue;
    Room r;
    r.id = (int)lobby_.next_room++;
    r.name = "Match " + std::to_string(m->no);
    r.match = m->id;
    r.rules = t.rules;
    r.rules.ports = 2;
    r.rules.teams = r.rules.friendly_fire = false;
    r.rules.set = (SetLength)b->set_of(*m);
    r.rules.event = -1;
    r.rules.editors = r.rules.ports_by = Editors::Owner;   // and it has none: nobody changes it
    r.rules.joining = false;
    r.rules.rotation = Rotation::WinnerStays;
    if (r.rules.special == Special::Stadium || r.rules.special == Special::Ironman) r.rules.special = Special::Melee;
    r.seats.assign(2, Seat());
    for (int k = 0; k < 2; ++k) {
      const tour::Entrant& e = t.list[(size_t)m->who[k]];
      if (!e.ai) continue;
      Seat& s = r.seats[(size_t)k];
      s.kind = SeatKind::Cpu;
      s.player = e.id;
      s.cpu_level = 9;
      s.character = e.character;
      s.costume = e.costume;
      s.team = k;
      s.ai = e.preset;
      s.ai_by = ai ? lobby_.owner : id_of(*m, 1 - k);
    }
    lobby_.rooms.push_back(r);
    tour::Call c;
    c.match = m->id;
    c.room = r.id;
    c.left = t.set.show_up > 0 ? t.set.show_up * 60 : -1;
    t.calls.push_back(c);
  }
  // The doors: both there, or standing by: in they go. Somebody who left comes back the same way, the set as it stood.
  for (tour::Call& c : t.calls) {
    Room* r = lobby_.room(c.room);
    if (!r) continue;
    const bool ai = r->seats[0].kind == SeatKind::Cpu && r->seats[1].kind == SeatKind::Cpu;
    bool in[2] = {tour_there(*r, 0), tour_there(*r, 1)};
    const bool was = c.playing;
    if (ai) c.playing = !r->runner.empty();
    else {
      if (r->phase == Phase::Css && (in[0] || c.stood[0]) && (in[1] || c.stood[1]))
        for (int k = 0; k < 2; ++k)
          if (!in[k]) { tour_enter(*r, k); r = lobby_.room(c.room); in[k] = tour_there(*r, k); }
      c.playing = in[0] && in[1];
      if (c.playing) c.stood[0] = c.stood[1] = false;
    }
    if (c.playing) c.left = -1;
    else if (was) c.left = t.set.show_up > 0 ? t.set.show_up * 60 : -1;
  }
}

// A match's room on the select: everyone in it, ready and out of the menus, its Phillip's AI here: the next game.
void Authority::tour_room(Room& r) {
  const tour::Call* c = lobby_.tour.call(r.match);
  if (!c || c->room != r.id || !c->playing) return;
  for (Seat& s : r.seats) {
    if (s.kind == SeatKind::Human) {
      const Player* p = lobby_.player(s.player);
      if (!p || p->room != r.id || !s.ready || s.character == kNone || on_results(r, s.player) || blocks_start(p->status)) return;
    } else if (is_phillip(s)) {
      const int pct = phillip_ready(r.seats, s);
      if (pct < 0) { s.ai.clear(); s.ai_by.clear(); s.ai_for.clear(); s.ai_pct = 0; }   // his AI isn't to be had: Melee's level 9 CPU plays for him
      else if (pct < 100) return;
    } else if (s.kind != SeatKind::Cpu) return;
  }
  for (const Player& p : lobby_.players) if (in_menus(r, p)) return;
  if (r.rules.set != SetLength::Off && !r.set.on()) {
    const std::vector<std::string> sides[2] = {{r.seats[0].player}, {r.seats[1].player}};
    const int team[2] = {-1, -1};
    begin_set(r, sides, team);
  }
  r.set.steps.clear();
  r.strike = Strike();
  r.pick_port = r.forced_stage = -1;
  r.phase = Phase::StageSelect;
  if (special_stage(r.rules.special) >= 0) { begin_stage(r); return; }
  if (!r.runner.empty()) {   // nobody there to choose
    std::vector<int> pool;
    if (r.set.on()) { for (int s : set_pool(r.rules, r.set)) if (!(set_barred(r.rules, r.set) >> s & 1)) pool.push_back(s); }
    else for (int s : r.rules.random_stages) if (vs_stage(s) && stage_fits(r.rules.special, s)) pool.push_back(s);
    if (pool.empty()) pool.assign(std::begin(kLegalStages), std::end(kLegalStages));
    r.forced_stage = pool[random_() % pool.size()];
    return;
  }
  if (!r.set.on()) begin_stage(r);
  tour_strikes(r);
}

void Authority::tour_strikes(Room& r) {
  if (r.match < 0 || !r.runner.empty()) return;
  if (r.phase == Phase::StageSelect && r.set.on()) {
    const std::vector<SetStep> steps = set_steps(r.rules.set, r.set);
    if (r.set.steps.size() >= steps.size()) return;
    const SetStep step = steps[r.set.steps.size()];
    if (!tour::ai_id(r.set.players[step.seat])) return;
    std::vector<int> open = set_open(r.rules, r.set), picked;
    while ((int)picked.size() < step.count && !open.empty()) {
      const size_t i = random_() % open.size();
      picked.push_back(open[i]);
      open.erase(open.begin() + (long)i);
    }
    take_step(r, step, picked);   // (and comes back here for his next)
    return;
  }
  while (r.phase == Phase::StageSelect && r.strike.on && r.seats[(size_t)r.strike.sides[r.strike.turn].front()].kind == SeatKind::Cpu) {
    Strike& s = r.strike;
    s.stages.erase(s.stages.begin() + (long)(random_() % s.stages.size()));
    if (s.stages.size() == 1) { freeze_match(r, s.stages.front()); return; }
    if (--s.left <= 0) { s.turn = 1 - s.turn; s.left = 2; }
    s.left = std::min(s.left, (int)s.stages.size() - 1);
  }
}

void Authority::tour_game(Room& r, int side) {
  Tournament& t = lobby_.tour;
  const auto c = std::find_if(t.calls.begin(), t.calls.end(), [&](const tour::Call& x) { return x.match == r.match && x.room == r.id; });
  if (c == t.calls.end()) return;   // decided meanwhile
  if (++c->games[side] < tour::games_to_win((int)r.rules.set)) return;
  tour_report(r.match, side, c->games[0], c->games[1], false);
}

Outcome Authority::second() {
  Tournament& t = lobby_.tour;
  if (!lobby_.tournament() || !t.started) return {};
  const auto b = bracket();
  if (b->over) return {};
  const size_t before = t.log.size();
  const auto draw_one = [&](const tour::Match& m) {   // as Melee decides its CPUs' matches: by their strength
    const double x = tour::strength(t.list[(size_t)m.who[0]].preset), y = tour::strength(t.list[(size_t)m.who[1]].preset);
    tour_report(m.id, (random_() % 10000) / 10000.0 * (x + y) < x ? 0 : 1, 0, 0, true);
  };
  if (!t.set.play_ai)
    for (const tour::Match& m : b->all)
      if (m.ready() && t.list[(size_t)m.who[0]].ai && t.list[(size_t)m.who[1]].ai) draw_one(m);
  for (tour::Call& c : t.calls) {
    const Room* r = lobby_.room(c.room);
    if (c.left <= 0 || c.playing || !r) continue;
    const tour::Match& m = b->all[(size_t)c.match];
    bool missing[2], held = false;
    for (int k = 0; k < 2; ++k) {
      missing[k] = !tour_there(*r, k) && !c.stood[k];
      const std::string pc = machine_of(t.list[(size_t)m.who[k]].id);
      for (const Player& p : lobby_.players)   // still in another room's match: the time waits for them
        if (const Room* o = missing[k] && machine_of(p.id) == pc ? lobby_.room(p.room) : nullptr) held |= plays_now(*o, p.id);
    }
    if (held || --c.left > 0) continue;
    if (!missing[0] && !missing[1]) draw_one(m);                                // two Phillips nobody's PC played
    else tour_report(m.id, missing[0] && missing[1] ? (m.who[0] < m.who[1] ? 0 : 1) : missing[0] ? 1 : 0, 0, 0, false);   // nobody: the better seed
  }
  if (t.log.size() == before) return {};
  settle();
  return changed();
}

Outcome Authority::tour_request(const std::string& op, const std::string& from, const json& m) {
  Tournament& t = lobby_.tour;
  const bool owner = from == lobby_.owner;
  const auto cut = [&] { return refuse("only the lobby's owner can do that"); };
  if (op == "tourSettings") {   // before the lobby is a tournament's too: they are kept with it
    if (!owner) return cut();
    if (t.started) return refuse(bracket()->over ? "start a new tournament first" : "the tournament has started");
    Tournament next = t;
    std::string why;
    if (m.count("set") && !tour_settings_from(m["set"], &next.set)) return refuse("bad tournament settings");
    if (m.count("rules") && (!rules_from(m["rules"], &next.rules, &why) || std::any_of(next.rules.random_stages.begin(), next.rules.random_stages.end(), [](int s) { return !vs_stage(s); })))
      return refuse("bad rules: " + why);
    if (m.count("rulesName") && !text(m, "rulesName", kNameMax, &next.rules_name)) return refuse("bad rules name");
    if (next.set.by_entering != t.set.by_entering)   // who plays: begun again
      next.list.erase(std::remove_if(next.list.begin(), next.list.end(), [](const tour::Entrant& e) { return !e.ai; }), next.list.end());
    if (next.set == t.set && next.rules_name == t.rules_name && rules_json(next.rules) == rules_json(t.rules)) return {};
    t = std::move(next);
    return changed();
  }
  if (!lobby_.tournament()) return refuse("this lobby has no tournament");
  if (!t.started) {
    const auto at = [&]() { std::string id; return text(m, "who", 128, &id) ? t.entrant(id) : -1; };
    const auto playing = [&] { return (int)std::count_if(t.list.begin(), t.list.end(), [](const tour::Entrant& e) { return !e.sits; }); };
    if (op == "tourEnter") {   // themselves, or anyone by the owner
      std::string who = from;
      bool on = false;
      if (m.count("who") && !text(m, "who", 128, &who)) return refuse("bad player");
      if (!flag(m, "on", &on)) return refuse("bad entry");
      if (!owner && (machine_of(who) != from || !t.set.by_entering)) return cut();
      const int i = t.entrant(who);
      if (i < 0 || t.list[(size_t)i].ai) return refuse("no such player");
      if (t.list[(size_t)i].sits == !on) return {};
      if (on && playing() >= tour::kEntrantsMax) return refuse("64 players at most");
      t.list[(size_t)i].sits = !on;
      return changed();
    }
    if (op != "tourPhillip" && op != "tourOut" && op != "tourMove" && op != "tourMix" && op != "tourAll" && op != "tourStart") return refuse("the tournament hasn't started");
    if (!owner) return cut();
    if (op == "tourPhillip") {   // "who": change him; else "n" new ones
      tour::Entrant e;
      int n = 1;
      const bool change = m.count("who") != 0;
      const int i = change ? at() : -1;
      if (change && (i < 0 || !t.list[(size_t)i].ai)) return refuse("no such Phillip");
      if (!text(m, "preset", 64, &e.preset) || e.preset.empty() || !phillip_text_ok(e.preset, "") || !number(m, "char", 0, kCharacters - 1, &e.character) ||
          !number(m, "costume", 0, costumes_of(e.character) - 1, &e.costume) || (!change && !number(m, "n", 1, 8, &n)))
        return refuse("bad Phillip");
      e.ai = true;
      if (change) {
        e.id = t.list[(size_t)i].id;
        t.list[(size_t)i] = e;
        return changed();
      }
      const int others = (int)std::count_if(t.list.begin(), t.list.end(), [](const tour::Entrant& x) { return !x.sits && !x.fill; });
      if (others + n > tour::kEntrantsMax) return refuse("64 players at most");
      auto to = std::find_if(t.list.begin(), t.list.end(), [](const tour::Entrant& x) { return x.fill || x.sits; });
      for (int k = 0; k < n; ++k) { e.id = "ai:" + std::to_string(t.next_ai++); to = t.list.insert(to, e) + 1; }
      return changed();
    }
    if (op == "tourOut") {
      const int i = at();
      if (i < 0 || !t.list[(size_t)i].ai) return refuse("no such Phillip");
      if (t.list[(size_t)i].fill) return refuse("Fill with Phillips put him here");
      t.list.erase(t.list.begin() + i);
      return changed();
    }
    if (op == "tourMove") {
      const int i = at();
      int to = 0;
      if (i < 0 || t.list[(size_t)i].sits || !number(m, "to", 0, playing() - 1, &to)) return refuse("bad place");
      if (i == to) return {};
      const tour::Entrant e = t.list[(size_t)i];
      t.list.erase(t.list.begin() + i);
      t.list.insert(t.list.begin() + to, e);
      return changed();
    }
    const auto mix = [&](int n) { for (int i = n - 1; i > 0; --i) std::swap(t.list[(size_t)i], t.list[random_() % (uint32_t)(i + 1)]); };
    if (op == "tourMix") { mix(playing()); return changed(); }
    if (op == "tourAll") {
      for (tour::Entrant& e : t.list) e.sits = false;
      return changed();
    }
    // tourStart
    tour_list();
    const int n = playing();
    if (n < tour::minimum(t.set)) return refuse("it needs " + std::to_string(tour::minimum(t.set)) + " players");
    if (n > tour::kEntrantsMax) return refuse("64 players at most");
    if (!t.set.by_hand) mix(n);
    t.list.resize((size_t)n);
    t.log.clear();
    t.calls.clear();
    t.started = true;
    ++t.serial;
    return changed();
  }
  const auto b = bracket();
  int id = -1;
  if (op == "tourStand") {   // at the doors of their match, or away from them again; two Phillips': their PC plays it
    bool on = false;
    if (!number(m, "match", 0, (int)b->all.size() - 1, &id) || !flag(m, "on", &on)) return refuse("bad match");
    const auto c = std::find_if(t.calls.begin(), t.calls.end(), [&](const tour::Call& x) { return x.match == id; });
    if (c == t.calls.end()) return refuse(b->all[(size_t)id].win >= 0 ? "that match is over" : "that match has no room yet");
    const tour::Match& x = b->all[(size_t)id];
    if (t.list[(size_t)x.who[0]].ai && t.list[(size_t)x.who[1]].ai) {
      if (!on) return {};
      if (is_guest(from)) return refuse("your PC's player does that");
      if (!lobby_.room(c->room)->runner.empty()) return refuse("another PC plays it");
      for (const tour::Call& o : t.calls)
        for (int k : b->all[(size_t)o.match].who) if (machine_of(t.list[(size_t)k].id) == from) return refuse("your own match is on");
      Player* p = lobby_.player(from);
      leave_room(*p);
      Room* r = lobby_.room(c->room);
      for (Player& q : lobby_.players) if (machine_of(q.id) == from) q.room = r->id;
      r->runner = from;
      for (Seat& s : r->seats) s.ai_by = from;
      return changed();
    }
    int side = -1;
    for (int k = 0; k < 2; ++k) if (t.list[(size_t)x.who[k]].id == from) side = k;
    if (side < 0) return refuse("only its two players go in");
    if (c->stood[side] == on || (on && tour_there(*lobby_.room(c->room), side))) return {};
    c->stood[side] = on;
    return changed();
  }
  if (op == "tourDrop") {   // out of the tournament for good
    std::string who = from;
    if (m.count("who") && !text(m, "who", 128, &who)) return refuse("bad player");
    if (!owner && machine_of(who) != from) return cut();
    const int e = t.entrant(who);
    if (e < 0 || b->out(e)) return refuse("no such player");
    if (b->over) return refuse("the tournament is over");
    t.log.push_back({-1, e, {0, 0}, false});
    return changed();
  }
  if (!owner) return cut();
  if (op == "tourResult") {
    int side = 0;
    if (!number(m, "match", 0, (int)b->all.size() - 1, &id) || !number(m, "side", 0, 1, &side)) return refuse("bad match");
    int g[2] = {0, 0};
    if (const tour::Call* c = t.call(id)) g[1 - side] = std::min(c->games[1 - side], tour::games_to_win(b->set_of(b->all[(size_t)id])) - 1);
    g[side] = tour::games_to_win(b->set_of(b->all[(size_t)id]));
    if (!tour_report(id, side, g[0], g[1], false)) return refuse("that match can't be decided now");
    return changed();
  }
  if (op == "tourUndo") {
    if (!number(m, "match", 0, (int)b->all.size() - 1, &id) || !b->may_undo(id)) return refuse("that result stays");
    t.log = b->without(id);
    return changed();
  }
  if (op == "tourNew") {
    if (!b->over) return refuse("the tournament is still going");
    t.started = false;
    t.log.clear();
    t.calls.clear();
    return changed();
  }
  return refuse("unknown request");
}

}  // namespace online::lobby
