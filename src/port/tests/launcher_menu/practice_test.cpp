// app/launcher/lobby_practice: settings, buttons, who is picked, the notice. From src/port:
// g++ -std=c++17 -Iapp/launcher -Ithird_party tests/launcher_menu/practice_test.cpp app/launcher/lobby_practice.cpp
// With a path as its argument: events.c's table is compared with ours.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "lobby_practice.h"
#include <cstdio>
#include <fstream>
#include <regex>
#include <sstream>
using namespace launcher::practice;
static int bad = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++bad; } } while (0)

static Caller::Go run(Caller& c, const LobbySees& v, int frames, bool held = false, int* took = nullptr) {
  for (int i = 0; i < frames; ++i) if (const Caller::Go g = c.step(v, held)) { if (took) *took = i + 1; return g; }
  return Caller::Stay;
}

static void events_c(const char* path) {
  std::ifstream f(path);
  std::stringstream ss; ss << f.rdbuf();
  const std::string s = ss.str();
  CHECK(!s.empty());
  static const char* const pages[3] = {"Minigames_Events", "General_Events", "CharacterSpecific_Events"};
  int total = 0;
  for (int p = 0; p < 3; ++p) {
    const size_t at = s.find(std::string("EventDesc *") + pages[p] + "[]"), end = s.find("};", at);
    CHECK(at != std::string::npos);
    const std::string body = s.substr(at, end - at);
    std::regex ref("&(\\w+)");
    int place = 0;
    for (std::sregex_iterator it(body.begin(), body.end(), ref), none; it != none; ++it, ++place, ++total) {
      const size_t d = s.find("EventDesc " + (*it)[1].str() + " = {"), e = s.find("\n};", d);
      const std::string desc = s.substr(d, e - d);
      const int i = event_at(p, place);
      CHECK(i >= 0);
      if (i < 0) continue;
      std::smatch m;
      std::regex_search(desc, m, std::regex("eventName = \"([^\"\\\\]*?) *\\\\n"));
      if (m[1].str() != event(i).name) { std::printf("page %d place %d: %s, ours %s\n", p, place, m[1].str().c_str(), event(i).name); ++bad; }
      CHECK((desc.find("cpuKind = -1") != std::string::npos) == (event(i).opponent < 0));
      CHECK((desc.find("SLCHRKIND_TRAINING") != std::string::npos) == (event(i).opponent == kPickOpponent));
      CHECK((desc.find(".stage = -1") != std::string::npos) == event(i).stage);
      const size_t h = desc.find(".hmn ="), c = desc.find(".cpu =");
      auto count = [&](size_t a) {
        const std::string part = desc.substr(a, desc.find_first_of(",}", a) - a);
        int n = 0;
        for (size_t q = part.find("CSSID_"); q != std::string::npos; q = part.find("CSSID_", q + 1)) ++n;
        return n;
      };
      auto ones = [](uint32_t v) { int n = 0; for (; v; v &= v - 1) ++n; return n; };
      CHECK(count(h) == ones(event(i).players));
      if (event(i).opponent == kPickOpponent) CHECK(count(c) == ones(event(i).opponents));
    }
  }
  CHECK(total == kEvents);
}

// A fighter behind the window: more see-through over 10 frames, for 20 more after they leave, then back.
static void behind() {
  Window w;
  for (int i = 0; i < Window::kFade; ++i) { CHECK(w.under == i); w.behind(true); }
  CHECK(w.seen() == 1);
  for (int i = 0; i < 5; ++i) { w.behind(true); w.behind(false); CHECK(w.seen() == 1); }   // at its edge: no flicker
  for (int i = 0; i < Window::kLinger - 2; ++i) { w.behind(false); CHECK(w.seen() == 1); }
  for (int i = 0; i < Window::kFade; ++i) w.behind(false);
  CHECK(w.seen() == 0);
  Caller c;   // and the caller's own step runs it
  LobbySees v; v.open = true;
  for (int i = 0; i < Window::kFade; ++i) c.step(v, false, LiveSees(), true);
  CHECK(c.window().seen() == 1);
}

// Out of the line by themselves (the spectate window's Y): told. Onto a port, or the match's end over that window: not so.
static void line_left() {
  LobbySees v; v.open = true; v.room = 1; v.room_name = "Room 1"; v.line = 2;
  { Caller c; run(c, v, 5); LobbySees w = v; w.line = 0; run(c, w, 40);
    CHECK(c.notice().kind == Notice::Line && c.notice().say == "You left\nthe line." && c.notice().title == "Room 1" && !c.notice().calls); }
  { Caller c; run(c, v, 5); LobbySees w = v; w.line = 0; w.port = true; run(c, w, 40); CHECK(c.notice().kind == Notice::None); }
  { Caller c; LobbySees w = v; w.window = w.match = true; run(c, w, 40); const Notice::Kind k = c.notice().kind; w.match = false; run(c, w, 400);
    CHECK(k != Notice::Over && c.notice().kind == Notice::None && c.window().in == 0); }
}

int main(int argc, char** argv) {
  behind();
  line_left();
  if (argc > 1) events_c(argv[1]);
  // settings
  Settings s;
  CHECK(from_json("").event == 0 && from_json("{\"buttons\":256}").buttons == 0x10);
  s.buttons = 0x410; s.event = 5; s.opponent = Opponent::Set; s.set = {20, 2, {}}; s.last = {9, 1, "Bob\xC3"};
  Settings t = from_json(to_json(s));
  CHECK(t.buttons == 0x410 && t.event == 5 && t.opponent == Opponent::Set && t.set.character == 20 && t.set.costume == 2 && t.last.character == 9);
  s.event = kEventList;
  CHECK(from_json(to_json(s)).event == kEventList);
  CHECK(save("practice_test_tmp.ini", s) && load("practice_test_tmp.ini").event == kEventList);
  std::remove("lobby_practice.json");
  // buttons
  CHECK(buttons_name(0x410) == "Z+X" && buttons_name(0x58) == "L+Z+D-Up");
  CHECK(!buttons_ok(0x100) && buttons_ok(0x110) && !buttons_ok(0xF10) && !buttons_ok(0));
  Combo c;
  CHECK(!c.step(0x10, 0x10) && !c.step(0, 0x10) && c.step(0x10, 0x10) && !c.step(0x10, 0x10));
  Combo d;
  d.step(0, 0x410);
  CHECK(!d.step(0x400, 0x410) && d.step(0x410, 0x410));
  Listen l;
  l.start();
  CHECK(l.step(0x100) == Listen::Waiting && l.got == 0);   // the A that opened it
  l.step(0); l.step(0x10); l.step(0x410); l.step(0x400);
  Listen::Result r = Listen::Waiting;
  for (int i = 0; i < 20 && !r; ++i) r = l.step(0);
  CHECK(r == Listen::Done && l.got == 0x410);
  l.start(); l.step(0); l.step(0x100); r = Listen::Waiting;
  for (int i = 0; i < 20 && !r; ++i) r = l.step(0);
  CHECK(r == Listen::NeedsTrigger);
  l.start(); int n = 0;
  while (!l.step(0)) ++n;
  CHECK(n == 300);
  l.start(); l.step(0); l.step(0x1F7F);
  CHECK(button_count(l.got) == 3);
  // who
  s = Settings();
  CHECK(rival(s, &event(0)).kind == Rival::Pick);
  s.last = {9, 0, "Bob"};
  CHECK(rival(s, &event(0)).kind == Rival::Known && rival(s, &event(0)).why == "last fought: Bob");
  CHECK(rival(s, &event(event_index("Wavedash Training"))).kind == Rival::Nobody);
  CHECK(rival(s, &event(event_index("SDI Training"))).character == 2);
  CHECK(rival(s, &event(event_index("Edgeguard Training"))).kind == Rival::Known);
  s.last.character = 15;
  CHECK(rival(s, &event(event_index("Edgeguard Training"))).kind == Rival::Pick);
  CHECK(!can_play(nullptr, -1) && can_play(&event(event_index("Waveshine SDI")), 19) && !can_play(&event(event_index("Float Cancel Training")), 2));
  // the notice: the line, then the turn
  LobbySees v;
  v.open = true; v.room = 1; v.room_name = "Room 1"; v.line = 2;
  Caller k;
  CHECK(run(k, v, 100) == Caller::Stay && k.notice().kind == Notice::None);   // nothing for where they were already
  v.line = 1; run(k, v, 20);
  CHECK(k.notice().kind == Notice::Line && k.notice().say == "You're next\nin line." && k.notice().title == "Room 1");
  run(k, v, 260);
  CHECK(k.notice().kind == Notice::None);
  v.line = 0; v.playing = true; v.opponent = {9, 1, "Bob"};
  int took = 0;
  CHECK(run(k, v, 2000, false, &took) == Caller::Room);
  CHECK(took == Caller::kOpen + Caller::kCount + 0 || took == Caller::kOpen + Caller::kCount + 1);
  CHECK(k.notice().say == "Your match\nwith Bob" && k.notice().face == 9);
  // held since before it came up: not until let go once
  k.reset(); v.playing = false; v.line = 1;
  run(k, v, 5, true); v.playing = true; v.line = 0;
  CHECK(run(k, v, 200, true) == Caller::Stay);
  run(k, v, 1);
  CHECK(run(k, v, 60, true, &took) == Caller::Room && took <= 46);
  // the match goes away again (they left): the notice closes
  k.reset(); v.playing = true; run(k, v, 60); v.playing = false; run(k, v, 20);
  CHECK(k.notice().kind == Notice::None && k.leaving() == Caller::Room);
  // an invitation in the lobby, gone when withdrawn
  LobbySees w; w.open = true;
  k.reset(); run(k, w, 5);
  w.invite = "kim"; w.invite_name = "Kim";
  run(k, w, 30);
  CHECK(k.notice().kind == Notice::Invite && k.notice().say == "Kim\ninvites you" && k.leaving() == Caller::Lobby);
  CHECK(run(k, w, 700) == Caller::Lobby);
  k.reset(); run(k, w, 30); w.invite.clear(); run(k, w, 20);
  CHECK(k.notice().kind == Notice::None);
  // the group goes into a room without them: to the lobby's page, where they pick a port
  {
    LobbySees g; g.open = true;
    k.reset(); run(k, g, 5);
    g.join = "Room 2"; run(k, g, 30);
    CHECK(k.notice().kind == Notice::Invite && k.notice().title == "Room 2" && k.notice().face == -1);
    CHECK(run(k, g, 700) == Caller::Lobby);
    k.reset(); run(k, g, 30); g.join.clear(); run(k, g, 20);
    CHECK(k.notice().kind == Notice::None);
  }
  // a match over an invitation
  k.reset(); w.invite = "kim"; run(k, w, 30); w.room = 1; w.room_name = "Room 1"; w.playing = true; run(k, w, 40);
  CHECK(k.notice().kind == Notice::Turn);
  w.open = false;
  CHECK(k.step(w, false) == Caller::Lobby);
  // ---- the window: the room's match, and what it turns into
  {
    using L = LiveSees;
    const auto go = [&](Caller& c, const LobbySees& s, const L& l, int n, bool held = false, int* at = nullptr) {
      for (int i = 0; i < n; ++i) if (const Caller::Go g = c.step(s, held, l)) { if (at) *at = i + 1; return g; }
      return Caller::Stay;
    };
    LobbySees r; r.open = true; r.room = 1; r.room_name = "Room 1"; r.match = true;
    L on; on.ready = true; on.names = "Ann vs Bob";
    L over = on; over.over = true; over.won = "Bob wins";
    Caller c;
    go(c, r, L(), 30);
    CHECK(c.window().in == 0 && c.window().room() == 0);
    go(c, r, on, 10);   // Training CE's parts first, the window after them
    CHECK(c.window().room() == 1 && c.window().slide() < 0.2f && c.window().label == "Ann vs Bob" && c.window().note == 0);
    go(c, r, on, 8);
    CHECK(c.window().slide() == 1);
    // Watching only: who won, then the match is over. Nobody has to go; it goes away by itself.
    go(c, r, over, 40);
    CHECK(c.window().label == "Bob wins" && c.window().old == "Ann vs Bob" && c.window().note == 0);
    r.match = false;
    go(c, r, over, 60);
    CHECK(c.notice().kind == Notice::Over && c.notice().offers && !c.notice().calls && c.window().note == Window::kFade && c.window().label == "Bob wins");
    { Caller h = c; int at = 0; go(h, r, over, 1); CHECK(go(h, r, over, 100, true, &at) == Caller::Room && at <= 46); }
    { Caller h = c; CHECK(go(h, r, over, 1500) == Caller::Stay && h.window().in == 0 && h.notice().kind == Notice::None); }
    { // the next match's picture: back to it
      Caller h = c; LobbySees m = r; m.match = true; L next = on; next.names = "Ann vs Cid";
      go(h, m, over, 30); CHECK(h.notice().kind == Notice::Over);
      go(h, m, next, 30);
      CHECK(h.notice().kind == Notice::None && h.window().note == 0 && h.window().in == Window::kAll && h.window().label == "Ann vs Cid"); }
    // The room moves its line within the settling time: the place is told once, with the new number.
    { Caller h; LobbySees q = r; q.match = true; q.line = 2; go(h, q, on, 60); q.match = false; go(h, q, over, 5); q.line = 1; go(h, q, over, 90);
      CHECK(h.notice().kind == Notice::Over && h.notice().offers && h.notice().say == "Match over.\nYou're next.");
      go(h, q, over, 700); CHECK(h.notice().kind == Notice::None && h.window().in == 0); }
    // The same place after a match (a longer line).
    { Caller h; LobbySees q = r; q.match = true; q.line = 3; go(h, q, on, 60); q.match = false; go(h, q, over, 100);
      CHECK(h.notice().kind == Notice::Over && h.notice().say == "Match over.\nYou're 3rd.");
      q.line = 1; go(h, q, over, 5); CHECK(h.notice().kind == Notice::Over && h.notice().say == "Match over.\nYou're next."); }
    // Someone stays on the results: told once the picture is over, not again when the room leaves the match, and again
    // after the next one.
    { Caller h; LobbySees q = r; q.match = true; go(h, q, on, 60); go(h, q, over, 100);
      CHECK(h.notice().kind == Notice::Over && h.notice().offers && h.window().note == Window::kFade && h.window().label == "Bob wins");
      go(h, q, over, 800); CHECK(h.notice().kind == Notice::None && h.window().in == 0);
      q.match = false; go(h, q, over, 400); CHECK(h.notice().kind == Notice::None && h.window().in == 0);
      q.match = true; go(h, q, on, 60); CHECK(h.window().in == Window::kAll && h.window().note == 0);
      q.match = false; go(h, q, over, 120); CHECK(h.notice().kind == Notice::Over); }
    // The picture never gets the game's end (the casting PC left the match first): told all the same, and it stays up.
    { Caller h; LobbySees q = r; q.match = true; go(h, q, on, 60); q.match = false; go(h, q, on, 170); CHECK(h.window().note == 0);
      go(h, q, on, 60); CHECK(h.notice().kind == Notice::Over && !h.notice().closing && h.window().note == Window::kFade);
      { Caller m = h; int at = 0; CHECK(go(m, q, on, 100, true, &at) == Caller::Room && at <= 46); }
      go(h, q, on, 700); CHECK(h.notice().kind == Notice::None && h.window().in == 0); }
    // The turn: "Bob wins" first, then the ten seconds, all of them.
    { Caller h; LobbySees q = r; q.match = true; q.line = 1; go(h, q, on, 60); go(h, q, over, 10);
      q.match = false; q.line = 0; q.playing = true; q.opponent = {9, 1, "Bob"}; int at = 0;
      go(h, q, over, 30); CHECK(h.window().note == 0 && h.window().label == "Bob wins");
      CHECK(go(h, q, over, 2000, false, &at) == Caller::Room && at >= Caller::kCount && at < Caller::kCount + 90 && h.notice().say == "Your match\nwith Bob"); }
    // The room is done before the picture is (it comes late): the notice waits, three seconds at most.
    { Caller h; LobbySees q = r; q.match = true; q.line = 1; go(h, q, on, 60); q.match = false; q.line = 0; q.playing = true;
      go(h, q, on, 170); CHECK(h.window().note == 0); go(h, q, on, 30); CHECK(h.window().note == Window::kFade && h.notice().calls); }
    // Doubles: the group is up together; a member who was playing already is not news.
    { Caller h; LobbySees q = r; go(h, q, L(), 5); q.playing = true; q.mate = "Kim"; q.mate_in = true; q.opponent = {2, 0, "Gus"};
      go(h, q, L(), 40); CHECK(h.notice().say == "You and Kim\nare up." && h.notice().calls && h.window().in == Window::kAll && h.window().note == Window::kFade && h.window().label == "Room 1");
      Caller g; LobbySees w2 = r; w2.mate_in = true; go(g, w2, L(), 5); w2.playing = true; w2.mate = "Kim"; w2.opponent = {2, 0, "Gus"};
      go(g, w2, L(), 40); CHECK(g.notice().say == "Your match\nwith Gus"); }
    // Between a set's games nothing is said; the window comes and goes.
    { Caller h; LobbySees q = r; q.match = q.set = true; go(h, q, on, 60); q.match = false; go(h, q, over, 400);
      CHECK(h.notice().kind == Notice::None && h.window().in == 0);
      q.match = true; go(h, q, on, 60); go(h, q, over, 200); CHECK(h.notice().kind == Notice::None);
      q.match = false; go(h, q, over, 60); q.set = false; go(h, q, over, 60); CHECK(h.notice().kind == Notice::Over); }   // the set is over
    // News during a match, and back to the match.
    { Caller h; LobbySees q = r; q.match = true; q.line = 2; go(h, q, on, 60); q.line = 1; go(h, q, on, 30);
      CHECK(h.notice().kind == Notice::Line && h.window().note == Window::kFade && h.window().label == "Room 1");
      go(h, q, on, 260); CHECK(h.window().note == 0 && h.window().in == Window::kAll && h.window().label == "Ann vs Bob"); }
    // No picture came (the user's log, 2026-12-22): the match's end is told all the same. Out of the room: told so.
    { Caller h; LobbySees q = r; q.match = true; go(h, q, L(), 30); q.match = false; go(h, q, L(), 100); CHECK(h.notice().kind == Notice::Over && h.window().in == Window::kAll);
      q.room = -1; go(h, q, L(), 30); CHECK(h.notice().kind == Notice::Out && h.notice().title == "Room 1" && h.leaving() == Caller::Lobby); }
    // An invitation in a room: offered, never forced; held, it goes to the lobby. The match's end waits behind it.
    { Caller h; LobbySees q = r; q.match = true; go(h, q, L(), 5); q.invite = "kim"; q.invite_name = "Kim"; go(h, q, L(), 30);
      CHECK(h.notice().kind == Notice::Invite && h.notice().offers && !h.notice().calls && h.leaving() == Caller::Room);
      { Caller m = h; int at = 0; go(m, q, L(), 1); CHECK(go(m, q, L(), 100, true, &at) == Caller::Lobby && at <= 46); }
      { Caller m = h; CHECK(go(m, q, L(), 1500) == Caller::Stay && m.window().in == 0); }
      { Caller m = h; LobbySees t = q; t.playing = true; go(m, t, L(), 40); CHECK(m.notice().kind == Notice::Turn && m.notice().calls); }
      q.match = false; go(h, q, L(), 60); CHECK(h.notice().kind == Notice::Invite);
      go(h, q, L(), 600); CHECK(h.notice().kind == Notice::Over); }
  }
  // A tournament match called while they practise: counts down in a room too, always to the lobby's page.
  for (int room = -1; room < 1; ++room) {
    LobbySees q; q.open = true; q.room = room; if (room >= 0) q.room_name = "Room 1";
    Caller c; run(c, q, 60);
    CHECK(c.notice().kind == Notice::None);
    q.tour = 7; q.tour_left = 180; q.tour_face = {2, 0, "Dee"};
    q.invite = "kim"; q.invite_name = "Kim";   // comes after it
    run(c, q, 30);
    CHECK(c.notice().kind == Notice::Invite && c.notice().calls && !c.notice().offers && c.notice().title == "Tournament" && c.notice().say == "Your match\nwith Dee" && c.notice().face == 2);
    CHECK(c.leaving() == Caller::Lobby);
    int at = 0;
    CHECK(run(c, q, 700, false, &at) == Caller::Lobby && at > 500);
    Caller d; run(d, q, 60);                   // they said Not yet, then practise: nothing until a minute is left
    CHECK(d.notice().kind == Notice::None);
    q.tour_left = 60; run(d, q, 30);
    CHECK(d.notice().title == "Tournament" && d.notice().calls);
    { Caller m = d; LobbySees t = q; t.tour = t.tour_left = -1; t.invite.clear(); run(m, t, 40); CHECK(m.notice().kind == Notice::None); }   // decided meanwhile
    { Caller m = d; for (int s = 59; s > 52; --s) { q.tour_left = s; CHECK(run(m, q, 60) == Caller::Stay); } CHECK(m.notice().count > 0 && m.notice().count < 250); }   // told once
  }
  // L+R+A, L+R+B, L+R+Y.
  {
    constexpr uint16_t L = 0x40, R = 0x20, A = 0x100, B = 0x200, Y = 0x800, START = 0x1000, DOWN = 4;
    const uint16_t own[3] = {0x10, L | R | A | DOWN, 0};
    struct Go { RoomKeys k; int ready = 0, off = 0, zoom = 0; } g;
    auto hold = [&](Go& q, uint16_t h, int n, int busy = 0, const uint16_t* o = nullptr) {
      for (int i = 0; i < n; ++i) { const RoomKeys::Press p = q.k.step(h, busy, o ? o : own, 3); q.ready += p == RoomKeys::Ready; q.off += p == RoomKeys::NotReady; q.zoom += p == RoomKeys::Zoom; } };
    { Go q = g; hold(q, L | R | A, 60); CHECK(q.ready == 0); }                       // held as it begins
    hold(g, 0, 2);
    { Go q = g; hold(q, L | R, 5); hold(q, L | R | A, 3); CHECK(q.ready == 0); hold(q, L | R, 3); CHECK(q.ready == 1); hold(q, L | R | A, 60); CHECK(q.ready == 2); hold(q, 0, 9); CHECK(q.ready == 2); }
    { Go q = g; hold(q, L | R | B, 3); hold(q, 0, 3); CHECK(q.off == 1 && q.ready == 0); }
    { Go q = g; hold(q, L | R | Y, 40); CHECK(q.zoom == 1); hold(q, L | R, 2); hold(q, L | R | Y, 1); CHECK(q.zoom == 2); }
    { Go q = g; hold(q, L | R | A, 4); hold(q, L | R | A | START, 40); hold(q, 0, 5); CHECK(q.ready == 0); }   // leaves the event
    { Go q = g; hold(q, L | R | A, 4); hold(q, L | R | A | DOWN, 40); hold(q, 0, 5); CHECK(q.ready == 0); }    // the in-game menu
    { Go q = g; hold(q, L | R | A, 4); hold(q, L | R | DOWN, 1); hold(q, 0, 5); CHECK(q.ready == 0); }
    { Go q = g; hold(q, L | R | A, 4); hold(q, L | R | A | B, 4); hold(q, 0, 5); CHECK(q.ready == 0 && q.off == 0); }
    { Go q = g; hold(q, L | A, 40); hold(q, R | Y, 40); CHECK(q.ready + q.zoom == 0); }
    { Go q = g; hold(q, L | R | A, 40, RoomKeys::Menu); hold(q, 0, 2); hold(q, L | R | Y, 2, RoomKeys::Menu); CHECK(q.ready == 0 && q.zoom == 1); }
    for (int busy : {RoomKeys::Menu | RoomKeys::Editor, (int)RoomKeys::Still, (int)RoomKeys::Camera}) {
      Go q = g; for (uint16_t b : {A, B, Y}) { hold(q, L | R | b, 30, busy); hold(q, 0, 2, busy); } CHECK(q.ready + q.off + q.zoom == 0); }
    { Go q = g; const uint16_t same[3] = {L | R | A, 0, L | R | Y}; hold(q, L | R | A, 30, 0, same); hold(q, 0, 2, 0, same); hold(q, L | R | Y, 30, 0, same); hold(q, 0, 2); hold(q, L | R | B, 30, 0, same); CHECK(q.ready == 0 && q.zoom == 0 && q.off == 1); }
  }
  // The room in the window between its matches, and the window big.
  {
    LobbySees r; r.open = true; r.room = 1; r.room_name = "Room 1"; r.select = r.keys = true;
    auto L = [](bool ready = false, bool over = false) { LiveSees v; v.ready = ready; v.over = over; v.names = "Ann vs Bob"; v.won = "Bob wins"; return v; };
    auto go = [](Caller& c, const LobbySees& v, const LiveSees& live, int frames) { for (int i = 0; i < frames; ++i) if (const Caller::Go g = c.step(v, false, live)) return g; return Caller::Stay; };
    Caller c; go(c, r, L(), 60);
    CHECK(c.window().in == Window::kAll && c.window().match == 0 && c.window().note == 0 && c.window().label == "Room 1");
    c.bigger(); go(c, r, L(), 5); CHECK(c.window().zoom == 5 && c.window().label == "L+R+Y: smaller"); go(c, r, L(), 200); CHECK(c.window().zoom == 10 && c.window().label == "Room 1");
    c.say("Not yet: 2nd in line", "x"); CHECK(c.window().said > 0 && c.notice().kind == Notice::None); go(c, r, L(), 160); CHECK(c.window().said == 0);
    // The match begins, big: it stays big, and the picture comes over the room when it is there.
    LobbySees m = r; m.match = true; go(c, m, L(), 120); CHECK(c.window().match == 0 && c.window().zoom == 10);
    go(c, m, L(true), 30); CHECK(c.window().match == Window::kFade && c.window().zoom == 10 && c.window().label == "Ann vs Bob");
    go(c, m, L(true), 200); CHECK(c.window().label == "Ann vs Bob"); c.bigger(); go(c, m, L(true), 20); CHECK(c.window().zoom == 0 && c.window().label == "L+R+Y: bigger");
    go(c, m, L(true), 400); CHECK(c.window().label == "Ann vs Bob"); c.bigger(); go(c, m, L(true), 20); CHECK(c.window().big);
    // Its end: small before the words, then the room again.
    bool both = false; int at = 0, room = 0;
    for (int i = 0; i < 700; ++i) { LobbySees q = i < 200 ? m : r; go(c, q, L(true, true), 1); both |= c.window().zoom > 0 && c.window().note > 0; if (!at && c.window().note > 0) at = i; if (!room && c.window().match == 0) room = i; }
    CHECK(!both && at > 55 && at < 90 && room > at && room < 360 && c.window().zoom == 0 && c.window().in == Window::kAll && c.window().label == "Room 1");
    // Called while big: the same.
    c.bigger(); go(c, r, L(true, true), 30); CHECK(c.window().zoom == 10);
    LobbySees t = r; t.playing = true; both = false;
    for (int i = 0; i < 60; ++i) { go(c, t, L(true, true), 1); both |= c.window().zoom > 0 && c.window().note > 0; }
    CHECK(!both && c.window().note == Window::kFade && c.notice().kind == Notice::Turn && c.window().zoom == 0);
    c.bigger(); go(c, t, L(), 5); CHECK(c.window().zoom == 0);
    c.answered(); go(c, r, L(), 40); CHECK(c.notice().kind == Notice::None && c.window().note == 0 && c.window().in == Window::kAll);   // ready: back to the room
    // Out of the event's match (its select): the window goes, small first.
    c.bigger(); go(c, r, L(), 20); LobbySees out = r; out.select = out.keys = false; go(c, out, L(), 60); CHECK(c.window().in == 0 && c.window().zoom == 0 && !c.window().big);
    // A match nobody may watch: the room for a while, then nothing.
    { Caller h; go(h, m, L(), 300); CHECK(h.window().in == Window::kAll); go(h, m, L(), 400); CHECK(h.window().in == 0); go(h, r, L(), 400); CHECK(h.window().in == Window::kAll); }
    // Without a match's picture a word is news; in line, during one.
    { Caller h; go(h, m, L(true), 60); h.say("Not yet: you're next", "Not yet. You're\nnext in line."); go(h, m, L(true), 30); CHECK(h.notice().say == "Not yet. You're\nnext in line." && h.window().note == Window::kFade); go(h, m, L(true), 200); CHECK(h.window().note == 0 && h.window().match == Window::kFade); }
  }
  std::printf(bad ? "%d failed\n" : "practice: all good\n", bad);
  return bad != 0;
}
