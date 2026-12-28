// Offline test of the lobby's tournament (runtime/online/lobby_tour.cpp): whole tournaments through the owner's side,
// its players doing things at random: entering, standing by, playing their sets, leaving their room or the lobby, not
// showing up, the owner deciding, putting back and handing the lobby on.
// Run (from src/port): g++ -std=c++17 -Ithird_party tests/yougame_online/lobby_tour_test.cpp runtime/online/lobby_{state,authority,tour,bracket,iron,wire}.cpp -o tour_test && ./tour_test
// SPDX-License-Identifier: GPL-2.0-or-later
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <memory>
#include <random>
#include "../../runtime/online/lobby_authority.h"
#include "../../runtime/online/lobby_wire.h"

using namespace online::lobby;

static int g_checks = 0;
static uint32_t g_run = 0;
#define CHECK(x) do { ++g_checks; if (!(x)) { std::printf("FAILED line %d (tournament %u): %s\n", __LINE__, g_run, #x); std::exit(1); } } while (0)

static std::mt19937 g_rnd(7);
static int rnd(int n) { return (int)(g_rnd() % (uint32_t)n); }
static Outcome send(Authority& a, const std::string& from, const char* op, json fields = json::object()) {
  json m = wire::request(op, 1);
  for (auto it = fields.begin(); it != fields.end(); ++it) m[it.key()] = it.value();
  if (is_guest(from)) { m["as"] = from; return a.apply(guest_host(from), json::parse(m.dump())); }   // as their PC does
  return a.apply(from, json::parse(m.dump()));
}
static tour::Bracket bracket_of(const Tournament& t) { return *tour::Bracket::follow(nullptr, (int)t.list.size(), t.set, t.log); }

// What has to hold after everything that happens.
static void look(const Authority& a, bool text) {
  const Lobby& l = a.state();
  const Tournament& t = l.tour;
  if (text) {
    Lobby got;
    std::string why;
    const std::string s = lobby_json(l).dump();
    CHECK(s.size() < 150000);
    const bool ok = lobby_from(json::parse(s), &got, &why);
    if (!ok) std::printf("not read back: %s\n", why.c_str());
    CHECK(ok && lobby_json(got).dump() == s);
  }
  int rooms = 0;
  for (const Room& r : l.rooms) if (r.match >= 0) ++rooms;
  CHECK((int)l.rooms.size() <= kRoomsMax);
  if (!l.tournament() || !t.started) { CHECK(t.calls.empty()); return; }
  const tour::Bracket b = bracket_of(t);
  CHECK(t.set.at_once == 0 || (int)t.calls.size() <= t.set.at_once);
  std::map<std::string, int> pcs;
  std::map<int, int> of;
  for (const tour::Call& c : t.calls) {
    CHECK(++of[c.match] == 1);
    const Room* r = l.room(c.room);
    CHECK(r && r->match == c.match);
    const tour::Match& m = b.all[(size_t)c.match];
    CHECK(m.ready());
    std::string pc[2];
    for (int k = 0; k < 2; ++k) {
      const tour::Entrant& e = t.list[(size_t)m.who[k]];
      pc[k] = machine_of(e.id);
      CHECK(e.ai || l.player(e.id));
      const Seat& s = r->seats[(size_t)k];
      CHECK(s.player.empty() ? s.kind == SeatKind::Closed : s.player == e.id);
      if (e.ai) CHECK(s.kind == SeatKind::Cpu);
      if (!e.ai && s.kind == SeatKind::Human) CHECK(l.player(e.id)->room == r->id);
    }
    if (!pc[0].empty()) ++pcs[pc[0]];
    if (pc[1] != pc[0]) ++pcs[pc[1]];
    if (r->set.on())
      for (int k = 0; k < 2; ++k) {   // (its seat 0 strikes first: either of them)
        const int seat = r->set.seat_of(t.list[(size_t)m.who[k]].id);
        CHECK(seat >= 0 && r->set.wins[seat] == c.games[k]);
      }
    if (c.playing) CHECK(c.left == -1);
  }
  for (const auto& p : pcs) CHECK(p.second == 1 || p.first.compare(0, 3, "ai:") == 0);
  for (const Room& r : l.rooms) {
    if (r.match < 0) continue;
    CHECK(r.rules.editors == Editors::Owner && r.rules.ports == 2 && r.line.empty());
    if (r.phase != Phase::Css && !t.call(r.match)) CHECK(r.phase == Phase::Match);   // decided over their heads: they finish
  }
  (void)rooms;
}

// Rooms that went from the select to their match in one change: in a best of 5 the only step after a person's win is
// Phillip's pick, taken at once. The game's select has to follow that (mu_lobby_css_start, mn/mncharsel.c).
static int g_straight = 0;

// A tournament is stuck when nothing is decided for this many steps, not when it is long: 37 who all meet, two matches at
// a time, is 666 matches and 137,000 steps. The longest wait seen is printed at the end.
constexpr int kStuck = 20000;
// People stay away and the owner puts results back only up to here: after it the results only grow, so every one ends.
constexpr int kTrouble = 30000;
static int g_wait = 0;

// One player's PC does what is next in the room it is in.
static void play(Authority& a, const std::string& id) {
  const Player* p = a.state().player(id);
  if (!p || p->room < 0) return;
  const Room r = *a.state().room(p->room);
  const int port = room_port(r, id);
  const json room = {{"room", r.id}};
  auto with = [&](json f) { f["room"] = r.id; return f; };
  if (r.phase == Phase::Css) {
    for (size_t i = 0; i < r.seats.size(); ++i)
      if (is_phillip(r.seats[i]) && phillip_machine(r.seats, r.seats[i]) == id)
        send(a, id, "seat", with({{"port", (int)i}, {"action", "aiState"}, {"for", phillip_key(r.seats, r.seats[i])}, {"pct", rnd(40) ? 100 : -1}}));
    if (port < 0) return;
    if (r.seats[(size_t)port].character == kNone)
      CHECK(send(a, id, "pick", with({{"port", port}, {"char", rnd(26)}, {"costume", 0}, {"team", 0}, {"handicap", 9}})).refused.empty());
    else if (!r.seats[(size_t)port].ready) {
      send(a, id, "ready", with({{"on", true}}));
      const Room& now = *a.state().room(r.id);
      if (now.phase == Phase::Match) {
        ++g_straight;
        CHECK(r.set.on() && plays_now(now, id) && now.setup.stage >= 0);
        CHECK(std::any_of(now.set.players, now.set.players + 2, [](const std::string& p) { return tour::ai_id(p); }));
      }
    }
    return;
  }
  if (r.phase == Phase::StageSelect) {
    if (r.set.on() && r.runner.empty()) {
      const std::vector<SetStep> steps = set_steps(r.rules.set, r.set);
      CHECK(r.set.steps.size() < steps.size());
      const SetStep s = steps[r.set.steps.size()];
      CHECK(!tour::ai_id(r.set.players[s.seat]));   // his are taken at once
      if (r.set.seat_of(id) != s.seat) return;
      std::vector<int> open = set_open(r.rules, r.set);
      std::shuffle(open.begin(), open.end(), g_rnd);
      CHECK((int)open.size() >= s.count);
      CHECK(send(a, id, "setStep", with({{"step", s.index}, {"stages", std::vector<int>(open.begin(), open.begin() + s.count)}})).changed);
    } else if (r.strike.on) {
      if (port >= 0) send(a, id, "strike", with({{"stage", r.strike.stages[(size_t)rnd((int)r.strike.stages.size())]}}));
    } else {
      send(a, id, "stage", with({{"stage", 32}}));
    }
    return;
  }
  if (!plays_now(r, id) || std::find(r.back.begin(), r.back.end(), id) != r.back.end()) return;
  if (r.match >= 0) CHECK((int)r.setup.seats.size() == 2);
  if (r.match >= 0) for (const Seat& s : r.setup.seats) CHECK(s.kind == SeatKind::Human || s.kind == SeatKind::Cpu);
  const int w = (int)(std::hash<std::string>()(r.setup.match_id) & 1);
  json f = with({{"match", r.setup.match_id}});
  if (rnd(12) == 0) { f["quit"] = 1 - w; f["winners"] = json::array(); } else f["winners"] = {w};
  send(a, id, "matchEnd", f);
  if (rnd(3) == 0) send(a, id, "status", {{"status", "here"}});
}

static int run_one(uint32_t seed, int people, int phillips, const tour::Settings& set, bool wild) {
  g_run = seed;
  g_rnd.seed(seed);
  auto a = std::make_unique<Authority>([] { return (uint32_t)g_rnd(); });
  std::vector<std::string> ids = {"P0"};
  a->create("TOUR", "P0", "Player 0", 64);
  for (int i = 1; i < people; ++i) {
    const std::string host = ids[(size_t)rnd(i)];
    if (wild && guest_host(host).empty() && rnd(5) == 0 && !a->state().player(guest_id(host, 2))) {
      if (send(*a, host, "addGuest", {{"n", 2}, {"name", "Guest"}, {"color", kNoColor}, {"char", kNone}, {"costume", 0}}).changed) { ids.push_back(guest_id(host, 2)); continue; }
    }
    ids.push_back("P" + std::to_string(i));
    CHECK(send(*a, ids.back(), "hello", {{"name", "Player " + std::to_string(i)}}).changed);
  }
  CHECK(!send(*a, "P0", "tourStart").refused.empty());   // not a tournament's lobby yet
  CHECK(send(*a, "P0", "lobbySettings", {{"name", "T"}, {"max", 64}, {"roomsByOwner", false}, {"rulesByAnyone", false}, {"chat", true}, {"mode", "tournament"}}).changed);
  const Outcome so = send(*a, "P0", "tourSettings", {{"set", tour_settings_json(set)}});
  CHECK(so.refused.empty());
  if (people > 1) CHECK(!send(*a, ids[1], "tourSettings", {{"set", tour_settings_json(set)}}).refused.empty());
  for (int left = phillips; left > 0;) {
    const int n = std::min(left, 1 + rnd(8));
    CHECK(send(*a, "P0", "tourPhillip", {{"preset", rnd(2) ? "*" : "@gold"}, {"char", rnd(26)}, {"costume", 0}, {"n", n}}).changed);
    left -= n;
  }
  look(*a, true);
  if (set.by_entering) for (const std::string& id : ids) if (id != "P0" && rnd(8)) {
    const std::string pc = machine_of(id);
    CHECK(send(*a, pc, "tourEnter", {{"who", id}, {"on", true}}).changed);
  }
  if (rnd(2)) { const Tournament& t = a->state().tour; if (t.list.size() > 1 && !t.list[1].sits) send(*a, "P0", "tourMove", {{"who", t.list[1].id}, {"to", 0}}); }
  look(*a, true);
  const Outcome start = send(*a, "P0", "tourStart");
  if (!start.changed) { CHECK(start.refused.find("it needs") == 0); return -1; }
  look(*a, true);
  std::vector<std::string> lazy;
  int steps = 0, last = wild ? kTrouble : 0;   // last: the step of the last result
  size_t results = a->state().tour.log.size();
  bool over = false;
  while (!over && ++steps - last < kStuck) {
    const Lobby& l = a->state();
    const std::string owner = l.owner;
    if (steps == kTrouble) lazy.clear();   // (no time to show up set: they come in the end)
    const int k = rnd(wild ? 400 : 100);
    if (k < 3 || (!wild && k < 4)) a->second();
    if (k < 100 && k >= 3) {
      if (l.players.empty()) break;
      const Player p = l.players[(size_t)rnd((int)l.players.size())];
      bool called = false;
      if (std::find(lazy.begin(), lazy.end(), p.id) == lazy.end())
        for (const tour::Call& c : std::vector<tour::Call>(l.tour.calls)) {
          const tour::Bracket b = bracket_of(l.tour);
          if (c.match >= (int)b.all.size()) continue;
          const tour::Match& m = b.all[(size_t)c.match];
          const Room* r = l.room(c.room);
          for (int s = 0; s < 2; ++s)
            if (r && l.tour.list[(size_t)m.who[s]].id == p.id && p.room != c.room) { called = true; send(*a, p.id, "tourStand", {{"match", c.match}, {"on", true}}); break; }
          if (!called && l.tour.list[(size_t)m.who[0]].ai && l.tour.list[(size_t)m.who[1]].ai && !is_guest(p.id) && rnd(3) == 0) {
            const Room* pr = l.room(p.room);
            if (!pr || pr->match < 0) { called = true; send(*a, p.id, "tourStand", {{"match", c.match}, {"on", true}}); }
          }
          if (called) break;
        }
      if (!called) play(*a, p.id);
    } else if (k >= 100 && wild) {
      const Player p = l.players[(size_t)rnd((int)l.players.size())];
      if (k < 104) send(*a, machine_of(p.id), "leaveRoom");
      else if (k == 104 && l.players.size() > 3) { a->remove_player(machine_of(p.id)); }
      else if (k < 108) { if (rnd(6) == 0 && steps < kTrouble) lazy.push_back(p.id); }
      else if (k < 112) { for (int i = 0; i < 90; ++i) a->second(); }
      else if (k < 116) {
        const tour::Bracket b = bracket_of(l.tour);
        const int m = rnd((int)b.all.size());
        const int s = rnd(2);
        send(*a, owner, "tourResult", {{"match", m}, {"side", s}});
      } else if (k < 119 && steps < kTrouble) {
        const tour::Bracket b = bracket_of(l.tour);
        const int m = rnd((int)b.all.size());
        const bool may = b.may_undo(m);
        CHECK(send(*a, owner, "tourUndo", {{"match", m}}).changed == may);
      } else if (k == 119 && rnd(4) == 0) {
        send(*a, owner, "tourDrop", {{"who", l.tour.list[(size_t)rnd((int)l.tour.list.size())].id}});
      } else if (k < 124) {   // another game takes the lobby over from its last state
        Lobby got;
        CHECK(lobby_from(json::parse(lobby_json(l).dump()), &got, nullptr));
        const std::string next = next_owner(got, got.owner);
        if (!next.empty() && l.players.size() > 3 && rnd(3) == 0) {
          const std::string gone = got.owner;
          auto b = std::make_unique<Authority>([] { return (uint32_t)g_rnd(); });
          b->adopt(got, next);
          b->remove_player(gone);
          a = std::move(b);
        }
      } else if (k < 128) {
        CHECK(!send(*a, owner, "lobbySettings", {{"name", "T"}, {"max", 64}, {"roomsByOwner", false}, {"rulesByAnyone", false}, {"chat", true}, {"mode", "casual"}}).refused.empty());
      } else if (k < 132) {
        send(*a, p.id, "createRoom", {{"name", "Free"}, {"rules", rules_json(Rules())}, {"port", 0}});
      } else if (k < 140 && !l.rooms.empty()) {
        const Room& r = l.rooms[(size_t)rnd((int)l.rooms.size())];
        const bool closed = r.match >= 0;
        const bool there = p.room == r.id;
        const Outcome o = send(*a, p.id, "joinRoom", {{"room", r.id}, {"port", rnd(2)}});
        if (closed && !there) CHECK(!o.changed);
        else if (!closed && rnd(2)) send(*a, machine_of(p.id), "leaveRoom");
      } else if (k < 146 && !l.rooms.empty()) {
        send(*a, p.id, "joinRoom", {{"room", l.rooms[(size_t)rnd((int)l.rooms.size())].id}, {"watch", true}});
      } else if (k < 150 && p.room >= 0) {
        const Room* r = l.room(p.room);
        if (r->phase == Phase::Match) send(*a, p.id, "matchOff", {{"room", r->id}, {"match", r->setup.match_id}});
      }
    }
    if (steps % 7 == 0 || k >= 100) look(*a, steps % 91 == 0);
    if (a->state().tour.log.size() != results) {
      results = a->state().tour.log.size();
      if (steps > last) { g_wait = std::max(g_wait, steps - last); last = steps; }
    }
    if (a->state().tour.started) over = bracket_of(a->state().tour).over;
  }
  if (!over) {
    const Lobby& l = a->state();
    std::printf("stuck: nothing decided since step %d, %zu results of %zu matches, %s\n", last, results, bracket_of(l.tour).all.size(), tour_settings_json(set).dump().c_str());
    for (const Player& p : l.players) std::printf("  %s room %d status %s\n", p.id.c_str(), p.room, status_name(p.status));
    for (const tour::Call& c : l.tour.calls) {
      const Room* r = l.room(c.room);
      std::printf("  match %d room %d stood %d%d playing %d left %d games %d-%d; %s\n", c.match, c.room, c.stood[0], c.stood[1], c.playing, c.left, c.games[0], c.games[1], r ? json::parse(lobby_json(l).dump())["rooms"].dump().substr(0, 2600).c_str() : "no room");
    }
  }
  CHECK(over);
  // Everyone finishes and is put out of the matches' rooms; then the next tournament.
  for (int i = 0; i < 4000; ++i) {
    bool any = false;
    for (const Room& r : a->state().rooms) any |= r.match >= 0;
    if (!any) break;
    const Player p = a->state().players[(size_t)rnd((int)a->state().players.size())];
    if (const Room* r = a->state().room(p.room); r && r->phase == Phase::Match) play(*a, p.id);
    else send(*a, p.id, "status", {{"status", rnd(2) ? "here" : "away"}});
  }
  for (const Room& r : a->state().rooms) {
    if (r.match >= 0) {
      std::printf("left: %s\n", lobby_json(a->state())["rooms"].dump().substr(0, 2500).c_str());
      for (const Player& p : a->state().players) std::printf("  %s room %d %s\n", p.id.c_str(), p.room, status_name(p.status));
    }
    CHECK(r.match < 0);
  }
  CHECK(bracket_of(a->state().tour).champion() >= 0);
  look(*a, true);
  CHECK(send(*a, a->state().owner, "tourNew").changed);
  look(*a, true);
  CHECK(!a->state().tour.started && !a->state().tour.list.empty());
  return steps;
}

int main(int argc, char** argv) {
  const auto t0 = std::chrono::steady_clock::now();
  const int part = argc > 1 ? std::atoi(argv[1]) : 0;   // several at once: tour_test 0, tour_test 1 ...
  int runs = 0, small = 0;
  long steps = 0;
  size_t most = 0;
  const bool one = argc > 2;                            // tour_test 3 17: only its tournament 17
  for (uint32_t i = one ? (uint32_t)std::atoi(argv[2]) : 0; one ? runs + small == 0 : std::chrono::steady_clock::now() - t0 < std::chrono::seconds(40); ++i) {
    const uint32_t seed = 1000003u * (uint32_t)(part + 1) + i;
    g_rnd.seed(seed);
    tour::Settings s;
    s.format = rnd(5);
    s.reset = rnd(2); s.third = rnd(2); s.rounds = rnd(4) ? 0 : 1 + rnd(5); s.twice = rnd(4) == 0; s.pool = 3 + rnd(4); s.advance = 1 + rnd(2);
    s.after_single = rnd(2); s.by_entering = rnd(3) == 0; s.by_hand = rnd(2); s.fill = rnd(3) ? 0 : 8; s.set = rnd(4); s.longer = 1 + rnd(3);
    s.at_once = rnd(3) ? 0 : 1 + rnd(4); s.show_up = rnd(4); s.free_rooms = rnd(3) != 0; s.play_ai = rnd(3) == 0;
    if (!tour::settings_ok(s)) continue;
    const bool wild = i % 3 != 0;
    if (!wild && s.show_up == 0) s.show_up = 3;
    const int people = i % 40 == 5 ? 30 : 2 + rnd(9), ph = rnd(2) ? 0 : 1 + rnd(8);
    std::fprintf(stderr, "%u\n", i);
    const int n = run_one(seed, people, ph, s, wild);
    if (n < 0) ++small; else { ++runs; steps += n; }
  }
  CHECK(one || g_straight > 0);
  // The most there can be, all at once: 64 people with the longest names.
  g_run = 1;
  Authority a([] { return (uint32_t)g_rnd(); });
  a.create("BIG", "connection-0000000000000", std::string(kNameMax, 'W'), 64);
  for (int i = 1; i < 64; ++i) CHECK(send(a, "connection-00000000000" + std::to_string(10 + i), "hello", {{"name", std::string(kNameMax, 'W')}}).changed);
  CHECK(send(a, a.state().owner, "lobbySettings", {{"name", "T"}, {"max", 64}, {"roomsByOwner", false}, {"rulesByAnyone", false}, {"chat", true}, {"mode", "tournament"}}).changed);
  CHECK(send(a, a.state().owner, "tourStart").changed);
  most = lobby_json(a.state()).dump().size();
  CHECK(most < 150000);
  std::printf("lobby_tour_test: %d tournaments (%d too small), %ld steps, %d straight from the select to the match, %d steps the longest wait for a result, %d checks passed; 64 people: %zu bytes, %zu messages\n", runs, small, steps, g_straight, g_wait, g_checks, most, most * 4 / 3 / 600 + 1);
}
