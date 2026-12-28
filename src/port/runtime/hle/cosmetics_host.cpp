// Cosmetics on both engines (cosmetics_host.h).
// SPDX-License-Identifier: GPL-2.0-or-later
#include "cosmetics_host.h"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <filesystem>
#include <mutex>
#include <thread>

#include "host.h"
#include "lobby_service.h"
#include "ppc.h"
#include "slippi_online.h"
#include "slippi_playback.h"
#include "store.h"
#include "downloads.h"
#include "nucleus_net.h"
#include "yg_http.h"
#include "../cosmetics_audio/library.h"
#include "../cosmetics_audio/hps_file.h"
#include "../cosmetics_audio/lists.h"
#include "../cosmetics_audio/sfx.h"
#include "lobby_files.h"
#include "select_files.h"
#include "stage_music.h"
#include "gx_osd.h"
#include "../cosmetics_audio/lists.h"

namespace cosmetics_host {
namespace {
namespace match = cosmetics::match;

std::atomic<bool> g_others{true};
std::atomic<uint32_t> g_came{0};   // times another player's skins came
bool (*g_playing)() = nullptr;
bool (*g_practising)() = nullptr;

bool disc_file(const char* name, std::vector<uint8_t>& out) {
  uint32_t offset = 0, size = 0;
  if (!host::disc_find_file(name, &offset, &size) || !size || size > (64u << 20)) return false;
  out.resize(size);
  return host::disc_read(offset, out.data(), size);
}

bool g_watching = false;   // the match that plays is the room's, watched (the game's thread)

bool recording() { return !g_watching && ((g_playing && g_playing()) || slippi::playback::enabled()); }

// The room as its match began: the results screen comes after the room has moved on. The game's thread.
online::lobby::service::View g_view;

// Whose a port of the room is.
match::Wearer seat(const online::lobby::service::View& v, int port) {
  using W = match::Wearer;
  if (port >= (int)v.port.size()) return {W::Nobody, ""};
  const auto& p = v.port[(size_t)port];
  // A player sitting out keeps their skin on their door (it went as the loser made room after a match: 2026-12-25).
  if (p.kind != (int)online::lobby::SeatKind::Human && p.kind != (int)online::lobby::SeatKind::Out) return {W::Nobody, ""};   // a CPU, Phillip
  if (p.local >= 0 || p.mine) return {W::Mine, ""};    // this player's, a guest's on this PC
  if (p.id.empty() || !g_others.load()) return {W::Nobody, ""};
  return {W::Other, online::lobby::machine_of(p.id)};
}

// Whose a port of the room's match is, for a game that doesn't play it: by the match's players, whatever seats are taken
// in the room meanwhile.
match::Wearer watched(const online::lobby::service::View& v, int port) {
  using W = match::Wearer;
  if (port < 0 || port >= (int)v.recorded.size() || v.recorded[(size_t)port].id.empty() || !g_others.load()) return {W::Nobody, ""};
  return {W::Other, online::lobby::machine_of(v.recorded[(size_t)port].id)};
}
// The stage: this player's picture of it; in a room of a lobby with File sync on, the room owner's, for everyone.
match::Wearer stage_wearer(const online::lobby::service::View& v) {
  using W = match::Wearer;
  if (v.file_sync && !v.is_owner) return g_others.load() && !v.owner_machine.empty() ? W{W::Other, v.owner_machine} : W{W::Nobody, ""};
  return {W::Mine, ""};
}
}  // namespace

void begin_match() { if (!g_watching) g_view = online::lobby::service::view(); }

void watching(bool on) {
  g_watching = false;
  if (on) begin_match();
  g_watching = on;
}

bool room_look(int port, int subject, int kind, int& costume, std::function<void(const char*, std::vector<uint8_t>&)>& paint) {
  const online::lobby::service::View v = online::lobby::service::view();
  if (!v.in_room || v.phase != 2) return false;
  const bool stage = port < 0;
  const match::Wearer who = stage ? stage_wearer(v) : watched(v, port);
  if (who.who == match::Wearer::Nobody) return false;
  int slot = 0;
  if (!stage && costume >= cosmetics::costumes_of(subject)) {
    slot = costume - cosmetics::costumes_of(subject) + 1;
    const int base = match::base_costume(subject, slot, who);
    if (base < 0) return false;                         // neutral, as the game shows it
    costume = base;
  }
  paint = [=, c = costume](const char* name, std::vector<uint8_t>& bytes) { match::paint(name, bytes, stage, kind, c, slot, subject, who); };
  return true;
}

int room_portrait(bool match, int port, int character, int& costume, uint64_t& key, std::vector<uint8_t>& texels) {
  if (port < 0 || character < 0 || character > 25) return 0;
  const online::lobby::service::View v = match ? g_view : online::lobby::service::view();
  if (!v.in_room) return 0;
  const cosmetics::match::Wearer who = match ? watched(v, port) : seat(v, port);
  int slot = 0;
  if (costume >= cosmetics::costumes_of(character)) {
    slot = costume - cosmetics::costumes_of(character) + 1;
    const int base = cosmetics::match::base_costume(character, slot, who);
    if (base < 0) { costume = 0; return 0; }            // neutral, as the select shows it
    costume = base;
  }
  const auto p = cosmetics::match::picture(cosmetics::Which::Portrait, character, costume, slot, who);
  if (!p || p->width != 136 || p->height != 188) return 0;
  if (p->key == key) return 1;
  key = p->key;
  texels = p->texels;
  return 2;
}

bool online() {
  if (g_watching) return true;   // as its players' games have it
  if (g_view.in_room && g_view.phase == 2 && g_view.playing) return true;
  return slippi::online::session_mode() >= 0;
}

match::Wearer select_wearer(int port) {
  using W = match::Wearer;
  if (recording() || port < 0) return {W::Nobody, ""};
  // The room first: its last match's connection stays for the next one, so Slippi's session is still there on its select
  // (every port but the first was nobody's after an online match: the user, 2026-12-25).
  const online::lobby::service::View v = online::lobby::service::view();
  if (!v.in_room && slippi::online::session_mode() >= 0) return {port == 0 ? W::Mine : W::Nobody, ""};   // Slippi's select has one door: ours
  // Practising alone: a select of Training CE's. (Not by what the room says of them: it hears late that they are back.)
  if (g_practising && g_practising()) return {W::Mine, ""};
  return v.in_room ? seat(v, port) : match::Wearer{};
}

// Whose skin a port's fighter wears on this PC.
match::Wearer wearer(int port) {
  using W = match::Wearer;
  if (recording()) return {W::Nobody, ""};
  const online::lobby::service::View& v = g_view;
  if (port < 0) {
    begin_match();
    return v.in_room && v.phase == 2 && (v.playing || g_watching) ? stage_wearer(v) : W{W::Mine, ""};
  }
  if (g_watching) return watched(v, port);
  if (v.in_room && v.phase == 2 && v.playing) return seat(v, port);   // else they practise on their own
  if (slippi::online::session_mode() >= 0)             // Slippi's own modes: nobody else's skins can be known
    return {port == slippi::online::local_player_index() ? W::Mine : W::Nobody, ""};
  return {W::Mine, ""};
}

namespace {
// ---- the recomp (NTSC 1.02; ftdata.c, grdatfiles.c) -------------------------------------------------
constexpr uint32_t kLoadCostume = 0x80085820u, kLoadCostumeDemo = 0x800858E4u;   // ftData_80085820, ftData_800858E4 (kind, costume)
constexpr uint32_t kStageMarkers = 0x801C6228u;      // grDatFiles_801C6228 (map_head): the last thing the stage's loading calls
constexpr uint32_t kLoadArchive = 0x80017040u;       // lbArchive_80017040 (archive, file, out, symbol, ..., NULL)
constexpr uint32_t kCostumeLists = 0x803C0EC0u;      // CostumeListsForeachCharacter: a list (0x18 each) and how many, a kind each
constexpr uint32_t kCostumeFiles = 0x803C2360u;      // ftData_803C2360: a kind's costumes, {file, joint, matanim joint} each
constexpr uint32_t kDataFiles = 0x803C1F40u;         // ftData_803C1F40: a kind's own data, {file, symbol}
constexpr uint32_t kDataList = 0x804598B8u;          // gFtDataList: that data, loaded (its ftData)
constexpr uint32_t kStageArchives = 0x8049EE10u;     // grDatFiles_8049EE10: four of {archive, map_head, _}
constexpr uint32_t kStageKind = 0x8049E6C8u + 0x88u; // stage_info.grkind
constexpr uint32_t kStageDatas = 0x803DFEDCu;        // stage_datas: a kind's StageData, its file's name at +8
constexpr int kKinds = 0x21, kStages = 0x1BC / 4;

// Whose fighter is being made: both callers (Fighter_Create, ftDemo_CreateFighter) hold the Fighter in a register the
// call keeps. fp+4 its kind, +0xC its player, +0x619 its costume. -1: a file loaded for something else.
int port_of(const ppc::Context& c, int kind, int costume) {
  for (int r = 14; r < 32; ++r) {
    const uint32_t fp = c.r[r];
    if (fp < 0x80000000u || (fp & 3) || !host::try_ptr(fp, 0x620)) continue;
    if (host::rd32(fp + 4) == (uint32_t)kind && host::rd8(fp + 0x619) == (uint8_t)costume && host::rd8(fp + 0xC) < 6) return host::rd8(fp + 0xC);
  }
  return -1;
}

void load_costume(ppc::Context& c, uint8_t* m) {
  const uint32_t lr = c.lr;
  const int kind = (int)c.r[3], costume = (int)c.r[4];
  const int port = port_of(c, kind, costume);
  const uint32_t at = host::rd32(kCostumeLists + 8u * (uint32_t)kind) + 0x18u * (uint32_t)costume;
  const uint32_t files = host::rd32(kCostumeFiles + 4u * (uint32_t)kind) + 0xCu * (uint32_t)costume;
  if (host::rd32(at) == 0) {                            // the game's function, whole
    const uint32_t matanim = host::rd32(files + 8);
    c.r[3] = at + 0x14; c.r[4] = host::rd32(files); c.r[5] = at; c.r[6] = host::rd32(files + 4);
    c.r[7] = matanim ? at + 4 : 0; c.r[8] = matanim; c.r[9] = 0;
    c.cr[1] = 0;                                        // no floats among them (varargs)
    ppc::call(c, m, kLoadArchive);
    if (!matanim) host::wr32(at + 4, 0);
  }
  if (port >= 0 && kind >= 0 && kind < kKinds) {
    match::Loaded look, own;
    look.name = host::cstr(host::rd32(files));
    const uint32_t archive = host::rd32(at + 0x14);
    if (archive && host::try_ptr(archive, 0x44)) look.data = host::try_ptr(host::rd32(archive + 0x20));
    own.name = host::cstr(host::rd32(kDataFiles + 8u * (uint32_t)kind));
    const uint32_t data = host::rd32(kDataList + 4u * (uint32_t)kind);
    if (data) own.data = host::try_ptr(data);
    own.from_root = true;
    look.port = own.port = port; look.kind = own.kind = kind; look.costume = own.costume = costume;
    match::fighter(look, own);
  }
  c.lr = lr;
}

void stage_markers(ppc::Context& c, uint8_t*) {
  const uint32_t head = c.r[3];
  if (head) {                                           // the game's function, whole
    const uint32_t list = host::rd32(head + 0x28), n = host::rd32(head + 0x2C);
    if (list) for (uint32_t i = 0; i < n && (int32_t)n > 0; ++i)
      if (const uint32_t e = host::rd32(list + 4u * i)) host::wr32(e + 4, host::rd32(e + 4) | 0x04000000u);
  }
  match::Loaded f;
  const uint32_t kind = host::rd32(kStageKind);
  if (kind < (uint32_t)kStages)
    if (const uint32_t stage = host::rd32(kStageDatas + 4u * kind); stage && host::try_ptr(stage, 0xC))
      if (const uint32_t name = host::rd32(stage + 8)) f.name = host::cstr(name);
  for (uint32_t i = 0; head && i < 4; ++i) {
    const uint32_t archive = host::rd32(kStageArchives + 0xCu * i);
    if (!archive || host::rd32(kStageArchives + 0xCu * i + 4) != head || !host::try_ptr(archive, 0x44)) continue;
    f.data = host::try_ptr(host::rd32(archive + 0x20));
    break;
  }
  if (!f.name.empty()) match::stage(f);
}

// ---- the lobby's rooms: ours for the others, theirs for the match (runtime/online/lobby_skins.h) ----
// This player's skins in use on a character, every costume's (it may change at the last moment), the picked one first.
// Two characters in one are two subjects: Zelda and Sheik, the Ice Climbers (skin.h: 26 Nana).
std::vector<std::string> room_skins(int character, int costume) {
  std::vector<cosmetics::Skin> own;
  for (cosmetics::Skin& s : cosmetics::store::all_in_use(false))
    if (s.subject == character || (character == 18 && s.subject == 19) || (character == 19 && s.subject == 18) || (character == 14 && s.subject == 26))
      own.push_back(std::move(s));
  std::stable_partition(own.begin(), own.end(), [&](const cosmetics::Skin& s) { return s.slot ? online::lobby::costumes_of(character) + s.slot - 1 == costume : s.costume == costume; });
  std::vector<std::string> out;
  for (const cosmetics::Skin& s : own) out.push_back(cosmetics::to_json(s));
  return out;
}
// File sync on and this player owns the room: their stage skins in use, for everyone's picture of the stage.
bool owns_synced_room() {
  const online::lobby::service::View v = online::lobby::service::view();
  return v.in_room && v.file_sync && v.is_owner;
}
std::vector<std::string> room_stage_skins() {
  std::vector<std::string> out;
  if (owns_synced_room())
    for (const cosmetics::Skin& s : cosmetics::store::all_in_use(true)) out.push_back(cosmetics::to_json(s));
  return out;
}
void room_skins_came(const std::string& machine, const std::vector<std::string>& texts) {
  std::vector<cosmetics::Skin> skins;
  for (const std::string& t : texts) {
    cosmetics::Skin s;
    if (cosmetics::from_json(t, s)) skins.push_back(std::move(s));   // checked: only colours (a fighter's, or the room owner's stage skins)
  }
  if (!texts.empty()) host::log("cosmetics: %d skins of another player in the room", (int)skins.size());
  for (const cosmetics::Skin& s : skins) if (!s.source.sha256.empty()) cosmetics::nucleus::net::want(s);   // made on a file of SSBM Nucleus': fetched from there
  match::put_player(machine, std::move(skins));
  ++g_came;
}

}  // namespace

bool disc_plain(const std::string& path, std::vector<uint8_t>& out) {
  uint32_t at = 0, size = 0;
  if (!host::disc_find_file(path, &at, &size) || !size || size > (64u << 20)) return false;
  out.resize(size);
  return host::disc_read_plain(at, out.data(), size);
}

// The sounds the player replaced, laid over the banks as the game reads them. Each is checked against this disc first:
// the file's size, and where the sample is in it. A bank already in the game's memory is not read again.
void sfx_apply() {
  std::vector<host::DiscPatch> patches;
  int sounds = 0, left = 0;
  for (const cosmetics_audio::sfx::Overlay& o : cosmetics_audio::sfx::overlays()) {
    uint32_t at = 0, size = 0;
    bool fits = host::disc_find_file(o.path, &at, &size) && size == o.file_size;
    for (const cosmetics_audio::sfx::Piece& c : o.checks) {
      std::vector<uint8_t> has(c.bytes.size());
      fits = fits && (uint64_t)c.at + c.bytes.size() <= size && host::disc_read_plain(at + c.at, has.data(), (uint32_t)has.size()) && has == c.bytes;
    }
    for (const cosmetics_audio::sfx::Piece& p : o.pieces) fits = fits && (uint64_t)p.at + p.bytes.size() <= size;
    if (!fits) { ++left; continue; }
    for (const cosmetics_audio::sfx::Piece& p : o.pieces) patches.push_back({at + p.at, p.bytes});
    ++sounds;
  }
  if (sounds || left) host::log("sound effects: %d of the player's sounds over the disc's%s", sounds, left ? " (some do not fit this disc and are left out)" : "");
  host::set_disc_overlay(std::move(patches));
}

void start(const std::string& folder) {
  match::Hooks h;
  h.disc_file = disc_file;
  h.wearer = wearer;
  h.wrote = [](uint8_t* at, uint32_t bytes) {
    // The recomp's renderer keeps what it has seen of RAM until it is told of a write; Native's compares.
    if (!host::native_retrace && host::ram && at >= host::ram) host::mark_ram_write(0x80000000u + (uint32_t)(at - host::ram), bytes);
  };
  h.log = [](const std::string& s) { host::log("%s", s.c_str()); };
  match::set_hooks(std::move(h));
  online::lobby::service::SkinHooks room;
  room.mine = room_skins;
  room.room = room_stage_skins;
  room.all = [] { std::vector<std::string> out; for (const cosmetics::Skin& s : cosmetics::store::all_in_use(false)) out.push_back(cosmetics::to_json(s)); return out; };
  room.generation = [] { return cosmetics::store::generation() * 2 + (owns_synced_room() ? 1 : 0); };
  room.want = [] { return g_others.load(); };
  room.got = room_skins_came;
  online::lobby::service::set_skin_hooks(std::move(room));
  // The players' own files between a room's games (lobby_files.h), in a lobby with File sync on. Songs first: the
  // room owner's that are in one of their lists, so every game of the room can play what the owner's lists pick.
  online::lobby::service::FileHooks files;
  files.mine = [](bool room_owner, int, const std::string& lobby_song) {
    std::vector<online::lobby::service::FileOwn> out;
    for (const cosmetics_audio::library::Song& s : cosmetics_audio::library::list()) {
      if (s.stale) continue;
      const std::string path = cosmetics_audio::library::hps_path(s.id);
      // The lobby's own song (this player owns the lobby and chose one of theirs), and a room owner's songs in lists.
      const bool lobbys = !lobby_song.empty() && online::lobby::service::file_hash(path) == lobby_song;
      if (lobbys || (room_owner && cosmetics_audio::lists::in_lists(s.id) > 0)) out.push_back({path, (uint8_t)online::lobby::files::kSong});
    }
    return out;
  };
  files.generation = [] { return cosmetics_audio::library::generation() * 1000003ull + cosmetics_audio::lists::generation(); };
  files.check = [](uint8_t kind, const std::vector<uint8_t>& bytes) {   // another player's file: read by our own reader first
    if (kind != online::lobby::files::kSong) return false;
    cosmetics_audio::hps::File song;
    return cosmetics_audio::hps::parse(bytes.data(), bytes.size(), song) && !song.blocks.empty();
  };
  files.cache = (std::filesystem::u8path(folder) / "sync_cache").u8string();
  online::lobby::service::set_file_hooks(std::move(files));
  // Which song a File sync room plays (hle/stage_music.h): the room owner's game tells the room, the others hear it.
  online::lobby::service::set_song_hook(stage_music::room_said);
  stage_music::Room songs;
  songs.role = stage_music::lobby_role;
  songs.tell = online::lobby::service::tell_song;
  songs.file_path = online::lobby::service::file_path;
  songs.hash_of = stage_music::file_hash;
  songs.winner_song = [](int port) {   // only in a match of a room this PC is in (the lobby's File sync brought the file)
    const online::lobby::service::View v = online::lobby::service::view();
    return v.in_room && v.file_sync ? online::lobby::service::victory_song_path(port) : std::string();
  };
  stage_music::set_room(std::move(songs));
  stage_music::set_name_hook([](const std::string& name) { gx::osd::show_song(name); });   // "Song name in a match"
  cosmetics::store::on_change([] { match::prepare(); });
  cosmetics::store::open((std::filesystem::u8path(folder) / "cosmetics").u8string());
  // What the player got from SSBM Nucleus (cosmetics/nucleus), and the worker that asks the site when the menu's page
  // is open (docs/nucleus-downloads-2026-12-27.md). Nothing is asked until then.
  cosmetics::downloads::open((std::filesystem::u8path(folder) / "cosmetics").u8string());
  cosmetics::nucleus::net::start([](const std::string& url, const std::vector<std::string>& headers, size_t most) {
    const online::yg::http::Reply r = online::yg::http::fetch_file(url, headers, most);
    return cosmetics::nucleus::net::Reply{r.status, r.body, r.error};
  }, cosmetics::nucleus::user_agent("", ""), disc_file);   // (the contact the site asks for: to be given before a release)
  cosmetics_audio::library::open((std::filesystem::u8path(folder) / "cosmetics" / "audio").u8string());   // the player's songs
  cosmetics_audio::lists::open((std::filesystem::u8path(folder) / "cosmetics" / "audio").u8string());     // and where each plays
  cosmetics_audio::sfx::open((std::filesystem::u8path(folder) / "cosmetics" / "audio").u8string());       // and the sounds replaced
  sfx_apply();
}

void install() {
  if (slippi::playback::enabled()) return;
  if (!ppc::redirect_to_host(kLoadCostume, load_costume) || !ppc::redirect_to_host(kLoadCostumeDemo, load_costume) ||
      !ppc::redirect_to_host(kStageMarkers, stage_markers))
    host::log("cosmetics: a loading function is a mod's here; some skins don't show");
}

// ---- the character select's fighters (model_file) ----
namespace {
struct ModelJob {
  std::string file; int kind, costume, slot; bool own; match::Wearer who; int stamp;
  bool operator==(const ModelJob& o) const {   // (the file says the kind)
    return file == o.file && costume == o.costume && slot == o.slot && own == o.own && stamp == o.stamp &&
           who.who == o.who.who && who.player == o.who.player;
  }
};
struct ModelFile { ModelJob job; bool ready = false; std::vector<uint8_t> bytes; };
struct Models {
  std::mutex mutex;
  std::condition_variable wake;
  std::deque<std::shared_ptr<ModelFile>> files;   // the last asked for is last
  std::deque<ModelJob> skins;                     // made ahead: the first costumes that wear a skin
  std::deque<ModelJob> turns[4];                  // and each port's fighter's other costumes, which X and Y turn to
  std::pair<int, bool> skins_for{0, false};       // the stamp the first were listed for, with the files in memory
  std::vector<std::string> warmed;                // fighters whose animations have been read ahead ("PlFx")
  bool running = false;
};
// Never destroyed: its thread may be reading as the program ends.
Models& models() { static Models* m = new Models; return *m; }

std::vector<uint8_t> model_make(const ModelJob& j) {
  const int subject = cosmetics::subject_of(j.file);
  std::vector<uint8_t> bytes;
  if (subject < 0) return bytes;
  if (!j.own && j.slot > 0) return match::costume_copy(subject, j.slot, j.who, false);
  const std::string name = j.own ? j.file.substr(0, 4) + ".dat" : j.file;
  // The US game's own copy first, as the game looks.
  if (!disc_file((name.substr(0, name.size() - 3) + "usd").c_str(), bytes) && !disc_file(name.c_str(), bytes)) return {};
  match::paint(name, bytes, false, j.kind, j.costume, j.slot, subject, j.who);
  return bytes;
}

bool model_there(const Models& m, const ModelJob& j) {
  return std::any_of(m.files.begin(), m.files.end(), [&](const auto& f) { return f->job == j; });
}

// What is asked for last is kept, up to 32 MB (a file is 0.1 to 0.8).
void model_trim(Models& m) {
  size_t bytes = 0;
  for (const auto& f : m.files) bytes += f->bytes.size();
  while (m.files.size() > 4 && (bytes > (32u << 20) || m.files.size() > 160)) {
    bytes -= std::min(bytes, m.files.front()->bytes.size());
    m.files.pop_front();
  }
}

// Nothing to wait for: the file is in memory (select_files.h) and no skin has to go on it.
bool model_at_once(const ModelJob& j) {
  if (!select_files::ready() || (!j.own && j.slot > 0)) return false;
  const int subject = cosmetics::subject_of(j.file);
  const std::string name = j.own ? j.file.substr(0, 4) + ".dat" : j.file;
  uint32_t at = 0, size = 0;
  if (subject < 0 || match::paints(name, j.costume, j.slot, subject, j.who)) return false;
  return (host::disc_find_file(name.substr(0, name.size() - 3) + "usd", &at, &size) || host::disc_find_file(name, &at, &size)) &&
         host::disc_kept(at, size);
}

// The game reads a few hundredths of these for a fighter; read once here, they come from Windows' memory then.
void model_warm(const std::string& pl) {
  const std::string who = pl == "PlPp" ? "Pn" : pl.substr(2);
  std::vector<uint8_t> bytes;
  disc_file((pl + "AJ.dat").c_str(), bytes);
  if (!disc_file(("GmRstM" + who + ".usd").c_str(), bytes)) disc_file(("GmRstM" + who + ".dat").c_str(), bytes);
}

void model_worker() {
  Models& m = models();
  std::unique_lock<std::mutex> lock(m.mutex);
  for (;;) {
    std::shared_ptr<ModelFile> f;
    for (auto it = m.files.rbegin(); it != m.files.rend() && !f; ++it) if (!(*it)->ready) f = *it;   // the newest first
    if (!f) {
      // Nobody waits: one made ahead, the other costumes of who stands in a door first.
      std::deque<ModelJob>* from = nullptr;
      for (auto& t : m.turns) if (!from && !t.empty()) from = &t;
      if (!from && !m.skins.empty()) from = &m.skins;
      if (!from) { m.wake.wait(lock); continue; }
      const ModelJob job = std::move(from->front());
      from->pop_front();
      if (model_there(m, job)) continue;
      lock.unlock();
      auto made = std::make_shared<ModelFile>();
      made->job = job;
      made->bytes = model_make(job);
      made->ready = true;
      lock.lock();
      if (!made->bytes.empty() && !model_there(m, job)) { m.files.push_back(std::move(made)); model_trim(m); }
      continue;
    }
    const std::string pl = f->job.file.substr(0, 4);
    const bool warm = !select_files::ready() && std::find(m.warmed.begin(), m.warmed.end(), pl) == m.warmed.end();
    if (warm) m.warmed.push_back(pl);
    const bool more = std::any_of(m.files.begin(), m.files.end(), [&](const auto& o) { return !o->ready && o != f; });
    lock.unlock();
    std::vector<uint8_t> bytes = model_make(f->job);
    lock.lock();
    f->bytes = std::move(bytes);
    f->ready = true;
    model_trim(m);
    if (warm && more) m.warmed.pop_back();   // the door's other file first
    if (warm && !more) { lock.unlock(); model_warm(pl); lock.lock(); }
  }
}

void model_start(Models& m) {   // under its lock
  if (!m.running) { m.running = true; std::thread(model_worker).detach(); }
  m.wake.notify_one();
}

// The first costumes of all fighters that wear a skin, for this player's own doors: made before the coin gets there.
void model_skins_ahead(int stamp) {
  Models& m = models();
  const std::pair<int, bool> now{stamp, select_files::ready()};
  {
    std::lock_guard<std::mutex> lock(m.mutex);
    if (m.skins_for == now || !now.second) return;
    m.skins_for = now;
  }
  std::deque<ModelJob> jobs;
  const match::Wearer who{match::Wearer::Mine};
  for (int subject = 0; subject < 27; ++subject) {
    const std::string file = cosmetics::costume_file(subject, 0);
    if (file.size() < 8) continue;
    const int kind = file.compare(0, 4, "PlGw") == 0 ? 24 : 0;   // his colours alone hang on it (match::paint)
    if (match::paints(file, 0, 0, subject, who)) jobs.push_back({file, kind, 0, 0, false, who, stamp});
    if (match::paints(file.substr(0, 4) + ".dat", 0, 0, subject, who)) jobs.push_back({file, kind, 0, 0, true, who, stamp});
  }
  std::lock_guard<std::mutex> lock(m.mutex);
  m.skins = std::move(jobs);
  if (!m.skins.empty()) model_start(m);
}

std::deque<ModelJob> model_turns(const ModelJob& now) {
  std::deque<ModelJob> jobs;
  const int subject = cosmetics::subject_of(now.file);
  if (subject < 0) return jobs;
  for (int c = 0; c < cosmetics::costumes_of(subject); ++c) {
    const std::string file = cosmetics::costume_file(subject, c);
    if (file.size() >= 8 && (c != now.costume || now.slot)) jobs.push_back({file, now.kind, c, 0, false, now.who, now.stamp});
  }
  return jobs;
}
}  // namespace

static int stamp_now() { return (int)((cosmetics::store::generation() * 4099u + g_came.load() * 2u + (g_others.load() ? 1u : 0u)) & 0x3FFFFFFF) + 1; }

int model_stamp() {
  const int stamp = stamp_now();
  model_skins_ahead(stamp);
  return stamp;
}

int model_file(int port, const std::string& file, int kind, int costume, int slot, bool own, void* to, uint32_t room) {
  if (file.size() < 8) return 0;
  const ModelJob job{file, kind, costume, slot, own, select_wearer(port), stamp_now()};
  Models& m = models();
  std::lock_guard<std::mutex> lock(m.mutex);
  auto it = std::find_if(m.files.begin(), m.files.end(), [&](const auto& f) { return f->job == job; });
  if (it == m.files.end()) {
    auto f = std::make_shared<ModelFile>();
    f->job = job;
    if (model_at_once(job)) {
      f->bytes = model_make(job);
      f->ready = true;
    }
    m.files.push_back(f);
    model_trim(m);
    if (!f->ready) { model_start(m); return -1; }
    it = std::prev(m.files.end());
  }
  const std::shared_ptr<ModelFile> f = *it;
  m.files.erase(it);
  m.files.push_back(f);
  if (!f->ready) return -1;
  if (to && !own && port >= 0 && port < 4) {   // the door has its fighter: their other costumes next
    m.turns[port] = model_turns(job);
    model_start(m);
  }
  if (to && f->bytes.size() <= room) std::memcpy(to, f->bytes.data(), f->bytes.size());
  return (int)f->bytes.size();
}

void set_playback(bool (*playing)()) { g_playing = playing; }
void set_practising(bool (*practising)()) { g_practising = practising; }
void set_show_others(bool on) { g_others = on; }
bool show_others() { return g_others.load(); }

}  // namespace cosmetics_host
