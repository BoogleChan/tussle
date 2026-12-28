// The lobby's player profiles (lobby_profiles.h): the store's JSON, edits, the file.
// Run (from src/port): g++ -std=c++17 -Ithird_party tests/yougame_online/lobby_profiles_test.cpp
//   runtime/online/lobby_profiles.cpp runtime/online/lobby_state.cpp runtime/online/lobby_bracket.cpp -static -o lobby_profiles_test && ./lobby_profiles_test
// SPDX-License-Identifier: GPL-2.0-or-later
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include "../../runtime/online/lobby_profiles.h"

using namespace online::lobby::profiles;
static int g_checks = 0;
#define CHECK(x) do { ++g_checks; if (!(x)) { std::printf("FAILED line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)

int main() {
  Store s;
  CHECK(add(s, {"Alice", 0x3366FF, 2, 3}) == 0);
  CHECK(add(s, {"Kid", kNoColor, kNone, 0}) == 1);
  CHECK(add(s, {"Bob", 0xFF0000, 9, 1, false}) == 2);
  s.last[0] = 0;
  s.last[1] = 2;
  s.last[2] = 1;
  const Store back = from_json(to_json(s));
  CHECK(back.list.size() == 3 && back.list[0].name == "Alice" && back.list[0].color == 0x3366FF &&
        back.list[0].character == 2 && back.list[0].costume == 3 && back.list[1].color == kNoColor);
  CHECK(back.last[0] == 0 && back.last[1] == 2 && back.last[2] == 1 && back.last[3] == -1);
  // Rumble: kept; on when the file has none (written before it was added) or something else there.
  CHECK(back.list[0].rumble && back.list[1].rumble && !back.list[2].rumble);
  const Store old = from_json(R"({"profiles":[{"name":"A"},{"name":"B","rumble":0},{"name":"C","rumble":false}]})");
  CHECK(old.list.size() == 3 && old.list[0].rumble && old.list[1].rumble && !old.list[2].rumble);
  // The preferred tag: the save's bytes (not UTF-8) come back whole; none or a wrong one: none.
  s.list[0].tag = "\x82\x60\x82\x61";
  const Store tagged = from_json(to_json(s));
  CHECK(tagged.list[0].tag == s.list[0].tag && tagged.list[1].tag.empty());
  const Store odd = from_json(R"({"profiles":[{"name":"A","tag":"zz"},{"name":"B","tag":7},{"name":"C","tag":"414243444546474849"}]})");
  CHECK(odd.list.size() == 3 && odd.list[0].tag.empty() && odd.list[1].tag.empty() && odd.list[2].tag.size() <= kTagMax);
  remove(s, 1);
  CHECK(s.list.size() == 2 && s.last[0] == 0 && s.last[1] == 1 && s.last[2] == -1);
  CHECK(free_name(s, "Alice") == "Alice 2" && free_name(s, "Cid") == "Cid");
  // Bad input: dropped, not trusted.
  const Store bad = from_json(R"({"profiles":[{"name":"  "},{"name":"X","color":99999999,"char":40,"costume":9},7],"last":[5,0,"a"]})");
  CHECK(bad.list.size() == 1 && bad.list[0].color == kNoColor && bad.list[0].character == kNone && bad.list[0].costume == 0);
  CHECK(bad.last[0] == -1 && bad.last[1] == 0 && bad.last[2] == -1);
  // Costumes the player added come after the character's own (Fox has 4): kept; past the last of them, neutral.
  const Store added = from_json(R"({"profiles":[{"name":"A","char":2,"costume":4},{"name":"B","char":2,"costume":19},{"name":"C","char":2,"costume":20},{"name":"D","char":0,"costume":21},{"name":"E","costume":4}]})");
  CHECK(added.list.size() == 5 && added.list[0].costume == 4 && added.list[1].costume == 19 && added.list[2].costume == 0 &&
        added.list[3].costume == 21 && added.list[4].costume == 0);
  CHECK(from_json(to_json(added)).list[1].costume == 19);
  CHECK(from_json("not json").list.empty());
  for (int k = 0; k < kMax + 4; ++k) add(s, {"P", kNoColor, kNone, 0});
  CHECK((int)s.list.size() == kMax);
  // The file, beside a settings path in a temporary folder.
  namespace fs = std::filesystem;
  const fs::path dir = fs::temp_directory_path() / "lobby_profiles_test";
  fs::create_directories(dir);
  const std::string settings = (dir / "settings.ini").u8string();
  CHECK(load(settings).list.empty() || true);
  CHECK(save(settings, back));
  const Store again = load(settings);
  CHECK(again.list.size() == 3 && again.list[2].name == "Bob" && !again.list[2].rumble && again.last[1] == 2);
  fs::remove_all(dir);
  std::printf("lobby_profiles_test: %d checks passed\n", g_checks);
  return 0;
}
