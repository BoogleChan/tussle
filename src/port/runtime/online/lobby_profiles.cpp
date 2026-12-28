// The lobby's player profiles, module lobby_profiles (see lobby_profiles.h).
// SPDX-License-Identifier: GPL-2.0-or-later
#include "lobby_profiles.h"
#include "lobby_state.h"
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <nlohmann/json.hpp>

namespace online::lobby::profiles {
using json = nlohmann::json;
namespace fs = std::filesystem;

namespace {
// The tag's bytes in hex: JSON text is UTF-8, and they aren't.
std::string to_hex(const std::string& b) {
  static const char* const d = "0123456789abcdef";
  std::string out;
  for (unsigned char c : b) { out += d[c >> 4]; out += d[c & 15]; }
  return out;
}
std::string from_hex(const std::string& h) {
  std::string out;
  if (h.size() % 2 || h.size() > 2 * kTagMax || h.find_first_not_of("0123456789abcdef") != std::string::npos) return out;
  for (size_t k = 0; k < h.size(); k += 2) out += (char)std::stoi(h.substr(k, 2), nullptr, 16);
  return out.find('\0') == std::string::npos ? out : std::string();
}
}  // namespace

std::string to_json(const Store& s) {
  json list = json::array();
  for (const Profile& p : s.list) {
    list.push_back({{"name", p.name}, {"color", p.color}, {"char", p.character}, {"costume", p.costume}, {"rumble", p.rumble}});
    if (!p.tag.empty()) list.back()["tag"] = to_hex(p.tag);
    if (!p.victory.empty()) list.back()["victory"] = p.victory;
  }
  json last = json::array();
  for (int v : s.last) last.push_back(v);
  return json{{"version", 1}, {"profiles", list}, {"last", last}}.dump(1);
}

Store from_json(const std::string& text) {
  Store s;
  const json j = json::parse(text, nullptr, false);
  if (!j.is_object()) return s;
  const auto list = j.find("profiles");
  if (list != j.end() && list->is_array())
    for (const json& e : *list) {
      if ((int)s.list.size() >= kMax) break;
      if (!e.is_object() || !e.count("name") || !e["name"].is_string()) continue;
      Profile p;
      p.name = e["name"].get<std::string>().substr(0, kNameMax);
      if (p.name.find_first_not_of(' ') == std::string::npos) continue;
      if (e.count("color") && e["color"].is_number_integer()) {
        const long long c = e["color"].get<long long>();
        p.color = c >= 0 && c <= 0xFFFFFF ? (int)c : kNoColor;
      }
      if (e.count("char") && e["char"].is_number_integer()) {
        const long long c = e["char"].get<long long>();
        p.character = c >= 0 && c < 26 ? (int)c : kNone;
      }
      if (e.count("costume") && e["costume"].is_number_integer()) {
        const long long c = e["costume"].get<long long>();
        p.costume = p.character >= 0 && c >= 0 && c < costumes_of(p.character) + kAddedCostumes ? (int)c : 0;
      }
      if (p.character < 0) p.costume = 0;
      if (e.count("rumble") && e["rumble"].is_boolean()) p.rumble = e["rumble"].get<bool>();   // none (an older file): on
      if (e.count("tag") && e["tag"].is_string()) p.tag = from_hex(e["tag"].get<std::string>());
      if (e.count("victory") && e["victory"].is_string() && e["victory"].get<std::string>().size() <= 64) p.victory = e["victory"].get<std::string>();
      s.list.push_back(p);
    }
  const auto last = j.find("last");
  if (last != j.end() && last->is_array())
    for (size_t k = 0; k < 4 && k < last->size(); ++k) {
      const json& v = (*last)[k];
      if (v.is_number_integer() && v.get<long long>() >= 0 && v.get<long long>() < (long long)s.list.size())
        s.last[k] = (int)v.get<long long>();
    }
  return s;
}

std::string path_beside(const std::string& settings_path) {
  std::error_code ec;
  fs::path base = fs::u8path(settings_path).parent_path();
  if (base.empty()) base = fs::current_path(ec);
  return (base / "lobby_profiles.json").u8string();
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
  if (ec) {
    fs::remove(tmp, ec);
    return false;
  }
  return true;
}

int add(Store& s, const Profile& p) {
  if ((int)s.list.size() >= kMax) return -1;
  s.list.push_back(p);
  return (int)s.list.size() - 1;
}

void remove(Store& s, int index) {
  if (index < 0 || index >= (int)s.list.size()) return;
  s.list.erase(s.list.begin() + index);
  for (int& v : s.last) {
    if (v == index) v = -1;
    else if (v > index) --v;
  }
}

std::string free_name(const Store& s, const std::string& base) {
  for (int n = 1; n < 100; ++n) {
    const std::string name = n == 1 ? base : base + " " + std::to_string(n);
    bool used = false;
    for (const Profile& p : s.list) used |= p.name == name;
    if (!used) return name;
  }
  return base;
}

}  // namespace online::lobby::profiles
