// The New room window's presets (lobby_presets.h).
// SPDX-License-Identifier: GPL-2.0-or-later
#include "lobby_presets.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <nlohmann/json.hpp>

namespace launcher::presets {
namespace fs = std::filesystem;
using json = nlohmann::json;

namespace {
// Every number and switch of the rules by its name in the file, with the values it may have.
struct Number { const char* key; int NewRoomView::*at; int lo, hi; };
constexpr Number kNumbers[] = {
    {"special", &NewRoomView::special, 0, 21}, {"mode", &NewRoomView::mode, 0, 3}, {"stocks", &NewRoomView::stocks, 1, 99},
    {"goals", &NewRoomView::goals, 1, 99}, {"hold", &NewRoomView::hold, 1, 99},
    {"minutes", &NewRoomView::minutes, 0, 99}, {"handicap", &NewRoomView::handicap, 0, 2},
    {"damage", &NewRoomView::damage_tenths, 5, 20}, {"stageSelect", &NewRoomView::stage_select, 0, 5},
    {"ports", &NewRoomView::ports, 2, 4}, {"portsBy", &NewRoomView::ports_by, 0, 1}, {"set", &NewRoomView::set, 0, 5},
    {"rotation", &NewRoomView::rotation, 0, 3}, {"rotationWins", &NewRoomView::rotation_wins, 2, 9},
    {"firstStrike", &NewRoomView::first_strike, 0, 2}, {"runback", &NewRoomView::runback, 0, 2}};
struct Switch { const char* key; bool NewRoomView::*at; };
constexpr Switch kSwitches[] = {
    {"teams", &NewRoomView::teams}, {"skipResults", &NewRoomView::skip_results}, {"spectators", &NewRoomView::spectators},
    {"joining", &NewRoomView::joining}, {"stadiumStarter", &NewRoomView::set_ps_starter}};

std::string text_of(const json& j, const char* key, size_t max) {
  const auto it = j.find(key);
  std::string out;
  if (it == j.end() || !it->is_string()) return out;
  for (char ch : it->get<std::string>())   // what Melee's font has (lobby_screen.cpp sanitize)
    if (ch >= 32 && ch < 127 && ch != '\\' && ch != '`' && out.size() < max) out += ch;
  return out.find_first_not_of(' ') == std::string::npos ? std::string() : out;
}
}  // namespace

const std::vector<Preset>& ours() {
  static const std::vector<Preset> list = [] {
    std::vector<Preset> v;
    auto add = [&](const char* section, const char* name, const char* say) -> NewRoomView& {
      v.push_back({name, {}, say, section});
      return v.back().rules;
    };
    add("STANDARD", "Standard", "4 stocks, 8 minutes.");
    add("STANDARD", "Doubles", "Two teams, 4 stocks, 8 minutes.").teams = true;
    auto set = [&](const char* name, const char* say, int length) { NewRoomView& r = add("SETS", name, say); r.set = length; r.ports = 2; };
    set("Best of 3", "Strike the stages. First to 2 games.", 1);
    set("Best of 5", "Strike the stages. First to 3 games.", 2);
    set("First to 10", "A long set between two players.", 5);
    NewRoomView& pairs = add("SETS", "Doubles best of 3", "Two teams. First to 2 games.");
    pairs.set = 1; pairs.teams = true;
    auto turns = [&](const char* name, const char* say, int rotation) { NewRoomView& r = add("ROTATIONS", name, say); r.rotation = rotation; r.ports = 2; };
    turns("Winner stays", "The loser goes to the end of the line.", 0);
    turns("Three and out", "Three wins in a row, then you leave.", 2);   // rotation_wins: 3 as it is
    turns("Owner stays", "Everyone takes turns against you.", 3);
    add("ROTATIONS", "Doubles rotation", "The losing team goes to the line.").teams = true;
    return v;
  }();
  return list;
}

void apply(NewRoomView& to, const NewRoomView& rules) {
  const std::string name = to.name;
  to = rules;
  to.name = name;
}

std::string to_json(const Store& s) {
  json list = json::array();
  for (const Preset& p : s.list) {
    json e = {{"name", p.name}, {"stages", p.rules.random_stages}};
    for (const Number& n : kNumbers) e[n.key] = p.rules.*n.at;
    for (const Switch& w : kSwitches) e[w.key] = p.rules.*w.at;
    list.push_back(e);
  }
  return json{{"version", 1}, {"presets", list}, {"last", s.last}}.dump(1);
}

Store from_json(const std::string& text) {
  Store s;
  const json j = json::parse(text, nullptr, false);
  if (!j.is_object()) return s;
  s.last = text_of(j, "last", kNameMax);
  const auto list = j.find("presets");
  if (list == j.end() || !list->is_array()) return s;
  for (const json& e : *list) {
    if ((int)s.list.size() >= kMax) break;
    if (!e.is_object()) continue;
    Preset p;
    p.name = free_name(s, text_of(e, "name", kNameMax));
    if (p.name.empty()) continue;
    for (const Number& n : kNumbers)
      if (const auto it = e.find(n.key); it != e.end() && it->is_number_integer()) {
        const long long v = it->get<long long>();
        if (v >= n.lo && v <= n.hi) p.rules.*n.at = (int)v;
      }
    for (const Switch& w : kSwitches)
      if (const auto it = e.find(w.key); it != e.end() && it->is_boolean()) p.rules.*w.at = it->get<bool>();
    if (const auto it = e.find("stages"); it != e.end() && it->is_array()) {
      std::vector<int> on;
      bool good = true;
      for (const json& q : *it) {
        const long long v = q.is_number_integer() ? q.get<long long>() : -1;
        if (v < 2 || v > 32 || v == 21 || v == 26) good = false;   // Slippi's ids of the 29 stages (kRssStages)
        else if (std::find(on.begin(), on.end(), (int)v) == on.end()) on.push_back((int)v);
      }
      if (good) p.rules.random_stages = on;   // none: every stage
    }
    s.list.push_back(p);
  }
  return s;
}

std::string path_beside(const std::string& settings_path) {
  std::error_code ec;
  fs::path base = fs::u8path(settings_path).parent_path();
  if (base.empty()) base = fs::current_path(ec);
  return (base / "lobby_presets.json").u8string();
}
Store load(const std::string& settings_path) {
  std::ifstream f(fs::u8path(path_beside(settings_path)), std::ios::binary);
  if (!f) return Store();
  std::stringstream ss;
  ss << f.rdbuf();
  return from_json(ss.str());
}
bool save(const std::string& settings_path, const Store& s) {
  const fs::path path = fs::u8path(path_beside(settings_path));
  fs::path tmp = path;
  tmp += ".tmp";
  {
    std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
    if (!f) return false;
    f << to_json(s);
    if (!f.good()) return false;
  }
  std::error_code ec;
  fs::rename(tmp, path, ec);
  if (!ec) return true;
  fs::remove(tmp, ec);
  return false;
}

std::string free_name(const Store& s, const std::string& base, int except) {
  if (base.empty()) return base;
  auto used = [&](const std::string& name) {
    for (const Preset& p : ours()) if (p.name == name) return true;
    for (int i = 0; i < (int)s.list.size(); ++i) if (i != except && s.list[(size_t)i].name == name) return true;
    return false;
  };
  std::string name = base;
  for (int n = 2; used(name); ++n) {   // the number always fits: the name before it is cut
    const std::string tail = " " + std::to_string(n);
    name = base.substr(0, kNameMax - tail.size()) + tail;
  }
  return name;
}

}  // namespace launcher::presets
