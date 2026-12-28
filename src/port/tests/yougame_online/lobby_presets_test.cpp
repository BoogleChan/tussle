// The New room window's presets (app/launcher/lobby_presets.h): ours, the store's JSON, names, the file.
// Run (from src/port): g++ -std=c++17 -Ithird_party tests/yougame_online/lobby_presets_test.cpp
//   app/launcher/lobby_presets.cpp -static -o lobby_presets_test && ./lobby_presets_test
// SPDX-License-Identifier: GPL-2.0-or-later
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <set>
#include "../../app/launcher/lobby_presets.h"

using namespace launcher;
using namespace launcher::presets;
static int g_checks = 0;
#define CHECK(x) do { ++g_checks; if (!(x)) { std::printf("FAILED line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)

int main() {
  const std::vector<Preset>& o = ours();
  CHECK(o.size() == 10 && o[0].name == "Standard" && o[0].rules.mode == 1 && o[0].rules.stocks == 4 && o[0].rules.minutes == 8 && o[0].rules.ports == 4);
  std::set<std::string> names;
  for (const Preset& p : o) { names.insert(p.name); CHECK(*p.say && *p.section); }
  CHECK(names.size() == o.size());
  CHECK(o[2].rules.set == 1 && o[2].rules.ports == 2 && o[4].rules.set == 5 && o[5].rules.teams && o[5].rules.ports == 4);
  CHECK(o[7].rules.rotation == 2 && o[7].rules.rotation_wins == 3 && o[8].rules.rotation == 3);

  // Every rule goes to the file and back.
  Store s;
  Preset p;
  p.name = "Mine";
  NewRoomView& r = p.rules;
  r.special = 19; r.mode = 0; r.stocks = 9; r.goals = 25; r.hold = 45; r.minutes = 0; r.handicap = 2; r.damage_tenths = 15; r.stage_select = 5; r.random_stages = {4, 30};
  r.teams = true; r.skip_results = true; r.ports = 3; r.ports_by = 1; r.set = 4; r.rotation = 2; r.rotation_wins = 7; r.first_strike = 2;
  r.spectators = false; r.joining = false; r.set_ps_starter = true; r.runback = 1;
  s.list.push_back(p);
  s.last = "Doubles best of 3";
  const Store back = from_json(to_json(s));
  CHECK(back.list.size() == 1 && back.last == s.last && to_json(back) == to_json(s));
  const NewRoomView& b = back.list[0].rules;
  CHECK(b.special == 19 && b.mode == 0 && b.stocks == 9 && b.goals == 25 && b.hold == 45 && b.minutes == 0 && b.handicap == 2 && b.damage_tenths == 15 && b.stage_select == 5);
  CHECK(b.random_stages == r.random_stages && b.teams && b.skip_results && b.ports == 3 && b.ports_by == 1 && b.set == 4);
  CHECK(b.rotation == 2 && b.rotation_wins == 7 && b.first_strike == 2 && !b.spectators && !b.joining && b.set_ps_starter && b.runback == 1);
  // Using one leaves the room's name.
  NewRoomView room;
  room.name = "Hall";
  apply(room, b);
  CHECK(room.name == "Hall" && room.stocks == 9);

  // Bad input: dropped, or Standard's.
  const Store bad = from_json(R"({"presets":[{"name":"  "},7,{"name":"A","stocks":0,"ports":9,"teams":3,"stages":[2,99],"set":"x"},{"name":"A"},{"name":"Standard"}],"last":5})");
  CHECK(bad.list.size() == 3 && bad.last.empty() && bad.list[0].rules.stocks == 4 && bad.list[0].rules.ports == 4 && !bad.list[0].rules.teams);
  CHECK(bad.list[0].rules.random_stages.size() == 6 && bad.list[0].rules.set == 0 && bad.list[1].name == "A 2" && bad.list[2].name == "Standard 2");
  CHECK(from_json("not json").list.empty() && from_json("[]").list.empty());
  // Names: no two the same, ours too, never too long.
  CHECK(free_name(s, "Mine") == "Mine 2" && free_name(s, "Mine", 0) == "Mine" && free_name(s, "Best of 3") == "Best of 3 2");
  CHECK(free_name(s, "Doubles best of 3").size() <= kNameMax && free_name(s, "").empty());
  Store full;
  for (int i = 0; i < kMax + 5; ++i) full.list.push_back(p);
  CHECK((int)from_json(to_json(full)).list.size() == kMax);

  // The file.
  namespace fs = std::filesystem;
  const fs::path dir = fs::temp_directory_path() / "lobby_presets_test";
  fs::remove_all(dir);
  fs::create_directories(dir);
  const std::string settings = (dir / "settings.ini").u8string();
  CHECK(load(settings).list.empty() && save(settings, s) && save(settings, s) && to_json(load(settings)) == to_json(s));
  fs::remove_all(dir);
  std::printf("lobby_presets_test: %d checks passed\n", g_checks);
  return 0;
}
