// The launcher's menu drawn offline: runs launcher::Menu with the disc's files (the folder
// extract_model_files.bat fills) and main.dol, presses buttons from a script, and writes chosen
// frames as PPM pictures through the hit effects check's small software GX (gxmini: no lighting,
// texture map 0 only, so 3D is only roughly right). For looking at layout and animation timing.
//
// Not part of the CMake build. On Linux, from port/:
//   tests/launcher_menu/build_check.sh   (g++ -std=c++17 -Itests/hit_effects/stub -Itests/hit_effects
//     -include cstddef -Iapp -Iapp/launcher -Iruntime/hle -Iruntime/gx -Ithird_party, with gxmini.cpp,
//     app/settings.cpp, every app/launcher/*.cpp but launcher_host.cpp, replay_library.cpp, gx_texture.cpp)
//   ./launcher_menu_check <model_files folder> <main.dol> <replays folder> <output folder> <script>
// e.g. "30 p:main d 30 a 4 p:turning 30 p:video" (the first page is the Main Menu).
// The script: steps separated by spaces. A number waits that many frames (60 a second); u d l r a
// b x y L R S press that button for one frame; "p:name" writes the frame as name.ppm; "o:name" opens
// that page; "t:text" types text on the keyboard ('_' a space); "v" presses Ctrl+V.
// "c:<x>,<y>,<frames>" holds the C-stick there (-1 to 1); COSMETICS=<folder>: where the Cosmetics pages keep their skins.
// "cfuzz:5000": that many random presses on the Cosmetics pages (open them first).
// AUDIO=<folder>: Cosmetics > Audio with its songs there; AUDIO_PICK=<file> (or "crt"), AUDIO_DROP=<file> with the "drop" step; "aw" waits for a song being made.
// LAUNCHER_SOUND=<file.wav>: what the replay page plays (its music and sounds) is written there; SOUND_GAME=<name.hps>: the game's own
// song behind the menu; REPLAY_SOUND=1 (sound only), 2 (nothing): the Replay sound setting.
// SOUND_UNEVEN=<ms>: the page's frames come that much early or late, as a real screen's; SOUND_RATE=<Hz>: the sound device's.
// LAUNCHER_SLIPPI=<folder>: stands in for Slippi's replay folder. A folder with "locked" in its name can't be chosen.
// "2:S" controller 2's Start (l r d u a b x y S); "j:open", "j:refused", "j:failed": how the join ends (LOBBY_CONNECT=opening).
// "fuzz:5000": that many random presses, looking for crashes; "time": the page's cost a frame and its memory.
// LAUNCHER_MEMORY=native|none: the models' memory where Native has it, or only the old 14 MB; LAUNCHER_PAD=<KB>: larger fighter and stage files.
// "w:Ann" ends the made-up lobby's match Ann is in, won by her (more winners after commas); "s:1" starts room 1's.
// The lobby's page ("o:lobby") shows a made-up lobby (lobby_screen.h): LOBBY_PLAYERS (2-16, default 12),
// LOBBY_CHAT (1/0), LOBBY_OWNER (1/0: 0 makes Ann the owner), LOBBY_NO_ROOMS, LOBBY_INVITED (Dee invited), LOBBY_GROUP (Dee in
// your group), LOBBY_ASKED (Ann asks you into hers; "room", "event": into a room); creating or
// joining one opens it. LOBBY_CONNECT (opening, refused, failed): how a join goes. LAUNCHER_AI=1: a made-up AI list.
// SPDX-License-Identifier: GPL-2.0-or-later
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <sstream>
#include <thread>
#include <string>
#include <vector>

#include "../../runtime/cosmetics/match.h"
#include "nucleus_feed.h"
#include "canvas.h"
#include "store.h"
#include "../../runtime/cosmetics_audio/library.h"
#include "../../runtime/cosmetics_audio/lists.h"
#include "../../runtime/cosmetics_audio/sfx.h"
#include "../../runtime/cosmetics_audio/stage_songs.h"
#include "gx_core.h"
#include "gxmini.h"
#include "host.h"
#include "lobby_tour_feed.h"
#include "launcher.h"
#include "name_tags.h"
#include "replay_library.h"
#include "replay_sound_feed.h"
#include "settings.h"

namespace host { uint8_t* ram = nullptr; }
namespace gx { std::vector<uint8_t> g_fifo; }

using namespace launcher;

namespace {
std::string g_dir;
std::vector<uint8_t> g_dol;
bool read_file(const std::string& p, std::vector<uint8_t>& out) {
  std::ifstream f(p, std::ios::binary);
  if (!f) return false;
  out.assign(std::istreambuf_iterator<char>(f), {});
  // LAUNCHER_PAD=<KB>: fighters' and stages' files that much larger, as a big custom skin's.
  static const size_t pad = std::getenv("LAUNCHER_PAD") ? (size_t)std::atoi(std::getenv("LAUNCHER_PAD")) * 1024 : 0;
  const std::string name = p.substr(p.find_last_of('/') + 1);
  if (pad && (name.rfind("Pl", 0) == 0 || name.rfind("Gr", 0) == 0) && name.find("AJ") == std::string::npos && out.size() > 0x20) {
    // (More data before the relocations; the header's file and data sizes.)
    const uint32_t data = (uint32_t)out[4] << 24 | (uint32_t)out[5] << 16 | (uint32_t)out[6] << 8 | out[7], sizes[2] = {(uint32_t)(out.size() + pad), (uint32_t)(data + pad)};
    if (data > out.size() - 0x20) return true;
    out.insert(out.begin() + 0x20 + data, pad, 0);
    for (int k = 0; k < 8; ++k) out[(size_t)k] = (uint8_t)(sizes[k / 4] >> (24 - 8 * (k % 4)));
  }
  return true;
}
uint32_t be32(const uint8_t* p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
bool dol_read(uint32_t addr, void* dst, uint32_t size) {
  if (g_dol.size() < 0x100) return false;
  const uint8_t* b = g_dol.data();
  for (int i = 0; i < 18; ++i) {
    const uint32_t off = be32(b + 4 * i), a = be32(b + 72 + 4 * i), z = be32(b + 144 + 4 * i);
    if (z && addr >= a && addr + size <= a + z && off + (addr - a) + size <= g_dol.size()) {
      std::memcpy(dst, b + off + (addr - a), size);
      return true;
    }
  }
  return false;
}
void env_set(LobbyView& l, int local, const LobbyProfile& p) {
  for (LobbyView::Member& m : l.group) if (m.local == local) { m.name = p.name; m.color = p.color; m.character = p.character; m.costume = p.costume; }
}
}  // namespace

int main(int argc, char** argv) {
  if (argc < 6) {
    std::printf("usage: %s <model_files folder> <main.dol> <replays folder> <output folder> <script>\n", argv[0]);
    return 2;
  }
  g_dir = std::string(argv[1]) + "/";
  if (!read_file(argv[2], g_dol)) { std::printf("cannot read %s\n", argv[2]); return 1; }
  const std::string replays = argv[3], out = std::string(argv[4]) + "/";
  // LAUNCHER_MEMORY: where the models go, as each engine has it: "native" (past the first 64 MB, the pictures too), "none" (the old 14 MB only).
  if (const char* where = std::getenv("LAUNCHER_MEMORY")) {
    if (!std::strcmp(where, "native")) {
      Canvas::set_high_region(0x04000000u, 0x08000000u);
      Canvas::set_picture_region(0x09000000u, 0x0B200000u, 0x032C0000u, 0x04000000u);
    }
    else if (!std::strcmp(where, "none")) Canvas::set_high_region(0, 0);
  }
  Canvas canvas;
  app::Settings settings;
  Environment env;
  env.dol_read = dol_read;
  env.disc_file = [](const char* name, std::vector<uint8_t>& o) { bool r = read_file(g_dir + name, o); if (!r) std::fprintf(stderr, "missing %s\n", name); return r; };
  env.version = "check";
  if (std::getenv("ROOM_SKIN")) {   // ROOM_SKIN=1: every fighter of the small window's match wears a red skin of another player's; so do the waiting screen's portraits
    cosmetics::match::Hooks hooks;
    hooks.disc_file = [](const char* name, std::vector<uint8_t>& o) { return read_file(g_dir + name, o); };
    cosmetics::match::set_hooks(hooks);
    env.room_look = [](int port, int subject, int kind, int& costume, std::function<void(const char*, std::vector<uint8_t>&)>& paint) {
      using namespace cosmetics;
      if (port < 0) return false;
      Skin s;
      s.id = "red"; s.name = "Red"; s.subject = subject; s.costume = costume;
      const std::string n = costume_file(subject, costume);
      std::vector<uint8_t> b;
      DatFile f;
      if (n.empty() || !read_file(g_dir + n, b) || !f.load(b)) return false;
      for (const Part& p : scan_costume(f, n)) {
        Edit e;
        e.file = n; e.part = p.joint; e.whole = true;
        for (Rgb c : colours_of(f, p.surfaces)) e.colours.push_back({c, {255, 0, 0}});
        s.edits.push_back(e);
      }
      const std::string who = "player " + std::to_string(port) + " " + std::to_string(subject);
      match::put_player(who, {s});
      paint = [=, c = costume](const char* name, std::vector<uint8_t>& bytes) { match::paint(name, bytes, false, kind, c, 0, subject, {match::Wearer::Other, who}); };
      return true;
    };
    env.room_portrait = [look = env.room_look](bool, int port, int character, int& costume, uint64_t& key, std::vector<uint8_t>& texels) {
      std::function<void(const char*, std::vector<uint8_t>&)> paint;
      const int at = port * 100 + character * 8 + costume;
      static std::map<int, bool> put;
      if (port == 1) return 0;                           // one without a skin, beside them
      if (!put[at] && !look(port, character, 0, costume, paint)) return 0;
      put[at] = true;
      const auto p = cosmetics::match::picture(cosmetics::Which::Portrait, character, costume, 0, {cosmetics::match::Wearer::Other, "player " + std::to_string(port) + " " + std::to_string(character)});
      if (!p || p->width != 136 || p->height != 188) return 0;
      if (p->key == key) return 1;
      key = p->key; texels = p->texels;
      return 2;
    };
  }
  env.crt_available = true;
  if (std::getenv("LAUNCHER_AI")) {   // LAUNCHER_AI=1: a made-up AI list, for Settings > Game > AI
    env.ai.presets = {{"*", "Auto", "", "Phillip's strongest AI for each match: it changes with who is being fought."},
                      {"@master", "Master", "", "One AI for every opponent, as strong as a Master player. Plays 18 fighters. 196 MB."},
                      {"@basic", "Basic", "", "Learned from human matches only. Much weaker than Auto."},
                      {"@mang0", "Mang0", "Falco", "Falco played like Mang0, with AIs from Melee Unlocked and Phillip."}};
    AiModel m; m.name = "marth_d21_vs_fox_v6.5"; m.label = "Marth vs Fox"; m.plays = "Marth"; m.against = "Fox"; m.kind = "rl"; m.version = "v6.5"; m.delay = 21; m.mb = 90; m.present = true;
    env.ai.models = [m] { return std::vector<AiModel>{m}; };
    env.ai.generation = [] { return (uint64_t)1; };
    env.ai.refresh = [] {}; env.ai.refresh_state = [] { return 0; }; env.ai.refresh_error = [] { return std::string(); };
    env.ai.index_date = [] { return std::string("2026-12-22"); };
    env.ai.download = env.ai.cancel = [](const std::string&) {}; env.ai.remove = [](const std::string&) { return true; };
    env.ai.names = [](const std::string&) { return std::vector<std::string>{"Its default", "Zain"}; };
    env.ai.runtime_problem = [] { return std::string(); };
  }
  env.replays.scan = [replays] { return replay::scan(replays); };
  // Several folders on a thread, as the program does it. LAUNCHER_SLIPPI: a folder standing in for Slippi's (its index
  // goes to the output folder).
  static std::string own = replays;
  const auto library = std::make_shared<replay::Library>();
  const std::string slippi = std::getenv("LAUNCHER_SLIPPI") ? std::getenv("LAUNCHER_SLIPPI") : "";
  env.replays.refresh = [&settings, library, slippi, out] {
    std::vector<replay::Folder> folders = {{own, ""}};
    if (settings.slippi_replays && !slippi.empty()) folders.push_back({slippi, out + "slippi-index.json"});
    library->refresh(folders);
    library->wait_first(150);
  };
  env.replays.list = [library] { return library->list(); };
  env.replays.generation = [library] { return library->generation(); };
  env.replays.reading = [library](size_t* a, size_t* b) { return library->reading(a, b); };
  env.replays.own_folder = [replays] { return replays; };
  env.replays.drives = [] { return std::vector<std::string>{"C:\\", "D:\\"}; };
  env.replays.slippi_folders = [slippi] { return slippi.empty() ? std::vector<std::string>{} : std::vector<std::string>{slippi}; };
  env.replays.set_folder = [&settings, replays](const std::string& path, std::string* why) {
    if (path.find("locked") != std::string::npos) { *why = "The game can't write in this folder. Choose another one."; return false; }
    settings.replay_dir = path;
    own = path.empty() ? replays : path;
    std::printf("replay folder: '%s'\n", path.c_str());
    return true;
  };
  env.replays.stats = [](const std::string& path, replay::Stats& s) {
    if (!replay::compute_stats(path, s)) return false;
    if (const char* f = std::getenv("LAUNCHER_CLIP")) s.summary.clips = {std::atoi(f)};   // LAUNCHER_CLIP=<frame>: the clip buttons, pressed there
    return true;
  };
  env.replays.folder = replays;
  env.replays.save_clip = [](const std::string&, int32_t a, int32_t b, std::string*) { std::printf("clip %d..%d\n", a, b); return std::string("clips/Clip_test.slp"); };
  env.replays.lab = [](const std::string&, int32_t a, int32_t b, int you, bool still, bool now, std::string*) {
    std::printf("lab %d..%d you %d still %d now %d\n", a, b, you, still, now); return true; };
  // A made-up lobby for the lobby's page.
  static LobbyView lobby;
  static std::string clipboard = "k7m-2qx";
  auto make_lobby = [] {
    const char* n = std::getenv("LOBBY_PLAYERS");
    const int count = std::max(2, std::min(16, n ? std::atoi(n) : 12));
    const char* ch = std::getenv("LOBBY_CHAT");
    const char* ow = std::getenv("LOBBY_OWNER");
    lobby.state = LobbyView::Open;
    lobby.code = "K7M2QX";
    lobby.owner = !ow || std::atoi(ow) != 0;
    lobby.settings.name = "Friday Netplay";
    lobby.settings.chat = !ch || std::atoi(ch) != 0;
    const char* names[] = {"You", "Ann", "Bob", "Dee", "Jo", "Kim", "Lu", "Eve", "Fay", "Gus", "Hal", "Cid", "Max", "Ned", "Oli", "Pia"};
    lobby.players.clear();
    for (int i = 0; i < count; ++i) {
      LobbyView::Player p;
      p.name = names[i];
      p.me = i == 0;
      p.owner = lobby.owner ? i == 0 : i == 1;   // LOBBY_OWNER=0: Ann owns the lobby
      p.room = i >= 1 && i <= 6 ? 1 : i >= 7 && i <= 10 ? 2 : i == 11 ? 3 : -1;
      p.playing = i == 1 || i == 2 || (i >= 7 && i <= 10);
      p.id = names[i];
      p.user = std::string(names[i]) + "-65";
      p.kick = lobby.owner && i > 0 ? 2 : 0;
      p.status = i == 5 ? 5 : 0;   // Kim: Away
      p.group = names[i == 3 && std::getenv("LOBBY_GROUP") ? 0 : i];   // LOBBY_GROUP: Dee is in your group
      lobby.players.push_back(p);
    }
    auto seat = [](const char* name, int ch, int team = 0) { LobbyView::Seat s; s.name = name; s.character = ch; s.team = team; return s; };
    LobbyView::Room r1;
    r1.id = 1; r1.name = "Room 1"; r1.phase = 2; r1.mode = 1; r1.stocks = 4; r1.minutes = 8; r1.ports = 2; r1.players = 6;
    r1.playing = {seat("Ann", 2), seat("Bob", 9)};
    r1.waiting = {seat("Dee", 12), seat("Jo", 20), seat("Kim", 19), seat("Lu", 15)};
    LobbyView::Room r2;
    r2.id = 2; r2.name = "Room 2"; r2.phase = 2; r2.mode = 1; r2.teams = true; r2.stocks = 4; r2.minutes = 8; r2.ports = 4; r2.players = 4;
    r2.playing = {seat("Eve", 20, 0), seat("Fay", 19, 0), seat("Gus", 15, 1), seat("Hal", 2, 1)};
    LobbyView::Room r3;
    r3.id = 3; r3.name = "Room 3"; r3.phase = 0; r3.mode = 1; r3.stocks = 4; r3.minutes = 7; r3.ports = 4; r3.players = 1; r3.open = true;
    r3.waiting = {seat("Cid", 9)};
    r3.port_kinds = {1, 0, 0, 0};   // Cid on P1 (the port picker)
    lobby.rooms = {r1, r2, r3};
    for (LobbyView::Room& r : lobby.rooms) {   // its ports, everyone's id, and some players' own colours
      r.seats.assign((size_t)r.ports, LobbyView::Seat{});
      for (LobbyView::Seat& s : r.seats) s.there = false;
      int port = 0;
      for (auto* list : {&r.playing, &r.waiting})
        for (LobbyView::Seat& s : *list) {
          s.id = s.name;
          s.color = s.name == "Bob" ? 0xFF5FA8 : s.name == "Dee" ? 0xFF8A2A : s.name == "Lu" ? 0x23C4B5 : -1;
          if (port < r.ports && (r.phase == 2 ? list == &r.playing : true)) { s.port = port; r.seats[(size_t)port++] = s; }
        }
      if (r.port_kinds.empty()) for (const LobbyView::Seat& s : r.seats) r.port_kinds.push_back(s.there ? 1 : 0);
    }
    if (std::getenv("LOBBY_WATCHING"))   // LOBBY_WATCHING: Room 1's Kim and Lu are spectators; Room 2 has one, and two in line
      for (LobbyView::Room& r : lobby.rooms) {
        if (r.id == 2) { for (const char* n : {"Ned", "Oli"}) { r.waiting.push_back(seat(n, 12)); r.waiting.back().id = n; }
          r.waiting.push_back(seat("Max", 9)); r.waiting.back().id = "Max"; r.waiting.back().watching = true; }
        for (LobbyView::Seat& s : r.waiting) if (s.name == "Kim" || s.name == "Lu") s.watching = true;
      }
    if (std::getenv("LOBBY_NO_ROOMS")) lobby.rooms.clear();   // a lobby with no rooms yet
    { LobbyView::Member m; m.id = "You"; m.name = "You"; m.leader = true; m.me = true; m.local = 0; m.controller = 0;
      lobby.group = {m}; lobby.group_leader = true; }   // a group of one: + Invite on the Group window
    if (std::getenv("LOBBY_GUEST")) {   // a guest of this PC on controller 2 (the port picker's several cursors)
      LobbyView::Member g; g.id = "guest2"; g.name = "Ann"; g.local = 2; g.controller = 1; lobby.group.push_back(g); }
    if (std::getenv("LOBBY_GROUP")) {   // Dee, online, in your group
      LobbyView::Member g; g.id = g.name = "Dee"; g.room = 1; g.character = 9; g.color = 0x4AA8FF; lobby.group.push_back(g); }
    if (const char* asked = std::getenv("LOBBY_ASKED")) {   // Ann asks you into her group ("room", "event": into one)
      if (!std::strcmp(asked, "room")) lobby.invites = {{"Ann", "Ann", 1, "Room 1", 2, false}};
      else if (!std::strcmp(asked, "event")) lobby.invites = {{"Ann", "Ann", 1, "Eggs-ercise", 2, true}};
      else lobby.invites = {{"Ann", "Ann"}};
    }
    if (std::getenv("LOBBY_INVITED")) lobby.players[3].invited = true;   // Dee has an invitation
    if (std::getenv("LOBBY_PRACTISING"))
      for (LobbyView::Player& p : lobby.players) if (p.name == "Dee" || p.name == "Cid" || p.name == "You") p.practice = p.name == "Dee" ? "Training Lab" : "Wavedash Training";
    lobby.chat = {{"Hal", "who's next on room 1"}, {"Dee", "me, then Jo"}, {"Ann", "gg, one more?"}, {"Cid", "room 3 needs players"}, {"Gus", "doubles after this"}};
  };
  env.lobby.view = [] { return lobby; };
  env.lobby.create = [make_lobby](const LobbySettingsView& s) { make_lobby(); lobby.settings.name = s.name; return std::string(); };
  env.lobby.join = [make_lobby](const std::string&) {
    make_lobby(); lobby.owner = false;
    // LOBBY_CONNECT: how joining goes (the Connecting window): opening (stays connecting), refused, failed.
    if (const char* how = std::getenv("LOBBY_CONNECT")) {
      const std::string h = how;
      if (h == "opening") lobby.state = LobbyView::Opening;
      if (h == "refused") { lobby.state = LobbyView::Stopped; lobby.message = "The lobby is full: 16 of 16 players."; }
      if (h == "failed") { lobby.state = LobbyView::Stopped; lobby.message = "The lobby's room didn't answer."; }
    }
    return std::string();
  };
  env.lobby.leave = [] { lobby = LobbyView{}; };
  // Join lobby and friend requests: the mockup's lobbies and friends. LOBBY_HOME: "empty", "checking", "refused".
  static LobbyHome home;
  {
    const std::string how = std::getenv("LOBBY_HOME") ? std::getenv("LOBBY_HOME") : "";
    home.own_code = "P4WYKD";
    home.checked = home.friends_known = how != "checking" && how != "refused";
    if (how == "refused") { home.checked = true; home.message = "YouGame doesn't share your friends with this game."; }
    auto past = [](const char* name, const char* owner, int ch, int costume, int up, int players, const char* when, const char* code) {
      LobbyHome::Past p; p.name = name; p.owner = owner; p.character = ch; p.costume = costume; p.up = up; p.players = players; p.friends = 1; p.when = when; p.code = code; return p; };
    if (how != "empty") home.past = {past("Friday Netplay", "Ann", 2, 1, 1, 6, "Yesterday", "K7M2QX"), past("Marth dittos", "Bob", 9, 0, 1, -1, "Dec 20", "R4TW9B"), past("Doubles night", "Gus", 15, 2, -1, -1, "Dec 19", "HX2PLM"),
      past("NorCal bracket", "Hal", 2, 3, 0, -1, "Dec 18", "7QDFUA"), past("Beginner room", "Ivy", 16, 0, 0, -1, "Dec 14", "ZN5KCE"), past("Eve's lobby", "Eve", 19, 1, -1, -1, "Dec 12", "B8VYJ3"),
      past("", "Ray", 22, 0, 0, -1, "Dec 6", "M3GSTR"), past("Falco lab", "Dee", 20, 2, 0, -1, "Nov 30", "W6AHPD"), past("Low tier lobby", "Lu", 12, 1, 0, -1, "Nov 2025", "C9RXN4")};
    auto pal = [](const char* name, int link, bool on, const char* in, const char* in_name, int ch) {
      LobbyHome::Friend f; f.name = name; f.username = std::string(name) + "-65"; f.link = link; f.online = on; f.lobby = in; f.lobby_name = in_name; f.character = ch; return f; };
    if (home.friends_known && how != "empty") home.friends = {pal("Hal", LobbyHome::Incoming, true, "", "", 2), pal("Ann", LobbyHome::Friends, true, "K7M2QX", "Friday Netplay", 2), pal("Bob", LobbyHome::Friends, true, "R4TW9B", "", 9),
      pal("Fay", LobbyHome::Friends, true, "", "", 19), pal("Eve", LobbyHome::Friends, false, "", "", 20), pal("Gus", LobbyHome::Friends, false, "", "", -1)};
  }
  env.lobby.home = [](bool) { return std::make_shared<const LobbyHome>(home); };
  env.lobby.friend_request = [](const std::string& user, bool accept) {
    std::printf("friend %s: %s\n", accept ? "accept" : "request", user.c_str());
    LobbyHome::Friend* f = nullptr;
    for (LobbyHome::Friend& q : home.friends) if (q.username == user) f = &q;
    if (!f) { home.friends.push_back({}); f = &home.friends.back(); f->username = user; f->name = user.substr(0, user.find('-')); f->online = true; }
    f->link = accept ? LobbyHome::Friends : LobbyHome::Requested;
    home.said_ok = true; home.said_accept = accept; home.said_to = user; ++home.said_n;
    return true;
  };
  env.lobby.friend_decline = [](const std::string& user) {
    std::printf("friend decline: %s\n", user.c_str());
    home.friends.erase(std::remove_if(home.friends.begin(), home.friends.end(), [&](const LobbyHome::Friend& f) { return f.username == user; }), home.friends.end());
  };
  env.lobby.tell_friend = [](const std::string& player) { std::printf("tell %s's game\n", player.c_str()); };
  env.lobby.forget_lobby = [](const std::string& code) {
    std::printf("forget %s\n", code.c_str());
    home.past.erase(std::remove_if(home.past.begin(), home.past.end(), [&](const LobbyHome::Past& p) { return p.code == code; }), home.past.end());
  };
  env.lobby.new_code = [] { return home.own_code = "T8JNE5"; };
  // Four profiles on this PC (LOBBY_PROFILES=0: none yet); a guest or this PC's player takes theirs into the made-up group.
  static LobbyProfiles store;
  if (const char* n = std::getenv("LOBBY_PROFILES"); !n || std::atoi(n) != 0) {
    store.list = {{"You", 0xE6383A, 0, 0}, {"Max", 0x23C4B5, 4, 2}, {"Bracket", 0x2F6FFF, 2, 1}, {"Secondary", -1, 16, 3}};
    store.last[0] = std::getenv("LOBBY_NO_CHARACTER") ? 4 : 0;
    if (store.last[0] == 4) store.list.push_back({"Nobody", 0xE8B820, -1, 0});
    store.last[1] = 1;
  }
  env.lobby.profiles = [] { return store; };
  env.lobby.save_profiles = [](const LobbyProfiles& s) { store = s; };
  // The save's name tags (LOBBY_TAGS=0: none), as text; the profiles above have none.
  static std::vector<std::string> tags;
  if (const char* n = std::getenv("LOBBY_TAGS"); !n || std::atoi(n) != 0)
    for (const char* t : {"ANN", "MANG", "Z", "ok!", "BOB", "LONG", "7", "ABCD", "EFGH"}) tags.push_back(name_tag::bytes(t));
  env.lobby.tags = [] { return tags; };
  env.lobby.new_tag = [](const std::string& t) { tags.push_back(t); std::printf("new tag: %s\n", name_tag::text(t).c_str()); };
  env.lobby.set_card = [](int local, const LobbyProfile& p) {
    std::printf("card %d: %s, tag %s\n", local, p.name.c_str(), name_tag::text(p.tag).c_str());
    for (LobbyView::Member& m : lobby.group) if (m.local == local) { m.name = p.name; m.color = p.color; m.character = p.character; m.costume = p.costume; }
  };
  env.lobby.add_guest = [](int controller, const LobbyProfile& p) {
    LobbyView::Member m;
    m.local = (int)lobby.group.size() + 1; m.controller = controller; m.id = "You/g" + std::to_string(m.local);
    lobby.group.push_back(m);
    env_set(lobby, m.local, p);
    return m.local;
  };
  env.lobby.buzz = [](int controller) { std::printf("buzz: controller %d\n", controller + 1); };
  env.lobby.remove_guest = [](int controller) {
    lobby.group.erase(std::remove_if(lobby.group.begin(), lobby.group.end(), [&](const LobbyView::Member& m) { return m.local >= 2 && m.controller == controller; }), lobby.group.end());
  };
  env.lobby.change_settings = [](const LobbySettingsView& s) { lobby.settings = s; };
  env.lobby.copy = [](const std::string& s) { clipboard = s; };
  env.lobby.paste = [] { return clipboard; };
  env.lobby.say = [](const std::string& s) { lobby.chat.push_back({"You", s}); };
  if (const char* song = std::getenv("LOBBY_MUSIC")) { const auto made = env.lobby.create; const std::string file = song;
    env.lobby.create = [made, file](const LobbySettingsView& s) { made(s); lobby.settings.music = file; return std::string(); }; }
  // Solo practice: LOBBY_PRACTISING (Dee and Cid practise, Max too in the lobby), LOBBY_PRACTICE=<json> what is saved.
  static practice::Settings practice_kept;
  if (const char* j = std::getenv("LOBBY_PRACTICE")) practice_kept = practice::from_json(j);
  env.lobby.load_practice = [] { return practice_kept; };
  env.lobby.save_practice = [](const practice::Settings& s) { practice_kept = s; std::printf("practice: %s\n", practice::to_json(s).c_str()); };
  env.lobby.start_practice = [](int controller, const LobbyProfile* p) {
    std::printf("practice starts: controller %d, %s\n", controller + 1, p ? p->name.c_str() : "no profile");
    return std::string();
  };
  // The New room window's presets: LOBBY_PRESETS=<json> the player's own, as saved.
  static presets::Store presets_kept;
  if (const char* j = std::getenv("LOBBY_PRESETS")) presets_kept = presets::from_json(j);
  env.lobby.load_presets = [] { return presets_kept; };
  env.lobby.save_presets = [](const presets::Store& s) {
    presets_kept = s;
    std::printf("presets: last %s;", s.last.c_str());
    for (const presets::Preset& p : s.list) std::printf(" %s (stocks %d)", p.name.c_str(), p.rules.stocks);
    std::printf("\n");
  };
  env.lobby.create_room = [](int port, const NewRoomView& d) {
    std::printf("create room: port %d, name '%s', set %d, ports %d, stocks %d, next %d\n", port, d.name.c_str(), d.set, d.ports, d.stocks, d.rotation);
  };
  static TourFeed feed;
  if (const char* t = std::getenv("LOBBY_TOUR")) {   // a tournament by the lobby's own rules (lobby_tour_feed.h)
    int people = 12, phillips = 0, format = 1;
    std::sscanf(t, "%d,%d,%d", &people, &phillips, &format);
    online::lobby::tour::Settings set;
    set.format = format;
    if (const char* q = std::getenv("LOBBY_TOUR_SET")) for (std::string f; *q; ++q) {   // "h": seeded by hand, "s": those who enter, "p": Phillips play it, "3": best of three, "w": twice, "o": only matches
      set.by_hand |= *q == 'h'; set.by_entering |= *q == 's'; set.play_ai |= *q == 'p'; set.twice |= *q == 'w'; if (*q == 'o') set.free_rooms = false; if (*q == 'n') set.show_up = 0;
    }
    if (std::getenv("LOBBY_OPEN")) { const char* ow = std::getenv("LOBBY_OWNER"); feed.open(people, phillips, set, !ow || std::atoi(ow) != 0, true); }
    feed.bind(env.lobby);
    if (!std::getenv("LOBBY_OPEN")) env.lobby.view = [] { LobbyView v; if (feed.a) return feed.frame(), feed.view(); v.signed_in = true; return v; };
  } else if (std::getenv("LOBBY_OPEN")) make_lobby();
  if (const char* f = std::getenv("COSMETICS")) {   // the player's skins: their pictures come from the disc's files
    cosmetics::match::Hooks hooks;
    hooks.disc_file = [](const char* name, std::vector<uint8_t>& o) { return read_file(g_dir + name, o); };
    cosmetics::match::set_hooks(hooks);
    cosmetics::store::open(f);
    // NUCLEUS=<folder>: Cosmetics > SSBM Nucleus, the site answered by nucleus_feed.h; what is downloaded is kept in COSMETICS' folder.
    if (const char* n = std::getenv("NUCLEUS")) { nucleus_feed(n, f, [](const char* name, std::vector<uint8_t>& o) { return read_file(g_dir + name, o); }); env.nucleus = true; }
  }
  if (std::getenv("LOBBY_OWN_SONGS"))   // LOBBY_OWN_SONGS: two songs of the player's own at the end of Lobby music's list
    env.lobby.own_songs = [] { const std::string h(64, 'a'), g(64, 'b'); return std::vector<std::pair<std::string, std::string>>{{"@" + h + " Night Drive", "Night Drive"}, {"@" + g + " Rooftop Chase", "Rooftop Chase"}}; };
  // AUDIO=<folder>: Cosmetics > Audio, its songs kept there (cosmetics/audio's stand-in). Play only counts time;
  // AUDIO_PICK=<file>: what Windows' file window answers; AUDIO_DROP=<file>: dropped on the window at the "drop" step.
  static double audio_at = -1.0;
  static std::vector<std::string> audio_dropped;
  if (const char* f = std::getenv("AUDIO")) {
    cosmetics_audio::library::open(f);
    cosmetics_audio::lists::open(f);
    cosmetics_audio::sfx::open(f);   // (Sound effects: the player's)
    env.audio.play = [](const std::string& path) { audio_at = path.empty() ? -1.0 : 0.0; std::printf("audio: %s\n", path.empty() ? "stop" : "play"); };
    env.audio.position = [] { if (audio_at >= 0.0) audio_at += 1.0 / 60.0; return audio_at; };
    env.audio.play_sound = [](std::shared_ptr<const std::vector<float>> s, size_t start, size_t end, size_t loop) {
      audio_at = (double)start / 32000.0;
      std::printf("audio: sound from %zu to %zu, %s\n", start, end, loop == SIZE_MAX ? "once" : ("back to " + std::to_string(loop)).c_str());
    };
    env.audio.play_game = [](int song) { audio_at = 0.0; std::printf("audio: the game's song %d (%s)\n", song, cosmetics_audio::game_song_file(song)); };
    env.audio.dropped = [] { std::vector<std::string> out; out.swap(audio_dropped); return out; };
    env.audio.pick = [](std::string* why) -> std::string {
      const char* p = std::getenv("AUDIO_PICK");
      if (p && !std::strcmp(p, "crt")) { *why = "Not in CRT mode: put the file in the import folder."; return {}; }
      return p ? p : "";
    };
  }
  const char* wav = std::getenv("LAUNCHER_SOUND");
  if (const char* m = std::getenv("REPLAY_SOUND")) settings.replay_audio = std::atoi(m);
  if (wav) sound_feed::open(env, g_dir, wav, &settings.replay_audio);
  Menu menu(settings, env);
  const auto load_from = std::chrono::steady_clock::now();
  if (!menu.load(canvas)) { std::printf("the font did not load\n"); return 1; }
  if (std::strstr(argv[5], "time")) std::printf("load: %.0f ms\n", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - load_from).count());
  GxMini g;
  g.ram = host::ram;
  std::istringstream steps(argv[5]);
  std::string step;
  int frame = 0;
  size_t fifo_bytes = 0;
  struct Win { bool on = false, held = false, room = false; practice::Caller caller; practice::LobbySees sees; std::vector<uint8_t> stream; size_t fed = 0, rate = 0; double ms = 0; } win;
  // The spectate window, run as source_host.cpp does: "S:wait" opens it (nobody plays), "S:on" with a match on; then
  // "S:match", "S:over", "S:lines", "S:four", "S:pick", "S:ready", "S:strike", "S:slow" (it loads for longer) and
  // "k:<x y a b l r c>" a button, "M:<x>,<y>" the mouse. SPECTATE_PICTURE=<640x480 ppm>: the match's picture.
  struct Spec { bool on = false, select = false; spectate::Show show; spectate::Sees sees; spectate::Room room; spectate::Keys keys; uint32_t n = 0, match = 0; int busy = 0, load = 60; Texture pic; } sp;
  // "T:<controller>,<local player>": the profile maker over the character select, for that controller; "T:queue" a guest's
  // word about the line; "t:<text>" typed on the keyboard.
  bool over_select = false;
  int queue = 0;
  auto one = [&](const Buttons& in, const std::string& shot) {
    canvas.begin_frame();
    if (sp.on) {
      if (sp.sees.match) {
        ++sp.sees.live;
        const spectate::Order& o = sp.show.order();
        if (o.n != sp.n) { sp.n = o.n; sp.busy = 8; if (!o.follow) sp.sees.now = o.to; }
        if (sp.busy > 0) --sp.busy;
        sp.sees.loaded = sp.busy == 0;
        if (sp.sees.loaded) sp.sees.now = o.follow ? sp.sees.live : o.paused ? sp.sees.now : sp.sees.now + 1;
        if (sp.sees.loaded) { canvas.image(sp.pic, 0, 0, 640, 480, 0, 0, 1, 1); menu.spectate_see(canvas, sp.sees.now); }
      } else if (sp.select) {   // the room's select, live behind the window
        for (int k = 0; k < 8; ++k) canvas.rect((float)k * 80, 0, (float)k * 80 + 80, 480, k & 1 ? Color(200, 150, 60) : Color(70, 60, 150));
        menu.spectate_behind(canvas);
      }
      const spectate::Ask a = sp.show.step(sp.keys, sp.sees);
      if (a != spectate::Ask::None) std::printf("frame %d: the window asks %d\n", frame, (int)a);
      if (a == spectate::Ask::Clip) { ++sp.sees.clips; sp.sees.clip = sp.sees.now; }
      const bool mouse = sp.keys.mouse; const float mx = sp.keys.mx, my = sp.keys.my;
      sp.keys = spectate::Keys(); sp.keys.mouse = mouse; sp.keys.mx = mx; sp.keys.my = my;
      menu.spectate_tick(canvas, sp.room);
      menu.spectate_draw(canvas, sp.show, sp.room, {{600, 2, 3}, {1500, 12, 1}, {2600, 2, 3}}, "Z");
      if (win.on) { win.sees.window = true; win.caller.step(win.sees, win.held); menu.window_draw(canvas, win.caller.window(), win.caller.hold(), "Z", false); }
      menu.spectate_black(canvas, sp.show.black());
    } else if (over_select) {   // the profile maker over the character select (launcher_host.cpp profile_step, select_draw)
      canvas.rect(0, 0, 640, 480, Color(70, 60, 110));
      if (menu.profile_ctrl_ >= 0 && !menu.profile_tick([&] { Buttons b = in; b.ctrl_on |= 3; return b; }())) { menu.profile_close(); std::printf("frame %d: the profile window closed\n", frame); }
      if (menu.profile_ctrl_ < 0 && menu.profile_dark_ > 0) --menu.profile_dark_;
      if (queue > 0) menu.queue_draw(canvas, "Guest 3 added to the queue", "1st in line", std::min(10, queue++));
      menu.profile_draw(canvas);
    } else {
    static const double uneven = std::getenv("SOUND_UNEVEN") ? std::atof(std::getenv("SOUND_UNEVEN")) / 1000.0 : 0.0;
    menu.update(in, wav && uneven > 0 ? sound_feed::step(uneven) : 1.0 / 60.0);
    menu.draw(canvas);
    if (win.on) {   // the practice window over it, as launcher_host.cpp and source_host.cpp run it
      if (win.fed < win.stream.size()) {
        const size_t n = std::min(win.rate, win.stream.size() - win.fed);
        menu.live_feed(win.stream.data() + win.fed, n);
        win.fed += n;
      }
      const auto from = std::chrono::steady_clock::now();
      bool live = win.stream.size() && menu.live_step(canvas);
      static bool live_wait = std::getenv("LIVE_WAIT") != nullptr;   // LIVE_WAIT: the first match's models are waited for: the same pictures each run
      for (int n = 0; live_wait && win.fed && !live && n < 1000; ++n) { std::this_thread::sleep_for(std::chrono::milliseconds(2)); live = menu.live_step(canvas); }
      if (win.fed) live_wait = false;
      const double stepped = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count();
      if (win.stream.size() && !live) std::this_thread::sleep_for(std::chrono::milliseconds(16));   // its models load on a thread
      practice::LiveSees l;
      const replay::Summary* sum = live ? menu.live_summary() : nullptr;
      if (sum) { l.ready = true; l.over = menu.live_ended(); l.names = sum->teams ? "Ann & Kim vs Gus & Hal" : "Ann vs Bob"; l.won = sum->winner < 0 ? "Match over" : sum->teams ? "Gus & Hal win" : "Bob wins"; }
      if (win.caller.step(win.sees, win.held, l)) std::printf("frame %d: the player goes back\n", frame);
      if (win.room) { sp.room.note = win.caller.window().said ? win.caller.window().say : ""; menu.spectate_tick(canvas, sp.room); }
      menu.window_draw(canvas, win.caller.window(), win.caller.hold(), "Z", live, win.room ? &sp.room : nullptr);
      const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count();
      win.ms = std::max(win.ms, ms);
      static const char* slow = std::getenv("LIVE_SLOW");   // LIVE_SLOW=4: the window's frames that took longer than 4 ms
      if (slow && (live ? ms : stepped) > std::atof(slow))
        std::printf("frame %d: the window took %.1f ms%s (%u KB of models)\n", frame, live ? ms : stepped, live ? "" : ", not shown yet", canvas.memory_used() / 1024);
    }
    }
    if (wav) sound_feed::frame();
    gx::g_fifo.clear();
    canvas.end_frame(Color(0, 0, 0));
    fifo_bytes = gx::g_fifo.size();
    if (!shot.empty()) {
      g.clear(0, 0, 0);
      g.run(gx::g_fifo);
      g.save_ppm((out + shot + ".ppm").c_str());
      std::printf("frame %d: %s.ppm\n", frame, shot.c_str());
    }
    ++frame;
  };
  while (steps >> step) {
    if (step.size() > 2 && step[0] >= '1' && step[0] <= '4' && step[1] == ':') {   // 2:S controller 2 presses Start
      Buttons b;
      const int k = step[0] - '1';
      static const std::string names = "lrdu ab xyS";
      static const uint16_t bits[] = {1, 2, 4, 8, 0, 0x100, 0x200, 0, 0x400, 0x800, 0x1000};
      b.ctrl_on = (uint8_t)(1 | 1u << k);
      const size_t at = names.find(step[2]);
      if (at != std::string::npos) b.ctrl[k] = bits[at];
      one(b, "");
      Buttons up;
      up.ctrl_on = b.ctrl_on;
      one(up, "");
      continue;
    }
    if (std::isdigit((unsigned char)step[0])) { for (int n = std::atoi(step.c_str()); n > 0; --n) one(Buttons{}, ""); continue; }
    if (step.rfind("p:", 0) == 0) { one(Buttons{}, step.substr(2)); continue; }
    // The practice window: "m:<replay>[,<frames of stream a frame>]" a room's match from that replay, "m:" none; then
    // "W:match", "W:line1" (2nd...), "W:turn", "W:group", "W:watch" (the match over, no turn coming), "W:invite" (Kim, to her group), "W:hold", "W:let".
    if (step.rfind("m:", 0) == 0) {
      const size_t comma = step.find(',');
      std::vector<uint8_t> f;
      if (!win.on) menu.notice_load(canvas);
      win.on = true;
      win.sees.open = true; win.sees.room = 1; win.sees.room_name = "Room 1"; win.sees.match = true;
      win.stream.clear(); win.fed = 0;
      const std::string path = step.substr(2, comma == std::string::npos ? comma : comma - 2);
      if (!path.empty() && read_file(path, f) && f.size() > 15) {
        const size_t raw = be32(f.data() + 11);
        win.stream.assign(f.begin() + 15, f.begin() + 15 + (long)std::min(raw, f.size() - 15));
        win.rate = (size_t)(700.0 * (comma == std::string::npos ? 1.0 : std::atof(step.c_str() + comma + 1)));
        menu.live_reset(canvas);
      }
      continue;
    }
    // "Z:<replay>" a second match loaded and followed beside the window's, as an event's example is; "Z:" closes it.
    if (step.rfind("Z:", 0) == 0) {
      static std::unique_ptr<Canvas> canvas2;
      alignas(Menu) static unsigned char room2[sizeof(Menu)];   // (written over once it is closed: what still points into it shows)
      static Menu* menu2 = nullptr;
      if (menu2) { menu2->~Menu(); menu2 = nullptr; for (size_t i = 0; i < sizeof room2; ++i) room2[i] = (unsigned char)(i * 37 + 0x11); }
      canvas2.reset();
      std::vector<uint8_t> f;
      if (step.size() > 2 && read_file(step.substr(2), f) && f.size() > 15) {
        canvas2 = std::make_unique<Canvas>();
        canvas2->memory_upper();
        menu2 = new (room2) Menu(settings, env);
        menu2->live_reset(*canvas2);
        menu2->live_feed(f.data() + 15, std::min((size_t)be32(f.data() + 11), f.size() - 15));
        int shown = 0;
        for (int n = 0; n < 2000 && shown < 60; ++n)
          if (menu2->live_step(*canvas2)) ++shown; else std::this_thread::sleep_for(std::chrono::milliseconds(2));
        std::printf("frame %d: the second match %s\n", frame, shown ? "is followed" : "did not load");
      }
      continue;
    }
    if (step.rfind("T:", 0) == 0) {
      if (!over_select && !menu.notice_load(canvas)) std::printf("the pictures did not load\n");
      if (!over_select) menu.select_load(canvas);
      over_select = true;
      if (step == "T:queue") queue = 1;
      else if (step.size() >= 5) menu.profile_open(step[2] - '1', step[4] - '0');
      continue;
    }
    if (step.rfind("t:", 0) == 0) { Buttons b; b.ctrl_on = 1; b.typed = step.substr(2); one(b, ""); continue; }
    if (step.rfind("k:", 0) == 0) {
      const char k = step[2];
      (k == 'x' ? sp.keys.x : k == 'y' ? sp.keys.y : k == 'a' ? sp.keys.a : k == 'b' ? sp.keys.b : k == 'l' ? sp.keys.left : k == 'r' ? sp.keys.right : k == 'z' ? sp.keys.train : sp.keys.clip) = true;
      one(Buttons{}, "");
      continue;
    }
    if (step.rfind("M:", 0) == 0) { sp.keys.mouse = std::sscanf(step.c_str() + 2, "%f,%f", &sp.keys.mx, &sp.keys.my) == 2; continue; }
    if (step.rfind("S:", 0) == 0) {
      const std::string k = step.substr(2);
      spectate::Room& r = sp.room;
      if (k == "select") { sp.select = true; continue; }   // before "on": over the room's select, a plain picture here
      if (k == "sits" || k == "plays") r.seat = k == "sits" ? spectate::Room::SitsOut : spectate::Room::Plays;
      if (k == "on" || k == "wait") {
        if (!sp.on && !menu.spectate_load(canvas, sp.select)) std::printf("the window did not load\n");
        std::vector<uint8_t> f, t(640 * 480 * 4);
        if (const char* p = std::getenv("SPECTATE_PICTURE"); p && read_file(p, f) && f.size() >= 640 * 480 * 3) {
          const uint8_t* q = f.data() + f.size() - 640 * 480 * 3;
          for (int y = 0; y < 480; ++y) for (int x = 0; x < 640; ++x, q += 3) {
            uint8_t* tile = t.data() + ((y / 4) * 160 + x / 4) * 64; const int at = ((y & 3) * 4 + (x & 3)) * 2;
            tile[at] = 255; tile[at + 1] = q[0]; tile[32 + at] = q[1]; tile[33 + at] = q[2];
          }
        }
        sp.pic = canvas.upload(t.data(), t.size(), 640, 480, RGBA8);
        std::printf("the window: %u KB\n", canvas.memory_used() / 1024);
        sp.on = win.on = win.sees.open = true;   // solo practice's notices over it (W:line1, W:invite, W:turn)
        win.sees.room = 0; win.sees.room_name = "Room 1";
        r = spectate::Room();
        r.name = "Room 1"; r.set = 1; r.game = 1; r.stage_select = 5; r.watching = 2;
        r.ports = {{"Ann", 0, -1, 0, -1, 0, false}, {"Bob", 1, -1, 0, -1, 0, false}};
        r.line = {{"Dee", 9, 0, false}, {"Jo", 15, 1, false}};
        sp.show = spectate::Show(); sp.show.open(); sp.sees = spectate::Sees(); sp.sees.can_line = true;
      }
      if (k == "on" || k == "match") { sp.sees.match = ++sp.match; sp.sees.live = 2900; sp.busy = sp.load; menu.spectate_forget(); }
      // The match's end: "over" (Ann wins), "over1" the other side, "team" two against two, "all" four on their own, "quit"
      // nobody won; the players stay on their results until "back".
      if (k == "back") { sp.sees.on_results = r.on_results = false; r.phase = 0; }
      if (k == "over" || k == "over1" || k == "team" || k == "all" || k == "quit") {
        sp.sees.match = 0;
        spectate::Room::Finish f;
        const bool four = k == "team" || k == "all";
        f.ports = {{"Ann", 0, 2, 3, -1, 0, false}, {"Bob", 1, 12, 1, -1, 1, false}};
        f.won = {1, 0};
        if (four) f.ports = {f.ports[0], {"Eve", 2, 20, 1, -1, 0, false}, f.ports[1], {"Hal", 3, 0, 2, -1, 1, false}};
        if (k == "team") f.won = {1, 1, 0, 0};
        if (k == "all") f.won = {0, 1, 0, 0};
        if (k == "over1") f.won = {0, 1};
        f.left = four ? 2 : 1; f.teams = k == "team"; f.game = 1; f.n = sp.match;
        if (k != "quit") r.finish = f;
        r.won = k == "quit" ? "Match over" : k == "team" ? "Ann & Eve win" : k == "all" ? "Eve wins" : k == "over1" ? "Bob wins" : "Ann wins";
        r.game = 2; r.phase = 2;
        sp.sees.won = k != "quit"; sp.sees.on_results = r.on_results = true;
      }
      if (k == "slow") sp.load = 200;
      if (k == "lines") { r.in_line = !r.in_line; if (r.in_line) r.line.push_back({"You", 20, 0, true}); else r.line.pop_back(); }
      if (k == "four") { r.ports.push_back({"Eve", 2, 19, 1, -1, 0, false}); r.ports.push_back({"Hal", 3, 0, 2, -1, 0, true}); }
      if (k == "pick") { r.ports[0].character = 2; r.ports[0].costume = 3; r.ports[1].character = 12; r.ports[1].costume = 1; }
      if (k == "ready") r.ports[0].ready = true;
      // Ironman: "iron" (two), "hidden", "long" (25 each); Stadium: "cup0" to "cup7", its state (mu_host.h MU_CONTEST_NEWS_*). "four" first for four.
      if (k == "iron" || k == "hidden" || k == "long") {
        static const int kLine[4][10] = {{2, 21, 9, 0, 19, 12, 7, 14, 20, 3}, {12, 18, 2, 24, 10, 16, 8, 22, 5, 13}, {19, 0, 15, 9, 11, 4, 2, 17, 1, 23}, {0, 9, 20, 2, 16, 6, 21, 14, 3, 18}};
        static const int kAt[4] = {3, 1, 2, 4};
        r.special = 16; r.set = 0; r.won = "Ann wins"; r.iron.on = true; r.iron.count = k == "long" ? 25 : 10;
        for (size_t i = 0; i < r.ports.size() && i < 4; ++i) {
          spectate::Room::Iron::Row& w = r.iron.row[i];
          w.in = true; w.at = kAt[i]; w.count = r.iron.count; w.out = i == 2;
          w.line.assign(kLine[i], kLine[i] + 10);
          if (k == "hidden") w.line.resize((size_t)w.at + 1);
          if (k == "long") { for (int f = 0; f < 15; ++f) w.line.push_back(kLine[i][f % 10]); w.at = i == 1 ? 24 : w.at + 8; }
          r.ports[i].character = w.line[(size_t)w.at]; r.ports[i].costume = (int)i; r.ports[i].ready = false;
        }
        r.ports[0].ready = true;
      }
      if (k.rfind("cup", 0) == 0) {
        spectate::Room::Contest& e = r.contest;
        e = spectate::Room::Contest();
        e.on = true; e.state = std::atoi(k.c_str() + 3); e.vote = true; e.tries = 2;
        r.special = 15; r.phase = 2; r.set = 0;
        if (e.state > 0) { e.round = e.state == 7 ? 5 : 4; e.rounds = 5; }
        if (e.state >= 4 && e.state < 7) e.event = e.state == 5 ? "Tennis" : "Break the Targets";
        e.who = e.state == 4 ? 1 : e.state == 7 ? 0 : -1;
        static const int kPoints[4] = {5, 3, 2, 4};
        for (int i : {0, 3, 1, 2}) {
          if (i >= (int)r.ports.size()) continue;
          spectate::Room::Contest::Row w;
          w.who = r.ports[(size_t)i]; w.who.character = i == 0 ? 2 : i == 1 ? 12 : i == 2 ? 20 : 0; w.who.costume = i;
          w.points = e.round ? kPoints[i] : 0; w.rank = e.round ? (i == 0 ? 1 : i == 3 ? 2 : r.ports.size() < 4 ? 2 : i == 1 ? 3 : 4) : 1;
          if (e.state == 6 || (e.state == 4 && i != 1)) w.score = i == 0 ? "0:24.61" : i == 3 ? "0:27.08" : "7 targets";
          e.rows.push_back(w);
        }
      }
      if (k == "strike") { r.ports[1].ready = true; r.phase = 1; r.strikes = 7; }
      continue;
    }
    // Solo practice's window with the room between its matches: "R:on" after "m:...", then "R:pick", "R:ready", "R:me" (this
    // player ready), "R:four", "R:out", "R:big", "R:say", and W:'s.
    if (step.rfind("R:", 0) == 0) {
      const std::string k = step.substr(2);
      spectate::Room& r = sp.room;
      if (k == "on") {
        if (!menu.room_load(canvas)) std::printf("the room's pictures did not load\n");
        std::printf("the window with the room: %u KB\n", canvas.memory_used() / 1024);
        win.room = win.sees.select = win.sees.keys = true;
        r = spectate::Room();
        r.name = "Room 1"; r.stage_select = 5; r.seat = spectate::Room::Plays;
        r.ports = {{"You", 0, 0, 0, -1, 0, false}, {"Bob", 1, 9, 0, -1, 0, false}};
        r.ports[0].me = true;
        r.line = {{"Dee", 20, 2, false}, {"Ann", 2, 1, false}};
      }
      if (k == "pick") { r.ports[1].character = 12; r.ports[1].costume = 1; }
      if (k == "ready") r.ports[1].ready = !r.ports[1].ready;
      if (k == "me") r.ports[0].ready = !r.ports[0].ready;
      if (k == "four") { r.teams = true; r.ports.push_back({"Gus", 2, 15, 2, -1, 1, true}); r.ports.push_back({"Hal", 3, 2, 3, -1, 1, false}); }
      if (k == "big") win.caller.bigger();
      if (k == "say") win.caller.say("Not yet: 2nd in line", "Not yet. You're\n2nd in line.");
      continue;
    }
    if (step.rfind("W:", 0) == 0) {
      const std::string k = step.substr(2);
      practice::LobbySees& v = win.sees;
      if (k == "hold" || k == "let") { win.held = k == "hold"; continue; }
      v.match = k == "match"; v.line = k.rfind("line", 0) == 0 ? std::atoi(k.c_str() + 4) : 0;
      v.playing = k == "turn" || k == "group"; v.mate = k == "group" ? "Kim" : ""; v.opponent = {k == "group" ? 15 : 9, 0, "Bob"};
      v.invite = k == "invite" ? "kim" : ""; v.invite_name = "Kim"; v.invite_face = {15, 0, "Kim"};
      continue;
    }
    if (step.rfind("c:", 0) == 0) {
      Buttons b;
      int n = 1;
      std::sscanf(step.c_str() + 2, "%f,%f,%d", &b.stick_c[0], &b.stick_c[1], &n);
      while (n-- > 0) one(b, "");
      continue;
    }
    if (step.rfind("cfuzz:", 0) == 0) {
      uint32_t seed = 4242;
      auto rnd = [&](uint32_t n) { seed = seed * 1664525u + 1013904223u; return (seed >> 8) % n; };
      for (int n = std::atoi(step.c_str() + 6); n > 0; --n) {
        Buttons b;
        bool* const all[] = {&b.up, &b.down, &b.down, &b.left, &b.right, &b.right, &b.a, &b.a, &b.a, &b.b, &b.x, &b.y, &b.z, &b.start};
        *all[rnd(14)] = true;
        if (rnd(5) == 0) b.stick_c[rnd(2)] = rnd(2) ? 1.0f : -1.0f;
        if (rnd(9) == 0) b.pad = rnd(2) ? 0x20 : 0x40;
        if (menu.page_name().rfind("cosmetics", 0) != 0 && menu.page_name().rfind("audio_", 0) != 0) menu.open_page("cosmetics");   // (Cosmetics > Audio's pages too)
        one(b, "");
        for (uint32_t w = rnd(16); w; --w) one(Buttons{}, "");
      }
      std::printf("cfuzz: done, %u KB of models\n", canvas.memory_used() / 1024);
      continue;
    }
    if (step.rfind("q:", 0) == 0) { if (feed.a) feed.step(step.substr(2)); continue; }
    if (step.rfind("o:", 0) == 0) { menu.open_page(step.substr(2)); continue; }
    if (step == "drop") { if (const char* f = std::getenv("AUDIO_DROP")) audio_dropped.push_back(f); continue; }
    if (step == "aw") { cosmetics_audio::library::wait(); continue; }   // until the song being made is done
    if (step.rfind("t:", 0) == 0) {
      Buttons b;
      b.typed = step.substr(2);
      for (char& ch : b.typed) if (ch == '_') ch = ' ';
      one(b, "");
      continue;
    }
    if (step.rfind("w:", 0) == 0 || step.rfind("s:", 0) == 0) {   // w:Ann,Bob their match ended, they won; s:1 room 1 starts one
      for (LobbyView::Room& r : lobby.rooms) {
        std::vector<std::string> names;
        std::istringstream in(step.substr(2));
        for (std::string n; std::getline(in, n, ',');) names.push_back(n);
        if (step[0] == 's') { if (std::to_string(r.id) == names[0]) { r.phase = 2; r.over = false; r.playing.clear(); for (auto& s : r.seats) if (s.there) r.playing.push_back(s); } continue; }
        bool here = false;
        for (const LobbyView::Seat& s : r.playing) here |= s.id == names[0];
        if (!here) continue;
        r.winners = names; r.over = true; r.phase = 0;   // Winner stays: the losers go to the end of the line
        std::vector<LobbyView::Seat> line;
        for (const LobbyView::Seat& s : r.waiting) if (s.port < 0) line.push_back(s);
        for (LobbyView::Seat& s : r.seats) {
          if (!s.there || std::find(names.begin(), names.end(), s.id) != names.end() || line.empty()) continue;
          LobbyView::Seat out = s, next = line.front();
          line.erase(line.begin()); out.port = -1; line.push_back(out); next.port = s.port; s = next;
        }
        r.playing.clear();
        r.waiting = line;
        for (const LobbyView::Seat& s : r.seats) if (s.there) r.waiting.push_back(s);
      }
      continue;
    }
    if (step.rfind("fuzz:", 0) == 0) {   // that many random presses on every controller, with matches starting and ending
      uint32_t seed = 12345;   // fuzz:<presses>:<seed>
      if (const size_t at = step.find(':', 5); at != std::string::npos) seed += 7919u * (uint32_t)std::atoi(step.c_str() + at + 1);
      auto rnd = [&](uint32_t n) { seed = seed * 1664525u + 1013904223u; return (seed >> 8) % n; };
      for (int n = std::atoi(step.c_str() + 5); n > 0; --n) {
        Buttons b;
        const uint32_t k = rnd(14);
        b.up = k == 0; b.down = k == 1 || k == 2; b.left = k == 3; b.right = k == 4 || k == 5; b.a = k >= 6 && k <= 9; b.b = k == 10; b.x = k == 11; b.y = k == 12; b.start = k == 13;
        b.ctrl_on = 15;
        if (rnd(4) == 0) b.ctrl[1 + rnd(3)] = (uint16_t)(1u << rnd(13));
        if (rnd(200) == 0) b.typed = "ab7";
        one(b, "");
        Buttons up; up.ctrl_on = 15;
        for (uint32_t w = rnd(12); w; --w) one(up, "");
        if (rnd(60) == 0 && lobby.state == LobbyView::Open && !lobby.rooms.empty()) {
          LobbyView::Room& r = lobby.rooms[rnd((uint32_t)lobby.rooms.size())];
          if (r.phase == 2) { r.winners = {r.playing.empty() ? std::string() : r.playing[rnd((uint32_t)r.playing.size())].id}; r.over = true; r.phase = 0; r.playing.clear(); }
          else { r.phase = 2; r.over = false; r.playing.clear(); for (const auto& s : r.seats) if (s.there) r.playing.push_back(s); }
        }
        if (rnd(400) == 0) { if (lobby.rooms.size() > 1) lobby.rooms.pop_back(); }
        if (rnd(900) == 0) { lobby.state = LobbyView::Stopped; lobby.message = "The lobby closed."; }
      }
      std::printf("fuzz: done\n");
      continue;
    }
    if (step.rfind("tfuzz:", 0) == 0) {   // random presses on the replay page's timeline (open a replay first)
      uint32_t seed = 777;
      auto rnd = [&](uint32_t n) { seed = seed * 1664525u + 1013904223u; return (seed >> 8) % n; };
      for (int n = std::atoi(step.c_str() + 6); n > 0; --n) {
        Buttons b;
        bool* const all[] = {&b.up, &b.down, &b.left, &b.right, &b.a, &b.a, &b.x, &b.x, &b.z, &b.c_left, &b.c_right, &b.c_up, &b.c_down, &b.l, &b.r, &b.b, &b.y};
        const uint32_t k = rnd(17);
        if (menu.page_name() != "replay") { std::printf("tfuzz: left the page (%s)\n", menu.page_name().c_str()); return 1; }
        *all[k] = true;
        if (k == 15 && !menu.timeline_busy()) b.b = false;   // B would leave
        if ((k == 13 || k == 14) && !menu.timeline_busy()) b.l = b.r = false;   // L and R would change the tab
        one(b, "");
        for (uint32_t w = rnd(6); w; --w) one(Buttons{}, "");
      }
      std::printf("tfuzz: done\n");
      continue;
    }
    if (step == "time") {   // the menu's own work a frame (no picture drawn), and its texture memory
      const auto t0 = std::chrono::steady_clock::now();
      for (int n = 0; n < 300; ++n) one(Buttons{}, "");
      std::printf("time: %.3f ms a frame, %u KB of texture memory, %zu KB of commands\n",
                  std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / 300, canvas.memory_used() / 1024, fifo_bytes / 1024);
      continue;
    }
    if (step.rfind("j:", 0) == 0) {   // the lobby's state: j:open, j:refused, j:failed
      const std::string how = step.substr(2);
      lobby.state = how == "open" ? LobbyView::Open : LobbyView::Stopped;
      lobby.message = how == "refused" ? "The lobby is full: 16 of 16 players." : how == "failed" ? "No answer from the lobby after 20 seconds." : "";
      continue;
    }
    if (step == "v") { Buttons b; b.paste = true; one(b, ""); continue; }
    Buttons b;
    for (char c : step) {
      switch (c) {
        case 'u': b.up = true; break; case 'd': b.down = true; break; case 'l': b.left = true; break; case 'r': b.right = true; break;
        case 'a': b.a = true; break; case 'b': b.b = true; break; case 'x': b.x = true; break; case 'y': b.y = true; break;
        case 'L': b.l = true; break; case 'R': b.r = true; break; case 'S': b.start = true; break; case 'z': b.pad |= 0x0010; b.z = true; break;
        case '<': b.c_left = true; break; case '>': b.c_right = true; break; case '+': b.c_up = true; break; case '-': b.c_down = true; break;   // the C-stick
        case 'X': b.pad |= 0x0400; break;   // X held as the buttons' own bits (choosing the practice buttons)
        case 'U': b.pad |= 0x0008; break;   // the D-pad's up (the lobby's quick chat)
      }
    }
    b.any = true;
    one(b, "");
  }
  if (wav) sound_feed::close();
  return 0;
}
