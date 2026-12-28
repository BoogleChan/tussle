// Offline test of runtime/online's rooms client (yg_ws, yg_rooms) and the Direct join, against a fake YouGame
// (HTTP) and a fake rooms server (WebSocket) that answer as melee-unlocked 1.0.96 expects them to.
// Run (from game/port): g++ -std=c++17 -Ithird_party tests/yougame_online/yg_rooms_test.cpp runtime/online/*.cpp -lpthread -o yg_rooms_test
// SPDX-License-Identifier: GPL-2.0-or-later
#include <cassert>
#include <cstdio>
#include <deque>
#include <filesystem>
#include <fstream>
#include <mutex>
#include "../../runtime/online/yg_auth.h"
#include "../../runtime/online/yg_env.h"
#include "../../runtime/online/yg_http.h"
#include "../../runtime/online/yg_rooms.h"

using namespace online::yg;
using json = nlohmann::json;

json g_ticket_body;
std::string g_opened;
std::vector<json> g_sent;
std::mutex g_mx;

http::Reply site(const std::string& method, const std::string& url, const std::vector<std::string>&, const std::string& body) {
  http::Reply r;
  const std::string path = url.substr(env::site().size());
  if (path.rfind("/oauth/game-client", 0) == 0) { r.status = 200; r.body = R"({"client_id":"cid"})"; }
  else if (path == "/oauth/token") { r.status = 200; r.body = R"({"access_token":"a","expires_in":3600})"; }
  else if (path == "/api/multiplayer/code") { r.status = 200; r.body = R"({"code":"ME#1","account":"u1","name":"Me"})"; }
  else if (method == "POST" && path == "/api/multiplayer/ticket") {
    g_ticket_body = json::parse(body);
    if (g_ticket_body.value("direct", "") == "NOPE#9") { r.status = 404; r.body = R"({"error":"No player has the code NOPE#9","code":"unknown_code"})"; }
    else { r.status = 200; r.body = R"({"url":"wss://rooms.example","ticket":"pass+1","room":"room1"})"; }
  } else r.status = 404;
  return r;
}

// A rooms server: the welcome with only us, then (after our first frames) the other player arrives.
class FakeRoom : public ws::Socket {
 public:
  explicit FakeRoom(bool opponent_leaves) : leaves_(opponent_leaves) {}
  bool open(const std::string& url, std::string*, int) override {
    g_opened = url;
    q_.push_back({{"t", "welcome"}, {"me", "c1"}, {"matchId", "m-1"},
                  {"participants", json::array({{{"id", "u1"}, {"connectionId", "c1"}, {"slot", 1}, {"localIndex", 0}}})}});
    q_.push_back({{"t", "join"}, {"participants", json::array({{{"id", "u1"}, {"connectionId", "c1"}, {"slot", 1}, {"localIndex", 0}},
                                                               {{"id", "u2"}, {"connectionId", "c2"}, {"slot", 0}, {"localIndex", 0}}})}});
    if (leaves_) q_.back() = {{"t", "leave"}, {"id", "c2"}};
    q_.push_back({{"t", "msg"}, {"from", "c2"}, {"d", {{"kind", "mu-cand"}, {"v", 2}}}});
    open_ = true;
    return true;
  }
  bool send(const json& j) override { std::lock_guard<std::mutex> l(g_mx); g_sent.push_back(j); if (j.value("t", "") == "leave") open_ = false; return true; }
  bool next(json& out, int) override { if (q_.empty()) return false; out = q_.front(); q_.pop_front(); return true; }
  void close() override { open_ = false; }
  bool closed() const override { return !open_; }
  int close_code() const override { return 1000; }
  int http_status() const override { return 101; }
 private:
  bool leaves_, open_ = false;
  std::deque<json> q_;
};

int main() {
  const auto dir = std::filesystem::temp_directory_path() / "yg_rooms_test";
  std::filesystem::remove_all(dir);
  std::filesystem::create_directories(dir);
  { std::ofstream f(dir / "signin.dat"); f << json{{"site", env::site()}, {"refresh", "r"}}.dump(); }   // plain outside Windows
  auth::init((dir / "signin.dat").string());
  http::set_transport_for_tests(site);

  // Both players seated: slot, opponent, the room's own match id, and a seat message kept for the caller.
  bool leaves = false;
  ws::set_factory_for_tests([&] { return std::make_unique<FakeRoom>(leaves); });
  rooms::Joined j = rooms::join_direct("HERO#461", true, nullptr, 5000);
  assert(j.ok);
  assert(g_opened == "wss://rooms.example/room/room1?ticket=pass%2B1");
  assert(g_ticket_body.value("direct", "") == "HERO#461" && g_ticket_body.value("queue", "") == "casual");
  assert(g_ticket_body["lobby"]["compatibility"] == "mu-any-p2");   // Direct plays across engines: no -st
  assert(j.my_slot == 1 && j.opponent.connection == "c2" && j.opponent.slot == 0);
  assert(j.room->match_id() == "m-1");
  j.room->pump(10);
  rooms::Message m;
  assert(j.room->take(m) && m.from == "c2" && m.d.value("kind", "") == "mu-cand");
  assert(j.room->send_to("c2", {{"kind", "x"}}));
  assert(g_sent.back() == json({{"t", "msg"}, {"d", {{"kind", "x"}}}, {"to", "c2"}}));
  j.room->leave();
  assert(g_sent.back() == json({{"t", "leave"}}));

  // The other player leaves before sitting down.
  leaves = true;
  j = rooms::join_direct("HERO#461", true, nullptr, 2000);
  assert(!j.ok && j.error == "The other player left");

  // A code YouGame doesn't know: its words, and the reminder that YouGame codes aren't Slippi's.
  j = rooms::join_direct("NOPE#9", true, nullptr, 2000);
  assert(!j.ok && j.error.find("No player has the code NOPE#9") == 0 && j.error.find("Slippi") != std::string::npos);

  // The seat rule: the connection's first player (localIndex 0) gives the slot.
  const json seats = json::array({{{"connectionId", "a"}, {"slot", 3}, {"localIndex", 1}}, {{"connectionId", "a"}, {"slot", 2}, {"localIndex", 0}}});
  assert(rooms::connection_seat(seats, "a") == 2 && rooms::connection_seat(seats, "b") == -1);

  std::printf("yg_rooms_test: ok\n");
  return 0;
}
