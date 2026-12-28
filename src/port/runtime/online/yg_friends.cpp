// SPDX-License-Identifier: GPL-2.0-or-later
#include "yg_friends.h"
#include <algorithm>
#include <cctype>
#include <chrono>
#include <mutex>
#include <thread>
#include <nlohmann/json.hpp>
#include "yg_auth.h"
#include "yg_env.h"
#include "yg_log.h"

namespace online::yg::friends {
using nlohmann::json;
namespace {
std::mutex g_mx;
std::shared_ptr<const Snapshot> g_snap = std::make_shared<const Snapshot>();
std::string g_account;
uint64_t g_gen = 0;                 // another account makes older threads' answers stale
bool g_asking = false, g_sending = false, g_soon = false;
uint64_t g_at = 0, g_lobbies_at = 0;   // when each was last asked for; 0 never
int g_refusals = 0;

uint64_t now_ms() { return 1 + (uint64_t)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
std::string text(const json& j, const char* key) {
  const auto it = j.find(key);
  return it != j.end() && it->is_string() ? it->get<std::string>().substr(0, 64) : std::string();
}
bool yes(const json& j, const char* key) { const auto it = j.find(key); return it != j.end() && it->is_boolean() && it->get<bool>(); }
bool same(const std::string& a, const std::string& b) {
  return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](unsigned char x, unsigned char y) { return std::tolower(x) == std::tolower(y); });
}
// Under g_mx.
template <class F> void change(const F& f) {
  auto s = std::make_shared<Snapshot>(*g_snap);
  f(*s);
  ++s->n;
  g_snap = std::move(s);
}
}  // namespace

bool is_username(const std::string& s) {
  return !s.empty() && s.size() <= 40 && std::all_of(s.begin(), s.end(), [](unsigned char c) { return std::isalnum(c) || c == '-' || c == '_' || c == '.'; });
}
std::vector<Friend> parse_friends(const std::string& body, bool* ok) {
  std::vector<Friend> out;
  const json j = json::parse(body, nullptr, false);
  const auto it = j.is_object() ? j.find("friends") : j.end();
  *ok = j.is_object() && it != j.end() && it->is_array();
  if (!*ok) return out;
  for (const json& q : *it) {
    if (!q.is_object() || out.size() >= 500) continue;
    Friend f;
    f.username = text(q, "username");
    if (!is_username(f.username)) continue;
    f.name = text(q, "name");
    if (f.name.empty()) f.name = f.username;
    const std::string link = text(q, "friend");
    f.link = link == "incoming" ? Link::Incoming : link == "requested" ? Link::Requested : Link::Friends;
    f.online = yes(q, "online") || yes(q, "here");
    out.push_back(std::move(f));
  }
  return out;
}
std::vector<Up> parse_lobbies(const std::string& body, bool* ok) {
  std::vector<Up> out;
  const json j = json::parse(body, nullptr, false);
  const auto it = j.is_object() ? j.find("lobbies") : j.end();
  *ok = j.is_object() && it != j.end() && it->is_array();
  if (!*ok) return out;
  for (const json& q : *it) {
    if (!q.is_object()) continue;
    Up u;
    u.room = text(q, "room");
    for (char& c : u.room) c = (char)std::tolower((unsigned char)c);
    if (u.room.size() != 11 || u.room.compare(0, 5, "crtlb") != 0) continue;   // another game's room (lobby_yg room_code)
    if (const auto n = q.find("players"); n != q.end() && n->is_number_integer()) u.players = std::clamp(n->get<int>(), 0, 64);
    if (const auto f = q.find("friends"); f != q.end() && f->is_array())
      for (const json& p : *f) if (p.is_object() && is_username(text(p, "username"))) u.friends.push_back(text(p, "username"));
    out.push_back(std::move(u));
  }
  return out;
}
Said read_reply(int status, const std::string& body, bool accept) {
  if (status == 0) return {false, "YouGame didn't answer. Try again."};
  if (status == 401) return {false, "YouGame wants you to sign in again."};
  if (status == 429) return {false, "Too many friend requests. Wait a moment."};
  const json j = json::parse(body, nullptr, false);
  bool no = !body.empty() && j.is_discarded();
  std::string why;
  if (j.is_object()) {
    for (const char* key : {"ok", "success"}) if (const auto it = j.find(key); it != j.end() && it->is_boolean() && !it->get<bool>()) no = true;
    if (const auto it = j.find("error"); it != j.end() && !it->is_null() && !(it->is_string() && it->get<std::string>().empty()) && !(it->is_boolean() && !it->get<bool>())) no = true;
    why = text(j, "message");
    if (why.empty()) why = text(j, "error");
  }
  if (status >= 200 && status < 300 && !no) return {true, accept ? "You're friends now." : "Friend request sent."};
  return {false, why.empty() ? "YouGame didn't take the friend request." : "YouGame: " + why};
}
uint64_t wait_ms(int refusals, uint64_t age_ms) {
  uint64_t w = std::max(age_ms, kSoonMs);
  for (int i = 0; i < refusals && w < kMostWaitMs; ++i) w *= 2;
  return refusals > 0 ? std::max(age_ms, std::min(w, kMostWaitMs)) : w;
}

std::shared_ptr<const Snapshot> snapshot() { std::lock_guard<std::mutex> lock(g_mx); return g_snap; }
void refresh() { std::lock_guard<std::mutex> lock(g_mx); g_soon = true; }

void want(const std::string& account_id, uint64_t age_ms, bool lobbies) {
  uint64_t gen;
  {
    std::lock_guard<std::mutex> lock(g_mx);
    if (account_id != g_account) {
      g_account = account_id;
      ++g_gen;
      g_at = g_lobbies_at = 0;
      g_refusals = 0;
      g_asking = g_sending = g_soon = false;
      const uint32_t said_n = g_snap->said_n;
      change([&](Snapshot& s) { const uint64_t n = s.n; s = Snapshot(); s.n = n; s.said_n = said_n; });
    }
    if (g_account.empty() || g_asking) return;
    const uint64_t now = now_ms(), since = now - g_at;
    const bool first = !g_at || (lobbies && !g_lobbies_at && !g_refusals);
    if (!first && since < wait_ms(g_refusals, g_soon ? kSoonMs : age_ms) &&
        !(lobbies && now - g_lobbies_at >= wait_ms(g_refusals, age_ms))) return;
    g_asking = true;
    g_soon = false;
    g_at = now;
    if (lobbies) g_lobbies_at = now;
    gen = g_gen;
  }
  std::thread([gen, lobbies] {
    const std::string slug = env::kSlug;
    const http::Reply r = auth::call("GET", "/api/games/" + slug + "/social?part=friends");
    bool ok = false, ups_ok = false;
    std::vector<Friend> list;
    if (r.status == 200) list = parse_friends(r.body, &ok);
    std::vector<Up> up;
    int up_status = -1;
    if (ok && lobbies) {
      const http::Reply q = auth::call("GET", "/api/friends/lobbies?slug=" + slug);
      up_status = q.status;
      if (q.status == 200) up = parse_lobbies(q.body, &ups_ok);
    }
    log::line("friends: list %d (%zu), lobbies %d (%zu of ours)", r.status, list.size(), up_status, up.size());
    std::lock_guard<std::mutex> lock(g_mx);
    if (gen != g_gen) return;
    g_asking = false;
    const bool refused = !ok || (lobbies && !ups_ok);
    g_refusals = refused ? std::min(g_refusals + 1, 10) : 0;
    change([&](Snapshot& s) {
      if (ok) { s.known = true; s.list = list; s.message.clear(); }
      else s.message = r.status == 0 ? "YouGame didn't answer." : r.status == 401 || r.status == 403 ? "YouGame doesn't share your friends with this game." : "YouGame answered " + std::to_string(r.status) + ".";
      if (lobbies) { s.lobbies_asked = true; s.lobbies_known = ups_ok; s.up = up; }
    });
  }).detach();
}

bool send(const std::string& username, bool accept) {
  uint64_t gen;
  {
    std::lock_guard<std::mutex> lock(g_mx);
    if (g_account.empty() || g_sending || !is_username(username)) return false;
    g_sending = true;
    gen = g_gen;
  }
  std::thread([gen, username, accept] {
    const http::Reply r = auth::call("POST", "/api/friends", json{{"action", accept ? "accept" : "request"}, {"username", username}}.dump());
    const Said said = read_reply(r.status, r.body, accept);
    log::line("friends: %s answered %d", accept ? "accept" : "request", r.status);
    std::lock_guard<std::mutex> lock(g_mx);
    if (gen != g_gen) return;
    g_sending = false;
    change([&](Snapshot& s) {
      s.said_ok = said.ok; s.said = said.words; s.said_to = said.ok ? username : std::string(); s.said_accept = accept; ++s.said_n;
      if (!said.ok) return;
      auto it = std::find_if(s.list.begin(), s.list.end(), [&](const Friend& f) { return same(f.username, username); });
      if (it == s.list.end()) { Friend f; f.username = f.name = username; it = s.list.insert(s.list.end(), f); it->online = true; }
      it->link = accept ? Link::Friends : it->link == Link::Friends ? Link::Requested : it->link;
    });
  }).detach();
  return true;
}

}  // namespace online::yg::friends
