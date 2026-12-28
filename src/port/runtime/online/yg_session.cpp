// SPDX-License-Identifier: GPL-2.0-or-later
#include "yg_session.h"
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <ctime>
#include <random>
#include <filesystem>
#include <memory>
#include <mutex>
#include <thread>
#include "yg_account.h"
#include "yg_auth.h"
#include "yg_env.h"
#include "yg_friends.h"
#include "lobby_history.h"
#include "lobby_service.h"
#include "lobby_yg.h"
#include "yg_listing.h"
#include "yg_log.h"
#include "yg_rooms.h"
#include "yg_ticket.h"

namespace online::yg::session {
namespace {
std::mutex g_mx;
Snapshot g_snap;
bool g_inited = false;
uint64_t g_generation = 0;                       // a newer begin/cancel/sign_out makes older threads' results stale
std::shared_ptr<std::atomic<bool>> g_cancel;     // the code wait in progress

void set_if_current(uint64_t gen, const Snapshot& s) {
  std::lock_guard<std::mutex> lock(g_mx);
  if (gen != g_generation) return;
  g_snap = s;
  if (s.state == State::SignedIn) online::lobby::service::set_username(s.username);
}
Snapshot from_account(const account::Account& a) {
  Snapshot s;
  if (a.ok) {
    s.state = State::SignedIn; s.name = a.name; s.code = a.code; s.id = a.id; s.username = a.username;
    const listing::Result l = listing::fetch();
    s.listed = l.read ? (l.release.empty() ? 0 : 1) : -1;
    s.release = l.release;
  }
  else if (a.signed_out) { s.state = State::SignedOut; s.message = auth::has_saved_sign_in() ? "" : a.error; }
  else { s.state = State::Error; s.message = a.error; }
  return s;
}
}  // namespace

// A developer's live test of the rooms client (step 3): MELEE_YOUGAME_TEST_DIRECT=<YouGame connect code> joins
// a Direct room with that player once signed in, logs how far it got, stays 10 s and leaves. The other side
// (a Melee Unlocked player searching Direct for this account's code) sees it leave: no match is played yet.
void test_direct_once() {
  static std::atomic<bool> done{false};
  const char* code = std::getenv("MELEE_YOUGAME_TEST_DIRECT");
  if (!code || !*code || done.exchange(true)) return;
  const std::string want(code);
  std::thread([want] {
    log::line("test: Direct to the code given in MELEE_YOUGAME_TEST_DIRECT");
    std::atomic<bool> never{false};
    rooms::Joined j = rooms::join_direct(want, true, &never);
    if (!j.ok) { log::line("test: Direct stopped: %s", j.error.c_str()); return; }
    log::line("test: seated in slot %d against slot %d; leaving in 10 s (no match yet)", j.my_slot, j.opponent.slot);
    j.room->pump(10000);
    j.room->leave();
    log::line("test: left the room");
  }).detach();
}

// A developer's live test of the lobby (docs/lobby-design-2026-12-18.md): once signed in,
//   MELEE_YOUGAME_TEST_LOBBY=create     makes a lobby and logs its code ("test lobby: code ABC2DE")
//   MELEE_YOUGAME_TEST_LOBBY=<code>     joins that lobby (run it on a second PC, or a second copy with another account)
//   MELEE_YOUGAME_TEST_LOBBY_SEATS=N    the YouGame room's seats (default 4): to find what YouGame allows
// Each copy stays 2 minutes, logging what it sees (players, rooms, owner changes, refusals; no names or ids),
// then leaves. The creator makes a room once a second player is in; the others join it and pick a character;
// 30 s after the second player arrived the creator leaves, so the next player takes the lobby over. No match.
void test_lobby_once(const std::string& name) {
  static std::atomic<bool> done{false};
  const char* what = std::getenv("MELEE_YOUGAME_TEST_LOBBY");
  if (!what || !*what || done.exchange(true)) return;
  const std::string arg(what);
  int seats = 4;
  if (const char* s = std::getenv("MELEE_YOUGAME_TEST_LOBBY_SEATS")) seats = std::max(2, std::min(64, std::atoi(s)));
  std::thread([arg, seats, name] {
    namespace lb = online::lobby;
    const bool create = arg == "create";
    const std::string code = create ? lb::yg::new_code() : lb::yg::typed_code(arg);
    if (code.empty()) { log::line("test lobby: MELEE_YOUGAME_TEST_LOBBY is neither \"create\" nor a lobby code"); return; }
    log::line("test lobby: %s lobby %s, asking YouGame for a room of %d seats", create ? "creating" : "joining", code.c_str(), seats);
    std::atomic<bool> never{false};
    lb::yg::Opened o = lb::yg::open_room(code, seats, &never);
    if (!o.transport) { log::line("test lobby: stopped: %s", o.error.c_str()); return; }
    std::random_device rd;
    auto random = [&rd] { return (uint32_t)rd(); };
    const std::string me = name.empty() ? std::string("Player") : name;
    std::unique_ptr<lb::Session> s = create ? lb::Session::create(*o.transport, code, me, 16, random)
                                            : lb::Session::join(*o.transport, me, random);
    if (create) log::line("test lobby: code %s (give it to the other copy within 3 minutes)", code.c_str());
    const auto t0 = std::chrono::steady_clock::now();
    auto ms = [&] { return (uint64_t)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count(); };
    uint64_t seen_rev = 0;
    bool was_owner = s->owner(), made_room = false, asked_join = false, picked = false;
    uint64_t second_at = 0;
    while (ms() < (second_at ? std::max<uint64_t>(120000, second_at + 60000) : 180000)) {
      s->pump(ms() + 1);
      if (!s->error().empty()) { log::line("test lobby: %s", s->error().c_str()); break; }
      if (s->rev() != seen_rev) {
        seen_rev = s->rev();
        const lb::Lobby& l = s->state();
        size_t seated = 0;
        for (const auto& r : l.rooms) for (const auto& seat : r.seats) seated += seat.kind != lb::SeatKind::Closed;
        log::line("test lobby: state rev %llu: %zu player(s), %zu room(s), %zu port(s) taken, %s", (unsigned long long)l.rev,
                  l.players.size(), l.rooms.size(), seated, s->owner() ? "I own the lobby" : "another player owns it");
      }
      if (s->owner() != was_owner) {
        was_owner = s->owner();
        log::line("test lobby: %s", was_owner ? "took the lobby over" : "no longer the owner");
      }
      lb::Refusal r;
      while (s->take_refusal(r)) log::line("test lobby: request %u refused: %s", r.req, r.why.c_str());
      if (s->has_state()) {
        const lb::Lobby& l = s->state();
        if (create && !second_at && l.players.size() >= 2) second_at = ms();
        if (create && !made_room && l.players.size() >= 2) {
          lb::Rules rules;
          rules.mode = lb::Mode::Stock; rules.stocks = 4; rules.time_minutes = 8;
          s->send("createRoom", {{"name", "Test room"}, {"rules", lb::rules_json(rules)}});
          made_room = true;
        }
        if (!create && !asked_join && !l.rooms.empty() && l.player(s->me())) {
          s->send("joinRoom", {{"room", l.rooms.front().id}});
          asked_join = true;
        }
        // In a room with a port: pick a character, and once more on another player's port (refused: "not your port").
        const int port = l.port_of(s->me());
        if (!create && !picked && port >= 0) {
          const int room = l.player(s->me())->room;
          s->send("pick", {{"room", room}, {"port", port}, {"char", 9}, {"costume", 0}, {"team", 0}});
          s->send("pick", {{"room", room}, {"port", port == 0 ? 1 : 0}, {"char", 9}, {"costume", 0}, {"team", 0}});
          picked = true;
        }
      }
      if (create && second_at && ms() >= second_at + 30000) {
        log::line("test lobby: the creator leaves 30 s after the second player came (hand-over test)");
        break;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    o.transport->leave();
    log::line("test lobby: left after %llu s", (unsigned long long)(ms() / 1000));
  }).detach();
}

void init(const std::string& settings_path) {
  uint64_t gen;
  {
    std::lock_guard<std::mutex> lock(g_mx);
    if (g_inited) return;
    g_inited = true;
    std::filesystem::path p(settings_path);
    auth::init((p.has_parent_path() ? p.parent_path() / "yougame_signin.dat" : std::filesystem::path("yougame_signin.dat")).string());
    // The Join lobby page's history (lobby_history.h) and the friend requests that come in while in a lobby.
    online::lobby::history::open(settings_path);
    online::lobby::service::set_seen_hook([](const online::lobby::service::SeenLobby& l) {
      if (l.code == online::lobby::history::own_code(snapshot().id)) return;   // their own, held by a friend
      online::lobby::history::seen({l.code, l.name, l.owner, l.owner_user, l.character, l.costume, (int64_t)std::time(nullptr)});
    });
    online::lobby::service::set_friend_hook([] { friends::refresh(); });
    if (!auth::has_saved_sign_in()) return;
    g_snap = Snapshot{};
    g_snap.state = State::Checking;
    gen = ++g_generation;
  }
  std::thread([gen] {
    const Snapshot s = from_account(account::fetch());
    set_if_current(gen, s);
    if (s.state == State::SignedIn) {
      test_direct_once();
      test_lobby_once(s.name);
      online::lobby::service::start_from_environment(s.name);   // MELEE_LOBBY (until the lobby screens)
    }
  }).detach();
}

Snapshot snapshot() {
  std::lock_guard<std::mutex> lock(g_mx);
  return g_snap;
}

void begin_sign_in() {
  uint64_t gen;
  std::shared_ptr<std::atomic<bool>> cancel;
  {
    std::lock_guard<std::mutex> lock(g_mx);
    if (g_snap.state != State::SignedOut && g_snap.state != State::Error) return;
    g_snap = Snapshot{};
    g_snap.state = State::GettingCode;
    gen = ++g_generation;
    cancel = g_cancel = std::make_shared<std::atomic<bool>>(false);
  }
  std::thread([gen, cancel] {
    const auth::CodePrompt p = auth::start();
    if (!p.ok) {
      Snapshot s; s.state = State::Error; s.message = p.error;
      set_if_current(gen, s);
      return;
    }
    Snapshot showing;
    showing.state = State::ShowingCode;
    showing.user_code = p.user_code; showing.link = p.link; showing.link_short = p.link_short;
    showing.lasts_s = p.expires_s;
    showing.runs_out = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count() + p.expires_s;
    {
      static std::atomic<uint64_t> seq{0};
      showing.code_seq = ++seq;
    }
    set_if_current(gen, showing);
    std::string why;
    const auth::Wait w = auth::wait(cancel.get(), &why);
    if (w == auth::Wait::Cancelled) return;   // cancel() already set the snapshot
    if (w != auth::Wait::SignedIn) {
      Snapshot s; s.state = w == auth::Wait::Expired ? State::SignedOut : State::Error; s.message = why;
      set_if_current(gen, s);
      return;
    }
    set_if_current(gen, from_account(account::fetch()));
  }).detach();
}

void cancel() {
  std::lock_guard<std::mutex> lock(g_mx);
  if (g_snap.state != State::ShowingCode && g_snap.state != State::GettingCode) return;
  if (g_cancel) *g_cancel = true;
  ++g_generation;
  g_snap = Snapshot{};
}

void sign_out() {
  {
    std::lock_guard<std::mutex> lock(g_mx);
    if (g_cancel) *g_cancel = true;
    ++g_generation;
    g_snap = Snapshot{};
  }
  auth::sign_out();
}

std::string account_value(const Snapshot& s) {
  switch (s.state) {
    case State::SignedIn: return s.name.empty() ? s.code : s.name + " (" + s.code + ")";
    case State::Checking: return "Checking...";
    default: return "Not signed in";
  }
}

std::string account_description(const Snapshot& s) {
  switch (s.state) {
    case State::SignedIn: {
      std::string d = "Signed in to YouGame as " + (s.name.empty() ? s.code : s.name) + ". Your connect code is " + s.code + ".";
      if (s.listed == 1) d += " Plays as Melee Unlocked " + s.release + ", the release YouGame lists.";
      else if (s.listed == 0) d += " YouGame's page lists no Melee Unlocked release right now.";
      else d += " YouGame's game page couldn't be read.";
      return d;
    }
    case State::Checking: return "Checking your saved YouGame sign-in.";
    case State::Error: return s.message + ".";
    default:
      return s.message.empty() ? "Not signed in. Sign in to play YouGame's Unranked, Direct and Ranked." : s.message + ". Sign in again.";
  }
}

std::string sign_in_value(const Snapshot& s) {
  if (s.state == State::ShowingCode) return s.user_code;
  if (s.state == State::GettingCode) return "...";
  return {};
}

std::string sign_in_description(const Snapshot& s) {
  switch (s.state) {
    case State::GettingCode: return "Asking YouGame for a sign-in code. A cancels.";
    case State::ShowingCode: {
      std::string at = s.link_short.empty() ? std::string("yougame.co/link") : s.link_short;
      for (const char* scheme : {"https://", "http://"})
        if (at.rfind(scheme, 0) == 0) at = at.substr(std::char_traits<char>::length(scheme));
      return "Enter " + s.user_code + " at " + at + ". It's copied to your clipboard and the page is open in your browser. A cancels.";
    }
    case State::Error: return s.message + ". A tries again.";
    default: return "Shows a code to approve on YouGame. It's copied to your clipboard and YouGame's page opens in your browser.";
  }
}

std::string approval_link(const Snapshot& s) {
  const std::string site = env::site() + "/";
  for (const std::string& l : {s.link, s.link_short})
    if (l.rfind(site, 0) == 0 && l.find_first_of(" \"'<>\r\n") == std::string::npos) return l;
  return env::site() + "/link";
}

}  // namespace online::yg::session
