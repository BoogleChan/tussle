// Offline test: runtime/online's room key, listing reader and ticket body against melee-unlocked 1.0.95.
// The room key is compared with 1.0.95's own header (reference/melee-unlocked-main), the rest with what its
// launcher bridge sends (port/app/launcher_yougame.cpp mpTicket) and the page formats its listing reader takes.
// Run (from game/port; MU = ../../reference/melee-unlocked-main/port/runtime/hle):
//   g++ -std=c++17 -Ithird_party -I$MU tests/yougame_online/yg_wire_test.cpp runtime/online/*.cpp -lpthread -o yg_wire_test
// SPDX-License-Identifier: GPL-2.0-or-later
#include <cassert>
#include <cstdio>
#include <string>
#include "yougame_compatibility.h"   // 1.0.95's
#include "../../runtime/online/yg_compat.h"
#include "../../runtime/online/yg_listing.h"
#include "../../runtime/online/yg_ticket.h"

using namespace online::yg;

// 1.0.95 yougame_link.cpp compatibility(mode): room_version() is online_version("any") with no listed pool,
// the engine counts except in Direct (mode 2), and the tag is the build's YOUGAME_COMPAT_TAG (empty).
std::string theirs(int mode, bool static_engine, const std::string& digest, const std::string& tag = "") {
  return yougame::compatibility_key(yougame::online_version("any"), false, "", static_engine && mode != 2, digest, tag);
}

int main() {
  // ---- the room key
  assert(compat::kOnlineProtocol == yougame::kOnlineProtocol);
  const std::string digest(64, 'a'), digest2 = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
  for (int mode : {0, 1, 2})
    for (bool st : {false, true})
      for (const std::string& d : {std::string(), digest, digest2})
        for (const std::string& tag : {std::string(), std::string("crt")}) {
          const std::string ours = compat::key((compat::Mode)mode, st, d, tag);
          assert(ours == theirs(mode, st, d, tag));
        }
  assert(compat::key(compat::Mode::Unranked, true) == "mu-any-p2-st");
  assert(compat::key(compat::Mode::Direct, true) == "mu-any-p2");
  assert(compat::key(compat::Mode::Ranked, false, "xyz").empty());   // a malformed digest: no key, no search

  // ---- the listing page
  const char* id1 = "11111111-1111-1111-1111-111111111111";
  const char* id2 = "22222222-2222-2222-2222-222222222222";
  const char* id3 = "33333333-3333-3333-3333-333333333333";
  // Records escaped inside a script, as the page has them.
  std::string page = std::string("<script>x={\\\"buildId\\\":\\\"") + id1 + "\\\",\\\"version\\\":\\\"1.0.95\\\",\\\"platform\\\":\\\"windows\\\"}," +
                     "{\\\"buildId\\\":\\\"" + id2 + "\\\",\\\"version\\\":\\\"1.0.95\\\",\\\"platform\\\":\\\"linux\\\"}</script>";
  assert(listing::records(page).size() == 2);
  assert(listing::native_build(page, "1.0.95", "windows") == id1);
  assert(listing::native_build(page, "1.0.95", "linux") == id2);
  assert(listing::native_build(page, "1.0.94", "windows").empty());
  // Numbered builds, the current release named as the game's version.
  std::string numbered = std::string("{\"version\":\"v1.0.95\"}") +
      "{\"buildId\":\"" + id1 + "\",\"version\":\"101\",\"platform\":\"windows\"}" +
      "{\"buildId\":\"" + id3 + "\",\"version\":\"103\",\"platform\":\"windows\"}";
  assert(listing::native_build(numbered, "1.0.95", "windows") == id3);
  assert(listing::native_build(numbered, "1.0.94", "windows").empty());
  // A suffixed record counts, a test build never does.
  std::string suffixed = std::string("{\"buildId\":\"") + id1 + "\",\"version\":\"1.0.95-online-test.3\",\"platform\":\"windows\"}";
  assert(listing::native_build(suffixed, "1.0.95", "windows") == id1);
  std::string test_build = std::string("{\"buildId\":\"") + id1 + "\",\"version\":\"1.0.95-test.3\",\"platform\":\"windows\"}";
  assert(listing::native_build(test_build, "1.0.95", "windows").empty());

  // ---- the release YouGame lists now: its page on 2026-12-18 had records for 1.0.96 (windows, linux),
  // numbered builds 102/103, "version":"v1.0.96" and "latest":null.
  std::string today = std::string("{\\\"latest\\\":null,\\\"version\\\":\\\"v1.0.96\\\"}") +
      "{\\\"buildId\\\":\\\"" + id1 + "\\\",\\\"version\\\":\\\"1.0.96\\\",\\\"platform\\\":\\\"windows\\\"}" +
      "{\\\"buildId\\\":\\\"" + id2 + "\\\",\\\"version\\\":\\\"1.0.96\\\",\\\"platform\\\":\\\"linux\\\"}" +
      "{\\\"buildId\\\":\\\"" + id3 + "\\\",\\\"version\\\":\\\"102\\\",\\\"platform\\\":\\\"windows\\\"}";
  assert(listing::current_release(today) == "1.0.96");
  assert(listing::native_build(today, "1.0.96", "windows") == id1);
  assert(listing::current_release(numbered) == "1.0.95");
  assert(listing::current_release("<html>nothing</html>").empty());
  assert(listing::newer("1.0.10", "1.0.9") && !listing::newer("1.0.9", "1.0.10") && !listing::newer("1.0.96", "1.0.96"));

  // ---- the ticket body, as 1.0.95's launcher bridge turns the game's mpTicket into the site's request
  ticket::Build b; b.exe_sha256 = std::string(64, 'e'); b.game_sha256 = "";
  ticket::Search s; s.mode = compat::Mode::Unranked; s.static_engine = true;
  nlohmann::json want = {{"slug", "melee-unlocked"}, {"player_id", "u1"}, {"name", "Tester"}, {"anonymous", false},
                         {"players", 2}, {"mode", "singles"}, {"queue", "casual"},
                         {"build", {{"version", compat::kProtocolRelease}, {"exe_sha256", b.exe_sha256}, {"game_sha256", ""}}},
                         {"native_build", id1}, {"links", false},
                         {"lobby", {{"version", 1}, {"minPlayers", 2}, {"maxLocalPlayers", 1}, {"compatibility", theirs(1, true, "")}}},
                         {"after_match", "stay"}};
  assert(ticket::body(s, "u1", "Tester", b, id1) == want);
  s.mode = compat::Mode::Direct; s.direct_code = "HERO#461";
  want.erase("after_match");
  want["direct"] = "HERO#461";
  want["lobby"]["compatibility"] = theirs(2, true, "");
  want.erase("native_build");
  assert(ticket::body(s, "u1", "Tester", b, "") == want);

  std::printf("yg_wire_test: ok\n");
  return 0;
}
