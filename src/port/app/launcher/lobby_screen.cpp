// The YouGame lobby's screens (lobby_screen.h): Menu's "lobby" page, drawn in the look of Melee's Tournament
// mode, made of its own models (tour_kit.h). The rules and wording: docs/lobby-design-2026-12-18.md; the look, agreed with
// the user from an animated mockup: docs/lobby-tournament-look-2026-12-21.md. In order here: the values and lists, the
// character pictures, input (update_lobby and the group's and profiles' parts), the screens' motion (tick_lobby, counted
// in 60ths) and the drawing (LobbyPainter).
// SPDX-License-Identifier: GPL-2.0-or-later
#include "label_text.h"
#include "launcher.h"
#include "launcher_host.h"   // LinkWindow: a match that has not connected yet
#include "cosmetics_ui.h"
#include "../../runtime/online/lobby_driver.h"
#include "../../runtime/cosmetics/match.h"
#include "../../runtime/cosmetics/store.h"
#include "tour_kit.h"
#include "hsd_anim.h"
#include "gx_texture.h"
#include "menu_sounds.h"
#include "name_tags.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <utility>

namespace launcher {

namespace {

constexpr float kPi = 3.14159265f;
const char kAlphabet[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";   // lobby codes (lobby_yg.cpp): no 0, O, 1 or I
constexpr int kCodeLength = 6;
constexpr const char* kCodeGrid = kAlphabet;                  // the code's letter page: 8 a row
constexpr int kCodeCols = 8, kCodeRows = 4;
constexpr size_t kNameMax = 24;
constexpr size_t kChatMax = 80;   // lobby_state.h kChatMax
// Quick chat: the D-pad's lines on the lobby's screen (up, right, down, left), one every kQuickGap seconds.
const char* const kQuick[4] = {"GG", "One more?", "BRB", "GL HF"};
constexpr double kQuickGap = 1.5;

// The on-screen keyboard: five rows of characters, then Space, Delete and Done.
const char* const kKeys[] = {"ABCDEFGHIJKLM", "NOPQRSTUVWXYZ", "abcdefghijklm", "nopqrstuvwxyz", "0123456789-.!",
                             "?,'&#()+:/@%*"};
constexpr int kKeyRows = 6, kKeyCols = 13;

// Solo practice (lobby_practice.h): the frames the picture takes to go black, stays so and comes back.
constexpr int kFadeOut = 16, kFadeHold = 12;
// The Opens window's list: Training CE's event list, then every event under its page's heading.
struct EventRow { int event; const char* heading; };
const std::vector<EventRow>& event_rows() {
  static const std::vector<EventRow> list = [] {
    std::vector<EventRow> l = {{practice::kEventList, nullptr}};
    static const char* const title[3] = {"MINIGAMES", "GENERAL TECH", "CHARACTER-SPECIFIC TECH"};
    for (int i = 0; i < practice::kEvents; ++i) {
      const int page = practice::event(i).page;
      if (i == 0 || practice::event(i - 1).page != page) l.push_back({-2, title[page]});
      l.push_back({i, nullptr});
    }
    return l;
  }();
  return list;
}
const practice::Event* chosen_event(const practice::Settings& s) { return s.event < 0 ? nullptr : &practice::event(s.event); }
const char* const kOpponentWay[3] = {"Choose each time", "Last fought", "Set character"};

// The menu's characters only (Melee's font: printable ASCII without backslash and backquote).
std::string sanitize(const std::string& s, size_t max) {
  std::string out;
  for (char ch : s) {
    if (ch == '\n' || ch == '\r' || ch == '\t') ch = ' ';
    if (ch < 32 || ch > 126 || ch == '\\' || ch == '`') continue;
    if (out.size() >= max) break;
    out += ch;
  }
  return out;
}

// The point t (0..1) of the way along a polyline.
std::pair<float, float> along(const std::vector<std::pair<float, float>>& p, float t) {
  float total = 0;
  for (size_t i = 1; i < p.size(); ++i) total += std::hypot(p[i].first - p[i - 1].first, p[i].second - p[i - 1].second);
  float want = std::clamp(t, 0.0f, 1.0f) * total, at = 0;
  for (size_t i = 1; i < p.size(); ++i) {
    const float len = std::hypot(p[i].first - p[i - 1].first, p[i].second - p[i - 1].second);
    if (at + len >= want && len > 0) {
      const float u = (want - at) / len;
      return {p[i - 1].first + (p[i].first - p[i - 1].first) * u, p[i - 1].second + (p[i].second - p[i - 1].second) * u};
    }
    at += len;
  }
  return p.empty() ? std::make_pair(0.0f, 0.0f) : p.back();
}

std::string clock(int minutes) { char b[16]; std::snprintf(b, sizeof b, "%d:00", minutes); return b; }

// The New room window's values (Melee's own names for its modes and Special Melee's).
const char* const kSpecialName[22] = {"Normal", "Stamina Mode", "Super Sudden Death", "Giant Melee", "Tiny Melee",
                                      "Invisible Melee", "Single-Button Melee", "Lightning Melee", "Slo-Mo Melee",
                                      "Fixed-Camera Mode", "War Mode", "Tennis Mode", "Tag Mode", "Turbo Mode",
                                      "Volleyball Mode", "Stadium", "Ironman", "Smashketball", "Soccer",
                                      "King of the Hill", "Random Knockback", "Hazard Mode"};
const char* const kModeName[4] = {"Time", "Stock", "Coin", "Bonus"};
const char* const kStageSelName[6] = {"Any", "Random", "Ordered", "Turns", "Loser's pick", "Strike"};
const char* const kSetName[6] = {"Off", "Best of 3", "Best of 5", "First to 3", "First to 5", "First to 10"};
// Lobby settings' Lobby music: the disc's songs (lbaudio_ax's list), by the music's own name. "" first: the game's.
struct LobbySong { const char* file; const char* name; };
constexpr LobbySong kLobbySongs[] = {
    {"", "The game's music"}, {"menu01.hps", "Menu 1"}, {"menu3.hps", "Menu 2"}, {"menu02.hps", "Menu 3"},
    {"vl_battle.hps", "Battlefield"}, {"vl_last_v2.hps", "Final Destination"}, {"castle.hps", "Princess Peach's Castle"},
    {"rcruise.hps", "Rainbow Cruise"}, {"kongo.hps", "Kongo Jungle"}, {"garden.hps", "Jungle Japes"},
    {"greatbay.hps", "Great Bay"}, {"saria.hps", "Saria's Theme"}, {"shrine.hps", "Temple"}, {"zebes.hps", "Brinstar"},
    {"kraid.hps", "Brinstar Depths"}, {"ystory.hps", "Yoshi's Story"}, {"yorster.hps", "Yoshi's Island"},
    {"izumi.hps", "Fountain of Dreams"}, {"greens.hps", "Green Greens"}, {"corneria.hps", "Corneria"},
    {"venom.hps", "Venom"}, {"pokesta.hps", "Pokemon Stadium"}, {"pura.hps", "Poke Floats"},
    {"mutecity.hps", "Mute City"}, {"bigblue.hps", "Big Blue"}, {"onetto.hps", "Onett"}, {"onetto2.hps", "Mother 2"},
    {"fourside.hps", "Fourside"}, {"icemt.hps", "Icicle Mountain"}, {"inis1_01.hps", "Mushroom Kingdom"},
    {"inis2_01.hps", "Mushroom Kingdom II"}, {"smari3.hps", "Super Mario Bros. 3"}, {"docmari.hps", "Dr. Mario"},
    {"akaneia.hps", "Fire Emblem"}, {"mrider.hps", "Mach Rider"}, {"baloon.hps", "Balloon Fight"},
    {"flatzone.hps", "Flat Zone"}, {"old_kb.hps", "Dream Land (N64)"}, {"old_ys.hps", "Yoshi's Island (N64)"},
    {"old_dk.hps", "Kongo Jungle (N64)"}, {"hyaku.hps", "Multi-Man Melee 1"}, {"hyaku2.hps", "Multi-Man Melee 2"},
    {"target.hps", "Targets"}, {"howto.hps", "How to Play"}, {"opening.hps", "Opening"}};
constexpr int kLobbySongCount = (int)(sizeof kLobbySongs / sizeof kLobbySongs[0]);
// The list Lobby music chooses from: the disc's songs, then the player's own (Cosmetics > Audio's My songs). One of
// those is named "@" + its file's SHA-256 + " " + its name: the hash is how the lobby's other games get and find it
// (docs/room-file-sync-2026-12-22.md), the name what they show.
struct LobbySongRow { std::string file, name; };
std::vector<LobbySongRow> g_lobby_songs;
bool lobby_song_own(const std::string& file) { return file.size() >= 65 && file[0] == '@'; }
std::string lobby_song_name(const std::string& file) {
  for (const LobbySong& s : kLobbySongs) if (file == s.file) return s.name;
  if (lobby_song_own(file)) return file.size() > 66 ? file.substr(66) : std::string("A player's song");
  return file;   // one this build doesn't name (a newer one's)
}
void lobby_songs_refresh(const std::function<std::vector<std::pair<std::string, std::string>>()>& own, const std::string& chosen) {
  g_lobby_songs.clear();
  for (const LobbySong& s : kLobbySongs) g_lobby_songs.push_back({s.file, s.name});
  if (own) for (const auto& o : own()) g_lobby_songs.push_back({o.first, o.second});
  // The lobby's song now, when it is another player's (its owner's, seen by someone else): it stays choosable.
  if (lobby_song_own(chosen) && std::none_of(g_lobby_songs.begin(), g_lobby_songs.end(), [&](const LobbySongRow& r) { return r.file == chosen; }))
    g_lobby_songs.push_back({chosen, lobby_song_name(chosen)});
}
int lobby_song_count() {
  if (g_lobby_songs.empty()) lobby_songs_refresh({}, {});
  return (int)g_lobby_songs.size();
}

// The New room window's rows: everything the room's select changes (its Rules screen, Random Stage Select, Game mode,
// Team Battle, Additional Rules' Skip results, the Sets page and Room Rules), in those screens' order, under their
// screens' names. "Rules and mode by" isn't here: a new room takes the lobby's "Room rules set by".
enum NewRoomRow { NrName, NrGameMode, NrMode, NrStocks, NrTime, NrHandicap, NrDamage, NrStageSel, NrRandomStages, NrTeams,
                  NrSkipResults, NrSet, NrSetStages, NrRunback, NrPorts, NrPortsBy, NrWhoNext,
                  NrFirstStrike, NrSpectators, NrJoining, NrSave, NrNext, kNewRoomRows };
const char* const kNewRoomLabel[kNewRoomRows] = {
    "Room name", "Game mode", "Rules", "Stocks", "Time limit", "Handicap", "Damage ratio", "Stage selection",
    "Random stages", "Team Battle", "Skip results", "Set", "Set stages", "Salty runback", "Ports", "Close ports by",
    "Who plays next", "First strike", "Spectators", "Joining", "Save as a preset", "Next: choose your port"};
// Smashketball and Soccer are played to a number of goals: the Stocks row is Goals. King of the Hill to seconds.
bool goals_mode(const NewRoomView& d) { return d.special == 17 || d.special == 18; }
bool hold_mode(const NewRoomView& d) { return d.special == 19; }
int& to_win(NewRoomView& d) { return goals_mode(d) ? d.goals : hold_mode(d) ? d.hold : d.stocks; }   // the row's number
const char* new_room_label(const NewRoomView& d, int row) {
  return row == NrStocks && goals_mode(d) ? "Goals" : row == NrStocks && hold_mode(d) ? "Seconds" : kNewRoomLabel[row];
}
// The section a row sits under (its heading drawn above its first row).
const char* new_room_section(int row) {
  return row <= NrTeams ? "RULES" : row <= NrSkipResults ? "ADDITIONAL RULES" : row <= NrRunback ? "SETS"
         : row <= NrJoining ? "ROOM RULES" : nullptr;   // the last two: under the same rows
}
// Vanilla's Random Stage Select, in its order (gm_1601 lbl_803B7808), as Slippi's stage ids, with their names.
struct RssStage { int id; const char* name; };
constexpr RssStage kRssStages[29] = {
    {4, "Peach's Castle"}, {5, "Rainbow Cruise"}, {13, "Great Bay"}, {6, "Kongo Jungle"}, {8, "Yoshi's Story"},
    {2, "Fountain of Dreams"}, {7, "Brinstar"}, {3, "Pokemon Stadium"}, {10, "Mute City"}, {9, "Corneria"},
    {25, "Icicle Mountain"}, {19, "Fourside"}, {11, "Jungle Japes"}, {12, "Temple"}, {14, "Yoshi's Island"},
    {15, "Brinstar Depths"}, {16, "Green Greens"}, {17, "Onett"}, {22, "Big Blue"}, {23, "Poke Floats"},
    {24, "Mushroom Kingdom II"}, {18, "Venom"}, {20, "Mushroom Kingdom"}, {27, "Flat Zone"}, {31, "Battlefield"},
    {32, "Final Destination"}, {28, "Dream Land"}, {29, "Yoshi's Island (N64)"}, {30, "Kongo Jungle (N64)"}};
bool rss_on(const NewRoomView& d, int id) {
  return d.random_stages.empty() || std::find(d.random_stages.begin(), d.random_stages.end(), id) != d.random_stages.end();
}
void rss_toggle(NewRoomView& d, int id) {
  if (d.random_stages.empty()) for (const RssStage& s : kRssStages) d.random_stages.push_back(s.id);   // every stage: list them
  auto at = std::find(d.random_stages.begin(), d.random_stages.end(), id);
  if (at != d.random_stages.end()) d.random_stages.erase(at);
  else d.random_stages.push_back(id);
  if (d.random_stages.size() >= 29) d.random_stages.clear();   // all of them: "every stage"
}
// Who plays next as the select's row: 0 Winner stays, 1 Winner leaves, 2-9 Leaves after that many wins, 10 Owner stays.
int who_next_of(const NewRoomView& d) { return d.rotation == 2 ? std::clamp(d.rotation_wins, 2, 9) : d.rotation == 3 ? 10 : d.rotation; }
void set_who_next(NewRoomView& d, int v) {
  if (v <= 1) d.rotation = v;
  else if (v >= 10) d.rotation = 3;
  else { d.rotation = 2; d.rotation_wins = v; }
}
std::string new_room_value(const NewRoomView& d, int row) {
  static const char* const handicap[3] = {"Off", "Auto", "On"};
  static const char* const who[2] = {"Owner", "Anyone"};
  static const char* const first[3] = {"Random", "Loser", "Winner"};
  static const char* const runback[3] = {"Off in sets", "On", "Off"};
  char b[32];
  switch (row) {
    case NrName: return d.name.empty() ? "Room" : d.name;
    case NrGameMode: return kSpecialName[std::clamp(d.special, 0, 21)];
    case NrMode: return kModeName[std::clamp(d.mode, 0, 3)];
    case NrStocks: return std::to_string(goals_mode(d) ? d.goals : hold_mode(d) ? d.hold : d.stocks);
    case NrTime: return d.minutes == 0 ? std::string("None") : clock(d.minutes);
    case NrHandicap: return handicap[std::clamp(d.handicap, 0, 2)];
    case NrDamage: std::snprintf(b, sizeof b, "%d.%d", d.damage_tenths / 10, d.damage_tenths % 10); return b;
    case NrStageSel: return kStageSelName[std::clamp(d.stage_select, 0, 5)];
    case NrRandomStages:
      if (d.random_stages.empty()) return "Every stage";
      std::snprintf(b, sizeof b, "%d stages", (int)d.random_stages.size());
      return b;
    case NrTeams: return d.teams ? "On" : "Off";
    case NrSkipResults: return d.skip_results ? "On" : "Off";
    case NrSet: return kSetName[std::clamp(d.set, 0, 5)];
    case NrSetStages: return d.set_ps_starter ? "Stadium starter" : "FD starter";
    case NrRunback: return runback[std::clamp(d.runback, 0, 2)];
    case NrPorts: return std::to_string(d.ports);
    case NrPortsBy: return who[d.ports_by & 1];
    case NrWhoNext: {
      const int v = who_next_of(d);
      if (v == 0) return "Winner stays";
      if (v == 1) return "Winner leaves";
      if (v == 10) return "Owner stays";
      std::snprintf(b, sizeof b, "Leaves after %d wins", v);
      return b;
    }
    case NrFirstStrike: return first[std::clamp(d.first_strike, 0, 2)];
    case NrSpectators: return d.spectators ? "On" : "Off";
    case NrJoining: return d.joining ? "Open" : "Closed";
    default: return "";
  }
}
// Left/Right on a row (the select's own steps: ports 2-4, damage ratio 0.5-2.0 by 0.1, the rest round).
void new_room_change(NewRoomView& d, int row, int step) {
  auto wrap = [](int v, int lo, int hi) { return v < lo ? hi : v > hi ? lo : v; };
  switch (row) {
    case NrGameMode: d.special = wrap(d.special + step, 0, 21); break;
    case NrMode: d.mode = wrap(d.mode + step, 0, 3); break;
    case NrStocks: { int& n = to_win(d); n = wrap(n + step, 1, 99); break; }
    case NrTime: d.minutes = wrap(d.minutes + step, 0, 99); break;
    case NrHandicap: d.handicap = wrap(d.handicap + step, 0, 2); break;
    case NrDamage: d.damage_tenths = wrap(d.damage_tenths + step, 5, 20); break;
    case NrStageSel: d.stage_select = wrap(d.stage_select + step, 0, 5); break;
    case NrTeams: d.teams = !d.teams; break;
    case NrSkipResults: d.skip_results = !d.skip_results; break;
    case NrSet: d.set = wrap(d.set + step, 0, 5); break;
    case NrSetStages: d.set_ps_starter = !d.set_ps_starter; break;
    case NrRunback: d.runback = wrap(d.runback + step, 0, 2); break;
    case NrPorts: d.ports = wrap(d.ports + step, 2, 4); break;
    case NrPortsBy: d.ports_by ^= 1; break;
    case NrWhoNext: set_who_next(d, wrap(who_next_of(d) + step, 0, 10)); break;
    case NrFirstStrike: d.first_strike = wrap(d.first_strike + step, 0, 2); break;
    case NrSpectators: d.spectators = !d.spectators; break;
    case NrJoining: d.joining = !d.joining; break;
    default: break;
  }
}
bool new_room_steps(int row) { return row != NrName && row != NrRandomStages && row < NrSave; }   // Left and Right change it

// The Presets tab's list: ours under their headings, the player's under YOURS, then + New preset.
struct PresetRow { const char* heading = nullptr; const presets::Preset* preset = nullptr; int own = -1; bool add = false; };
std::vector<PresetRow> preset_rows(const presets::Store& s) {
  std::vector<PresetRow> v;
  const char* last = "";
  for (const presets::Preset& p : presets::ours()) {
    if (std::strcmp(last, p.section) != 0) v.push_back({last = p.section, nullptr, -1, false});
    v.push_back({nullptr, &p, -1, false});
  }
  v.push_back({"YOURS", nullptr, -1, false});
  for (int i = 0; i < (int)s.list.size(); ++i) v.push_back({nullptr, &s.list[(size_t)i], i, false});
  v.push_back({nullptr, nullptr, -1, true});
  return v;
}
int preset_row_of(const presets::Store& s, const std::string& name) {   // Standard's row without one of that name
  const std::vector<PresetRow> v = preset_rows(s);
  for (int i = 0; i < (int)v.size(); ++i) if (v[(size_t)i].preset && v[(size_t)i].preset->name == name) return i;
  return 1;
}
// Mode, stocks and time in one line.
std::string rules_line(const NewRoomView& d) {
  if (goals_mode(d)) return std::to_string(d.goals) + (d.goals == 1 ? " goal  " : " goals  ") + (d.minutes ? clock(d.minutes) : std::string("no limit"));
  if (hold_mode(d)) return std::to_string(d.hold) + (d.hold == 1 ? " second  " : " seconds  ") + (d.minutes ? clock(d.minutes) : std::string("no limit"));
  const std::string mode = d.mode == 1 ? "Stock " + std::to_string(d.stocks) : kModeName[std::clamp(d.mode, 0, 3)];
  return d.mode == 3 ? mode : mode + "  " + (d.minutes ? clock(d.minutes) : std::string("no limit"));
}
// A preset's rules as its card lists them: what matters for it, and whatever differs from Standard (gold).
struct CardLine { const char* name; std::string value; bool changed; };
std::vector<CardLine> preset_card(const NewRoomView& d) {
  static const NewRoomView std_rules;
  std::vector<CardLine> v;
  auto differs = [&](int row) { return new_room_value(d, row) != new_room_value(std_rules, row); };
  auto add = [&](const char* name, int row) { v.push_back({name, new_room_value(d, row), differs(row)}); };
  auto if_changed = [&](int row) { if (differs(row)) add(kNewRoomLabel[row], row); };
  if_changed(NrGameMode);
  v.push_back({"Rules", rules_line(d), rules_line(d) != rules_line(std_rules)});
  add("Team Battle", NrTeams);
  add("Set", NrSet);
  if (d.set) {
    v.push_back({"Stages", "Strike, then loser picks", true});
    add("Set stages", NrSetStages);
    add("Salty runback", NrRunback);
  } else {
    add("Stages", NrStageSel);
    if (d.stage_select == 1 || d.stage_select == 2) { v.push_back({"Random stages", new_room_value(d, NrRandomStages), d.random_stages != std_rules.random_stages}); }
  }
  add("Ports", NrPorts);
  add(d.set ? "After the set" : "Who plays next", NrWhoNext);
  for (int row : {NrHandicap, NrDamage, NrSkipResults, NrPortsBy, NrFirstStrike, NrSpectators, NrJoining}) if_changed(row);
  return v;
}

// ---- groups, guests and profiles (docs/lobby-design-2026-12-18.md, "Groups, guests and profiles")
const char* const kCharName[26] = {"Captain Falcon", "Donkey Kong", "Fox", "Mr. Game & Watch", "Kirby", "Bowser", "Link",
                                   "Luigi", "Mario", "Marth", "Mewtwo", "Ness", "Peach", "Pikachu", "Ice Climbers",
                                   "Jigglypuff", "Samus", "Yoshi", "Zelda", "Sheik", "Falco", "Young Link", "Dr. Mario",
                                   "Roy", "Pichu", "Ganondorf"};
// Costumes per character (lobby_state.h costumes_of).
const int kCostumeCount[26] = {6, 5, 4, 4, 6, 4, 5, 4, 5, 5, 4, 4, 5, 4, 4, 5, 5, 6, 5, 5, 4, 5, 5, 5, 4, 5};
int costumes(int ch) { return ch >= 0 && ch < 26 ? kCostumeCount[ch] : 1; }
// The character step's grid: the select's own order, 9 a row; -1 No default, -2 nothing.
const int kGrid[27] = {22, 8, 7, 5, 12, 17, 1, 0, 25,
                       20, 2, 11, 14, 4, 16, 18, 6, 21,
                       -1, 24, 13, 15, 10, 3, 9, 23, -2};
constexpr int kGridCols = 9, kGridCells = 26;   // the 27th cell is empty
// The colour step's palette (the mockup's), then R, G and B.
const Color kPalette[10] = {Color(230, 56, 58), Color(47, 111, 255), Color(232, 184, 32), Color(47, 176, 80),
                            Color(35, 196, 181), Color(154, 92, 255), Color(255, 138, 42), Color(255, 95, 168),
                            Color(240, 240, 245), Color(120, 120, 140)};
int rgb_of(Color c) { return (c.r << 16) | (c.g << 8) | c.b; }
int palette_of(int rgb) {
  for (int i = 0; i < 10; ++i) if (rgb_of(kPalette[i]) == rgb) return i;
  return -1;
}
constexpr size_t kProfileNameMax = 12;   // the mockup: up to 12 letters
// PAD bits (Buttons::ctrl).
constexpr uint16_t kPadLeft = 0x1, kPadRight = 0x2, kPadDown = 0x4, kPadUp = 0x8, kPadA = 0x100, kPadB = 0x200,
                   kPadX = 0x400, kPadY = 0x800, kPadStart = 0x1000, kPadL = 0x40, kPadR = 0x20;

// Up or down on a letter page: its rows of letters, then the three wide keys under them (each under a third of the row).
void move_row(bool down, int rows, int cols, int& row, int& col) {
  const int was = row;
  row = (row + (down ? 1 : rows)) % (rows + 1);
  if (was < rows && row == rows) col = std::min(2, col * 3 / cols);
  else if (was == rows && row < rows) col = std::clamp((int)std::lround(((float)col + 0.5f) * (float)cols / 3 - 0.5f), 0, cols - 1);
}

// The character grid's cursor (kGrid) moved; true when it did.
bool move_grid(int& cur, bool up, bool down, bool left, bool right) {
  int c = cur;
  if (left) c = c % kGridCols == 0 ? c + kGridCols - 1 : c - 1;
  if (right) c = c % kGridCols == kGridCols - 1 ? c - kGridCols + 1 : c + 1;
  if (up) c = (c + 27 - kGridCols) % 27;
  if (down) c = (c + kGridCols) % 27;
  if (c >= kGridCells) c = right ? 18 : left ? kGridCells - 1 : down ? kGridCols - 1 : kGridCells - 1;   // the empty cell
  const bool moved = c != cur;
  cur = c;
  return moved;
}

// The port cursor `cur` moved by `step` (1 or -1; 0: only off a port someone has), over the ports `taken` says are free.
template <class Taken> bool move_port(int& cur, int step, int n, const Taken& taken) {
  const int was = cur;
  if (step == 0 && !taken(cur)) return false;
  for (int k = 0; k < n; ++k) {
    cur = (cur + (step ? step : 1) + n) % n;
    if (!taken(cur)) return cur != was;
  }
  cur = was;
  return false;
}

// One controller's presses this frame: buttons once, directions again while held (as ButtonRepeat).
uint16_t ctrl_presses(LobbyUi& u, const Buttons& in, int k, double dt) {
  const uint16_t held = (in.ctrl_on & (1u << k)) ? in.ctrl[k] : 0, last = u.ctrl_last[k];
  uint16_t out = (uint16_t)(held & ~last & ~0xF);
  static const uint16_t dirs[4] = {kPadUp, kPadDown, kPadLeft, kPadRight};
  for (int d = 0; d < 4; ++d) {
    if (!(held & dirs[d])) { u.ctrl_held_for[k][d] = 0; continue; }
    if (!(last & dirs[d])) { out |= dirs[d]; u.ctrl_held_for[k][d] = 0; u.ctrl_next[k][d] = 0.35; continue; }
    u.ctrl_held_for[k][d] += dt;
    if (u.ctrl_held_for[k][d] >= u.ctrl_next[k][d]) { out |= dirs[d]; u.ctrl_next[k][d] += 0.07; }
  }
  u.ctrl_last[k] = held;
  return out;
}

}  // namespace

#include "lobby_tour_model.inc"

// ---------------------------------------------------------------- the character select's portraits, the Smash logo
namespace {
// One of an archive's pictures (an ImageDesc, and its TlutDesc when it has a palette) as a texture.
Texture upload_image(Canvas& canvas, const Archive& a, uint32_t desc, uint32_t tlut) {
  uint32_t data = 0, format = 0;
  uint16_t w = 0, h = 0;
  if (!a.pointer(desc, &data) || !a.u16(desc + 4, &w) || !a.u16(desc + 6, &h) || !a.u32(desc + 8, &format) || !w || !h ||
      w > 256 || h > 256 || format > 14)
    return Texture();
  const uint32_t bytes = gx::texture_level_bytes(w, h, format);
  const uint8_t* texels = a.bytes(data, bytes);
  const bool needs_palette = format == 8 || format == 9 || format == 10;
  const uint8_t* palette = nullptr;
  uint32_t pal = 0, pal_format = 0;
  uint16_t entries = 0;
  if (needs_palette && tlut && a.pointer(tlut, &pal) && a.u32(tlut + 4, &pal_format) && a.u16(tlut + 0x0C, &entries))
    palette = a.bytes(pal, entries * 2u);
  if (!texels || (needs_palette && !palette)) return Texture();
  return canvas.upload(texels, bytes, (int)w, (int)h, (uint8_t)format, palette, needs_palette ? (int)entries : 0, (uint8_t)pal_format);
}
}  // namespace

// The door's portrait of a character in a costume: mnCharSel_8025D5AC sets the door's portrait joint (0x33 for door 1,
// the menu model) to frame ft_hudindex + costume * 30 of its texture animation. ft_hudindex is the external id up to
// Zelda, then one less (no Sheik portrait: hers is Zelda's door, as on vanilla's select).
Texture Menu::css_portrait(Canvas& canvas, int ch, int costume) const {
  if (!css_archive_ || !css_portrait_anim_ || ch < 0 || ch >= 26 || costume < 0) return Texture();
  if (costume >= costumes(ch)) costume = 0;   // one its player added
  const int key = ch * 8 + costume;
  auto found = css_portraits_.find(key);
  if (found != css_portraits_.end()) return found->second;
  const Archive& a = *css_archive_;
  const int hud = ch <= 18 ? ch : ch - 1;
  const float frame = (float)(hud + costume * 30);
  // TexAnim: id, AObjDesc (flags, end, FObjDescs), images, TLUTs, their counts.
  auto track = [&](uint32_t fobj, int type, float* out) {
    for (int guard = 0; guard < 32 && fobj; ++guard) {
      uint32_t length = 0, data = 0, start = 0;
      a.u32(fobj + 4, &length);
      a.u32(fobj + 8, &start);
      const uint8_t* h = a.bytes(fobj + 0x0C, 3);
      float s = 0;
      std::memcpy(&s, &start, 4);
      if (h && h[0] == type && a.pointer(fobj + 0x10, &data))
        if (const uint8_t* b = a.bytes(data, length)) { *out = evaluate_track(b, length, (int16_t)s, h[1], h[2], frame); return true; }
      if (!a.pointer(fobj, &fobj)) break;
    }
    return false;
  };
  const uint32_t ta = css_portrait_anim_;
  uint32_t aobj = 0, fobj = 0, images = 0, tluts = 0, desc = 0, tlut = 0;
  uint16_t n_img = 0, n_tlut = 0;
  a.u16(ta + 0x14, &n_img);
  a.u16(ta + 0x16, &n_tlut);
  float v = 0;
  Texture t;
  if (a.pointer(ta + 8, &aobj) && a.pointer(aobj + 8, &fobj) && n_img && a.pointer(ta + 0x0C, &images) && track(fobj, 1, &v) &&
      a.pointer(images + 4 * (uint32_t)std::clamp((int)v, 0, n_img - 1), &desc)) {
    if (n_tlut && a.pointer(ta + 0x10, &tluts) && track(fobj, 10, &v)) a.pointer(tluts + 4 * (uint32_t)std::clamp((int)v, 0, n_tlut - 1), &tlut);
    t = upload_image(canvas, a, desc, tlut);
  }
  css_portraits_[key] = t;
  return t;
}

// ---- this PC's players' own costumes (launcher.h)
const std::vector<int>& Menu::own_costumes(int ch) const {
  if (const uint64_t now = cosmetics::store::generation(); now != own_costumes_of_) { own_costumes_.clear(); own_costumes_of_ = now; }
  std::vector<int>& list = own_costumes_[ch];
  if (!list.empty()) return list;
  const int n = costumes(ch);
  for (int i = 0; i < n; ++i) list.push_back(i);
  if (ch >= 0 && ch < 26 && settings_.engine == "native") {
    const uint32_t added = cosmetics::match::slots(ch, {});
    for (int i = 0; i < 32; ++i) if (added >> i & 1) list.push_back(n + i);
  }
  return list;
}
int Menu::own_place(int ch, int costume) const {
  const std::vector<int>& list = own_costumes(ch);
  const auto at = std::find(list.begin(), list.end(), costume);
  return at == list.end() ? 0 : (int)(at - list.begin());
}
int Menu::own_step(int ch, int costume, int step) const {
  const std::vector<int>& list = own_costumes(ch);
  const int n = (int)list.size();
  return list[(size_t)((own_place(ch, costume) + step + n) % n)];
}
int Menu::own_base(int ch, int costume) const {
  const int c = own_costumes(ch)[(size_t)own_place(ch, costume)], n = costumes(ch);
  return c < n ? c : std::max(0, cosmetics::match::base_costume(ch, c - n + 1, {}));
}
Texture Menu::own_picture(Canvas& canvas, bool portrait, int ch, int costume) const {
  if (ch < 0 || ch >= 26) return portrait ? Texture() : stock_texture(ch, costume);
  costume = own_costumes(ch)[(size_t)own_place(ch, costume)];
  OwnPicture& p = own_pictures_[(portrait ? 1 << 16 : 0) | ch << 8 | costume];
  if (const uint64_t now = cosmetics::store::generation(); p.generation != now) {
    const auto made = cosmetics::match::picture(portrait ? cosmetics::Which::Portrait : cosmetics::Which::Stock, ch, own_base(ch, costume),
                                                std::max(0, costume - costumes(ch) + 1), {});
    p.skin = false;
    if (made && made->width == (portrait ? 136 : 24) && made->height == (portrait ? 188 : 24)) {
      if (!p.own) p.own = canvas.upload(made->texels.data(), made->texels.size(), made->width, made->height, RGB5A3);
      else if (p.key != made->key) canvas.rewrite(p.own.addr, made->texels.data(), made->texels.size());
      p.key = made->key;
      p.skin = (bool)p.own;
    }
    if (made || !portrait || ch != 19) p.generation = now;   // Sheik's portrait is made on a thread: asked for until it is there
  }
  if (p.skin) return p.own;
  return portrait ? css_portrait(canvas, ch, own_base(ch, costume)) : stock_texture(ch, own_base(ch, costume));
}

void Menu::load_css_portraits(Canvas&) {
  css_portraits_.clear();
  own_pictures_.clear();
  css_archive_.reset();
  css_portrait_anim_ = 0;
  std::vector<uint8_t> file;
  Archive a;
  if (!env_.disc_file || !(env_.disc_file("MnSlChr.usd", file) || env_.disc_file("MnSlChr.dat", file)) || !a.load(std::move(file))) return;
  uint32_t table = 0;
  if (!a.root("MnSelectChrDataTable", &table)) return;
  // The door portraits' texture animation: the menu model's material animation (the StaticModelDesc's third word),
  // walked in the joints' order to door 1's portrait joint, 0x33; its first MatAnim's TexAnim.
  uint32_t mat_top = 0;
  if (a.pointer(table + 0x48, &mat_top)) {
    std::vector<uint32_t> mats;
    std::function<void(uint32_t, int)> walk_mat = [&](uint32_t j, int depth) {
      for (int guard = 0; guard < 256 && mats.size() < 1024; ++guard) {
        mats.push_back(j);
        uint32_t child = 0;
        if (depth < 24 && a.pointer(j, &child)) walk_mat(child, depth + 1);
        if (!a.pointer(j + 4, &j)) break;
      }
    };
    walk_mat(mat_top, 0);
    uint32_t matanim = 0, texanim = 0;
    if (mats.size() > 0x33 && a.pointer(mats[0x33] + 8, &matanim) && a.pointer(matanim + 8, &texanim)) {
      css_portrait_anim_ = texanim;
      css_archive_ = std::make_shared<Archive>(std::move(a));
    }
  }
}

// The white Smash logo of the HUD's series emblems (IfAll.usd): 80x64 pictures one after another, the logo the 14th.
void Menu::load_smash_logo(Canvas& canvas) {
  smash_logo_ = Texture();
  std::vector<uint8_t> file;
  Archive a;
  if (!env_.disc_file || !(env_.disc_file("IfAll.usd", file) || env_.disc_file("IfAll.dat", file)) || !a.load(std::move(file))) return;
  auto is_emblem = [&](uint32_t at) {
    uint32_t data = 0, format = 99;
    uint16_t w = 0, h = 0;
    return a.pointer(at, &data) && a.u16(at + 4, &w) && a.u16(at + 6, &h) && a.u32(at + 8, &format) && w == 80 && h == 64 && format <= 2;
  };
  int run = 0;
  for (uint32_t at = 0; at + 0x18 <= a.size(); at += 4) {   // ImageDescs, 0x18 apart
    if (!is_emblem(at)) continue;
    for (run = 1; run < 14 && is_emblem(at + 0x18 * (uint32_t)run); ++run) {}
    if (run == 14) { smash_logo_ = upload_image(canvas, a, at + 0x18 * 13, 0); return; }
  }
}

// ---------------------------------------------------------------- what the screens read of the lobby
namespace {
// The players list's rows in drawn order: row -1 the lobby's owner (drawn above the others), 0.. the others.
const LobbyView::Player* player_at(const LobbyView& v, int row) {
  const LobbyView::Player* owner = nullptr;
  for (const LobbyView::Player& p : v.players) if (p.owner) { owner = &p; break; }
  if (row < 0) return owner;
  int k = 0;
  for (const LobbyView::Player& p : v.players) {
    if (&p == owner) continue;
    if (k++ == row) return &p;
  }
  return nullptr;
}
bool has_owner(const LobbyView& v) {
  for (const LobbyView::Player& p : v.players) if (p.owner) return true;
  return false;
}
// This PC's players who pick a port on the port picker: its player (local 0), then each guest with a controller; those
// already in `room` stay where they are. More than one: everyone picks on the one window, each with their own
// controller (the user, 2026-12-20).
struct LocalPicker { int local = 0, controller = -1; std::string name; };
// A room being made (room -1) has `ports` of them: the first of the group take those, the rest wait in its line.
std::vector<LocalPicker> local_pickers(const LobbyView& v, int room, int ports = 4) {
  std::vector<LocalPicker> out;
  LocalPicker me;
  me.name = "You";
  for (const LobbyView::Member& m : v.group) if (m.me && !m.name.empty()) me.name = m.name;
  out.push_back(me);
  for (const LobbyView::Member& m : v.group)
    if (m.local >= 2 && m.local <= 4 && m.controller >= 0 && m.controller < 4 && (room < 0 || m.room != room) &&
        (room >= 0 || (int)out.size() < ports))
      out.push_back({m.local, m.controller, m.name});
  return out;
}
// Who of the group waits in the line of a room being made with `ports` ports: its maker first, then their guests, then the
// others who aren't in a room, take the ports (lobby_authority createRoom).
std::vector<const LobbyView::Member*> beyond_ports(const LobbyView& v, int ports) {
  std::vector<const LobbyView::Member*> all;
  for (const LobbyView::Member& m : v.group) if (!m.me && m.local >= 2) all.push_back(&m);
  for (const LobbyView::Member& m : v.group) if (!m.me && m.local < 2 && m.room < 0) all.push_back(&m);
  all.erase(all.begin(), all.begin() + std::min(all.size(), (size_t)std::max(0, ports - 1)));
  return all;
}
// How many free ports this player's joining takes: one for each of their group not in the room yet.
int ports_needed(const LobbyView& v, int room) {
  int n = 0;
  for (const LobbyView::Member& m : v.group) if (m.room != room) ++n;
  return std::max(1, n);
}
// The Invite window's list: everyone in the lobby but this PC's players and its group (invited ones too, greyed).
std::vector<const LobbyView::Player*> invite_list(const LobbyView& v) {
  std::string my_group;
  for (const LobbyView::Player& p : v.players) if (p.me) my_group = p.group;
  std::vector<const LobbyView::Player*> out;
  for (const LobbyView::Player& p : v.players)
    if (!p.me && !p.guest && (my_group.empty() || p.group != my_group)) out.push_back(&p);
  return out;
}
}  // namespace

#include "lobby_home_input.inc"

namespace { void tick_lobby(LobbyUi& u); }   // below, before the drawing

// ---------------------------------------------------------------- input
bool Menu::wants_text() const {
  if (nuc_search_ && nuc_page_ >= 0 && page_ == nuc_page_) return true;   // Cosmetics > SSBM Nucleus' search (nucleus_pages.inc)
  if ((cosmetics_page(page_) || audio_page(page_)) && cosmetics_ && cosmetics_->typing()) return true;   // a skin's name, a song's
  if (!lobby_ || page_ != lobby_page_) return false;
  const LobbyUi& u = *lobby_;
  if (u.keyboard || u.asking) return u.keyboard != 0;
  if (u.flow.stage != ProfileFlow::Closed) return (u.flow.stage == ProfileFlow::Name || u.flow.stage == ProfileFlow::TagName) && u.flow.controller < 0;
  return (u.screen == LobbyUi::Create && u.create_row == 0) || u.screen == LobbyUi::Join;
}

Outcome Menu::update_lobby(const Buttons& in_raw, double dt) {
  Buttons in = in_raw;   // the lobby's screen takes the D-pad for quick chat (below)
  auto sound = [this](int s) { if (env_.sound) env_.sound(s); };
  LobbyUi& u = *lobby_;
  u.time += dt;
  u.view = env_.lobby.view ? env_.lobby.view() : LobbyView{};
  tour_fill(u.view);
  if (!u.store_loaded && env_.lobby.profiles) { u.store = env_.lobby.profiles(); u.store_loaded = true; }
  // No lobby open: the group is this PC's, kept here (the first page's Group window).
  const bool no_lobby = u.view.state == LobbyView::None || u.view.state == LobbyView::Stopped;
  if (no_lobby) {
    auto card = [&](LobbyView::Member& m, int controller) {
      const int i = u.store.last[controller];
      if (i < 0 || i >= (int)u.store.list.size()) return false;
      const LobbyProfile& p = u.store.list[(size_t)i];
      m.name = p.name; m.color = p.color; m.character = p.character; m.costume = p.costume;
      return true;
    };
    LobbyView::Member me;
    me.name = "You"; me.leader = me.me = true; me.local = 0; me.controller = home_controller_;
    card(me, home_controller_);
    u.view.group = {me};
    u.view.group_leader = true;
    for (int k : u.home_guests) {
      LobbyView::Member g;
      g.local = (int)u.view.group.size() + 1;
      g.controller = k;
      if (card(g, k)) u.view.group.push_back(g);
    }
  }
  g_lobby_home_guests = 0;
  if (no_lobby) for (const LobbyView::Member& m : u.view.group) if (m.local >= 2) g_lobby_home_guests |= (uint8_t)(1u << m.controller);
  // The screens' motion, in the game's frames.
  u.anim.left = std::min(u.anim.left + dt * 60, 6.0);
  if (in.left) u.anim.arrow_l = 5;
  if (in.right) u.anim.arrow_r = 5;
  int ticks = 0;
  while (u.anim.left >= 0.98) { u.anim.left = std::max(0.0, u.anim.left - 1); tick_lobby(u); ++ticks; }
  const LobbyView& v = u.view;
  auto note = [&](const std::string& s, bool bad) { u.note = s; u.note_until = u.time + 3.0; u.note_bad = bad; };
  // The D-pad (GameCube PAD bits: left 1, right 2, down 4, up 8) apart from the stick: pressed this frame.
  const uint16_t dpad = (uint16_t)(in.pad & 0xF), dpad_new = (uint16_t)(dpad & ~u.dpad_held);
  u.dpad_held = dpad;
  // The owner refused something: say what (and stop waiting to go into a room).
  if (!u.refused_primed) { u.refused_seen = v.refused_n; u.refused_primed = true; }
  else if (v.refused_n != u.refused_seen) {
    u.refused_seen = v.refused_n;
    if (!v.refused.empty()) note(v.refused, true);
    if (u.entering) { u.entering = false; sound(kSoundError); }
  }
  // A lobby this player just made: its code goes to the clipboard as soon as the lobby has one (the user, 2026-12-20).
  if (u.copy_code) {
    if (v.state == LobbyView::Open && !v.code.empty()) {
      u.copy_code = false;
      if (env_.lobby.copy) {
        env_.lobby.copy(v.code);
        note("Code " + v.code + " copied.", false);
      }
    } else if (v.state != LobbyView::Opening) {
      u.copy_code = false;   // it did not open
    }
  }
  if (u.screen == LobbyUi::Decide && lobby_return_ && lobby_left_ && v.state == LobbyView::Open) {
    // Back from the spectate window, which had this page behind it: as it was, going on.
    const LobbyView now = u.view;
    const LobbyProfiles store = u.store;
    u = *lobby_left_;
    u.view = now;
    u.store = store;
    u.screen = LobbyUi::InLobby;
    u.note.clear();
    u.room_seen = -2;
    u.fade_in = u.fade_out = 0;
    for (uint16_t& k : u.ctrl_last) k = 0xFFFF;   // what is held isn't pressed
  }
  if (u.screen == LobbyUi::InLobby || v.state != LobbyView::Open) { lobby_left_.reset(); lobby_return_ = false; }
  if (u.screen == LobbyUi::Decide) {
    u.screen = v.state == LobbyView::Opening || v.state == LobbyView::Open ? LobbyUi::InLobby : LobbyUi::Main;
    u.area = 0; u.top = 0;   // the lobby's screen opens on its first button, Create room
    if (LobbyPlace& p = LobbyUi::prac_place; p.on) {   // back from practice: where they were
      p.on = false;
      u.fade_in = kFadeHold + kFadeOut;
      if (u.screen == LobbyUi::InLobby) {
        u.area = p.area; u.top = p.top; u.room = p.room; u.room_scroll = p.room_scroll;
        u.player_row = p.player_row; u.players_scroll = p.players_scroll; u.group_col = p.group_col;
        if (v.tour && p.tour != LobbyTourUi::Off) tour_open();
      }
    }
    if (LobbyTourUi::Kept& k = LobbyTourUi::kept; k.back) {   // back from a tournament's match: the bracket, which shows its result
      k.back = false;
      if (u.screen == LobbyUi::InLobby && v.tour && v.tour->b) { tour_open(); u.tour.page = LobbyTourUi::Bracket; u.tour.quiet = u.anim.tk + 240; }
    }
    u.keyboard = 0; u.asking = false; u.entering = false; u.connect = 0; u.room_rules = false;
  }
  if (u.screen == LobbyUi::RoomName && !u.keyboard) return Outcome::Play;   // done or cancelled: back to Room Rules

  // ---- solo practice: the buttons, and the picture on its way there
  if (!u.prac_loaded && env_.lobby.load_practice) { u.prac = env_.lobby.load_practice(); u.prac_loaded = true; }
  const bool practise = u.prac_combo.step(in.pad, u.prac.buttons) && env_.lobby.start_practice;
  u.fade_in = std::max(0, u.fade_in - ticks);
  if (u.fade_out > 0) {
    u.fade_out += ticks;
    if (u.fade_out <= kFadeOut + 1) return Outcome::None;
    u.fade_out = 0;
    const LobbyProfile* mine = home_profile();
    const std::string why = v.state != LobbyView::Open ? std::string("The lobby closed.") : env_.lobby.start_practice(home_controller_, mine);
    if (!why.empty()) { u.fade_in = kFadeOut; note(why, true); sound(kSoundError); return Outcome::None; }
    LobbyUi::prac_place = {true, u.area, u.top, u.room, u.room_scroll, u.player_row, u.players_scroll, u.group_col, u.tour.page};
    return Outcome::Play;
  }
  home_step();
  if (u.screen == LobbyUi::Practice) { update_practice(in, practise, ticks); return Outcome::None; }

  // ---- groups, guests and profiles
  uint16_t press[4] = {};
  for (int k = 0; k < 4; ++k) press[k] = ctrl_presses(u, in_raw, k, dt);
  ProfileFlow& f = u.flow;
  // Controllers: a guest's (its own screens), and this PC's player's (the one that opened the lobby, lobby_driver.h).
  bool guest_ctrl[4] = {};
  int guest_local[4] = {0, 0, 0, 0};
  for (const LobbyView::Member& m : v.group)
    if (m.local >= 2 && m.controller >= 0 && m.controller < 4) { guest_ctrl[m.controller] = true; guest_local[m.controller] = m.local; }
  if (f.stage != ProfileFlow::Closed && f.new_guest && f.controller >= 0) guest_ctrl[f.controller] = true;
  uint8_t guest_bits = 0;
  for (int k = 0; k < 4; ++k) if (guest_ctrl[k]) guest_bits |= (uint8_t)(1u << k);
  const int main_ctrl = std::max(0, online::lobby::main_controller(env_.lobby.driver ? env_.lobby.driver() : -1, in_raw.ctrl_on, guest_bits));
  home_controller_ = main_ctrl;
  const bool at_home = u.screen == LobbyUi::Main && no_lobby;
  // A guest's profile, opened by this PC's player from their card (Start): both controllers work it.
  auto open_guest = [&](const LobbyView::Member& m) {
    f = ProfileFlow();
    f.stage = ProfileFlow::Window;
    f.controller = m.controller;
    f.local = m.local;
    f.by_host = true;
    f.current = u.store.last[m.controller] >= 0 && u.store.last[m.controller] < (int)u.store.list.size() ? u.store.last[m.controller] : -1;
    sound(kSoundSelect);
  };
  auto guest_note = [&](const LobbyView::Member& m) {
    note("START on controller " + std::to_string(m.controller + 1) + " changes " + m.name + "'s profile.", false);
    sound(kSoundError);
  };
  const bool lobby_open = u.screen == LobbyUi::InLobby && v.state == LobbyView::Open && u.connect == 0;
  // This PC's player's remembered profile goes to the lobby once it is open (their colour and character).
  if (!lobby_open) u.own_card_sent = false;
  else if (!u.own_card_sent) {
    u.own_card_sent = true;
    const int i = u.store.last[main_ctrl];
    if (i >= 0 && i < (int)u.store.list.size() && env_.lobby.set_card) env_.lobby.set_card(0, u.store.list[(size_t)i]);
  }
  // This PC's guests from the first page go in with them, once each time a lobby opens.
  if (lobby_open)
    for (const LobbyView::Member& m : v.group)   // added in the lobby, or before the menu was opened again
      if (m.local >= 2 && m.controller >= 0 && m.controller < 4 && std::find(u.home_guests.begin(), u.home_guests.end(), m.controller) == u.home_guests.end()) u.home_guests.push_back(m.controller);
  if (no_lobby) u.home_sent = false;
  else if (lobby_open && !u.home_sent) {
    u.home_sent = true;
    for (int k : u.home_guests) {
      bool in_group = false;
      for (const LobbyView::Member& m : v.group) in_group |= m.local >= 2 && m.controller == k;
      const int i = u.store.last[k];
      if (!in_group && i >= 0 && i < (int)u.store.list.size() && env_.lobby.add_guest) env_.lobby.add_guest(k, u.store.list[(size_t)i]);
    }
  }
  if (f.stage != ProfileFlow::Closed && !lobby_open && !at_home) f.stage = ProfileFlow::Closed;   // the lobby went
  if (f.stage != ProfileFlow::Closed) {
    FlowKeys k = f.controller < 0 ? flow_keys(in) : flow_keys(press[f.controller], in_raw.ctrl[f.controller]);
    if (f.by_host && f.controller >= 0) {   // opened by this PC's player on the guest's card: either controller
      const FlowKeys h = flow_keys(in);
      k.up |= h.up; k.down |= h.down; k.left |= h.left; k.right |= h.right; k.a |= h.a; k.b |= h.b; k.x |= h.x; k.y |= h.y; k.start |= h.start;
      k.fast |= h.fast; k.paste |= h.paste; k.typed += h.typed;
    }
    if (k.left) u.anim.arrow_l = 5;
    if (k.right) u.anim.arrow_r = 5;
    update_profile_flow(k, main_ctrl, guest_ctrl);
    return Outcome::None;
  }
  // A guest's controller: Start opens its profile window, B asks to remove it (Yes or No, by it or this PC's player).
  if (u.remove_ask >= 0) {
    const int k = u.remove_ask;
    const uint16_t p = press[k];
    if ((!lobby_open && !at_home) || !guest_ctrl[k]) u.remove_ask = -1;
    else if ((p & (kPadUp | kPadDown | kPadLeft | kPadRight)) || in.up || in.down || in.left || in.right) { u.remove_yes = !u.remove_yes; sound(kSoundMove); }
    else if ((p & kPadB) || in.b) { u.remove_ask = -1; sound(kSoundBack); }
    else if ((p & kPadA) || in.a) {
      if (u.remove_yes) {
        if (env_.lobby.remove_guest && lobby_open) env_.lobby.remove_guest(k);
        u.home_guests.erase(std::remove(u.home_guests.begin(), u.home_guests.end(), k), u.home_guests.end());
      }
      u.remove_ask = -1;
      sound(kSoundBack);
    }
    return Outcome::None;
  }
  if ((lobby_open || at_home) && !u.keyboard && !u.asking && !u.picking && !u.room_rules && !u.player_menu && u.tour.door < 0 && u.tour.windows.empty()) {
    for (int k = 0; k < 4; ++k) {
      if (!(in_raw.ctrl_on & (1u << k))) continue;
      if (guest_ctrl[k] && (press[k] & kPadB) && !v.join.on) { u.remove_ask = k; u.remove_yes = false; sound(kSoundSelect); return Outcome::None; }
      // The Invite window asks for any button on another controller (a guest of this PC); elsewhere Start.
      constexpr uint16_t kAnyButton = kPadA | kPadB | kPadX | kPadY | kPadStart | kPadL | kPadR | 0x10;   // 0x10: Z
      const bool asked = u.invite_window && !guest_ctrl[k] && k != main_ctrl && (press[k] & kAnyButton);
      if (!(press[k] & kPadStart) && !asked) continue;
      if (asked) u.invite_window = false;
      if (guest_ctrl[k]) {
        f = ProfileFlow();
        f.stage = ProfileFlow::Window;
        f.controller = k;
        f.local = guest_local[k];
        f.current = u.store.last[k] >= 0 && u.store.last[k] < (int)u.store.list.size() ? u.store.last[k] : -1;
        sound(kSoundSelect);
        return Outcome::None;
      }
      if (k == main_ctrl) continue;
      // A new controller: a guest of this PC, once it has a profile.
      int members = 0, guests = 0;
      for (const LobbyView::Member& m : v.group) { ++members; if (m.local >= 2) ++guests; }
      if (members >= 4 || guests >= 3) { note("Your group is full: four players at most.", true); sound(kSoundError); return Outcome::None; }
      f = ProfileFlow();
      f.stage = ProfileFlow::Window;
      f.controller = k;
      f.new_guest = true;
      f.current = u.store.last[k] >= 0 && u.store.last[k] < (int)u.store.list.size() ? u.store.last[k] : -1;
      // Its last profile, unless another controller plays as it now.
      for (int o = 0; o < 4 && f.current >= 0; ++o)
        if (o != k && u.store.last[o] == f.current && (o == main_ctrl || guest_ctrl[o])) f.current = -1;
      f.row = 0;
      sound(kSoundSelect);
      return Outcome::None;
    }
  }

  // ---- the on-screen keyboard (the lobby's name, a chat line); a keyboard types into it too
  if (u.keyboard) {
    const size_t max = u.keyboard == 2 ? kChatMax : u.keyboard >= 5 ? presets::kNameMax : kNameMax;
    auto done = [&] {
      if (u.keyboard == 1) u.draft.name = sanitize(u.typing, kNameMax);
      else if (u.keyboard == 4) u.room_draft.name = sanitize(u.typing, kNameMax);   // the New room window's name
      else if (u.keyboard == 5) {   // its preset editor's
        const std::string name = sanitize(u.typing, max);
        if (name.find_first_not_of(' ') != std::string::npos) u.preset_draft.name = name;
      } else if (u.keyboard == 6) {   // Save as a preset
        const std::string name = sanitize(u.typing, max);
        if (name.find_first_not_of(' ') != std::string::npos) {
          save_preset(-1, name, u.room_draft);
          u.room_tab = LobbyUi::TabPresets;
          u.room_tab_t = 0;
        }
      } else if (u.keyboard == 3) {
        const std::string name = sanitize(u.typing, kNameMax);
        if (name.find_first_not_of(' ') != std::string::npos && env_.lobby.rename_room) env_.lobby.rename_room(name);
      } else {
        const std::string line = sanitize(u.typing, kChatMax);
        if (!line.empty() && env_.lobby.say) env_.lobby.say(line);
      }
      u.keyboard = 0;
      sound(kSoundSelect);
    };
    for (char ch : in.typed) {
      if (ch == '\b') { if (!u.typing.empty()) u.typing.pop_back(); }
      else if (ch == '\n') { done(); return Outcome::None; }
      else u.typing = sanitize(u.typing + ch, max);
    }
    if (in.paste && env_.lobby.paste) u.typing = sanitize(u.typing + env_.lobby.paste(), max);
    if (in.up || in.down) { move_row(in.down, kKeyRows, kKeyCols, u.key_row, u.key_col); sound(kSoundMove); }
    const int now_cols = u.key_row == kKeyRows ? 3 : kKeyCols;
    if (in.left) { u.key_col = (u.key_col + now_cols - 1) % now_cols; sound(kSoundMove); }
    if (in.right) { u.key_col = (u.key_col + 1) % now_cols; sound(kSoundMove); }
    if (in.start) { done(); return Outcome::None; }
    if (in.b) {
      if (u.typing.empty()) { u.keyboard = 0; sound(kSoundBack); }
      else { u.typing.pop_back(); sound(kSoundBack); }
      return Outcome::None;
    }
    if (in.a) {
      if (u.key_row == kKeyRows) {
        if (u.key_col == 0) u.typing = sanitize(u.typing + " ", max);
        else if (u.key_col == 1) { if (!u.typing.empty()) u.typing.pop_back(); }
        else { done(); return Outcome::None; }
      } else {
        u.typing = sanitize(u.typing + kKeys[u.key_row][u.key_col], max);
      }
      sound(kSoundSelect);
    }
    return Outcome::None;
  }

  // ---- Create room's New room window (the user, 2026-12-20; its tabs 2026-12-21): the room's rules before its port.
  // L and R change its tab. Presets: A or Start uses the one under the cursor (on to the port picker), X takes it to the
  // Rules tab, Y copies ours to a new one or edits or deletes the player's. Rules: every rule by hand.
  if (u.room_rules) { update_new_room(in); return Outcome::None; }

  // ---- The port picker: which port to join a room on (the user, 2026-12-20). Taken ports are crossed out.
  if (u.picking) {
    const LobbyView::Room* pr = nullptr;
    LobbyView::Room made;   // a room being made: its ports (the New room window's), all free
    made.name = u.room_draft.name.empty() ? std::string("New room") : u.room_draft.name;
    made.port_kinds.assign((size_t)std::clamp(u.room_draft.ports, 2, 6), 0);
    if (u.pick_room < 0) pr = &made;
    for (const LobbyView::Room& r : u.view.rooms) if (r.id == u.pick_room) pr = &r;
    const int n = pr ? (int)pr->port_kinds.size() : 0;
    if (!pr || n == 0) { u.picking = false; return Outcome::None; }   // the room went
    u.pick_port = std::clamp(u.pick_port, 0, n - 1);
    if (u.line_up) {   // no port free: in without one, to wait for a turn
      const int opened = (int)std::count(pr->port_kinds.begin(), pr->port_kinds.end(), 0);
      if (opened >= ports_needed(u.view, pr->id)) u.line_up = false;   // enough opened
      if (in.b) { u.picking = u.line_up = false; sound(kSoundBack); }
      else if (u.line_up && in.a) {
        u.picking = false;
        u.entering = true;
        u.enter_room = u.pick_room;
        u.enter_since_room = u.view.my_room;
        u.enter_since = u.time;
        if (env_.lobby.join_room) env_.lobby.join_room(pr->id, -1);
        sound(kSoundSelect);
      }
      return Outcome::None;
    }
    const std::vector<LocalPicker> locals = local_pickers(u.view, u.pick_room, u.room_draft.ports);
    if (locals.size() > 1) {
      // This PC's guests too: everyone moves their own cursor and takes a port with A (crossed out for the others),
      // B gives it back; B on this PC's player with none taken closes the picker. All taken: into the room, the
      // guests' ports going to the group's join as soon as the lobby has it (the entering wait below).
      auto taken_by_other = [&](int port, int local) {
        if (pr->port_kinds[(size_t)port] != 0) return true;
        for (const LocalPicker& o : locals) if (o.local != local && u.local_pick[o.local] == port) return true;
        return false;
      };
      for (const LocalPicker& lp : locals) {
        const FlowKeys k = lp.local == 0 ? flow_keys(in) : flow_keys(press[lp.controller], in.ctrl[lp.controller]);
        int& cur = lp.local == 0 ? u.pick_port : u.pick_cursor[lp.local];
        cur = std::clamp(cur, 0, n - 1);
        int& mine = u.local_pick[lp.local];
        if (mine >= n) mine = -1;
        if (mine < 0) {
          auto taken = [&](int port) { return taken_by_other(port, lp.local); };
          move_port(cur, 0, n, taken);   // someone took the one it stood on
          if ((k.left || k.right) && move_port(cur, k.right ? 1 : -1, n, taken)) sound(kSoundMove);
        }
        if (k.a && mine < 0) {
          if (taken_by_other(cur, lp.local)) { note("That port is taken.", true); sound(kSoundError); }
          else { mine = cur; sound(kSoundSelect); }
        } else if (k.b) {
          if (mine >= 0) { mine = -1; sound(kSoundBack); }
          else if (lp.local == 0) {
            u.picking = false;
            for (int& m : u.local_pick) m = -1;
            sound(kSoundBack);
            return Outcome::None;
          }
        }
      }
      for (const LocalPicker& lp : locals) if (u.local_pick[lp.local] < 0) return Outcome::None;
      // Everyone here has a port: into the room on this PC's player's; the guests' follow.
      u.picking = false;
      u.entering = true;
      u.enter_room = u.pick_room;
      u.enter_since_room = u.view.my_room;
      u.enter_since = u.time;
      for (double& t : u.pick_sent_at) t = -1;
      if (u.pick_room < 0) { if (env_.lobby.create_room) env_.lobby.create_room(u.local_pick[0], u.room_draft); }
      else if (env_.lobby.join_room) env_.lobby.join_room(pr->id, u.local_pick[0]);
      return Outcome::None;
    }
    for (int& m : u.local_pick) m = -1;   // alone: the port under the cursor, straight in
    auto port_taken = [&](int port) { return pr->port_kinds[(size_t)port] != 0; };
    move_port(u.pick_port, 0, n, port_taken);
    if ((in.left || in.right) && move_port(u.pick_port, in.right ? 1 : -1, n, port_taken)) sound(kSoundMove);
    if (in.b) { u.picking = false; sound(kSoundBack); }
    else if (in.a) {
      if (pr->port_kinds[(size_t)u.pick_port] != 0) { note("That port is taken.", true); sound(kSoundError); }
      else {
        u.picking = false;
        u.entering = true;
        u.enter_room = u.pick_room;
        u.enter_since_room = u.view.my_room;
        u.enter_since = u.time;
        if (u.pick_room < 0) { if (env_.lobby.create_room) env_.lobby.create_room(u.pick_port, u.room_draft); }
        else if (env_.lobby.join_room) env_.lobby.join_room(pr->id, u.pick_port);
        sound(kSoundSelect);
      }
    }
    return Outcome::None;
  }

  // ---- Leave the lobby? (yes / no)
  if (u.asking && u.tour.ask) { tour_answer(in); return Outcome::None; }
  if (u.asking && u.home_ask) { home_answer(in); return Outcome::None; }
  if (u.asking) {
    if (in.left || in.right || in.up || in.down) { u.ask_yes = !u.ask_yes; sound(kSoundMove); }
    if (in.b) { u.asking = false; sound(kSoundBack); }
    else if (in.a && !u.ask_kick.empty()) {   // Kick this player?
      u.asking = false;
      if (u.ask_yes && env_.lobby.kick) {
        env_.lobby.kick(u.ask_kick);
        note(u.ask_name + (u.ask_kind == 2 ? " was sent out of the lobby." : " was sent out of the room."), false);
        sound(kSoundSelect);
      } else {
        sound(kSoundBack);
      }
      u.ask_kick.clear();
    } else if (in.a) {
      u.asking = false;
      if (u.ask_yes) {
        if (env_.lobby.leave) env_.lobby.leave();
        u.screen = LobbyUi::Main;
        u.entering = false;
        sound(kSoundBack);
      } else {
        sound(kSoundBack);
      }
    }
    return Outcome::None;
  }

  switch (u.screen) {
  // ---- Play in a lobby: Create lobby, Join lobby
  case LobbyUi::Main: {
    const int cells = (int)v.group.size() + ((int)v.group.size() < 4 ? 1 : 0);
    u.group_col = std::clamp(u.group_col, 0, std::max(0, cells - 1));
    if (u.invite_window) {   // + Add player: any button on another controller adds it (above)
      if (in.b || (int)v.group.size() >= 4) { u.invite_window = false; sound(kSoundBack); }
      break;
    }
    if (in.up && u.main_row > 0) { --u.main_row; sound(kSoundMove); }
    if (in.down && u.main_row < 3) { ++u.main_row; if (u.main_row == 3) u.group_col = 0; sound(kSoundMove); }
    if (practise) { note("Practice opens once you are in a lobby.", false); sound(kSoundError); break; }
    if (u.main_row == 3) {   // the Group window
      if (in.left && u.group_col > 0) { --u.group_col; sound(kSoundMove); }
      if (in.right && u.group_col < cells - 1) { ++u.group_col; sound(kSoundMove); }
      const LobbyView::Member* m = u.group_col < (int)v.group.size() ? &v.group[(size_t)u.group_col] : nullptr;
      const bool guest = m && m->local >= 2 && m->controller >= 0 && m->controller < 4;
      if (in.start && guest) open_guest(*m);
      else if ((in.a && !m) || in.start) {
        if ((int)v.group.size() < 4) { u.invite_window = true; sound(kSoundSelect); }
        else sound(kSoundError);
      } else if (in.a && guest) guest_note(*m);
      else if (in.a) {
        f = ProfileFlow();
        f.stage = ProfileFlow::Window;
        f.current = u.store.last[main_ctrl] >= 0 && u.store.last[main_ctrl] < (int)u.store.list.size() ? u.store.last[main_ctrl] : -1;
        sound(kSoundSelect);
      } else if (in.y && m && m->local >= 2) { u.remove_ask = m->controller; u.remove_yes = false; sound(kSoundSelect); }
      else if (in.b) { u.main_row = 2; sound(kSoundBack); }
      break;
    }
    if (in.b) { sound(kSoundBack); return leave(); }
    if (in.a && u.main_row == 2) {   // Settings: what the practice buttons open
      u.screen = LobbyUi::Practice;
      u.other_skins = settings_.other_skins != 0;
      u.prac_row = 0; u.prac_window = LobbyUi::NoWindow; u.prac_listen = practice::Listen();
      sound(kSoundSelect);
      break;
    }
    if (in.a) {
      if (!v.signed_in) { note("Sign in to YouGame first.", true); sound(kSoundError); break; }
      sound(kSoundSelect);
      if (u.main_row == 0) { u.screen = LobbyUi::Create; u.editing = false; u.create_row = 0; u.create_top = 0; u.draft = LobbySettingsView{}; }
      else { u.screen = LobbyUi::Home; u.home_area = LobbyUi::AtPast; u.home_button = 0; u.home_code.clear(); u.home_user.clear(); u.home_row = u.home_friend = 0; u.home_win = LobbyUi::NoHomeWin; }
    }
    break;
  }
  // ---- Create lobby (or the open lobby's settings)
  case LobbyUi::Create: {
    LobbySettingsView& d = u.draft;
    if (!u.tour.windows.empty()) {   // the tournament's settings, over this page
      if (u.anim.window_t >= 9) update_tour_window(in);
      break;
    }
    if (u.music_list) {   // Lobby music's list: Up/Down the songs, A picks one, B back without changing it
      int& cur = u.music_cur;
      const int songs = lobby_song_count();
      cur = std::clamp(cur, 0, songs - 1);
      if (in.up) { cur = (cur + songs - 1) % songs; sound(kSoundMove); }
      if (in.down) { cur = (cur + 1) % songs; sound(kSoundMove); }
      if (in.left) { cur = std::max(0, cur - 10); sound(kSoundMove); }
      if (in.right) { cur = std::min(songs - 1, cur + 10); sound(kSoundMove); }
      if (in.y) {   // hear it first: Y plays the cursor's song, Y on the one playing stops it
        const std::string file = g_lobby_songs[(size_t)cur].file;
        if (u.music_previewing && u.music_preview == file) u.music_previewing = false;
        else { u.music_previewing = true; u.music_preview = file; }
      }
      if (in.a) { d.music = g_lobby_songs[(size_t)cur].file; u.music_list = false; u.music_previewing = false; sound(kSoundSelect); }
      else if (in.b) { u.music_list = false; u.music_previewing = false; sound(kSoundBack); }
      break;
    }
    if (u.create_row == 0) {   // the name: a keyboard types it here
      for (char ch : in.typed) {
        if (ch == '\b') { if (!d.name.empty()) d.name.pop_back(); }
        else if (ch == '\n') { u.create_row = 1; sound(kSoundMove); }
        else d.name = sanitize(d.name + ch, kNameMax);
      }
      if (in.paste && env_.lobby.paste) d.name = sanitize(d.name + env_.lobby.paste(), kNameMax);
    }
    // Eight rows, seven in view: the list moves by one when the cursor would leave it (create_top 0 or 1).
    if (in.up) { u.create_row = u.create_row == 0 ? 8 : u.create_row >= 8 ? 7 : u.create_row - 1; sound(kSoundMove); }
    if (in.down) { u.create_row = u.create_row >= 8 ? 0 : u.create_row + 1; sound(kSoundMove); }
    if (u.create_row >= 8 && (in.left || in.right)) { u.create_row = u.create_row == 8 ? 9 : 8; sound(kSoundMove); }   // OK, Redo
    if (u.create_row <= 7) u.create_top = std::clamp(u.create_top, std::max(0, u.create_row - 6), std::min(1, u.create_row));
    const int step = in.left ? -1 : in.right ? 1 : 0;
    if (step) {
      switch (u.create_row) {
        case 1:   // Mode: free rooms, or a tournament
          if (v.tour && v.tour->going()) tour_note("The tournament is still going.", true);
          else d.tournament = !d.tournament;
          break;
        case 2: d.max_players = std::clamp(d.max_players + step, 2, 16); break;
        case 3: d.rooms_by_owner = !d.rooms_by_owner; break;
        case 4: d.rules_by_anyone = !d.rules_by_anyone; break;
        case 5: d.chat = !d.chat; break;
        case 6: {   // Lobby music: Left/Right steps through the songs too
          lobby_songs_refresh(env_.lobby.own_songs, d.music);
          const int songs = lobby_song_count();
          int i = 0;
          while (i < songs && d.music != g_lobby_songs[(size_t)i].file) ++i;
          d.music = g_lobby_songs[(size_t)(((i < songs ? i : 0) + step + songs) % songs)].file;
          break;
        }
        case 7: d.file_sync = !d.file_sync; break;   // File sync (docs/room-file-sync-2026-12-22.md)
        default: break;
      }
      if (u.create_row >= 1 && u.create_row <= 7) sound(kSoundMove);
    }
    if (in.b) { sound(kSoundBack); u.tour.pending.clear(); u.screen = u.editing ? LobbyUi::InLobby : LobbyUi::Main; break; }
    if (in.a || in.start) {
      if (u.create_row == 0 && in.a) { u.keyboard = 1; u.typing = d.name; u.key_row = 0; u.key_col = 0; sound(kSoundSelect); break; }
      if (u.create_row == 1 && in.a) {   // its settings
        if (d.tournament) tour_setup_open(); else { ++u.create_row; sound(kSoundMove); }
        break;
      }
      if (u.create_row == 6 && in.a) {   // Lobby music: its list, on the song chosen now
        u.music_list = true; u.music_cur = 0;
        lobby_songs_refresh(env_.lobby.own_songs, d.music);   // the player's own songs, as they are now
        for (int i = 0; i < lobby_song_count(); ++i) if (d.music == g_lobby_songs[(size_t)i].file) u.music_cur = i;
        sound(kSoundSelect);
        break;
      }
      if (u.create_row == 9 && in.a) {   // Redo: as they were (the open lobby's, or a new one's)
        d = u.editing ? v.settings : LobbySettingsView{};
        u.create_row = 0; u.create_top = 0;
        sound(kSoundSelect);
      } else if (u.create_row == 8 || in.start) {
        if (!d.tournament) { d.tour.reset(); u.tour.pending.clear(); }
        if (u.editing) {
          if (env_.lobby.change_settings) env_.lobby.change_settings(d);
          u.screen = LobbyUi::InLobby;
          note("Lobby settings sent.", false);
          sound(kSoundSelect);
        } else {
          const std::string why = env_.lobby.create ? env_.lobby.create(d) : "No lobby in this build.";
          if (why.empty()) {
            u.screen = LobbyUi::InLobby; u.area = 0; u.top = 0; u.room = 0; u.copy_code = true;
            u.connect = 1; u.connect_at = u.time; u.connect_create = true; u.connect_settings = d;
            sound(kSoundSelect);
          }
          else { note(why, true); sound(kSoundError); }
        }
      }
    }
    break;
  }
  // ---- Join lobby: history, friends, this player's code
  case LobbyUi::Home: update_home(in); break;
  // ---- Enter code
  case LobbyUi::Join: {
    auto in_code = [](char ch) { return ch && std::strchr(kAlphabet, ch) != nullptr; };
    auto join = [&] {
      if ((int)u.code.size() < kCodeLength) { note("A code has six letters.", true); sound(kSoundError); return; }
      const std::string why = env_.lobby.join ? env_.lobby.join(u.code) : "No lobby in this build.";
      if (why.empty()) {
        u.screen = LobbyUi::InLobby; u.area = 0; u.top = 0; u.room = 0;
        u.connect = 1; u.connect_at = u.time; u.connect_create = u.connect_home = false;
        sound(kSoundSelect);
      }
      else { note(why, true); sound(kSoundError); }
    };
    auto letters_of = [&](const std::string& t) {
      std::string s;
      for (char ch : t) { const char up = (char)std::toupper((unsigned char)ch); if (in_code(up)) s += up; }
      return s;
    };
    auto paste = [&] {
      const std::string s = letters_of(env_.lobby.paste ? env_.lobby.paste() : std::string());
      if ((int)s.size() >= kCodeLength) { u.code = s.substr(0, kCodeLength); u.code_row = kCodeRows; u.code_col = 2; sound(kSoundSelect); }
      else { note("The clipboard has no lobby code.", true); sound(kSoundError); }
    };
    auto erase = [&] {
      sound(kSoundBack);
      if (u.code.empty()) u.screen = LobbyUi::Home;
      else u.code.pop_back();
    };
    auto put = [&](char ch) {
      if ((int)u.code.size() >= kCodeLength) { sound(kSoundError); return; }
      u.code += ch;
      sound(kSoundSelect);
      if ((int)u.code.size() == kCodeLength) { u.code_row = kCodeRows; u.code_col = 2; }   // whole: on to Join
    };
    for (char ch : in.typed) {
      if (ch == '\b') { if (!u.code.empty()) u.code.pop_back(); }
      else if (ch == '\n') { join(); return Outcome::None; }
      else if (const std::string s = letters_of(std::string(1, ch)); !s.empty()) put(s[0]);
      else sound(kSoundError);
    }
    if (in.paste || in.y) paste();
    if (in.up || in.down) { move_row(in.down, kCodeRows, kCodeCols, u.code_row, u.code_col); sound(kSoundMove); }
    const int cols = u.code_row < kCodeRows ? kCodeCols : 3;
    if (in.left) { u.code_col = (u.code_col + cols - 1) % cols; sound(kSoundMove); }
    if (in.right) { u.code_col = (u.code_col + 1) % cols; sound(kSoundMove); }
    if (in.b) { erase(); break; }
    if (in.start) { join(); break; }
    if (in.a) {
      if (u.code_row < kCodeRows) put(kCodeGrid[u.code_row * kCodeCols + u.code_col]);
      else if (u.code_col == 0) paste();
      else if (u.code_col == 1) { if (!u.code.empty()) { u.code.pop_back(); sound(kSoundBack); } }
      else join();
    }
    break;
  }
  // ---- In the lobby
  case LobbyUi::InLobby: {
    // The Connecting window: follows the lobby's state until it opens (Connected, then the lobby) or stops
    // (Refused or Failed, by its reason).
    if (u.connect) {
      auto back_to_form = [&] { u.screen = u.connect_create ? LobbyUi::Create : u.connect_home ? LobbyUi::Home : LobbyUi::Join; };
      if (u.connect == 1) {
        if (v.state == LobbyView::Open) { u.connect = 2; u.connect_at = u.time; sound(kSoundSelect); }
        else if (v.state == LobbyView::Stopped || v.state == LobbyView::None) {
          u.connect_why = v.message.empty() ? std::string("The lobby closed.") : v.message;
          // An answer of no (the lobby, YouGame, no lobby with that code) is a refusal; anything else a failure.
          std::string low = u.connect_why;
          for (char& ch : low) ch = (char)std::tolower((unsigned char)ch);
          const bool refused = low.find("refused") != std::string::npos || low.find("no lobby with") != std::string::npos ||
                               low.find("full") != std::string::npos || low.find("closed") != std::string::npos ||
                               low.find("removed") != std::string::npos || low.find("kicked") != std::string::npos;
          u.connect = refused ? 3 : 4;
          if (!u.connect_create && low.find("no lobby with") != std::string::npos) u.home_shut[u.code] = u.time;
          u.connect_at = u.time;
          sound(kSoundError);
        } else if (in.b) {
          if (env_.lobby.leave) env_.lobby.leave();
          u.connect = 0;
          back_to_form();
          sound(kSoundBack);
        }
      } else if (u.connect == 2) {
        if (u.anim.connect != 2 ? in.a : in.a || u.anim.connect_t > 84 || v.state != LobbyView::Open) u.connect = 0;   // into the lobby
      } else if (u.anim.connect != u.connect && tour_.ready()) {
        // The answer shows once the icon has gone round: no press before it.
      } else if (in.a) {
        if (env_.lobby.leave) env_.lobby.leave();
        if (u.connect == 3) { u.connect = 0; back_to_form(); sound(kSoundSelect); }
        else {   // Try again: the same join or create
          const std::string why = u.connect_create ? (env_.lobby.create ? env_.lobby.create(u.connect_settings) : "No lobby in this build.")
                                                   : (env_.lobby.join ? env_.lobby.join(u.code) : "No lobby in this build.");
          u.connect_at = u.time;
          if (why.empty()) { u.connect = 1; u.copy_code = u.connect_create; sound(kSoundSelect); }
          else { u.connect_why = why; sound(kSoundError); }
        }
      } else if (in.b) {
        if (env_.lobby.leave) env_.lobby.leave();
        u.connect = 0;
        u.main_row = 1;
        u.screen = LobbyUi::Main;
        sound(kSoundBack);
      }
      return Outcome::None;
    }
    if (v.state == LobbyView::None || v.state == LobbyView::Stopped) {
      if (in.a || in.b) {
        if (v.state == LobbyView::Stopped && env_.lobby.leave) env_.lobby.leave();
        u.screen = LobbyUi::Main;
        sound(kSoundBack);
      }
      break;
    }
    // Going into a room with the group: the guests' ports taken on the port picker go to the group's join as soon as
    // the lobby has it (a room being made seats its maker at once, the rest follow). Anyone here whose port the lobby
    // didn't take (taken meanwhile) picks again on the group's port picker; no time limit while the group picks. B
    // (this PC's player, nothing to pick) calls the group's join off: into a room being made alone, else back.
    if (u.entering && v.join.on &&
        (v.join.room == u.enter_room || (v.my_room >= 0 && v.join.room == v.my_room))) {
      bool own_wait = false;
      for (const LobbyView::Join::Pick& p : v.join.picks) {
        if (p.local < 0 || p.local > 4 || p.port >= 0) continue;
        double& sent = u.pick_sent_at[p.local];
        if (u.local_pick[p.local] >= 0 && sent < 0) {
          if (env_.lobby.group_port) env_.lobby.group_port(p.local, u.local_pick[p.local]);
          sent = u.time;
        } else if (sent >= 0 && u.time - sent > 1.5) {
          u.local_pick[p.local] = -1;   // the lobby didn't take it: pick again
        }
        if (u.local_pick[p.local] < 0) own_wait = true;
      }
      if (own_wait) {
        update_group_join(in, press);
      } else if (in.b) {
        if (env_.lobby.group_cancel) env_.lobby.group_cancel();
        if (v.my_room != v.join.room) u.entering = false;
        sound(kSoundBack);
      }
      u.enter_since = u.time;
      return Outcome::None;
    }
    // Going into a room: the game goes to its select once the lobby has the player in it.
    if (u.entering) {
      if (v.my_room >= 0 && (u.enter_room >= 0 ? v.my_room == u.enter_room : v.my_room != u.enter_since_room)) {
        u.entering = false;
        u.room_seen = -2;
        // To spectate: this page goes on behind the window, and is there again when it closes.
        lobby_left_.reset();
        lobby_return_ = false;
        const bool to_play = !u.entering_to_watch;
        if (u.entering_to_watch) {
          lobby_left_ = std::make_unique<LobbyUi>(u);
          if (env_.lobby.enter_watching) env_.lobby.enter_watching();
        }
        u.entering_to_watch = false;
        if (to_play && u.enter_room >= 0) for (const LobbyView::Room& r : v.rooms) if (r.id == u.enter_room && r.match >= 0) LobbyTourUi::kept.back = true;
        if (env_.lobby.enter_select) env_.lobby.enter_select();
        sound(kSoundSelect);
        return Outcome::Play;
      }
      if (u.time - u.enter_since > 10.0) { u.entering = false; note("The lobby's owner did not answer.", true); sound(kSoundError); }
      if (in.b) { u.entering = false; sound(kSoundBack); }
      if (!u.entering) u.entering_to_watch = false;
      return Outcome::None;
    }
    if (v.state != LobbyView::Open) {   // still opening: only Leave
      if (in.b) { u.asking = true; u.ask_yes = false; u.ask_kick.clear(); sound(kSoundBack); }
      break;
    }
    if (Outcome out = Outcome::None; update_tour_doors(in, press, out)) return out;
    const bool to_match = std::any_of(v.rooms.begin(), v.rooms.end(), [&](const LobbyView::Room& r) { return r.id == v.my_room && r.match >= 0; });
    // Someone of their group got in line for a room, and this player with them: to its select too. (Not on the page's
    // first frame: just back from a select, the lobby may still have them in the room they left.)
    if (u.room_seen != -2 && v.my_room >= 0 && v.my_room != u.room_seen && v.group.size() > 1 && !v.join.on && !to_match) {
      u.entering = true;
      u.enter_room = v.my_room;
      u.enter_since = u.time;
      u.room_seen = v.my_room;
      return Outcome::None;
    }
    u.room_seen = v.my_room;
    // An invitation to a group: Join or Decline.
    if (!v.invites.empty()) {
      const LobbyView::Invite& inv = v.invites.front();
      if (in.left || in.right || in.up || in.down) { u.invite_row ^= 1; sound(kSoundMove); }
      if (in.a || in.b) {
        const bool yes = in.a && u.invite_row == 0;
        if (env_.lobby.answer_invite) env_.lobby.answer_invite(inv.from, yes, inv.room);
        if (yes && inv.room > 0) {   // a Training CE event: into its room, whose select is the event's
          u.entering = true;
          u.enter_room = inv.room;
          u.enter_since_room = v.my_room;
          u.enter_since = u.time;
        } else if (yes) note("You joined " + inv.name + "'s group.", false);
        u.invite_row = 0;
        sound(yes ? kSoundSelect : kSoundBack);
      }
      return Outcome::None;
    }
    // The group joining a room: each player of this PC picks a port with their own controller.
    if (v.join.on) {
      update_group_join(in, press);
      return Outcome::None;
    }
    // The tournament's pages, and the call to this player's match wherever they are in the lobby.
    if (practise && u.tour.page != LobbyTourUi::Champion && u.tour.windows.empty() && u.tour.moving.empty()) { u.fade_out = 1; u.fade_in = 0; sound(kSoundSelect); return Outcome::None; }
    if (update_tour(in)) return Outcome::None;
    // The Invite window (+ Invite on the Group window): another controller's button adds a guest (above); a player
    // from its list gets an invitation.
    if (u.invite_window) {
      const std::vector<const LobbyView::Player*> list = invite_list(v);
      if (!v.group_leader || (int)v.group.size() >= 4) { u.invite_window = false; return Outcome::None; }
      u.invite_pick = list.empty() ? 0 : std::clamp(u.invite_pick, 0, (int)list.size() - 1);
      if (in.up && u.invite_pick > 0) { --u.invite_pick; sound(kSoundMove); }
      if (in.down && u.invite_pick < (int)list.size() - 1) { ++u.invite_pick; sound(kSoundMove); }
      if (in.b) { u.invite_window = false; sound(kSoundBack); }
      else if (in.a) {
        const LobbyView::Player* pick = list.empty() ? nullptr : list[(size_t)u.invite_pick];
        if (!pick) sound(kSoundError);
        else if (pick->invited) { note(pick->name + " has your invitation.", false); sound(kSoundError); }
        else {
          if (env_.lobby.invite) env_.lobby.invite(pick->id);
          note("Invited " + pick->name + " to your group.", false);
          u.invite_window = false;
          sound(kSoundSelect);
        }
      }
      return Outcome::None;
    }
    // The players list's choice: Invite to group, Kick.
    if (u.player_menu) {
      const LobbyView::Player* who = nullptr;
      for (const LobbyView::Player& p : v.players) if (p.id == u.player_menu_id) who = &p;
      const std::vector<PlayerRow> rows = who ? player_rows(u, *who) : std::vector<PlayerRow>();
      const int n = (int)rows.size();
      if (n == 0) { u.player_menu = false; return Outcome::None; }
      u.player_menu_row = std::clamp(u.player_menu_row, 0, n - 1);
      if (in.up && u.player_menu_row > 0) { --u.player_menu_row; sound(kSoundMove); }
      if (in.down && u.player_menu_row < n - 1) { ++u.player_menu_row; sound(kSoundMove); }
      if (in.b) { u.player_menu = false; sound(kSoundBack); }
      else if (in.a) {
        u.player_menu = false;
        const PlayerRow::What what = rows[(size_t)u.player_menu_row].what;
        if (what == PlayerRow::Friend) {
          const int link = friend_link(u, *who);
          if (link == LobbyHome::Requested) { note(who->name + " has not answered yet.", false); sound(kSoundError); }
          else friend_send(who->user, who->name, link == LobbyHome::Incoming);
        } else if (what == PlayerRow::Invite) {
          if (env_.lobby.invite) env_.lobby.invite(u.player_menu_id);
          note("Invited " + u.player_menu_name + " to your group.", false);
          sound(kSoundSelect);
        } else {
          u.asking = true; u.ask_yes = false;
          u.ask_kick = u.player_menu_id; u.ask_name = u.player_menu_name; u.ask_kind = u.player_menu_kick;
          sound(kSoundSelect);
        }
      }
      return Outcome::None;
    }
    // The practice buttons: Training CE, the lobby still open (the last of them isn't passed on to the page).
    if (practise) { u.fade_out = 1; u.fade_in = 0; sound(kSoundSelect); return Outcome::None; }
    // Quick chat: a D-pad press sends its line; the D-pad does not move the cursor here (the stick and the arrow keys do).
    if (dpad) in.up = in.down = in.left = in.right = false;
    if (dpad_new) {
      const int k = (dpad_new & 8) ? 0 : (dpad_new & 2) ? 1 : (dpad_new & 4) ? 2 : 3;
      if (!v.settings.chat || !env_.lobby.say) sound(kSoundError);
      else if (u.time - u.quick_at < kQuickGap) sound(kSoundError);
      else { env_.lobby.say(kQuick[k]); u.quick_at = u.time; sound(kSoundSelect); }
    }
    const std::vector<int> kinds = lobby_tops(v);
    const int tops = (int)kinds.size();
    const int rooms = (int)v.rooms.size();
    u.top = std::min(u.top, tops - 1);
    u.room = rooms ? std::clamp(u.room, 0, rooms - 1) : 0;
    auto top_kind = [&](int i) { return kinds[(size_t)i]; };
    const bool only_matches = v.tour && v.tour->going() && !v.tour->set.free_rooms;
    if (u.area == 1 && !rooms) { u.area = 0; }   // no rooms: nothing to stand on there
    // The Group window: its members, then + Invite (while the group has room).
    const int group_cells = (int)v.group.size() + ((int)v.group.size() < 4 ? 1 : 0);
    u.group_col = std::clamp(u.group_col, 0, std::max(0, group_cells - 1));
    if (u.area == 0) {
      if (in.left && u.top > 0) { --u.top; sound(kSoundMove); }
      if (in.right) {
        if (u.top < tops - 1) ++u.top; else u.area = 2;   // past the last button: the players (also with no rooms)
        sound(kSoundMove);
      }
      if (in.down) { u.area = rooms ? 1 : 3; sound(kSoundMove); }
    } else if (u.area == 1) {
      if (in.up) { if (u.room == 0) u.area = 0; else --u.room; sound(kSoundMove); }
      if (in.down) { if (u.room < rooms - 1) ++u.room; else u.area = 3; sound(kSoundMove); }
      if (in.right) { u.area = 2; sound(kSoundMove); }
    } else if (u.area == 3) {
      if (in.up) { u.area = rooms ? 1 : 0; sound(kSoundMove); }
      if (in.left && u.group_col > 0) { --u.group_col; sound(kSoundMove); }
      if (in.right) { if (u.group_col < group_cells - 1) ++u.group_col; else u.area = 2; sound(kSoundMove); }
    } else {
      // The players list: a cursor on every player, the lobby's owner first (row -1, drawn above the others); the
      // others' rows kept in view.
      const int others = std::max(0, (int)v.players.size() - (has_owner(v) ? 1 : 0));
      const int first = has_owner(v) ? -1 : 0;
      u.player_row = std::clamp(u.player_row, first, std::max(first, others - 1));
      if (in.up) {
        if (u.player_row > first) { --u.player_row; sound(kSoundMove); }
        else if (!rooms) { u.area = 0; sound(kSoundMove); }
      }
      if (in.down && u.player_row < others - 1) { ++u.player_row; sound(kSoundMove); }
      if (u.player_row >= 0) {
        if (u.player_row < u.players_scroll) u.players_scroll = u.player_row;
        if (u.player_row >= u.players_scroll + std::max(1, u.players_shown)) u.players_scroll = u.player_row - std::max(1, u.players_shown) + 1;
      }
      if (in.left) { u.area = rooms ? 1 : 3; sound(kSoundMove); }
    }
    auto go = [&](int room, bool create) {
      u.entering = true;
      u.enter_room = create ? -1 : room;
      u.enter_since_room = v.my_room;
      u.enter_since = u.time;
      if (create) { if (env_.lobby.create_room) env_.lobby.create_room(-1, u.room_draft); }
      else if (env_.lobby.join_room) env_.lobby.join_room(room, -1);
      sound(kSoundSelect);
    };
    if (in.a) {
      if (u.area == 0) {
        if (top_kind(u.top) == 0) {
          if (env_.lobby.copy) env_.lobby.copy(v.code);
          note("Code " + v.code + " copied.", false);
          sound(kSoundSelect);
        } else if (top_kind(u.top) == 3) {
          tour_open();
        } else if (top_kind(u.top) == 1) {
          if (only_matches) { note("No other rooms during the tournament.", true); sound(kSoundError); }
          else if (v.settings.rooms_by_owner && !v.owner) { note("Only the lobby's owner makes rooms.", true); sound(kSoundError); }
          else {   // the room's rules first (a preset, or each by hand), then its port
            u.room_rules = true; u.room_rules_row = 0; u.room_stages = u.preset_menu = u.preset_edit = false;
            u.room_tab = LobbyUi::TabPresets; u.room_tab_t = 100;
            if (!u.presets_loaded) { u.presets_loaded = true; if (env_.lobby.load_presets) u.preset_store = env_.lobby.load_presets(); }
            u.preset_cur = preset_row_of(u.preset_store, u.preset_store.last); u.preset_t = 100;
            sound(kSoundSelect);
          }
        } else {
          u.screen = LobbyUi::Create;
          u.editing = true;
          u.create_row = 0; u.create_top = 0;
          u.draft = v.settings;
          sound(kSoundSelect);
        }
      } else if (u.area == 3) {
        // A member's card: this PC's player's opens their profile window; + Invite goes to the players list.
        if (u.group_col < (int)v.group.size()) {
          const LobbyView::Member& m = v.group[(size_t)u.group_col];
          if (m.me) {
            f = ProfileFlow();
            f.stage = ProfileFlow::Window;
            f.controller = -1;
            f.local = 0;
            f.current = u.store.last[main_ctrl] >= 0 && u.store.last[main_ctrl] < (int)u.store.list.size() ? u.store.last[main_ctrl] : -1;
            sound(kSoundSelect);
          } else if (m.local >= 2) {
            guest_note(m);
          } else {
            sound(kSoundError);
          }
        } else if (!v.group_leader) {
          note("Only your group's leader invites.", true);
          sound(kSoundError);
        } else {
          u.invite_window = true;
          u.invite_pick = 0;
          sound(kSoundSelect);
        }
      } else if (u.area == 2) {
        // A player: Invite to group (the group's leader), Kick (the lobby's owner out of the lobby, a room's owner
        // out of their room).
        const LobbyView::Player* pick = player_at(v, u.player_row);
        std::string my_group;
        for (const LobbyView::Player& p : v.players) if (p.me) my_group = p.group;
        const std::vector<PlayerRow> can = pick ? player_rows(u, *pick) : std::vector<PlayerRow>();
        if (!can.empty()) {
          u.player_menu_row = 0;
          u.player_menu_id = pick->id;
          u.player_menu_name = pick->name;
          u.player_menu_kick = pick->kick;
          if (!only_kick(can)) u.player_menu = true;
          else {   // only Kick: straight to its question
            u.asking = true; u.ask_yes = false;
            u.ask_kick = pick->id; u.ask_name = pick->name; u.ask_kind = pick->kick;
          }
          sound(kSoundSelect);
        } else if (pick && pick->invited) {
          note(pick->name + " has your invitation.", false);
          sound(kSoundError);
        } else if (pick && !pick->me) {
          note(pick->guest || pick->group == my_group ? pick->name + " is in your group or another PC's." :
               "Only the lobby's owner, or the owner of their room, can send a player out.", true);
          sound(kSoundError);
        }
      } else if (u.area == 1 && rooms) {
        const LobbyView::Room& r = v.rooms[(size_t)u.room];
        if (r.mine) {
          u.room_seen = -2;
          if (r.match >= 0) LobbyTourUi::kept.back = true;
          if (env_.lobby.enter_select) env_.lobby.enter_select();
          sound(kSoundSelect);
          return Outcome::Play;
        }
        if (r.match >= 0) {   // a tournament's: the doors, for its two players
          if (v.tour && v.tour->b && r.match < (int)v.tour->b->all.size() && tour_mine(v, v.tour->b->all[(size_t)r.match])) tour_go(r.match);
          else { note("Only its two players go in. Y watches it.", false); sound(kSoundError); }
          return Outcome::None;
        }
        const bool joinable = r.phase == 2 ? r.players < r.ports : r.open;
        int free_port = -1, free_ports = 0;
        for (size_t k = 0; k < r.port_kinds.size(); ++k)
          if (r.port_kinds[k] == 0) { if (free_port < 0) free_port = (int)k; ++free_ports; }
        // This PC's players who need a port there (its player and each guest): with guests, everyone picks on the
        // port picker, as when making a room (the user, 2026-12-20).
        const int locals = (int)local_pickers(v, r.id).size();
        // With no port for them, or not one for each of a group: the line (a group waits in it together).
        if (r.phase != 1 && !r.port_kinds.empty() && ports_needed(v, r.id) > free_ports) {
          u.picking = u.line_up = true;   // the doors, all taken: A gets in line
          u.pick_room = r.id;
          u.pick_port = 0;
          for (int& m : u.local_pick) m = -1;
          sound(kSoundSelect);
        } else if (!joinable) { note("That room is full.", true); sound(kSoundError); }
        else if (locals > 1 && free_ports < locals) { note("That room is full for your group.", true); sound(kSoundError); }
        else if (free_port >= 0 && r.phase != 1) {
          // Which port: the picker (its first free port under the cursor; each guest's cursor there too).
          u.picking = true;
          u.line_up = false;
          u.pick_room = r.id;
          u.pick_port = free_port;
          for (int i = 2; i <= 4; ++i) u.pick_cursor[i] = free_port;
          for (int& m : u.local_pick) m = -1;
          sound(kSoundSelect);
        } else go(r.id, false);
      }
    }
    if (in.y && u.area == 1 && rooms) {
      // Spectate (the user, 2026-12-20): into the room without a port; its select leaves for each match it plays
      // and comes back after (lobby_watch.h). A free port there can still be taken on the select.
      const LobbyView::Room& r = v.rooms[(size_t)u.room];
      if (r.mine) { note("You're in that room. Sit out on the select to watch its matches.", true); sound(kSoundError); }
      else if (!r.spectators) { note("That room has no spectators.", true); sound(kSoundError); }
      else {
        u.entering = u.entering_to_watch = true;
        u.enter_room = r.id;
        u.enter_since_room = v.my_room;
        u.enter_since = u.time;
        if (env_.lobby.join_room) env_.lobby.join_room(r.id, -2);
        note("Spectating " + r.name + ".", false);
        sound(kSoundSelect);
      }
    }
    const LobbyView::Member* on_card = u.area == 3 && u.group_col < (int)v.group.size() ? &v.group[(size_t)u.group_col] : nullptr;
    if (in.start && on_card && on_card->local >= 2 && on_card->controller >= 0 && on_card->controller < 4) open_guest(*on_card);
    else if (in.start && u.area == 3 && v.group.size() < 4 && v.group_leader) { u.invite_window = true; u.invite_pick = 0; sound(kSoundSelect); }
    if (in.y && on_card && on_card->local >= 2) { u.remove_ask = on_card->controller; u.remove_yes = false; sound(kSoundSelect); }
    else if (in.y && u.area == 3) {
      bool others = false;
      for (const LobbyView::Member& m : v.group) others |= !m.me && m.local < 0;
      if (!others) { note("Your group is you and this PC's guests.", true); sound(kSoundError); }
      else { if (env_.lobby.leave_group) env_.lobby.leave_group(); note("You left the group.", false); sound(kSoundBack); }
    }
    if (in.x) {
      if (v.settings.chat) { u.keyboard = 2; u.typing.clear(); u.key_row = 0; u.key_col = 0; sound(kSoundSelect); }
      else sound(kSoundError);
    }
    if (in.b) { u.asking = true; u.ask_yes = false; u.ask_kick.clear(); sound(kSoundBack); }
    break;
  }
  default: break;
  }
  return Outcome::None;
}

#include "lobby_tour_input.inc"

FlowKeys Menu::flow_keys(const Buttons& in) {
  FlowKeys k;
  k.up = in.up; k.down = in.down; k.left = in.left; k.right = in.right; k.a = in.a; k.b = in.b; k.x = in.x; k.y = in.y;
  k.start = in.start; k.fast = (in.pad & (kPadL | kPadR)) != 0; k.typed = in.typed; k.paste = in.paste;
  return k;
}
FlowKeys Menu::flow_keys(uint16_t p, uint16_t held) {
  FlowKeys k;
  k.up = p & kPadUp; k.down = p & kPadDown; k.left = p & kPadLeft; k.right = p & kPadRight;
  k.a = p & kPadA; k.b = p & kPadB; k.x = p & kPadX; k.y = p & kPadY; k.start = p & kPadStart;
  k.fast = (held & (kPadL | kPadR)) != 0;
  return k;
}

// The group's port picker: each of this PC's players moves their own cursor (this PC's player with the menu's
// input, a guest with its controller) and takes a port with A; B gives it back (this PC's player with none: the
// group's join is called off). The group goes in once everyone has one (the lobby's owner decides).
void Menu::update_group_join(const Buttons& in, const uint16_t press[4]) {
  LobbyUi& u = *lobby_;
  const LobbyView& v = u.view;
  auto sound = [this](int s) { if (env_.sound) env_.sound(s); };
  const int n = (int)v.join.taken.size();
  if (n == 0) return;
  // The game goes to the room's select once the lobby has this player in it (the entering wait, without its limit).
  if (v.my_room != v.join.room) {
    u.entering = true;
    u.enter_room = v.join.room;
    u.enter_since = u.time;
  } else if (in.b) {
    return;   // a member of the group already in that room: nothing to pick here
  }
  for (const LobbyView::Join::Pick& p : v.join.picks) {
    if (p.local < 0) continue;
    FlowKeys k;
    if (p.local == 0) k = flow_keys(in);
    else if (p.controller >= 0 && p.controller < 4) k = flow_keys(press[p.controller], in.ctrl[p.controller]);
    else continue;
    int& cur = u.join_cursor[p.local];
    cur = std::clamp(cur, 0, n - 1);
    if (p.port < 0) {
      auto taken = [&](int port) {
        if (v.join.taken[(size_t)port] != 0) return true;
        for (const LobbyView::Join::Pick& o : v.join.picks) if (o.id != p.id && o.port == port) return true;
        return false;
      };
      move_port(cur, 0, n, taken);
      if ((k.left || k.right) && move_port(cur, k.right ? 1 : -1, n, taken)) sound(kSoundMove);
    }
    if (k.a) {
      bool taken = v.join.taken[(size_t)cur] != 0;
      for (const LobbyView::Join::Pick& o : v.join.picks) taken |= o.id != p.id && o.port == cur;
      if (taken) sound(kSoundError);
      else { if (env_.lobby.group_port) env_.lobby.group_port(p.local, cur); sound(kSoundSelect); }
    }
    if (k.b) {
      if (p.port >= 0) { if (env_.lobby.group_port) env_.lobby.group_port(p.local, -1); sound(kSoundBack); }
      else if (p.local == 0) {
        if (env_.lobby.group_cancel) env_.lobby.group_cancel();
        u.entering = false;
        sound(kSoundBack);
      }
    }
  }
}

// ---- the New room window, its preset editor and an own preset's Edit or Delete (the draft goes to the port picker)
void Menu::save_preset(int at, const std::string& name, const NewRoomView& rules) {
  LobbyUi& u = *lobby_;
  auto sound = [this](int s) { if (env_.sound) env_.sound(s); };
  auto note = [&](const std::string& t, bool bad) { u.note = t; u.note_until = u.time + 3.0; u.note_bad = bad; };
  presets::Store& s = u.preset_store;
  if (at < 0 && (int)s.list.size() >= presets::kMax) { note("You have " + std::to_string(presets::kMax) + " presets. Delete one first.", true); sound(kSoundError); return; }
  presets::Preset p;
  p.name = presets::free_name(s, name, at);
  p.rules = rules;
  p.rules.name.clear();
  if (at < 0) s.list.push_back(p);
  else {
    if (s.last == s.list[(size_t)at].name) s.last = p.name;
    s.list[(size_t)at] = p;
  }
  if (env_.lobby.save_presets) env_.lobby.save_presets(s);
  u.preset_cur = preset_row_of(s, p.name);
  u.preset_t = 0;
  note("Preset " + p.name + " saved.", false);
}

void Menu::update_new_room(const Buttons& in) {
  LobbyUi& u = *lobby_;
  auto sound = [this](int s) { if (env_.sound) env_.sound(s); };
  auto note = [&](const std::string& t, bool bad) { u.note = t; u.note_until = u.time + 3.0; u.note_bad = bad; };
  NewRoomView& d = u.preset_edit ? u.preset_draft : u.room_draft;
  if (u.room_stages) {   // the Random stages list: A switches the stage under the cursor, B back to the rows
    constexpr int cols = 2, count = 29;
    int& cur = u.room_stage_cur;
    if (in.up) { cur = (cur - cols + count + 1) % (count + 1); sound(kSoundMove); }
    if (in.down) { cur = (cur + cols) % (count + 1); sound(kSoundMove); }
    if (in.left || in.right) { cur ^= 1; sound(kSoundMove); }
    cur = std::clamp(cur, 0, count - 1);
    if (in.a) { rss_toggle(d, kRssStages[cur].id); sound(kSoundSelect); }
    if (in.b) { u.room_stages = false; sound(kSoundBack); }
    return;
  }
  const std::vector<PresetRow> list = preset_rows(u.preset_store);
  u.preset_cur = std::clamp(u.preset_cur, 1, (int)list.size() - 1);
  const PresetRow at = list[(size_t)u.preset_cur];
  auto edit = [&](int own, const std::string& name, const NewRoomView& rules) {
    u.preset_edit = true;
    u.preset_at = own;
    u.preset_row = 0;
    u.preset_draft = rules;
    u.preset_draft.name = name;
    sound(kSoundSelect);
  };
  auto new_preset = [&](const std::string& name, const NewRoomView& rules) {
    if ((int)u.preset_store.list.size() >= presets::kMax) { note("You have " + std::to_string(presets::kMax) + " presets. Delete one first.", true); sound(kSoundError); }
    else edit(-1, presets::free_name(u.preset_store, name), rules);
  };
  auto turn = [&](int tab) { if (u.room_tab != tab && u.room_tab_t >= 10) { u.room_tab = tab; u.room_tab_t = 0; sound(kSoundMove); } };
  auto to_ports = [&] {   // which port next (each guest's cursor too)
    u.room_rules = false;
    u.picking = true; u.pick_room = -1; u.pick_port = 0; u.line_up = false;
    for (int i = 2; i <= 4; ++i) u.pick_cursor[i] = 0;
    for (int& m : u.local_pick) m = -1;
    sound(kSoundSelect);
  };
  auto use = [&] {
    presets::apply(u.room_draft, at.preset->rules);
    if (u.preset_store.last != at.preset->name) {
      u.preset_store.last = at.preset->name;
      if (env_.lobby.save_presets) env_.lobby.save_presets(u.preset_store);
    }
  };
  if (u.asking) {   // delete this preset?
    if (in.left || in.right || in.up || in.down) { u.ask_yes = !u.ask_yes; sound(kSoundMove); }
    if (in.a || in.b) {
      u.asking = false;
      sound(kSoundBack);
      if (in.a && !in.b && u.ask_yes && at.own >= 0) {
        presets::Store& s = u.preset_store;
        const std::string name = at.preset->name;
        if (s.last == name) s.last.clear();
        s.list.erase(s.list.begin() + at.own);
        if (env_.lobby.save_presets) env_.lobby.save_presets(s);
        u.preset_t = 0;
        note("Preset " + name + " deleted.", false);
      }
    }
    return;
  }
  if (u.preset_menu) {
    if (in.up || in.down) { u.preset_menu_row ^= 1; sound(kSoundMove); }
    if (in.b || at.own < 0) { u.preset_menu = false; sound(kSoundBack); }
    else if (in.a) {
      u.preset_menu = false;
      if (u.preset_menu_row == 0) edit(at.own, at.preset->name, at.preset->rules);
      else { u.asking = true; u.ask_yes = false; u.ask_kick.clear(); sound(kSoundSelect); }
    }
    return;
  }
  if (!u.preset_edit) {
    if (in.l) { turn(LobbyUi::TabPresets); return; }
    if (in.r) { turn(LobbyUi::TabRules); return; }
  }
  if (!u.preset_edit && u.room_tab == LobbyUi::TabPresets) {
    if (in.up || in.down) {
      const int n = (int)list.size(), step = in.down ? 1 : n - 1;
      do u.preset_cur = (u.preset_cur + step) % n; while (list[(size_t)u.preset_cur].heading);
      u.preset_t = 0;
      sound(kSoundMove);
    } else if (in.b) { u.room_rules = false; sound(kSoundBack); }
    else if (at.add) { if (in.a || in.start) new_preset("My preset", NewRoomView()); }
    else if (in.a || in.start) { use(); to_ports(); }
    else if (in.x) { use(); u.room_rules_row = 0; turn(LobbyUi::TabRules); }
    else if (in.y && at.own >= 0) { u.preset_menu = true; u.preset_menu_row = 0; sound(kSoundSelect); }
    else if (in.y) new_preset(at.preset->name, at.preset->rules);
    return;
  }
  // The rows of rules: the Rules tab's, or the editor's (which has no Save as a preset).
  int& row = u.preset_edit ? u.preset_row : u.room_rules_row;
  auto move = [&](int step) { do row = (row + step + kNewRoomRows) % kNewRoomRows; while (u.preset_edit && row == NrSave); sound(kSoundMove); };
  if (in.up) move(-1);
  if (in.down) move(1);
  if (const int step = in.right ? 1 : in.left ? -1 : 0; step != 0 && new_room_steps(row)) { new_room_change(d, row, step); sound(kSoundMove); }
  if (in.b) {
    if (u.preset_edit) u.preset_edit = false; else u.room_rules = false;
    sound(kSoundBack);
  } else if (in.start || (in.a && row == NrNext)) {
    if (u.preset_edit) { u.preset_edit = false; save_preset(u.preset_at, d.name, d); sound(kSoundSelect); }
    else to_ports();
  } else if (in.a && (row == NrName || row == NrSave)) {   // the keyboard
    u.keyboard = u.preset_edit ? 5 : row == NrName ? 4 : 6;
    u.typing = row == NrName ? d.name : std::string();
    u.key_row = 0; u.key_col = 0;
    sound(kSoundSelect);
  } else if (in.a && row == NrRandomStages) { u.room_stages = true; u.room_stage_cur = 0; sound(kSoundSelect); }
  else if (in.a) move(1);
}

// The first page's Settings: three rows, two of which open a window; Buttons asks for new ones on its own row.
void Menu::update_practice(const Buttons& in, bool practise, int ticks) {
  LobbyUi& u = *lobby_;
  practice::Settings& s = u.prac;
  auto sound = [this](int k) { if (env_.sound) env_.sound(k); };
  auto note = [&](const std::string& t, bool bad) { u.note = t; u.note_until = u.time + 3.0; u.note_bad = bad; };
  auto save = [&] { if (env_.lobby.save_practice) env_.lobby.save_practice(s); };
  const std::vector<EventRow>& list = event_rows();
  if (u.prac_listen.on) {
    for (int i = 0; i < ticks && u.prac_listen.on; ++i) {
      const uint16_t had = u.prac_listen.got;
      const practice::Listen::Result r = u.prac_listen.step(in.pad);
      if (u.prac_listen.got != had) sound(kSoundMove);
      if (r == practice::Listen::Done) {
        s.buttons = u.prac_listen.got;
        u.prac_combo = practice::Combo();
        save();
        note(s.buttons == kPadL || s.buttons == kPadR ? std::string("Shielding answers calls too.") : practice::buttons_name(s.buttons) + " opens practice.", false);
        sound(kSoundSelect);
      } else if (r != practice::Listen::Waiting) {
        note(r == practice::Listen::Nothing ? "Nothing pressed." : "Use Z, L or R in it.", r != practice::Listen::Nothing);
        sound(kSoundError);
      }
    }
    return;
  }
  switch (u.prac_window) {
  case LobbyUi::Events: {
    const int n = (int)list.size();
    int& cur = u.prac_event;
    if (in.up || in.down) {
      do cur = (cur + (in.down ? 1 : n - 1)) % n; while (list[(size_t)cur].heading);
      sound(kSoundMove);
    } else if (in.left || in.right || in.l || in.r) {   // the next group's first event
      const int step = in.right || in.r ? 1 : -1;
      std::vector<int> first;
      for (int i = 1; i < n; ++i) if (list[(size_t)i - 1].heading) first.push_back(i);
      int at = -1;
      for (int i : first) if (i <= cur) ++at;
      at = at < 0 && step < 0 ? (int)first.size() - 1 : (at + step + (int)first.size()) % (int)first.size();
      cur = first[(size_t)at];
      sound(kSoundMove);
    }
    if (in.a) { s.event = list[(size_t)cur].event; save(); u.prac_window = LobbyUi::NoWindow; sound(kSoundSelect); }
    else if (in.b) { u.prac_window = LobbyUi::NoWindow; sound(kSoundBack); }
    return;
  }
  case LobbyUi::Opponent: {
    int& cur = u.prac_opponent;
    if (in.up || in.down) { cur = (cur + (in.down ? 1 : 2)) % 3; sound(kSoundMove); }
    if (in.b) { u.prac_window = LobbyUi::NoWindow; sound(kSoundBack); }
    else if (in.a && cur == 2) {
      u.prac_window = LobbyUi::Character;
      u.prac_pick = s.set;
      u.prac_grid = 18;
      for (int i = 0; i < kGridCells; ++i) if (kGrid[i] == s.set.character) u.prac_grid = i;
      sound(kSoundSelect);
    } else if (in.a) { s.opponent = (practice::Opponent)cur; save(); u.prac_window = LobbyUi::NoWindow; sound(kSoundSelect); }
    return;
  }
  case LobbyUi::Character: {
    practice::Fighter& d = u.prac_pick;
    if (move_grid(u.prac_grid, in.up, in.down, in.left, in.right)) {
      const int ch = std::max(-1, kGrid[u.prac_grid]);
      if (ch != d.character) d = {ch, 0, {}};
      sound(kSoundMove);
    }
    if ((in.x || in.y) && d.character >= 0) {
      const int n = costumes(d.character);
      d.costume = (d.costume + (in.y ? 1 : n - 1)) % n;
      sound(kSoundMove);
    }
    if (in.b) { u.prac_window = LobbyUi::Opponent; sound(kSoundBack); }   // the old one stays
    else if (in.a || in.start) {
      if (d.character < 0) { s.opponent = practice::Opponent::Choose; u.prac_opponent = 0; }
      else { s.set = d; s.opponent = practice::Opponent::Set; }
      save();
      u.prac_window = LobbyUi::Opponent;
      sound(kSoundSelect);
    }
    return;
  }
  default: break;
  }
  if (practise) { note("Practice opens once you are in a lobby.", false); sound(kSoundError); return; }
  if (in.up || in.down) { u.prac_row = (u.prac_row + (in.down ? 1 : 3)) % 4; sound(kSoundMove); }
  if (u.prac_row == 3 && (in.left || in.right || in.a)) {   // Other skins: in place, as Create's rows
    u.other_skins = !u.other_skins;
    settings_.other_skins = u.other_skins ? 1 : 0;
    if (env_.save) env_.save();
    sound(in.a ? kSoundSelect : kSoundMove);
    return;
  }
  if (in.b || in.start) { u.screen = LobbyUi::Main; u.main_row = 2; sound(kSoundBack); }
  else if (in.a) {
    if (u.prac_row == 0) { u.prac_listen.start(); u.note.clear(); }
    else if (u.prac_row == 1) {
      u.prac_window = LobbyUi::Events;
      u.prac_event = 0;
      for (int i = 0; i < (int)list.size(); ++i) if (!list[(size_t)i].heading && list[(size_t)i].event == s.event) u.prac_event = i;
    } else { u.prac_window = LobbyUi::Opponent; u.prac_opponent = (int)s.opponent; }
    sound(kSoundSelect);
  }
}

// The profile window and its steps (ProfileFlow).
void Menu::update_profile_flow(const FlowKeys& k, int main_ctrl, const bool guest_ctrl[4]) {
  LobbyUi& u = *lobby_;
  ProfileFlow& f = u.flow;
  auto sound = [this](int s) { if (env_.sound) env_.sound(s); };
  auto note = [&](const std::string& s, bool bad) { u.note = s; u.note_until = u.time + 3.0; u.note_bad = bad; };
  auto save_store = [&] { if (env_.lobby.save_profiles) env_.lobby.save_profiles(u.store); };
  const int ctrl = f.controller >= 0 ? f.controller : main_ctrl;
  std::vector<LobbyProfile>& list = u.store.list;
  auto valid = [&](int i) { return i >= 0 && i < (int)list.size(); };
  if (!valid(f.current)) f.current = -1;
  // Another controller of this PC playing as profile i: its number, else -1.
  auto used_by = [&](int i) {
    for (int o = 0; o < 4; ++o)
      if (o != ctrl && u.store.last[o] == i && (o == main_ctrl || guest_ctrl[o])) return o;
    return -1;
  };
  auto apply = [&](int i) {
    if (!valid(i)) return false;
    const bool open = u.view.state == LobbyView::Open;
    if (f.new_guest && !open) {   // the first page: kept here until a lobby opens
      u.home_guests.push_back(f.controller);
      f.new_guest = false;
      f.local = (int)u.home_guests.size() + 1;
    } else if (f.new_guest) {
      const int n = env_.lobby.add_guest ? env_.lobby.add_guest(f.controller, list[(size_t)i]) : 0;
      if (!n) { note("No room for another guest.", true); return false; }
      f.new_guest = false;
      f.local = n;
      if (std::find(u.home_guests.begin(), u.home_guests.end(), f.controller) == u.home_guests.end()) u.home_guests.push_back(f.controller);
    } else if (open && env_.lobby.set_card) {
      env_.lobby.set_card(f.local, list[(size_t)i]);
    }
    u.store.last[ctrl] = i;
    f.current = i;
    save_store();
    return true;
  };
  // The draft's rumble on or off; turned on, its controller says so, as on Melee's Rumble screen.
  auto turn_rumble = [&] {
    f.draft.rumble = !f.draft.rumble;
    f.rumble_tk = u.anim.tk;
    if (f.draft.rumble && env_.lobby.buzz) env_.lobby.buzz(ctrl);
  };
  // The Tag step: the save's tags as they are now, the cursor on the draft's (one the save hasn't: No tag).
  auto open_tag = [&] {
    f.tags = env_.lobby.tags ? env_.lobby.tags() : std::vector<std::string>();
    const auto at = std::find(f.tags.begin(), f.tags.end(), f.draft.tag);
    f.tag_row = f.draft.tag.empty() || at == f.tags.end() ? 0 : 1 + (int)(at - f.tags.begin());
    f.stage = ProfileFlow::Tag;
  };
  // Name entry's letters, for the profile's name and for a tag: 1 done, -1 left with nothing typed.
  auto typing = [&](std::string& s, size_t max) {
    for (char ch : k.typed) {
      if (ch == '\b') { if (!s.empty()) s.pop_back(); }
      else if (ch != '\n') s = sanitize(s + ch, max);
    }
    if (k.paste && env_.lobby.paste) s = sanitize(s + env_.lobby.paste(), max);
    if (k.up || k.down) { move_row(k.down, kKeyRows, kKeyCols, f.key_row, f.key_col); sound(kSoundMove); }
    const int cols = f.key_row == kKeyRows ? 3 : kKeyCols;
    if (k.left) { f.key_col = (f.key_col + cols - 1) % cols; sound(kSoundMove); }
    if (k.right) { f.key_col = (f.key_col + 1) % cols; sound(kSoundMove); }
    bool next = k.start || k.typed.find('\n') != std::string::npos;
    if (k.a) {
      if (f.key_row == kKeyRows) {
        if (f.key_col == 0) s = sanitize(s + " ", max);
        else if (f.key_col == 1) { if (!s.empty()) s.pop_back(); }
        else next = true;
      } else {
        s = sanitize(s + kKeys[f.key_row][f.key_col], max);
      }
      if (!next) sound(kSoundSelect);
    }
    if (k.b) {
      sound(kSoundBack);
      if (s.empty()) return -1;
      s.pop_back();
      return 0;
    }
    return next ? 1 : 0;
  };
  auto tag_chosen = [&] {   // on to the next step, or back to the profile
    if (f.walking) {
      f.stage = ProfileFlow::Character;
      if (f.draft.character < 0) { f.char_cursor = 0; f.draft.character = kGrid[0]; f.draft.costume = 0; }
    } else {
      f.stage = ProfileFlow::Editor;
    }
    sound(kSoundSelect);
  };
  auto close = [&] {
    // A new controller leaves with its last profile (Keep), or nothing when it has none.
    if (f.new_guest && valid(f.current) && used_by(f.current) < 0) apply(f.current);
    f.stage = ProfileFlow::Closed;
  };
  std::vector<int> others;
  for (int i = 0; i < (int)list.size(); ++i) if (i != f.current) others.push_back(i);
  const int rows = 1 + (int)others.size() + 1;   // the card, the others, + New profile

  switch (f.stage) {
  case ProfileFlow::Window: {
    f.row = std::clamp(f.row, 0, rows - 1);
    if (k.up && f.row > 0) { --f.row; sound(kSoundMove); }
    if (k.down && f.row < rows - 1) { ++f.row; sound(kSoundMove); }
    // The card (left) and the list (right) sit side by side: Right from the card to the list's first row, Left back.
    if (k.right && f.row == 0 && rows > 1) { f.row = 1; sound(kSoundMove); }
    else if (k.left && f.row > 0) { f.row = 0; sound(kSoundMove); }
    if (k.b || k.start) { close(); sound(kSoundBack); break; }
    const bool on_new = f.row == rows - 1, on_card = f.row == 0;
    const int other = !on_new && !on_card ? others[(size_t)(f.row - 1)] : -1;
    auto start_new = [&] {
      if ((int)list.size() >= 32) { note("This PC keeps 32 profiles: delete one first.", true); sound(kSoundError); return; }
      f.walking = true;
      f.editing = -1;
      f.draft = LobbyProfile();
      f.key_row = f.key_col = 0;
      f.stage = ProfileFlow::Name;
      sound(kSoundSelect);
    };
    if (k.a) {
      if (on_card) {
        if (f.current < 0) start_new();
        else { f.editing = f.current; f.draft = list[(size_t)f.current]; f.edit_row = 0; f.walking = false; f.stage = ProfileFlow::Editor; sound(kSoundSelect); }
      } else if (on_new) {
        start_new();
      } else if (used_by(other) >= 0) {
        note("Controller " + std::to_string(used_by(other) + 1) + " plays as " + list[(size_t)other].name + ".", true);
        sound(kSoundError);
      } else if (apply(other)) {
        f.row = 0;
        sound(kSoundSelect);
      }
    }
    if (k.y && other >= 0) {
      if (used_by(other) >= 0) { note("That profile is in use.", true); sound(kSoundError); }
      else { f.ask_delete = other; f.ask_yes = false; f.stage = ProfileFlow::Ask; sound(kSoundSelect); }
    } else if (k.y && on_card && f.current >= 0) {
      note("Choose another profile first.", true);
      sound(kSoundError);
    }
    break;
  }
  case ProfileFlow::Ask: {
    if (k.left || k.right || k.up || k.down) { f.ask_yes = !f.ask_yes; sound(kSoundMove); }
    if (k.b) { f.stage = ProfileFlow::Window; sound(kSoundBack); break; }
    if (k.a) {
      if (f.ask_yes && valid(f.ask_delete)) {
        const int d = f.ask_delete;
        const std::string name = list[(size_t)d].name;
        list.erase(list.begin() + d);
        for (int& l : u.store.last) { if (l == d) l = -1; else if (l > d) --l; }
        if (f.current > d) --f.current;
        save_store();
        note(name + " deleted.", false);
      }
      f.stage = ProfileFlow::Window;
      f.row = 0;
      sound(kSoundBack);
    }
    break;
  }
  case ProfileFlow::Editor: {
    // Name, Tag, Character, Costume, Colour, R, G, B, Rumble, Victory song, Done.
    constexpr int kRows = 11;
    if (!f.songs_read) { f.songs_read = true; f.songs = env_.lobby.songs ? env_.lobby.songs() : std::vector<std::pair<std::string, std::string>>(); }
    if (k.up) { f.edit_row = (f.edit_row + kRows - 1) % kRows; sound(kSoundMove); }
    if (k.down) { f.edit_row = (f.edit_row + 1) % kRows; sound(kSoundMove); }
    const int step = k.left ? -1 : k.right ? 1 : 0;
    LobbyProfile& d = f.draft;
    if (step) {
      if (f.edit_row == 1) {   // No tag and the save's tags, round
        const std::vector<std::string> tags = env_.lobby.tags ? env_.lobby.tags() : std::vector<std::string>();
        const int n = (int)tags.size() + 1;
        const auto at = std::find(tags.begin(), tags.end(), d.tag);
        const int now = ((d.tag.empty() || at == tags.end() ? 0 : 1 + (int)(at - tags.begin())) + step + n) % n;
        d.tag = now ? tags[(size_t)(now - 1)] : std::string();
      } else if (f.edit_row == 3 && d.character >= 0) d.costume = own_step(d.character, d.costume, step);
      else if (f.edit_row == 4) {
        int p = d.color < 0 ? -1 : palette_of(d.color);
        p = p + step;
        if (p < -1) p = 9;
        if (p > 9) p = -1;
        d.color = p < 0 ? -1 : rgb_of(kPalette[p]);
      } else if (f.edit_row >= 5 && f.edit_row <= 7) {
        if (d.color < 0) d.color = 0x808080;
        const int shift = 16 - 8 * (f.edit_row - 5);
        int ch = (d.color >> shift) & 0xFF;
        ch = std::clamp(ch + step * (k.fast ? 32 : 5), 0, 255);
        d.color = (d.color & ~(0xFF << shift)) | (ch << shift);
      } else if (f.edit_row == 8) turn_rumble();
      else if (f.edit_row == 9) {   // None and the player's songs, round
        if (env_.lobby.songs) f.songs = env_.lobby.songs();
        const int n = (int)f.songs.size() + 1;
        int at = 0;
        for (int i = 0; i < (int)f.songs.size(); ++i) if (f.songs[(size_t)i].first == d.victory) at = i + 1;
        const int now = (at + step + n) % n;
        d.victory = now ? f.songs[(size_t)(now - 1)].first : std::string();
      }
      sound(kSoundMove);
    }
    auto save = [&] {
      if (valid(f.editing)) {
        list[(size_t)f.editing] = d;
        save_store();
        if (f.editing == f.current && !f.new_guest && u.view.state == LobbyView::Open && env_.lobby.set_card) env_.lobby.set_card(f.local, d);
      }
      f.stage = ProfileFlow::Window;
      f.row = 0;
      f.songs_read = false;
    };
    if (k.b || k.start || (k.a && f.edit_row == 10)) { save(); sound(k.b ? kSoundBack : kSoundSelect); break; }
    if (k.a) {
      if (f.edit_row == 0) { f.stage = ProfileFlow::Name; f.key_row = f.key_col = 0; sound(kSoundSelect); }
      else if (f.edit_row == 1) { open_tag(); sound(kSoundSelect); }
      else if (f.edit_row == 2) {
        f.stage = ProfileFlow::Character;
        f.char_cursor = 18;
        for (int i = 0; i < kGridCells; ++i) if (kGrid[i] == d.character) f.char_cursor = i;
        sound(kSoundSelect);
      } else if (f.edit_row == 4) { f.stage = ProfileFlow::Colour; f.colour_row = 0; sound(kSoundSelect); }   // its page: presets and the lines
      else if (f.edit_row == 8) { f.stage = ProfileFlow::Rumble; f.rumble_row = 0; sound(kSoundSelect); }
      else { ++f.edit_row; sound(kSoundMove); }
    }
    break;
  }
  case ProfileFlow::Name: {
    std::string& s = f.draft.name;
    const int done = typing(s, kProfileNameMax);
    if (done < 0) f.stage = f.walking ? ProfileFlow::Window : ProfileFlow::Editor;
    if (done <= 0) break;
    if (s.find_first_not_of(' ') == std::string::npos) { note("Type a name first.", true); sound(kSoundError); break; }
    while (!s.empty() && s.back() == ' ') s.pop_back();
    if (f.walking) open_tag();
    else f.stage = ProfileFlow::Editor;
    sound(kSoundSelect);
    break;
  }
  case ProfileFlow::Tag: {
    // No tag, the save's tags, Name Entry.
    const int n = (int)f.tags.size() + 2;
    if (k.up) { f.tag_row = (f.tag_row + n - 1) % n; sound(kSoundMove); }
    if (k.down) { f.tag_row = (f.tag_row + 1) % n; sound(kSoundMove); }
    if (k.b) { f.stage = f.walking ? ProfileFlow::Name : ProfileFlow::Editor; sound(kSoundBack); break; }
    if (!k.a && !k.start) break;
    if (f.tag_row == n - 1) {
      if (f.tags.size() >= 120) { note("Your save has 120 name tags: it's full.", true); sound(kSoundError); break; }   // (mnname.c)
      f.tag_typed.clear();
      f.key_row = f.key_col = 0;
      f.stage = ProfileFlow::TagName;
      sound(kSoundSelect);
      break;
    }
    f.draft.tag = f.tag_row ? f.tags[(size_t)(f.tag_row - 1)] : std::string();
    tag_chosen();
    break;
  }
  case ProfileFlow::TagName: {
    const int done = typing(f.tag_typed, (size_t)name_tag::kLetters);
    if (done < 0) f.stage = ProfileFlow::Tag;
    if (done <= 0) break;
    const std::string tag = name_tag::bytes(f.tag_typed);
    if (tag.empty()) { note("Type a tag first.", true); sound(kSoundError); break; }
    if (std::find(f.tags.begin(), f.tags.end(), tag) == f.tags.end() && env_.lobby.new_tag) env_.lobby.new_tag(tag);
    f.draft.tag = tag;
    tag_chosen();
    break;
  }
  case ProfileFlow::Character: {
    // The select's grid: the cursor's character is the draft's; X and Y change its costume.
    int c = f.char_cursor;
    if (k.left) { c = c % kGridCols == 0 ? c + kGridCols - 1 : c - 1; sound(kSoundMove); }
    if (k.right) { c = c % kGridCols == kGridCols - 1 ? c - kGridCols + 1 : c + 1; sound(kSoundMove); }
    if (k.up) { c = (c + 27 - kGridCols) % 27; sound(kSoundMove); }
    if (k.down) { c = (c + kGridCols) % 27; sound(kSoundMove); }
    if (c >= kGridCells) c = k.right ? 18 : k.left ? kGridCells - 1 : k.down ? kGridCols - 1 : kGridCells - 1;   // the empty cell
    if (c != f.char_cursor) {
      f.char_cursor = c;
      const int ch = kGrid[c] >= 0 ? kGrid[c] : -1;
      if (ch != f.draft.character) { f.draft.character = ch; f.draft.costume = 0; }
    }
    LobbyProfile& d = f.draft;
    if ((k.x || k.y) && d.character >= 0) {   // through the ones the player added too, as on the select
      d.costume = own_step(d.character, d.costume, k.y ? 1 : -1);
      sound(kSoundMove);
    }
    if (d.character < 0) d.costume = 0;
    if (k.b) { if (f.walking) open_tag(); else f.stage = ProfileFlow::Editor; sound(kSoundBack); break; }
    if (k.a || k.start) {
      if (f.walking) { f.stage = ProfileFlow::Colour; f.colour_row = 0; if (d.color < 0) d.color = rgb_of(kPalette[0]); }
      else f.stage = ProfileFlow::Editor;
      sound(kSoundSelect);
    }
    break;
  }
  case ProfileFlow::Colour: {
    // The palette (None first), then R, G, B, then Done.
    LobbyProfile& d = f.draft;
    constexpr int kRows = 5;
    if (k.up) { f.colour_row = (f.colour_row + kRows - 1) % kRows; sound(kSoundMove); }
    if (k.down) { f.colour_row = (f.colour_row + 1) % kRows; sound(kSoundMove); }
    const int step = k.left ? -1 : k.right ? 1 : 0;
    if (step) {
      if (f.colour_row == 0) {
        int p = d.color < 0 ? -1 : palette_of(d.color);
        p += step;
        if (p < -1) p = 9;
        if (p > 9) p = -1;
        d.color = p < 0 ? -1 : rgb_of(kPalette[p]);
      } else if (f.colour_row <= 3) {
        if (d.color < 0) d.color = 0x808080;
        const int shift = 16 - 8 * (f.colour_row - 1);
        int ch = (d.color >> shift) & 0xFF;
        ch = std::clamp(ch + step * (k.fast ? 32 : 5), 0, 255);
        d.color = (d.color & ~(0xFF << shift)) | (ch << shift);
      }
      sound(kSoundMove);
    }
    if (k.b) { f.stage = f.walking ? ProfileFlow::Character : ProfileFlow::Editor; sound(kSoundBack); break; }
    if (k.a && f.colour_row < 4) { ++f.colour_row; sound(kSoundMove); break; }
    if (k.start || (k.a && f.colour_row == 4)) {
      if (f.walking) { f.stage = ProfileFlow::Rumble; f.rumble_row = 0; }
      else f.stage = ProfileFlow::Editor;
      sound(kSoundSelect);
    }
    break;
  }
  case ProfileFlow::Rumble: {
    // On or Off, then Done (a new profile's last step: Save).
    LobbyProfile& d = f.draft;
    if (k.up || k.down) { f.rumble_row ^= 1; sound(kSoundMove); }
    if (k.b) { f.stage = f.walking ? ProfileFlow::Colour : ProfileFlow::Editor; sound(kSoundBack); break; }
    if (f.rumble_row == 0 && (k.left || k.right || k.a) && !k.start) { turn_rumble(); sound(kSoundMove); break; }
    if (k.start || (k.a && f.rumble_row == 1)) {
      if (f.walking) {
        list.push_back(d);
        const int i = (int)list.size() - 1;
        save_store();
        f.walking = false;
        if (apply(i)) {
          note("Profile " + d.name + " saved.", false);
          f.stage = ProfileFlow::Closed;
        } else {
          f.stage = ProfileFlow::Window;
        }
      } else {
        f.stage = ProfileFlow::Editor;
      }
      sound(kSoundSelect);
    }
    break;
  }
  default: f.stage = ProfileFlow::Closed; break;
  }
}

// ---------------------------------------------------------------- the screens' motion
namespace {
constexpr int kClash = 120;        // a room's clash, every two seconds
constexpr int kResult = 242;       // a match's result, in frames from the last clash
constexpr float LX0 = 54, LX1 = 399, RX0 = 406, RX1 = 586;   // the page's two columns
const Col kW(1, 1, 1), kGreen(70 / 255.0f, 220 / 255.0f, 70 / 255.0f), kGreyC(170 / 255.0f, 170 / 255.0f, 170 / 255.0f), kGoldC(1, 203 / 255.0f, 75 / 255.0f),
    kDim(0.5f, 0.5f, 0.5f), kPale(0.8f, 0.8f, 0.88f), kBad(1, 0.6f, 0.52f), kPractice(0.45f, 0.82f, 1);
const Col kPort[6] = {Col(1, 0.25f, 0.25f), Col(0.35f, 0.65f, 1), Col(1, 0.8f, 0.1f), Col(0.27f, 0.86f, 0.4f), Col(1, 0.55f, 0.2f), Col(0.72f, 0.48f, 1)};
const char* const kPalName[10] = {"Red", "Blue", "Yellow", "Green", "Teal", "Purple", "Orange", "Pink", "White", "Grey"};
Col col_of(int rgb) { return Col((float)((rgb >> 16) & 255) / 255, (float)((rgb >> 8) & 255) / 255, (float)(rgb & 255) / 255); }
Col member_col(int rgb) { return rgb < 0 ? Col(0.42f, 0.42f, 0.48f) : col_of(rgb); }
// A colour as text: lightened until it can be read on the dark page.
Col readable(const Col& c) {
  const float most = std::max({c.r, c.g, c.b});
  if (most >= 0.63f) return c;
  if (most <= 0.02f) return Col(0.63f, 0.63f, 0.63f);
  return Col(c.r * 0.63f / most, c.g * 0.63f / most, c.b * 0.63f / most);
}
// The face models' frame: gm_80168B34's index (no Sheik of its own: Zelda's), and 30 more a costume.
int face_frame(int ch, int costume) { return ch < 0 ? 0 : (ch <= 18 ? ch : ch - 1) + 30 * (costume > 0 && costume < costumes(ch) ? costume : 0); }

// The windows over the page. Those opened from another keep it open behind (its opening isn't played again).
enum Window { WNone = 0, WMusic, WRoom, WPreset, WPresetMenu, WStages, WInvite, WPlayer, WInvited, WProfile, WEdit, WTag, WChars, WColour, WRumble, WConnect,
              WEvents, WOpponent, WOpponentChar, WMine, WAnswer,
              WTour, WTourPhillip, WTourChars, WTourEntrant, WTourCalled, WTourPlaces, WTourMatch };   // LobbyTourUi::Win's order
int window_family(int w) { return w >= WRoom && w <= WStages ? 1 : w >= WProfile && w <= WRumble ? 2 : w == WOpponent || w == WOpponentChar ? 3 : w >= WTour && w <= WTourEntrant ? 4 : 0; }
int window_depth(int w) { return w == WTourChars ? 2 : w == WTourPhillip ? 1 : w == WStages ? 2 : w == WPreset || w == WPresetMenu || w == WEdit || w == WOpponentChar ? 1 : w == WTag || w == WChars || w == WColour || w == WRumble ? 2 : 0; }

int window_of(const LobbyUi& u) {
  if (u.screen == LobbyUi::InLobby && u.connect) return WConnect;
  switch (u.flow.stage) {
    case ProfileFlow::Window: case ProfileFlow::Ask: return WProfile;
    case ProfileFlow::Editor: return WEdit;
    case ProfileFlow::Tag: return WTag;
    case ProfileFlow::Character: return WChars;
    case ProfileFlow::Colour: return WColour;
    case ProfileFlow::Rumble: return WRumble;
    default: break;
  }
  if (!u.tour.windows.empty() && (u.screen == LobbyUi::Create || (u.screen == LobbyUi::InLobby && u.view.invites.empty()))) return WTour + u.tour.win() - LobbyTourUi::Setup;
  if (u.screen == LobbyUi::Create) return u.music_list ? WMusic : WNone;
  if (u.screen == LobbyUi::Home) return u.home_win == LobbyUi::Mine ? WMine : u.home_win == LobbyUi::Answer ? WAnswer : WNone;
  if (u.screen == LobbyUi::Practice)
    return u.prac_window == LobbyUi::Events ? WEvents : u.prac_window == LobbyUi::Opponent ? WOpponent : u.prac_window == LobbyUi::Character ? WOpponentChar : WNone;
  if (u.screen != LobbyUi::InLobby && u.screen != LobbyUi::Main) return WNone;
  if (u.room_rules) return u.room_stages ? WStages : u.preset_edit ? WPreset : u.preset_menu ? WPresetMenu : WRoom;
  if (u.invite_window) return WInvite;
  if (u.player_menu) return WPlayer;
  if (u.screen == LobbyUi::InLobby && !u.view.invites.empty() && !u.view.join.on && !u.entering) return WInvited;
  return WNone;
}
bool asking(const LobbyUi& u) { return u.asking || u.remove_ask >= 0 || u.flow.stage == ProfileFlow::Ask; }
// The group's join still has someone picking by hand (this PC's picks from the port page are left out: the lobby seats them).
bool join_shown(const LobbyUi& u) {
  if (!u.view.join.on || u.view.join.taken.empty()) return false;
  for (const LobbyView::Join::Pick& p : u.view.join.picks)
    if (p.port < 0 && !(p.local >= 0 && p.local <= 4 && u.local_pick[p.local] >= 0)) return true;
  return false;
}
int scene_of(const LobbyUi& u) {
  if (u.keyboard || u.flow.stage == ProfileFlow::Name || u.flow.stage == ProfileFlow::TagName) return LobbyAnim::Keys;
  if (u.screen == LobbyUi::Main) return LobbyAnim::Main;
  if (u.screen == LobbyUi::Create) return LobbyAnim::Create;
  if (u.screen == LobbyUi::Join) return LobbyAnim::Join;
  if (u.screen == LobbyUi::Home) return LobbyAnim::Home;
  if (u.screen == LobbyUi::Practice) return LobbyAnim::Practice;
  if (u.screen != LobbyUi::InLobby) return LobbyAnim::Keys;
  if (u.connect) return u.connect_create ? LobbyAnim::Create : u.connect_home ? LobbyAnim::Home : LobbyAnim::Join;   // it opens over the page it came from
  if (u.picking || join_shown(u) || (u.entering && u.anim.scene == LobbyAnim::Port)) return LobbyAnim::Port;
  if (u.view.tour && u.view.state == LobbyView::Open) {
    if (u.tour.door >= 0) return LobbyAnim::Port;
    if (u.tour.page == LobbyTourUi::Entrants) return LobbyAnim::Entrants;
    if (u.tour.page > LobbyTourUi::Entrants && u.view.tour->b) return u.tour.page == LobbyTourUi::Champion ? LobbyAnim::Champion : LobbyAnim::Bracket;
  }
  return LobbyAnim::Lobby;
}
bool page_settled(const LobbyAnim& a) { return a.page == 1 ? a.bz >= 10 && a.bz < 40 : a.page == 2 ? a.bz >= 49 && a.bz < 80 : a.bz >= 89; }

// The port page: who is on each port, and this PC's players still choosing.
struct PortPage {
  struct Door { bool taken = false; std::string name; int character = -1, costume = 0; bool mine = false; };
  struct Cursor { int port = 0; std::string name; bool me = false; };
  std::vector<Door> doors;
  std::vector<Cursor> cursors;
  std::vector<std::string> line;       // the players waiting for a port, in order
  std::vector<std::pair<int, int>> line_faces;
  std::string room, waiting_for;
  bool fresh = false;                  // a room being made
  bool several = false;                // more than one picks here: their names are on the ports they stand on
};
PortPage port_page(const LobbyUi& u) {
  PortPage p;
  const LobbyView& v = u.view;
  const bool group = join_shown(u);
  const int id = group ? v.join.room : u.picking || u.pick_room >= 0 ? u.pick_room : -1;
  const LobbyView::Room* room = nullptr;
  for (const LobbyView::Room& r : v.rooms) if (r.id == id) room = &r;
  auto sit = [&](PortPage::Door& d, const std::string& name, const LobbyView::Member* m, bool mine) {
    d.taken = true; d.name = name; d.mine = mine;
    if (m) { d.character = m->character; d.costume = m->costume; }
  };
  const int n = std::clamp(room ? (int)room->port_kinds.size() : group ? (int)v.join.taken.size() : u.room_draft.ports, 2, 6);
  p.doors.resize((size_t)n);
  p.fresh = !room && !group;
  p.room = room ? room->name : group ? v.join.room_name : u.room_draft.name.empty() ? std::string("the new room") : u.room_draft.name;
  if (room) {
    for (int i = 0; i < n; ++i) {
      if (i < (int)room->port_kinds.size() && room->port_kinds[(size_t)i] == 0) continue;
      PortPage::Door& d = p.doors[(size_t)i];
      d.taken = true;
      if (i < (int)room->seats.size() && room->seats[(size_t)i].there) {
        const LobbyView::Seat& s = room->seats[(size_t)i];
        d.name = s.name; d.character = s.character; d.costume = s.costume; d.mine = s.me;
      }
    }
    for (const LobbyView::Seat& s : room->waiting) if (s.port < 0 && !s.watching) { p.line.push_back(s.name); p.line_faces.push_back({s.character, s.costume}); }
  }
  auto by_local = [&](int local) -> const LobbyView::Member* { for (const LobbyView::Member& m : v.group) if (m.local == local) return &m; return nullptr; };
  if (group) {
    p.several = true;
    for (const LobbyView::Join::Pick& k : v.join.picks) {
      const LobbyView::Member* who = nullptr;
      for (const LobbyView::Member& m : v.group) if (m.id == k.id) who = &m;
      if (k.port >= 0 && k.port < n) sit(p.doors[(size_t)k.port], k.name, who, k.local >= 0);
      else {
        p.waiting_for += (p.waiting_for.empty() ? "" : ", ") + k.name;
        if (k.local >= 0 && k.local <= 4) p.cursors.push_back({std::clamp(u.join_cursor[k.local], 0, n - 1), k.name, k.local == 0});
      }
    }
    return p;
  }
  const std::vector<LocalPicker> locals = local_pickers(v, room ? room->id : -1, u.room_draft.ports);
  if (!room) for (const LobbyView::Member* m : beyond_ports(v, u.room_draft.ports)) { p.line.push_back(m->name); p.line_faces.push_back({m->character, m->costume}); }
  p.several = locals.size() > 1;
  for (const LocalPicker& l : locals) {
    const int took = locals.size() > 1 ? u.local_pick[l.local] : u.entering ? u.pick_port : -1;
    if (took >= 0 && took < n) sit(p.doors[(size_t)took], l.name, by_local(l.local), true);
    else if (!u.entering && !u.line_up) p.cursors.push_back({std::clamp(l.local == 0 ? u.pick_port : u.pick_cursor[l.local], 0, n - 1), l.name, l.local == 0});
  }
  return p;
}

// ---- a room's match
struct Clash { float x = 0, shake = 0; int flash = -1; };   // how far in its sides are, their shaking, the flash's frame
// Two sides clash as attacks do in the game: drawn back, in, both frozen and shaking (hitlag), then a slide back that
// friction stops.
Clash clash_at(long t) {
  const int k = (int)(t % kClash);
  constexpr float kIn = 13;
  Clash c;
  c.flash = k - 9;
  if (k < 4) c.x = -2 * smooth(0, 4, (float)k);
  else if (k < 9) c.x = -2 + (kIn + 2) * std::pow((float)(k - 4) / 5, 1.7f);
  else if (k < 14) { c.x = kIn; c.shake = (k & 1 ? 1.0f : -1.0f) * 1.2f * (1 - (float)(k - 9) / 7); }
  else if (k < 38) { const float u = 1 - (float)(k - 14) / 24; c.x = kIn * u * u * u; }
  return c;
}
bool same_seats(const std::vector<LobbyView::Seat>& a, const std::vector<LobbyView::Seat>& b) {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); ++i)
    if (a[i].there != b[i].there || a[i].id != b[i].id || a[i].name != b[i].name || a[i].character != b[i].character || a[i].costume != b[i].costume ||
        a[i].team != b[i].team || a[i].color != b[i].color)
      return false;
  return true;
}
// The seats a room shows: its match's while it plays, else its ports. Teams stand together, the first port's on the left.
std::vector<LobbyView::Seat> room_seats(const LobbyView::Room& r) {
  std::vector<LobbyView::Seat> s = r.phase == 2 && !r.playing.empty() ? r.playing : r.seats;
  if (r.teams && r.phase == 2 && !s.empty()) {
    const int first = s.front().team;
    std::stable_sort(s.begin(), s.end(), [&](const LobbyView::Seat& a, const LobbyView::Seat& b) { return (a.team == first) > (b.team == first); });
  }
  return s;
}
// How many of them stand on the left.
int left_of(const std::vector<LobbyView::Seat>& s, bool teams) {
  int n = 0;
  if (teams) for (const LobbyView::Seat& x : s) n += x.there && !s.empty() && x.team == s.front().team;
  return teams && n > 0 && n < (int)s.size() ? n : ((int)s.size() + 1) / 2;
}
// The part of a room left for its players (the waiting line keeps 66 pixels at the left), and in it the result's places:
// `d` the inner portraits' distance from the middle, `gap` between partners, `word` Victory's size.
constexpr float kLine = 66;
struct Space { float centre = 0, d = 0, gap = 0, word = 0; };
Space space_of(bool line, int most_a_side) {
  const float x0 = LX0 + 9, x1 = LX1 - 9, h = (float)std::max(1, most_a_side), a = line ? x0 + 9 + kLine + 3 : x0 + 6, b = x1 - 6, mid = (x0 + x1) / 2 + 8;
  const float half = (b - a) / 2, need = 75 + (h - 1) * 46 + 21;
  Space s;
  s.centre = line ? std::max(mid, a + 57 + (h - 1) * 46) : mid;
  const float w = std::min(s.centre - a, b - s.centre);
  (void)half;
  s.gap = h > 1 && need > w ? 43.0f : 46.0f;
  s.d = std::min(75.0f, w - 21 - (h - 1) * s.gap);
  s.word = std::min(0.345f, (s.d - 23) * 2 / 285);
  return s;
}
float base_of(const LobbyAnim::Room& a) { return 23 + 11 * smooth(0, 1, std::max(0.0f, a.playing)); }

void tick_room(LobbyAnim& an, LobbyAnim::Room& a, const LobbyView::Room& r, int index) {
  const std::vector<LobbyView::Seat> now = room_seats(r);
  const bool play = r.phase == 2 && !r.over;
  if (!a.known) {   // first seen: as it is
    a.known = true;
    a.shown = a.next = now;
    a.shown_play = a.next_play = a.armed = play;
    a.playing = play ? 1.0f : 0.0f;
    a.was_over = r.over;
  }
  if (play) { a.match = now; a.was_over = false; }
  // The match just ended, and who won it is known: its result, on the next clash.
  if (r.over && !a.was_over) {
    a.was_over = true;
    bool any = false;
    for (const LobbyView::Seat& s : a.match) any |= !s.id.empty() && std::find(r.winners.begin(), r.winners.end(), s.id) != r.winners.end();
    if (any && a.shown_play && a.change >= 1 && same_seats(a.shown, a.match)) { a.winners = r.winners; a.pending = true; }
  }
  const int beat = (int)((an.tk + index * (kClash / 2)) % kClash);
  if (a.pending && a.armed && beat == 9) {
    a.pending = false;
    a.result = 0;
    a.won.clear();
    for (const LobbyView::Seat& s : a.shown) a.won.push_back(!s.id.empty() && std::find(a.winners.begin(), a.winners.end(), s.id) != a.winners.end());
  } else if (a.result >= 0 && ++a.result >= kResult) {
    a.result = -1;
  }
  const bool hold = a.pending || (a.result >= 0 && a.result < 198);   // the match's seats stay until its result has been seen
  // The seats, faded over when they change.
  if (a.change < 1) {
    a.change = std::min(1.0f, a.change + 1.0f / 26);
    if (a.change >= 1) { a.shown = a.next; a.won.clear(); }
  } else if (!hold && !same_seats(a.shown, now)) {
    a.next = now;
    a.change = 0;
  }
  a.shown_play = hold || play;
  const float to = (a.pending || (a.result >= 0 && a.result < 206) || play) ? 1.0f : 0.0f;
  a.playing += std::clamp(to - a.playing, -1.0f / 20, 1.0f / 20);
  // Its clashes begin and stop only while they rest.
  if (a.result >= 0) a.armed = false;
  else if (beat >= 40 || beat == 0) a.armed = a.pending || play;
  // Its word, one faded into the next.
  std::string label;
  if (a.result > 24 && a.result < 206) {
    int n = 0;
    for (size_t i = 0; i < a.shown.size() && i < a.won.size(); ++i) if (a.won[i]) { label += (n++ ? " & " : "") + a.shown[i].name; }
    label += n > 1 ? " win" : " wins";
  } else label = a.shown_play || a.result >= 0 ? "Playing" : r.phase == 1 ? "Stage select" : "Waiting";
  if (a.result >= 206 && !play) label = r.phase == 1 ? "Stage select" : "Waiting";
  if (a.label.empty()) { a.label = label; a.label_t = 1; }
  else if (a.label != label) { a.old_label = a.label; a.label = label; a.label_t = 0; }
  else a.label_t = std::min(1.0f, a.label_t + 1.0f / 18);
  // Its middle: moved over for the line of players waiting (not while a result has the whole box).
  if (!hold && !(a.result >= 0 && a.result < 212)) {   // (while a result shows, the line stays who it was)
    a.line.clear();
    for (const LobbyView::Seat& s : r.waiting) if (!s.watching && (s.port < 0 || r.phase == 2)) a.line.push_back(s);
  }
  const bool line = !a.line.empty();
  const std::vector<LobbyView::Seat>& s = a.change < 0.5f ? a.shown : a.change < 1 ? a.next : a.shown;
  const int left = left_of(s, r.teams);
  const float centre = space_of(line && !(a.result >= 0 && a.result < 212), std::max(left, (int)s.size() - left)).centre;
  a.centre = a.centre < 0 || std::fabs(centre - a.centre) < 0.3f ? centre : a.centre + (centre - a.centre) * 0.15f;
}

void tick_door(LobbyAnim::Door& d, bool taken, bool closed) {
  // GmTou4p model 12: open 0-30; a player taking it 50-59, standing by 60-70 looped; Out 110-130.
  static const int kSpan[4][2] = {{0, 30}, {50, 59}, {60, 70}, {110, 130}};
  if ((d.state == 1 || d.state == 2) && !taken) { d.state = 0; d.f = 30; }   // given back
  d.f = std::max(d.f, kSpan[d.state][0]);
  if (d.f < kSpan[d.state][1]) ++d.f;
  else if (d.state == 0 && closed) d.state = 3;
  else if (d.state == 0 && taken) d.state = 1;
  else if (d.state == 1) d.state = 2;
  else if (d.state == 2) d.f = 60;
  if (d.state == 0 && taken && d.f >= 22) d.state = 1;
}

void tick_lobby(LobbyUi& u) {
  LobbyAnim& a = u.anim;
  ++a.tk;
  const int scene = scene_of(u);
  if (scene != a.scene) {
    const bool first = a.scene == LobbyAnim::None;
    a.scene = scene;
    a.page = scene == LobbyAnim::Main || scene == LobbyAnim::Create || scene == LobbyAnim::Practice ? 1 : scene == LobbyAnim::Port || scene == LobbyAnim::Bracket || scene == LobbyAnim::Champion ? 3 : 2;
    if (first) a.bz = 0;
    a.t = a.header = a.tab = a.win = a.tray = a.title = 0;
    a.pulse = 10;
    for (LobbyAnim::Door& d : a.door) d = LobbyAnim::Door();
  }
  // The frame (fn_80191154): each page's own shape, looped while it is on, and the way between them.
  static const int kLo[4] = {0, 10, 50, 90}, kHi[4] = {0, 39, 78, 119};
  const int p = a.page, cur = a.bz < 45 ? 1 : a.bz < 80 ? 2 : 3;
  int& b = a.bz;
  if (cur == p || (p == 1 && b <= 39)) {
    if (b < kLo[p]) ++b;
    else if (b > kHi[p]) b = b > kHi[p] + 1 ? b - 1 : kLo[p];
    else b = b >= kHi[p] ? kLo[p] : b + 1;
  } else if (cur < p) {
    if (cur == 1 && b < 40) b = p == 3 ? 80 : 40;
    else if (cur == 2 && p == 3 && b < 80) b = 80;
    else ++b;
  } else {
    if (cur == 3 && b >= 90) b = 89;
    else if (cur == 3 && p == 1 && b <= 80) b = 39;
    else if (cur == 2 && b >= 50) b = 49;
    else if (cur == 2 && b <= 45) b = b > 40 ? b - 1 : 39;
    else --b;
  }
  const bool settled = page_settled(a);
  const int window = settled ? window_of(u) : a.window;
  if (window != a.window) {
    const bool back = window_family(window) && window_family(window) == window_family(a.window) && window_depth(window) < window_depth(a.window);
    a.window_t = back ? 100 : 0;
    a.window = window;
    a.pulse = 10;
  } else if (settled && a.window) ++a.window_t;
  a.bg = a.bg >= 800 ? 0 : a.bg + 1;
  a.box = (a.box + 1) % 11;
  a.spin = (a.spin + 1) % 601;
  a.pulse = a.pulse >= 19 ? 10 : a.pulse + 1;
  a.ring = a.ring >= 100 ? 0 : a.ring + 1;
  a.button = a.button >= 19 ? 0 : a.button + 1;
  if (a.arrow_l) --a.arrow_l;
  if (u.room_tab_t < 100) ++u.room_tab_t;
  if (u.preset_t < 100) ++u.preset_t;
  if (a.arrow_r) --a.arrow_r;
  if (settled) {
    ++a.t; ++a.header; ++a.tab; ++a.win; ++a.title;
    if (a.page == 2 && a.tray < 5) ++a.tray;
  }
  // What the cursor is on: its pulse starts again when it moves.
  uint32_t on = 2166136261u;
  for (int v : {u.main_row, u.create_row, u.area, u.top, u.room, u.player_row, u.group_col, u.room_rules_row, u.room_tab, u.preset_cur, u.preset_row, u.preset_menu_row, u.room_stage_cur, u.music_cur, u.invite_pick,
                u.player_menu_row, u.home_area * 2 + u.home_button, u.home_row, u.home_friend, u.home_win_row, u.invite_row, u.flow.row, u.flow.edit_row, u.flow.tag_row, u.flow.colour_row, u.flow.char_cursor, u.prac_row, u.prac_event, u.prac_opponent, u.prac_grid, u.tour.set_row, u.tour.phil_row, u.tour.phil_grid,
                u.tour.on_list ? 100 + u.tour.row : u.tour.button, u.tour.who_row, u.tour.sel, u.tour.match_row, u.tour.called_row})
    on = (on ^ (uint32_t)v) * 16777619u;
  if (on != a.cursor) { a.cursor = on; a.pulse = 10; a.button = 10; }
  tick_tour(u);
  if (scene == LobbyAnim::Port && settled && u.tour.door < 0) {
    const PortPage page = port_page(u);
    const int n = (int)page.doors.size(), most = std::max(4, n);
    for (int i = 0; i < most && i < 6; ++i) tick_door(a.door[i], i < n && page.doors[(size_t)i].taken, i >= n);
  }
  // The Connecting window changes what it shows only when the icon is behind the globe.
  if (u.connect && a.window == WConnect && a.window_t > 9) {
    if (!a.connect) { a.connect = 1; a.connect_t = 0; a.connect_since = a.tk; }
    else ++a.connect_t;
    if (a.connect != u.connect && (a.connect != 1 || (a.connect_t > 0 && a.connect_t % 60 == 0))) { a.connect = u.connect; a.connect_t = 0; }
  } else if (!u.connect) a.connect = a.connect_t = 0;
  if (scene == LobbyAnim::Lobby && u.view.state == LobbyView::Open) {
    int k = 0;
    for (const LobbyView::Room& r : u.view.rooms) tick_room(a, a.rooms[r.id], r, k++);
    for (auto it = a.rooms.begin(); it != a.rooms.end();) {
      bool there = false;
      for (const LobbyView::Room& r : u.view.rooms) there |= r.id == it->first;
      it = there ? std::next(it) : a.rooms.erase(it);
    }
  } else if (scene != LobbyAnim::Lobby && u.view.state != LobbyView::Open) a.rooms.clear();
}
}  // namespace

// ---------------------------------------------------------------- drawing
// The lobby's pages, made of Tournament mode's parts (tour_kit.h; docs/lobby-tournament-look-2026-12-21.md). Positions are
// the 640x480 picture's. text: centred on its y; caps: capitals centred on it.
struct LobbyPainter {
  const Menu& m;
  Canvas& c;
  const LobbyUi& u;
  const LobbyView& v;
  const LobbyAnim& a;
  const TourKit& k;
  using Play = TourKit::Play;
  using Hints = std::vector<std::pair<std::string, std::string>>;
  LobbyPainter(const Menu& menu, Canvas& canvas)
      : m(menu), c(canvas), u(*menu.lobby_), v(menu.lobby_->view), a(menu.lobby_->anim), k(menu.tour_) {}

  mutable bool quiet = false;   // a window over the page has the header
  // The profile maker over the character select (draw_over): no page behind it; its windows end lower, the hints inside.
  bool over_select() const { return m.profile_dark_ > 0; }
  float foot() const { return over_select() ? 438.0f : 409.0f; }

  static constexpr int kTeamPort[3] = {0, 1, 3};

  // ---- words
  void text(const std::string& s, float x, float y, float sx, float sy, const Tx& o = Tx()) const { k.text(c, m.font_, s, x, y, sx, sy, o); }
  void caps(const std::string& s, float x, float y, float sx, float sy, const Tx& o = Tx()) const { k.caps(c, m.font_, s, x, y, sx, sy, o); }
  float wide(const std::string& s, float sx) const { return m.font_.width_sis(s.c_str(), sx); }
  void header(const std::string& s, const Col& col = kW) const {
    if (a.scene == LobbyAnim::Bracket || a.scene == LobbyAnim::Champion) return;   // these have a title there
    if (a.header >= 10 && !quiet) text(s, 124.5f, 58.5f, 0.8f, 0.789f, Tx().box(391).mid().fit().col(col));
  }
  // A line broken over two when it is longer than `w`.
  std::pair<std::string, std::string> two_lines(const std::string& s, float sx, float w) const {
    if (wide(s, sx) <= w) return {s, ""};
    size_t cut = s.size();
    while (cut > 0 && (s[cut - 1] != ' ' || wide(s.substr(0, cut - 1), sx) > w)) --cut;
    return cut ? std::make_pair(s.substr(0, cut - 1), s.substr(cut)) : std::make_pair(s, std::string());
  }

  // ---- characters
  void face(int ch, int costume, float x, float y, float s, const Col* tint = nullptr) const {
    if (ch < 0) { logo(x, y, 58 * s, tint ? *tint : kW); return; }
    const float f = (float)face_frame(ch, costume);
    Play p;
    p.frame(f).at(TourKit::wx(x), TourKit::wy(y), 0.2f).scale(s, s * 1.015f);
    p.joint_f = {{1, 0.0f}, {2, f}};
    if (tint) p.colour(*tint);
    k.draw(c, 2, 9, p);
  }
  // Nobody chosen: the Smash logo, the HUD's own.
  void logo(float x, float y, float w, const Col& col = kW) const { c.image(m.smash_logo_, x - w / 2, y - w * 0.4f, x + w / 2, y + w * 0.4f, 0, 0, 1, 1, col.c(), Blend::Mask); }
  Texture stock_picture(int ch, int costume) const { return m.stock_texture(ch, costume); }
  void stock(int ch, int costume, float x, float yc, float s, float alpha = 1) const { k.image(c, stock_picture(ch, costume), x, yc - s / 2, x + s, yc + s / 2, Col(1, 1, 1, alpha)); }
  void own_stock(int ch, int costume, float x, float yc, float s, float alpha = 1) const { k.image(c, m.own_picture(c, false, ch, costume), x, yc - s / 2, x + s, yc + s / 2, Col(1, 1, 1, alpha)); }
  void own_face(int ch, int costume, float x, float y, float s) const { face(ch, m.own_base(ch, costume), x, y, s); }
  // The series emblem behind a character, `w` across its box.
  void emblem(int ch, float x, float y, float w, const Col& col) const { k.emblem(c, TourKit::series_of(ch), x, y, w, w, col); }
  // The select's door portrait in a costume: the player's colour, the emblem behind, the door's line. Its right edge.
  float portrait(int ch, int costume, float x0, float y0, float h, const Col& col, bool own = false) const {   // own: this PC's player's (Menu::own_picture)
    const float w = h * 136 / 188, x1 = x0 + w + 8, y1 = y0 + h + 8;
    k.rect(c, x0 + 1, y0 + 1, x1 - 1, y1 - 1, Col(col.r * 0.42f, col.g * 0.42f, col.b * 0.42f, 0.92f));
    emblem(ch, (x0 + x1) / 2, (y0 + y1) / 2, h * 0.82f, Col(0, 0, 0, 0.4f));
    k.image(c, own ? m.own_picture(c, true, ch, costume) : m.css_portrait(c, ch, costume), x0 + 4, y0 + 4, x1 - 4, y1 - 4);
    k.line_box(c, x0, y0, x1, y1, Col(std::min(1.0f, col.r + 0.12f), std::min(1.0f, col.g + 0.12f), std::min(1.0f, col.b + 0.12f)), 5);
    return x1;
  }

  // ---- the parts
  void plate(float x, float y, float w, float s, bool on, float va = -1, float vb = -1) const { k.row(c, x, y, w, s, on ? (float)a.pulse : -1, (float)a.ring, va, vb); }
  // The selection box (GmTou2p model 6), round a rectangle: its corners as they are, its line in its own colours.
  void cursor(float x0, float y0, float x1, float y1) const {
    x0 -= 1; y0 -= 1; x1 += 1; y1 += 1;
    const float b = a.box <= 5 ? (float)a.box / 5 : 1.0f;
    if (y1 - y0 < 18) {   // a row of a list: too low for the frame's picture, whose thin lines are lost at that size
      const Col line(1 - 0.12f * b, 0.8f - 0.1f * b, 0);
      k.rect(c, x0, y0, x1, y0 + 1.5f, line); k.rect(c, x0, y1 - 1.5f, x1, y1, line);
      k.rect(c, x0, y0, x0 + 1.5f, y1, line); k.rect(c, x1 - 1.5f, y0, x1, y1, line);
      return;
    }
    k.frame(c, k.picture(2, 6, 0), x0, y0, x1, y1, std::min(12.0f, (y1 - y0) / 2), 1, Col(1 - 0.42f * b, 0.8f - 0.28f * b, 0));
  }
  void cells(float x0, float y0, float x1, float y1, int cols, int rows) const {   // ruled as the disc's name grid is
    const Col line(0.7f, 0.7f, 0.7f, 0.62f);
    const float cw = (x1 - x0) / (float)cols, ch = (y1 - y0) / (float)rows, l = 0.675f;
    for (int i = 0; i <= cols; ++i) k.rect(c, x0 + cw * (float)i - l, y0 - l, x0 + cw * (float)i + l, y1 + l, line);
    for (int j = 0; j <= rows; ++j) k.rect(c, x0 - l, y0 + ch * (float)j - l, x1 + l, y0 + ch * (float)j + l, line);
  }
  // The tray's window (GmTou2p model 4), any size, opening from its middle over nine frames; true once it is open.
  bool window(float x0, float y0, float x1, float y1, const std::string& title, const std::string& right, int t) const {
    const float open = std::min(1.0f, (float)t / 9), h = ((y1 - y0) / 2 - 8.2f) * std::max(0.02f, open) * TourKit::kPx, w = (x1 - x0) * TourKit::kPx / 2 - 0.8f;
    constexpr float K = TourKit::kKeep;
    Play p;
    p.frame(5).colour(Col(0.9f, 1.06f, 1.14f));
    p.hide = {6};
    p.joint_t = {{1, {TourKit::wx((x0 + x1) / 2), TourKit::wy((y0 + y1) / 2), 0}}, {2, {-w, -h, K}}, {3, {-w, h, K}}, {4, {w, -h, K}}, {5, {w, h, K}}};
    k.draw(c, 2, 4, p);
    if (open < 1) return false;
    text(title, x0 + 12, y0 + 12, 0.42f, 0.46f, Tx().box(x1 - x0 - 90).fit().col(Col(0.8f, 0.8f, 0.84f)));
    if (!right.empty()) text(right, x1 - 72, y0 + 12, 0.42f, 0.46f, Tx().box(60).right().col(Col(0.8f, 0.8f, 0.84f)));
    if (!title.empty()) k.rect(c, x0 + 10, y0 + 21, x1 - 10, y0 + 22.2f, Col(0.6f, 0.6f, 0.64f, 0.8f));
    return true;
  }
  // The same over the page, which dims.
  bool modal(float x0, float y0, float x1, float y1, const std::string& title, const std::string& right = "") const {
    if (!over_select()) k.rect(c, 47, 74, 593, 437, Col(0, 0, 0.03f, 0.62f * std::min(1.0f, (float)a.window_t / 6)));
    const float yc = (y0 + y1) / 2, h = ((y1 - y0) / 2 - 4) * std::min(1.0f, (float)a.window_t / 9);
    k.rect(c, x0 + 4, yc - h, x1 - 4, yc + h, Col(0.03f, 0.03f, 0.07f, 0.94f));
    return window(x0, y0, x1, y1, title, right, a.window_t);
  }
  // Hints along the bottom, in the teal bars' own frame (GmTou4p model 6), sliding in from the sides.
  void bars(const Hints& h) const {
    if (h.empty()) return;
    const float left = !over_select() ? LX0 : a.scene == LobbyAnim::Keys ? 74 : LX0 + 10, up = over_select() ? 2.0f : 0.0f;
    const float n = (float)h.size(), all = (over_select() ? 640 - 2 * left : RX1 - LX0) - 6 * (n - 1);
    std::vector<float> need;
    float sum = 0;
    for (const auto& q : h) { need.push_back(wide(q.first, 0.4f) + wide(q.second, 0.4f) + 34); sum += need.back(); }
    const float spare = std::min((all - sum) / n, 200.0f), in = std::min(1.0f, (float)a.tab / 10), away = (1 - in) * (1 - in);
    const Texture t = k.picture(4, 6, 1);
    float x0 = left + (all - sum - spare * n) / 2;
    for (size_t i = 0; i < h.size(); ++i) {
      const float w = need[i] + spare, x = x0 + ((float)i < n / 2 ? -1.0f : 1.0f) * away * 340, s = std::min(1.0f, (w - 26) / (need[i] - 16)), sx = 0.4f * s;
      x0 += w + 6;
      k.frame(c, t, x, 413 - up, x + w, 433 - up, 8, 0.875f, Col(0.2f, 0.7f, 0.9f));
      const float ka = wide(h[i].first, sx), kb = wide(h[i].second, sx), at = x + (w - ka - 18 * s - kb) / 2;
      text(h[i].first, at, 423.45f - up, sx, 0.5f);
      k.rect(c, at + ka + 5.5f * s, 422.1f - up, at + ka + 12.5f * s, 423.9f - up, kW);
      text(h[i].second, at + ka + 18 * s, 423.45f - up, sx, 0.5f);
    }
  }
  // The two long bars of Tournament's own pages.
  void tabs(const std::pair<std::string, std::string>& l, const std::pair<std::string, std::string>& r) const {
    const float f = (float)std::min(10, a.tab), dy = a.page == 2 ? -2.45f : 0, y = 429 - dy / TourKit::kPx;
    Play p;
    p.frame(f);
    p.t[1] = dy;
    p.hide_mesh = {{2, 0}, {3, 0}};
    k.draw(c, 4, 6, p);
    auto hint = [&](const std::pair<std::string, std::string>& h, float x, bool right) {
      const float ka = wide(h.first, 0.42f), kb = wide(h.second, 0.42f);
      if (h.second.empty()) return;
      if (right) x -= ka + 20 + kb;
      text(h.first, x, y, 0.42f, 0.56f);
      k.rect(c, x + ka + 6.5f, y - 0.6f, x + ka + 13.5f, y + 1.4f, kW);
      text(h.second, x + ka + 20, y, 0.42f, 0.56f);
    };
    hint(l, TourKit::px(k.joint_at(4, 6, 1, f).m[0][3]) + 144, true);
    hint(r, TourKit::px(k.joint_at(4, 6, 3, f).m[0][3]) - 150, false);
  }
  void crown(float x, float yc, float s) const {   // gold as the selection is, and pulsing with it
    const float g = std::fabs((float)(a.ring % 50) - 25) / 25;
    k.image(c, k.made.crown, x, yc - s / 2, x + s, yc + s / 2, Col(1, 0.72f + 0.12f * g, 0.12f + 0.2f * g));
  }
  void arrows(float x0, float x1, float y, bool on, bool l, bool r) const {
    const float at[2] = {x0 - 3, x1 + 3}, dir[2] = {-1, 1};
    const bool lit[2] = {l, r};
    for (int s = 0; s < 2; ++s)
      for (int i = 0; i < 5; ++i) {
        const float x = at[s] + dir[s] * ((float)i + (lit[s] ? 1.5f : 0));
        k.rect(c, x - 0.6f, y - 4.6f + (float)i, x + 0.6f, y + 4.6f - (float)i, lit[s] ? kW : on ? Col(1, 0.8f, 0.3f) : Col(0.55f, 0.48f, 0.36f));
      }
  }
  // A colour's line: Red, Green or Blue (0 to 2), `value` of 255 (-1: no colour).
  void channel(float x0, float x1, float y, float h, int which, int value) const {
    static const Col kC[3] = {Col(0.95f, 0.2f, 0.2f), Col(0.2f, 0.8f, 0.32f), Col(0.22f, 0.48f, 1)};
    k.rect(c, x0, y - h / 2, x1, y + h / 2, Col(0.04f, 0.04f, 0.07f));
    if (value < 0) return;
    const float e = x0 + 1 + (x1 - x0 - 2) * (float)value / 255, top = y - h / 2 + 1, step = (h - 2) / 4;
    static const float mul[4] = {1.15f, 1, 0.82f, 0.62f}, add[4] = {0.15f, 0.05f, 0, 0};
    for (int i = 0; i < 4; ++i)
      k.rect(c, x0 + 1, top + step * (float)i, e, top + step * (float)(i + 1), Col(kC[which].r * mul[i] + add[i], kC[which].g * mul[i] + add[i], kC[which].b * mul[i] + add[i]));
    k.rect(c, e - 1.5f, y - h / 2 - 2.5f, e + 1.5f, y + h / 2 + 2.5f, kW);
  }

  // ---- option rows in a window
  struct Row {
    std::string name, value, right;
    const char* heading = nullptr;
    bool boxed = false, arrows = false, gold = false, dim = false;
    Col right_col = kGreyC;
    float right_w = 70;
    int channel = -1, channel_value = -1;
    bool swatch = false;
    int swatch_rgb = -1;
  };
  static Row plain(const std::string& n) { Row r; r.name = n; return r; }
  static Row valued(const std::string& n, const std::string& val, bool ar) { Row r; r.name = n; r.value = val; r.boxed = true; r.arrows = ar; return r; }
  static Row noted(const std::string& n, const std::string& right, const Col& col) { Row r; r.name = n; r.right = right; r.right_col = col; return r; }
  void rows(float x0, float x1, float y, float pitch, float s, const std::vector<Row>& it, int cur, int from, int n, float value_x = 0) const {
    const float w = x1 - x0;
    for (int i = from; i < (int)it.size() && i < from + n; ++i, y += pitch) {
      const Row& q = it[(size_t)i];
      const bool on = i == cur;
      if (q.heading) {
        text(q.heading, x0 + 3, y + 2, 0.3f, 0.34f, Tx().col(kGreyC));
        k.rect(c, x0 + 8 + wide(q.heading, 0.3f), y + 2, x1 - 4, y + 2.8f, Col(0.45f, 0.45f, 0.5f, 0.7f));
        continue;
      }
      const float va = value_x > 0 ? value_x : w * 0.5f, vb = w - 31 * s - (q.arrows ? 9 : 3);
      plate(x0, y, w, s, on, q.boxed ? va : -1, vb);
      caps(q.name, x0 + 15 * s + 3, y, s * 0.56f, s * 0.62f,
           Tx().box((q.boxed ? va - (q.arrows ? 12 : 4) : w - (q.right.empty() ? 50 : 150) * s) - 15 * s - 3).fit().col(q.gold ? kGoldC : q.dim ? kDim : kW));
      if (q.boxed) {
        if (!q.value.empty()) caps(q.value, x0 + va + 3 + (q.swatch ? 18 : 0), y, s * 0.52f, s * 0.58f, Tx().box(vb - va - 6 - (q.swatch ? 18 : 0)).mid().fit());
        if (q.channel >= 0) {
          channel(x0 + va + 6, x0 + vb - 38, y, 9, q.channel, q.channel_value);
          text(q.channel_value < 0 ? std::string("-") : std::to_string(q.channel_value), x0 + vb - 36, y + 0.4f, s * 0.5f, s * 0.56f, Tx().box(34).mid());
        }
        if (q.swatch) {
          k.rect(c, x0 + va + 5, y - 7, x0 + va + 21, y + 7, Col(0, 0, 0));
          k.rect(c, x0 + va + 6, y - 6, x0 + va + 20, y + 6, q.swatch_rgb < 0 ? Col(0.1f, 0.1f, 0.12f) : col_of(q.swatch_rgb));
        }
        if (q.arrows) arrows(x0 + va, x0 + vb, y, on, on && a.arrow_l > 0, on && a.arrow_r > 0);
      }
      if (!q.right.empty()) caps(q.right, x1 - 44 * s - q.right_w, y, s * 0.5f, s * 0.56f, Tx().box(q.right_w).right().fit().col(q.right_col));
    }
  }
  void more(float x, float y, int above, int below) const {
    if (above > 0) text(std::to_string(above) + " more above", x, y, 0.32f, 0.36f, Tx().col(kGoldC));
    if (below > 0) text(std::to_string(below) + " more below", x + (above > 0 ? 92.0f : 0.0f), y, 0.32f, 0.36f, Tx().col(kGoldC));
  }
  static int first_row(int cur, int n, int count) { return std::clamp(cur - n / 2, 0, std::max(0, count - n)); }

  // ---------------------------------------------------------------- the first page, Create, Join, the keyboard
  void main_page() const {
    static const char* const name[3] = {"Create lobby", "Join lobby", "Settings"};
    for (int i = 0; i < 3; ++i) {
      if (i && a.t <= i * 4 - 1) break;
      const bool on = u.main_row == i;
      const float y = 11.5f - 3.5f * (float)i;
      Play p;
      p.frame(on ? (float)a.pulse : 0);
      p.t[1] = y;
      p.hide_mesh = {{1, 1}};
      k.draw(c, 1, 0, p);
      if (on) { Play r; r.frame((float)a.ring); r.t[1] = y; k.draw(c, 1, 1, r); }
      text(name[i], 123, 35.7f * (float)i + 123.4f, 0.598f, 0.637f);
    }
    group_window(108, 532, 226);
    std::string say;
    if (u.main_row == 3) {
      if (u.group_col >= (int)v.group.size()) say = "Add a player on this PC before you go in.";
      else if (v.group[(size_t)u.group_col].local == 0) say = "Your profile: name, character and colour.";
      else say = v.group[(size_t)u.group_col].name + " plays on controller " + std::to_string(v.group[(size_t)u.group_col].controller + 1) + " as your guest.";
    } else if (u.main_row == 2) say = "Practice while you wait, and other players' skins.";
    else if (!v.signed_in) say = "Sign in to YouGame first: Settings, Online, YouGame.";
    else say = u.main_row == 0 ? "Make a lobby and share its code." : "Lobbies you have been in, friends, or a code.";
    text(say, 60, 350, 0.62f, 0.66f, Tx().box(520).mid().fit().col(kGreyC));
    if (!notice(false)) header("Play in a lobby.");
  }
  void create_page() const {
    const LobbySettingsView& d = u.draft;
    const std::string values[8] = {d.name.empty() && u.create_row != 0 ? std::string("(the code)") : d.name, d.tournament ? "Tournament" : "Free rooms", std::to_string(d.max_players), d.rooms_by_owner ? "Owner" : "Everyone",
                                   d.rules_by_anyone ? "Anyone in it" : "Room owner", d.chat ? "On" : "Off", lobby_song_name(d.music), d.file_sync ? "On" : "Off"};
    static const char* const names[8] = {"Lobby name", "Mode", "Players", "Rooms made by", "Rules set by", "Chat", "Lobby music", "File sync"};
    const int top = std::clamp(u.create_top, 0, 1);   // eight rows, seven in view
    for (int i = top; i < top + 7; ++i) {
      const int slot = i - top;
      if (a.t <= slot * 4) break;
      const bool on = u.create_row == i;
      const float y = 11.5f - 3.5f * (float)slot, ly = 35.7f * (float)slot + 126;
      Play arrows_p;
      arrows_p.show = true;
      arrows_p.t[1] = y;
      arrows_p.joint_f = {{1, on && a.arrow_l > 0 ? 1.0f : 0.0f}, {2, on && a.arrow_r > 0 ? 1.0f : 0.0f}};
      if (i) k.draw(c, 1, 3, arrows_p);
      Play p;
      p.frame(on ? (float)a.pulse : 0);
      p.t[1] = y;
      k.draw(c, 1, 0, p);
      if (on) { Play r; r.frame((float)a.ring); r.t[1] = y; k.draw(c, 1, 1, r); }
      text(names[i], 123, ly - 2.6f, 0.598f, 0.637f, Tx().box(196).fit());
      text(values[i], 341.3f, ly - 3.4f, 0.598f, 0.598f, Tx().box(130).mid().fit());
      if (!i && on && a.box < 6) {   // typed straight in: the caret
        const float w = std::min(130.0f, wide(values[0], 0.598f));
        k.rect(c, 407.5f + w / 2, ly - 11, 409 + w / 2, ly + 6, kGoldC);
      }
    }
    if (a.t > 20) {   // OK, Redo
      Play p;
      p.hide = {7};
      p.joint_f = {{5, u.create_row == 8 ? (float)a.button : 0.0f}, {1, u.create_row == 9 ? (float)a.button : 0.0f}};
      p.joint_t = {{1, {-5, TourKit::kKeep, TourKit::kKeep}}};
      k.draw(c, 1, 2, p);
      text(top ? "More above" : "More below", 341.3f, 376, 0.45f, 0.48f, Tx().box(130).mid().fit().col(kGreyC));   // the eighth row
    }
    if (!u.connect) header(u.create_row == 7 ? (d.file_sync ? "The room owner's stage and songs." : "Everyone's own stage and songs.") : u.create_row == 1 ? (d.tournament ? "A sets the tournament up." : "Rooms anyone can make.") : u.editing ? "Change the lobby's rules." : "Set the lobby's rules.");
  }
  // ---- Settings: solo practice (docs/solo-practice-2026-12-21.md)
  std::vector<std::string> lines(const std::string& s, float sx, float w) const {
    std::vector<std::string> out;
    std::string line, word;
    for (char ch : s + " ") {
      if (ch != ' ') { word += ch; continue; }
      const std::string longer = line.empty() ? word : line + " " + word;
      if (!line.empty() && wide(longer, sx) > w) { out.push_back(line); line = word; } else line = longer;
      word.clear();
    }
    if (!line.empty()) out.push_back(line);
    return out;
  }
  const LobbyView::Member* mine() const {
    for (const LobbyView::Member& g : v.group) if (g.me) return &g;
    return nullptr;
  }
  // A fighter's framed picture, or the Smash logo where the player picks; under it who, and why. `logo_w`: the logo's width.
  void fighter_card(float x, float y, float h, int ch, int costume, const Col& col, const std::string& name, const std::string& say,
                    float size, float gap, float logo_w) const {
    const float w = h * 136 / 188, x1 = x + w + 8, mid = x + w / 2 + 4;
    if (ch >= 0) portrait(ch, costume, x, y, h, col);
    else {
      k.rect(c, x + 1, y + 1, x1 - 1, y + h + 7, Col(0.08f, 0.08f, 0.12f, 0.92f));
      k.line_box(c, x, y, x1, y + h + 8, Col(0.45f, 0.45f, 0.5f), 7);
      logo(mid, y + h / 2 + 4, logo_w, Col(1, 1, 1, 0.55f));
    }
    text(name, mid - 54.5f, y + h + gap, size, size * 1.15f, Tx().box(109).mid().fit());
    text(say, mid - 54.5f, y + h + gap + 14, size * 0.78f, size * 0.91f, Tx().box(109).mid().fit().col(kGreyC));
  }
  void you_and_rival(const practice::Event* e, float x, float x2, float y, float h, float size, float gap, float logo_w) const {
    const LobbyView::Member* me = mine();
    const int ch = me ? me->character : -1;
    const bool ok = practice::can_play(e, ch);
    fighter_card(x, y, h, ok ? ch : -1, ok ? me->costume : 0, me && me->color >= 0 ? col_of(me->color) : kPort[0], ok ? kCharName[ch] : "You pick", "you", size, gap, logo_w);
    const practice::Rival r = practice::rival(u.prac, e);
    if (r.kind == practice::Rival::Nobody) return;
    const bool known = r.kind == practice::Rival::Known;
    fighter_card(x2, y, h, known ? r.character : -1, r.costume, Col(0.42f, 0.42f, 0.48f), known ? kCharName[r.character] : "You pick", known ? r.why : "opponent", size, gap, logo_w);
  }
  void practice_page() const {
    const practice::Settings& s = u.prac;
    const practice::Event* e = chosen_event(s);
    const bool listening = u.prac_listen.on, none = e && e->opponent == practice::kNoOpponent;
    const std::string buttons = practice::buttons_name(s.buttons);
    const std::string value[4] = {listening ? (u.prac_listen.got ? practice::buttons_name(u.prac_listen.got) : std::string("Press now")) : buttons,
                                  e ? e->name : "Event list",
                                  none ? "None" : e && e->opponent >= 0 ? "Set by the event"
                                  : s.opponent == practice::Opponent::Set && s.set.character >= 0 ? kCharName[s.set.character] : kOpponentWay[(int)s.opponent],
                                  u.other_skins ? "Everyone's" : "Only mine"};
    static const char* const name[4] = {"Buttons", "Opens", "Opponent", "Other skins"};
    for (int i = 0; i < 4; ++i) {   // Create's rows; only the last has the arrows: A opens the others
      if (a.t <= i * 4) break;
      const bool on = u.prac_row == i;
      const float y = 11.5f - 3.5f * (float)i, ly = 35.7f * (float)i + 126;
      if (i == 3) {
        Play ar;
        ar.show = true;
        ar.t[1] = y;
        ar.joint_f = {{1, on && a.arrow_l > 0 ? 1.0f : 0.0f}, {2, on && a.arrow_r > 0 ? 1.0f : 0.0f}};
        k.draw(c, 1, 3, ar);
      }
      Play p;
      p.frame(on ? (float)a.pulse : 0);
      p.t[1] = y;
      k.draw(c, 1, 0, p);
      if (on) { Play r; r.frame((float)a.ring); r.t[1] = y; k.draw(c, 1, 1, r); }
      text(name[i], 123, ly - 2.6f, 0.598f, 0.637f, Tx().box(196).fit());
      const float blink = i == 0 && listening && !u.prac_listen.got ? 0.45f + 0.55f * std::fabs(std::cos((float)u.prac_listen.left * kPi / 50)) : 1;
      text(value[i], 341.3f, ly - 3.4f, 0.598f, 0.598f, Tx().box(130).mid().fit().col(i == 0 && listening ? Col(1, 0.8f, 0.3f, blink) : kW));
    }
    if (!notice(false)) header(listening ? "Hold your buttons." : u.prac_row == 3 ? "Whose skins do you see?" : "Set up your practice.");
    if (u.prac_row == 3) { skins_window(); return; }
    std::string title = "WHEN YOU PRESS " + buttons;
    for (char& ch : title) ch = (char)std::toupper((unsigned char)ch);
    if (!window(108, 256, 532, 408, title, "", std::max(0, a.win - 6))) return;
    const LobbyView::Member* me = mine();
    const int ch = me ? me->character : -1;
    const bool ok = practice::can_play(e, ch), picks = practice::rival(s, e).kind == practice::Rival::Pick;
    you_and_rival(e, 130, 421, 282, 84, 0.38f, 17, 48);
    const float x = none ? 238.0f : 232.0f, w = none ? 280.0f : 176.0f;
    auto mid = [&](const std::string& t, float y, float sx, float sy, const Col& col) { text(t, x, y, sx, sy, Tx().box(w).mid().fit().col(col)); };
    mid(e ? e->name : "Event list", 296, 0.56f, 0.62f, kGoldC);
    const std::vector<std::string> said = lines(e ? e->text : "Every Training CE event, to choose from each time.", 0.38f, none ? 270.0f : 172.0f);
    for (size_t i = 0; i < said.size() && i < 3; ++i) mid(said[i], 316 + (float)i * 14, 0.38f, 0.44f, kW);
    std::string last = "Then the characters and the stage.";
    if (e) last = !ok || picks ? std::string("Then the character select") + (e->stage ? " and the stage." : ".") : e->stage ? "Then you pick the stage." : "It starts at once.";
    if (e && !ok && ch >= 0) mid(std::string(kCharName[ch]) + " can't play this one.", 364, 0.34f, 0.39f, kGreyC);
    mid(last, 382, 0.34f, 0.39f, kGreyC);
  }
  // Settings' Other skins: what the choice under the cursor does.
  void skins_window() const {
    if (!window(108, 256, 532, 408, "OTHER PLAYERS' SKINS", "", std::max(0, a.win - 6))) return;
    auto mid = [&](const std::string& t, float y, float sx, float sy, const Col& col) { text(t, 130, y, sx, sy, Tx().box(380).mid().fit().col(col)); };
    mid(u.other_skins ? "Everyone's" : "Only mine", 298, 0.62f, 0.7f, kGoldC);
    const std::vector<std::string> said = lines(u.other_skins ? "In a room you see the skins the other players made for their characters, and your own."
                                                               : "In a room you see your own skins. The other players' characters keep the game's colors.", 0.44f, 376);
    for (size_t i = 0; i < said.size() && i < 3; ++i) mid(said[i], 326 + (float)i * 17, 0.44f, 0.5f, kW);
    mid("Make yours in Data > Cosmetics.", 382, 0.36f, 0.42f, kGreyC);
  }
  // The practice buttons' hint, a small teal bar ending at x1, beside OWNER: long combinations are squeezed.
  void practice_hint(float x1, float y) const {
    const std::string keys = practice::buttons_name(u.prac.buttons);
    const float sx = 0.32f * std::min(1.0f, 92 / (wide(keys, 0.32f) + wide("Practice", 0.32f))), ka = wide(keys, sx), x0 = x1 - ka - wide("Practice", sx) - 27;
    k.frame(c, k.picture(4, 6, 1), x0, y - 5.9f, x1, y + 5.9f, 4.5f, 0.875f, Col(0.2f, 0.7f, 0.9f));
    text(keys, x0 + 6, y + 0.1f, sx, 0.36f);
    k.rect(c, x0 + ka + 10, y - 0.7f, x0 + ka + 16, y + 0.9f, kW);
    text("Practice", x0 + ka + 20, y + 0.1f, sx, 0.36f);
  }
  // The letter page: a tray with a grid of `cols` x `rows` cells and three wide ones under it.
  template <class Cell> void letters(int cols, int nrows, float row_h, float size, const Cell& cell, const char* const under[3], int row, int col) const {
    // GmTou2p model 4, opening over five frames, 48.6 x 24 units.
    const float f = (float)a.tray, yy = 5.2f - 42 + 30.4f * std::min(1.0f, f / 5) + 11.6f;
    constexpr float K = TourKit::kKeep;
    Play p;
    p.frame(5);
    p.hide = {6};
    p.joint_t = {{1, {0, yy, K}}, {2, {-24.3f, -24, K}}, {3, {-24.3f, 0, K}}, {4, {24.3f, -24, K}}, {5, {24.3f, 0, K}}};
    k.draw(c, 2, 4, p);
    if (a.tray < 5) return;
    const float x0 = TourKit::px(-23.2f), x1 = TourKit::px(23.2f), y0 = TourKit::py(4.2f), h = row_h / TourKit::kPx, y1 = y0 + h * (float)nrows, by = y1 + 2.1f / TourKit::kPx,
                bh = 1.3f / TourKit::kPx, cw = (x1 - x0) / (float)cols, bw = (x1 - x0) / 3;
    cells(x0, y0, x1, y1, cols, nrows);
    cells(x0, by - bh, x1, by + bh, 3, 1);
    for (int r = 0; r < nrows; ++r)
      for (int q = 0; q < cols; ++q) {
        const std::string s = cell(r, q);
        if (!s.empty()) text(s, x0 + cw * ((float)q + 0.5f) - 30, y0 + h * ((float)r + 0.5f), size, size, Tx().box(60).mid().col(row == r && col == q ? kW : Col(0.86f, 0.86f, 0.86f)));
      }
    for (int i = 0; i < 3; ++i) text(under[i], x0 + bw * ((float)i + 0.5f) - 70, by, 0.56f, 0.6f, Tx().box(140).mid());
    if (row < nrows) cursor(x0 + cw * (float)col, y0 + h * (float)row, x0 + cw * (float)(col + 1), y0 + h * (float)(row + 1));
    else cursor(x0 + bw * (float)std::min(col, 2), by - bh, x0 + bw * (float)(std::min(col, 2) + 1), by + bh);
  }
  void join_page() const {
    header("Enter the lobby code.");
    for (int i = 0; i < kCodeLength; ++i) {
      const float x = 320 + ((float)i - 2.5f) * 42;
      if (i < (int)u.code.size()) text(std::string(1, u.code[(size_t)i]), x - 30, 138, 0.85f, 1.35f, Tx().box(60).mid());
      else k.rect(c, x - 13, 158, x + 13, 160, i == (int)u.code.size() && a.box < 6 ? kGoldC : kDim);
    }
    static const char* const under[3] = {"Paste", "Delete", "Join"};
    letters(kCodeCols, kCodeRows, 3.7f, 0.8f, [](int r, int q) { return std::string(1, kCodeGrid[r * kCodeCols + q]); }, under, u.code_row, u.code_col);
  }
  void keyboard_page() const {
    const bool tag = u.flow.stage == ProfileFlow::TagName, name = tag || u.flow.stage == ProfileFlow::Name;
    if (!name && !u.keyboard) return;   // Room Rules' name, closing
    const std::string& s = tag ? u.flow.tag_typed : name ? u.flow.draft.name : u.typing;
    if (!notice(false))
      header(tag ? "Enter a name tag." : name ? (u.flow.walking ? "Name the new profile." : "Name the profile.") : u.keyboard == 1 ? "Name the lobby." : u.keyboard == 2 ? "Say something." : u.keyboard >= 5 ? "Name the preset." : "Name the room.");
    text(s, 120, 138, 0.7f, 1.15f, Tx().box(400).mid().fit());
    if (a.box < 6) { const float w = std::min(400.0f, wide(s, 0.7f)); k.rect(c, 322 + w / 2, 122, 324 + w / 2, 156, kGoldC); }
    const char* const under[3] = {"Space", "Delete", name && u.flow.walking ? "Next" : "Done"};
    letters(kKeyCols, kKeyRows, 2.62f, 0.6f, [](int r, int q) { return std::string(1, kKeys[r][q]); }, under, name ? u.flow.key_row : u.key_row, name ? u.flow.key_col : u.key_col);
  }

  // A note or a question takes the header's place. True when one is there.
  bool notice(bool question_only) const {
    if (u.remove_ask >= 0) {
      std::string name = "the guest";
      for (const LobbyView::Member& g : v.group) if (g.local >= 2 && g.controller == u.remove_ask) name = g.name;
      header("Remove " + name + "?");
      return true;
    }
    if (u.asking && u.room_rules) {   // the Presets tab's Delete
      const std::vector<PresetRow> list = preset_rows(u.preset_store);
      const presets::Preset* p = list[(size_t)std::clamp(u.preset_cur, 0, (int)list.size() - 1)].preset;
      header("Delete " + (p ? p->name : std::string("it")) + "?");
      return true;
    }
    if (u.asking && u.home_ask) {
      header(u.home_words);
      return true;
    }
    if (u.asking && u.tour.ask) {
      header(u.tour.ask_words);
      return true;
    }
    if (u.asking) {
      header(u.ask_kick.empty() ? std::string("Leave the lobby?") : "Kick " + u.ask_name + (u.ask_kind == 2 ? " from the lobby?" : " from your room?"));
      return true;
    }
    if (u.flow.stage == ProfileFlow::Ask && u.flow.ask_delete >= 0 && u.flow.ask_delete < (int)u.store.list.size()) {
      header("Delete " + u.store.list[(size_t)u.flow.ask_delete].name + "?");
      return true;
    }
    if (question_only || u.note.empty() || u.time >= u.note_until) return false;
    header(u.note, u.note_bad ? kBad : kW);
    return true;
  }
  void question() const {   // "Is this correct?"'s own Yes and No (GmTou2p model 1)
    if (!asking(u)) return;
    const bool yes = u.remove_ask >= 0 ? u.remove_yes : u.flow.stage == ProfileFlow::Ask ? u.flow.ask_yes : u.ask_yes;
    Play p;
    p.frame(yes ? 0 : 1);
    p.t[2] = 0.3f;
    k.draw(c, 2, 1, p);
  }
  // The blue message window (GmTou2p model 1's, its own words covered).
  void message(const std::string& s) const {
    const Texture t = k.picture(2, 1, 1);
    k.image(c, t, 205.5f, 187, 434.5f, 293);
    const float u0 = 12.5f / 224, v0 = 50.5f / 104;
    k.image(c, t, 212, 193, 428, 287, kW, u0, v0, u0, v0);
    text(s, 212, 240, 0.6f, 0.62f, Tx().box(216).mid().fit());
  }

  // ---------------------------------------------------------------- in the lobby
  void group_window(float x0, float x1, float y0) const {
    const std::vector<LobbyView::Member>& g = v.group;
    const bool first_page = a.scene == LobbyAnim::Main;
    if (!window(x0, y0, x1, y0 + 94, "GROUP  " + std::to_string(std::max<size_t>(1, g.size())) + " / 4", "", a.win)) return;
    std::string leader = "Just you";
    if (g.size() > 1) for (const LobbyView::Member& q : g) if (q.leader) leader = "Leader: " + (q.me ? std::string("you") : q.name);
    text(leader, x1 - 130, y0 + 12, 0.34f, 0.38f, Tx().box(118).right().fit().col(kGreyC));
    const float w = (x1 - x0 - 35) / 4;
    const bool here = first_page ? u.main_row == 3 : u.area == 3 && !u.entering;
    const int cells_n = (int)g.size() + (g.size() < 4 ? 1 : 0);
    for (int i = 0; i < cells_n && a.win >= 10 + i * 3; ++i) {
      const float ax = x0 + 10 + (float)i * (w + 5), bx = ax + w, ay = y0 + 26, by = y0 + 87;
      const bool on = here && u.group_col == i;
      if (i < (int)g.size()) member(g[(size_t)i], ax, ay, bx, by);
      else {
        k.line_box(c, ax, ay, bx, by, Col(0.5f, 0.5f, 0.55f));
        text(first_page ? "+ Add player" : "+ Invite", ax + 6, ay + 20, 0.42f, 0.48f, Tx().box(w - 12).mid().fit().col(on ? kGoldC : kW));
        text(first_page ? "START on" : "or START on", ax, ay + 38, 0.28f, 0.32f, Tx().box(w).mid().col(kGreyC));
        text("another controller", ax + 3, ay + 49, 0.28f, 0.32f, Tx().box(w - 6).mid().fit().col(kGreyC));
      }
      if (on) cursor(ax, ay, bx, by);
    }
  }
  void member(const LobbyView::Member& q, float x0, float y0, float x1, float y1) const {
    const Col col = member_col(q.color);
    k.rect(c, x0 + 2, y0 + 2, x1 - 2, y1 - 2, Col(col.r * 0.5f, col.g * 0.5f, col.b * 0.5f, 0.42f));
    emblem(q.character, (x0 + x1) / 2 + 12, (y0 + y1) / 2 + 2, 53, col.fade(0.4f));
    k.line_box(c, x0, y0, x1, y1, Col(std::min(1.0f, col.r * 1.1f + 0.08f), std::min(1.0f, col.g * 1.1f + 0.08f), std::min(1.0f, col.b * 1.1f + 0.08f)));
    text(q.local == 0 ? "THIS PC" : q.local > 0 ? "GUEST" : "ONLINE", x0 + 5, y0 + 9, 0.27f, 0.31f, Tx().col(q.local >= 0 ? kGreen : kPort[1]));
    if (q.leader) crown(x1 - 17, y0 + 9.5f, 13);
    if (q.local >= 0 && q.character >= 0) own_stock(q.character, q.costume, x0 + 9, y0 + 32, 24);
    else stock(q.character, q.costume, x0 + 9, y0 + 32, q.character < 0 ? 20.0f : 24.0f);
    text(q.name, x0 + 39, y0 + 32, 0.38f, 0.44f, Tx().box(x1 - x0 - 43).fit().col(q.me ? kGoldC : kW));
    std::string where = q.local == 0 ? "This PC" : q.local > 0 ? "Controller " + std::to_string(q.controller + 1) : "In the lobby";
    if (q.room >= 0) for (const LobbyView::Room& r : v.rooms) if (r.id == q.room) where = r.name;
    bool practising = false;
    for (const LobbyView::Player& p : v.players)
      if (p.id == q.id && !p.practice.empty() && !p.playing) { where = p.practice; practising = true; }
    text(where, x0 + 5, y1 - 8, 0.29f, 0.33f, Tx().box(x1 - x0 - 10).fit().col(practising ? kPractice : Col(0.8f, 0.8f, 0.86f)));
  }

  void buttons() const {
    const bool here = u.area == 0 && !u.entering;
    // By kind: the code, Create room, Lobby settings (the owner's), Tournament.
    const bool t = v.tour != nullptr;
    const float w[4] = {t ? (v.owner ? 95.0f : 110.0f) : 115.0f, t ? (v.owner ? 74.0f : 115.0f) : v.owner ? 104.0f : 128.0f, t ? 87.0f : 120.0f, v.owner ? 80.0f : 92.0f};
    const std::vector<int> kinds = lobby_tops(v);
    float x = LX0;
    for (int i = 0; i < (int)kinds.size(); ++i) {
      const int q = kinds[(size_t)i];
      const bool on = here && u.top == i;
      if (q == 0) {
        plate(x, 100, w[0], 0.8f, on, 42, 88);
        caps("Code", x + 13, 100, 0.4f, 0.48f, Tx().box(27).fit());
        caps(v.code, x + 44, 100, 0.4f, 0.46f, Tx().box(42).mid().fit());
      } else {
        plate(x, 100, w[q], 0.8f, on);
        caps(q == 3 ? "Tournament" : q == 1 ? (t ? "New room" : "Create room") : t ? "Settings" : "Lobby settings", x + 13, 100, 0.4f, 0.48f, Tx().box(w[q] - (t ? 39.0f : 40.0f)).fit());
      }
      x += w[q] + 3;
    }
  }

  // The name under a portrait: Team Battle, the team's colour and nothing else; otherwise the player's own, and without
  // one their port's.
  Col name_col(const LobbyView::Room& r, const LobbyView::Seat& s) const {
    if (r.teams) return kPort[kTeamPort[std::clamp(s.team, 0, 2)]];
    if (s.color >= 0) return readable(col_of(s.color));
    return kPort[std::clamp(s.port, 0, 5)];
  }
  // One of a room's seats, its portrait at x, y; tint darkens and fades it.
  void seat(const LobbyView::Room& r, const LobbyView::Seat& s, float x, float y, float alpha, float dark) const {
    if (alpha <= 0.01f) return;
    if (!s.there) {
      Play p;
      p.at(TourKit::wx(x), TourKit::wy(y), 0.2f).scale(0.62f, 0.63f).colour(Col(1, 1, 1, alpha));
      p.hide_mesh = {{2, 0}, {2, 1}, {2, 2}};
      k.draw(c, 2, 9, p);
      text("Join", x - 20, y, 0.42f, 0.46f, Tx().box(40).mid().col(kGreyC.fade(alpha)));
      text("Open", x - 22, y + 26, 0.4f, 0.46f, Tx().box(44).mid().col(kDim.fade(alpha)));
      return;
    }
    const Col tint(1 - 0.62f * dark, 1 - 0.62f * dark, 1 - 0.6f * dark, alpha);
    if (s.character < 0) {   // nobody chosen yet: the empty frame with the Smash logo
      Play p;
      p.at(TourKit::wx(x), TourKit::wy(y), 0.2f).scale(0.62f, 0.63f).colour(tint);
      p.hide_mesh = {{2, 0}, {2, 1}, {2, 2}};
      k.draw(c, 2, 9, p);
      logo(x, y, 24, Col(0.8f, 0.8f, 0.86f, alpha));
    } else face(s.character, s.costume, x, y, 0.62f, &tint);
    text(s.name, x - 22, y + 26, 0.4f, 0.46f, Tx().box(44).mid().fit().col(name_col(r, s).dark(1 - 0.4f * dark).fade(alpha)));
  }
  static std::string rules_of(const LobbyView::Room& r) {
    std::string s = r.teams ? "Teams  " : "";
    if (r.goals > 0) return s + std::to_string(r.goals) + (r.goals == 1 ? " goal" : " goals") + (r.minutes > 0 && !r.teams ? "  " + clock(r.minutes) : "");
    if (r.hold > 0) return s + std::to_string(r.hold) + (r.hold == 1 ? " second" : " seconds") + (r.minutes > 0 && !r.teams ? "  " + clock(r.minutes) : "");
    switch (r.mode) {
      case 0: return s + "Time  " + clock(r.minutes);
      case 1: return s + "Stock " + std::to_string(r.stocks) + (r.minutes > 0 && !r.teams ? "  " + clock(r.minutes) : "");
      case 2: return s + "Coin  " + clock(r.minutes);
      default: return s + "Bonus";
    }
  }
  void room_box(const LobbyView::Room& r, int index, float y, bool on) const {
    const auto found = a.rooms.find(r.id);
    if (found == a.rooms.end()) return;
    const LobbyAnim::Room& q = found->second;
    const float x0 = LX0 + 9, x1 = LX1 - 9, t = (float)q.result;
    const bool res = q.result >= 0;
    const std::vector<LobbyView::Seat>& s = q.change < 0.5f || q.change >= 1 ? q.shown : q.next;
    // The door's colours: its red while the room plays, its CPU grey while it waits.
    const float hu = std::max(0.0f, q.playing);
    auto mix2 = [&](float play, float wait) { return wait + (play - wait) * hu; };
    k.rect(c, x0 + 3, y + 12, x1 - 3, y + 81, Col(mix2(0.8f, 0.4f), mix2(0, 0.4f), mix2(0, 0.4f), mix2(0.3f, 0.22f)));
    k.line_box(c, x0, y + 9, x1, y + 84, on ? Col(1, 0.8f, 0.1f) : Col(mix2(1, 0.6f), mix2(0.12f, 0.6f), mix2(0.12f, 0.6f)));
    k.rect(c, x0 - 1, y, x1 + 1, y + 24, Col(0.07f, 0.06f, 0.09f, 0.96f));
    plate(x0 - 3, y + 12, x1 - x0 + 6, 0.74f, on, x1 - x0 - 127, x1 - x0 - 28);
    caps(r.name, x0 + 12, y + 12, 0.46f, 0.5f, Tx().box(86).fit().col(r.mine ? kGoldC : kW));
    auto word = [&](const std::string& w, float alpha) {
      if (w.empty() || alpha <= 0) return;
      const bool won = w.size() > 5 && (w.compare(w.size() - 5, 5, " wins") == 0 || w.compare(w.size() - 4, 4, " win") == 0);
      text(w, x0 + (won ? 92 : 104), y + 12.4f, 0.4f, 0.44f, Tx().box(won ? 100.0f : 90.0f).fit().col((won ? kGoldC : w == "Playing" ? kGreen : kGreyC).fade(alpha)));
    };
    word(q.old_label, 1 - smooth(0, 0.5f, q.label_t));
    word(q.label, smooth(0.5f, 1, q.label_t));
    caps(rules_of(r), x1 - 126, y + 12, 0.42f, 0.46f, Tx().box(91).mid().fit());

    const int n = (int)s.size(), left = left_of(s, r.teams), most = std::max(left, n - left);
    const Space sp = space_of(!q.line.empty() && !res, most);
    Clash cl;
    if (res) {
      if (t < 8) { cl.x = 13; cl.shake = (q.result & 1 ? 1.0f : -1.0f) * 2 * (1 - t / 9); }
      else if (t < 204) cl.x = 34 - sp.d + (sp.d - 21) * std::pow(1 - std::min(1.0f, (t - 8) / 20), 3.0f);
      else cl.x = (34 - sp.d) * (1 - smooth(204, 240, t));
      cl.flash = q.result;
    } else if (q.armed) cl = clash_at(a.tk + index * (kClash / 2));
    const float base = base_of(q), eased = smooth(204, 240, t), out = 1 - smooth(196, 212, t);
    const float gap = std::min(most > 2 ? 40.0f : 46.0f, 46 + (res ? (sp.gap - 46) * smooth(8, 20, t) * (1 - eased) : 0));
    auto place = [&](int i, float& sd, int& order) { sd = i < left ? -1.0f : 1.0f; order = i < left ? left - 1 - i : i - left; };
    if (res && q.result >= 14) {   // the winners' emblems (GmTou3p model 0: joint 1's size, 6 to 2; gold, white at 10, gold)
      c.set_clip(LX0 + 13, y + 25, LX1 - 13, y + 80);
      for (int i = 0; i < n && i < (int)q.won.size(); ++i) {
        if (!q.won[(size_t)i]) continue;
        float sd; int o;
        place(i, sd, o);
        const float at = sp.d + (float)o * sp.gap, to = base + 46 * (float)o;
        win_emblem(s[(size_t)i].character, q.centre + sd * (at + (to - at) * eased), y + 52.5f, most > 1 ? 60.0f : 74.0f, 51, t, out);
      }
      c.clear_clip();
    }
    const bool resized = q.change < 1 && q.shown.size() != q.next.size();
    for (int i = 0; i < n; ++i) {
      float sd; int o;
      place(i, sd, o);
      const float x = q.centre + sd * (base + gap * (float)o - cl.x) + cl.shake * sd;
      const bool lost = res && i < (int)q.won.size() && !q.won[(size_t)i] && (q.change >= 1 || q.change < 0.5f);
      float alpha = 1;
      if (q.change < 1 && (resized || !same_seats({q.shown[(size_t)i]}, {q.next[(size_t)i]}))) alpha = q.change < 0.5f ? 1 - smooth(0, 0.45f, q.change) : smooth(0.55f, 1, q.change);
      const float dark = lost ? smooth(20, 30, t) * (1 - smooth(204, 236, t)) : 0;
      seat(r, s[(size_t)i], x, y + 44 + 2 * dark, alpha, dark);
      if (lost && q.result >= 20) out_sign(x, y + 44 + 2 * dark, q.result, out * alpha, 0.47f, LX0 + 11, y + 24, LX1 - 11, y + 83);
    }
    if (cl.flash >= 0 && cl.flash < 12) k.clank(c, cl.flash >> 1, q.centre, y + 44, (3 + (float)cl.flash * 0.1333f) * 4.3f, -(float)cl.flash * 0.1309f, 0.62f);
    if (res) victory(q.centre, y + 44, sp.word, t, out);
    const float fade = res ? std::max(1 - smooth(0, 14, t), smooth(222, 240, t)) : 1;   // away while a result has the box
    if (fade <= 0) return;
    // Its spectators, at the bottom right (the user, 2026-12-21).
    const int watching = (int)std::count_if(r.waiting.begin(), r.waiting.end(), [](const LobbyView::Seat& w) { return w.watching; });
    text(std::to_string(watching), x1 - 53, y + 62, 0.38f, 0.44f, Tx().box(45).right().col(kGreyC.fade(fade)));
    text(watching == 1 ? "spectator" : "spectators", x1 - 53, y + 73.5f, 0.32f, 0.4f, Tx().box(45).right().fit().col(kGreyC.fade(fade)));
    // Everyone waiting to play: how many, and their stock icons.
    const std::vector<LobbyView::Seat>& line = q.line;
    if (line.empty()) return;
    const float step = line.size() > 1 ? std::min(20.0f, (kLine - 20) / (float)(line.size() - 1)) : 0;
    for (size_t i = 0; i < line.size(); ++i) stock(line[i].character, line[i].costume, x0 + 11 + (float)i * step, y + 64, 18, fade);
    text(std::to_string(line.size()) + " waiting", x0 + 9, y + 48, 0.34f, 0.4f, Tx().box(kLine).fit().col(kGreyC.fade(fade)));
  }
  // ---- a match's result, t frames after its clash: a room's window has it small, the spectate window large.
  // A winner's emblem in w x h (GmTou3p model 0: joint 1's size, 6 to 2; gold, white at 10, gold).
  void win_emblem(int character, float x, float y, float w, float h, float t, float seen) const {
    if (t < 14) return;
    const float f = std::min(19.0f, t - 14);
    const Mtx34 j = k.joint_at(3, 0, 1, f);
    const float size = std::hypot(j.m[0][0], j.m[1][0], j.m[2][0]), grow = 1 + (std::max(2.0f, size) - 2) / 4 * 1.4f;
    const float g = f < 10 ? 0.7f + 0.3f * smooth(0, 10, f) : 1 - 0.3f * smooth(10, 19, f), b = f < 10 ? smooth(0, 10, f) : 1 - smooth(10, 19, f);
    const float alpha = (f < 10 ? 0.95f * smooth(0, 9, f) : 0.95f - 0.25f * smooth(10, 19, f)) * seen;
    k.emblem(c, TourKit::series_of(character), x, y, w * grow, h * grow, Col(1, g, b, alpha));
  }
  // Victory between the sides (the same model's first animation).
  void victory(float x, float y, float size, float t, float alpha) const {
    if (t < 14) return;
    const float f = std::min(19.0f, t - 14), z = 11 * size, near = (106 - z) / 106, w = size * near;
    Play p;
    p.frame(f).at(TourKit::wx(x) * near, TourKit::wy(y) * near - 2.5f * w, 0).scale(w, w, size).colour(Col(1, 1, 1, alpha));
    p.fog = false;
    p.hide = {2, 3, 5};
    k.draw(c, 3, 0, p);
  }
  // The door's Out sign (GmTou4p model 12, joint 13, frames 110-130), swinging down on a portrait, inside a box.
  void out_sign(float x, float y, int t, float alpha, float s, float bx0, float by0, float bx1, float by1) const {
    const Mtx34 rest = k.joint_at(4, 12, 13, 130);
    Play p;
    p.frame((float)std::min(130, 90 + t)).at(TourKit::wx(x) - rest.m[0][3] * s, TourKit::wy(y) - rest.m[1][3] * s, 0).scale(s, s, s).colour(Col(1, 1, 1, alpha));
    p.fog = false;
    p.clear_joint = 13;   // solid on the disc, for a black door: here it stands on a portrait (and fades)
    p.hide_mesh = {{1, 0}, {2, 0}, {5, 0}, {14, 0}, {15, 0}, {16, 0}};
    c.set_clip(bx0, by0, bx1, by1);
    k.draw(c, 4, 12, p);
    c.clear_clip();
  }

  // What a player practises; in a room, after its name and cut short ("Room 1, Training Lab").
  static const char* special_name(int i) { return kSpecialName[std::clamp(i, 0, 21)]; }
  static std::string practice_place(const LobbyView::Player& p, const std::string& room, bool in_room) {
    std::string e = p.practice;
    if (!in_room) return e;
    const std::string end = " Training";
    if (e.size() > end.size() && e.compare(e.size() - end.size(), end.size(), end) == 0) e.resize(e.size() - end.size());
    return room + ", " + e;
  }
  std::string where(const LobbyView::Player& p) const {
    if (friend_link(u, p) == LobbyHome::Incoming) return "Friend request";
    if (p.invited) return "Invited";
    const LobbyView::Room* r = nullptr;
    for (const LobbyView::Room& q : v.rooms) if (q.id == p.room) r = &q;
    if (r) {
      const auto it = a.rooms.find(r->id);
      if (it != a.rooms.end() && it->second.result > 24 && it->second.result < 206)
        for (size_t i = 0; i < it->second.shown.size() && i < it->second.won.size(); ++i)
          if (it->second.shown[i].id == p.id) return r->name + (it->second.won[i] ? ", won" : ", out");
      bool on_port = false;
      for (const LobbyView::Seat& s : r->seats) on_port |= s.id == p.id;
      if (p.playing) return r->name + ", playing";
      if (p.status == 5) return "Away";
      if (!p.practice.empty()) return practice_place(p, r->name, true);
      for (const LobbyView::Seat& s : r->waiting) if (s.id == p.id && s.watching) return r->name + ", watching";
      return r->name + (r->phase == 2 || !on_port ? ", waiting" : r->phase == 1 ? ", stage" : ", select");
    }
    if (p.status == 5) return "Away";
    if (!p.practice.empty()) return p.practice;
    if (p.status == 1 || p.status == 2) return "In settings";
    if (p.guest) {
      for (const LobbyView::Player& h : v.players) if (h.id + "/g" == p.id.substr(0, h.id.size() + 2)) return (h.me ? std::string("Your") : h.name + "'s") + " guest";
      return "Guest";
    }
    return "In the lobby";
  }
  void players_window() const {
    const bool chat = v.settings.chat;
    const float yb = chat ? 247.0f : 409.0f, x0 = RX0 + 9, x1 = RX1 - 9;
    const int shown = chat ? 7 : 20;
    LobbyUi& w = const_cast<LobbyUi&>(u);
    const int others = std::max(0, (int)v.players.size() - (has_owner(v) ? 1 : 0));
    w.players_shown = shown;
    w.players_scroll = std::clamp(u.players_scroll, 0, std::max(0, others - shown));
    if (!window(RX0, 86, RX1, yb, "PLAYERS", std::to_string(v.players.size()) + " / " + std::to_string(v.settings.max_players), a.win)) return;
    std::string my_group;
    for (const LobbyView::Player& p : v.players) if (p.me) my_group = p.group;
    float at_row = -1;   // the cursor's row: drawn last, over its neighbours
    auto row = [&](const LobbyView::Player& p, float y, int i, bool owner) {
      k.rect(c, x0, y - 5.7f, x1, y + 5.7f, Col(0, 0, 0, 0.72f));
      float x = x0 + 4;
      if (owner) { crown(x - 1, y - 0.6f, 13); x += 15; }
      if (!p.me && !my_group.empty() && p.group == my_group) {
        k.rect(c, x, y - 4.6f, x + 9.4f, y + 4.6f, Col(0, 0, 0));
        k.rect(c, x + 0.8f, y - 3.8f, x + 8.6f, y + 3.8f, Col(1, 0.6f, 0.1f));
        text("G", x - 1, y - 0.2f, 0.27f, 0.3f, Tx().box(11.4f).mid().col(Col(0.08f, 0.04f, 0)));
        x += 13;
      }
      const std::string at = where(p);
      auto ends = [&](const char* e) { const size_t n = std::strlen(e); return at.size() >= n && at.compare(at.size() - n, n, e) == 0; };
      text(p.name, x, y - 0.4f, 0.38f, 0.42f, Tx().box(x0 + 72 - x).fit().col(p.me ? kGoldC : p.status == 5 ? kDim : kW));
      text(at, x0 + 74, y - 0.4f, 0.33f, 0.38f, Tx().box(x1 - x0 - 78).right().fit().col(ends(", won") || p.invited || at == "Friend request" ? kGoldC : ends(", playing") ? kGreen : !p.practice.empty() && !p.playing && p.status != 5 ? kPractice : kGreyC));
      if (u.area == 2 && !u.entering && u.player_row == i) at_row = y;
    };
    text("OWNER", x0 + 2, 115, 0.28f, 0.32f, Tx().col(kGreyC));
    if (m.env_.lobby.start_practice) practice_hint(x1, 113.9f);
    if (const LobbyView::Player* o = player_at(v, -1)) row(*o, 126.5f, -1, true);
    text("PLAYERS", x0 + 2, 139, 0.28f, 0.32f, Tx().col(kGreyC));
    for (int i = 0; i < shown && i + u.players_scroll < others; ++i)
      if (const LobbyView::Player* p = player_at(v, i + u.players_scroll)) row(*p, 150.5f + (float)i * 12.4f, i + u.players_scroll, false);
    if (at_row > 0) cursor(x0, at_row - 5.5f, x1, at_row + 5.5f);
    const int below = others - u.players_scroll - shown;
    more(x0 + 3, yb - 8, below > 0 ? 0 : u.players_scroll, below);
  }
  void chat_window() const {
    if (!v.settings.chat || !window(RX0, 253, RX1, 409, "CHAT", "", a.win)) return;
    std::string me;
    for (const LobbyView::Player& p : v.players) if (p.me) me = p.name;
    struct Line { std::string name, words; float x; };
    std::vector<Line> lines;
    const float full = RX1 - RX0 - 26;
    const size_t from = v.chat.size() > 8 ? v.chat.size() - 8 : 0;
    for (size_t i = from; i < v.chat.size(); ++i) {
      std::string line, word;
      float x = wide(v.chat[i].name + " ", 0.38f) + 2;
      bool first = true;
      auto put = [&] { lines.push_back({first ? v.chat[i].name : std::string(), line, x}); first = false; x = 8; };
      const std::string said = v.chat[i].text + " ";
      for (char ch : said) {
        if (ch != ' ') { word += ch; continue; }
        const std::string longer = line.empty() ? word : line + " " + word;
        if (x + wide(longer, 0.38f) > full && !line.empty()) { put(); line = word; } else line = longer;
        word.clear();
      }
      put();
    }
    const size_t n = lines.size(), top = n > 7 ? n - 7 : 0;
    for (size_t i = top; i < n; ++i) {
      const float y = 285 + (float)(i - top) * 15.4f;
      if (!lines[i].name.empty()) text(lines[i].name, RX0 + 13, y, 0.38f, 0.44f, Tx().col(lines[i].name == me ? kGoldC : kGreen));
      text(lines[i].words, RX0 + 13 + lines[i].x, y, 0.38f, 0.44f, Tx().box(RX1 - RX0 - 22 - lines[i].x).fit());
    }
    k.rect(c, RX0 + 10, 391, RX1 - 10, 391.9f, Col(0.6f, 0.6f, 0.64f, 0.6f));
    text("D-pad: quick chat", RX0 + 13, 399, 0.34f, 0.4f, Tx().col(kGreyC));
  }
  void lobby_page() const {
    const bool open = v.state == LobbyView::Open;
    if (!notice(false)) header(!v.settings.name.empty() ? v.settings.name : v.code.empty() ? std::string("Lobby") : "Lobby " + v.code);
    if (open && !v.settings.music.empty()) text("Music: " + lobby_song_name(v.settings.music), 120, 80.2f, 0.32f, 0.36f, Tx().box(400).mid().col(kGreyC));
    if (!open) {   // the lobby went while its page was up
      if (window(LX0, 118, RX1, 313, "LOBBY", "", a.win)) {
        text(v.state == LobbyView::Opening ? "Opening the lobby..." : "The lobby closed.", LX0, 200, 0.7f, 0.76f, Tx().box(RX1 - LX0).mid());
        const auto say = two_lines(v.message, 0.42f, RX1 - LX0 - 40);
        text(say.first, LX0 + 20, 232, 0.42f, 0.48f, Tx().box(RX1 - LX0 - 40).mid().fit().col(kPale));
        text(say.second, LX0 + 20, 250, 0.42f, 0.48f, Tx().box(RX1 - LX0 - 40).mid().fit().col(kPale));
      }
      return;
    }
    buttons();
    const int n = (int)v.rooms.size();
    LobbyUi& w = const_cast<LobbyUi&>(u);
    int& first = w.room_scroll;
    if (u.room < first) first = u.room;
    if (u.room > first + 1) first = u.room - 1;
    first = std::clamp(first, 0, std::max(0, n - 2));
    if (window(LX0, 118, LX1, 313, "ROOMS", n > 2 ? std::to_string(first + 1) + "-" + std::to_string(std::min(n, first + 2)) + " of " + std::to_string(n) : "", a.win)) {
      for (int i = 0; i < 2 && i + first < n; ++i)
        room_box(v.rooms[(size_t)(i + first)], i + first, 142 + (float)i * 85, u.area == 1 && u.room == i + first && !u.entering);
      if (!n) {
        text("No rooms yet.", LX0, 206, 0.56f, 0.62f, Tx().box(LX1 - LX0).mid());
        text(v.tour ? "The tournament's matches show here." : "Make one with Create room.", LX0, 230, 0.4f, 0.46f, Tx().box(LX1 - LX0).mid().col(kGreyC));
      }
    }
    group_window(LX0, LX1, 315);
    players_window();
    chat_window();
  }

  // ---------------------------------------------------------------- the ports: Tournament's doors
  void ports_page() const {
    const PortPage p = port_page(u);
    k.title(c, p.fresh ? "NEW ROOM" : "ENTER ROOM", 320, TourKit::py(20), (float)a.title / 51);
    const int n = (int)p.doors.size(), shown = std::max(4, n);
    const bool line = !p.line.empty();
    const float dy = line ? 0 : 2.5f, pitch = shown > 4 ? 52.0f / (float)shown : 13.0f, first = -pitch * (float)(shown - 1) / 2, s = std::min(1.0f, pitch / 13 + 0.02f);
    if (line) {   // the players along the top (GmTou4p models 1 and 3): on a port first, then the line
      std::vector<std::pair<std::string, std::pair<int, int>>> all;
      for (const PortPage::Door& d : p.doors) if (d.taken && !d.name.empty()) all.push_back({d.name, {d.character, d.costume}});
      const int now = (int)all.size();
      for (size_t i = 0; i < p.line.size(); ++i) all.push_back({p.line[i], p.line_faces[i]});
      if (all.size() > 8) all.resize(8);
      Play row;
      row.joint_f = {{3, (float)all.size()}, {6, (float)std::min<size_t>((size_t)now, all.size())}};
      k.draw(c, 4, 1, row);
      for (size_t i = 0; i < all.size(); ++i) {
        const float x = 6 * (float)i - 21.5f;
        if (all[i].second.first >= 0) k.draw(c, 4, 3, Play().frame((float)face_frame(all[i].second.first, all[i].second.second)).at(x, 17, 0.01f));
        else logo(TourKit::px(x), TourKit::py(17), 24);
        text(all[i].first, TourKit::px(x) - 26, TourKit::py(15.2f) + 4, 0.35f, 0.42f, Tx().box(52).mid().fit());
      }
    }
    const float ny = TourKit::py(-0.45f + dy);
    for (int i = 0; i < shown; ++i) {
      const LobbyAnim::Door& d = a.door[i];
      const float x = first + pitch * (float)i, X = TourKit::px(x);
      const bool out = d.state == 3;
      const float ci = (float)(out ? 4 : std::min(i, 3));
      Play door;
      door.frame((float)d.f).at(x, dy - 2.5f).scale(s, 1);
      door.mesh_f = {{1, 0, ci}, {2, 0, ci}, {5, 0, ci}};
      door.hide = {out ? 14 : 13};
      k.draw(c, 4, 12, door);
      if (d.state == 0 && d.f < 22) continue;
      if (out) { text("Closed", X - 40, TourKit::py(-8.7f + dy), 0.44f, 0.5f, Tx().box(80).mid().col(kGreyC)); continue; }
      k.draw(c, 4, 9, Play().frame((float)std::min(i, 3)).at(x + 0.3f, 10.1f + dy, 0.1f).scale(s, 1));
      const PortPage::Door q = i < n ? p.doors[(size_t)i] : PortPage::Door();
      if (q.taken) {
        if (q.character >= 0) {
          emblem(q.character, X + 9 * s, TourKit::py(3.4f + dy), 86 * s, Col(0.2f, 0.2f, 0.2f));
          const float f = (float)face_frame(q.character, q.costume);
          Play fp;
          fp.frame(f).at(x - 2.8f * s, 4.3f + dy, 0.1f).scale(s, 1);
          fp.joint_f = {{1, 0.0f}, {2, f}};
          k.draw(c, 4, 4, fp);
        } else logo(X, TourKit::py(4.3f + dy), 46 * s);
        text(q.name.empty() ? std::string("Taken") : q.name, X - 36 * s, ny, 0.5f, 0.72f, Tx().box(76 * s).mid().fit().col(q.mine ? kGoldC : kW));
        continue;
      }
      std::string names;
      bool me = false;
      int here = 0;
      for (const PortPage::Cursor& q2 : p.cursors) if (q2.port == i) { names += (names.empty() ? "" : ", ") + q2.name; me |= q2.me; ++here; }
      if (here) k.draw(c, 4, 8, Play().frame((float)a.spin).at(x, dy - 2.5f));
      text(here && p.several ? names : std::string("Open"), X - 36 * s, ny, 0.5f, 0.72f, Tx().box(76 * s).mid().fit().col(here && p.several ? (me ? kGoldC : kPort[1]) : kGreyC));
    }
    std::string say;
    Col col = kW;
    if (!u.note.empty() && u.time < u.note_until) { say = u.note; col = u.note_bad ? kBad : kGoldC; }
    else if (u.line_up) say = u.view.group.size() > 1 ? "No room for your whole group. Get in line together?" : "Every port is taken. Get in line?";
    else if (join_shown(u)) say = p.cursors.empty() ? (p.waiting_for.empty() ? std::string("Everyone has a port.") : "Waiting for " + p.waiting_for + ".") : "Choose your ports, each with your own controller.";
    else if (p.cursors.size() > 1) say = "Choose your ports, each with your own controller.";
    else if (p.cursors.size() == 1) say = p.cursors[0].me ? std::string("Choose your port.") : p.cursors[0].name + ", choose your port.";
    const bool noted = !u.note.empty() && u.time < u.note_until;
    if (line && !noted) say.clear();   // the doors stand lower then: no room for more than a note
    if (line && noted) k.rect(c, 60, 380, 580, 404, Col(0, 0, 0, 0.85f));
    if (a.tab > 12) text(say, 60, 392, 0.6f, 0.64f, Tx().box(520).mid().fit().col(col));
    if (u.entering && !join_shown(u)) message((u.line_up ? "Next in line for " : "Entering ") + p.room + (u.line_up ? "." : "..."));
  }

  // ---------------------------------------------------------------- the windows over the page
  // Each draws itself and gives the header's words and the hints.
  struct Said { std::string header; Hints hints; };
  Said music_window() const {
    const int songs = lobby_song_count(), cur = std::clamp(u.music_cur, 0, songs - 1);
    if (modal(150, 86, 490, 409, "LOBBY MUSIC", std::to_string(cur + 1) + " / " + std::to_string(songs))) {
      std::vector<Row> it;
      for (int i = 0; i < songs; ++i) {
        const LobbySongRow& song = g_lobby_songs[(size_t)i];
        const bool playing = u.music_previewing && u.music_preview == song.file;
        it.push_back(noted(song.name, playing ? "Playing" : u.draft.music == song.file ? "Chosen" : lobby_song_own(song.file) ? "Yours" : "", playing ? kGreen : kGoldC));
      }
      const int top = first_row(cur, 12, songs);
      rows(168, 472, 125, 21.6f, 0.64f, it, cur, top, 12);
      more(172, 392, top, songs - top - 12);
    }
    const bool here = u.music_previewing && u.music_preview == g_lobby_songs[(size_t)cur].file;
    return {"Choose the lobby's music.", {{"A", "Choose"}, {"Y", here ? "Stop" : "Listen"}, {"B", "Back"}}};
  }
  // The New room window: its Presets and Rules tabs, the page changing behind a veil of the window's own dark.
  void veil(float x0, float y0, float x1, float y1, float alpha) const { if (alpha > 0) k.rect(c, x0, y0, x1, y1, Col(0.055f, 0.055f, 0.085f, alpha)); }
  void room_tabs() const {
    static const char* const name[2] = {"Presets", "Rules"};
    const float at[2] = {166, 324}, w = 150, y = 122;
    const float gone = 1 - std::min(1.0f, (float)u.room_tab_t / 8), bar = at[u.room_tab] + (at[1 - u.room_tab] - at[u.room_tab]) * gone * gone;
    for (int i = 0; i < 2; ++i) {
      const bool on = i == u.room_tab;
      k.rect(c, at[i], y - 10, at[i] + w, y + 10, on ? Col(0.2f, 0.17f, 0.13f) : Col(0.08f, 0.08f, 0.11f));
      k.line_box(c, at[i] - 1, y - 11, at[i] + w + 1, y + 11, on ? Col(0.95f, 0.75f, 0.3f) : Col(0.4f, 0.4f, 0.45f), 4.9f);
      caps(name[i], at[i], y, 0.5f, 0.56f, Tx().box(w).mid().col(on ? kW : kGreyC));
    }
    k.rect(c, bar + 6, y + 7, bar + w - 6, y + 9, kGoldC);
    caps("L", 146, y, 0.46f, 0.52f, Tx().box(14).mid().col(u.room_tab ? kGoldC : kDim));
    caps("R", 480, y, 0.46f, 0.52f, Tx().box(14).mid().col(u.room_tab ? kDim : kGoldC));
  }
  void presets_page() const {
    const std::vector<PresetRow> list = preset_rows(u.preset_store);
    const int cur = std::clamp(u.preset_cur, 0, (int)list.size() - 1), top = cur == 1 ? 0 : first_row(cur, 11, (int)list.size());
    std::vector<Row> it;
    for (const PresetRow& q : list) {
      Row r = plain(q.preset ? q.preset->name : "+ New preset");
      r.heading = q.heading;
      r.gold = q.add;
      it.push_back(r);
    }
    rows(66, 312, 152, 21.6f, 0.64f, it, cur, top, 11);
    more(70, 392, top, (int)it.size() - top - 11);
    const float x0 = 322, x1 = 574;
    const PresetRow& at = list[(size_t)cur];
    k.rect(c, x0 + 2, 144, x1 - 2, 394, Col(0.04f, 0.04f, 0.065f, 0.9f));
    k.line_box(c, x0, 142, x1, 396, Col(0.62f, 0.62f, 0.66f), 7);
    text(at.preset ? at.preset->name : std::string("New preset"), x0 + 12, 161, 0.62f, 0.7f, Tx().box(x1 - x0 - 24).fit().col(kGoldC));
    k.rect(c, x0 + 10, 175, x1 - 10, 176.2f, Col(0.6f, 0.6f, 0.64f, 0.8f));
    if (!at.preset) {
      static const char* const say[3] = {"Set every rule as you like,", "give it a name, and it stays", "on this PC for the next room."};
      for (int i = 0; i < 3; ++i) text(say[i], x0 + 12, 196 + 18 * (float)i, 0.42f, 0.48f, Tx().box(x1 - x0 - 24).fit().col(Col(0.78f, 0.78f, 0.85f)));
    } else {
      const std::vector<CardLine> lines = preset_card(at.preset->rules);
      const float pitch = std::min(17.4f, 183.0f / (float)std::max<size_t>(1, lines.size() - 1));   // all of them above the last words
      float y = 191;
      for (const CardLine& l : lines) {
        text(l.name, x0 + 12, y, 0.4f, 0.46f, Tx().box(104).fit().col(kGreyC));
        text(l.value, x0 + 118, y, 0.42f, 0.48f, Tx().box(x1 - x0 - 130).right().fit().col(l.changed ? kGoldC : kW));
        y += pitch;
      }
      text(at.own >= 0 ? "Yours, kept on this PC" : "Gold: different from Standard", x0 + 12, 386, 0.31f, 0.35f, Tx().box(x1 - x0 - 24).mid().col(kGreyC));
    }
    veil(x0 + 4, 146, x1 - 4, 392, 1 - std::min(1.0f, (float)u.preset_t / 6));
  }
  void rules_page(bool editor) const {   // the New room window's rows, or the preset editor's (no Save as a preset)
    const NewRoomView& d = editor ? u.preset_draft : u.room_draft;
    const int at = editor ? u.preset_row : u.room_rules_row, shown = editor ? 12 : 11;
    std::vector<Row> it;
    int cur = 0;
    const char* last = nullptr;
    for (int i = 0; i < kNewRoomRows; ++i) {
      if (editor && i == NrSave) continue;
      const char* h = new_room_section(i);
      if (h && h != last) { Row q; q.heading = h; it.push_back(q); }
      last = h;
      if (i == at) cur = (int)it.size();
      if (i == NrNext || i == NrSave) { Row q = plain(editor ? "Save preset" : kNewRoomLabel[i]); q.gold = i == NrNext; it.push_back(q); }
      else it.push_back(valued(editor && i == NrName ? "Preset name" : new_room_label(d, i), new_room_value(d, i), new_room_steps(i)));
    }
    const int top = at == 0 ? 0 : first_row(cur, shown, (int)it.size());
    rows(130, 510, editor ? 125.0f : 152.0f, 21.6f, 0.64f, it, cur, top, shown, 170);
    more(134, 392, top, (int)it.size() - top - shown);
  }
  Said room_window() const {
    if (modal(54, 86, 586, 409, u.room_draft.name.empty() ? std::string("NEW ROOM") : "NEW ROOM - " + u.room_draft.name)) {
      const bool was = u.room_tab_t < 4;   // the page being left, going dark
      if ((was ? 1 - u.room_tab : u.room_tab) == LobbyUi::TabRules) rules_page(false); else presets_page();
      veil(62, 136, 578, 404, was ? (float)u.room_tab_t / 4 : 1 - std::min(1.0f, (float)(u.room_tab_t - 4) / 6));
      room_tabs();
    }
    if (u.room_tab == LobbyUi::TabRules) {
      const int r = u.room_rules_row;
      return {"Set the room's rules.", {{"A", r == NrName ? "Type" : r == NrRandomStages ? "Choose" : r == NrSave ? "Save" : "Next"}, {"START", "Port"}, {"L", "Presets"}, {"B", "Back"}}};
    }
    const std::vector<PresetRow> list = preset_rows(u.preset_store);
    const PresetRow& at = list[(size_t)std::clamp(u.preset_cur, 0, (int)list.size() - 1)];
    if (!at.preset) return {"Make a preset of your own.", {{"A", "New preset"}, {"R", "Rules"}, {"B", "Back"}}};
    return {*at.preset->say ? at.preset->say : "Your own preset.", {{"A", "Use"}, {"X", "Change"}, {"Y", at.own >= 0 ? "Edit" : "Copy"}, {"B", "Back"}}};
  }
  Said preset_window() const {
    if (modal(112, 86, 528, 409, u.preset_at < 0 ? "NEW PRESET" : "EDIT PRESET")) rules_page(true);
    const int r = u.preset_row;
    return {u.preset_at < 0 ? "Set the preset's rules." : "Change the preset's rules.",
            {{"A", r == NrName ? "Type" : r == NrRandomStages ? "Choose" : r == NrNext ? "Save" : "Next"}, {"START", "Save"}, {"B", "Back"}}};
  }
  Said preset_menu_window() const {
    const std::vector<PresetRow> list = preset_rows(u.preset_store);
    const presets::Preset* p = list[(size_t)std::clamp(u.preset_cur, 0, (int)list.size() - 1)].preset;
    if (modal(210, 170, 430, 300, p ? p->name : ""))
      for (int i = 0; i < 2; ++i) rows(224, 416, 214 + 34 * (float)i, 30, 0.8f, {plain(i ? "Delete preset" : "Edit preset")}, u.preset_menu_row == i ? 0 : -1, 0, 1);
    return {"Edit or delete this preset?", {{"A", "Choose"}, {"B", "Back"}}};
  }
  Said stages_window() const {
    const NewRoomView& d = u.room_draft;
    const int on = d.random_stages.empty() ? 29 : (int)d.random_stages.size();
    if (modal(70, 86, 570, 409, "RANDOM STAGES", std::to_string(on) + " / 29"))
      for (int i = 0; i < 29; ++i) {
        const float x = 84 + (float)(i % 2) * 238, y = 122 + (float)(i / 2) * 18.7f;
        rows(x, x + 232, y, 20, 0.56f, {valued(kRssStages[i].name, rss_on(d, kRssStages[i].id) ? "On" : "Off", false)}, u.room_stage_cur == i ? 0 : -1, 0, 1, 172);
      }
    return {"Choose the random stages.", {{"A", "On / Off"}, {"B", "Done"}}};
  }
  void press_start(float x, float y) const {   // GmTou4p model 8's PRESS START, without its plate
    Play p;
    p.frame((float)a.spin).at(TourKit::wx(x), TourKit::wy(y) + 11, 0.1f);
    p.hide = {1};
    k.draw(c, 4, 8, p);
  }
  Said invite_window() const {
    const std::string count = std::to_string(v.group.size()) + " / 4";
    if (a.scene == LobbyAnim::Main) {
      if (modal(150, 120, 490, 340, "ADD A PLAYER", count)) {
        press_start(320, 196);
        text("Press any button", 170, 258, 0.56f, 0.62f, Tx().box(300).mid());
        text("on another controller", 170, 280, 0.56f, 0.62f, Tx().box(300).mid().fit());
        text("They join as your guest and go into the lobby with you.", 166, 306, 0.34f, 0.39f, Tx().box(308).mid().fit().col(kGreyC));
        text("Players online: invite them in the lobby.", 166, 322, 0.34f, 0.39f, Tx().box(308).mid().fit().col(kGreyC));
      }
      return {"Add a player.", {{"B", "Back"}}};
    }
    if (modal(92, 120, 548, 372, "INVITE TO YOUR GROUP", count)) {
      text("ON THIS PC", 108, 156, 0.3f, 0.34f, Tx().col(kGreyC));
      press_start(196, 228);
      text("Press any button", 108, 300, 0.44f, 0.5f, Tx().box(176).mid());
      text("on another controller", 108, 317, 0.44f, 0.5f, Tx().box(176).mid().fit());
      text("They play as a guest of this PC.", 108, 337, 0.31f, 0.36f, Tx().box(176).mid().fit().col(kGreyC));
      k.rect(c, 294, 152, 295, 356, Col(0.6f, 0.6f, 0.64f, 0.6f));
      text("IN THE LOBBY", 306, 156, 0.3f, 0.34f, Tx().col(kGreyC));
      const std::vector<const LobbyView::Player*> list = invite_list(v);
      std::vector<Row> it;
      for (const LobbyView::Player* p : list) it.push_back(noted(p->name, p->invited ? "Invited" : "", kGoldC));
      const int top = first_row(u.invite_pick, 8, (int)it.size());
      rows(304, 534, 175, 21.6f, 0.64f, it, u.invite_pick, top, 8);
      if (it.empty()) text("Nobody else is here yet.", 304, 240, 0.4f, 0.46f, Tx().box(230).mid().col(kGreyC));
      more(308, 348, top, (int)it.size() - top - 8);
    }
    return {"Invite to your group.", {{"A", "Invite"}, {"B", "Back"}}};
  }
  Said player_window() const {
    std::vector<Row> it;
    for (const LobbyView::Player& p : v.players) if (p.id == u.player_menu_id) for (const PlayerRow& r : player_rows(u, p)) it.push_back(plain(r.name));
    const float y = std::clamp(u.player_row < 0 ? 126.0f : 150 + (float)(u.player_row - u.players_scroll) * 12.4f, 130.0f, 300.0f);
    if (modal(388, y - 20, 584, y + 28 + (float)it.size() * 24, u.player_menu_name)) rows(400, 572, y + 17, 24, 0.66f, it, u.player_menu_row, 0, 3);
    return {"", {{"A", "Choose"}, {"B", "Back"}}};
  }
  Said invited_window() const {
    const LobbyView::Invite& inv = v.invites.front();
    const bool event = inv.room > 0;
    if (modal(140, 160, 500, 326, inv.training ? "TRAINING CE" : event ? "ROOM INVITE" : "GROUP INVITE")) {
      k.blob(c, k.made.glow, 184, 226, 34, Col(0.45f, 0.7f, 1, 0.35f), true);
      int ch = -1, costume = 0;
      for (const LobbyView::Room& r : v.rooms) for (const LobbyView::Seat& s : r.seats) if (s.there && s.id == inv.from) { ch = s.character; costume = s.costume; }
      face(ch, costume, 184, 226, 0.72f);
      text(inv.name + " invites you", 226, 212, 0.56f, 0.62f, Tx().box(250).fit());
      text(event ? "to " + inv.event + "." : std::string("to their group."), 226, 234, 0.56f, 0.62f, Tx().box(250).fit());
      text(event ? "Port " + std::to_string(inv.port + 1) + " is kept for you." : std::string("A group joins rooms and picks its ports together."),
           156, 268, 0.33f, 0.38f, Tx().box(328).mid().fit().col(kGreyC));
      rows(160, 316, 297, 24, 0.72f, {plain("Join")}, u.invite_row == 0 ? 0 : -1, 0, 1);
      rows(324, 480, 297, 24, 0.72f, {plain("Decline")}, u.invite_row == 1 ? 0 : -1, 0, 1);
    }
    return {event ? "Join " + inv.name + " in " + inv.event + "?" : "Join " + inv.name + "'s group?", {{"A", "Choose"}, {"B", "Decline"}}};
  }

  // ---- profiles
  std::string whose() const { return u.flow.controller < 0 ? std::string("YOU") : "CONTROLLER " + std::to_string(u.flow.controller + 1); }
  // A new profile's title, clear of its steps on the same line (steps).
  std::string new_title() const { return "NEW PROFILE"; }
  std::string describe(const LobbyProfile& p) const {
    if (p.character < 0 || p.character >= 26) return "No default character";
    return std::string(kCharName[p.character]) + ", costume " + std::to_string(m.own_place(p.character, p.costume) + 1);
  }
  std::string with_tag(const LobbyProfile& p) const { return describe(p) + (p.tag.empty() ? "" : ", tag " + name_tag::text(p.tag)); }
  static std::string colour_name(int rgb) { if (rgb < 0) return "None"; const int i = palette_of(rgb); return i >= 0 ? kPalName[i] : "Custom"; }
  Said profile_window() const {
    const ProfileFlow& f = u.flow;
    const std::vector<LobbyProfile>& list = u.store.list;
    const LobbyProfile* cur = f.current >= 0 && f.current < (int)list.size() ? &list[(size_t)f.current] : nullptr;
    std::vector<int> others;
    for (int i = 0; i < (int)list.size(); ++i) if (i != f.current) others.push_back(i);
    if (modal(LX0, 86, RX1, foot(), "PROFILE - " + whose())) {
      const float x0 = 66, y0 = 116, x1 = 246, y1 = 398;
      const Col col = member_col(cur ? cur->color : -1);
      k.rect(c, x0 + 2, y0 + 2, x1 - 2, y1 - 2, Col(col.r * 0.4f, col.g * 0.4f, col.b * 0.4f, 0.45f));
      k.line_box(c, x0, y0, x1, y1, Col(std::min(1.0f, col.r + 0.1f), std::min(1.0f, col.g + 0.1f), std::min(1.0f, col.b + 0.1f)), 7);
      text("PLAYING AS", x0 + 10, y0 + 13, 0.31f, 0.35f, Tx().col(kGreyC));
      if (cur) {
        if (cur->character >= 0) portrait(cur->character, cur->costume, x0 + 31, 164, 128, col, true);
        else logo(156, 236, 104);
        text(cur->name, x0 + 8, y0 + 34, 0.72f, 0.8f, Tx().box(x1 - x0 - 16).mid().fit().col(kGoldC));
        text(with_tag(*cur), x0 + 8, 316, 0.4f, 0.45f, Tx().box(x1 - x0 - 16).mid().fit());
        k.rect(c, x0 + 30, 331, x1 - 30, 336, col);
        text(cur->color >= 0 ? "Player colour: " + colour_name(cur->color) : std::string("The port's colours"), x0 + 8, 347, 0.34f, 0.39f, Tx().box(x1 - x0 - 16).mid().col(kGreyC));
      } else text("No profile yet", x0 + 8, y0 + 120, 0.5f, 0.56f, Tx().box(x1 - x0 - 16).mid().col(kGreyC));
      rows(x0 + 10, x1 - 10, 378, 24, 0.7f, {plain(cur ? "Edit profile" : "New profile")}, f.row == 0 ? 0 : -1, 0, 1);
      text("OTHER PROFILES ON THIS PC", 260, 122, 0.31f, 0.35f, Tx().col(kGreyC));
      const int n = (int)others.size() + 1, on = f.row - 1, top = std::clamp(on - 5, 0, std::max(0, n - 6));
      for (int i = top; i < n && i < top + 6; ++i) {
        const float y = 149 + (float)(i - top) * 43;
        if (i == (int)others.size()) { Row r = noted("+ New profile", "name, tag, colour...", kGreyC); r.right_w = 120; rows(258, 572, y, 24, 0.8f, {r}, on == i ? 0 : -1, 0, 1); continue; }
        const LobbyProfile& p = list[(size_t)others[(size_t)i]];
        k.rect(c, 260, y - 17, 570, y + 17, Col(0.05f, 0.05f, 0.08f, 0.9f));
        k.rect(c, 261, y - 16, 266, y + 16, member_col(p.color));
        k.line_box(c, 258, y - 19, 572, y + 19, Col(0.55f, 0.55f, 0.6f));
        if (p.character >= 0) own_face(p.character, p.costume, 290, y, 0.5f); else logo(290, y, 34);
        own_stock(p.character, p.costume, 316, y, 18);
        text(p.name, 340, y - 7, 0.48f, 0.54f, Tx().box(126).fit());
        bool playing = false;
        for (int o = 0; o < 4; ++o) {
          if (o == f.controller || u.store.last[o] != others[(size_t)i]) continue;
          bool live = false;
          for (const LobbyView::Member& q : v.group) live |= q.local >= 0 && q.controller == o && (q.local > 0 || f.controller >= 0);
          if (live) { playing = true; text("On controller " + std::to_string(o + 1), 480, y, 0.33f, 0.38f, Tx().box(82).right().fit().col(kGoldC)); break; }
        }
        text(with_tag(p), 340, y + 9, 0.33f, 0.38f, Tx().box(playing ? 134.0f : 180.0f).fit().col(kGreyC));
        if (on == i) cursor(258, y - 19, 572, y + 19);
      }
      more(260, 392, n > 6 && top + 6 >= n ? top : 0, n - top - 6);
    }
    const bool fresh = f.new_guest && !cur;
    return {fresh ? "Pick a profile to play as a guest." : "Choose a profile.",
            {{"A", f.row == 0 ? (cur ? "Edit" : "New") : f.row > (int)others.size() ? "New" : "Play as it"}, {"Y", "Delete"}, {"B", fresh ? "Cancel" : "Done"}}};
  }
  // What everyone sees of a profile: the shield, the port's plate, the emblem behind the percent.
  void preview(const LobbyProfile& d, float x, float y) const {
    const Col col = d.color >= 0 ? col_of(d.color) : kPort[0], shield = readable(col);
    text("EVERYONE SEES", x - 90, y, 0.31f, 0.35f, Tx().box(180).mid().col(kGreyC));
    k.blob(c, k.made.disc, x, y + 54, 42, shield.fade(0.9f));
    if (d.character >= 0) own_face(d.character, d.costume, x, y + 54, 0.88f); else logo(x, y + 54, 52);
    text("Shield", x - 60, y + 104, 0.32f, 0.37f, Tx().box(120).mid().col(kGreyC));
    k.rect(c, x - 64, y + 118, x + 64, y + 144, col.dark(0.65f));
    k.line_box(c, x - 66, y + 116, x + 66, y + 146, col);
    caps(d.name.empty() ? "Player" : d.name, x - 58, y + 131, 0.48f, 0.55f, Tx().box(116).mid().fit());
    text("Port colour", x - 60, y + 157, 0.32f, 0.37f, Tx().box(120).mid().col(kGreyC));
    if (d.character >= 0) {
      emblem(d.character, x, y + 204, 120, col);
      for (int i = 0; i < 4; ++i) own_stock(d.character, d.costume, x - 40 + (float)i * 20, y + 178, 17);
    }
    text("0%", x - 60, y + 205, 0.95f, 1.05f, Tx().box(120).mid());
    const bool lighter = std::max({col.r, col.g, col.b}) < 0.627f && d.color >= 0;
    text(d.color < 0 ? "None: the port's colours" : lighter ? "Lightened for the shield" : "Emblem behind the percent", x - 90, y + 248, 0.32f, 0.37f, Tx().box(180).mid().col(kGreyC));
  }
  void steps(int at) const {
    static const char* const name[5] = {"Name", "Tag", "Character", "Colour", "Rumble"};
    float x = RX1 + 2;
    for (const char* n : name) x -= 36 + wide(n, 0.36f);
    for (int i = 0; i < 5; ++i) {
      const bool done = i < at, now = i == at;
      k.blob(c, k.made.disc, x + 7, 98, 7.5f, done ? Col(1, 0.8f, 0.25f) : now ? Col(1, 0.55f, 0.1f) : Col(0.28f, 0.27f, 0.34f));
      text(std::to_string(i + 1), x, 97.7f, 0.32f, 0.36f, Tx().box(14).mid().col(done || now ? Col(0.08f, 0.04f, 0) : kGreyC));
      text(name[i], x + 18, 98, 0.36f, 0.42f, Tx().col(now ? kW : done ? kGoldC : kGreyC));
      x += 36 + wide(name[i], 0.36f);
    }
  }
  Said edit_window() const {
    const ProfileFlow& f = u.flow;
    const LobbyProfile& d = f.draft;
    if (modal(LX0, 86, RX1, foot(), "PROFILE - " + whose())) {
      std::vector<Row> it = {valued("Name", d.name, false), valued("Tag", d.tag.empty() ? "No tag" : name_tag::text(d.tag), true), valued("Character", d.character >= 0 ? kCharName[d.character] : "No default", false),
                             valued("Costume", d.character >= 0 ? "Costume " + std::to_string(m.own_place(d.character, d.costume) + 1) : "-", true), valued("Colour", colour_name(d.color), true)};
      it[4].swatch = true;
      it[4].swatch_rgb = d.color;
      static const char* const names[3] = {"Red", "Green", "Blue"};
      for (int i = 0; i < 3; ++i) {
        Row r = valued(names[i], "", true);
        r.channel = i;
        r.channel_value = d.color < 0 ? -1 : (d.color >> (16 - 8 * i)) & 255;
        it.push_back(r);
      }
      it.push_back(valued("Rumble", d.rumble ? "On" : "Off", true));
      {
        std::string song = d.victory.empty() ? "None" : "Missing song";
        for (const auto& s : f.songs) if (s.first == d.victory) song = s.second;
        it.push_back(valued("Victory song", song, true));
      }
      Row done = plain("Done");
      done.gold = true;
      it.push_back(done);
      rows(68, 378, over_select() ? 122.0f : 120.0f, over_select() ? 29.0f : 27.5f, 0.8f, it, f.edit_row, f.edit_row >= 10 ? 1 : 0, 10, 118);   // (eleven rows, ten in view)
      preview(d, 486, 122);
    }
    static const char* const say[11] = {"Name the profile.", "Choose a name tag.", "Choose a character.", "Choose a costume.", "Choose a colour.", "Mix the colour.", "Mix the colour.", "Mix the colour.",
                                      "Turn the Rumble feature on or off.", "The song everyone hears when you win.", "Save the profile."};
    return {say[std::clamp(f.edit_row, 0, 10)], {{"A", f.edit_row == 1 ? "Tags" : f.edit_row == 4 ? "Colours" : f.edit_row == 8 ? "Rumble" : f.edit_row == 10 ? "Done" : "Choose"}, {"START", "Done"}, {"B", "Done"}}};
  }
  // The event list on the left, the one under the cursor on the right.
  Said events_window() const {
    const std::vector<EventRow>& list = event_rows();
    if (modal(LX0, 86, RX1, 409, "WHAT IT OPENS", std::to_string(practice::kEvents) + " events")) {
      const int n = (int)list.size(), at = std::clamp(u.prac_event, 0, n - 1), shown = 13, top = at < 3 ? 0 : first_row(at, shown, n);
      std::vector<Row> it;
      for (const EventRow& q : list) {
        Row r = noted(q.event < 0 ? "Event list: pick each time" : practice::event(q.event).name, q.event == u.prac.event ? "Chosen" : "", kGoldC);
        r.heading = q.heading;
        r.right_w = 44;
        it.push_back(r);
      }
      rows(66, 322, 124, 20.6f, 0.62f, it, at, top, shown);
      more(68, 396, top, n - top - shown);
      k.rect(c, 331, 116, 332, 399, Col(0.6f, 0.6f, 0.64f, 0.6f));
      const practice::Event* e = list[(size_t)at].event < 0 ? nullptr : &practice::event(list[(size_t)at].event);
      auto mid = [&](const std::string& t, float y, float sx, float sy, const Col& col) { text(t, 340, y, sx, sy, Tx().box(236).mid().fit().col(col)); };
      mid(e ? e->name : "Event list", 130, 0.62f, 0.7f, kGoldC);
      const std::vector<std::string> said = lines(e ? e->text : "Every event, to pick from each time you practise.", 0.42f, 230);
      for (size_t i = 0; i < said.size() && i < 3; ++i) mid(said[i], 154 + (float)i * 16, 0.42f, 0.48f, kW);
      you_and_rival(e, e && e->opponent == practice::kNoOpponent ? 415.0f : 352.0f, 478, 212, 112, 0.4f, 19, 56);
      const LobbyView::Member* me = mine();
      if (me && me->character >= 0 && !practice::can_play(e, me->character)) mid(std::string(kCharName[me->character]) + " can't play this one.", 372, 0.34f, 0.4f, Col(1, 0.6f, 0.4f));
      mid(!e ? "Then the characters and the stage." : e->stage ? "You pick the stage." : "It has its own stage.", 388, 0.36f, 0.42f, kGreyC);
    }
    return {"Choose the event.", {{"A", "Choose"}, {"L / R", "Next group"}, {"B", "Back"}}};
  }
  // The three ways on the left, who that is now on the right.
  Said opponent_window() const {
    const practice::Settings& s = u.prac;
    const practice::Event* e = chosen_event(s);
    const int at = std::clamp(u.prac_opponent, 0, 2);
    if (modal(LX0, 86, RX1, 409, "OPPONENT")) {
      static const char* const say[3] = {"You pick them on the character select, each time you practise.", "The character your last opponent in a lobby match played.",
                                         "Always the character you choose here, in its costume."};
      std::vector<Row> it;
      for (int i = 0; i < 3; ++i) { it.push_back(noted(kOpponentWay[i], i == (int)s.opponent ? "Chosen" : "", kGoldC)); it.back().right_w = 60; }
      rows(68, 372, 140, 40, 0.88f, it, at, 0, 3);
      const std::vector<std::string> said = lines(say[at], 0.44f, 296);
      for (size_t i = 0; i < said.size(); ++i) text(said[i], 74, 256 + (float)i * 17, 0.44f, 0.5f);
      if (e && e->opponent != practice::kPickOpponent) {
        const std::vector<std::string> own = lines(std::string(e->name) + (e->opponent == practice::kNoOpponent ? " has no opponent" : " brings its own opponent") + ": this is used for the other events.", 0.38f, 296);
        for (size_t i = 0; i < own.size(); ++i) text(own[i], 74, 346 + (float)i * 15, 0.38f, 0.44f, Tx().col(kGreyC));
      }
      const practice::Fighter none, &q = at == 2 ? s.set : at == 1 ? s.last : none;
      fighter_card(422, 122, 196, q.character, q.costume, Col(0.42f, 0.42f, 0.48f), q.character >= 0 ? kCharName[q.character] : "You pick",
                   at == 1 ? (q.character < 0 ? std::string("nobody fought yet") : q.name.empty() ? std::string("last fought") : "last fought: " + q.name)
                   : at == 2 ? "costume " + std::to_string(q.costume + 1) : std::string("each time"), 0.4f, 19, 98);
    }
    return {"Choose the opponent.", {{"A", at == 2 ? "Pick character" : "Choose"}, {"B", "Back"}}};
  }
  // The save's name tags on the left, on the right what the player's port shows with the one under the cursor.
  Said tag_window() const {
    const ProfileFlow& f = u.flow;
    const LobbyProfile& d = f.draft;
    if (modal(LX0, 86, RX1, foot(), f.walking ? new_title() : "TAG - " + whose())) {
      if (f.walking) steps(1);
      std::vector<Row> it = {plain("No tag")};
      for (const std::string& t : f.tags) it.push_back(plain(name_tag::text(t)));
      it.push_back(plain("Name Entry"));
      it.back().gold = true;
      const int n = (int)it.size(), top = first_row(f.tag_row, 8, n), tags = n - 2;
      rows(66, 350, 128, 30, 0.86f, it, f.tag_row, top, 8);
      more(70, 382, top, n - top - 8);
      const int ctrl = std::clamp(f.controller >= 0 ? f.controller : m.home_controller_, 0, 3);
      const Col col = d.color >= 0 ? col_of(d.color) : kPort[ctrl], soft(0.78f, 0.78f, 0.85f);
      const float x0 = 462 - (170.0f * 136 / 188 + 8) / 2;
      float x1 = 2 * 462 - x0;
      if (d.character >= 0) portrait(d.character, d.costume, x0, 122, 170, col, true);
      else { k.rect(c, x0 + 1, 123, x1 - 1, 299, col.dark(0.42f)); logo(462, 200, 96); k.line_box(c, x0, 122, x1, 300, col, 5); }
      k.rect(c, x0 + 10, 272, x1 - 10, 292, Col(0.05f, 0.05f, 0.08f));
      k.line_box(c, x0 + 8, 270, x1 - 8, 294, Col(0.75f, 0.75f, 0.8f));
      const bool on_tag = f.tag_row > 0 && f.tag_row <= tags;
      text(on_tag ? it[(size_t)f.tag_row].name : d.name.empty() ? std::string("Player") : d.name, x0 + 14, 282, 0.5f, 0.56f, Tx().box(x1 - x0 - 28).mid().fit());
      text(on_tag ? "Your port has this tag as soon as" : f.tag_row ? "Make a new tag." : "Your port shows the profile's name.", 364, 322, 0.4f, 0.45f, Tx().box(206).mid().fit().col(soft));
      if (on_tag) text("you sit down with this profile.", 364, 338, 0.4f, 0.45f, Tx().box(206).mid().fit().col(soft));
    }
    return {"Choose a name tag.", {{"A", f.walking ? "Next" : "Choose"}, {"B", "Back"}}};
  }
  Said chars_window() const {
    const bool phillip = a.window == WTourChars, rival = phillip || a.window == WOpponentChar;   // a tournament's Phillip; practice's Set character
    LobbyProfile pick;
    pick.character = u.prac_pick.character;
    pick.costume = u.prac_pick.costume;
    ProfileFlow grid;
    grid.char_cursor = u.prac_grid;
    if (phillip) { pick.character = u.tour.phil.character; pick.costume = u.tour.phil.costume; grid.char_cursor = u.tour.phil_grid; }
    const ProfileFlow& f = rival ? grid : u.flow;
    const LobbyProfile& d = rival ? pick : f.draft;
    if (modal(LX0, 86, RX1, foot(), phillip ? "CHARACTER - PHILLIP" : rival ? "OPPONENT" : f.walking ? new_title() : "CHARACTER - " + whose())) {
      if (f.walking) steps(2);
      const float x0 = 64, cw = 512.0f / 9, y0 = 114, ch = 4.75f / TourKit::kPx;
      cells(x0, y0, x0 + 512, y0 + ch * 3, 9, 3);
      for (int i = 0; i < kGridCells; ++i) {
        const float x = x0 + cw * ((float)(i % 9) + 0.5f), y = y0 + ch * ((float)(i / 9) + 0.5f);
        if (kGrid[i] >= 0) { face(kGrid[i], 0, x, y, 0.7f); continue; }
        text("No", x - 28, y - 7, 0.36f, 0.42f, Tx().box(56).mid().col(kGreyC));
        text("default", x - 28, y + 7, 0.36f, 0.42f, Tx().box(56).mid().col(kGreyC));
      }
      const int at = std::clamp(f.char_cursor, 0, kGridCells - 1), q = kGrid[at];
      cursor(x0 + cw * (float)(at % 9), y0 + ch * (float)(at / 9), x0 + cw * (float)(at % 9 + 1), y0 + ch * (float)(at / 9 + 1));
      const Col col = rival ? Col(0.42f, 0.42f, 0.48f) : d.color >= 0 ? col_of(d.color) : kPort[std::clamp(f.controller, 0, 3)];
      if (q >= 0) {
        const float x = portrait(q, d.costume, 74, 267, 124, col, !rival) + 18;
        // A profile's go on through the costumes the player added; ten at a time.
        std::vector<int> list;
        if (rival) for (int i = 0; i < costumes(q); ++i) list.push_back(i);
        else list = m.own_costumes(q);
        const int count = (int)list.size(), now = rival ? d.costume : m.own_place(q, d.costume), first = first_row(now, 10, count);
        auto icon = [&](int costume, float X, float Y, float alpha) { if (rival) stock(q, costume, X, Y, 24, alpha); else own_stock(q, costume, X, Y, 24, alpha); };
        text(kCharName[q], x, 287, 0.78f, 0.86f, Tx().box(560 - x).fit());
        icon(d.costume, x, 317, 1);
        text("Costume " + std::to_string(now + 1) + " of " + std::to_string(count), x + 32, 316.5f, 0.46f, 0.52f, Tx().col(kPale));
        for (int i = first; i < count && i < first + 10; ++i) {
          const float X = x + 6 + (float)(i - first) * 38, Y = 358;
          const bool on = i == now;
          k.rect(c, X - 4, Y - 15, X + 28, Y + 15, on ? col.dark(0.5f) : Col(0.05f, 0.05f, 0.08f));
          k.line_box(c, X - 5, Y - 16, X + 29, Y + 16, on ? kW : Col(0.4f, 0.4f, 0.45f));
          icon(list[(size_t)i], X, Y, on ? 1 : 0.72f);
          if (on) cursor(X - 5.5f, Y - 16.5f, X + 29.5f, Y + 16.5f);
        }
      } else {
        logo(320, 302, 72);
        text("No default character", 74, 346, 0.6f, 0.68f, Tx().box(492).mid());
        text("You pick each time.", 74, 368, 0.44f, 0.5f, Tx().box(492).mid().col(kGreyC));
      }
    }
    return {phillip ? "Choose a character." : rival ? "Choose the opponent." : "Choose a character.", {{"A", "Choose"}, {"X / Y", "Costume"}, {"B", "Back"}}};
  }
  // Melee's Rumble screen's controller (mnvibration.c) for one player: it rattles while rumble is on; under it OFF or ON.
  Said rumble_window() const {
    const ProfileFlow& f = u.flow;
    const LobbyProfile& d = f.draft;
    if (modal(LX0, 86, RX1, foot(), f.walking ? new_title() : "RUMBLE - " + whose())) {
      if (f.walking) steps(4);
      const Col line(0.62f, 0.62f, 0.66f), soft(0.78f, 0.78f, 0.85f);
      k.image(c, k.controller_word(), 148 - 168 * 0.43f, 117, 148 + 168 * 0.43f, 131, line);
      k.rect(c, 72, 136, 224, 396, Col(0.03f, 0.03f, 0.06f, 0.9f));
      k.frame(c, k.picture(1, 4, 17), 70, 134, 226, 398, 15.3f, 10.2f, 0.40625f, 0.34375f, line);
      const int ctrl = std::clamp(f.controller >= 0 ? f.controller : m.home_controller_, 0, 3);
      const long since = a.tk - f.rumble_tk;
      Play p;
      p.at(TourKit::wx(148), TourKit::wy(214), 0.1f).scale(2.4f, 2.4f, 1);
      p.joint_f = {{1, d.rumble ? (float)(a.tk % 15) : 0.0f}, {2, since >= 0 && since < 2 ? 20.0f : d.rumble ? 1.0f : 0.0f}, {3, (float)(ctrl + 1)}};
      p.mesh_rgb.push_back({1, 0, readable(d.color >= 0 ? col_of(d.color) : kPort[ctrl])});
      k.draw(c, 5, 0, p);
      rows(240, 572, 170, 30, 0.86f, {valued("Rumble", d.rumble ? "On" : "Off", true)}, f.rumble_row == 0 ? 0 : -1, 0, 1, 132);
      text("Your controller rumbles while you play as", 244, 206, 0.4f, 0.45f, Tx().box(320).fit().col(soft));
      text("this profile, whichever controller you use.", 244, 222, 0.4f, 0.45f, Tx().box(320).fit().col(soft));
      Row done = plain(f.walking ? "Save profile" : "Done");
      done.gold = true;
      rows(240, 572, 352, 30, 0.86f, {done}, f.rumble_row == 1 ? 0 : -1, 0, 1);
    }
    const char* const last = f.walking ? "Save" : "Done";
    return {"Turn the Rumble feature on or off.", {{"A", f.rumble_row == 0 ? "On / Off" : last}, {"START", last}, {"B", "Back"}}};
  }
  Said colour_window() const {
    const ProfileFlow& f = u.flow;
    const LobbyProfile& d = f.draft;
    if (modal(LX0, 86, RX1, foot(), f.walking ? new_title() : "COLOUR - " + whose())) {
      if (f.walking) steps(3);
      const Col soft(0.78f, 0.78f, 0.85f);
      text("One colour for your shield, your port and the emblem", 70, 123, 0.38f, 0.43f, Tx().box(340).fit().col(soft));
      text("behind your percent. Everyone sees it.", 70, 138, 0.38f, 0.43f, Tx().col(soft));
      text("PRESETS", 70, 159, 0.31f, 0.35f, Tx().col(kGreyC));
      const int p = d.color < 0 ? -1 : palette_of(d.color);
      for (int i = -1; i < 10; ++i) {
        const float x = 70 + (float)(i + 1) * 31, y = 170;
        const bool on = i < 0 ? d.color < 0 : i == p;
        if (i >= 0) {
          k.rect(c, x, y, x + 26, y + 26, col_of(rgb_of(kPalette[i])));
          k.rect(c, x + 1, y + 1, x + 25, y + 9, Col(1, 1, 1, 0.22f));
          k.rect(c, x + 1, y + 18, x + 25, y + 25, Col(0, 0, 0, 0.2f));
        } else {
          k.rect(c, x, y, x + 26, y + 26, Col(0.05f, 0.05f, 0.08f));
          k.stroke(c, {{x + 4, y + 22}, {x + 22, y + 4}}, 5, Col(0.9f, 0.2f, 0.2f));
        }
        k.line_box(c, x - 1.5f, y - 1.5f, x + 27.5f, y + 27.5f, on ? kW : Col(0.4f, 0.4f, 0.45f));
        if (on && f.colour_row == 0) cursor(x - 2.5f, y - 2.5f, x + 28.5f, y + 28.5f);
        else if (on) k.line_box(c, x - 3.5f, y - 3.5f, x + 29.5f, y + 29.5f, Col(1, 0.8f, 0.3f));
      }
      text(d.color < 0 ? "None: the port's colours" : colour_name(d.color), 70, 209, 0.42f, 0.48f, Tx().col(f.colour_row == 0 ? kGoldC : kW));
      static const char* const names[3] = {"Red", "Green", "Blue"};
      for (int i = 0; i < 3; ++i) {
        const float y = 239 + (float)i * 36;
        const bool on = f.colour_row == i + 1;
        const int value = d.color < 0 ? -1 : (d.color >> (16 - 8 * i)) & 255;
        plate(66, y, 350, 0.86f, on, 72, 280);
        caps(names[i], 84, y, 0.48f, 0.54f, Tx().box(43).fit());
        channel(146, 338, y, 11, i, value);
        arrows(138, 346, y, on, on && a.arrow_l > 0, on && a.arrow_r > 0);
        text(value < 0 ? std::string("-") : std::to_string(value), 356, y + 0.45f, 0.44f, 0.5f, Tx().box(32).mid());
      }
      Row done = plain(f.walking ? "Next" : "Done");
      done.gold = true;
      rows(66, 416, 352, 30, 0.86f, {done}, f.colour_row == 4 ? 0 : -1, 0, 1);
      preview(d, 498, 124);
      text("Hold L or R: bigger steps", 70, 386, 0.33f, 0.38f, Tx().col(kGreyC));
    }
    return {"Choose your colour.", {{"A", f.colour_row == 4 && !f.walking ? "Done" : "Next"}, {"START", f.walking ? "Next" : "Done"}, {"B", "Back"}}};
  }

  // ---------------------------------------------------------------- Connecting
  // This PC: Tournament's own screen frame in small, this player in it.
  void screen(float x, float y, const LobbyView::Member* me) const {
    const float w = 57, h = 43;
    k.rect(c, x - 9, y + 36, x + 9, y + 52, Col(0.18f, 0.16f, 0.2f));
    k.rect(c, x - 24, y + 51, x + 24, y + 55, Col(0.32f, 0.29f, 0.36f));
    k.rect(c, x - w + 1, y - h + 3, x + w - 1, y + h - 3, Col(0.02f, 0.05f, 0.2f));
    const Texture letters = k.picture(1, 5, 1);
    const float o = (float)(a.tk % 120) / 120;
    for (int i = -1; i < 4; ++i)
      for (int j = 0; j < 4; ++j) {
        const float X = x - w + 12 + ((float)i + o) * 24, Y = y - h + 11 + (float)j * 18, X0 = std::max(X, x - w + 11), X1 = std::min(X + 20, x + w - 11);
        if (X1 > X0) k.image(c, letters, X0, Y, X1, Y + 14, Col(0.25f, 0.45f, 1, 0.4f), (X0 - X) / 20, 0, (X1 - X) / 20, 1);
      }
    if (me && me->character >= 0) own_face(me->character, me->costume, x, y + 3, 0.62f);
    else {
      k.blob(c, k.made.glow, x, y + 3, 34, Col(0.45f, 0.7f, 1, 0.3f + 0.15f * (0.5f + 0.5f * std::sin((float)a.tk * 0.05f))), true);
      logo(x, y + 3, 46, Col(0, 0, 0, 0.55f));
      logo(x, y + 2, 45);
    }
    Play p;
    p.frame(20).at(TourKit::wx(x), TourKit::wy(y), 0).scale(0.19f, 0.19f, 1).colour(Col(2, 2, 2));
    p.hide = {6, 11, 12, 13, 14, 15, 16, 17};
    k.draw(c, 1, 4, p);
  }
  std::pair<float, float> along_line(float t) const { return along(k.line.path, t); }
  Said connect_window() const {
    const int st = std::max(1, a.connect), q = a.connect_t;
    static const char* const titles[5] = {"", "CONNECTING", "CONNECTED", "REFUSED", "CONNECTION FAILED"};
    static const char* const heads[5] = {"", "Please wait.", "Welcome!", "You can't join that lobby.", "No connection."};
    const Said said{heads[st], st == 1 ? Hints{{"B", "Cancel"}} : st == 2 ? Hints{{"A", "Enter now"}} : st == 3 ? Hints{{"A", u.connect_create ? "Change the lobby" : u.connect_home ? "Choose another" : "Enter another code"}, {"B", "Back"}} : Hints{{"A", "Try again"}, {"B", "Back"}}};
    if (!modal(70, 86, 570, 409, titles[st])) return said;
    if (!u.connect_create) text("CODE  " + u.code, 420, 98, 0.42f, 0.46f, Tx().box(138).right().col(kGoldC));
    const float px = 150, gx = 482, gy = 204, gr = 60;
    const LobbyView::Member* me = nullptr;
    LobbyView::Member home;
    for (const LobbyView::Member& g : v.group) if (g.local == 0) me = &g;
    if (!me || me->character < 0)   // the lobby hasn't answered: this PC's profile
      if (const LobbyProfile* p = m.home_profile()) { home.character = p->character; home.costume = p->costume; me = &home; }
    const Col ice(0.8f, 0.93f, 1);
    const TourKit::Line& L = k.line;
    using Amount = std::function<float(float)>;
    auto track = [&](const Amount& f) {
      static const Col kT[4] = {Col(0, 0, 0), Col(0.047f, 0.122f, 0.322f), Col(0.09f, 0.204f, 0.494f), Col(0.184f, 0.341f, 0.722f)};
      for (int i = 0; i < 4; ++i) k.strip(c, L.track[i], kT[i], false, f);
    };
    auto core = [&](const Col& col, const Amount& f) { k.strip(c, L.core[0], col, false, f); k.strip(c, L.core[1], col, false, f); };
    auto lit = [&](const Col& col, const Amount& f, float strength, const Amount& g) {
      k.strip(c, L.glow, col.fade(strength), true, g);
      core(col, f);
      k.strip(c, L.hot, Col(1, 1, 1, 0.95f), false, f);
    };
    auto runner = [&](float x, float y, float alpha, float angle) {
      k.blob(c, k.made.glow, x, y, 26, Col(0.4f, 0.7f, 1, 0.85f * alpha), true);
      k.blob(c, k.made.disc, x, y, 13.5f, Col(0.75f, 0.9f, 1, alpha));
      k.turned(c, m.own_picture(c, false, me ? me->character : -1, me ? me->costume : 0), x, y, 9, angle, Col(1, 1, 1, alpha));
    };
    auto spark_arc = [&](float x, float y, float angle, float len, int seed, float alpha) {   // a small discharge, its ends tapering
      std::vector<std::pair<float, float>> p;
      for (int i = 0; i <= 5; ++i) {
        const float r = i && i < 5 ? std::sin((float)seed * 12.9898f + (float)i * 78.233f) * 43758.5453f : 0.0f;
        const float j = i && i < 5 ? (r - std::floor(r) - 0.5f) * len * 0.42f : 0.0f;
        p.push_back({x + std::cos(angle) * len * (float)i / 5 - std::sin(angle) * j, y + std::sin(angle) * len * (float)i / 5 + std::cos(angle) * j});
      }
      k.stroke(c, p, 8, Col(0.72f, 0.88f, 1, alpha), 0, 1, true, &k.made.arc);
    };
    constexpr int N = 60;   // the icon's way along the line
    const float hum = 0.9f + 0.1f * std::sin((float)q * 0.21f), fq = (float)q;
    // Farthest back: the two lights and the pulses.
    k.blob(c, k.made.glow, px, gy - 4, 92, Col(0.25f, 0.5f, 1, st < 3 ? 0.3f : 0.18f), true);
    k.blob(c, k.made.glow, gx, gy, gr * 1.75f, st == 2 ? Col(0.45f, 0.75f, 1, 0.75f) : st == 1 ? Col(0.2f, 0.45f, 1, 0.55f) : Col(0.2f, 0.3f, 0.6f, 0.22f), true);
    if (st == 1 && q >= N) {
      const float h = (float)(q % N) / N, e = 1 - (1 - h) * (1 - h);
      k.blob(c, k.made.ring, gx, gy, gr * (1.08f + 0.36f * e), Col(0.45f, 0.72f, 1, 0.6f * (1 - h)), true);
    }
    if (st == 2) for (int i = 0; i < 2; ++i) { const float h = (float)((q + i * 42) % 84) / 84; k.blob(c, k.made.ring, gx, gy, gr * (1.08f + 0.75f * h), Col(0.7f, 0.88f, 1, 1 - h), true); }
    // Then the line and what runs on it.
    if (st == 1) {
      track([](float) { return 1.0f; });
      const float p = (float)(q % N) / N, h2 = q >= N ? 460 + p * 290 : 1e4f;
      const auto h = along_line(p);
      auto trail = [](float H, float x) { return x > H ? 0.0f : std::pow(1 - std::min(1.0f, (H - x) / 88), 1.6f); };
      lit(Col(0.34f, 0.62f, 1), [&](float x) { return std::max(trail(h.first, x), trail(h2, x)); }, 0.95f, [&](float x) {
        const float at = h.first - 6;
        return std::max(std::pow(1 - std::min(1.0f, std::fabs(at - x) / (x > at ? 26.0f : 94.0f)), 1.7f), trail(h2, x));
      });
      runner(h.first, h.second, 1, 0);
    } else if (st == 2) {
      track([](float) { return 1.0f; });
      const float w = smooth(0, 16, fq), g = 150 + smooth(0, 34, fq) * 330;
      lit(Col(0.55f, 0.82f, 1), [&](float) { return w; }, hum, [&](float) { return w; });
      if (q < 40) {
        k.strip(c, L.glow, Col(1, 0.8f, 0.25f), true, [&](float x) { return std::exp(-std::pow((x - g) / 26, 2.0f)); });
        core(Col(1, 0.86f, 0.4f), [&](float x) { return std::exp(-std::pow((x - g) / 20, 2.0f)); });
      }
    } else if (st == 3) {
      track([](float) { return 1.0f; });
      const float in = smooth(0, 18, fq);
      const Amount blue = [&](float x) { return (1 - smooth(330, 408, x)) * in; };
      lit(Col(0.36f, 0.58f, 1), blue, 0.8f * hum, blue);
      const int q3 = q - 51;
      const float heat = q3 < 0 ? 0.55f : 0.55f + 0.45f * std::pow(1 - (float)((q3 + 28) % 72) / 72, 2.0f);
      k.strip(c, L.glow, Col(1, 0.22f, 0.2f), true, [&](float x) { return smooth(338, 412, x) * in; });
      core(Col(1, 0.36f, 0.32f), [&](float x) { return smooth(338, 412, x) * heat * in; });
      const float kk = q3 < 0 ? 0 : (float)(q3 % 72) / 72;   // knocking at the bar
      const float b = q3 < 0 ? -0.855f * (1 - fq / 51) : kk < 0.42f ? -0.17f * smooth(0, 0.42f, kk) : kk < 0.6f ? -0.17f + 0.17f * std::pow((kk - 0.42f) / 0.18f, 2.0f) : -0.03f * std::sin((kk - 0.6f) / 0.4f * kPi);
      const auto r = along_line(0.855f + b);
      runner(r.first, r.second, 1, 0);
      if (kk > 0.58f && kk < 0.78f) {
        const float h = (kk - 0.58f) / 0.2f;
        const auto e = along_line(0.88f);
        k.blob(c, k.made.spark, e.first + 3, e.second, 10 + 9 * h, Col(1, 0.75f, 0.4f, 1 - h), true);
        for (int i = 0; i < 3; ++i) spark_arc(e.first + 3, e.second, 2.2f + (float)i * 1.1f, 13 + 8 * h, i + (q >> 2), 1 - h);
      }
    } else {
      const float mid = along_line(0.5f).first, l0 = mid - 9, r0 = mid + 9, open = smooth(0, 12, fq), on = smooth(0, 18, fq);
      const float fl = (0.72f + 0.28f * std::fabs(std::sin(fq * 0.37f) * std::sin(fq * 0.13f + 1))) * on;
      track([&](float x) { return 1 - open * (1 - (x < mid ? 1 - smooth(l0 - 6, l0 + 2, x) : smooth(r0 - 2, r0 + 6, x))); });
      // The live side dims towards the break and flickers; the far side has a last faint trace.
      lit(Col(0.36f, 0.58f, 1), [&](float x) { return (1 - smooth(l0 - 46, l0 + 1, x) * 0.55f) * (1 - smooth(l0 - 5, l0 + 2, x)) * fl; }, 0.85f,
          [&](float x) { return (1 - smooth(l0 - 52, l0 + 12, x)) * fl; });
      k.strip(c, L.glow, Col(0.3f, 0.5f, 1, 0.25f * fl), true, [&](float x) { return smooth(r0 - 14, r0 + 20, x) * (1 - smooth(r0 + 20, r0 + 80, x)); });
      auto y_at = [&](float x) {
        for (size_t i = 1; i < L.path.size(); ++i)
          if (x <= L.path[i].first) return L.path[i - 1].second + (L.path[i].second - L.path[i - 1].second) * (x - L.path[i - 1].first) / (L.path[i].first - L.path[i - 1].first);
        return gy;
      };
      const float ax = l0, ay = y_at(l0), bx = r0, by = y_at(r0);
      // The icon: along the line at one speed to where it ends, then on through the air with the speed it left with
      // (gravity from the first frame off, the sideways part dying away), turning as it falls.
      constexpr float V = 1.0f / 112;
      float lo = 0, hi = 1;
      for (int i = 0; i < 24; ++i) { const float h = (lo + hi) / 2; (along_line(h).first < l0 ? lo : hi) = h; }
      const float T = lo / V;
      const int n = q % (int)std::ceil(T + 104);
      const float t = (float)n - T;
      const int since = t >= 0 ? (int)t % 58 : 99, z = q >> 2;
      k.blob(c, k.made.glow, ax, ay, 15, Col(0.5f, 0.75f, 1, 0.75f * fl), true);
      k.blob(c, k.made.glow, bx, by, 10, Col(0.4f, 0.6f, 1, 0.35f * fl), true);
      if (since < 22) {
        const float alpha = 1 - (float)since / 22;
        for (int i = 0; i < 4; ++i) spark_arc(ax, ay, -1.9f + (float)i * 1.05f + (float)(z % 3) * 0.3f, 11 + (float)((z * 7 + i * 5) % 9), z + i, alpha);
        if (since < 9) spark_arc(ax, ay, std::atan2(by - ay, bx - ax), std::hypot(bx - ax, by - ay), z + 9, alpha);
        k.blob(c, k.made.spark, ax, ay, 7 + (float)since * 0.35f, Col(0.75f, 0.9f, 1, alpha), true);
      }
      if (t < 0) { const auto r = along_line((float)n * V); runner(r.first, r.second, 1, 0); }
      else {
        const auto e = along_line(lo), d = along_line(lo - V);
        const float alpha = 1 - smooth(44, 72, t);
        if (alpha > 0) runner(e.first + (e.first - d.first) * 11 * (1 - std::exp(-t / 11)), e.second + (e.second - d.second) * t + 0.1f * t * t, alpha, 0.0016f * t * t);
      }
    }
    // In front of it: this PC and the globe, once round in 90 seconds.
    screen(px, gy - 4, me);
    k.globe(c, gx, gy, gr, 0.6f + (float)(a.tk - a.connect_since) * kPi * 2 / 5400, st > 2 ? 0.42f : 1, st == 1 ? 0.62f + 0.12f * std::sin(fq * 0.026f) : st == 2 ? 0.85f : 0.12f);
    k.blob(c, k.made.ring, gx, gy, gr * 1.1f, st == 2 ? Col(0.9f, 0.97f, 1) : st == 3 ? Col(0.9f, 0.2f, 0.2f) : st == 4 ? Col(0.3f, 0.33f, 0.45f) : Col(0.35f, 0.6f, 1));
    if (st < 3 && k.made.glow) c.image(k.made.glow, gx - 40, gy - 50, gx + 8, gy - 20, 0, 0, 1, 1, Col(1, 1, 1, 0.5f).c(), Blend::MaskAdd);
    if (st == 2) {   // the tick
      const float in = std::min(1.0f, fq / 9), r = 17 * (in < 1 ? 1.5f - 0.5f * in : 1), t = std::clamp((fq - 6) / 14, 0.0f, 1.0f);
      k.blob(c, k.made.disc, gx + 44, gy - 42, r + 4, Col(0, 0, 0, in));
      k.blob(c, k.made.disc, gx + 44, gy - 42, r, Col(1, 0.8f, 0.2f, in));
      const std::vector<std::pair<float, float>> tick = {{gx + 36, gy - 42}, {gx + 42, gy - 35}, {gx + 53, gy - 49}};
      k.stroke(c, tick, 8, Col(0, 0, 0), 0, t);
      k.stroke(c, tick, 5, kW, 0, t);
    } else if (st == 3) {   // the bar, and the door's Out on the globe
      const float bx = 415, in = std::min(1.0f, fq / 8), z = 26 * 1.25f * (in < 1 ? 2.2f - 1.2f * in : 1);
      k.blob(c, k.made.glow, bx, gy, 44, Col(1, 0.15f, 0.12f, 0.35f), true);
      k.rect(c, bx - 9, gy - 46, bx + 9, gy + 46, Col(0, 0, 0));
      k.rect(c, bx - 7, gy - 44, bx + 7, gy + 44, Col(0.62f, 0.1f, 0.14f));
      k.line_box(c, bx - 9, gy - 46, bx + 9, gy + 46, Col(1, 0.4f, 0.4f));
      k.blob(c, k.picture(4, 12, 13), gx, gy, z, Col(1, 1, 1, in));
    } else if (st == 4) text("?", gx - 40, gy - 1, 1.7f, 1.9f, Tx().box(80).mid().col(Col(0.85f, 0.9f, 1)));
    text(u.connect_create && st == 1 ? "YOUR LOBBY" : "THIS PC", px - 60, gy + 66, 0.33f, 0.38f, Tx().box(120).mid().col(kGreyC));
    text("ONLINE", gx - 60, gy + 79, 0.36f, 0.42f, Tx().box(120).mid().col(st == 2 ? ice : st == 3 ? Col(1, 0.55f, 0.55f) : st == 4 ? kDim : Col(0.62f, 0.77f, 1)));
    static const char* const say[5] = {"", "Connecting to the lobby...", "Connected!", "The lobby said no", "Couldn't reach the lobby"};
    text(say[st], 90, 311, 0.8f, 0.86f, Tx().box(460).mid().fit().col(st == 2 ? kGoldC : st > 2 ? Col(1, 0.42f, 0.42f) : kW));
    std::string sub = u.connect_why;
    if (st == 1) sub = u.connect_create ? "Making your lobby. It opens as soon as YouGame answers." : "You'll be in as soon as the lobby answers.";
    if (st == 2) sub = "Entering " + (v.settings.name.empty() ? std::string("the lobby") : v.settings.name) + " - " + std::to_string(v.players.size()) + (v.players.size() == 1 ? " player." : " players.");
    text(sub, 90, 336, 0.4f, 0.46f, Tx().box(460).mid().fit().col(kPale));
    if (st < 3) {
      static const char* const step[3] = {"Find the lobby", "Join", "Ready"};
      const int done = st == 2 ? 3 : q > 90 ? 1 : 0;
      float x = 320;
      for (const char* s : step) x -= (wide(s, 0.38f) + 38) / 2;
      for (int i = 0; i < 3; ++i) {
        const bool d = i < done, now = i == done;
        if (now) k.draw(c, 1, 1, Play().frame((float)a.ring).at(TourKit::wx(x + 9) - 9.7f, TourKit::wy(371), 0.1f).scale(0.5f, 0.5f, 1));
        else {
          k.blob(c, k.made.disc, x + 9, 371, 8, d ? Col(1, 0.8f, 0.25f) : Col(0.28f, 0.27f, 0.34f));
          if (d) k.stroke(c, {{x + 5, 371}, {x + 8.5f, 374.5f}, {x + 14, 367}}, 3.4f, Col(0.1f, 0.06f, 0));
        }
        text(step[i], x + 22, 370.6f, 0.38f, 0.44f, Tx().col(d ? kGoldC : now ? kW : kDim));
        x += wide(step[i], 0.38f) + 38;
      }
    } else {
      static const char* const why[2][2] = {{"It can also be full or closed to joining,", "or its owner removed you."},
                                            {"Check this PC's internet connection, then try again.", "If it keeps failing, the lobby server may be down."}};
      k.rect(c, 112, 354, 528, 396, Col(0, 0, 0, 0.6f));
      k.line_box(c, 110, 352, 530, 398, Col(0.45f, 0.45f, 0.5f));
      for (int i = 0; i < 2; ++i) text(why[st - 3][i], 118, 366 + (float)i * 17, 0.38f, 0.43f, Tx().box(404).mid().fit().col(Col(0.78f, 0.78f, 0.85f)));
    }
    return said;
  }

#include "lobby_tour_draw.inc"
#include "lobby_home_draw.inc"

  // ---------------------------------------------------------------- the hints for where the cursor is
  Hints main_hints() const {
    if (u.main_row != 3) return {{"A", "Select"}, {"B", "Back"}};
    Hints h;
    const bool add = u.group_col >= (int)v.group.size();
    if (add) h.push_back({"A", "Add player"});
    else if (v.group[(size_t)u.group_col].local == 0) h.push_back({"A", "Profile"});
    if (!add && v.group[(size_t)u.group_col].local >= 2) { h.push_back({"START", "Profile"}); h.push_back({"Y", "Remove"}); }
    else if (v.group.size() < 4) h.push_back({"START", "Add guest"});
    h.push_back({"B", "Back"});
    return h;
  }
  Hints lobby_hints() const {
    if (v.state != LobbyView::Open) return {{"B", v.state == LobbyView::Stopped ? "Back" : "Leave"}};
    if (u.entering) return {{"B", "Cancel"}};
    Hints h;
    if (u.area == 0) {
      const std::vector<int> kinds = lobby_tops(v);
      const int kind = kinds[(size_t)std::clamp(u.top, 0, (int)kinds.size() - 1)];
      h.push_back({"A", kind == 3 ? "Open" : kind == 0 ? "Copy code" : kind == 1 ? "Create room" : "Settings"});
    } else if (u.area == 1 && !v.rooms.empty()) {
      const LobbyView::Room& r = v.rooms[(size_t)std::min(u.room, (int)v.rooms.size() - 1)];
      if (r.match < 0 || r.mine) h.push_back({"A", r.mine ? "Enter room" : "Join room"});
      else if (v.tour && v.tour->b && r.match < (int)v.tour->b->all.size() && tour_mine(v, v.tour->b->all[(size_t)r.match])) h.push_back({"A", "Go to the match"});
      h.push_back({"Y", "Spectate"});
    } else if (u.area == 3) {
      if (u.group_col >= (int)v.group.size()) h.push_back({"A", "Invite"});
      else if (v.group[(size_t)u.group_col].me) h.push_back({"A", "Profile"});
      bool online = false;
      for (const LobbyView::Member& g : v.group) online |= g.local < 0;
      if (u.group_col < (int)v.group.size() && v.group[(size_t)u.group_col].local >= 2) { h.push_back({"START", "Profile"}); h.push_back({"Y", "Remove"}); online = false; }
      else if (v.group.size() < 4) h.push_back({"START", "Add guest"});
      if (online) h.push_back({"Y", "Leave group"});
    } else if (const LobbyView::Player* p = player_at(v, u.player_row); u.area == 2 && p && !p->me) {
      const std::vector<PlayerRow> can = player_rows(u, *p);
      bool ask = false;
      for (const PlayerRow& r : can) ask |= r.what == PlayerRow::Friend;
      if (!can.empty()) h.push_back({"A", ask ? "Choose" : can.size() > 1 ? "Invite or kick" : only_kick(can) ? "Kick" : "Invite"});
    }
    if (v.settings.chat) h.push_back({"X", "Chat"});
    h.push_back({"B", "Leave"});
    return h;
  }

  // ---------------------------------------------------------------- a frame
  void frame() const {
    constexpr float K = TourKit::kKeep;
    Play p;
    p.frame((float)a.bz);
    p.hide = {14, 15, 16};
    const bool connecting = a.window == WConnect;
    if (a.scene == LobbyAnim::Lobby || a.scene == LobbyAnim::Entrants || a.scene == LobbyAnim::Home || connecting) p.hide.push_back(6);
    if ((a.scene == LobbyAnim::Join && !connecting) || a.scene == LobbyAnim::Keys) {   // its plate, wide behind what is typed
      p.joint_t = {{17, {0, 10, K}}};
      p.joint_s = {{17, {a.scene == LobbyAnim::Join ? 2.2f : 3.2f, 1.12f, 1}}};
    } else p.hide.push_back(17);
    p.hide_mesh = {{17, 1}};
    k.draw(c, 1, 4, p);
  }
  // The profile maker over the character select, which goes dark (docs/lobby-ports-2026-12-23.md): its question in the
  // tray's window at the top, its windows and letters as in the lobby.
  void draw_over() const {
    const float in = std::min(1.0f, (float)m.profile_dark_ / 9), h = 22 * in;
    k.rect(c, -60, -60, 700, 540, Col(0, 0, 0.03f, 0.8f * in));
    k.rect(c, 105, 58 - h + 4, 535, 58 + h - 4, Col(0.02f, 0.04f, 0.1f));
    if (!window(100, 36, 540, 80, "", "", m.profile_dark_) || u.flow.stage == ProfileFlow::Closed) return;
    if (a.scene == LobbyAnim::Keys) {
      const float v = std::min(1.0f, (float)a.tray / 5);
      k.rect(c, 110, 116, 530, 160, Col(0.03f, 0.03f, 0.07f));
      k.rect(c, 63, 185 + 112 * (1 - v), 577, 437, Col(0.03f, 0.03f, 0.07f, 0.94f));
      keyboard_page();
      bars({{"A", "Type"}, {"B", "Delete"}, {"START", u.flow.walking ? "Next" : "Done"}});
      return;
    }
    Said s;
    switch (a.window) {
      case WProfile: s = profile_window(); break;
      case WEdit: s = edit_window(); break;
      case WTag: s = tag_window(); break;
      case WChars: s = chars_window(); break;
      case WColour: s = colour_window(); break;
      case WRumble: s = rumble_window(); break;
      default: return;
    }
    if (!notice(false)) header(s.header);
    if (a.window_t >= 9) bars(asking(u) ? Hints{{"A", "Choose"}, {"B", "Back"}} : s.hints);
    question();
  }
  void draw() const {
    k.background(c, (float)a.bg);
    frame();
    const bool ready = page_settled(a), over = a.window != WNone && ready, connecting = a.window == WConnect;
    quiet = over && a.scene != LobbyAnim::Keys && a.scene != LobbyAnim::Port;   // no window over those (New room's name): their own header
    if (ready) switch (a.scene) {
      case LobbyAnim::Main: main_page(); break;
      case LobbyAnim::Create: if (!connecting) create_page(); break;
      case LobbyAnim::Join: if (!connecting) join_page(); break;
      case LobbyAnim::Keys: keyboard_page(); break;
      case LobbyAnim::Lobby: lobby_page(); break;
      case LobbyAnim::Port: if (u.tour.door >= 0) battle_page(); else ports_page(); break;
      case LobbyAnim::Entrants: entrants_page(); break;
      case LobbyAnim::Bracket: bracket_page(); break;
      case LobbyAnim::Champion: champion_page(); break;
      case LobbyAnim::Practice: practice_page(); break;
      case LobbyAnim::Home: if (!connecting) home_page(); break;
      default: break;
    }
    static const Hints kAsk = {{"A", "Choose"}, {"B", "Back"}};
    quiet = false;
    if (over && a.scene != LobbyAnim::Keys && a.scene != LobbyAnim::Port) {
      Said s;
      // The header's words are the window's: what the page wrote there is covered first.
      switch (a.window) {
        case WMusic: s = music_window(); break;
        case WRoom: s = room_window(); break;
        case WPreset: s = preset_window(); break;
        case WPresetMenu: s = preset_menu_window(); break;
        case WStages: s = stages_window(); break;
        case WInvite: s = invite_window(); break;
        case WPlayer: s = player_window(); break;
        case WInvited: if (!v.invites.empty()) s = invited_window(); break;
        case WProfile: s = profile_window(); break;
        case WEdit: s = edit_window(); break;
        case WTag: s = tag_window(); break;
        case WChars: s = chars_window(); break;
        case WColour: s = colour_window(); break;
        case WRumble: s = rumble_window(); break;
        case WConnect: s = connect_window(); break;
        case WMine: s = mine_window(); break;
        case WAnswer: s = answer_window(); break;
        case WEvents: s = events_window(); break;
        case WOpponent: s = opponent_window(); break;
        case WOpponentChar: s = chars_window(); break;
        case WTour: s = setup_window(); break;
        case WTourPhillip: s = phillip_window(); break;
        case WTourChars: s = chars_window(); break;
        case WTourEntrant: s = entrant_window(); break;
        case WTourCalled: s = called_window(); break;
        case WTourPlaces: if (v.tour && v.tour->b) s = places_window(); break;
        case WTourMatch: s = match_window(); break;
        default: break;
      }
      if (!notice(false) && !s.header.empty()) header(s.header);
      else if (s.header.empty() && !asking(u) && (u.note.empty() || u.time >= u.note_until)) header(!v.settings.name.empty() ? v.settings.name : "Lobby " + v.code);
      bars(asking(u) ? kAsk : s.hints);
    } else if (a.scene == LobbyAnim::Main) { if (ready) bars(asking(u) ? kAsk : main_hints()); }
    else if (a.scene == LobbyAnim::Home) { if (ready) bars(asking(u) ? kAsk : home_hints()); }
    else if (a.scene == LobbyAnim::Lobby) { if (ready) bars(asking(u) ? kAsk : lobby_hints()); }
    else if (a.scene == LobbyAnim::Entrants || a.scene == LobbyAnim::Bracket || a.scene == LobbyAnim::Champion) { if (ready) bars(asking(u) ? kAsk : tour_hints()); }
    else if (a.scene == LobbyAnim::Create) tabs({"B Button", "Back"}, {"START", u.editing ? "Save" : "Create"});
    else if (a.scene == LobbyAnim::Join) tabs({"B Button", u.code.empty() ? "Back" : "Delete"}, {"START", "Join"});
    else if (a.scene == LobbyAnim::Practice) {
      if (u.prac_listen.on) tabs({"Hold", "Up to three"}, {"With", "Z, L or R"}); else tabs({"B Button", "Done"}, {"A Button", "Change"});
    } else if (a.scene == LobbyAnim::Keys) tabs({"B Button", "Delete"}, {"START", (u.flow.stage == ProfileFlow::Name || u.flow.stage == ProfileFlow::TagName) && u.flow.walking ? "Next" : "Done"});
    else if (u.tour.door >= 0) {
      bool stands = false;
      if (const tour::Call* t = v.tour ? v.tour->call(u.tour.door) : nullptr)
        for (int i = 0; i < 2; ++i) stands |= t->stood[i] && side_local(v, v.tour->b->all[(size_t)t->match], i) >= 0;
      tabs({"B Button", stands ? "Not ready" : "Back"}, {"START", "Stand By"});
    } else {
      bool took = false;
      for (int p : u.local_pick) took |= p >= 0;
      tabs({"B Button", u.entering ? "Cancel" : took ? "Give back" : "Back"}, {"A Button", u.entering ? "" : u.line_up ? "Get in line" : "Stand By"});
    }
    if (u.entering && (a.scene == LobbyAnim::Lobby || a.scene == LobbyAnim::Bracket) && ready) message("Going to the room...");
    question();
    const bool titled = a.scene == LobbyAnim::Bracket || (a.scene == LobbyAnim::Port && u.tour.door >= 0);   // no header there: over the bottom
    if (ready && titled && u.asking && u.tour.ask) {
      k.rect(c, 170, 150, 470, 178, Col(0.03f, 0.03f, 0.07f, 0.94f));
      text(u.tour.ask_words, 178, 164, 0.56f, 0.62f, Tx().box(284).mid().fit());
    }
    if (ready && titled && !asking(u) && !u.note.empty() && u.time < u.note_until) {
      k.rect(c, 60, 398, 580, 412, Col(0, 0, 0, 0.85f));
      text(u.note, 60, 404.5f, 0.46f, 0.5f, Tx().box(520).mid().fit().col(u.note_bad ? kBad : kGoldC));
    }
    if (ready && (a.scene == LobbyAnim::Create || a.scene == LobbyAnim::Join) && !over && !u.note.empty() && u.time < u.note_until)
      text(u.note, 60, 408, 0.5f, 0.52f, Tx().box(520).mid().fit().col(u.note_bad ? kBad : kGoldC));
    // On the way to practice, and back from it.
    const float black = u.fade_out > 0 ? (float)u.fade_out / kFadeOut : (float)u.fade_in / kFadeOut;
    if (black > 0) k.rect(c, -60, -60, 700, 540, Col(0, 0, 0, std::min(1.0f, black)));
  }
};

// This PC's player's profile as the first page has it (the controller's last), or none.
bool Menu::notice_load(Canvas& canvas) {
  if (!lobby_ || !env_.dol_read || !font_.load(canvas, env_.dol_read)) return false;
  load_smash_logo(canvas);
  if (!tour_.load(canvas, env_.disc_file)) return false;
  const std::vector<uint8_t> none((size_t)kLiveUnder * kLiveUnder * 4);
  window_under_ = canvas.upload(none.data(), none.size(), kLiveUnder, kLiveUnder, RGBA8);
  for (WindowLabel& l : window_labels_) l = {"", canvas.upload(none.data(), (size_t)kLabelW * kLabelH, kLabelW, kLabelH, I8), 0};
  return (bool)window_under_;
}

const Menu::WindowLabel* Menu::window_label(Canvas& c, const std::string& text) const {
  for (const WindowLabel& l : window_labels_) if (l.width > 0 && l.text == text) return &l;
  WindowLabel& l = window_labels_[window_label_next_];
  std::vector<uint8_t> i8;
  int w = 0;
  if (!l.picture || !label_picture(text, i8, w)) return nullptr;
  window_label_next_ = (window_label_next_ + 1) % 3;
  c.rewrite(l.picture.addr, i8.data(), i8.size());
  l.text = text;
  l.width = (float)w;
  return &l;
}

// The window (docs/solo-practice-2026-12-21.md, the last section): Training mode's own box ("Damage", GmTrain.usd: a thin
// frame, a grey tab with a cut corner, a thin frame inside), as Training CE's event panels use it. The picture and the
// frames let a quarter of the game through, and three quarters while a fighter is behind them (the user, 2026-12-23); only
// the words are solid.
void Menu::window_draw(Canvas& c, const practice::Window& w, float hold, const std::string& buttons, bool live, const spectate::Room* room) const {
  using practice::Window;
  const practice::Notice& n = w.shown;
  const float slide = w.slide(), turned = (float)w.note / Window::kFade;
  if (slide <= 0 || !lobby_ || !tour_.ready()) return;
  const LobbyPainter p(*this, c);
  const TourKit& k = tour_;
  // L+R+Y (the user, 2026-12-26): its picture goes to where the spectate window has its screen, and is solid there.
  const float big = w.zoomed();
  const auto to = [&](float a, float b) { return a + (b - a) * big; };
  using namespace spectate;
  constexpr float kTab = 17;
  const float kW2 = to(152, kX1 - kX0 - 2 * kB), kH2 = to(114, kY1 - kY0 - 2 * kB), kRight = to(618, kX1 - kB + 8), kTop = to(20, kY1 - kB - (kY1 - kY0 - 2 * kB) - 22.5f);
  const float seen = w.seen() * (1 - big), kSolid = to(0.75f - 0.5f * seen, 1);
  const bool rooms = room && w.match < Window::kFade && turned < 1 && spectate_.band;
  const float dx = (1 - slide) * (kW2 + 16 + 660 - kRight);
  const float x1 = kRight + dx, y1 = kTop + kH2 + kTab + 13, x0 = x1 - kW2 - 16, y0 = kTop;
  const float bx0 = x0 + 8, bx1 = x1 - 8, by1 = y1 - 7.5f, by0 = by1 - kH2;
  if (live && turned < 1 && (w.match > 0 || !rooms)) live_window(c, bx0, by0, bx1, by1, kSolid, window_under_, big > 0 ? &window_whole_ : nullptr);
  if (rooms) room_draw(c, w, *room, bx0, by0, bx1, by1);
  const Col grey(0.62f, 0.62f, 0.64f, kSolid);
  const auto edges = [&](float ax, float ay, float bx, float by, float l, const Col& col) {
    k.rect(c, ax, ay, bx, ay + l, col);
    k.rect(c, ax, by - l, bx, by, col);
    k.rect(c, ax, ay + l, ax + l, by - l, col);
    k.rect(c, bx - l, ay + l, bx, by - l, col);
  };
  edges(x0, y0, x1, y1, 2.5f, grey);
  const Color g = grey.c();
  const Vertex2D tab[4] = {{bx0 + 9, by0 - kTab, 0, 0, g}, {bx1 + 1.5f, by0 - kTab, 0, 0, g}, {bx1 + 1.5f, by0 - 1.5f, 0, 0, g}, {bx0 - 1.5f, by0 - 1.5f, 0, 0, g}};
  c.quad(tab, nullptr, Blend::Solid);
  edges(bx0 - 1.5f, by0 - 1.5f, bx1 + 1.5f, by1 + 1.5f, 1.5f, Col(0.52f, 0.52f, 0.54f, kSolid));
  // The tab's words, black, at its right end; new ones after the old have gone.
  const float lx0 = bx0 + 11, lx1 = bx1 - 1, ly = by0 - 1 - kTab / 2;
  const auto words = [&](const std::string& s, float a) {
    if (s.empty() || a <= 0) return;
    if (const WindowLabel* l = window_label(c, s)) {
      const float ww = std::min(lx1 - lx0, l->width / 3.2f * 0.72f);
      c.image(l->picture, lx1 - ww, ly - 9, lx1, ly + 9, 0, 0, l->width / (float)kLabelW, 1, Color(0, 0, 0).alpha(a), Blend::Mask);
    } else {
      const float ww = std::min(lx1 - lx0, p.wide(s, 0.42f));
      p.caps(s, lx1 - ww, ly, 0.42f, 0.46f, Tx().box(ww + 1).fit().col(Col(0, 0, 0, a)));
    }
  };
  const float at = (float)w.turn / Window::kLabel;
  if (at < 1) words(w.old, 1 - 2 * at);
  words(w.label, at < 1 ? 2 * at - 1 : 1);
  if (rooms && w.zoom > 6) room_hints(c, w, *room);
  if ((live || rooms) && turned <= 0) return;
  // The notice, in the picture's place: a face and two lines, the countdown, the buttons to hold.
  k.rect(c, bx0, by0, bx1, by1, Col(0.02f, 0.02f, 0.04f, (0.85f - 0.45f * seen) * (live || rooms ? turned : 1)));   // (one notice after another: only the words change)
  const float a = std::max(0.0f, 2 * turned - 1);
  if (a <= 0) return;
  const bool goes = n.calls || n.offers;
  size_t cut = n.say.find('\n');
  if (cut == std::string::npos) {   // near the middle
    size_t best = std::string::npos, off = n.say.size();
    for (size_t i = 0; i < n.say.size(); ++i) {
      const size_t d = i * 2 > n.say.size() ? i * 2 - n.say.size() : n.say.size() - i * 2;
      if (n.say[i] == ' ' && d < off) { off = d; best = i; }
    }
    cut = best;
  }
  const std::string line[2] = {n.say.substr(0, cut), cut == std::string::npos ? "" : n.say.substr(cut + 1)};
  const float f = n.face >= 0 ? 34.0f : 0.0f, tx = bx0 + 6 + f, tw = kW2 - 12 - f, ty = n.calls ? by0 + 19 : goes ? by0 + 34 : by0 + 46;
  float sx = 0.46f;
  for (const std::string& s : line) if (!s.empty()) sx = std::min(sx, 0.46f * tw / std::max(1.0f, p.wide(s, 0.46f)));
  if (n.face >= 0) p.face(n.face, n.costume, bx0 + 22, ty + 8, 0.42f);
  for (int i = 0; i < 2; ++i) p.caps(line[i], tx, ty + 18.0f * (float)i, sx, 0.54f, Tx().box(tw).mid().col(Col(1, 1, 1, a)));
  if (n.calls) {
    const int s = std::max(0, (n.count + 59) / 60), in = n.count % 60;
    const float pop = n.count > 0 && in > 50 ? 1 + 0.18f * (float)(in - 50) / 10 : 1.0f;
    const Col col = s <= 3 ? Col(1, 0.45f, 0.35f, a) : Col(kGoldC.r, kGoldC.g, kGoldC.b, a);
    p.caps(std::to_string(s), (bx0 + bx1) / 2 - 30, by0 + 67, pop, 1.1f * pop, Tx().box(60).mid().col(col));
  }
  if (!goes) return;
  const float qx = bx0 + 7, qw = kW2 - 14, y = by1 - 13, h = std::clamp(hold, 0.0f, 1.0f);
  k.frame(c, k.picture(4, 6, 1), qx, y - 9, qx + qw, y + 9, 7, 0.875f, Col(0.2f, 0.7f, 0.9f, a));
  if (h > 0) k.rect(c, qx + 4, y - 6, qx + 4 + (qw - 8) * h, y + 6, Col(1, 0.8f, 0.25f, 0.55f * a));
  const bool ready = n.kind == practice::Notice::Turn && w.keys && (w.t >> 7 & 1);   // (L+R+A answers it too)
  const std::string keys = ready ? "L+R+A" : "Hold " + buttons, go = ready ? "Ready" : !n.offers ? "Go now" : n.kind == practice::Notice::Invite ? "Leave room" : "Go back";
  const float ks = 0.38f * std::min(1.0f, (qw - 34) / (p.wide(keys, 0.38f) + p.wide(go, 0.38f)));
  const float ka = p.wide(keys, ks), kb = p.wide(go, ks), q = qx + (qw - ka - kb - 18) / 2;
  const Col white(1, 1, 1, a);
  p.caps(keys, q, y + 0.3f, ks, 0.46f, Tx().col(white));
  k.rect(c, q + ka + 5.5f, y - 0.9f, q + ka + 12.5f, y + 0.9f, white);
  p.caps(go, q + ka + 18, y + 0.3f, ks, 0.46f, Tx().col(white));
}

// An online Training CE event's start, where READY/GO would be (the user, 2026-12-23; mockups/event-syncing): the lobby's
// small window on its dark backing, open over nine frames, with one to three dots going round.
void Menu::sync_draw(Canvas& c, int open, int t) const {
  if (open <= 0 || !lobby_ || !tour_.ready()) return;
  const LobbyPainter p(*this, c);
  constexpr float x0 = 222, x1 = 418, y0 = 168, y1 = 216, yc = (y0 + y1) / 2;
  const float h = ((y1 - y0) / 2 - 4) * std::min(1.0f, (float)open / 9);
  tour_.rect(c, x0 + 4, yc - h, x1 - 4, yc + h, Col(0.03f, 0.03f, 0.07f, 0.92f));
  if (!p.window(x0, y0, x1, y1, "", "", open)) return;
  const std::string dots(1 + (size_t)(std::max(0, t) / 12 % 3), '.');
  p.text("Syncing" + dots, 320 - p.wide("Syncing...", 0.62f) / 2, yc, 0.62f, 0.7f);
}

// A room's match whose games have not connected yet (the user, 2026-12-23; mockups/connect-retry-b): over the stage
// select, who is connected on the left and who is still being reached on the right, each by their stock icon, joined
// by one tube. A beam is sent in from the left once and circles the ring in the middle; a full circle is a try (8
// seconds), the try's number inside. When a player is reached the beam comes out the right to them and their icon
// rides back through the ring to the connected side.
void Menu::link_load(Canvas& c) {
  if (link_icons_) return;
  link_icons_ = true;
  load_stock_icons(c);
}

void Menu::link_draw(Canvas& c, const LinkWindow& m) const {
  if (m.open <= 0 || !lobby_ || !tour_.ready()) return;
  const LobbyPainter p(*this, c);
  const TourKit& k = tour_;
  using Pt = std::pair<float, float>;
  using Path = std::vector<Pt>;
  constexpr float X0 = 70, Y0 = 86, X1 = 570, Y1 = 409, PI = 3.14159265f;
  k.rect(c, 0, 0, 640, 480, Col(0, 0, 0.03f, 0.62f * std::min(1.0f, (float)m.open / 6)));
  {
    const float yc = (Y0 + Y1) / 2, h = ((Y1 - Y0) / 2 - 4) * std::min(1.0f, (float)m.open / 9);
    k.rect(c, X0 + 4, yc - h, X1 - 4, yc + h, Col(0.03f, 0.03f, 0.07f, 0.94f));
  }
  if (!p.window(X0, Y0, X1, Y1, "CONNECTING", "", m.open)) return;
  std::vector<const LinkWindow::Player*> here, reach;
  for (int i = 0; i < m.n && i < 4; ++i) (m.p[i].away ? reach : here).push_back(&m.p[i]);
  bool done = !reach.empty(), all = !reach.empty();
  for (const LinkWindow::Player* f : reach) { done &= f->ok || f->run > 0; all &= f->ok; }
  const int q = m.q;
  constexpr float LX = 178, RX = 462, GY = 206, NX = 320, R = 30;
  const float nn = (float)here.size(), fn = (float)reach.size();
  const auto ny = [&](float i) { return GY - (nn - 1) * 22 + i * 44; };
  const auto fy = [&](float i) { return GY - (fn - 1) * 22 + i * 44; };
  const Pt hub(LX + 30, GY);
  const float hum = 0.9f + 0.1f * std::sin((float)q * 0.21f), gone = m.who ? 1 - smooth(0, 30, (float)m.wq) : 1.0f;
  const bool ent = m.lap < 0;
  const float pr = std::clamp(m.lap, 0.0f, 1.0f);
  const bool lost = pr > 0.92f && !done;
  const std::string one = reach.size() == 1 ? reach[0]->name : std::to_string(reach.size()) + " players";
  const auto along = [](const Path& P, float t) {
    float N = 0;
    std::vector<float> L;
    for (size_t i = 1; i < P.size(); ++i) { L.push_back(std::hypot(P[i].first - P[i - 1].first, P[i].second - P[i - 1].second)); N += L.back(); }
    float d = std::clamp(t, 0.0f, 1.0f) * N;
    for (size_t i = 0; i < L.size(); ++i) {
      if (d <= L[i] && L[i] > 0) return Pt(P[i].first + (P[i + 1].first - P[i].first) * d / L[i], P[i].second + (P[i + 1].second - P[i].second) * d / L[i]);
      d -= L[i];
    }
    return P.back();
  };
  const auto zig = [](Pt A, Pt B, int n) {
    Path Z{A};
    for (int j = 1; j <= n; ++j) {
      const float u = (float)j / (float)(n + 1);
      Z.push_back({A.first + (B.first - A.first) * u, A.second + (B.second - A.second) * u + (j % 2 ? -9.0f : 9.0f)});
    }
    Z.push_back(B);
    return Z;
  };
  const auto ring = [&](float t0, float t1) {
    const int n = std::max(2, (int)std::ceil(std::fabs(t1 - t0) / (PI / 24)));
    Path A;
    for (int j = 0; j <= n; ++j) { const float t = t0 + (t1 - t0) * (float)j / (float)n; A.push_back({NX + std::cos(t) * R, GY + std::sin(t) * R}); }
    return A;
  };
  const auto icon = [&](const LinkWindow::Player& pl, float x, float y, float a, bool lit) {
    if (lit) k.blob(c, k.made.glow, x, y, 26, Col(0.4f, 0.7f, 1, 0.6f * a), true);
    k.blob(c, k.made.disc, x, y, 15, lit ? Col(0.75f, 0.9f, 1, a) : Col(0.3f, 0.34f, 0.48f, a));
    p.stock(pl.character, pl.costume, x - 10, y, 20, lit ? a : 0.6f * a);
  };
  p.text("CONNECTED", LX - 60, 118, 0.36f, 0.42f, Tx().box(120).mid().col(Col(0.62f, 0.77f, 1)));
  if (!all) p.text("REACHING", RX - 60, 118, 0.36f, 0.42f, Tx().box(120).mid().col(m.who ? Col(0.5f, 0.5f, 0.5f) : Col(0.62f, 0.77f, 1)));
  // the connected side's own link: one bright bar joining its players
  if (here.size() > 1) {
    const Path bar{{hub.first, ny(0)}, {hub.first, ny(nn - 1)}};
    k.stroke(c, bar, 9, Col(0, 0, 0));
    k.stroke(c, bar, 4, Col(0.55f, 0.82f, 1, hum));
  }
  for (size_t i = 0; i < here.size(); ++i) {
    const Path arm{{LX + 14, ny((float)i)}, {hub.first, ny((float)i)}};
    k.stroke(c, arm, 9, Col(0, 0, 0));
    k.stroke(c, arm, 4, Col(0.55f, 0.82f, 1, hum));
  }
  // the tube: line in, ring, a line out to each player still being reached; drawn layer by layer so it is one shape
  const float a = m.who ? gone : 1.0f;
  const Path inn = zig(hub, {NX - R, GY}, 2);
  const auto out = [&](size_t i) { return zig({NX + R, GY}, {RX - 18, fy((float)i)}, 2); };
  const float ta0 = (all ? 1 - smooth(0, 20, (float)m.dq) : 1.0f) * a;
  // (through the relay: orange where a direct connection is gold)
  const float GG = m.relay ? 0.6f : 0.86f, GB = m.relay ? 0.25f : 0.4f;
  const Col col = done ? (m.relay ? Col(1, 0.6f, 0.25f) : Col(1, 0.82f, 0.3f)) : lost ? Col(1, 0.45f, 0.4f) : Col(0.45f, 0.75f, 1);
  k.blob(c, k.made.glow, NX, GY, R * 2.2f, Col(col.r, col.g, col.b, (0.3f + 0.2f * hum) * a), true);
  k.blob(c, k.made.disc, NX, GY, R, Col(0.04f, 0.07f, 0.2f, a));
  {
    std::vector<std::pair<Path, float>> tube;
    tube.push_back({inn, ta0});
    tube.push_back({ring(0, 2 * PI), a});
    for (size_t i = 0; i < reach.size(); ++i)
      if (!reach[i]->ok) tube.push_back({out(i), a * (reach[i]->run > 0 ? 1 - smooth(0.75f, 1, reach[i]->run) : 1.0f)});
    const std::pair<float, Col> layer[3] = {{11.0f, Col(0, 0, 0)}, {7.5f, Col(0.05f, 0.12f, 0.33f)}, {5.0f, Col(0.09f, 0.2f, 0.5f)}};
    for (const auto& l : layer)
      for (const auto& t : tube) if (t.second > 0) k.stroke(c, t.first, l.first, l.second.fade(t.second));
  }
  // the beam: sent down the line once, then it circles; a full circle is a try
  if (!m.who && !all) {
    const Col lit = done ? Col(1, GG, GB) : Col(0.34f, 0.62f, 1), hot = done ? Col(1, 0.95f, 0.7f) : Col(0.7f, 0.88f, 1);
    k.stroke(c, inn, 4, lit.fade(lost ? 0.3f : 0.55f + 0.25f * hum));
    if (done) k.stroke(c, ring(0, 2 * PI), 4, Col(1, GG, GB, 0.8f));
    else if (pr > 0) k.stroke(c, ring(PI, PI + 2 * PI * pr), 4, lost ? Col(1, 0.42f, 0.36f, 0.5f + 0.5f * std::fabs(std::sin((float)q * 0.9f))) : Col(0.15f, 0.27f, 0.62f));
    if (ent) {
      const float h = 1 + m.lap;
      const Pt e = along(inn, h);
      k.stroke(c, inn, 5, hot, std::max(0.0f, h - 0.4f), h);
      k.blob(c, k.made.glow, e.first, e.second, 18, hot, true);
      k.blob(c, k.made.spark, e.first, e.second, 7, Col(1, 1, 1), true);
    } else if (!done) {
      const Col hc = lost ? Col(1, 0.6f, 0.55f) : hot;
      const float th = PI + 2 * PI * pr, w = std::min(1.1f, 2 * PI * pr);
      if (w > 0.05f)
        for (int j = 0; j < 4; ++j) k.stroke(c, ring(th - w + (float)j * w / 4, th - w + (float)(j + 1) * w / 4), 5, hc.fade(0.2f + 0.26f * (float)j));
      const Pt at(NX + std::cos(th) * R, GY + std::sin(th) * R);
      k.blob(c, k.made.glow, at.first, at.second, 17, hc, true);
      k.blob(c, k.made.spark, at.first, at.second, 7, Col(1, 1, 1, 0.95f), true);
    }
  }
  if (all) k.stroke(c, ring(0, 2 * PI), 4, Col(1, GG, GB, a));
  // a player is reached: the beam comes out the right, to them
  for (size_t i = 0; i < reach.size(); ++i) {
    const LinkWindow::Player& f = *reach[i];
    if (f.ok || f.run <= 0 || m.who) continue;
    const Path Z = out(i);
    const float h = std::min(1.0f, f.run / 0.35f), ta = 1 - smooth(0.75f, 1, f.run);
    k.stroke(c, Z, 4.6f, Col(1, GG, GB, ta), 0, h);
    k.stroke(c, Z, 11, Col(1, 0.8f, 0.25f, 0.35f * ta), 0, h, true);
    if (h < 1) {
      const Pt e = along(Z, h);
      k.blob(c, k.made.glow, e.first, e.second, 20, Col(1, 0.92f, 0.6f), true);
      k.blob(c, k.made.spark, e.first, e.second, 9, Col(1, 1, 1), true);
    } else if (f.run < 0.5f) {
      const float u = (f.run - 0.35f) / 0.15f;
      k.blob(c, k.made.ring, RX, fy((float)i), 15 * (1 + 1.2f * u), Col(1, 0.9f, 0.5f, 1 - u), true);
    }
  }
  // inside the ring: the try's number, or the tick
  if (m.pop < 12 && !done) {
    const float u = (float)m.pop / 12;
    k.blob(c, k.made.ring, NX, GY, R * (1 + 0.9f * u), Col(0.8f, 0.93f, 1, (1 - u) * a), true);
    k.blob(c, k.made.spark, NX, GY, 14 + 18 * u, Col(0.85f, 0.95f, 1, (1 - u) * a), true);
  }
  if (all) {
    const float t = std::clamp((float)m.dq / 12, 0.0f, 1.0f);
    const Path tick{{NX - 9, GY}, {NX - 3, GY + 7}, {NX + 10, GY - 8}};
    if (t > 0) {
      k.stroke(c, tick, 7.5f, Col(0, 0, 0, a), 0, t);
      k.stroke(c, tick, 4.6f, Col(1, 1, 1, a), 0, t);
    }
  } else {
    const float sc = m.pop < 10 && !done ? 1.45f - 0.45f * ((float)m.pop / 10) : 1.0f;
    p.text("TRY", NX - 20, GY - 13, 0.25f, 0.29f, Tx().box(40).mid().col(Col(0.62f, 0.77f, 1, a)));
    p.text(std::to_string(m.try_no), NX - 24 * sc, GY + 5 - (sc - 1) * 6, 0.6f * sc, 0.66f * sc, Tx().box(48 * sc).mid().col(Col(1, 1, 1, a)));
  }
  for (size_t i = 0; i < here.size(); ++i) {
    icon(*here[i], LX, ny((float)i), 1, true);
    p.text(here[i]->name, LX - 22 - 88, ny((float)i), 0.42f, 0.48f, Tx().box(88).right().fit());
  }
  float joined = nn;
  for (size_t i = 0; i < reach.size(); ++i) {
    const LinkWindow::Player& f = *reach[i];
    const float y = fy((float)i);
    if (f.ok) {
      const float yy = ny(joined);
      joined += 1;
      icon(f, LX, yy, 1, true);
      p.text(f.name, LX - 22 - 88, yy, 0.42f, 0.48f, Tx().box(88).right().fit().col(kGoldC));
      continue;
    }
    if (f.run > 0.45f && !m.who) {   // riding back through the ring
      Path Z{{RX, y}};
      const Path o = out(i), top = ring(2 * PI, PI);
      Z.insert(Z.end(), o.rbegin(), o.rend());
      Z.insert(Z.end(), top.begin() + 1, top.end());
      Z.insert(Z.end(), inn.rbegin() + 1, inn.rend());
      Z.push_back({LX, ny(joined)});
      const Pt e = along(Z, smooth(0.45f, 1, f.run));
      icon(f, e.first, e.second, 1, true);
      continue;
    }
    const bool reached = f.run > 0;
    if (!m.who && !lost && !reached) {
      const float h = (float)((q + (int)i * 23) % 66) / 66;
      k.blob(c, k.made.ring, RX, y, 15 * (1.1f + 0.55f * h), Col(0.45f, 0.72f, 1, 0.55f * (1 - h)), true);
    }
    const bool lit = f.run >= 0.35f;
    const float fa = m.who == 2 && i == 0 ? gone : 1.0f;
    icon(f, RX, y, fa, lit);
    p.text(f.name, RX + 22, y, 0.42f, 0.48f, Tx().box(88).fit().col(lit ? kGoldC : Col(0.72f, 0.74f, 0.82f, fa)));
  }
  const int ask = !m.who && !done ? m.ask : 0;
  const std::string who = m.ask_name.empty() ? std::string("A player") : m.ask_name;
  const std::string say = ask == 1 ? "Use the relay?" : ask == 2 ? "Asked " + who + " to use the relay..." : ask == 3 ? who + " asks to use the relay"
                          : m.who == 1 ? "Going back to the character select."
                          : m.who ? (m.who_name.empty() ? std::string("A player") : m.who_name) + " went back to the character select."
                          : all ? (m.relay ? "Connected through the relay" : "Connected!") : done ? (m.relay ? "Connecting through the relay..." : "Connecting...")
                          : "Still reaching " + one + "...";
  p.text(say, 90, ask ? 309 : 315, 0.74f, 0.8f, Tx().box(460).mid().fit().col(all ? (m.relay ? Col(1, 0.72f, 0.4f) : kGoldC) : kW));
  const Col pale(0.8f, 0.8f, 0.88f), warn(1, 0.78f, 0.5f);
  if (ask == 1 || ask == 3) {   // what the relay costs, before the answer
    p.text("The match goes through YouGame's server, not straight between you.", 90, 334, 0.38f, 0.44f, Tx().box(460).mid().fit().col(pale));
    p.text("Expect more ping, and it can stutter or drop when the connection is busy.", 90, 352, 0.38f, 0.44f, Tx().box(460).mid().fit().col(warn));
    p.text("Only this match. The next one tries the direct connection again.", 90, 370, 0.38f, 0.44f, Tx().box(460).mid().fit().col(pale));
  } else {
    // what this try is doing right now
    const std::string dots(1 + (size_t)(q / 20 % 3), '.');
    const std::string sub = ask == 2 ? "The game keeps trying the direct connection meanwhile."
                            : m.who ? "The room's match is called off." : all ? (m.relay ? "Expect more ping this match." : "The match loads.") : done ? ""
                            : m.said > 0 ? who + " said no to the relay."
                            : ent ? "Sending" + dots : lost ? "No answer. Trying again."
                            : "Waiting for " + (reach.size() == 1 ? reach[0]->name + " to answer" : std::string("their answers")) + dots;
    p.text(sub, 90, 341, 0.42f, 0.48f, Tx().box(460).mid().fit().col(all && m.relay ? warn : lost && !m.who && !ask && m.said <= 0 ? Col(1, 0.6f, 0.56f) : pale));
  }
  // The buttons, on the teal bars.
  if (!m.who && !done) {
    std::vector<std::pair<std::string, std::string>> h;
    if (ask == 1) h = {{"A", "Use the relay"}, {"B", "Keep trying"}};
    else if (ask == 3) h = {{"A", "Agree"}, {"B", "Keep trying"}};
    else if (ask == 2) h = {{"B", "Take it back"}};
    else {
      if (m.can_back) h.push_back({"B", m.can_relay ? "Back to the select" : "Back to the character select"});
      if (m.can_relay) h.push_back({"X", "Use the relay"});
    }
    const float in = std::min(1.0f, (float)m.q / 10), n = (float)h.size(), all_w = 532 - 6 * (n - 1);
    float sum = 0;
    std::vector<float> need;
    for (const auto& e : h) { need.push_back(p.wide(e.first, 0.4f) + p.wide(e.second, 0.4f) + 34); sum += need.back(); }
    const float spare = h.empty() ? 0 : std::min((all_w - sum) / n, 200.0f);
    float x = 54 + (all_w - sum - spare * n) / 2;
    for (size_t i = 0; i < h.size(); ++i) {
      const float w = need[i] + spare, wa = p.wide(h[i].first, 0.4f), at = x + (w - wa - 18 - p.wide(h[i].second, 0.4f)) / 2;
      k.frame(c, k.picture(4, 6, 1), x, 413, x + w, 433, 8, 0.875f, Col(0.2f, 0.7f, 0.9f, in));
      p.text(h[i].first, at, 423.45f, 0.4f, 0.5f, Tx().col(Col(1, 1, 1, in)));
      k.rect(c, at + wa + 5.5f, 422.1f, at + wa + 12.5f, 423.9f, Col(1, 1, 1, in));
      p.text(h[i].second, at + wa + 18, 423.45f, 0.4f, 0.5f, Tx().col(Col(1, 1, 1, in)));
      x += w + 6;
    }
  }
}

#include "lobby_spectate_draw.inc"

const LobbyProfile* Menu::home_profile() const {
  const int i = lobby_->store.last[std::clamp(home_controller_, 0, 3)];
  return i >= 0 && i < (int)lobby_->store.list.size() ? &lobby_->store.list[(size_t)i] : nullptr;
}

// ---- over the room's character select
void Menu::profile_open(int controller, int local) {
  if (!lobby_ || !tour_.ready()) return;
  LobbyUi& u = *lobby_;
  const LobbyAnim was = u.anim;
  u.anim = LobbyAnim();
  u.anim.scene = LobbyAnim::Lobby;   // on its page already: no frame to open
  u.anim.page = 2;
  u.anim.bz = 60;
  u.anim.tk = was.tk;
  u.screen = LobbyUi::InLobby;
  u.connect = 0;
  u.note.clear();
  if (env_.lobby.profiles) { u.store = env_.lobby.profiles(); u.store_loaded = true; }
  ProfileFlow& f = u.flow;
  f = ProfileFlow();
  f.stage = ProfileFlow::Window;
  f.controller = local == 0 ? -1 : controller;
  f.local = local;
  f.current = u.store.last[controller] >= 0 && u.store.last[controller] < (int)u.store.list.size() ? u.store.last[controller] : -1;
  for (int k = 0; k < 4; ++k) {   // what is held now isn't a press
    u.ctrl_last[k] = 0xFFFF;
    for (int d = 0; d < 4; ++d) { u.ctrl_held_for[k][d] = 0; u.ctrl_next[k][d] = 0.35; }
  }
  profile_ctrl_ = controller;
}
bool Menu::profile_tick(const Buttons& in) {
  if (profile_ctrl_ < 0 || !lobby_) return false;
  LobbyUi& u = *lobby_;
  ProfileFlow& f = u.flow;
  constexpr double dt = 1.0 / 60;
  u.time += dt;
  u.view = env_.lobby.view ? env_.lobby.view() : LobbyView{};
  uint16_t press[4];
  for (int k = 0; k < 4; ++k) press[k] = ctrl_presses(u, in, k, dt);
  bool guest[4] = {};
  uint8_t bits = 0;
  for (const LobbyView::Member& m : u.view.group)
    if (m.local >= 2 && m.controller >= 0 && m.controller < 4) { guest[m.controller] = true; bits |= (uint8_t)(1u << m.controller); }
  const int main = f.local == 0 ? profile_ctrl_ : std::max(0, online::lobby::main_controller(env_.lobby.driver ? env_.lobby.driver() : -1, in.ctrl_on, bits));
  home_controller_ = main;
  if (u.view.state != LobbyView::Open || !(in.ctrl_on & (1u << profile_ctrl_)) || (f.local >= 2 && !guest[profile_ctrl_])) f.stage = ProfileFlow::Closed;   // unplugged, or gone
  // A profile another controller here plays as isn't this one's.
  for (int o = 0; o < 4 && f.stage == ProfileFlow::Window && f.current >= 0; ++o)
    if (o != profile_ctrl_ && u.store.last[o] == f.current && (o == main || guest[o])) f.current = -1;
  if (f.stage != ProfileFlow::Closed) {
    FlowKeys k = flow_keys(press[profile_ctrl_], in.ctrl[profile_ctrl_]);
    if (f.local == 0) { k.typed = in.typed; k.paste = in.paste; }
    if (k.left) u.anim.arrow_l = 5;
    if (k.right) u.anim.arrow_r = 5;
    update_profile_flow(k, main, guest);
  }
  if (profile_dark_ < 9) ++profile_dark_;
  if (f.stage == ProfileFlow::Closed) return false;
  tick_lobby(u);
  return true;
}
bool Menu::profile_types() const {
  return lobby_ && profile_ctrl_ >= 0 && lobby_->flow.controller < 0 && (lobby_->flow.stage == ProfileFlow::Name || lobby_->flow.stage == ProfileFlow::TagName);
}
void Menu::profile_close() {
  profile_ctrl_ = -1;
  if (lobby_) lobby_->flow.stage = ProfileFlow::Closed;
}
void Menu::profile_draw(Canvas& c) const {
  if (profile_dark_ > 0 && lobby_ && tour_.ready()) LobbyPainter(*this, c).draw_over();
}

// A guest's word about the line for a port, over the select: the lobby's small window at the top.
void Menu::queue_draw(Canvas& c, const std::string& a, const std::string& b, int open) const {
  if (open <= 0 || !lobby_ || !tour_.ready()) return;
  const LobbyPainter p(*this, c);
  constexpr float x0 = 196, x1 = 514, y0 = 35, y1 = 81, yc = (y0 + y1) / 2;
  const float h = ((y1 - y0) / 2 - 4) * std::min(1.0f, (float)open / 9);
  tour_.rect(c, x0 + 4, yc - h, x1 - 4, yc + h, Col(0.03f, 0.03f, 0.07f, 0.92f));
  if (!p.window(x0, y0, x1, y1, "", "", open)) return;
  p.text(a, x0 + 12, yc - 8, 0.56f, 0.58f, Tx().box(x1 - x0 - 24).mid().fit());
  p.text(b, x0 + 12, yc + 10, 0.46f, 0.48f, Tx().box(x1 - x0 - 24).mid().fit().col(kGoldC));
}

void Menu::draw_lobby(Canvas& c) const {
  if (!tour_.ready()) {   // the disc has no Tournament mode files
    c.rect(0, 0, 640, 480, Color(5, 6, 15));
    text(c, 60, 220, 14, Color(236, 235, 246), "The lobby needs Tournament mode's files (GmTou1p-4p) from the disc.");
    text(c, 60, 244, 12, Color(195, 194, 216), "B - Back");
    return;
  }
  LobbyPainter(*this, c).draw();
}

}  // namespace launcher
