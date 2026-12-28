// Cosmetics > Audio, the song lists (lists.h).
// SPDX-License-Identifier: GPL-2.0-or-later
#include "lists.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <random>
#include <set>

#include <nlohmann/json.hpp>

#include "stage_songs.h"

namespace cosmetics_audio::lists {
namespace {
namespace fs = std::filesystem;
std::mutex g_mutex;
fs::path g_folder;
std::map<std::string, List> g_lists;   // "stage-31", "stage-31-held", "series-4": only the changed ones
std::set<int> g_series_off;            // the stages whose "Series songs" is off ("stage-31-series": false)
std::atomic<uint64_t> g_generation{1};
bool g_song_name = true;               // "Song name in a match" ("song-name": false)

std::string key(int stage, bool held) {
  if (is_series(stage)) return "series-" + std::to_string(stage - kSeriesBase);
  if (stage == kMenu) return "menu";
  if (stage == kLobby) return "lobby";
  if (stage == kResults) return "results";
  if (is_victory(stage)) return "victory-" + std::to_string(stage - kVictoryBase);
  if (is_credits(stage)) return "credits-" + std::to_string(stage - kCreditsBase);
  return "stage-" + std::to_string(stage) + (held ? "-held" : "");
}
// A key's list back to what it is of.
void of_key(const std::string& k, int& stage, bool& held) {
  if (k.compare(0, 7, "series-") == 0) { stage = kSeriesBase + std::atoi(k.c_str() + 7); held = false; return; }
  if (k == "menu") { stage = kMenu; held = false; return; }
  if (k == "lobby") { stage = kLobby; held = false; return; }
  if (k == "results") { stage = kResults; held = false; return; }
  if (k.compare(0, 8, "victory-") == 0) { stage = kVictoryBase + std::atoi(k.c_str() + 8); held = false; return; }
  if (k.compare(0, 8, "credits-") == 0) { stage = kCreditsBase + std::atoi(k.c_str() + 8); held = false; return; }
  held = k.size() > 5 && k.compare(k.size() - 5, 5, "-held") == 0;
  stage = k.size() > 6 ? std::atoi(k.c_str() + 6) : -1;
}
bool known(int id) { return stage_songs(id) != nullptr || is_series(id) || id == kMenu || id == kLobby || id == kResults || is_victory(id) || is_credits(id); }
// By fighter: the victory theme (gm_1601.c, ckind_victory_themes) and the credits' main song (lbaudio_ax, unk_arr_803BC4A0).
constexpr int kVictorySongs[kFighters] = {0x11, 0x0D, 0x10, 0x0F, 0x14, 0x16, 0x15, 0x16, 0x16, 0x0E, 0x18, 0x17, 0x16,
                                          0x18, 0x13, 0x18, 0x19, 0x1D, 0x15, 0x15, 0x10, 0x15, 0x16, 0x0E, 0x18, 0x15};
constexpr int kCreditsSongs[kFighters] = {0x38, 0x32, 0x06, 0x1E, 0x23, 0x04, 0x22, 0x2B, 0x4D, 0x01, 0x41, 0x3C, 0x42,
                                          0x40, 0x28, 0x40, 0x61, 0x60, 0x22, 0x22, 0x54, 0x4A, 0x07, 0x01, 0x3F, 0x22};
constexpr int kMenuSongs[2] = {52, 54};   // menu01.hps, menu3.hps: the sound test's Menu 1 and Menu 2

const char* const kSeriesNames[kSeries] = {"Super Smash Bros.", "Kirby", "Yoshi", "Pokemon", "Mario", "Donkey Kong", "Zelda",
                                           "Star Fox", "Metroid", "EarthBound", "F-Zero", "Ice Climber", "Game & Watch"};
// A versus stage (the game's external number) and its series.
constexpr struct { int stage, series; } kStageSeries[] = {
    {2, 1}, {3, 3}, {4, 4}, {5, 5}, {6, 8}, {7, 7}, {8, 2}, {9, 9}, {10, 10}, {11, 4}, {12, 5}, {13, 6}, {14, 6}, {15, 8}, {16, 2},
    {17, 1}, {18, 9}, {19, 4}, {20, 4}, {22, 7}, {23, 3}, {24, 10}, {25, 11}, {27, 12}, {28, 1}, {29, 2}, {30, 5}, {31, 0}, {32, 0},
};

// The game's songs first and once each, then the player's, each once; chances in range and on the step.
List tidy(int stage, bool held, const List& in) {
  const List base = standard(stage, held);
  List out;
  for (const Entry& b : base) {
    Entry e = b;
    for (const Entry& i : in) if (i.song.empty() && i.game == b.game) { e.chance = i.chance; break; }
    out.push_back(e);
  }
  for (const Entry& i : in) {
    if (i.song.empty() || i.song.size() > 32 || out.size() >= kMostEntries) continue;
    bool have = false;
    for (const Entry& o : out) have = have || o.song == i.song;
    if (!have) { Entry e = i; e.game = -1; out.push_back(e); }
  }
  for (Entry& e : out) e.chance = std::clamp(e.chance, 0, 100) / kChanceStep * kChanceStep;
  return out;
}
bool save_locked() {
  nlohmann::json j = nlohmann::json::object();
  for (const auto& l : g_lists) {
    nlohmann::json a = nlohmann::json::array();
    for (const Entry& e : l.second) a.push_back({{"song", e.song}, {"game", e.game}, {"chance", e.chance}});
    j[l.first] = a;
  }
  for (int stage : g_series_off) j["stage-" + std::to_string(stage) + "-series"] = false;
  if (!g_song_name) j["song-name"] = false;
  const std::string text = j.dump(1, ' ', false, nlohmann::json::error_handler_t::replace);
  std::error_code ec;
  fs::create_directories(g_folder, ec);
  fs::path tmp = g_folder / "lists.json.new";
  {
    std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
    f << text;
    f.flush();
    if (!f) return false;
  }
  fs::rename(tmp, g_folder / "lists.json", ec);
  return !ec;
}
}  // namespace

int fighter_of(int ckind) { return ckind < 0 || ckind >= kFighters ? -1 : ckind == 19 ? 18 : ckind; }

int game_song(int list, int game) {
  if (list == kMenu) return game == 0 || game == 1 ? kMenuSongs[game] : -1;
  if (is_victory(list)) return game == 0 ? kVictorySongs[list - kVictoryBase] : -1;
  if (is_credits(list)) return game == 0 ? kCreditsSongs[list - kCreditsBase] : -1;
  const StageSongs* s = stage_songs(list);
  return !s ? -1 : game == 0 ? s->main : game == 1 ? s->alternate : -1;
}

List standard(int stage, bool held) {
  List out;
  if (stage == kMenu) return {{std::string(), 0, 75}, {std::string(), 1, 25}};   // as gmMainLib_8015ECBC rolls them
  if (stage == kLobby) return {{std::string(), 0, 50}};                          // the game's music
  if (stage == kResults) return {{std::string(), 0, 50}};                        // no music, as the game
  if (is_victory(stage) || is_credits(stage)) return {{std::string(), 0, 50}};   // the game's own
  const StageSongs* s = stage_songs(stage);
  if (!s) return out;
  const bool alt = s->alternate >= 0;
  // Held: the alternate song, as the game does it. Usual: mostly the main one.
  out.push_back({std::string(), 0, held && alt ? 0 : 50});
  if (alt) out.push_back({std::string(), 1, held ? 50 : 10});
  return out;
}

const char* series_name(int series) { return series >= 0 && series < kSeries ? kSeriesNames[series] : ""; }
int series_of(int stage) {
  for (const auto& s : kStageSeries) if (s.stage == stage) return s.series;
  return -1;
}
bool series_on(int stage) {
  std::lock_guard<std::mutex> lock(g_mutex);
  return series_of(stage) >= 0 && !g_series_off.count(stage);
}
bool set_series_on(int stage, bool on) {
  if (series_of(stage) < 0) return false;
  std::lock_guard<std::mutex> lock(g_mutex);
  if (on) g_series_off.erase(stage); else g_series_off.insert(stage);
  ++g_generation;
  return g_folder.empty() ? true : save_locked();
}
bool song_name_on() { std::lock_guard<std::mutex> lock(g_mutex); return g_song_name; }
bool set_song_name_on(bool on) {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_song_name = on;
  ++g_generation;
  return g_folder.empty() ? true : save_locked();
}
List series_part(int stage) {
  const int series = series_of(stage);
  if (series < 0 || !series_on(stage)) return {};
  return get(kSeriesBase + series, false);
}
List whole(int stage, bool held) {
  List l = get(stage, held);
  if (is_series(stage)) return l;
  const size_t own = l.size();
  for (const Entry& e : series_part(stage)) {
    bool have = false;
    for (size_t i = 0; i < own; ++i) have = have || l[i].song == e.song;
    if (!have) l.push_back(e);
  }
  return l;
}

void open(const std::string& folder) {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_folder = fs::u8path(folder);
  g_lists.clear();
  g_series_off.clear();
  g_song_name = true;
  std::error_code ec;
  if (fs::file_size(g_folder / "lists.json", ec) < (1u << 20) && !ec) {
    std::ifstream f(g_folder / "lists.json", std::ios::binary);
    const nlohmann::json j = nlohmann::json::parse(f, nullptr, false);
    if (j.is_object()) { const auto it = j.find("song-name"); if (it != j.end() && it->is_boolean()) g_song_name = it->get<bool>(); }
    std::vector<int> ids;
    for (const StageSongs& s : kStageSongs) ids.push_back(s.stage);
    for (int s = 0; s < kSeries; ++s) ids.push_back(kSeriesBase + s);
    ids.push_back(kMenu);
    ids.push_back(kLobby);
    ids.push_back(kResults);
    for (int f = 0; f < kFighters; ++f) if (fighter_of(f) == f) { ids.push_back(kVictoryBase + f); ids.push_back(kCreditsBase + f); }
    if (j.is_object())
      for (const StageSongs& s : kStageSongs) {
        const auto it = j.find("stage-" + std::to_string(s.stage) + "-series");
        if (it != j.end() && it->is_boolean() && !it->get<bool>()) g_series_off.insert(s.stage);
      }
    if (j.is_object())
      for (const int id : ids)
        for (int held = 0; held < (stage_songs(id) ? 2 : 1); ++held) {
          const auto it = j.find(key(id, held != 0));
          if (it == j.end() || !it->is_array()) continue;
          List in;
          for (const auto& e : *it) {
            if (!e.is_object() || in.size() >= kMostEntries * 2) continue;
            Entry n;
            const auto song = e.find("song"), game = e.find("game"), chance = e.find("chance");
            if (song != e.end() && song->is_string()) n.song = song->get<std::string>();
            if (game != e.end() && game->is_number_integer()) n.game = (int)std::clamp<long long>(game->get<long long>(), -1, 1);
            if (chance != e.end() && chance->is_number()) { const double c = chance->get<double>(); n.chance = std::isfinite(c) ? (int)std::clamp(c, 0.0, 100.0) : 0; }
            in.push_back(std::move(n));
          }
          List t = tidy(id, held != 0, in);
          if (!(t == standard(id, held != 0))) g_lists[key(id, held != 0)] = std::move(t);
        }
  }
  ++g_generation;
}
List get(int stage, bool held) {
  std::lock_guard<std::mutex> lock(g_mutex);
  const auto it = g_lists.find(key(stage, held));
  return it != g_lists.end() ? it->second : standard(stage, held);
}
bool changed(int stage, bool held) {
  std::lock_guard<std::mutex> lock(g_mutex);
  return g_lists.count(key(stage, held)) != 0;
}
bool put(int stage, bool held, List list) {
  if (!known(stage)) return false;
  if (!stage_songs(stage)) held = false;   // one set
  List t = tidy(stage, held, list);
  std::lock_guard<std::mutex> lock(g_mutex);
  if (t == standard(stage, held)) g_lists.erase(key(stage, held));
  else g_lists[key(stage, held)] = std::move(t);
  ++g_generation;
  return g_folder.empty() ? true : save_locked();
}
size_t in_lists(const std::string& song) {
  std::lock_guard<std::mutex> lock(g_mutex);
  size_t n = 0;
  for (const auto& l : g_lists)
    for (const Entry& e : l.second) if (e.song == song) { ++n; break; }
  return n;
}
void forget(const std::string& song) {
  std::lock_guard<std::mutex> lock(g_mutex);
  bool any = false;
  for (auto it = g_lists.begin(); it != g_lists.end();) {
    List& l = it->second;
    const size_t before = l.size();
    l.erase(std::remove_if(l.begin(), l.end(), [&](const Entry& e) { return e.song == song; }), l.end());
    any = any || l.size() != before;
    // (a list back to the game's own songs at their usual chances is unchanged again)
    int stage = -1;
    bool held = false;
    of_key(it->first, stage, held);
    if (l == standard(stage, held)) it = g_lists.erase(it); else ++it;
  }
  if (any) { ++g_generation; if (!g_folder.empty()) save_locked(); }
}
uint64_t generation() { return g_generation.load(); }

int roll(const List& list, uint32_t dice) {
  uint64_t sum = 0;
  for (const Entry& e : list) sum += (uint64_t)std::max(0, e.chance);
  if (!sum) return -1;
  uint64_t at = (uint64_t)dice * sum >> 32;   // 0 .. sum-1, evenly
  for (size_t i = 0; i < list.size(); ++i) {
    const uint64_t c = (uint64_t)std::max(0, list[i].chance);
    if (at < c) return (int)i;
    at -= c;
  }
  return -1;
}
int share(const List& list, size_t entry) {
  int sum = 0;
  for (const Entry& e : list) sum += std::max(0, e.chance);
  return sum && entry < list.size() ? (int)std::lround(100.0 * std::max(0, list[entry].chance) / sum) : 0;
}
Pick pick(int stage, bool held, bool (*playable)(const std::string& song)) {
  Pick p;
  const bool own = changed(stage, held);
  List l = whole(stage, held);
  if (!own) {   // only the series' songs can change anything
    bool any = false;
    for (const Entry& e : l) any = any || (!e.song.empty() && e.chance > 0 && (!playable || playable(e.song)));
    if (!any) return p;
  }
  l.erase(std::remove_if(l.begin(), l.end(), [&](const Entry& e) { return !e.song.empty() && playable && !playable(e.song); }), l.end());
  static std::mutex dice_mutex;
  static std::mt19937 dice{std::random_device{}()};
  uint32_t d;
  { std::lock_guard<std::mutex> lock(dice_mutex); d = (uint32_t)dice(); }
  const int at = roll(l, d);
  if (at < 0) return p;
  if (!own && l[(size_t)at].song.empty()) return p;   // one of the game's own, on a stage never changed: the game's choice
  p.games_choice = false;
  p.song = l[(size_t)at].song;
  p.game = l[(size_t)at].game;
  return p;
}

}  // namespace cosmetics_audio::lists
