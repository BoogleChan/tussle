// Offline test of runtime/online's match: STUN parsing, the candidate, and a whole search (Direct and the
// Unranked queue) against a fake YouGame and a fake rooms server, ending in Slippi's get-ticket-resp.
// Run (from game/port): g++ -std=c++17 -Ithird_party tests/yougame_online/yg_match_test.cpp runtime/online/*.cpp -lpthread -o yg_match_test
// SPDX-License-Identifier: GPL-2.0-or-later
#include <cassert>
#include <cstdio>
#include <deque>
#include <filesystem>
#include <fstream>
#include <mutex>
#include "../../runtime/online/net_connect.h"
#include "../../runtime/online/yg_auth.h"
#include "../../runtime/online/yg_env.h"
#include "../../runtime/online/yg_http.h"
#include "../../runtime/online/yg_match.h"
#include "../../runtime/online/yg_ws.h"

using namespace online;
using namespace online::yg;
using json = nlohmann::json;

std::mutex g_mx;
std::vector<json> g_sent;
std::vector<std::string> g_opened;
json g_ticket_body;

http::Reply site(const std::string& method, const std::string& url, const std::vector<std::string>&, const std::string& body) {
  http::Reply r;
  const std::string path = url.substr(env::site().size());
  if (path.rfind("/oauth/game-client", 0) == 0) { r.status = 200; r.body = R"({"client_id":"cid"})"; }
  else if (path == "/oauth/token") { r.status = 200; r.body = R"({"access_token":"a","expires_in":3600})"; }
  else if (path == "/api/multiplayer/code") { r.status = 200; r.body = R"({"code":"ME#1","account":"u1","name":"Me"})"; }
  else if (method == "POST" && path == "/api/multiplayer/ticket") {
    g_ticket_body = json::parse(body);
    r.status = 200;
    r.body = g_ticket_body.count("direct") ? R"({"url":"wss://rooms.example","ticket":"p","room":"r1"})" : R"({"url":"wss://rooms.example","ticket":"q"})";
  } else r.status = 404;
  return r;
}

std::string compat_of() { return g_ticket_body["lobby"]["compatibility"].get<std::string>(); }

// The queue (/match) says "matched"; the room seats us at slot 1 and the other player at slot 0, who sends a candidate.
class Fake : public ws::Socket {
 public:
  bool open(const std::string& url, std::string*, int) override {
    std::lock_guard<std::mutex> l(g_mx);
    g_opened.push_back(url);
    if (url.find("/match?") != std::string::npos) {
      q_.push_back({{"t", "searching"}, {"waiting", 3}});
      q_.push_back({{"t", "matched"}, {"room", "r9"}, {"ticket", "fresh"}});
    } else {
      q_.push_back({{"t", "welcome"}, {"me", "c1"},
                    {"participants", json::array({{{"id", "u1"}, {"connectionId", "c1"}, {"slot", 1}, {"localIndex", 0}},
                                                  {{"id", "u2"}, {"connectionId", "c2"}, {"slot", 0}, {"localIndex", 0}}})}});
      q_.push_back({{"t", "msg"}, {"from", "c2"}, {"d", {{"kind", "mu-cand"}, {"v", 2}, {"compat", compat_of()}, {"code", "THEM#2"},
                    {"match", "abc"}, {"lan", "192.168.1.20:45000"}, {"ext", "203.0.113.9:45000"}, {"token", "1"}, {"name", "Them"}, {"uid", "u2"}}}});
    }
    open_ = true;
    return true;
  }
  bool send(const json& j) override { std::lock_guard<std::mutex> l(g_mx); g_sent.push_back(j); if (j.value("t", "") == "leave") open_ = false; return true; }
  bool next(json& out, int) override { std::lock_guard<std::mutex> l(g_mx); if (q_.empty()) return false; out = q_.front(); q_.pop_front(); return true; }
  void close() override { open_ = false; }
  bool closed() const override { return !open_; }
  int close_code() const override { return 1000; }
  int http_status() const override { return 101; }
 private:
  bool open_ = false;
  std::deque<json> q_;
};

int main() {
  // ---- STUN
  std::array<uint8_t, 12> tx{};
  for (int i = 0; i < 12; ++i) tx[i] = (uint8_t)(i + 1);
  const auto req = net::stun_request(tx);
  assert(req.size() == 20 && req[0] == 0 && req[1] == 1 && req[4] == 0x21 && req[8] == 1);
  // A success answer with XOR-MAPPED-ADDRESS 198.51.100.7:50123.
  std::vector<uint8_t> ans = {0x01, 0x01, 0x00, 0x0C, 0x21, 0x12, 0xA4, 0x42};
  ans.insert(ans.end(), tx.begin(), tx.end());
  const uint16_t xport = 50123 ^ 0x2112;
  const uint32_t xip = ((198u << 24) | (51u << 16) | (100u << 8) | 7u) ^ 0x2112A442u;
  for (uint8_t b : std::initializer_list<uint8_t>{0x00, 0x20, 0x00, 0x08, 0x00, 0x01, (uint8_t)(xport >> 8), (uint8_t)xport,
                    (uint8_t)(xip >> 24), (uint8_t)(xip >> 16), (uint8_t)(xip >> 8), (uint8_t)xip}) ans.push_back(b);
  assert(net::stun_mapped(ans.data(), ans.size(), tx) == "198.51.100.7:50123");
  std::array<uint8_t, 12> other = tx; other[0] = 99;
  assert(net::stun_mapped(ans.data(), ans.size(), other).empty());   // another transaction's answer
  assert(net::valid_endpoint("1.2.3.4:5") && !net::valid_endpoint("1.2.3:5") && !net::valid_endpoint("1.2.3.4:0") && !net::valid_endpoint("x"));

  // ---- a whole search
  const auto dir = std::filesystem::temp_directory_path() / "yg_match_test";
  std::filesystem::remove_all(dir);
  std::filesystem::create_directories(dir);
  { std::ofstream f(dir / "signin.dat"); f << json{{"site", env::site()}, {"refresh", "r"}}.dump(); }
  auth::init((dir / "signin.dat").string());
  http::set_transport_for_tests(site);
  ws::set_factory_for_tests([] { return std::make_unique<Fake>(); });
  net::set_prepare_for_tests([](uint16_t) { net::Local l; l.ok = true; l.port = 46000; l.lan = "192.168.1.10:46000"; l.ext = "203.0.113.5:46000"; return l; });

  // Unranked: the queue, then the room it names with the fresh pass.
  match::Found f = match::find(compat::Mode::Unranked, "", nullptr, true);
  assert(f.ok);
  assert(g_ticket_body["lobby"]["compatibility"] == "mu-any-p2-st-crt");   // our own tag: only our builds meet
  assert(g_opened.size() == 2 && g_opened[0] == "wss://rooms.example/match?ticket=q" && g_opened[1] == "wss://rooms.example/room/r9?ticket=fresh");
  assert(f.local_port == 46000);
  const json& t = f.ticket;
  assert(t["type"] == "get-ticket-resp" && t["isHost"] == false && t["matchId"] == "yougame.abc");
  assert(t["players"].size() == 2 && t["players"][0]["port"] == 1 && t["players"][0]["connectCode"] == "THEM#2" &&
         t["players"][0]["ipAddress"] == "203.0.113.9:45000" && t["players"][0]["ipAddressLan"] == "192.168.1.20:45000");
  assert(t["players"][1]["isLocalPlayer"] == true && t["players"][1]["port"] == 2 && t["players"][1]["displayName"] == "Me");
  bool sent_cand = false;
  for (const json& m : g_sent)
    if (m.value("t", "") == "msg" && m.value("to", "") == "c2" && m["d"].value("kind", "") == "mu-cand" &&
        m["d"].value("ext", "") == "203.0.113.5:46000" && m["d"].value("compat", "") == "mu-any-p2-st-crt") sent_cand = true;
  assert(sent_cand);
  match::end_match();
  assert(g_sent.back() == json({{"t", "leave"}}));

  // Direct: the room straight from the ticket; Direct's key has no engine part.
  g_opened.clear();
  f = match::find(compat::Mode::Direct, "THEM#2", nullptr, true);
  assert(f.ok && g_opened.size() == 1 && g_opened[0] == "wss://rooms.example/room/r1?ticket=p");
  assert(g_ticket_body["lobby"]["compatibility"] == "mu-any-p2-crt" && g_ticket_body["direct"] == "THEM#2");
  match::end_match();

  // A candidate for another room key is ignored.
  match::Side side;
  assert(!match::read_candidate({{"kind", "mu-cand"}, {"v", 2}, {"compat", "mu-any-p2"}, {"ext", "1.2.3.4:5"}}, "mu-any-p2-crt", &side));
  assert(!match::read_candidate({{"kind", "mu-cand"}, {"v", 2}, {"compat", "k"}, {"ext", "bad"}}, "k", &side));

  std::printf("yg_match_test: ok\n");
  return 0;
}
