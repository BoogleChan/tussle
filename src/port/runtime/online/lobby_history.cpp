// SPDX-License-Identifier: GPL-2.0-or-later
#include "lobby_history.h"
#include <algorithm>
#include <cctype>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>
#include <nlohmann/json.hpp>
#include "lobby_yg.h"
#include "yg_log.h"

namespace online::lobby::history {
namespace fs = std::filesystem;
using nlohmann::json;
namespace {
std::mutex g_mx;
Store g_store;
fs::path g_path;
uint64_t g_changes = 0;

std::string text(const json& j, const char* key, size_t most) {
  const auto it = j.find(key);
  return it != j.end() && it->is_string() ? it->get<std::string>().substr(0, most) : std::string();
}
int64_t number(const json& j, const char* key, int64_t without) {
  const auto it = j.find(key);
  return it != j.end() && it->is_number_integer() ? it->get<int64_t>() : without;
}
bool is_code(const std::string& s) { return !s.empty() && yg::typed_code(s) == s; }

// Under g_mx: written beside, then moved over the old file.
void save() {
  ++g_changes;
  if (g_path.empty()) return;
  fs::path tmp = g_path;
  tmp += ".tmp";
  bool ok;
  {
    std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
    f << to_json(g_store);
    ok = f.good();
  }
  std::error_code ec;
  if (ok) fs::rename(tmp, g_path, ec);
  if (ok && !ec) return;
  online::yg::log::line("lobby history: could not write lobby_history.json");
  fs::remove(tmp, ec);
}
}  // namespace

bool same(const std::string& a, const std::string& b) {
  return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](unsigned char x, unsigned char y) { return std::tolower(x) == std::tolower(y); });
}

std::string to_json(const Store& s) {
  json list = json::array();
  for (const Past& p : s.list)
    list.push_back({{"code", p.code}, {"name", p.name}, {"owner", p.owner}, {"ownerUser", p.owner_user}, {"char", p.character}, {"costume", p.costume}, {"last", p.last}});
  json j = {{"lobbies", list}, {"listed", s.listed}};
  if (!s.own.empty()) j["own"] = s.own;
  if (!s.declined.empty()) j["declined"] = s.declined;
  return j.dump(1, ' ', false, json::error_handler_t::replace);
}
Store from_json(const std::string& body) {
  Store s;
  const json j = json::parse(body, nullptr, false);
  if (!j.is_object()) return s;
  if (const auto it = j.find("lobbies"); it != j.end() && it->is_array())
    for (const json& q : *it) {
      if (!q.is_object() || s.list.size() >= kMax) continue;
      Past p;
      p.code = text(q, "code", 16);
      if (!is_code(p.code) || std::any_of(s.list.begin(), s.list.end(), [&](const Past& o) { return o.code == p.code; })) continue;
      p.name = text(q, "name", 64);
      p.owner = text(q, "owner", 64);
      p.owner_user = text(q, "ownerUser", 64);
      p.character = (int)std::clamp<int64_t>(number(q, "char", -1), -1, 25);
      p.costume = (int)std::clamp<int64_t>(number(q, "costume", 0), 0, 63);
      p.last = std::max<int64_t>(0, number(q, "last", 0));
      s.list.push_back(std::move(p));
    }
  if (const auto it = j.find("own"); it != j.end() && it->is_object())
    for (auto q = it->begin(); q != it->end(); ++q)
      if (is_code(q.key()) && q.value().is_string() && is_code(q.value().get<std::string>())) s.own[q.key()] = q.value().get<std::string>();
  if (const auto it = j.find("declined"); it != j.end() && it->is_array())
    for (const json& q : *it) if (q.is_string() && s.declined.size() < 200) s.declined.push_back(q.get<std::string>().substr(0, 64));
  if (const auto it = j.find("listed"); it != j.end() && it->is_boolean()) s.listed = it->get<bool>();
  return s;
}

void put(Store& s, const Past& p) {
  if (!is_code(p.code)) return;
  Past q = p;
  for (const Past& o : s.list)
    if (o.code == p.code) {
      if (q.name.empty()) q.name = o.name;
      if (q.owner.empty()) { q.owner = o.owner; q.owner_user = o.owner_user; q.character = o.character; q.costume = o.costume; }
    }
  drop(s, p.code);
  s.list.insert(s.list.begin(), std::move(q));
  if (s.list.size() > kMax) s.list.resize(kMax);
}
void drop(Store& s, const std::string& code) {
  s.list.erase(std::remove_if(s.list.begin(), s.list.end(), [&](const Past& p) { return p.code == code; }), s.list.end());
}

std::string day(int64_t then, int64_t now) {
  auto local = [](int64_t at) { const std::time_t t = (std::time_t)at; const std::tm* q = std::localtime(&t); return q ? *q : std::tm{}; };
  const std::tm a = local(then), b = local(now);
  auto is = [&](const std::tm& q) { return a.tm_year == q.tm_year && a.tm_yday == q.tm_yday; };
  if (is(b)) return "Today";
  std::tm y = b;   // yesterday's noon: right over a clock change too
  y.tm_mday -= 1; y.tm_hour = 12; y.tm_min = y.tm_sec = 0; y.tm_isdst = -1;
  std::mktime(&y);
  if (is(y)) return "Yesterday";
  static const char* const kMonth[12] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
  const std::string month = kMonth[std::clamp(a.tm_mon, 0, 11)];
  return month + " " + std::to_string(a.tm_year == b.tm_year ? a.tm_mday : a.tm_year + 1900);
}

void open(const std::string& settings_path) {
  std::lock_guard<std::mutex> lock(g_mx);
  std::error_code ec;
  fs::path base = fs::u8path(settings_path).parent_path();
  if (base.empty()) base = fs::current_path(ec);
  g_path = base / "lobby_history.json";
  std::ifstream f(g_path, std::ios::binary);
  std::stringstream ss;
  if (f) ss << f.rdbuf();
  g_store = from_json(ss.str());
  ++g_changes;
}
Store all() { std::lock_guard<std::mutex> lock(g_mx); return g_store; }
uint64_t changes() { std::lock_guard<std::mutex> lock(g_mx); return g_changes; }
void seen(const Past& p) { std::lock_guard<std::mutex> lock(g_mx); put(g_store, p); save(); }
void remove(const std::string& code) { std::lock_guard<std::mutex> lock(g_mx); drop(g_store, code); save(); }
void decline(const std::string& username, bool on) {
  std::lock_guard<std::mutex> lock(g_mx);
  std::vector<std::string>& d = g_store.declined;
  const size_t was = d.size();
  d.erase(std::remove_if(d.begin(), d.end(), [&](const std::string& q) { return same(q, username); }), d.end());
  if (on) d.push_back(username);
  if (on || d.size() != was) save();
}
void set_listed() {
  std::lock_guard<std::mutex> lock(g_mx);
  if (g_store.listed) return;
  g_store.listed = true;
  save();
}
std::string own_code(const std::string& account_id) {
  const std::string first = yg::player_code(account_id);
  std::lock_guard<std::mutex> lock(g_mx);
  const auto it = g_store.own.find(first);
  return it != g_store.own.end() ? it->second : first;
}
std::string new_own_code(const std::string& account_id) {
  const std::string first = yg::player_code(account_id);
  if (first.empty()) return {};
  const std::string made = yg::new_code();
  std::lock_guard<std::mutex> lock(g_mx);
  g_store.own[first] = made;
  save();
  return made;
}

}  // namespace online::lobby::history
