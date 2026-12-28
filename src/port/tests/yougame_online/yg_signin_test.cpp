// Offline test of runtime/online's sign-in (yg_auth, yg_account, yg_session) against a fake YouGame site
// that answers like the requests in 1.0.95's launcher_yougame.cpp codeflow.
// Run (Linux or WSL, from game/port): g++ -std=c++17 -Ithird_party tests/yougame_online/yg_signin_test.cpp runtime/online/*.cpp -lpthread -o yg_signin_test && ./yg_signin_test
// SPDX-License-Identifier: GPL-2.0-or-later
#include <cassert>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <string>
#include <thread>
#include "../../runtime/online/yg_account.h"
#include "../../runtime/online/yg_auth.h"
#include "../../runtime/online/yg_env.h"
#include "../../runtime/online/yg_http.h"
#include "../../runtime/online/yg_session.h"

using namespace online::yg;

int g_polls = 0, g_refreshes = 0;
bool g_refresh_dead = false;
std::string g_last_body;

http::Reply fake(const std::string& method, const std::string& url, const std::vector<std::string>& headers, const std::string& body) {
  http::Reply r;
  const std::string site = env::site();
  assert(url.rfind(site, 0) == 0);
  const std::string path = url.substr(site.size());
  g_last_body = body;
  if (method == "GET" && path == "/oauth/game-client?game=melee-unlocked") { r.status = 200; r.body = R"({"client_id":"cid"})"; return r; }
  if (method == "POST" && path == "/oauth/device_authorization") {
    assert(body.find("client_id=cid") != std::string::npos && body.find("scope=player") != std::string::npos);
    r.status = 200;
    r.body = R"({"device_code":"dev","user_code":"ABCD-EFGH","verification_uri":"https://yougame.co/link","verification_uri_complete":"https://yougame.co/link?code=ABCD-EFGH","interval":2,"expires_in":600})";
    return r;
  }
  if (method == "POST" && path == "/oauth/token") {
    if (body.find("device_code=dev") != std::string::npos) {
      if (++g_polls < 2) { r.status = 400; r.body = R"({"error":"authorization_pending"})"; return r; }
      r.status = 200; r.body = R"({"access_token":"a1","refresh_token":"r1","expires_in":3600})"; return r;
    }
    if (body.find("grant_type=refresh_token") != std::string::npos) {
      ++g_refreshes;
      if (g_refresh_dead) { r.status = 400; r.body = R"({"error":"invalid_grant"})"; return r; }
      r.status = 200; r.body = R"({"access_token":"a2","expires_in":3600})"; return r;
    }
  }
  if (method == "GET" && path == "/api/multiplayer/code") {
    bool a1 = false, a2 = false;
    for (auto& h : headers) { a1 |= h == "Authorization: Bearer a1"; a2 |= h == "Authorization: Bearer a2"; }
    if (a1 || a2) { r.status = 200; r.body = R"({"code":"TEST#123","account":"u1","name":"Tester"})"; return r; }
    r.status = 401; return r;
  }
  r.status = 404;
  return r;
}

session::Snapshot wait_for(session::State st, int ms = 10000) {
  for (int i = 0; i < ms / 20; ++i) {
    const auto s = session::snapshot();
    if (s.state == st) return s;
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
  }
  std::fprintf(stderr, "timed out waiting for state %d (now %d: %s)\n", (int)st, (int)session::snapshot().state,
               session::snapshot().message.c_str());
  std::exit(1);
}

int main() {
  const auto dir = std::filesystem::temp_directory_path() / "yg_signin_test";
  std::filesystem::remove_all(dir);
  std::filesystem::create_directories(dir);
  http::set_transport_for_tests(fake);

  session::init((dir / "settings.ini").string());
  assert(session::snapshot().state == session::State::SignedOut);
  assert(session::account_value(session::snapshot()) == "Not signed in");

  session::begin_sign_in();
  auto s = wait_for(session::State::ShowingCode);
  assert(s.user_code == "ABCD-EFGH" && s.link_short == "https://yougame.co/link" && s.code_seq > 0);
  assert(session::approval_link(s) == "https://yougame.co/link?code=ABCD-EFGH");
  assert(session::sign_in_value(s) == "ABCD-EFGH");
  {  // a link to anywhere else is never opened
    session::Snapshot evil = s; evil.link = "https://evil.example/link"; evil.link_short = "javascript:x";
    assert(session::approval_link(evil) == "https://yougame.co/link");
  }
  s = wait_for(session::State::SignedIn);
  assert(s.name == "Tester" && s.code == "TEST#123");
  assert(session::account_value(s) == "Tester (TEST#123)");
  assert(session::approval_link(session::snapshot()).rfind("https://yougame.co/", 0) == 0);
  assert(std::filesystem::exists(dir / "yougame_signin.dat"));

  // A new run: the saved sign-in is renewed with the refresh token, then the account is read.
  auth::init((dir / "other").string());
  auth::init((dir / "yougame_signin.dat").string());
  assert(auth::has_saved_sign_in());
  account::Account a = account::fetch();
  assert(a.ok && a.code == "TEST#123" && g_refreshes == 1);

  // YouGame ends the sign-in: the next renewal is refused, and the saved file goes.
  auth::init((dir / "x").string());
  auth::init((dir / "yougame_signin.dat").string());
  g_refresh_dead = true;
  a = account::fetch();
  assert(!a.ok && a.signed_out);
  assert(!std::filesystem::exists(dir / "yougame_signin.dat"));

  // Cancel while the code shows.
  session::sign_out();
  g_polls = -1000;   // never approved
  session::begin_sign_in();
  wait_for(session::State::ShowingCode);
  session::cancel();
  assert(session::snapshot().state == session::State::SignedOut);

  std::printf("yg_signin_test: ok\n");
  return 0;
}
