// SPDX-License-Identifier: GPL-2.0-or-later
#include "yg_auth.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <iterator>
#include <fstream>
#include <mutex>
#include <thread>
#include <nlohmann/json.hpp>
#include "yg_env.h"
#ifdef _WIN32
#include <windows.h>
#include <wincrypt.h>
#pragma comment(lib, "crypt32.lib")
#endif

namespace online::yg::auth {
namespace {
using json = nlohmann::json;
using Clock = std::chrono::steady_clock;

std::mutex g_mx;
std::string g_store;                 // the encrypted file
std::string g_client;                // the game's OAuth client id (asked once per site)
std::string g_client_site;
std::string g_refresh, g_access;
Clock::time_point g_access_until{};
bool g_loaded = false;
// The code being approved.
std::string g_device_code;
int g_interval_s = 5;
Clock::time_point g_code_until{};

json parse(const std::string& s) {
  json j = json::parse(s, nullptr, false);
  return j.is_discarded() || !j.is_object() ? json::object() : j;
}
std::string str(const json& j, const char* k) {
  return j.count(k) && j[k].is_string() ? j[k].get<std::string>() : std::string();
}
int num(const json& j, const char* k, int fallback) {
  return j.count(k) && j[k].is_number_integer() ? j[k].get<int>() : fallback;
}

// ---- the saved sign-in (DPAPI for this Windows user; elsewhere plain, in a file only the user reads)
std::string protect(const std::string& plain) {
#ifdef _WIN32
  DATA_BLOB in{(DWORD)plain.size(), (BYTE*)plain.data()}, out{};
  if (!CryptProtectData(&in, L"slippi-crt-recomp YouGame", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out))
    return {};
  std::string s((const char*)out.pbData, out.cbData);
  LocalFree(out.pbData);
  return s;
#else
  return plain;
#endif
}
std::string unprotect(const std::string& data) {
#ifdef _WIN32
  DATA_BLOB in{(DWORD)data.size(), (BYTE*)data.data()}, out{};
  if (!CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) return {};
  std::string s((const char*)out.pbData, out.cbData);
  SecureZeroMemory(out.pbData, out.cbData);
  LocalFree(out.pbData);
  return s;
#else
  return data;
#endif
}
// Caller holds g_mx.
void load_locked() {
  if (g_loaded) return;
  g_loaded = true;
  if (g_store.empty()) return;
  std::ifstream in(g_store, std::ios::binary);
  const std::string data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  const json j = parse(unprotect(data));
  // A sign-in belongs to one site: a staging sign-in is not offered to production.
  if (str(j, "site") == env::site()) g_refresh = str(j, "refresh");
}
void save_locked() {
  if (g_store.empty()) return;
  if (g_refresh.empty()) { std::remove(g_store.c_str()); return; }
  const std::string data = protect(json{{"site", env::site()}, {"refresh", g_refresh}}.dump());
  if (data.empty()) return;   // could not encrypt: keep nothing rather than keep it plain
  std::ofstream out(g_store, std::ios::binary | std::ios::trunc);
  out << data;
}

http::Reply post_form(const std::string& path, const std::string& form) {
  return http::request("POST", env::site() + path,
                       {"Content-Type: application/x-www-form-urlencoded", "Accept: application/json"}, form);
}
// Caller holds g_mx. Empty when YouGame did not answer.
std::string client_locked(std::string* why) {
  const std::string site = env::site();
  if (!g_client.empty() && g_client_site == site) return g_client;
  const http::Reply r = http::request("GET", site + "/oauth/game-client?game=" + http::form_part(env::kSlug),
                                      {"Accept: application/json"}, "");
  g_client = str(parse(r.body), "client_id");
  g_client_site = site;
  if (g_client.empty() && why) *why = r.status ? "YouGame answered " + std::to_string(r.status) + " (no game client)" : r.error;
  return g_client;
}
// Caller holds g_mx.
void take_locked(const json& t) {
  const std::string refresh = str(t, "refresh_token");
  if (!refresh.empty()) { g_refresh = refresh; save_locked(); }
  g_access = str(t, "access_token");
  g_access_until = Clock::now() + std::chrono::seconds(std::max(60, num(t, "expires_in", 3600)) - 60);
}
// A current access token, renewed when it runs out or when force is set. Empty: not signed in or no answer.
std::string token(bool force, std::string* why) {
  std::lock_guard<std::mutex> lock(g_mx);
  load_locked();
  if (!force && !g_access.empty() && Clock::now() < g_access_until) return g_access;
  if (g_refresh.empty()) { if (why) *why = "not signed in to YouGame"; return {}; }
  const std::string id = client_locked(why);
  if (id.empty()) return {};
  const http::Reply r = post_form("/oauth/token", "grant_type=refresh_token&refresh_token=" + http::form_part(g_refresh) +
                                                      "&client_id=" + http::form_part(id));
  const json t = parse(r.body);
  if (r.status == 200 && t.count("access_token")) { take_locked(t); return g_access; }
  if (r.status == 400 && str(t, "error") == "invalid_grant") {   // the sign-in ended on YouGame's side
    g_refresh.clear(); g_access.clear(); save_locked();
    if (why) *why = "the YouGame sign-in ended; sign in again";
    return {};
  }
  if (why) *why = r.status ? "YouGame answered " + std::to_string(r.status) : r.error;
  return {};
}
}  // namespace

void init(const std::string& store_path) {
  std::lock_guard<std::mutex> lock(g_mx);
  if (g_store == store_path) return;
  g_store = store_path;
  g_loaded = false;
  g_refresh.clear(); g_access.clear();
}

bool has_saved_sign_in() {
  std::lock_guard<std::mutex> lock(g_mx);
  load_locked();
  return !g_refresh.empty();
}

CodePrompt start() {
  CodePrompt p;
  std::lock_guard<std::mutex> lock(g_mx);
  const std::string id = client_locked(&p.error);
  if (id.empty()) { if (p.error.empty()) p.error = "YouGame did not answer"; return p; }
  const http::Reply r = post_form("/oauth/device_authorization",
                                  "client_id=" + http::form_part(id) + "&scope=player&device_label=" +
                                      http::form_part("slippi-crt-recomp"));
  const json a = parse(r.body);
  if (r.status != 200) { p.error = r.status ? "YouGame answered " + std::to_string(r.status) : r.error; return p; }
  g_device_code = str(a, "device_code");
  g_interval_s = std::max(2, num(a, "interval", 5));
  p.expires_s = std::max(60, num(a, "expires_in", 600));
  g_code_until = Clock::now() + std::chrono::seconds(p.expires_s);
  p.user_code = str(a, "user_code");
  p.link_short = str(a, "verification_uri");
  p.link = str(a, "verification_uri_complete");
  if (p.link.empty()) p.link = p.link_short;
  p.ok = !g_device_code.empty() && !p.user_code.empty();
  if (!p.ok) p.error = "YouGame gave no code";
  return p;
}

Wait wait(const std::atomic<bool>* cancel, std::string* why) {
  std::string local;
  if (!why) why = &local;
  for (;;) {
    std::string dc, id;
    int wait_s;
    {
      std::lock_guard<std::mutex> lock(g_mx);
      if (g_device_code.empty()) { *why = "no code was started"; return Wait::Failed; }
      if (Clock::now() > g_code_until) { g_device_code.clear(); *why = "the code ran out"; return Wait::Expired; }
      dc = g_device_code; id = g_client; wait_s = g_interval_s;
    }
    // Sleep in small steps so a cancel is quick.
    for (int i = 0; i < wait_s * 10; ++i) {
      if (cancel && *cancel) {
        std::lock_guard<std::mutex> lock(g_mx);
        g_device_code.clear();
        *why = "cancelled";
        return Wait::Cancelled;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    const http::Reply r = post_form("/oauth/token", "grant_type=" +
                                                        http::form_part("urn:ietf:params:oauth:grant-type:device_code") +
                                                        "&device_code=" + http::form_part(dc) + "&client_id=" + http::form_part(id));
    if (r.status == 0) continue;   // no answer this time: keep waiting while the code lasts
    const json t = parse(r.body);
    if (r.status == 200 && t.count("access_token")) {
      std::lock_guard<std::mutex> lock(g_mx);
      take_locked(t);
      g_loaded = true;
      g_device_code.clear();
      return Wait::SignedIn;
    }
    const std::string err = str(t, "error");
    if (err == "authorization_pending") continue;
    if (err == "slow_down") { std::lock_guard<std::mutex> lock(g_mx); g_interval_s += 5; continue; }
    std::lock_guard<std::mutex> lock(g_mx);
    g_device_code.clear();
    if (err == "expired_token") { *why = "the code ran out"; return Wait::Expired; }
    *why = err == "access_denied" ? "the sign-in was declined" : err.empty() ? "YouGame answered " + std::to_string(r.status) : "YouGame said " + err;
    return Wait::Failed;
  }
}

void sign_out() {
  std::lock_guard<std::mutex> lock(g_mx);
  g_refresh.clear(); g_access.clear(); g_device_code.clear();
  g_loaded = true;
  save_locked();
}

http::Reply call(const std::string& method, const std::string& path, const std::string& json_body) {
  http::Reply last;
  for (int attempt = 0; attempt < 2; ++attempt) {
    std::string why;
    const std::string t = token(attempt == 1, &why);
    if (t.empty()) {
      // A renewal that failed after a 401: the sign-in has ended (or YouGame did not answer).
      if (attempt == 1 && last.status == 401) return last;
      http::Reply r; r.error = why; return r;
    }
    std::vector<std::string> h = {"Authorization: Bearer " + t, "Accept: application/json"};
    if (!json_body.empty()) h.push_back("Content-Type: application/json");
    last = http::request(method, env::site() + path, h, json_body);
    if (last.status != 401) return last;
  }
  return last;
}

}  // namespace online::yg::auth
