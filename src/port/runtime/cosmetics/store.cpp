// Cosmetics, module store (store.h).
// SPDX-License-Identifier: GPL-2.0-or-later
#include "store.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <random>

#include <nlohmann/json.hpp>

namespace cosmetics::store {
namespace {
namespace fs = std::filesystem;
std::mutex g_mutex;
fs::path g_folder;
std::map<std::string, Skin> g_skins;
std::map<std::string, std::string> g_use;   // "fighter-2-0", "stage-31-0" -> id
std::atomic<uint64_t> g_generation{1};
std::function<void()> g_on_change;
struct Changed { ~Changed() { if (g_on_change) g_on_change(); } };   // made before the lock, so it goes after it

std::string key(bool stage, int subject, int costume) {
  return std::string(stage ? "stage-" : "fighter-") + std::to_string(subject) + "-" + (stage ? "0" : costume > 100 ? "added" + std::to_string(costume - 100) : std::to_string(costume));
}
// Beside it first, then in its place: a write cut short leaves the old file.
bool write(const fs::path& to, const std::string& text) {
  std::error_code ec;
  fs::create_directories(to.parent_path(), ec);
  fs::path tmp = to;
  tmp += ".new";
  {
    std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
    f << text;
    f.flush();
    if (!f) return false;
  }
  fs::rename(tmp, to, ec);
  return !ec;
}
bool write_use() {
  nlohmann::json j = nlohmann::json::object();
  for (const auto& u : g_use) j[u.first] = u.second;
  return write(g_folder / "in_use.json", j.dump(1));
}
}  // namespace

void open(const std::string& folder) {
  const Changed changed;
  std::lock_guard<std::mutex> lock(g_mutex);
  g_folder = fs::u8path(folder);
  g_skins.clear();
  g_use.clear();
  std::error_code ec;
  for (fs::directory_iterator it(g_folder, ec), end; !ec && it != end && g_skins.size() < kMost; it.increment(ec)) {
    std::error_code ec2;
    if (it->path().extension() != ".json" || it->path().filename() == "in_use.json" || fs::file_size(it->path(), ec2) > kSkinBytesMax || ec2) continue;
    std::ifstream f(it->path(), std::ios::binary);
    Skin s;
    if (!from_json(std::string(std::istreambuf_iterator<char>(f), {}), s)) continue;
    s.id = it->path().stem().u8string();   // the file's name is what it goes by
    if (s.name.empty()) s.name = "Skin";
    g_skins[s.id] = std::move(s);
  }
  std::ifstream f(g_folder / "in_use.json", std::ios::binary);
  const nlohmann::json j = nlohmann::json::parse(f, nullptr, false);
  if (j.is_object())
    for (auto it = j.begin(); it != j.end(); ++it)
      if (it->is_string()) {
        const auto s = g_skins.find(it->get<std::string>());
        if (s != g_skins.end() && it.key() == key(s->second.stage, s->second.subject, place_of(s->second))) g_use[it.key()] = s->first;
      }
  ++g_generation;
}

std::vector<Skin> list(bool stage, int subject) {
  std::lock_guard<std::mutex> lock(g_mutex);
  std::vector<Skin> out;
  for (const auto& s : g_skins) if (s.second.stage == stage && s.second.subject == subject) out.push_back(s.second);
  std::stable_sort(out.begin(), out.end(), [](const Skin& a, const Skin& b) {
    if (place_of(a) != place_of(b)) return place_of(a) < place_of(b);
    return a.name.size() != b.name.size() && a.name.compare(0, 5, "Skin ") == 0 && b.name.compare(0, 5, "Skin ") == 0 ? a.name.size() < b.name.size() : a.name < b.name;
  });
  return out;
}
int count(bool stage, int subject) {
  std::lock_guard<std::mutex> lock(g_mutex);
  int n = 0;
  for (const auto& s : g_skins) n += s.second.stage == stage && s.second.subject == subject;
  return n;
}
bool find(const std::string& id, Skin& out) {
  std::lock_guard<std::mutex> lock(g_mutex);
  const auto it = g_skins.find(id);
  if (it == g_skins.end()) return false;
  out = it->second;
  return true;
}
bool save(const Skin& s) {
  const Changed changed;
  std::lock_guard<std::mutex> lock(g_mutex);
  if (s.id.empty() || g_folder.empty()) return false;
  if (!g_skins.count(s.id) && g_skins.size() >= kMost) return false;
  const std::string text = to_json(s, true);
  Skin back;
  if (!from_json(text, back) || !write(g_folder / fs::u8path(s.id + ".json"), text)) return false;
  // Moved to another costume while in use: it goes with it, and comes off the old one.
  const auto was = g_skins.find(s.id);
  if (was != g_skins.end() && place_of(was->second) != place_of(s)) {
    const auto u = g_use.find(key(s.stage, s.subject, place_of(was->second)));
    if (u != g_use.end() && u->second == s.id) { g_use.erase(u); g_use[key(s.stage, s.subject, place_of(s))] = s.id; write_use(); }
  }
  g_skins[s.id] = s;
  ++g_generation;
  return true;
}
bool remove(const std::string& id) {
  const Changed changed;
  std::lock_guard<std::mutex> lock(g_mutex);
  const auto it = g_skins.find(id);
  if (it == g_skins.end()) return false;
  std::error_code ec;
  fs::remove(g_folder / fs::u8path(id + ".json"), ec);
  if (ec) return false;
  g_skins.erase(it);
  bool used = false;
  for (auto u = g_use.begin(); u != g_use.end();) if (u->second == id) { u = g_use.erase(u); used = true; } else ++u;
  if (used) write_use();
  ++g_generation;
  return true;
}
int free_slot(int subject) {
  std::lock_guard<std::mutex> lock(g_mutex);
  uint32_t taken = 0;
  for (const auto& s : g_skins) if (!s.second.stage && s.second.subject == subject && s.second.slot) taken |= 1u << s.second.slot;
  for (int i = 1; i <= kSlots; ++i) if (!(taken >> i & 1)) return i;
  return 0;
}
std::string in_use(bool stage, int subject, int costume) {
  std::lock_guard<std::mutex> lock(g_mutex);
  const auto it = g_use.find(key(stage, subject, costume));
  return it == g_use.end() ? std::string() : it->second;
}
bool use(bool stage, int subject, int costume, const std::string& id) {
  const Changed changed;
  std::lock_guard<std::mutex> lock(g_mutex);
  if (id.empty()) g_use.erase(key(stage, subject, costume));
  else if (g_skins.count(id)) g_use[key(stage, subject, costume)] = id;
  else return false;
  ++g_generation;
  return write_use();
}
bool skin_in_use(bool stage, int subject, int costume, Skin& out) {
  const std::string id = in_use(stage, subject, costume);
  return !id.empty() && find(id, out);
}
std::vector<Skin> all_in_use(bool stage) {
  std::lock_guard<std::mutex> lock(g_mutex);
  std::vector<Skin> out;
  for (const auto& u : g_use) { const auto s = g_skins.find(u.second); if (s != g_skins.end() && s->second.stage == stage) out.push_back(s->second); }
  return out;
}
void on_change(std::function<void()> f) { g_on_change = std::move(f); }
uint64_t generation() { return g_generation.load(); }

std::string new_id() {
  std::random_device rd;
  static const char kLetters[] = "0123456789abcdefghijklmnopqrstuvwxyz";
  std::string s;
  for (int i = 0; i < 12; ++i) s += kLetters[rd() % 36u];
  return s;
}
std::string free_name(bool stage, int subject) {
  const std::vector<Skin> have = list(stage, subject);
  for (int n = 1;; ++n) {
    const std::string name = "Skin " + std::to_string(n);
    if (std::none_of(have.begin(), have.end(), [&](const Skin& s) { return s.name == name; })) return name;
  }
}

}  // namespace cosmetics::store
