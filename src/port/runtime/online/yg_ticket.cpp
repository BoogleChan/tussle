// SPDX-License-Identifier: GPL-2.0-or-later
#include "yg_ticket.h"
#include <mutex>
#include "yg_account.h"
#include "yg_auth.h"
#include "yg_env.h"
#include "yg_listing.h"
#include "yg_log.h"
#ifdef _WIN32
#include <windows.h>
#include <bcrypt.h>
#include <fstream>
#include <vector>
#pragma comment(lib, "bcrypt.lib")
#endif

namespace online::yg::ticket {
using json = nlohmann::json;

namespace {
#ifdef _WIN32
std::string sha256_file(const std::wstring& path) {
  std::ifstream f(path, std::ios::binary);
  if (!f) return {};
  BCRYPT_ALG_HANDLE alg = nullptr;
  BCRYPT_HASH_HANDLE h = nullptr;
  if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) return {};
  std::string out;
  if (BCryptCreateHash(alg, &h, nullptr, 0, nullptr, 0, 0) == 0) {
    std::vector<char> buf(1 << 20);
    while (f) {
      f.read(buf.data(), (std::streamsize)buf.size());
      if (f.gcount() > 0) BCryptHashData(h, (PUCHAR)buf.data(), (ULONG)f.gcount(), 0);
    }
    unsigned char digest[32];
    if (BCryptFinishHash(h, digest, sizeof digest, 0) == 0) {
      static const char* hexd = "0123456789abcdef";
      for (unsigned char c : digest) { out += hexd[c >> 4]; out += hexd[c & 15]; }
    }
    BCryptDestroyHash(h);
  }
  BCryptCloseAlgorithmProvider(alg, 0);
  return out;
}
#endif
}  // namespace

Build this_build() {
  static std::once_flag once;
  static Build b;
  std::call_once(once, [] {
#ifdef _WIN32
    wchar_t path[MAX_PATH] = {};
    const DWORD n = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (n > 0 && n < MAX_PATH) b.exe_sha256 = sha256_file(path);
#endif
  });
  return b;
}

json body(const Search& s, const std::string& player_id, const std::string& name, const Build& build,
          const std::string& native_build) {
  const bool ranked = s.mode == compat::Mode::Ranked;
  json b{{"slug", env::kSlug}, {"player_id", player_id}, {"name", name}, {"anonymous", false},
         {"players", 2}, {"mode", "singles"}, {"queue", ranked ? "ranked" : "casual"},
         {"build", {{"version", build.version}, {"exe_sha256", build.exe_sha256}, {"game_sha256", build.game_sha256}}}};
  if (!native_build.empty()) b["native_build"] = native_build;
  b["links"] = false;
  b["lobby"] = {{"version", 1}, {"minPlayers", 2}, {"maxLocalPlayers", 1},
                {"compatibility", compat::key(s.mode, s.static_engine, s.rules_digest, s.tag)}};
  if (!s.room.empty()) {   // a private room by its code, never a queue
    b["queue"] = "private";
    b["room"] = s.room;
    b["players"] = s.players;
    return b;
  }
  if (s.mode == compat::Mode::Direct) b["direct"] = s.direct_code;
  if (s.mode == compat::Mode::Unranked) b["after_match"] = "stay";   // Unranked keeps its two players together
  if (ranked && s.ranked_contract.is_object())
    for (const char* k : {"bestOf", "winsRequired", "rulesVersion"})
      if (s.ranked_contract.count(k)) b[k] = s.ranked_contract[k];
  return b;
}

Ticket request(const Search& s) {
  Ticket t;
  if (s.room.empty() && s.mode == compat::Mode::Direct && s.direct_code.empty()) { t.error = "Type the other player's YouGame connect code."; return t; }
  if (compat::key(s.mode, s.static_engine, s.rules_digest, s.tag).empty()) { t.error = "This search's rules are not valid."; return t; }
  const account::Account a = account::fetch();
  if (!a.ok) { t.error = a.signed_out ? "Sign in to YouGame in Settings > Online > YouGame." : a.error; t.code = a.signed_out ? "signed_out" : ""; return t; }
  Build build = this_build();
  const listing::Result l = listing::fetch();
  if (!l.release.empty()) build.version = l.release;
  const json req = body(s, a.id, a.name, build, l.native_build);
  log::line("ticket: %s as release %s, YouGame's record of it %s, room key %s",
            !s.room.empty() ? "private room" : s.mode == compat::Mode::Direct ? "Direct" : s.mode == compat::Mode::Ranked ? "Ranked" : "Unranked",
            build.version.c_str(), l.native_build.empty() ? "not named" : "named",
            req["lobby"]["compatibility"].get<std::string>().c_str());
  const http::Reply r = auth::call("POST", "/api/multiplayer/ticket", req.dump());
  const json j = json::parse(r.body, nullptr, false);
  const bool obj = j.is_object();
  if (r.status != 200 || !obj || j.count("error")) {
    t.code = obj && j.count("code") && j["code"].is_string() ? j["code"].get<std::string>() : "";
    if (obj && j.count("error_description") && j["error_description"].is_string()) t.error = j["error_description"];
    else if (obj && j.count("error") && j["error"].is_string()) t.error = j["error"];
    else t.error = r.status ? "YouGame could not find a match (" + std::to_string(r.status) + ")" : r.error;
    if (r.status == 401) { t.code = "signed_out"; t.error = "The YouGame sign-in ended. Sign in again in Settings > Online > YouGame."; }
    return t;
  }
  t.answer = j;
  if (j.count("url") && j["url"].is_string()) t.url = j["url"];
  if (j.count("ticket") && j["ticket"].is_string()) t.pass = j["ticket"];
  if (j.count("room") && j["room"].is_string()) t.room = j["room"];
  t.ok = !t.url.empty() && !t.pass.empty();
  if (!t.ok) t.error = "YouGame's answer had no room to join";
  return t;
}

}  // namespace online::yg::ticket
