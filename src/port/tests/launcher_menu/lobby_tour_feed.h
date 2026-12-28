// A tournament for the lobby's screens, run by the lobby's own rules (runtime/online/lobby_authority.cpp, lobby_tour.cpp):
// what this PC's player does on the screens is asked of them as the program asks it, and the others are played here.
// launcher_menu_check: LOBBY_TOUR=<people>,<Phillips>,<format 0-4>[,<set as JSON>]; steps q:<what> (step() below).
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <map>
#include <memory>
#include <random>
#include <string>
#include "../../runtime/online/lobby_authority.h"
#include "lobby_screen.h"

struct TourFeed {
  using json = nlohmann::json;
  std::mt19937 rnd{11};
  std::unique_ptr<online::lobby::Authority> a;
  std::string me = "You";
  uint32_t refused_n = 0;
  std::string refused;
  std::shared_ptr<const online::lobby::tour::Bracket> b;
  std::shared_ptr<const launcher::LobbyTour> made;
  uint64_t rev = ~0ull;
  int frames = 0;
  bool live = false;   // the others' matches go on by themselves

  std::map<std::string, int> asked;   // what this PC's player asked for, by name (step ops)
  std::function<void()> again;        // the tournament as it was opened (step reset)
  bool ask(const std::string& from, const char* op, json f = json::object()) {
    json m = {{"op", op}, {"req", 1}};
    for (auto it = f.begin(); it != f.end(); ++it) m[it.key()] = it.value();
    std::string who = from;
    if (online::lobby::is_guest(from)) { m["as"] = from; who = online::lobby::guest_host(from); }
    const online::lobby::Outcome o = a->apply(who, json::parse(m.dump()));
    if (from == me) ++asked[op];
    if (!o.refused.empty()) std::printf("refused %s %s: %s\n", who.c_str(), op, o.refused.c_str());
    if (!o.refused.empty() && who == me) { refused = o.refused; ++refused_n; }
    return o.changed;
  }
  void mode(bool on) {
    ask(a->state().owner, "lobbySettings", {{"name", "Friday Netplay"}, {"max", 64}, {"roomsByOwner", false}, {"rulesByAnyone", false}, {"chat", true}, {"mode", on ? "tournament" : "casual"}});
  }
  void open(int people, int phillips, const online::lobby::tour::Settings& set, bool mine, bool tournament) {
    if (!again) again = [=] { open(people, phillips, set, mine, tournament); };
    rev = ~0ull; b.reset(); made.reset();
    static const char* const names[] = {"You", "Ann", "Bob", "Dee", "Jo", "Kim", "Lu", "Eve", "Fay", "Gus", "Hal", "Cid", "Max", "Ned", "Oli", "Pia"};
    a = std::make_unique<online::lobby::Authority>([this] { return (uint32_t)rnd(); });
    const std::string owner = mine ? me : "Ann";
    a->create("K7M2QX", owner, owner, 64);
    for (int i = 0; i < people; ++i) {
      const std::string n = i < 16 ? names[i] : "Player " + std::to_string(i + 1);
      if (n != owner) ask(n, "hello", {{"name", n}});
      ask(n, "profile", {{"color", online::lobby::kNoColor}, {"char", (i * 7 + 2) % 26}, {"costume", i % 4}});
    }
    if (!tournament) return;
    mode(true);
    ask(owner, "tourSettings", {{"set", online::lobby::tour_settings_json(set)}});
    for (int i = 0; i < phillips; ++i) ask(owner, "tourPhillip", {{"preset", i % 3 ? "@master" : "*"}, {"char", (i * 5 + 1) % 26}, {"costume", 0}, {"n", 1}});
  }
  // The others' matches: one of them decided. mine: this PC's player's too.
  bool decide(bool mine) {
    const auto& t = a->state().tour;
    if (!t.started || !bracket()) return false;
    std::vector<int> l;
    for (const auto& m : b->all) if (m.ready() && (mine || (t.list[(size_t)m.who[0]].id != me && t.list[(size_t)m.who[1]].id != me))) l.push_back(m.id);
    if (l.empty()) return false;
    return ask(a->state().owner, "tourResult", {{"match", l[rnd() % l.size()]}, {"side", (int)(rnd() % 2)}});
  }
  const online::lobby::tour::Bracket* bracket() {
    const auto& t = a->state().tour;
    b = t.started ? online::lobby::tour::Bracket::follow(b, (int)t.list.size(), t.set, t.log) : nullptr;
    return b.get();
  }
  // reset, ops; start; result (one match of others), mine:<side> this player's, all (to the end), others (all but this player's),
  // stand:<n> / the others stand by; play (the others go to their doors and play), live, second:<n>, undo.
  void step(const std::string& k) {
    const auto& t = a->state().tour;
    if (k == "start") ask(a->state().owner, "tourStart");
    else if (k == "result") decide(false);
    else if (k == "reset") again();
    else if (k == "ops") for (const auto& x : asked) std::printf("asked %s %d\n", x.first.c_str(), x.second);
    else if (k == "live") live = !live;
    else if (k == "others") for (int i = 0; i < 2000 && decide(false); ++i) {}
    else if (k == "all") for (int i = 0; i < 2000 && decide(true); ++i) {}
    else if (k.rfind("mine:", 0) == 0) {
      if (bracket()) for (const auto& m : b->all) for (int s = 0; s < 2; ++s)
        if (m.ready() && t.list[(size_t)m.who[s]].id == me) { ask(a->state().owner, "tourResult", {{"match", m.id}, {"side", k.back() == '1' ? s : 1 - s}}); return; }
    } else if (k == "play") {
      if (bracket()) for (const online::lobby::tour::Call& c : std::vector<online::lobby::tour::Call>(t.calls))
        for (int w : b->all[(size_t)c.match].who) if (const auto e = t.list[(size_t)w]; !e.ai && e.id != me && !c.playing) ask(e.id, "tourStand", {{"match", c.match}, {"on", true}});
    } else if (k.rfind("second:", 0) == 0) for (int n = std::atoi(k.c_str() + 7); n > 0; --n) a->second();
    else std::printf("unknown step q:%s\n", k.c_str());
  }
  void frame() {
    if (!live || !a) return;
    if (++frames % 60 == 0) a->second();
    if (frames % 150 == 0) step("play");
    if (frames % 200 == 0) step("result");
  }
  launcher::LobbyView view() {
    using namespace launcher;
    const online::lobby::Lobby& l = a->state();
    LobbyView v;
    v.state = LobbyView::Open;
    v.code = l.code;
    v.owner = l.owner == me;
    v.settings.name = l.name; v.settings.max_players = 16; v.settings.chat = l.chat; v.settings.tournament = l.tournament();
    v.refused = refused; v.refused_n = refused_n;
    v.group_leader = true;
    for (const auto& p : l.players) {
      LobbyView::Player o;
      o.id = p.id; o.name = p.name; o.me = p.id == me; o.owner = p.id == l.owner; o.room = p.room; o.guest = online::lobby::is_guest(p.id);
      o.character = p.character; o.costume = p.costume;
      o.group = online::lobby::machine_of(p.id);
      if (const auto* r = l.room(p.room)) o.playing = r->match >= 0;
      v.players.push_back(o);
      if (online::lobby::machine_of(p.id) == me) {
        LobbyView::Member m;
        m.id = p.id; m.name = p.name; m.me = m.leader = o.me; m.local = o.me ? 0 : (int)v.group.size() + 1; m.controller = m.local ? m.local - 1 : 0; m.character = o.character; m.costume = o.costume; m.room = p.room;
        v.group.push_back(m);
      }
      if (o.me) v.my_room = p.room;
    }
    for (const auto& r : l.rooms) {
      LobbyView::Room o;
      o.id = r.id; o.name = r.name; o.match = r.match; o.ports = r.rules.ports; o.stocks = r.rules.stocks; o.minutes = r.rules.time_minutes; o.phase = (int)r.phase; o.spectators = r.rules.spectators;
      for (size_t i = 0; i < r.seats.size() && (int)i < o.ports; ++i) {
        LobbyView::Seat s;
        s.id = r.seats[i].player; s.port = (int)i; s.there = r.seats[i].kind == online::lobby::SeatKind::Human || r.seats[i].kind == online::lobby::SeatKind::Cpu;
        if (const auto* p = l.player(s.id)) s.name = p->name;
        s.character = r.seats[i].character; s.costume = r.seats[i].costume; s.me = s.id == me;
        o.seats.push_back(s);
        o.port_kinds.push_back(s.there ? 1 : 0);
      }
      o.mine = r.id == v.my_room;
      v.rooms.push_back(o);
    }
    if (l.tournament()) {
      if (rev != l.rev) {
        rev = l.rev;
        auto q = std::make_shared<LobbyTour>();
        q->set = l.tour.set; q->rules_name = l.tour.rules_name; q->list = l.tour.list; q->calls = l.tour.calls; q->started = l.tour.started; q->serial = l.tour.serial;
        bracket();
        q->b = b;
        made = q;
      }
      v.tour = made;
    }
    return v;
  }
  void bind(launcher::LobbyAccess& e) {
    using namespace launcher;
    e.view = [this] { frame(); return view(); };
    e.create = [this](const LobbySettingsView& s) {
      open(12, 0, s.tour ? s.tour->set : online::lobby::tour::Settings(), true, s.tournament);
      return std::string();
    };
    e.change_settings = [this](const LobbySettingsView& s) { mode(s.tournament); if (s.tour) ask(me, "tourSettings", {{"set", online::lobby::tour_settings_json(s.tour->set)}}); };
    e.tour_settings = [this](const LobbyTourChoice& c) { ask(me, "tourSettings", {{"set", online::lobby::tour_settings_json(c.set)}}); };
    e.tour = [this](const char* op) { ask(me, op); };
    e.tour_who = [this](const char* op, const std::string& who) { ask(me, op, {{"who", who}}); };
    e.tour_enter = [this](const std::string& who, bool on) { ask(me, "tourEnter", {{"who", who}, {"on", on}}); };
    e.tour_move = [this](const std::string& who, int to) { ask(me, "tourMove", {{"who", who}, {"to", to}}); };
    e.tour_phillip = [this](const std::string& who, const std::string& preset, int ch, int costume, int n) {
      json f = {{"preset", preset}, {"char", ch}, {"costume", costume}, {"n", n}};
      if (!who.empty()) f["who"] = who;
      ask(me, "tourPhillip", f);
    };
    e.tour_stand = [this](int match, bool on, const std::string& as) { ask(as.empty() || !online::lobby::is_guest(as) ? me : as, "tourStand", {{"match", match}, {"on", on}}); };
    e.tour_result = [this](int match, int side) { ask(me, "tourResult", {{"match", match}, {"side", side}}); };
    e.tour_undo = [this](int match) { ask(me, "tourUndo", {{"match", match}}); };
    e.enter_select = [] { std::printf("to the room's select\n"); };
    e.join_room = [this](int room, int port) { json f = {{"room", room}}; if (port == -2) f["watch"] = true; else if (port >= 0) f["port"] = port; ask(me, "joinRoom", f); };
  }
};
