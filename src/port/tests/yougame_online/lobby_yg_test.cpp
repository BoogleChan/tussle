// Offline test of runtime/online/lobby_yg's own parts: lobby codes, their YouGame room, and who left a room.
// (Opening a room needs YouGame: the ticket request is stubbed out here.)
// Run (from src/port, Windows MinGW or Linux): g++ -std=c++17 -Ithird_party tests/yougame_online/lobby_yg_test.cpp runtime/online/lobby_*.cpp runtime/online/net_connect.cpp runtime/online/yg_rooms.cpp runtime/online/yg_ws.cpp runtime/online/yg_http.cpp -lwinhttp -lws2_32 -liphlpapi -o lobby_yg_test && ./lobby_yg_test
// SPDX-License-Identifier: GPL-2.0-or-later
#include <cstdio>
#include <cstdlib>
#include "../../runtime/online/lobby_yg.h"
#include "../../runtime/online/yg_ticket.h"

namespace online::yg::ticket {
Ticket request(const Search&) { Ticket t; t.error = "offline"; return t; }   // the test never asks YouGame
}

static int g_checks = 0;
#define CHECK(x) do { ++g_checks; if (!(x)) { std::printf("FAILED line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)

using namespace online::lobby::yg;
using online::lobby::json;

int main() {
  for (int i = 0; i < 200; ++i) {
    const std::string c = new_code();
    CHECK(c.size() == 6 && typed_code(c) == c);
    const std::string room = room_code(c);
    CHECK(room.size() >= 6 && room.size() <= 12);   // YouGame's private room codes: 6-12 letters and digits
    for (char ch : room) CHECK((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9'));
  }
  // A player's own code: always the same for one account, a code like any other, another account's differs.
  CHECK(player_code("").empty());
  CHECK(player_code("user_1") == "M6FSVX");
  for (int i = 0; i < 200; ++i) {
    const std::string id = "user_" + std::to_string(i), c = player_code(id);
    CHECK(typed_code(c) == c && player_code(id) == c && c != player_code(id + "x"));
  }
  CHECK(typed_code("abc 2de") == "ABC2DE");
  CHECK(typed_code("ab-c2-de") == "ABC2DE");
  CHECK(typed_code("ABC0DE").empty());   // no 0 or O in the codes: refused, not guessed
  CHECK(typed_code("ABCODE").empty());
  CHECK(typed_code("ABC2D").empty());
  CHECK(typed_code("ABC2DEF").empty());
  CHECK(room_code("ABC2DE") == "crtlbabc2de");
  CHECK((RoomTransport::gone({"a", "b", "c"}, {"a", "c", "d"}) == std::vector<std::string>{"b"}));
  CHECK(RoomTransport::gone({}, {"a"}).empty());
  // Who left: YouGame's own frame (the user's log, 2026-12-19: 'away' with keys host, player, players, t).
  CHECK(RoomTransport::left_id(json{{"t", "away"}, {"player", {{"id", "c2"}}}, {"host", "c1"}}) == "c2");
  CHECK(RoomTransport::left_id(json{{"t", "leave"}, {"id", "c3"}}) == "c3");
  CHECK(RoomTransport::left_id(json{{"t", "away"}}).empty());
  {
    std::set<std::string> now;
    const json f = {{"t", "lobby"}, {"players", json::array({{{"id", "c1"}}, {{"id", "c2"}, {"away", true}}, {{"id", "c3"}, {"away", false}}})}};
    CHECK(RoomTransport::present(f, &now));
    CHECK((now == std::set<std::string>{"c1", "c3"}));   // the dropped player's seat stays; they are not here
    CHECK(!RoomTransport::present(json{{"t", "msg"}}, &now));
    CHECK((RoomTransport::gone({"c1", "c2", "c3"}, now) == std::vector<std::string>{"c2"}));
  }
  const Opened o = open_room("ABC2DE", 6, nullptr);
  CHECK(!o.transport && o.error == "offline");
  std::printf("lobby_yg_test: %d checks passed\n", g_checks);
  return 0;
}
