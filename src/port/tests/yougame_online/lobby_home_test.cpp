// Join lobby's parts without a screen: the history kept on this PC (lobby_history) and what is read of YouGame's friends
// (yg_friends), whose requests are answered here. Run (from src/port): g++ -std=c++17 -Ithird_party
//   tests/yougame_online/lobby_home_test.cpp runtime/online/lobby_history.cpp runtime/online/yg_friends.cpp
//   runtime/online/lobby_yg.cpp runtime/online/yg_rooms.cpp runtime/online/yg_ws.cpp runtime/online/yg_http.cpp
//   -lwinhttp -lws2_32 -static -o lobby_home_test && ./lobby_home_test <a folder to write in>
// SPDX-License-Identifier: GPL-2.0-or-later
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include "../../runtime/online/lobby_history.h"
#include "../../runtime/online/lobby_yg.h"
#include "../../runtime/online/yg_auth.h"
#include "../../runtime/online/yg_friends.h"
#include "../../runtime/online/yg_ticket.h"

namespace online::yg::ticket {
Ticket request(const Search&) { Ticket t; t.error = "offline"; return t; }
}
static std::atomic<int> g_gets{0}, g_posts{0}, g_status{200};
static std::string g_posted;
namespace online::yg::auth {   // YouGame, made up
http::Reply call(const std::string& method, const std::string& path, const std::string& body) {
  http::Reply r;
  r.status = g_status;
  if (method == "POST") { g_posted = path + " " + body; ++g_posts; r.body = "{\"ok\":true}"; return r; }
  ++g_gets;
  r.body = path.find("/api/friends/lobbies") == 0
    ? R"({"lobbies":[{"room":"CRTLBk7m2qx","friends":[{"username":"ann-1"},{"username":"bad name"}]},{"room":"munlocked1","friends":[{"username":"bob"}]}]})"
    : R"({"friends":[{"username":"ann-1","name":"Ann","online":true},{"username":"hal","friend":"incoming"},{"username":"jo","friend":"requested","here":true},{"username":"x y"},7]})";
  return r;
}
}

static int g_checks = 0;
#define CHECK(x) do { ++g_checks; if (!(x)) { std::printf("FAILED line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)
namespace hi = online::lobby::history;
namespace fr = online::yg::friends;

template <class F> static bool soon(const F& f) {
  for (int i = 0; i < 200; ++i) { if (f()) return true; std::this_thread::sleep_for(std::chrono::milliseconds(10)); }
  return false;
}

int main(int argc, char** argv) {
  // ---- the history
  hi::Store s;
  hi::put(s, {"K7M2QX", "Friday", "Ann", "ann-1", 2, 1, 100});
  hi::put(s, {"R4TW9B", "", "Bob", "", -1, 0, 200});
  hi::put(s, {"K7M2QX", "", "", "", -1, 0, 300});   // again: on top, what was known kept
  CHECK(s.list.size() == 2 && s.list[0].code == "K7M2QX" && s.list[0].name == "Friday" && s.list[0].owner_user == "ann-1" && s.list[0].character == 2 && s.list[0].last == 300);
  hi::put(s, {"nonsense", "x", "y", "", 0, 0, 1});
  CHECK(s.list.size() == 2);
  s.own["P4WYKD"] = "T8JNE5"; s.declined = {"Hal"}; s.listed = true;
  const hi::Store t = hi::from_json(hi::to_json(s));
  CHECK(hi::to_json(t) == hi::to_json(s) && t.list.size() == 2 && t.own.at("P4WYKD") == "T8JNE5" && t.listed);
  CHECK(hi::from_json("{broken").list.empty() && hi::from_json("[]").list.empty());
  CHECK(hi::from_json(R"({"lobbies":[{"code":"K7M2QX","char":999,"last":-5},{"code":"K7M2QX"},{"code":5},3],"own":{"P4WYKD":"no"},"declined":7})").list.size() == 1);
  CHECK(hi::from_json(R"({"lobbies":[{"code":"K7M2QX","char":999}]})").list[0].character == 25);
  for (int i = 0; i < 80; ++i) hi::put(s, {online::lobby::yg::new_code(), "", "a", "", 0, 0, i});
  CHECK(s.list.size() == hi::kMax);
  std::tm q{}; q.tm_year = 125; q.tm_mon = 11; q.tm_mday = 26; q.tm_hour = 1; q.tm_isdst = -1;
  const int64_t now = (int64_t)std::mktime(&q);
  CHECK(hi::day(now - 60, now) == "Today" && hi::day(now - 2 * 3600, now) == "Yesterday" && hi::day(now - 50 * 3600, now) == "Dec 23" && hi::day(now - 400 * 86400LL, now) == "Nov 2024");
  if (argc > 1) {
    const std::string at = std::string(argv[1]) + "/settings.ini";
    std::remove((std::string(argv[1]) + "/lobby_history.json").c_str());
    hi::open(at);
    const std::string first = hi::own_code("user_1");
    CHECK(first == online::lobby::yg::player_code("user_1") && hi::own_code("").empty() && hi::new_own_code("").empty());
    const std::string made = hi::new_own_code("user_1");
    hi::seen({"K7M2QX", "Friday", "Ann", "ann-1", 2, 1, 100});
    hi::decline("Hal", true); hi::decline("hal", true); hi::set_listed();
    hi::open(at);   // the program started again
    CHECK(made != first && hi::own_code("user_1") == made && hi::own_code("user_2") != made);
    CHECK(hi::all().list.size() == 1 && hi::all().declined.size() == 1 && hi::all().listed);
    hi::decline("HAL", false); hi::remove("K7M2QX");
    CHECK(hi::all().list.empty() && hi::all().declined.empty());
  }
  // ---- how often, and the answers' words
  CHECK(fr::wait_ms(0, fr::kEveryMs) == 30000 && fr::wait_ms(1, fr::kEveryMs) == 60000 && fr::wait_ms(9, fr::kEveryMs) == fr::kMostWaitMs);
  CHECK(fr::wait_ms(0, 0) == fr::kSoonMs && fr::wait_ms(3, fr::kInLobbyMs) == fr::kInLobbyMs);
  CHECK(fr::read_reply(200, "{\"ok\":true}", false).ok && fr::read_reply(204, "", true).ok && !fr::read_reply(200, "{\"ok\":false}", false).ok);
  CHECK(!fr::read_reply(200, "<html>", false).ok && !fr::read_reply(429, "", false).ok && fr::read_reply(400, "{\"error\":\"no such player\"}", false).words == "YouGame: no such player");
  // ---- asking, and not asking again
  CHECK(!fr::send("ann-1", false));   // nobody is signed in
  for (int i = 0; i < 50; ++i) fr::want("", fr::kEveryMs, true);
  CHECK(g_gets == 0);
  fr::want("user_1", fr::kEveryMs, true);
  CHECK(soon([] { return fr::snapshot()->known; }));
  for (int i = 0; i < 100; ++i) fr::want("user_1", fr::kEveryMs, true);
  fr::refresh();
  for (int i = 0; i < 100; ++i) fr::want("user_1", fr::kEveryMs, true);
  std::this_thread::sleep_for(std::chrono::milliseconds(50));
  CHECK(g_gets == 2);
  const auto n = fr::snapshot();
  CHECK(n->list.size() == 3 && n->list[0].name == "Ann" && n->list[0].online && n->list[1].link == fr::Link::Incoming && n->list[1].name == "hal" && n->list[2].link == fr::Link::Requested && n->list[2].online);
  CHECK(n->lobbies_known && n->up.size() == 1 && n->up[0].room == online::lobby::yg::room_code("K7M2QX") && n->up[0].friends.size() == 1 && n->up[0].players == -1);
  CHECK(!fr::send("not a name", false) && !fr::send("\"}", false));
  CHECK(fr::send("Max-9", false) && soon([] { return fr::snapshot()->said_n == 1; }));
  CHECK(g_posted == "/api/friends {\"action\":\"request\",\"username\":\"Max-9\"}" && fr::snapshot()->said_ok && fr::snapshot()->list.back().link == fr::Link::Requested);
  CHECK(fr::send("HAL", true) && soon([] { return fr::snapshot()->said_n == 2; }) && fr::snapshot()->list[1].link == fr::Link::Friends);
  g_status = 429;
  CHECK(fr::send("zed", false) && soon([] { return fr::snapshot()->said_n == 3; }) && !fr::snapshot()->said_ok && fr::snapshot()->list.size() == 4);
  g_status = 401;
  fr::want("user_2", fr::kEveryMs, true);   // another account: nothing of the first's is left, and a refusal is not asked again at once
  CHECK(fr::snapshot()->list.empty() && fr::snapshot()->up.empty() && soon([] { return fr::snapshot()->lobbies_asked; }));
  for (int i = 0; i < 100; ++i) fr::want("user_2", fr::kEveryMs, true);
  std::this_thread::sleep_for(std::chrono::milliseconds(50));
  CHECK(g_gets == 3 && !fr::snapshot()->known && !fr::snapshot()->message.empty());
  std::printf("%d checks passed\n", g_checks);
}
