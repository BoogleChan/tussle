// The Source Port's host (source_host.h). The game library calls the host at the console's hardware
// level (MuHostApi in runtime/abi/mu_host.h: GX FIFO, VI, pads, DVD, memory card, AI/DSP/ARAM); each
// callback here is an adapter onto the runtime the recomp already uses.
//
// Milestone A (docs/source-port-plan-2026-12-18.md): boot to the title screen and play a local match.
// What is not here yet, and is answered "none" until it is: Slippi's menus and online (with early
// inputs), and replays.
//
// Our own host, written with Melee Unlocked 1.0.95's app/source_host.cpp (GPL-2.0-or-later) as the
// reference: the memory layout, the library mapping (source_image) and the callbacks' behaviour
// follow it.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "source_host.h"
#include "canvas.h"
#include "lab_parts.h"        // parts of replays for Training CE's Lab
#include "launcher_host.h"   // the windows over the game

#include <windows.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <ctime>
#include <memory>
#include <thread>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <unordered_map>
#include <vector>

#include "audio_core.h"
#include "audio.h"
#include "ax_ucode.h"
#include "gx_core.h"
#include "host.h"
#include "card_backup.h"
#include "gecko_data.h"
#include "stage_music.h"     // Cosmetics > Audio: a stage's song from the player's list
#include "exi_slippi.h"     // Slippi's game files (its patched menus, the online CSS)
#include "jukebox.h"
#include "native_recording_codes.h"   // generated (tools/native_recording_codes.py)
#include "native_replay_stream.h"
#include "native_savestate.h"
#include "offline_input_delay.h"
#include "options_entry.h"   // the port's rows in Melee's menus: the page they ask for
#include "phillip_ai.h"      // Phillip on a port: what he sees, and his controller
#include "phillip_menu.h"    // and choosing him on the character select
#include "sound_menu.h"      // the port's audio settings on Options > Sound
#include "video_menu.h"      // and its video settings on Options > Video
#include "controllers_menu.h"   // and the controllers' on Options > Controllers
#include "online_menu.h"        // and the online settings on Online Play > Settings, Options > Online
#include "options_label.h"   // and their labels and descriptions, made from the game's own
#include "lobby_history.h"   // the player's own lobby code
#include "lobby_service.h"   // the YouGame lobby's room on VS mode's select
#include "cosmetics_host.h"
#include "select_files.h"      // the select's fighters, in memory
#include "event_clip_files.h"   // the event menu's recorded examples
#include "lobby_watch.h"     // watching a lobby room's match (the replay player below plays its stream)
#include "window.h"          // window_pump while a watched game waits for its stream
#include "yg_session.h"      // and Online > Lobby's YouGame sign-in
#include "slippi_net.h"      // ROLLBACK_MAX_FRAMES
#include "slippi_online.h"
#include "lobby_match.h"
#include "menu_sounds.h"
#include "spectate_room.h"   // spectating a lobby room in a window over the lobby
#include "watch_states.h"    // and looking back in its match
#include "practice_sees.h"
#include "guest_ports.h"   // solo practice from a lobby: what calls the player back
#include "slippi_playback.h"
#include "slippilib/SlippiGame.h"
#include "training_ce_files.h"   // Training CE's art files (built once into DiscFiles)
// The game/host interface. Inside a namespace of its own: the runtime's state digest (state_digest.h)
// has an older MuStatePod of the same name. The header holds only types and constants.
#include <stdint.h>
namespace mu {
#include "mu_host.h"
}
// ARAM for the game: 32 MB (mu_host_aram.h).
#include "mu_host_aram.h"


namespace source_port {
namespace {
using mu::MuHostApi; using mu::MuGameApi; using mu::MuGameEntry; using mu::MuPadStatus; using mu::MuDiscDone;
using mu::MuLobbyView; using mu::MuLobbyPort; using mu::MuLobbyRequest;
using mu::MU_LOBBY_PICK; using mu::MU_LOBBY_SEAT; using mu::MU_LOBBY_START; using mu::MU_LOBBY_STAGE; using mu::MU_LOBBY_TEAMS;
using mu::MU_LOBBY_MATCH_END; using mu::MuLobbyMenu;
using mu::MU_LOBBY_MENU_CREATE; using mu::MU_LOBBY_MENU_JOIN; using mu::MU_LOBBY_MENU_LEAVE;

// ---- where the game's memory sits (Melee Unlocked 1.0.95's layout) ----
constexpr uintptr_t MEM1_BASE = 0x80000000u;
constexpr uint32_t MEM1_SIZE = 40u << 20;   // the console's 24 MB, grown for 8-byte pointers; the game image follows
constexpr uintptr_t LOCKED_CACHE_BASE = 0xE0000000u;
constexpr uint32_t LOCKED_CACHE_SIZE = 16u << 10;
// Right after MEM1, so the game's own statics (the font atlas, static textures) have an address the
// GX texture and display-list registers can hold: 26 bits, the first 64 MB.
constexpr uintptr_t GAME_IMAGE_BASE = 0x82800000u;
constexpr uintptr_t GAME_IMAGE_HOLD_END = 0x84000000u;

// The game's memory must sit where the console had it and the game library must load at
// GAME_IMAGE_BASE. The program holds both engines, and the engine is chosen only after the settings
// and the launcher (Settings > Game > Engine), so these ranges are held from before main, before
// anything can allocate there. The Source Port takes them over (reserve_memory, run); the recomp
// gives them back (release_reservations).
struct AddressHold {
  void* base = nullptr;
  AddressHold(uintptr_t at, size_t size) { base = VirtualAlloc((void*)at, size, MEM_RESERVE, PAGE_NOACCESS); }
  void release() { if (base) VirtualFree(base, 0, MEM_RELEASE); base = nullptr; }
};
AddressHold g_mem1_hold(MEM1_BASE, MEM1_SIZE);
AddressHold g_locked_cache_hold(LOCKED_CACHE_BASE, LOCKED_CACHE_SIZE);
AddressHold g_game_image_reservation(GAME_IMAGE_BASE, GAME_IMAGE_HOLD_END - GAME_IMAGE_BASE);
// The replay preview's models (Canvas's high region), right after the first 64 MB. Held on its own: if something is
// already there, only that room is lost, not the game's.
constexpr uintptr_t MODEL_MEMORY_BASE = 0x84000000u;
constexpr uint32_t MODEL_MEMORY_SIZE = 64u << 20;
AddressHold g_model_memory_hold(MODEL_MEMORY_BASE, MODEL_MEMORY_SIZE);
// The game library's own large buffers (mu_work.h), right after the models: as statics they grew the image into the in-game
// menu's memory (2026-12-24: the lobby's screens didn't open). If something is already here, the models give up their end.
constexpr uintptr_t WORK_MEMORY_BASE = MODEL_MEMORY_BASE + MODEL_MEMORY_SIZE;
constexpr uint32_t WORK_MEMORY_SIZE = 40u << 20;   // 15 the menus, 21 Hazard Mode's pieces (2026-12-27)
AddressHold g_work_memory_hold(WORK_MEMORY_BASE, WORK_MEMORY_SIZE);
uint8_t* g_work_memory = nullptr;
// The in-game menu's pictures, 32 MB and Canvas's fixed areas, after all that: their own, so the game library's size takes
// nothing from them (the user, 2026-12-24). If something is already here they go after the image, as before.
constexpr uintptr_t PICTURE_MEMORY_BASE = WORK_MEMORY_BASE + WORK_MEMORY_SIZE;
constexpr uint32_t PICTURE_MEMORY_SIZE = 34u << 20;
AddressHold g_picture_memory_hold(PICTURE_MEMORY_BASE, PICTURE_MEMORY_SIZE);
void* h_work_memory(uint32_t* size) { *size = WORK_MEMORY_SIZE; return g_work_memory; }

const char* const kGameLibrary = "melee_game.dll";
// What the game image leaves of the first 64 MB (from 0x83000000 at the lowest): the in-game menu's palettes, which GX
// reaches nowhere else, and its pictures too when their own memory (PICTURE_MEMORY_BASE) was taken.
constexpr uintptr_t MENU_MEMORY_LOWEST = 0x83000000u;
constexpr uintptr_t MENU_MEMORY_END = 0x84000000u;
constexpr uint32_t MENU_MEMORY_LEAST = 10u << 20;   // with the pictures: less than this and the menu stays closed
constexpr uint32_t PALETTE_MEMORY_LEAST = 1u << 20;   // for palettes alone
std::atomic<bool> g_menu_memory{false};
MuGameApi g_game{};
audio_core::State g_audio;
void (*g_shutdown)(int) = nullptr;
int g_exit_code = 0;

// The game's frames cannot be unwound through: an exit asked for inside a callback (window closed,
// Quit) runs the program's exit sequence here and ends the process.
template <class F> void guarded(F&& f) {
  try {
    f();
  } catch (const ExitRequested& stop) {
    g_exit_code = stop.code;
    if (g_shutdown) g_shutdown(stop.code);
    host::end_process(stop.code);
  }
}

// Logged once per callback the game asks for that this host doesn't serve (yet).
void unserved(const char* what) {
  static std::unordered_map<std::string, bool> seen;
  if (!seen.emplace(what, true).second) return;
  host::log("source port: %s is not served by this host; the game goes on without it", what);
}

uint32_t be32(const uint8_t* p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

// ---- AX: the native game's sound memory is in host byte order ----
uint16_t ax_native_rd16(uint32_t addr) { uint16_t v; std::memcpy(&v, host::ptr(addr, 2), 2); return v; }
uint32_t ax_native_rd32(uint32_t addr) { uint32_t v; std::memcpy(&v, host::ptr(addr, 4), 4); return v; }
void ax_native_wr16(uint32_t addr, uint16_t v) { std::memcpy(host::ptr(addr, 2), &v, 2); }
void ax_native_wr32(uint32_t addr, uint32_t v) { std::memcpy(host::ptr(addr, 4), &v, 4); }

// ---- the disc's file table, for the game's entry numbers ----
struct FstFile { uint32_t offset = 0, length = 0; bool dir = false; };
std::vector<FstFile> g_fst;
std::unordered_map<std::string, int32_t> g_paths;   // lower-case "/path" -> entry

bool read_fst() {
  uint8_t header[0x440];
  if (!host::disc_read(0, header, sizeof header)) return false;
  const uint32_t fst_offset = be32(header + 0x424), fst_size = be32(header + 0x428);
  if (fst_size < 12 || fst_size > (16u << 20)) return false;
  std::vector<uint8_t> fst(fst_size);
  if (!host::disc_read(fst_offset, fst.data(), fst_size)) return false;
  const uint32_t count = be32(fst.data() + 8);
  if (count < 1 || (uint64_t)count * 12 > fst_size) return false;
  const char* names = (const char*)fst.data() + count * 12;
  g_fst.assign(count, FstFile{});
  g_paths.clear();
  std::vector<std::pair<uint32_t, std::string>> dirs{{count, ""}};   // (end entry, path) of open directories
  for (uint32_t i = 1; i < count; ++i) {
    while (dirs.size() > 1 && i >= dirs.back().first) dirs.pop_back();
    const uint8_t* e = fst.data() + i * 12;
    const uint32_t name_at = count * 12 + (be32(e) & 0xFFFFFFu);
    if (name_at >= fst_size) return false;
    std::string name(names + (be32(e) & 0xFFFFFFu), strnlen(names + (be32(e) & 0xFFFFFFu), fst_size - name_at));
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char ch) { return (char)std::tolower(ch); });
    const std::string full = dirs.back().second + "/" + name;
    g_fst[i] = {be32(e + 4), be32(e + 8), e[0] != 0};
    g_paths[full] = (int32_t)i;
    if (e[0]) dirs.push_back({be32(e + 8), full});
  }
  // The boot loader leaves the disc header at the start of MEM1, then the OS globals. The native game
  // reads those words as ordinary integers, so they are in host byte order.
  std::memcpy((void*)MEM1_BASE, header, 0x20);
  auto low = [](uint32_t offset, uint32_t value) { std::memcpy((void*)(MEM1_BASE + offset), &value, 4); };
  low(0x28, 24u << 20);      // physical memory size
  low(0xCC, 0);              // TV mode: NTSC
  low(0xF0, 24u << 20);      // simulated memory size
  low(0xF8, 162000000u);     // bus clock
  low(0xFC, 486000000u);     // core clock
  return true;
}

// ---- Slippi's game files ----
// Slippi's online menus read Slippi's own copies of some menu files (the Online Play rows' labels and
// descriptions, the stage select, the connect-code screen) and its CSS files. On the Recomp, Slippi's
// code asks the Slippi device for them (exi_slippi.cpp); the native game reads files only through the
// disc, so they are put in the disc's file table here, at offsets past the end of any disc, and read
// from memory. They are built by the same code as the Recomp's (slippi::game_file). The list is
// Melee Unlocked 1.0.95's (source_host.cpp load_system_files). If one that the Sys folder should have
// cannot be built, Slippi's menus stay off for the run instead of mixing patched and vanilla files.
struct SlippiFile { uint32_t start; const std::vector<uint8_t>* data; };
std::vector<SlippiFile> g_slippi_files;
bool g_slippi_menus = false;
constexpr uint32_t kSlippiFileBase = 0x60000000u;   // past the largest GameCube disc (1.46 GB)
constexpr uint32_t kSlippiFileEnd = 0x70000000u;

void load_slippi_files() {
  static const char* const kNames[] = {
    "MnMaAll.usd", "MnMaAll.dat", "SdMenu.usd", "SdMenu.dat", "MnSlMap.usd", "MnSlMap.dat",
    "SdSlChr.usd", "SdSlChr.dat", "MnExtAll.usd", "MnExtAll.dat", "slpCSS.dat", "GameSetup_gui.dat",
    "SlippiCSS_gui.dat",
  };
  g_slippi_files.clear();
  g_slippi_menus = false;
  struct Entry { std::string path; uint32_t start; const std::vector<uint8_t>* data; };
  std::vector<Entry> entries;
  uint32_t next = kSlippiFileBase;
  for (const char* name : kNames) {
    const std::vector<uint8_t>& data = slippi::game_file(name);
    if (data.empty()) {
      // Slippi 3.7.0's CSS file: the native CSS falls back to slpCSS.dat without it.
      if (std::strcmp(name, "SlippiCSS_gui.dat") == 0) { host::log("slippi files: %s left out", name); continue; }
      host::log("slippi files: %s cannot be built; Slippi's menus are off for this run", name);
      return;
    }
    if (uint64_t(next) + data.size() > kSlippiFileEnd) { host::log("slippi files: too large; Slippi's menus are off"); return; }
    std::string path = std::string("/") + name;
    std::transform(path.begin(), path.end(), path.begin(), [](unsigned char ch) { return (char)std::tolower(ch); });
    entries.push_back({path, next, &data});
    next += ((uint32_t)data.size() + 0xFFFFu) & ~0xFFFFu;   // a 64 KB slot each: reads run past the end
  }
  uint32_t replaced = 0, added = 0;
  for (const Entry& e : entries) {
    auto found = g_paths.find(e.path);
    int32_t entry;
    if (found != g_paths.end()) {
      if (g_fst[found->second].dir) { host::log("slippi files: %s is a folder on this disc", e.path.c_str()); return; }
      entry = found->second;
      ++replaced;
    } else {
      entry = (int32_t)g_fst.size();
      g_fst.push_back({});
      g_paths[e.path] = entry;
      ++added;
    }
    g_fst[entry] = {e.start, (uint32_t)e.data->size(), false};
    g_slippi_files.push_back({e.start, e.data});
  }
  g_slippi_menus = true;
  host::log("slippi files: %u of the disc's replaced, %u added", replaced, added);
}

// A read inside the Slippi files' range: true (and *ok) when it was one.
bool read_slippi_file(uint32_t offset, void* dst, uint32_t size, bool* ok) {
  if (offset < kSlippiFileBase || offset >= kSlippiFileEnd) return false;
  *ok = false;
  for (const SlippiFile& f : g_slippi_files) {
    const uint32_t length = (uint32_t)f.data->size();
    const uint32_t slot = (length + 0xFFFFu) & ~0xFFFFu;
    if (offset < f.start || offset - f.start >= slot) continue;
    // The game reads in 32-byte-rounded pieces, so its last read runs a few bytes past the end, into
    // what is padding on a disc: zeros, up to the file's slot.
    const uint32_t at = offset - f.start;
    if (size > slot - at) break;
    const uint32_t have = at < length ? std::min(size, length - at) : 0u;
    if (have) std::memcpy(dst, f.data->data() + at, have);
    std::memset((uint8_t*)dst + have, 0, size - have);
    *ok = true;
    break;
  }
  return true;
}

// ---- the callbacks ----
void h_log(const char* text) {
  std::string line = text ? text : "";
  while (!line.empty() && (line.back() == '\n' || line.back() == '\r')) line.pop_back();
  if (!line.empty()) host::log("[game] %s", line.c_str());
}
void h_panic(const char* file, int32_t line, const char* message) {
  host::log("game panic at %s:%d", file ? file : "?", line);
  void* frames[32];
  const USHORT count = CaptureStackBackTrace(0, 32, frames, nullptr);
  for (USHORT i = 0; i < count; ++i) {
    const uintptr_t pc = reinterpret_cast<uintptr_t>(frames[i]);
    if (pc > GAME_IMAGE_BASE && pc < GAME_IMAGE_BASE + host::game_image_size)
      host::log("  stack: melee_game.dll+0x%llX", (unsigned long long)(pc - 1 - GAME_IMAGE_BASE));
  }
  host::die("game stopped at %s:%d: %s", file ? file : "?", line, message ? message : "");
}
uint64_t h_ticks() { return host::cpu->tb; }
// The date the game's calendar works from.
uint64_t h_boot_time() { return host::console_epoch_ticks(); }

void native_audio_done(void*) { if (g_game.ai_dma_done) g_game.ai_dma_done(); }
void native_audio_tick() { audio_core::tick(g_audio, host::cpu->tb, host::TB_HZ, native_audio_done, nullptr); }

// The game busy-waits through this: time moves on as it does for the recomp's idle loops, the sound
// clock is served, and the retrace comes when its time is due.
bool g_resim = false;   // the game re-simulates frames after a rollback load (resim_phase): no time passes
void h_poll() {
  if (g_resim) return;   // a re-simulated frame never waits on the machine
  guarded([] {
    host::advance_time(2048);
    native_audio_tick();
    if (host::retrace_due()) host::retrace();
    else g_game.fire_alarms(host::cpu->tb);
  });
}
// The runtime's retrace (host.cpp) calls this in place of the recomp's VI interrupt: the game's
// alarms and its own retrace callback.
void native_retrace() {
  native_audio_tick();
  g_game.fire_alarms(host::cpu->tb);
  g_game.retrace();
}

// host::current_scene on the Source Port: the game's own scene and match frame (its state snapshot).
void native_scene(uint32_t* major, uint32_t* minor, uint32_t* match_frame) {
  mu::MuStatePod s{};
  if (g_game.state_snapshot) g_game.state_snapshot(&s);
  *major = s.scene_major; *minor = s.scene; *match_frame = s.match_frame;
}

void h_gx_fifo(const uint8_t* data, uint32_t size) { guarded([&] { gx::write_fifo_bytes(data, size); }); }
void h_vi_configure(uint32_t w, uint32_t h, uint32_t interlaced) { host::log("VI: %ux%u%s", w, h, interlaced ? " interlaced" : ""); }
void h_vi_set_next_framebuffer(void*) {}   // presentation follows the EFB copy, as in the recomp
void h_vi_flush() {}
uint32_t h_vi_retrace_count() { return host::retrace_count(); }
uint32_t h_vi_next_field() { return host::retrace_count() & 1; }
void h_vi_set_black(int32_t) {}
void h_vi_wait_retrace() {
  if (g_resim) return;   // re-simulated frames are not shown and take no time
  guarded([] { host::retrace(); });
}
// The idle wait before a retrace, one audio period at a time (host API 16): each sound block plays at
// the real time of its AI deadline instead of three together after the retrace, so the game's
// DMA-done handler mixes the next block when the console's AI interrupt would have. Alarms and the
// retrace stay where they were (native_retrace), so game code runs in the same order.
// MELEE_AUDIO_PACING=0 turns it off for comparisons; MELEE_AUDIO_PACING_TRACE=1 logs why it stops.
// Ported from Melee Unlocked 1.0.95's source_host.cpp (without its console sessions and tick re-run).
int32_t h_vi_idle_step() {
  static const bool enabled = [] { const char* v = std::getenv("MELEE_AUDIO_PACING"); return !(v && *v == '0'); }();
  static const bool trace = [] { const char* v = std::getenv("MELEE_AUDIO_PACING_TRACE"); return v && *v == '1'; }();
  static uint64_t calls, stop_off, stop_awaiting, stop_past_retrace, steps;
  if (trace && ++calls % 600 == 0)
    host::log("audio pacing: %llu calls, %llu steps; stops: awaiting block %llu, deadline past retrace %llu, off %llu",
              (unsigned long long)calls, (unsigned long long)steps, (unsigned long long)stop_awaiting,
              (unsigned long long)stop_past_retrace, (unsigned long long)stop_off);
  if (!enabled || g_resim || !g_audio.running || !g_audio.dma_length) { ++stop_off; return 0; }
  // The game has not handed over the next block yet: nothing to play at the next deadline.
  if (g_audio.native_pcm && g_audio.awaiting_block) { ++stop_awaiting; return 0; }
  int32_t stepped = 0;
  guarded([&] {
    const uint64_t due = g_audio.next_tb;
    if (host::cpu->tb < due && !host::wait_until_console_time(due)) { ++stop_past_retrace; return; }
    native_audio_tick();
    stepped = 1;
    ++steps;
  });
  return stepped;
}

bool replay_playing();   // a --replay is playing (below)
// The lobby screen the game is on (MU_LOBBY_SCREEN_*), and the port the player's controller moves to there.
std::atomic<int> g_lobby_screen{0};

// The controller each game port's pad came from, for its rumble: its own, but on a lobby screen (lobby_pads); -1 none.
std::atomic<int8_t> g_pad_from[4] = {{0}, {1}, {2}, {3}};

// The ports whose controller Phillip's AI is (phillip_ai.h), as last read.
std::atomic<bool> g_ai_pad[4] = {};

// Solo practice from a lobby (docs/solo-practice-2026-12-21.md): what the lobby's screen or a room's select asked for,
// and the notice while the player is in Training CE.
struct PracticeRun {
  bool asked = false, on = false;
  mu::MuPractice go{};
  int controller = 0;
  uint16_t buttons = 0x10;
  uint16_t held = 0;                          // the player's controller's buttons, as last read
  bool c_stick = false;                       // and its C-stick is tilted
  // L+R+A, L+R+B, L+R+Y in an event's match, and the room as the window shows it between its matches.
  launcher::practice::RoomKeys keys;
  ReadyUp ready;
  launcher::spectate::Room room;
  int steps = 0;                              // 60ths since it was drawn
  int busy = 0;                               // RoomKeys::Busy, the frame before
  launcher::practice::Combo combo;            // the practice buttons on a room's select
  bool combo_ready = false;
  launcher::practice::Caller caller;
  SitOut sit_out;
  double last = 0, owed = 0;                  // the 60ths the notice is behind real time
  bool released = false;
  int page = 0, event = 0;
  // A part of the match cut out on the results screen of a room (h_lab_part GO): the room's select, unseen, goes on to it.
  bool lab = false;                           // it is wanted, until lab_until
  double lab_until = 0;
  bool part = false;                          // the Lab is getting to its first frame: the picture stays held
  bool to_match = false;                      // back for the room's match they were ready for: its select stays unseen
  // The room's match in the window: the game it has, how much of its stream, the match's players, what the caller sees.
  std::string live_match;
  uint32_t live_game = 0;
  size_t live_fed = 0;
  std::vector<std::string> live_seats;
  launcher::practice::LiveSees live;
};
PracticeRun g_practice;

// Spectating a lobby room in the window over the lobby's page (Y there), or over the room's select for those there who don't
// play its match (by itself when one can be watched, or Y; docs/spectating-rework-2026-12-23.md).
struct SpectRun {
  enum Then { Nothing = 0, Lobby, Room, Train };   // where it goes once it is shut or black
  bool asked = false;              // Y: it opens at the game's next frame
  bool on = false;
  bool closing = false;            // done: the picture stays until what follows is there
  bool again = false;              // training from it: it opens again once they are back
  bool keep = false;               // opening again: the match's stream so far is good
  bool select = false;             // over the room's select: B closes it back to that
  bool stop = false;               // the watched match ends here
  Then then = Nothing;
  launcher::spectate::Show show;
  launcher::spectate::Room room;
  launcher::spectate::Keys keys;   // pressed and not yet given to a step
  uint16_t held = 0, buttons = 0x10;
  launcher::practice::Caller caller;
  launcher::practice::Combo combo;
  double last = 0, owed = 0, drawn = 0, closed_at = 0;
  int alone = 0;                   // 60ths they have held a port with nobody to play
  // The match: its number for the window, its recording read for the stocks lost and who won.
  std::string match_id, won;
  uint32_t match = 0, game = 0;
  std::unique_ptr<replay::LiveFrames> record;
  size_t fed = 0;
  int32_t scanned = replay::kFirstFrame;
  std::vector<launcher::spectate::Death> deaths;
  std::vector<std::string> seats;
  std::vector<online::lobby::service::MatchPort> line;   // the match's own ports
  launcher::spectate::Room::Finish finish;               // its end, for the victory
  // Where its playing is: the frame shown, the one being gone to, the state to go back to (the gate's second call).
  int32_t now = replay::kFirstFrame, to = INT32_MIN, restore = INT32_MIN, picture = INT32_MIN;
  uint32_t order = 0;
  bool following = true;
  watch_states::States states;
  int32_t clip = 0;
  size_t clips = 0;
};
SpectRun g_spect;
bool g_spect_full = false;         // its pictures aren't there: the match in the whole picture
std::string g_spect_shut;          // the match it was closed on (B, over the select): it doesn't open by itself for that one again
bool spect_on() { return g_spect.on || g_spect.closing; }
void spect_step(bool own);
void spect_own(double gap);        // a frame of the window's own, presented, when none was for `gap` seconds
uint8_t spect_gate(int32_t frame);

// A room's Training CE event while it is played: who changed its menu, who came to the select meanwhile (h_event_room).
struct EventNews {
  bool on = false, seen = false;
  launcher::practice::News news;
  int sync = 0, sync_t = 0;        // the Syncing window: 0-9 open, and frames since it began to
  double last = 0, owed = 0;
  std::vector<std::string> here;   // who holds the room's ports
};
EventNews g_event_news;

// This PC's player's controller (lobby_driver.h), of the ones as read; -1 none plugged in.
int lobby_main_controller(const host::PadState pads[4]) {
  uint8_t on = 0;
  for (int i = 0; i < 4; ++i) if (pads[i].err == 0) on |= (uint8_t)(1u << i);
  return online::lobby::service::main_controller(on);
}

// The room's select's own things over it (docs/lobby-ports-2026-12-23.md): guests choosing a port, the queue's notice,
// the profile window.
struct SelectRun {
  bool on = false;                 // the select is up and the pictures are loaded
  GuestPorts guests;
  QueueNotice notice;
  std::string profile[4];          // each controller's last profile's name
  InviteNews invites;              // (kept from select to select)
  int profile_ctrl = -1;           // whose profile window is up
  std::atomic<uint8_t> mute{0};    // controllers that keep their presses from the select, a bit each
};
SelectRun g_select;

// On a lobby screen this PC's players drive their own room ports: the player's controller (the one that pressed
// Online > Lobby, lobby_driver.h) the port they hold (or, sitting out, a closed one they can take), each guest's
// controller the guest's port; every other port reads as unplugged, so the select hides those hands and the doors
// show the lobby's players instead.
void lobby_pads(host::PadState pads[4]) {
  int8_t from[4] = {0, 1, 2, 3};
  struct Keep {
    const int8_t* from;
    ~Keep() {
      for (int i = 0; i < 4; ++i) {   // a controller moved off a port stops: the port's own stop won't reach it
        const int8_t was = g_pad_from[i].exchange(from[i], std::memory_order_relaxed);
        if (was != from[i] && was >= 0) host::input_rumble(was, false);
      }
    }
  } keep{from};
  // A match keeps the routing it started with. The view below is the room as it is now, and it can change under a
  // match: when YouGame marks this player away or the room drops their seat, hand_port becomes another port (or the
  // player is in no room), the controller left the port the match reads (mu_online.input_source, set once at the
  // start) and the fighter stood still for the rest of the match (the user, 2026-12-22: "my inputs dropped in the
  // middle of the match ... then it dropped me out of the lobby").
  static bool match_routed = false;
  static int8_t match_from[4] = {-1, -1, -1, -1};
  const int screen = g_lobby_screen.load();
  if (screen != mu::MU_LOBBY_SCREEN_MATCH) match_routed = false;
  if (screen == 0) return;
  host::PadState in[4];
  for (int i = 0; i < 4; ++i) in[i] = pads[i];
  if (match_routed) {
    for (int i = 0; i < 4; ++i) {
      const int8_t c = match_from[i];
      pads[i] = host::PadState{};
      pads[i].err = -1;   // PAD_ERR_NO_CONTROLLER
      from[i] = -1;
      if (c >= 0 && c < 4 && in[c].err == 0) { pads[i] = in[c]; from[i] = c; }
    }
    return;
  }
  const online::lobby::service::View v = online::lobby::service::view();
  if (!v.in_room) return;
  const int src = lobby_main_controller(pads);
  for (int i = 0; i < 4; ++i) {
    pads[i] = host::PadState{};
    pads[i].err = -1;   // PAD_ERR_NO_CONTROLLER
    from[i] = -1;
  }
  if (src >= 0 && v.hand_port >= 0 && v.hand_port < 4) { pads[v.hand_port] = in[src]; from[v.hand_port] = (int8_t)src; }
  for (size_t p = 0; p < v.port.size() && p < 4; ++p) {
    const online::lobby::service::PortView& pv = v.port[p];
    if (pv.local < 2 || pv.controller < 0 || pv.controller > 3 || (int)p == v.hand_port) continue;
    if (in[pv.controller].err == 0) { pads[p] = in[pv.controller]; from[p] = (int8_t)pv.controller; }
  }
  if (screen == mu::MU_LOBBY_SCREEN_MATCH) {   // the match's first read: its routing, kept until the match is over
    match_routed = true;
    for (int i = 0; i < 4; ++i) match_from[i] = from[i];
    host::log("lobby: the match reads its ports from controllers %d %d %d %d (0 none), kept for the match",
              from[0] + 1, from[1] + 1, from[2] + 1, from[3] + 1);
  }
}

std::atomic<uint32_t> g_pad_polls{0};           // the game's reads of the controllers: how old g_lab_menu_poll is
void h_pad_read(MuPadStatus out[4]) {
  ++g_pad_polls;
  host::PadState pads[4];
  host::input_poll(pads);
  if (g_practice.controller >= 0 && g_practice.controller < 4)
  {
    const host::PadState& pad = pads[g_practice.controller];
    g_practice.held = pad.err == 0 ? pad.button : 0;
    g_practice.c_stick = pad.err == 0 && (std::abs((int)pad.sub_x) > 20 || std::abs((int)pad.sub_y) > 20);
  }
  lobby_pads(pads);
  if (const uint8_t mute = g_select.mute.load(std::memory_order_relaxed)) {   // in the profile window, or a press that took a port
    for (int i = 0; i < 4; ++i) {
      const int c = g_pad_from[i].load(std::memory_order_relaxed);
      if (c < 0 || !((mute >> c) & 1)) continue;
      const int8_t err = pads[i].err;
      pads[i] = host::PadState{};
      pads[i].err = err;
    }
  }
  if (spect_on()) for (host::PadState& p : pads) { const int8_t err = p.err; p = host::PadState{}; p.err = err; }   // the window has them
  // Offline input delay: in a match with a human fighter (the game library's L-cancel view lists the
  // fighters each port drives), not while a replay plays.
  if (host::offline_delay::frames() > 0) {
    bool gameplay = false;
    if (!replay_playing() && slippi::online::session_mode() < 0 && g_game.lcancel_view) {
      mu::MuLcancelView view{};
      g_game.lcancel_view(&view);
      for (const auto& fighter : view.port) gameplay |= fighter.present != 0;
    }
    host::offline_delay::apply(pads, gameplay, 0);
  }
  for (int i = 0; i < 4; ++i) g_ai_pad[i].store(phillip_ai::pad(i, pads[i]), std::memory_order_relaxed);   // the ports Phillip's AI plays
  for (int i = 0; i < 4; ++i) {
    out[i].button = pads[i].button;
    out[i].stick_x = pads[i].stick_x; out[i].stick_y = pads[i].stick_y;
    out[i].sub_x = pads[i].sub_x; out[i].sub_y = pads[i].sub_y;
    out[i].trigger_l = pads[i].trig_l; out[i].trigger_r = pads[i].trig_r;
    out[i].analog_a = pads[i].analog_a; out[i].analog_b = pads[i].analog_b;
    out[i].err = pads[i].err;
  }
}
// To the controller that plays the port. In a lobby its player's profile decides; Options > Rumble (the switches in `on`,
// mu_host.h) and the launcher's Rumble (host::input_rumble) can only turn it off.
void h_pad_rumble(int32_t port, int32_t on) {
  if (port < 0 || port > 3) return;
  const int c = g_pad_from[port].load(std::memory_order_relaxed);
  if (c < 0) return;
  if (on && g_ai_pad[port].load(std::memory_order_relaxed)) return;   // Phillip's fighter: not in the player's hands
  const int allowed = (on >> 8) & 15;
  host::input_rumble(c, on != 0 && (!allowed || ((allowed >> c) & 1)) && online::lobby::service::controller_rumbles(c));
}

// ---- Training CE's files ----
// TM-CE's art files (eventMenu, lab, labCSS, wavedash) are built once from the player's own disc into
// DiscFiles\training_ce (training_ce_files.h, host.cpp ensure_training_ce_files: with the extraction).
// Here they are read into memory and put into the disc's file table as TCE/<name>, a folder no Melee
// disc has, at offsets past Slippi's files. Only Training CE reads them; without them (no extracted
// files, or not a Melee NTSC 1.02 disc) Training CE goes without.
std::vector<host_training_ce::File> g_tce_files;
std::vector<uint32_t> g_tce_starts;
constexpr uint32_t kTceFileBase = 0x70000000u;   // after Slippi's range
constexpr uint32_t kTceFileEnd = 0x71000000u;

void load_training_ce_files() {
  g_tce_files.clear();
  g_tce_starts.clear();
  const std::filesystem::path dir = host::training_ce_folder();
  if (dir.empty()) { host::log("training ce: its files are not in DiscFiles; Training CE goes without them"); return; }
  if (g_paths.count("/tce")) { host::log("training ce: this disc has a TCE folder; Training CE goes without its files"); return; }
  std::vector<host_training_ce::File> files;
  std::vector<uint32_t> starts;
  uint32_t next = kTceFileBase;
  for (const std::string& name : host_training_ce::file_names()) {
    std::ifstream f(dir / name, std::ios::binary);
    std::vector<uint8_t> data;
    if (f) data.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    if (data.empty()) { host::log("training ce: cannot read %s; Training CE goes without its files", name.c_str()); return; }
    starts.push_back(next);
    next += ((uint32_t)data.size() + 0xFFFFu) & ~0xFFFFu;   // a 64 KB slot each, as Slippi's
    if (next > kTceFileEnd) { host::log("training ce: its files are too large"); return; }
    files.push_back({name, std::move(data)});
  }
  for (size_t i = 0; i < files.size(); ++i) {
    std::string path = "/tce/" + files[i].name;
    std::transform(path.begin(), path.end(), path.begin(), [](unsigned char ch) { return (char)std::tolower(ch); });
    const int32_t entry = (int32_t)g_fst.size();
    g_fst.push_back({starts[i], (uint32_t)files[i].data.size(), false});
    g_paths[path] = entry;
  }
  g_tce_files = std::move(files);
  g_tce_starts = std::move(starts);
}

// A read inside Training CE's range: true (and *ok) when it was one. Past a file's end, zeros up to its
// slot (the game reads in 32-byte-rounded pieces), as read_slippi_file.
bool read_training_ce_file(uint32_t offset, void* dst, uint32_t size, bool* ok) {
  if (offset < kTceFileBase || offset >= kTceFileEnd) return false;
  *ok = false;
  for (size_t i = 0; i < g_tce_files.size(); ++i) {
    const uint32_t length = (uint32_t)g_tce_files[i].data.size();
    const uint32_t slot = (length + 0xFFFFu) & ~0xFFFFu;
    if (offset < g_tce_starts[i] || offset - g_tce_starts[i] >= slot) continue;
    const uint32_t at = offset - g_tce_starts[i];
    if (size > slot - at) break;
    const uint32_t have = at < length ? std::min(size, length - at) : 0u;
    if (have) std::memcpy(dst, g_tce_files[i].data.data() + at, have);
    std::memset((uint8_t*)dst + have, 0, size - have);
    *ok = true;
    break;
  }
  return true;
}

// ---- parts of replays in the Lab (lab_parts.h; shim/mu_lab_part.c) ----
// The saved ones are recordings of the disc's TMREC folder, after any the disc has: small files made here, in a range of
// their own past Training CE's. The list is read again each time the import screen starts at the first (0000). The one
// being practised has the first place in the range and no name.
constexpr uint32_t kLabFileBase = 0x71000000u, kLabFileStep = 0x1000u, kLabFiles = 1000;
std::filesystem::path card_folder(const std::string& text);
std::vector<int32_t> g_lab_entries;             // file table entries: [0] the one being practised, [1 + i] the i-th saved
std::vector<lab_parts::Part> g_lab_list;
lab_parts::Part g_lab_now;
std::string g_lab_path;   // the part being played, for the log
std::string g_lab_go;                           // the launcher's Practice: from the main menu into it
bool g_lab_from_results = false;                // or from the results screen (h_results)
std::atomic<uint32_t> g_lab_menu_poll{0};       // the main menu asked (h_lab_part GO) at this one
bool g_lab_playing = false;                     // g_replay is a part's replay, played up to its start
int g_lab_port[4] = {0, 1, 2, 3};               // the replay's port for each of the game's

std::filesystem::path lab_folder() { return card_folder(host::options.card_dir).parent_path() / "lab_replays"; }
int32_t lab_entry(size_t i) {
  while (g_lab_entries.size() <= i) {
    g_lab_entries.push_back((int32_t)g_fst.size());
    g_fst.push_back({kLabFileBase + (uint32_t)(g_lab_entries.size() - 1) * kLabFileStep, (uint32_t)lab_parts::kRecordingSize, false});
  }
  return g_lab_entries[i];
}
const lab_parts::Part* lab_part_of(int32_t entry) {
  for (size_t i = 0; i < g_lab_entries.size(); ++i)
    if (g_lab_entries[i] == entry) return i == 0 ? (g_lab_now.path.empty() ? nullptr : &g_lab_now) : i - 1 < g_lab_list.size() ? &g_lab_list[i - 1] : nullptr;
  return nullptr;
}
// "/tmrec/0012.recdata" (lower case): a saved part's entry, -1 none.
int32_t lab_entrynum(const std::string& path) {
  int n = -1;
  if (path.size() != 19 || path.compare(0, 7, "/tmrec/") != 0 || std::sscanf(path.c_str() + 7, "%4d.recdata", &n) != 1 || n < 0) return -1;
  int disc = 0;
  for (char name[24]; std::snprintf(name, sizeof name, "/tmrec/%04d.recdata", disc), g_paths.count(name) != 0;) ++disc;
  if (n == 0 || n == disc) g_lab_list = lab_parts::list(lab_folder());
  const size_t i = (size_t)(n - disc);
  return n >= disc && i < g_lab_list.size() && i + 1 < kLabFiles ? lab_entry(1 + i) : -1;
}
bool read_lab_file(uint32_t offset, void* dst, uint32_t size, bool* ok) {
  if (offset < kLabFileBase || offset >= kLabFileBase + kLabFiles * kLabFileStep) return false;
  *ok = false;
  const size_t i = (offset - kLabFileBase) / kLabFileStep;
  const uint32_t at = (offset - kLabFileBase) % kLabFileStep;
  const lab_parts::Part* part = i < g_lab_entries.size() ? lab_part_of(g_lab_entries[i]) : nullptr;
  if (!part || size > kLabFileStep - at) return true;
  const auto file = lab_parts::recording(*part);
  std::memset(dst, 0, size);
  if (at < file.size()) std::memcpy(dst, file.data() + at, std::min<size_t>(size, file.size() - at));
  *ok = true;
  return true;
}

int32_t h_disc_entrynum(const char* path) {
  std::string p = path ? path : "";
  std::transform(p.begin(), p.end(), p.begin(), [](unsigned char ch) { return (char)std::tolower(ch); });
  if (p.empty() || p[0] != '/') p = "/" + p;
  const auto it = g_paths.find(p);
  if (it != g_paths.end()) return it->second;
  int32_t part = -1;
  if (p.compare(0, 7, "/tmrec/") == 0) guarded([&] { part = lab_entrynum(p); });
  return part;
}
int32_t h_disc_file(int32_t entrynum, uint32_t* start, uint32_t* length) {
  if (entrynum <= 0 || entrynum >= (int32_t)g_fst.size() || g_fst[entrynum].dir) return 0;
  *start = g_fst[entrynum].offset;
  *length = g_fst[entrynum].length;
  return 1;
}
void h_disc_read(uint32_t offset, void* dst, uint32_t size, MuDiscDone done, void* user) {
  if (g_spect.on) spect_own(0.03);   // the scan goes on while the match loads
  bool ok = false;
  if (!read_slippi_file(offset, dst, size, &ok) && !read_training_ce_file(offset, dst, size, &ok) &&
      !read_lab_file(offset, dst, size, &ok))
    ok = host::disc_read(offset, dst, size);
  if (!ok) host::log("disc: read %08X+%X failed", offset, size);
  done(ok ? (int32_t)size : -1, user);   // the game queues it and runs it as the drive interrupt
}
int32_t h_disc_status() { return 0; }
uint32_t h_disc_id(void* out, uint32_t size) {
  const uint32_t n = std::min<uint32_t>(size, 0x20);
  std::memcpy(out, (void*)MEM1_BASE, n);
  return n;
}

// ---- memory card ----
// Slot A is a Dolphin-compatible folder of .gci files: the same folder the recomp uses
// (host::options.card_dir, User/GC/CardA by default), so both engines play from one save. Slot B is
// empty. The game library passes native pointers, so directory entries are converted explicitly
// rather than exposing their big-endian on-card layout as a host struct.
// Ported from Melee Unlocked 1.0.95's source_host.cpp (GPL-2.0-or-later) without its console
// sessions, YouGame checks and mod-card imports.
constexpr int32_t CARD_READY = 0, CARD_NOCARD = -3, CARD_NOFILE = -4, CARD_EXIST = -7,
                  CARD_NOENT = -8, CARD_INSSPACE = -9, CARD_NOPERM = -10,
                  CARD_LIMIT = -11, CARD_NAMETOOLONG = -12, CARD_FATAL = -128;
constexpr uint32_t CARD_SECTOR = 0x2000, CARD_MAX_FILES = 127, CARD_TOTAL_BLOCKS = 2043,
                   CARD_MEM_SIZE_MBIT = 128;

struct CardFile {
  uint8_t dir[64]{};             // CARDDir, big-endian as on the card
  std::vector<uint8_t> data;     // blocks * CARD_SECTOR
  std::filesystem::path path;    // the .gci on disk; kept wide, never narrowed to open it
  std::string name() const {
    return std::string(reinterpret_cast<const char*>(dir + 8), strnlen(reinterpret_cast<const char*>(dir + 8), 32));
  }
  uint16_t blocks() const { return (uint16_t)(((uint16_t)dir[0x38] << 8) | dir[0x39]); }
};

// The game's CARDStat as the native library lays it out.
struct CardStat {
  char fileName[32];
  uint32_t length, time;
  uint8_t gameName[4], company[2], bannerFormat;
  uint32_t iconAddr;
  uint16_t iconFormat, iconSpeed;
  uint32_t commentAddr, offsetBanner, offsetBannerTlut, offsetIcon[8], offsetIconTlut, offsetData;
};
static_assert(sizeof(CardStat) == 0x6C, "native CARDStat layout");

std::vector<CardFile*> g_card_files;   // indexed by file number; null = an empty slot
std::filesystem::path g_card_dir;
bool g_card_mounted = false;

uint16_t card_be16(const uint8_t* p) { return (uint16_t)(((uint16_t)p[0] << 8) | p[1]); }
void card_put16(uint8_t* p, uint16_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
void card_put32(uint8_t* p, uint32_t v) {
  p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v;
}
const uint8_t* card_disk_id() { return reinterpret_cast<const uint8_t*>(MEM1_BASE); }   // gameName[4] company[2]
// A recording TM-CE exported on a console or in Dolphin: its disc's own code (GTME01) and its file names. The Lab
// imports them, so they are this game's here (its own exports are saved under Melee's code).
bool card_tmce_recording(const CardFile& file) {
  return std::memcmp(file.dir, "GTME01", 6) == 0 && std::memcmp(file.dir + 8, "TMREC", 5) == 0;
}
bool card_same_game(const CardFile& file) {
  return std::memcmp(file.dir, card_disk_id(), 6) == 0 || card_tmce_recording(file);
}
uint32_t card_used_blocks() {
  uint32_t blocks = 0;
  for (const CardFile* file : g_card_files) if (file) blocks += file->blocks();
  return blocks;
}
int32_t card_find(const std::string& name) {
  for (size_t i = 0; i < g_card_files.size(); ++i)
    if (g_card_files[i] && card_same_game(*g_card_files[i]) && g_card_files[i]->name() == name) return (int32_t)i;
  return -1;
}
// Plain ASCII whatever the locale calls a letter: a byte above 0x7F is not valid text for the path
// conversion. The same names the recomp's card (hle_card.cpp) writes.
std::string card_safe_name(const CardFile& file) {
  std::string name;
  for (int i = 0; i < 6; ++i) { const unsigned char ch = file.dir[i]; name += (ch < 0x80 && std::isalnum(ch)) ? (char)ch : '_'; }
  name += "-";
  for (char ch : file.name()) {
    const unsigned char u = (unsigned char)ch;
    name += (u < 0x80 && (std::isalnum(u) || ch == '_' || ch == '-' || ch == '.')) ? ch : '_';
  }
  return name + ".gci";
}
// A path as text for the log; never ends the game if the name can't be shown.
std::string card_shown(const std::filesystem::path& p) {
  try { const auto text = p.u8string(); return std::string(text.begin(), text.end()); }
  catch (...) { return "<name not printable>"; }
}
// Written to a temporary file and moved over the old one. Nothing here ends the game: a save that
// cannot be written is logged and play goes on.
void card_save(CardFile& file) {
  try {
    if (file.path.empty()) file.path = g_card_dir / card_safe_name(file);
    std::filesystem::path temporary = file.path; temporary += L".tmp";
    FILE* out = _wfopen(temporary.c_str(), L"wb");
    if (!out) { host::log("card: cannot write %s", card_shown(file.path).c_str()); return; }
    const bool ok = std::fwrite(file.dir, 1, sizeof file.dir, out) == sizeof file.dir &&
                    std::fwrite(file.data.data(), 1, file.data.size(), out) == file.data.size();
    std::fclose(out);
    std::error_code ec;
    // A virus scanner or the search indexer can hold the new file or the old one for a moment right
    // after it is written, and the replace is refused: try again for a short while.
    DWORD code = 0;
    for (int attempt = 0; ok && attempt < 20; ++attempt) {
      if (MoveFileExW(temporary.c_str(), file.path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) { code = 0; break; }
      code = GetLastError();
      if (code != ERROR_SHARING_VIOLATION && code != ERROR_ACCESS_DENIED && code != ERROR_LOCK_VIOLATION) break;
      Sleep(10);
    }
    if (!ok || code) {
      std::filesystem::remove(temporary, ec);
      host::log("card: failed to save %s (error %lu)", card_shown(file.path).c_str(), (unsigned long)code);
    }
  } catch (const std::exception& error) {
    host::log("card: failed to save %s (%s)", card_safe_name(file).c_str(), error.what());
  }
}
void card_clear_files() {
  for (CardFile* file : g_card_files) delete file;
  g_card_files.clear();
}
std::filesystem::path card_folder(const std::string& text) {
  try { return std::filesystem::u8path(text); } catch (...) {}
  try { return std::filesystem::path(text); } catch (...) {}
  return {};
}
void card_mount_files() {
  if (g_card_mounted) return;
  g_card_dir = card_folder(host::options.card_dir);
  std::error_code ec;
  std::filesystem::create_directories(g_card_dir, ec);
  host::backup_card_folder(g_card_dir);
  card_clear_files();
  g_card_files.assign(CARD_MAX_FILES, nullptr);
  size_t slot = 0;
  for (const auto& entry : std::filesystem::directory_iterator(g_card_dir, ec)) {
    if (ec || entry.path().extension() != L".gci" || slot >= CARD_MAX_FILES) continue;
    FILE* in = _wfopen(entry.path().c_str(), L"rb");
    if (!in) continue;
    auto* file = new CardFile;
    bool ok = std::fread(file->dir, 1, sizeof file->dir, in) == sizeof file->dir;
    if (ok) {
      file->data.resize((size_t)file->blocks() * CARD_SECTOR);
      ok = std::fread(file->data.data(), 1, file->data.size(), in) == file->data.size();
    }
    std::fclose(in);
    if (!ok || file->blocks() == 0 || file->blocks() > CARD_TOTAL_BLOCKS) { delete file; continue; }
    file->path = entry.path();
    // Two files with one save name: the one under the name the game itself writes is used.
    const int32_t same = card_find(file->name());
    if (same >= 0 && std::memcmp(g_card_files[same]->dir, file->dir, 6) == 0) {
      const bool keep_new = file->path.filename() == std::filesystem::u8path(card_safe_name(*file)) &&
                            g_card_files[same]->path.filename() != std::filesystem::u8path(card_safe_name(*g_card_files[same]));
      host::log("card: %s and %s have the same save name; %s is used", card_shown(g_card_files[same]->path).c_str(),
                card_shown(file->path).c_str(), card_shown((keep_new ? file : g_card_files[same])->path).c_str());
      if (keep_new) { delete g_card_files[same]; g_card_files[same] = file; } else delete file;
      continue;
    }
    g_card_files[slot++] = file;
  }
  g_card_mounted = true;
  host::log("card: slot A mounted from %s (%zu files, %u of %u blocks used)",
            card_shown(g_card_dir).c_str(), slot, card_used_blocks(), CARD_TOTAL_BLOCKS);
}
// Melee unmounts its card after every access; the next access reads the folder again.
void card_reset_mount() { card_clear_files(); g_card_mounted = false; }
// Seconds since 2000-01-01 on the console clock (its date at start plus game time), as the game's
// own calendar reads it.
uint32_t card_time_2000() { return host::cpu ? (uint32_t)((host::console_epoch_ticks() + host::cpu->tb) / host::TB_HZ) : 0; }
void card_fill_stat(const CardFile& file, CardStat& stat) {
  std::memset(&stat, 0, sizeof stat);
  std::memcpy(stat.fileName, file.dir + 8, 32);
  stat.length = (uint32_t)file.data.size();
  stat.time = be32(file.dir + 0x28);
  const uint8_t* id = card_tmce_recording(file) ? card_disk_id() : file.dir;
  std::memcpy(stat.gameName, id, 4);
  std::memcpy(stat.company, id + 4, 2);
  stat.bannerFormat = file.dir[7];
  stat.iconAddr = be32(file.dir + 0x2C);
  stat.iconFormat = card_be16(file.dir + 0x30);
  stat.iconSpeed = card_be16(file.dir + 0x32);
  stat.commentAddr = be32(file.dir + 0x3C);
  const uint32_t none = 0xFFFFFFFFu;
  for (uint32_t& offset : stat.offsetIcon) offset = none;
  stat.offsetBanner = stat.offsetBannerTlut = stat.offsetIconTlut = none;
  if (stat.iconAddr == none) { stat.offsetData = 0; return; }
  uint32_t offset = stat.iconAddr;
  if ((stat.bannerFormat & 3) == 1) { stat.offsetBanner = offset; offset += 3072; stat.offsetBannerTlut = offset; offset += 512; }
  else if ((stat.bannerFormat & 3) == 2) { stat.offsetBanner = offset; offset += 6144; }
  bool has_tlut = false;
  for (int i = 0; i < 8; ++i) {
    const uint32_t format = (stat.iconFormat >> (2 * i)) & 3;
    if (format == 1) { stat.offsetIcon[i] = offset; offset += 1024; has_tlut = true; }
    else if (format == 2) { stat.offsetIcon[i] = offset; offset += 2048; }
  }
  if (has_tlut) { stat.offsetIconTlut = offset; offset += 512; }
  stat.offsetData = offset;
}
// The Lossless adapter's lag test boots with no memory card (its "Skip Memcard Prompt" code covers
// only that case), so slot A is empty for it too unless MELEE_LAG_TEST_KEEP_CARD is set.
bool card_slot_missing(int32_t chan) {
  static const bool lag_test = std::getenv("MELEE_LAG_TEST") != nullptr && !std::getenv("MELEE_LAG_TEST_KEEP_CARD");
  return chan != 0 || lag_test;
}

int32_t h_card_probe(int32_t chan, int32_t* mem_size, int32_t* sector_size) {
  if (card_slot_missing(chan)) return CARD_NOCARD;
  if (mem_size) *mem_size = CARD_MEM_SIZE_MBIT;
  if (sector_size) *sector_size = CARD_SECTOR;
  return CARD_READY;
}
int32_t h_card_mount(int32_t chan) {
  if (card_slot_missing(chan)) return CARD_NOCARD;
  guarded([] { card_mount_files(); });
  return CARD_READY;
}
int32_t h_card_unmount(int32_t chan) { if (chan != 0) return CARD_NOCARD; card_reset_mount(); return CARD_READY; }
int32_t h_card_open(int32_t chan, const char* name, int32_t* file_no, uint32_t* length) {
  if (chan != 0 || !g_card_mounted) return CARD_NOCARD;
  const int32_t no = card_find(name ? name : "");
  if (no < 0) return CARD_NOFILE;
  if (file_no) *file_no = no;
  if (length) *length = (uint32_t)g_card_files[no]->data.size();
  return CARD_READY;
}
int32_t h_card_close(int32_t chan, int32_t) { return chan == 0 ? CARD_READY : CARD_NOCARD; }
int32_t h_card_create(int32_t chan, const char* name, uint32_t size, int32_t* file_no) {
  if (chan != 0 || !g_card_mounted) return CARD_NOCARD;
  const std::string filename = name ? name : "";
  if (filename.empty() || filename.size() > 32) return CARD_NAMETOOLONG;
  if (card_find(filename) >= 0) return CARD_EXIST;
  if (size == 0 || size % CARD_SECTOR) return CARD_FATAL;
  const uint32_t blocks = size / CARD_SECTOR;
  if (card_used_blocks() + blocks > CARD_TOTAL_BLOCKS) return CARD_INSSPACE;
  int32_t no = -1;
  for (size_t i = 0; i < g_card_files.size(); ++i) if (!g_card_files[i]) { no = (int32_t)i; break; }
  if (no < 0) return CARD_NOENT;
  auto* file = new CardFile;
  std::memcpy(file->dir, card_disk_id(), 6);
  file->dir[6] = 0xFF; file->dir[7] = 0;
  std::memcpy(file->dir + 8, filename.data(), filename.size());
  card_put32(file->dir + 0x28, card_time_2000());
  card_put32(file->dir + 0x2C, 0xFFFFFFFFu);
  card_put16(file->dir + 0x30, 0); card_put16(file->dir + 0x32, 0);
  file->dir[0x34] = 0x04; file->dir[0x35] = 0;
  card_put16(file->dir + 0x36, (uint16_t)(5 + card_used_blocks()));
  card_put16(file->dir + 0x38, (uint16_t)blocks);
  file->dir[0x3A] = 0xFF; file->dir[0x3B] = 0xFF; card_put32(file->dir + 0x3C, 0xFFFFFFFFu);
  file->data.assign(size, 0xFF);
  g_card_files[no] = file;
  card_save(*file);
  if (file_no) *file_no = no;
  return CARD_READY;
}
int32_t h_card_delete(int32_t chan, const char* name) {
  if (chan != 0 || !g_card_mounted) return CARD_NOCARD;
  const int32_t no = card_find(name ? name : "");
  if (no < 0) return CARD_NOFILE;
  CardFile* file = g_card_files[no];
  std::error_code ec; std::filesystem::remove(file->path, ec);
  delete file; g_card_files[no] = nullptr;
  return CARD_READY;
}
int32_t h_card_rename(int32_t chan, const char* old_name, const char* new_name) {
  if (chan != 0 || !g_card_mounted) return CARD_NOCARD;
  const std::string old_file = old_name ? old_name : "", new_file = new_name ? new_name : "";
  if (new_file.empty() || new_file.size() > 32) return CARD_NAMETOOLONG;
  const int32_t no = card_find(old_file);
  if (no < 0) return CARD_NOFILE;
  if (card_find(new_file) >= 0) return CARD_EXIST;
  CardFile& file = *g_card_files[no];
  std::error_code ec; std::filesystem::remove(file.path, ec); file.path.clear();
  std::memset(file.dir + 8, 0, 32); std::memcpy(file.dir + 8, new_file.data(), new_file.size());
  card_save(file);
  return CARD_READY;
}
int32_t h_card_read(int32_t chan, int32_t file_no, void* dst, uint32_t length, uint32_t offset) {
  if (chan != 0 || !g_card_mounted) return CARD_NOCARD;
  if (file_no < 0 || file_no >= (int32_t)g_card_files.size() || !g_card_files[file_no]) return CARD_NOFILE;
  const CardFile& file = *g_card_files[file_no];
  if ((uint64_t)offset + length > file.data.size()) return CARD_LIMIT;
  std::memcpy(dst, file.data.data() + offset, length);
  return CARD_READY;
}
int32_t h_card_write(int32_t chan, int32_t file_no, const void* src, uint32_t length, uint32_t offset) {
  if (chan != 0 || !g_card_mounted) return CARD_NOCARD;
  if (file_no < 0 || file_no >= (int32_t)g_card_files.size() || !g_card_files[file_no]) return CARD_NOFILE;
  CardFile& file = *g_card_files[file_no];
  if ((uint64_t)offset + length > file.data.size()) return CARD_LIMIT;
  std::memcpy(file.data.data() + offset, src, length);
  card_save(file);
  return CARD_READY;
}
int32_t h_card_stat(int32_t chan, int32_t file_no, void* stat, uint32_t stat_size) {
  if (chan != 0 || !g_card_mounted) return CARD_NOCARD;
  if (file_no < 0 || file_no >= (int32_t)g_card_files.size() || !g_card_files[file_no]) return CARD_NOFILE;
  CardStat value{}; card_fill_stat(*g_card_files[file_no], value);
  std::memcpy(stat, &value, std::min<uint32_t>(stat_size, sizeof value));
  return CARD_READY;
}
int32_t h_card_set_stat(int32_t chan, int32_t file_no, const void* stat, uint32_t stat_size) {
  if (chan != 0 || !g_card_mounted) return CARD_NOCARD;
  if (file_no < 0 || file_no >= (int32_t)g_card_files.size() || !g_card_files[file_no]) return CARD_NOFILE;
  if (stat_size < sizeof(CardStat)) return CARD_LIMIT;
  CardStat value{}; std::memcpy(&value, stat, sizeof value);
  CardFile& file = *g_card_files[file_no];
  file.dir[7] = value.bannerFormat; card_put32(file.dir + 0x2C, value.iconAddr);
  card_put16(file.dir + 0x30, value.iconFormat); card_put16(file.dir + 0x32, value.iconSpeed);
  card_put32(file.dir + 0x3C, value.commentAddr); card_put32(file.dir + 0x28, card_time_2000());
  card_save(file);
  return CARD_READY;
}
int32_t h_card_free_blocks(int32_t chan, int32_t* bytes_unused, int32_t* files_unused) {
  if (chan != 0 || !g_card_mounted) return CARD_NOCARD;
  if (bytes_unused) *bytes_unused = (int32_t)((CARD_TOTAL_BLOCKS - std::min(CARD_TOTAL_BLOCKS, card_used_blocks())) * CARD_SECTOR);
  if (files_unused) *files_unused = (int32_t)(CARD_MAX_FILES - std::count_if(g_card_files.begin(), g_card_files.end(), [](const CardFile* f) { return f != nullptr; }));
  return CARD_READY;
}
int32_t h_card_format(int32_t chan) {
  if (chan != 0) return CARD_NOCARD;
  guarded([] { card_mount_files(); });
  for (CardFile*& file : g_card_files) {
    if (!file) continue;
    std::error_code ec; std::filesystem::remove(file->path, ec);
    delete file; file = nullptr;
  }
  return CARD_READY;
}

void h_ai_init_dma(void* buffer, uint32_t length) { audio_core::init_dma(g_audio, buffer, length, true); }
void h_ai_start_dma(int32_t on) { audio_core::start_dma(g_audio, on != 0, host::cpu->tb, host::TB_HZ); }
void h_ai_set_sample_rate(uint32_t) {}
void h_ai_set_stream_volume(int32_t, int32_t) {}
void h_dsp_mail(uint32_t mail) { audio_core::dsp_mail(mail); }
uint32_t h_dsp_mail_pending() { return audio_core::dsp_mail_pending(); }
void* h_aram_base() { return host::aram; }
uint32_t h_aram_size() { return MU_HOST_ARAM_BYTES; }
void h_aram_dma(int32_t to_aram, void* mainmem, uint32_t aram_offset, uint32_t length) {
  if ((uint64_t)aram_offset + length > MU_HOST_ARAM_BYTES) host::die("ARAM DMA out of range %08X+%X", aram_offset, length);
  if (to_aram) std::memcpy(host::aram + aram_offset, mainmem, length);
  else std::memcpy(mainmem, host::aram + aram_offset, length);
}
void* h_native_alloc(uint32_t size) { return std::malloc(size); }
void h_native_free(void* p) { std::free(p); }
uint32_t h_mem1_size() { return MEM1_SIZE; }
int32_t h_sound_mode() { return 1; }   // stereo; the player's choice is saved with the card (later)
void h_set_sound_mode(int32_t) {}
int32_t h_progressive_mode() { return 0; }
void h_set_progressive_mode(int32_t) {}
int32_t h_reset_code() { return 0; }
int32_t h_reset_switch() { return 0; }
void h_stop(int32_t reason, int32_t code) {
  host::log("game stopped: reason %d code %d", reason, code);
  host::request_exit(0);
  guarded([] { host::retrace(); });
}
// ---- replay playback (--replay with the Native engine) ----
// The host side of Slippi's playback, as Dolphin's CEXISlippi answers the playback codes (prepareGameInfo,
// prepareFrameData, prepareIsStockSteal) in "normal" mode, so the final version of every frame plays.
// The game side is shim/mu_replay.c. Ported from Melee Unlocked 1.0.95's source_host.cpp without its
// re-recording, live broadcasts, viewer controls, mod checks and replay takeover.
//
// The check: the game hands back each frame's post-frame result (command 0x38: action, position,
// facing, percent, shield, stocks, animation frame). Each is compared, bit for bit, with what the
// original game recorded in the replay. A difference means the Source Port played a different game
// from the same inputs. The first ones are logged with their values, and the totals at the end
// ("replay check: ..."); the program exits 0 when every compared frame matched, 3 when not.
std::string g_replay_path;
std::unique_ptr<Slippi::SlippiGame> g_replay;
mu::MuReplayStart g_replay_start{};
struct ReplayCheck {
  uint64_t fighter_frames = 0, differing = 0, missing = 0;
  int32_t first_frame = INT32_MIN, last_frame = INT32_MIN, first_bad = INT32_MIN;
  int logged = 0;
} g_check;

float replay_f32(const uint8_t* p) { const uint32_t u = be32(p); float f; std::memcpy(&f, &u, 4); return f; }
bool same_bits(float a, float b) { uint32_t x, y; std::memcpy(&x, &a, 4); std::memcpy(&y, &b, 4); return x == y; }

// Which of the replay's gameplay codes the native game knows, by injection address (MU_REPLAY_CODE_*).
uint32_t replay_codes(const Slippi::GameSettings& s, uint8_t* ps_frozen_toggle) {
  struct Known { uint32_t address; uint32_t code; const char* name; };
  // UCF 0.8 (Slippi's list until 0.84, so replays from 2023 and before) patches the same three places
  // as 0.84's dashback, shield drop and tumble with different code: settled after the loop.
  constexpr uint32_t kUcfShared = 0x80000000u;
  static const Known known[] = {
      {0x800D65EC, MU_REPLAY_CODE_UCF084, "UCF 0.84 DBOOC SquatRv fix"},
      {0x800C9A44, kUcfShared, "UCF dashback"}, {0x8006B460, MU_REPLAY_CODE_UCF084, "UCF pad buffer"},
      {0x8008E54C, MU_REPLAY_CODE_UCF084, "UCF SDI"}, {0x8009A0B8, MU_REPLAY_CODE_UCF084, "UCF shield drop extended"},
      {0x800998A4, kUcfShared, "UCF shield drop"}, {0x80093294, MU_REPLAY_CODE_UCF084, "UCF shield SDI"},
      {0x800908F4, kUcfShared, "UCF tumble"},
      {0x8016E510, MU_REPLAY_CODE_NEUTRAL_SPAWN, "NeutralSpawn"},
      {0x801239A8, MU_REPLAY_CODE_FREEZE_GLITCH, "FreezeGlitchFix"},
      {0x801C154C, MU_REPLAY_CODE_INIT_STAGE_DATA, "Init Stage Data"},
      {0x80068EEC, MU_REPLAY_CODE_INIT_PLAYER_DATA, "Init Player Data"},
      {0x8006A880, MU_REPLAY_CODE_OFFSCREEN_DAMAGE, "BrawlOffscreenDamage"},
      {0x800D4C1C, MU_REPLAY_CODE_DEAD_UP_FALL, "FreezeDeadUpFallPhysics init"},
      {0x800D4D68, MU_REPLAY_CODE_DEAD_UP_FALL, "FreezeDeadUpFallPhysics fall"},
      {0x80080E80, MU_REPLAY_CODE_DEAD_UP_FALL, "FreezeDeadUpFallPhysics model"},
      {0x8021AAE4, MU_REPLAY_CODE_FD_BG_SEED, "FD DesyncProofBGTransformations"},
      {0x801C65C8, MU_REPLAY_CODE_PS_ZERO_BUFFER, "Stadium CustomZeroBuffer"},
      {0x801D4760, MU_REPLAY_CODE_PS_IS_VALID, "Stadium GrPsxIsValid"},
      {0x801D457C, MU_REPLAY_CODE_PS_FROZEN_CHECK, "Stadium IngameCheckIfFrozen"},
      // The older online lists (netplay-old1, 2023): Stadium always frozen, with no toggle of its own.
      {0x801D4578, MU_REPLAY_CODE_PS_FROZEN_CHECK, "Stadium frozen (older online lists)"},
      // Preload Stadium Transformations (Slippi's 2023 core list).
      {0x801D14C8, MU_REPLAY_CODE_PS_PRELOAD, "Stadium preload: init isLoaded"},
      {0x801D45EC, MU_REPLAY_CODE_PS_PRELOAD, "Stadium preload: load transformation"},
      {0x801D460C, MU_REPLAY_CODE_PS_PRELOAD, "Stadium preload: preloaded transition"},
      {0x801D4610, MU_REPLAY_CODE_PS_PRELOAD, "Stadium preload: skip normal decision"},
      {0x801D4724, MU_REPLAY_CODE_PS_PRELOAD, "Stadium preload: skip normal load"},
      {0x801D4F14, MU_REPLAY_CODE_PS_PRELOAD, "Stadium preload: reset isLoaded"},
      {0x800165AC, MU_REPLAY_CODE_PS_FILE_LOAD, "Stadium StadiumFileLoad"},
      // Slippi 3.7.0: two stage states that carried over from the last game are reset at stage init.
      {0x801CD37C, MU_REPLAY_CODE_CASTLE_WIND_RESET, "Reset Castle Wind"},
      {0x801D69B0, MU_REPLAY_CODE_KONGO_LOG_RESET, "Reset Kongo Log Bridge"},
      {0x8008653C, MU_REPLAY_CODE_WHISPY_FIX, "WhispyBlowDirFix"},
      {0x800AC5B8, MU_REPLAY_CODE_NANA_DETERMINISM, "NanaDeterminism"},
      {0x801D24FC, MU_REPLAY_CODE_PS_MONITOR, "PSCameraIndependentMonitor"},
      {0x800DB880, MU_REPLAY_CODE_PREVENT_WOBBLING, "PreventWobbling air"},
      {0x800DBBD4, MU_REPLAY_CODE_PREVENT_WOBBLING, "PreventWobbling ground"},
      {0x8008F090, MU_REPLAY_CODE_PREVENT_WOBBLING, "PreventWobbling check"},
      // Not gameplay: results screen panels, the online static data table, the HUD stock display.
      {0x80179378, 0, nullptr}, {0x8017900C, 0, nullptr}, {0x8017A890, 0, nullptr},
      {0x8000568C, 0, nullptr}, {0x802F84C8, 0, nullptr},
  };
  // The lists that say which codes affect gameplay (Slippi/InjectionLists): copied into Sys by the build.
  std::string sys = host::options.sys_dir;
  for (const char* candidate : {host::options.sys_dir.c_str(), "Sys", "SysPlayback", "src/port/slippi_sys_playback"}) {
    std::error_code ec;
    if (std::filesystem::exists(std::filesystem::u8path(candidate) / "Slippi" / "InjectionLists", ec)) { sys = candidate; break; }
  }
  size_t dropped = 0;
  const auto kept = slippi::playback::gameplay_codes(s.geckoCodes, sys, &dropped);
  uint32_t codes = 0;
  size_t unknown = 0, ucf_dashback_bytes = 0, ucf_shield_drop_bytes = 0;
  for (const auto& c : kept) {
    const Known* k = nullptr;
    for (const auto& e : known) if (e.address == c.address) { k = &e; break; }
    if (!k) {
      ++unknown;
      host::log("replay: code %08X (type %02X, %zu bytes) is not implemented natively; this replay may diverge",
                c.address, c.type, c.bytes.size());
      continue;
    }
    codes |= k->code;
    if (c.address == 0x800C9A44) ucf_dashback_bytes = c.bytes.size();
    if (c.address == 0x800998A4) ucf_shield_drop_bytes = c.bytes.size();
    // IngameCheckIfFrozen keeps its toggle in its own code: b; blrl; .byte toggle.
    if (c.address == 0x801D457C && c.bytes.size() >= 8 + 12) *ps_frozen_toggle = c.bytes[8 + 8];
    // That jump (32 bytes: fmr f31,f1; lis/ori r12,801D4FD8; mtctr; bctr): no toggle, always frozen.
    if (c.address == 0x801D4578 && c.bytes.size() == 32 && c.bytes[0x18] == 0x4E && c.bytes[0x1B] == 0x20) *ps_frozen_toggle = 1;
  }
  // Which UCF the shared sites belong to: 0.84 brings codes of its own; 0.8's dashback and shield drop
  // are 352 and 312 bytes (Slippi's list_console_UCF). Anything else is a UCF the game does not have.
  if (codes & kUcfShared) {
    codes &= ~kUcfShared;
    if (codes & MU_REPLAY_CODE_UCF084) {
    } else if (ucf_dashback_bytes == 352 && ucf_shield_drop_bytes == 312) {
      codes |= MU_REPLAY_CODE_UCF08;
      host::log("replay: recorded with UCF 0.8 (dashback, shield drop, tumble); played with UCF 0.8");
    } else {
      codes |= MU_REPLAY_CODE_UCF_OTHER;
      ++unknown;
      host::log("replay: recorded with a UCF other than 0.84 or 0.8 (dashback %zu bytes, shield drop %zu bytes); "
                "this replay may diverge", ucf_dashback_bytes, ucf_shield_drop_bytes);
    }
  }
  host::log("replay: code list %zu bytes, %zu gameplay codes kept (%zu denylisted by %s), %zu not native; codes mask %08X",
            s.geckoCodes.size(), kept.size(), dropped, sys.c_str(), unknown, codes);
  return codes;
}

// Fills what the game asks for at the match start from g_replay (its settings loaded). `name` for the log.
bool replay_setup(const std::string& name);
// Reads the replay and fills what the game asks for at the match start. False when it can't be played.
bool replay_load() {
  if (g_replay_path.empty()) return false;
  g_replay = Slippi::SlippiGame::FromFile(g_replay_path);
  if (!g_replay || !g_replay->AreSettingsLoaded()) {
    host::log("replay: cannot read %s", g_replay_path.c_str());
    g_replay.reset();
    return false;
  }
  return replay_setup(g_replay_path);
}
bool replay_setup(const std::string& name) {
  for (int i = 0; i < 4; ++i) g_lab_port[i] = i;
  Slippi::GameSettings* s = g_replay->GetSettings();
  std::array<uint32_t, Slippi::GAME_INFO_HEADER_SIZE> header = s->header;
  // Dolphin's prepareGameInfo: a player who is Sheik or Zelda gets that character in the header.
  for (int i = 0; i < 4; ++i) {
    if (!g_replay->DoesPlayerExist((int8_t)i)) continue;
    const uint8_t ext = s->players[(uint8_t)i].characterId;
    if (ext != 0x12 && ext != 0x13) continue;
    header[24 + 9 * i] = (header[24 + 9 * i] & 0x00FFFFFFu) | (uint32_t)ext << 24;
  }
  g_replay_start = mu::MuReplayStart{};
  for (int i = 0; i < Slippi::GAME_INFO_HEADER_SIZE; ++i)
    for (int b = 0; b < 4; ++b) g_replay_start.game_info[4 * i + b] = (uint8_t)(header[i] >> (24 - 8 * b));
  g_replay_start.random_seed = s->randomSeed;
  g_replay_start.is_pal = s->isPAL;
  const auto version = g_replay->GetVersion();
  g_replay_start.preload_ps = version[0] > 1 || (version[0] == 1 && version[1] > 2);
  g_replay_start.frozen_ps = s->isFrozenPS;
  g_replay_start.resync = std::getenv("MELEE_REPLAY_RESYNC") != nullptr;   // off for the check: positions are never put back
  g_replay_start.codes = replay_codes(*s, &g_replay_start.ps_frozen_toggle);
  // The players' names over their fighters, as Slippi's replay player shows them: the display name, else the code.
  g_replay_start.flags = MU_REPLAY_START_NAMES;
  for (int i = 0; i < 4; ++i) {
    if (!g_replay->DoesPlayerExist((int8_t)i)) continue;
    const auto& p = s->players[(uint8_t)i];
    auto copy = [&](const auto& from) {
      size_t n = 0;
      for (; n < from.size() && n < sizeof g_replay_start.names[i] - 1 && from[n] != 0; ++n) g_replay_start.names[i][n] = (char)from[n];
      g_replay_start.names[i][n] = 0;
      return n;
    };
    if (copy(p.displayName) == 0) copy(p.connectCode);
  }
  host::log("replay: %s, Slippi %s, frames to %d, stage %u, seed %08X, frozen PS %u (code toggle %u)%s",
            name.c_str(), g_replay->GetVersionString().c_str(), g_replay->GetLatestIndex(), s->stage,
            s->randomSeed, s->isFrozenPS, g_replay_start.ps_frozen_toggle, g_replay_start.resync ? ", resync on" : "");
  return true;
}

bool replay_playing() { return g_replay != nullptr; }
const mu::MuReplayStart* h_replay_start() { return g_replay ? &g_replay_start : nullptr; }

// ---- watching a lobby room's match (lobby_watch.h; the user, 2026-12-20) ----
// A player of the room who doesn't play its match (sitting out, waiting for a set) watches it. The caster's recording
// comes as a stream: parsed as it comes (g_live_next) while the select shows, then, once the select leaves for it, this
// replay player plays it as a file still being written (Dolphin's live playback), in the game window, with the check.
// Each frame waits until the caster's game can no longer roll it back (its bookend's latest finalized frame). A late
// watcher comes in where the players are: the frames before are played undrawn and unheard while the picture that was on
// screen stays (replay_gate; never faster than it was played: the user, 2026-12-23), and so are those missed when the
// stream stopped for more than 1.5 s. B held for a second stops watching that game; so does a connection that is gone for
// 15 s, or once the room has left the match. A paused match sends nothing: it stands here too, for as long as it does. The clip buttons mark a moment: the match is then kept as a replay with its
// marks, as one's own matches are.
namespace watch = online::lobby::watch;
bool g_live = false;                                  // g_replay is the stream's game
std::unique_ptr<Slippi::SlippiGame> g_live_next;      // the stream's newest game, while the select shows
std::string g_live_match, g_next_match, g_done_match;
uint32_t g_live_game = 0, g_next_game = 0, g_done_game = 0;   // done: watched or stopped (not again)
int g_live_b_held = 0;
bool g_live_seen = false;      // its picture is on screen (first undrawn, up to where the players are)
bool g_live_unseen = false;    // frames being played undrawn and unheard
int32_t g_live_unseen_from = 0;
std::chrono::steady_clock::time_point g_live_unseen_at;
std::vector<int32_t> g_live_clips;   // moments marked while watching
int32_t g_live_clip_pending = INT32_MIN;
time_t g_live_began = 0;
double g_watch_until = 0;      // from the lobby straight to a match (Y): the lobby's picture stays until it plays, at most this long
std::vector<uint8_t> g_next_bytes;   // the stream's newest game as it came (for the windows, from its start)
std::vector<uint8_t> g_live_bytes;   // the watched game, once the stream has gone on to the next (for its clips)
// The stream of the watched match stopped while its players went on: watched again once more of it comes.
bool g_live_cut = false;
std::string g_cut_match;
uint32_t g_cut_game = 0;
size_t g_cut_bytes = 0;
constexpr int32_t kLiveLead = 30;   // frames the caster's game is ahead before a watched game starts

void live_pull() {
  watch::Chunk c;
  while (watch::node().take(c)) {
    const bool same = c.match == g_next_match && c.game == g_next_game;
    if (g_live && g_replay && c.match == g_live_match && c.game == g_live_game) {
      g_replay->AppendLive(c.bytes.data(), c.bytes.size());
      // Kept whole: they may stop watching and go to practise, and the window draws the game from its start.
      if (same) g_next_bytes.insert(g_next_bytes.end(), c.bytes.begin(), c.bytes.end());
      continue;
    }
    if (!same) {
      if (g_live && g_next_match == g_live_match && g_next_game == g_live_game) g_live_bytes = std::move(g_next_bytes);
      g_live_next = Slippi::SlippiGame::FromLive();
      g_next_match = c.match;
      g_next_game = c.game;
      g_next_bytes.clear();
    }
    if (g_live_next) g_live_next->AppendLive(c.bytes.data(), c.bytes.size());   // (none: this game was watched and stopped)
    g_next_bytes.insert(g_next_bytes.end(), c.bytes.begin(), c.bytes.end());
  }
}
// The stream's newest game can be watched: its settings are in and it is far enough ahead.
bool live_ready() {
  if (!g_live_next || g_replay) return false;
  if (g_next_match == g_done_match && g_next_game == g_done_game) return false;
  if (g_next_match == g_cut_match && g_next_game == g_cut_game && g_next_bytes.size() <= g_cut_bytes) return false;
  if (!g_live_next->AreSettingsLoaded()) return false;
  if (g_live_next->IsProcessingComplete()) {   // over already: its players are on the results
    g_done_match = g_next_match;
    g_done_game = g_next_game;
    return false;
  }
  return g_live_next->GetLastFinalizedFrame() >= -123 + kLiveLead;
}
// The room's match has been watched, or stopped.
bool watch_done(const online::lobby::service::View& v) {
  return v.match_id == g_done_match && (g_next_match != v.match_id || g_next_game <= g_done_game);
}
// The match goes on and its stream doesn't come (g_live_cut).
bool watch_lost(const online::lobby::service::View& v) {
  return v.phase == 2 && !g_live && !g_cut_match.empty() && v.match_id == g_cut_match && g_next_match == g_cut_match &&
         g_next_game == g_cut_game && g_next_bytes.size() <= g_cut_bytes;
}
// More of the watched game has been played than has come (a late watcher's download): what is here isn't where its players are.
bool live_coming() { return watch::node().to_come(g_live_game) > 8 * 1024; }
double practice_seconds();
// The match's players' skins are still on their way to this PC: they go on as it is loaded, so it waits for them, for
// 2.5 seconds at most.
bool skins_wait(const online::lobby::service::View& v) {
  static std::string match;
  static double since = 0;
  if (match != v.match_id) { match = v.match_id; since = practice_seconds(); }
  return online::lobby::service::skins_coming() && practice_seconds() - since < 2.5;
}
void spect_begin();
void spect_off();
void spect_restore();
// The select leaves for the watched game (MU_LOBBY_WATCH): the replay player takes it.
bool live_arm() {
  if (!live_ready()) return false;
  g_replay = std::move(g_live_next);
  g_live = true;
  g_live_match = g_next_match;
  g_live_game = g_next_game;
  g_check = ReplayCheck{};
  g_live_b_held = 0;
  g_live_seen = g_live_unseen = false;
  g_live_clips.clear();
  g_live_bytes.clear();
  g_live_cut = false;
  g_live_clip_pending = INT32_MIN;
  g_live_began = std::time(nullptr);
  host::input_take_clip_events();   // a press from before doesn't count
  if (!replay_setup("the room's match " + g_live_match + ", game " + std::to_string(g_live_game))) {
    g_replay.reset();
    g_live = false;
    return false;
  }
  cosmetics_host::watching(true);
  g_watch_until = 0;
  if (!g_spect.on) gx::hold_picture(1200, false);   // what is on screen stays until the match is where its players are (replay_gate)
  host::log("watch: the room's match %s, game %u: watching it", g_live_match.c_str(), g_live_game);
  return true;
}
// Waits (the window still answering) until `frame` is final in the stream. False: stop watching (B held, the stream
// stopped, the program closing).
bool live_wait(int32_t frame) {
  if (spect_on()) {
    if (g_spect.stop || host::exit_requested()) return false;
    if (g_replay->GetLastFinalizedFrame() >= frame) return true;
  }
  if (g_live_unseen && g_replay->GetLastFinalizedFrame() >= frame) return !host::exit_requested();
  host::PadState pads[4] = {};
  host::input_read_devices(pads);
  bool b = false;
  if (!spect_on()) for (const host::PadState& p : pads) b = b || (p.button & 0x0200) != 0;
  g_live_b_held = b ? g_live_b_held + 1 : 0;
  if (g_live_b_held >= 60) {
    host::log("watch: B held: stopped watching at frame %d", frame);
    host::input_hold_until_release();   // the select doesn't take the B too
    return false;
  }
  const auto t0 = std::chrono::steady_clock::now();
  auto linked = t0, since = t0;   // when there last was a connection; when B was last up
  for (bool logged = false;;) {
    live_pull();
    const int32_t final = g_replay->GetLastFinalizedFrame();
    if (g_replay->IsProcessingComplete() || final >= frame) return true;
    if (host::exit_requested()) return false;
    if (spect_on()) {
      if (g_spect.stop) return false;
      spect_own(0.025);
    }
    const auto waited = std::chrono::steady_clock::now() - t0;
    if (watch::node().linked()) linked = std::chrono::steady_clock::now();
    if (std::chrono::steady_clock::now() - linked > std::chrono::seconds(15)) {
      host::log("watch: no connection to the match for 15 s (the stream ends at frame %d)", final);
      g_live_cut = true;
      return false;
    }
    if (g_next_match != g_live_match || g_next_game != g_live_game) {   // (its end never came)
      host::log("watch: the match's next game began (the stream ends at frame %d)", final);
      return false;
    }
    if (!spect_on() && waited > std::chrono::milliseconds(250)) {   // B, as above, while the match stands
      host::PadState now[4] = {};
      host::input_read_devices(now);
      bool held = false;
      for (const host::PadState& p : now) held = held || (p.button & 0x0200) != 0;
      if (!held) since = std::chrono::steady_clock::now();
      else if (std::chrono::steady_clock::now() - since > std::chrono::seconds(1)) {
        host::log("watch: B held: stopped watching at frame %d", final);
        host::input_hold_until_release();
        return false;
      }
    }
    // The casting PC left the match before the game's end came: nothing more will.
    if (waited > std::chrono::milliseconds(1500)) {
      const online::lobby::service::View v = online::lobby::service::view();
      if (v.phase != 2 || v.match_id != g_live_match) {
        host::log("watch: the room has left the match (the stream ends at frame %d)", final);
        return false;
      }
    }
    if (!logged && waited > std::chrono::milliseconds(250)) {
      logged = true;
      host::log("watch: waiting for the match's frame %d (the stream is at %d)", frame, final);
    }
    host::window_pump();
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
}
void live_unseen(bool on, int32_t frame, int32_t newest) {
  if (on == g_live_unseen) return;
  g_live_unseen = on;
  host::audio_set_muted(on);
  if (on) {
    g_live_unseen_from = frame;
    g_live_unseen_at = std::chrono::steady_clock::now();
    if (g_live_seen && !spect_on()) gx::hold_picture(1200, false);
    host::log("watch: at frame %d, the match at %d: on to it unseen", frame, newest);
    return;
  }
  host::log("watch: where the match is (frame %d): %d frames unseen in %.0f ms", frame, frame - g_live_unseen_from,
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - g_live_unseen_at).count());
}
// The game asks before each frame of a replay it plays (shim/mu_replay.c mu_replay_frame_begin): 2, played undrawn and
// unheard; 0, as any.
uint8_t replay_gate(int32_t frame) {
  if (!g_live || !g_replay) return 0;
  if (spect_on()) return spect_gate(frame);
  live_pull();
  const bool over = g_replay->IsProcessingComplete();
  const int32_t newest = over ? g_replay->GetLatestIndex() : g_replay->GetLastFinalizedFrame(), behind = newest - frame;
  // Over meanwhile: its last second and a half is shown. One being watched plays out as it was played.
  bool on = false;
  if (over) on = !g_live_seen || g_live_unseen ? behind > 90 : false;
  else on = behind > (g_live_unseen ? 1 : g_live_seen ? 90 : 20) || ((g_live_unseen || !g_live_seen) && live_coming());
  const bool shows = !on && (g_live_unseen || !g_live_seen);
  live_unseen(on, frame, newest);
  if (shows) { g_live_seen = true; gx::release_picture(); }
  return on ? 2 : 0;
}
void live_clip(int32_t frame) {
  if (g_live_unseen || spect_on()) return;
  const uint32_t ev = host::input_take_clip_events();
  if (ev & 1) g_live_clip_pending = frame;
  if (ev & 2) {
    const int32_t at = g_live_clip_pending != INT32_MIN ? g_live_clip_pending : frame;
    g_live_clips.push_back(at);
    slippi::clip_notice(at);
    host::log("watch: clip marked at frame %d", at);
  }
  if (ev & 6) g_live_clip_pending = INT32_MIN;
}
// The stream's newest game, watched and left while it went on, can be watched again.
void live_again() {
  g_done_match.clear();
  g_done_game = 0;
  g_live_next = Slippi::SlippiGame::FromLive();
  g_live_next->AppendLive(g_next_bytes.data(), g_next_bytes.size());
}
void live_keep();   // the match as a replay, when a moment was marked (with the recordings, below)
// The watched game's scene ends: the check's totals, and the select is back.
void live_end() {
  live_unseen(false, g_check.last_frame, 0);
  if (!spect_on()) gx::release_picture();   // (the window's last picture stays until what follows it)
  live_keep();
  host::log("watch: %s, game %u: %llu fighter-frames checked (frames %d to %d of %d), %llu differ%s, %llu not in the "
            "stream", g_live_match.c_str(), g_live_game, (unsigned long long)g_check.fighter_frames, g_check.first_frame,
            g_check.last_frame, g_replay ? g_replay->GetLatestIndex() : 0, (unsigned long long)g_check.differing,
            g_check.first_bad != INT32_MIN ? (" (first at frame " + std::to_string(g_check.first_bad) + ")").c_str() : "",
            (unsigned long long)g_check.missing);
  cosmetics_host::watching(false);
  g_done_match = g_live_match;
  g_done_game = g_live_game;
  // Stopped to go and train: the match goes on, and can be watched again after.
  // (Cut off from it: the same, once more of it comes.)
  const bool cut = std::exchange(g_live_cut, false);
  const bool again = (cut || g_spect.then == SpectRun::Train) && g_next_match == g_live_match && g_next_game == g_live_game;
  if (cut && again) {
    g_cut_match = g_live_match;
    g_cut_game = g_live_game;
    g_cut_bytes = g_next_bytes.size();
    g_spect.game = UINT32_MAX;   // (the window takes it for a new match then)
  }
  g_live_bytes.clear();
  g_replay.reset();
  g_live = false;
  g_spect.states.clear();
  if (again) live_again();
}

// The replay of a part has been played up to it (or left): no replay plays from here on.
void lab_played() {
  if (!g_lab_playing) return;
  host::log("lab part: %s: %llu fighter-frames checked (frames %d to %d), %llu differ%s", g_lab_path.c_str(),
            (unsigned long long)g_check.fighter_frames, g_check.first_frame, g_check.last_frame, (unsigned long long)g_check.differing,
            g_check.first_bad != INT32_MIN ? (" (first at frame " + std::to_string(g_check.first_bad) + ")").c_str() : "");
  g_lab_playing = g_practice.part = false;
  g_replay.reset();
  gx::release_picture();
}
// The Lab's match starts with this recording: its replay is the one the replay player plays.
bool lab_load(const lab_parts::Part& part, int controller) {
  if (g_replay) return false;
  g_replay = Slippi::SlippiGame::FromFile(part.path.u8string());
  if (!g_replay || !g_replay->AreSettingsLoaded() || !replay_setup(part.path.u8string())) {
    host::log("lab part: cannot read %s", part.path.u8string().c_str());
    g_replay.reset();
    return false;
  }
  g_lab_path = part.path.u8string();
  g_check = ReplayCheck{};
  // The Lab's two fighters are the first two players: the player, then the opponent, on the controllers the Lab gives them.
  constexpr int kPlayers = 0x60, kPlayer = 0x24;
  uint8_t was[4][kPlayer];
  uint8_t* info = g_replay_start.game_info;
  std::memcpy(was, info + kPlayers, sizeof was);
  int other[2], n = 0;
  for (int i = 0; i < 4; ++i) if (i != part.you && i != part.opponent && n < 2) other[n++] = i;
  const int order[4] = {part.you, part.opponent, other[0], other[1]};
  for (int i = 0; i < 4; ++i) {
    std::memcpy(info + kPlayers + kPlayer * i, was[order[i]], kPlayer);
    g_lab_port[i] = order[i];
  }
  info[kPlayers + 4] = (uint8_t)(controller + 1);
  info[kPlayers + kPlayer + 4] = (uint8_t)(controller == 0 ? 2 : 1);
  g_replay_start.flags = 0;   // no names over the fighters
  g_lab_playing = true;
  gx::hold_picture(1200, false);   // what is on screen stays until the Lab's first frame
  return true;
}
int lab_controller() {
  host::PadState pads[4]{};
  host::input_last_pads(pads);
  return std::max(0, lobby_main_controller(pads));
}
double practice_seconds();   // below, with solo practice
bool in_open_room() {
  namespace svc = online::lobby::service;
  return svc::menu_status().state == svc::MenuState::Open && svc::view().in_room;
}
void lab_give_up(const char* why) {
  g_practice.lab = false;
  g_lab_go.clear();
  gx::release_picture();
  host::log("lab part: not from the results: %s", why);
}
int32_t h_lab_part(int32_t op, int32_t entry, mu::MuLabPart* io) {
  int32_t answer = 0;
  static int controller = 0;
  auto fill = [&](const lab_parts::Part& p, int32_t file) {
    if (!io) return;
    *io = {};
    io->start = p.start; io->end = p.end; io->still = p.still ? 1 : 0;
    io->stage = p.summary.stage;
    io->character = p.summary.players[p.you].character; io->costume = p.summary.players[p.you].color;
    io->opponent = p.summary.players[p.opponent].character; io->opponent_costume = p.summary.players[p.opponent].color;
    io->port = controller;
    io->match_port[0] = p.you; io->match_port[1] = p.opponent;
    io->entry = file;
  };
  guarded([&] {
    switch (op) {
      case mu::MU_LAB_PART_GO:
        g_lab_menu_poll = g_pad_polls.load();
        if (std::exchange(g_lab_from_results, false) && !g_lab_go.empty() && in_open_room()) {
          g_practice.lab = true;       // as solo practice, from the room's select: the room hears of the match's end there
          g_practice.lab_until = practice_seconds() + 12.0;
          gx::hold_picture(360, false);
          answer = 2;
          return;
        }
        if (g_practice.lab) {          // the room was gone: the main menu, not the Lab
          lab_give_up("the room is gone");
          return;
        }
        if (g_lab_go.empty()) return;
        if (lab_parts::read(std::filesystem::u8path(g_lab_go), g_lab_now)) {
          controller = lab_controller();
          fill(g_lab_now, lab_entry(0));
          gx::hold_picture(1200, false);
          answer = 1;
        } else {
          host::log("lab part: cannot read %s", g_lab_go.c_str());
          g_practice.part = false;
        }
        g_lab_go.clear();
        return;
      case mu::MU_LAB_PART_LOAD: {
        const lab_parts::Part* p = lab_part_of(entry);
        if (!p) return;
        const lab_parts::Part part = *p;
        if (entry != g_lab_entries[0]) controller = lab_controller();
        if (!lab_load(part, controller)) { g_practice.part = false; return; }
        fill(part, entry);
        answer = 1;
        return;
      }
      case mu::MU_LAB_PART_PLAYED: lab_played(); answer = 1; return;
      case mu::MU_LAB_PART_DELETE: {
        const lab_parts::Part* p = lab_part_of(entry);
        if (!p || entry == g_lab_entries[0]) return;
        std::error_code ec;
        answer = std::filesystem::remove(p->path, ec) && !ec ? 1 : 0;
        host::log("lab part: %s %s", p->path.u8string().c_str(), answer ? "deleted" : "could not be deleted");
        return;
      }
    }
  });
  return answer;
}

void h_replay_frame(int32_t frame, mu::MuReplayFrame* out) {
  *out = mu::MuReplayFrame{};
  if (g_live && g_replay) {
    if (!live_wait(frame)) { out->result = mu::MU_REPLAY_TERMINATE; return; }
    live_clip(frame);
    if (!g_live_unseen) g_spect.now = frame;
  }
  if (!g_replay) { out->result = mu::MU_REPLAY_TERMINATE; return; }
  if (!g_replay->DoesFrameExist(frame)) {
    // Between two recorded frames: everyone was held still and the recorder had nothing to write (Tennis Mode's score
    // board between two points). The match goes on; only after the last frame does it end.
    out->result = frame < g_replay->GetLatestIndex() ? mu::MU_REPLAY_CONTINUE : mu::MU_REPLAY_TERMINATE;
    return;
  }
  const Slippi::FrameData* f = g_replay->GetFrame(frame);
  out->result = mu::MU_REPLAY_CONTINUE;
  // The player's fighter is the Lab's first, whatever port it had: where the two start goes by that, so their first
  // frame's places come from the replay.
  if (g_lab_playing) g_replay_start.resync = frame == replay::kFirstFrame;
  out->seed_exists = f->randomSeedExists ? 1 : 0;
  out->seed = f->randomSeed;
  for (uint8_t port = 0; port < 4; ++port) {
    for (int follower = 0; follower < 2; ++follower) {
      const auto& source = follower ? f->followers : f->players;
      const auto it = source.find((uint8_t)g_lab_port[port]);
      if (it == source.end()) continue;
      const Slippi::PlayerFrameData& d = it->second;
      mu::MuReplayCharacter& c = out->character[port][follower];
      c.present = 1;
      c.random_seed = d.randomSeed;
      c.joystick_x = d.joystickX; c.joystick_y = d.joystickY; c.cstick_x = d.cstickX; c.cstick_y = d.cstickY;
      c.trigger = d.trigger;
      c.buttons = d.buttons;
      c.x = d.locationX; c.y = d.locationY; c.facing = d.facingDirection;
      c.action_state = d.animation;
      c.percent = d.percent;
      c.joystick_x_raw = d.joystickXRaw; c.joystick_y_raw = d.joystickYRaw;
      c.cstick_x_raw = d.cstickXRaw; c.cstick_y_raw = d.cstickYRaw;
    }
  }
}

int32_t h_replay_stock_steal(int32_t frame, int32_t port) {
  if (!g_replay || !g_replay->DoesFrameExist(frame)) return 0;
  return g_replay->GetFrame(frame)->players.count((uint8_t)g_lab_port[port & 3]) ? 1 : 0;
}

// Post-frame (0x38, the payload without its command byte, so the spec's offsets less one).
void replay_check_post_frame(const uint8_t* p, uint32_t size) {
  if (!g_replay || size < 0x23) return;
  const int32_t frame = (int32_t)be32(p);
  const uint8_t port = p[4], follower = p[5];
  const uint16_t action = (uint16_t)(p[7] << 8 | p[8]);
  const float x = replay_f32(p + 0x9), y = replay_f32(p + 0xD), facing = replay_f32(p + 0x11);
  const float percent = replay_f32(p + 0x15), shield = replay_f32(p + 0x19);
  const uint8_t stocks = p[0x20];
  const float anim_frame = replay_f32(p + 0x21);
  if (g_check.first_frame == INT32_MIN) g_check.first_frame = frame;
  g_check.last_frame = frame;
  ++g_check.fighter_frames;
  const Slippi::FrameData* f = g_replay->DoesFrameExist(frame) ? g_replay->GetFrame(frame) : nullptr;
  if (!f) { ++g_check.missing; return; }
  const auto& source = follower ? f->followers : f->players;
  const auto it = source.find((uint8_t)g_lab_port[port & 3]);
  if (it == source.end() || !it->second.hasPost) { ++g_check.missing; return; }
  const Slippi::PlayerFrameData& d = it->second;
  const bool same = d.postAction == action && same_bits(d.postX, x) && same_bits(d.postY, y) &&
                    same_bits(d.postFacing, facing) && same_bits(d.postPercent, percent) &&
                    same_bits(d.postShield, shield) && d.postStocks == stocks && same_bits(d.actionFrame, anim_frame);
  if (same) return;
  ++g_check.differing;
  if (g_check.first_bad == INT32_MIN) g_check.first_bad = frame;
  if (g_check.logged < 20) {
    ++g_check.logged;
    host::log("replay check: frame %d P%u%s differs: action %u/%u, x %.4f/%.4f, y %.4f/%.4f, facing %.0f/%.0f, "
              "percent %.2f/%.2f, shield %.2f/%.2f, stocks %u/%u, anim frame %.2f/%.2f (native/recorded)",
              frame, port + 1, follower ? " (follower)" : "", action, d.postAction, x, d.postX, y, d.postY, facing,
              d.postFacing, percent, d.postPercent, shield, d.postShield, stocks, d.postStocks, anim_frame, d.actionFrame);
    // Fields that differ only past the printed decimals (or by sign of zero): their bits.
    auto bits = [](float v) { uint32_t u; std::memcpy(&u, &v, 4); return u; };
    const struct { const char* name; float native, recorded; } fields[] = {
        {"x", x, d.postX}, {"y", y, d.postY}, {"facing", facing, d.postFacing}, {"percent", percent, d.postPercent},
        {"shield", shield, d.postShield}, {"anim frame", anim_frame, d.actionFrame}};
    for (const auto& f : fields)
      if (!same_bits(f.native, f.recorded))
        host::log("replay check:   %s bits %08X/%08X (%.9g/%.9g)", f.name, bits(f.native), bits(f.recorded),
                  (double)f.native, (double)f.recorded);
  }
}

// ---- online rollback snapshots (Slippi's capture and load savestate commands, B1/B2) ----
// The game keeps its online bookkeeping itself (shim/mu_online.c) and asks this host to keep and
// restore its state by frame. A snapshot covers what the game names (its main heap and the image's
// writable sections) minus its exclusions (sound driver, host-coupled shim state, the online
// bookkeeping) and the sound driver's static ranges build.bat writes beside the library
// (melee_game.snapexcl). From Melee Unlocked 1.0.95's source_host.cpp, without its console sessions,
// replay viewer and diagnostics.
native_savestate::Engine g_savestates;
std::wstring g_game_library_path;

void append_sound_driver_exclusions(std::vector<native_savestate::Region>& exclusions) {
  if (g_game_library_path.empty() || !host::game_image) return;
  std::filesystem::path path(g_game_library_path);
  std::error_code ec;
  const auto dll_size = std::filesystem::file_size(path, ec);
  path.replace_extension(".snapexcl");
  std::ifstream in(path);
  std::vector<native_savestate::Region> sound;
  std::string line;
  size_t bytes = 0;
  bool other_build = (bool)ec, size_seen = false;
  while (std::getline(in, line)) {
    unsigned long long value = 0, offset = 0, size = 0;
    if (std::sscanf(line.c_str(), "# dll_size %llu", &value) == 1) { size_seen = true; other_build = other_build || value != dll_size; continue; }
    if (std::sscanf(line.c_str(), "%llx %llx", &offset, &size) == 2 && size) {
      sound.push_back({host::game_image + offset, (uint32_t)size});
      bytes += size;
    }
  }
  if (!in.is_open() || sound.empty()) host::log("online: melee_game.snapexcl missing or empty: the sound driver's statics are in the snapshots");
  else if (other_build || !size_seen) host::log("online: melee_game.snapexcl is from another build of the library; not used");
  else {
    exclusions.insert(exclusions.end(), sound.begin(), sound.end());
    host::log("online: sound driver state left out of snapshots: %zu ranges, %zu bytes", sound.size(), bytes);
  }
}

std::vector<native_savestate::Region> game_regions(uint32_t (*list)(mu::MuStateRegion*, uint32_t)) {
  std::vector<mu::MuStateRegion> got(list(nullptr, 0));
  got.resize(list(got.data(), (uint32_t)got.size()));
  std::vector<native_savestate::Region> out;
  for (const auto& r : got) out.push_back({r.address, r.size});
  return out;
}

// The ranges are fixed within a match: computed at its first capture.
bool begin_native_savestates() {
  if (!g_game.snapshot_ranges || !g_game.state_exclusions) return false;
  const auto ranges = game_regions(g_game.snapshot_ranges);
  auto exclusions = game_regions(g_game.state_exclusions);
  append_sound_driver_exclusions(exclusions);
  auto spans = native_savestate::subtract(ranges, exclusions);
  if (spans.empty()) return false;
  g_savestates.begin(std::move(spans), slippi::ROLLBACK_MAX_FRAMES);
  host::log("online: snapshots cover %zu bytes in %zu spans (%zu ranges, %zu exclusions, %zu bytes write-watched)",
            g_savestates.bytes(), g_savestates.spans().size(), ranges.size(), exclusions.size(), g_savestates.watched_bytes());
  return true;
}

// How long rollbacks take in real time, from the load to the last re-simulated frame. The game cannot time them: its
// clock is the console's, which stands still while it re-simulates (its own line always said 0.29 ms).
struct RollbackTimes {
  double started = 0, total_ms = 0, max_ms = 0;
  uint64_t count = 0, over_2ms = 0, over_8ms = 0, over_frame = 0;
} g_rollback_times;

void end_native_savestates() {
  if (!g_savestates.active()) return;
  const auto& s = g_savestates.stats();
  host::log("online: snapshots this match: %llu captures (%.2f ms on average, %.2f at most, %llu over %.0f ms), %llu loads (%.2f ms on average, %.2f at most, %llu over %.0f ms), %llu missing",
            (unsigned long long)s.captures, s.capture_ms_total / std::max<uint64_t>(1, s.captures), s.capture_ms_max,
            (unsigned long long)s.slow_captures, native_savestate::kSlowMs,
            (unsigned long long)s.loads, s.load_ms_total / std::max<uint64_t>(1, s.loads), s.load_ms_max,
            (unsigned long long)s.slow_loads, native_savestate::kSlowMs, (unsigned long long)s.missing_loads);
  const RollbackTimes& r = g_rollback_times;
  host::log("online: rollback time this match: %llu rollbacks, %.2f ms on average, %.2f at most, %llu over 2 ms, %llu over 8 ms, %llu over a frame",
            (unsigned long long)r.count, r.total_ms / std::max<uint64_t>(1, r.count), r.max_ms, (unsigned long long)r.over_2ms,
            (unsigned long long)r.over_8ms, (unsigned long long)r.over_frame);
  g_rollback_times = RollbackTimes{};
  g_savestates.end();
}

bool native_capture(int32_t frame) {
  if (!g_savestates.active() && !begin_native_savestates()) {
    host::log("online: the game library names no snapshot ranges; rollback can't work");
    return false;
  }
  g_savestates.capture(frame);
  return true;
}

bool native_load(int32_t frame, const uint8_t* payload) {
  if (be32(payload + 4) != 0) host::log("online: ignoring a savestate preserve list (the game's own state is excluded)");
  const double started = host::now_seconds();
  if (!g_savestates.load(frame)) {
    host::log("online: no snapshot kept for frame %d", frame);
    return false;
  }
  g_rollback_times.started = started;
  slippi::online::note_rollback();   // the match summary's count: the Recomp's loads count themselves
  // The frame the game finishes next continues from this older state: the renderer must not blend
  // across the jump.
  gx::mark_discontinuity(true);
  return true;
}

// Training CE's Lab savestates (MuHostApi::lab_state, shim/mu_training_ce.c): one state, the whole match as a rollback
// snapshot covers it (the scene's heap and the image's writable sections, less what is host plumbing), kept until
// the Lab forgets it at the match's end. Called at the top of an engine frame.
native_savestate::Snapshot g_lab_state;
int32_t h_lab_state(int32_t op) {
  bool ok = false;
  guarded([&] {
    if (op == mu::MU_LAB_STATE_FORGET) { g_lab_state = native_savestate::Snapshot{}; ok = true; return; }
    if (op == mu::MU_LAB_STATE_SAVE) {
      if (!g_game.snapshot_ranges || !g_game.state_exclusions) return;
      const auto ranges = game_regions(g_game.snapshot_ranges);
      auto exclusions = game_regions(g_game.state_exclusions);
      append_sound_driver_exclusions(exclusions);
      auto spans = native_savestate::subtract(ranges, exclusions);
      if (spans.empty()) return;
      const auto t0 = std::chrono::steady_clock::now();
      g_lab_state.capture(std::move(spans));
      host::log("training ce: state saved (%zu bytes, %.2f ms)", g_lab_state.bytes(),
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
      ok = true;
      return;
    }
    if (op == mu::MU_LAB_STATE_LOAD && g_lab_state.ready()) {
      g_lab_state.restore();
      gx::mark_discontinuity(true);   // the next frame continues from the saved one: no blending across
      ok = true;
    }
  });
  return ok ? 1 : 0;
}

// The game library's functions by their console addresses (MuHostApi::console_function, training_ce/shim/
// mu_tmce_console.c): melee_game.confn, which build.bat writes beside the library, read when a console-made
// recording first asks. Only the file of this exact build is used: another's offsets are other functions.
void* h_console_function(uint32_t console_address) {
  static bool read = false;
  static std::vector<std::pair<uint32_t, uint32_t>> functions;   // console address, image offset; in address order
  void* found = nullptr;
  guarded([&] {
    if (!read) {
      read = true;
      std::filesystem::path path(g_game_library_path);
      std::error_code ec;
      const auto dll_size = std::filesystem::file_size(path, ec);
      path.replace_extension(".confn");
      std::ifstream in(path);
      std::string line;
      bool this_build = false;
      while (std::getline(in, line)) {
        unsigned long long size = 0;
        unsigned address = 0, offset = 0;
        if (std::sscanf(line.c_str(), "# dll_size %llu", &size) == 1) this_build = !ec && size == dll_size;
        else if (std::sscanf(line.c_str(), "%x %x", &address, &offset) == 2) functions.emplace_back(address, offset);
      }
      if (!this_build) functions.clear();
      std::sort(functions.begin(), functions.end());
      host::log(functions.empty() ? "training ce: melee_game.confn missing or from another build of the library: a console recording's callbacks can't all be found"
                                  : "training ce: %zu console functions known", functions.size());
    }
    const auto it = std::lower_bound(functions.begin(), functions.end(), std::pair<uint32_t, uint32_t>(console_address, 0));
    if (host::game_image && it != functions.end() && it->first == console_address) found = host::game_image + it->second;
  });
  return found;
}

// Training CE's event records (MuHostApi::training_ce_record, training_ce/shim/mu_tmce_ess.c): one line an event,
// "<event> <played> <score>", in training_ce_scores.txt beside the memory card's folder. Read once, written when a
// record changes (at an event's end), through a temporary file so a stop midway never loses the old one.
struct TceRecord { int32_t score = 0; bool played = false; };
std::array<TceRecord, mu::MU_TCE_RECORDS> g_tce_records;
bool g_tce_records_read = false;
std::filesystem::path tce_records_path() {
  return card_folder(host::options.card_dir).parent_path() / "training_ce_scores.txt";
}
void read_tce_records() {
  if (g_tce_records_read) return;
  g_tce_records_read = true;
  std::ifstream f(tce_records_path());
  int32_t slot = 0, played = 0, score = 0;
  while (f >> slot >> played >> score)
    if (slot >= 0 && slot < mu::MU_TCE_RECORDS) g_tce_records[(size_t)slot] = {score, played != 0};
}
void write_tce_records() {
  const std::filesystem::path path = tce_records_path();
  std::filesystem::path temp = path;
  temp += ".tmp";
  std::error_code ec;
  if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path(), ec);
  bool ok = false;
  {
    std::ofstream f(temp, std::ios::trunc);
    for (size_t i = 0; i < g_tce_records.size(); ++i)
      if (g_tce_records[i].played || g_tce_records[i].score)
        f << i << ' ' << (g_tce_records[i].played ? 1 : 0) << ' ' << g_tce_records[i].score << '\n';
    f.flush();
    ok = f.good();
  }
  if (ok) { std::filesystem::rename(temp, path, ec); ok = !ec; }
  if (!ok) host::log("training ce: the event scores could not be saved");
}
int32_t h_training_ce_record(int32_t op, int32_t slot, int32_t* score) {
  int32_t played = 0;
  guarded([&] {
    if (slot < 0 || slot >= mu::MU_TCE_RECORDS) { if (score) *score = 0; return; }
    read_tce_records();
    TceRecord& r = g_tce_records[(size_t)slot];
    if (op == mu::MU_TCE_RECORD_STORE && score && r.score != *score) { r.score = *score; write_tce_records(); }
    if (op == mu::MU_TCE_RECORD_PLAYED && !r.played) { r.played = true; write_tce_records(); }
    if (score) *score = r.score;
    played = r.played ? 1 : 0;
  });
  return played;
}

// The game enters (1) and leaves (0) the re-simulation after a load. In between no time passes: no
// retrace, no alarms, no sound (h_poll, h_vi_wait_retrace, h_vi_idle_step).
void h_resim_phase(int32_t entering) {
  g_resim = entering != 0;
  RollbackTimes& r = g_rollback_times;
  if (entering || r.started <= 0) return;
  const double ms = (host::now_seconds() - r.started) * 1000.0;
  r.started = 0;
  ++r.count;
  r.total_ms += ms;
  r.max_ms = std::max(r.max_ms, ms);
  r.over_2ms += ms > 2.0;
  r.over_8ms += ms > 8.0;
  r.over_frame += ms > 1000.0 / 59.94;
}

// ---- the recording of a match played on Native (Slippi's Recording codes, as the game sends them) ----
// The game sends every event of a VS match while MELEE_SOURCE_RECORD is "1" (run() sets it unless a
// replay is playing). The file is what the Recomp writes (exi_slippi.cpp): Game_<local start>.slp in
// the replay folder, with clip marks. Its code list is the one Slippi's recorder writes offline.
std::unique_ptr<slippi::NativeReplayStream> g_recording;
std::shared_ptr<const slippi::NativeReplayStream> g_finished_match;   // the last one, for the results' highlights
// Its file, once the writing thread has written it.
struct FinishedFile { std::atomic<bool> there{false}; std::string path; };
std::shared_ptr<FinishedFile> g_finished_file;
int32_t g_clip_pending = INT32_MIN;

void recording_clip_event(const uint8_t* p, uint32_t size) {   // a Frame Bookend (0x3C)
  if (size < 4) return;
  const int32_t frame = (int32_t)be32(p);
  const uint32_t ev = host::input_take_clip_events();
  if (!ev) return;
  if (ev & 1) g_clip_pending = frame;
  if (ev & 2) {
    const int32_t at = g_clip_pending != INT32_MIN ? g_clip_pending : frame;
    g_recording->add_clip_frame(at);
    slippi::clip_notice(at);
    host::log("slippi: clip marked at frame %d", at);
    g_clip_pending = INT32_MIN;
  }
  if (ev & 4) g_clip_pending = INT32_MIN;
}

// Writes a match on a thread of its own (the next scene doesn't wait for the disc); the program
// waits for it before it exits (host::file_write_begin/end).
void replay_write(std::shared_ptr<slippi::NativeReplayStream> stream, std::shared_ptr<FinishedFile> finished);
void recording_write() {
  if (!g_recording) return;
  std::shared_ptr<slippi::NativeReplayStream> stream = std::move(g_recording);
  std::string model;
  if (const int port = phillip_ai::live_port(&model); port >= 0) stream->set_phillip(port, phillip_ai::live_ports(), model);
  if (!stream->active()) { host::log("slippi: the recording failed (%s); no replay written", stream->error().c_str()); return; }
  g_finished_match = stream;
  replay_write(stream, g_finished_file = std::make_shared<FinishedFile>());
}
// A watched match with a moment marked: kept as a replay with its marks (up to where they stopped watching).
void live_keep() {
  if (g_live_clips.empty()) return;
  // (the stream may have gone on to the next game)
  const std::vector<uint8_t>& bytes = g_next_match != g_live_match || g_next_game != g_live_game ? g_live_bytes : g_next_bytes;
  const auto stream = std::make_shared<slippi::NativeReplayStream>();
  if (!stream->begin_events(bytes, (int64_t)g_live_began)) {
    host::log("watch: the match could not be kept (%s)", stream->error().c_str());
    return;
  }
  for (const int32_t at : g_live_clips) stream->add_clip_frame(at);
  g_live_clips.clear();
  replay_write(stream, std::make_shared<FinishedFile>());
}
void replay_write(std::shared_ptr<slippi::NativeReplayStream> stream, std::shared_ptr<FinishedFile> finished) {
  host::file_write_begin();
  std::thread([stream = std::move(stream), finished, folder = host::options.replay_dir]() {   // the folder as it is now: the menu can change it
    host::optional_work("the replay file", [&] {
      const std::vector<uint8_t> file = stream->encode();
      if (file.empty()) { host::log("slippi: the recording failed (%s); no replay written", stream->error().c_str()); return; }
      const time_t start = (time_t)stream->start_time();
      char stamp[32];
      std::strftime(stamp, sizeof stamp, "%Y%m%dT%H%M%S", std::localtime(&start));
      std::error_code ec;
      const std::filesystem::path dir = std::filesystem::u8path(folder);
      std::filesystem::create_directories(dir, ec);
      // Never over another file: two matches in the same second get _2, _3...
      for (int n = 1; n < 100; ++n) {
        const std::string name = std::string("Game_") + stamp + (n > 1 ? "_" + std::to_string(n) : "") + ".slp";
        const std::filesystem::path path = dir / std::filesystem::u8path(name);
        const std::string shown = folder + "\\" + name;   // UTF-8, for the log
        HANDLE f = CreateFileW(path.wstring().c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (f == INVALID_HANDLE_VALUE) {
          if (GetLastError() == ERROR_FILE_EXISTS) continue;
          host::log("slippi: cannot create %s (error %lu)", shown.c_str(), GetLastError());
          return;
        }
        DWORD wrote = 0;
        const BOOL ok = WriteFile(f, file.data(), (DWORD)file.size(), &wrote, nullptr) && wrote == file.size();
        CloseHandle(f);
        if (!ok) { host::log("slippi: writing %s failed", shown.c_str()); return; }
        host::log("slippi: replay written: %s (%zu bytes, last frame %d)", shown.c_str(), file.size(),
                  stream->last_frame());
        finished->path = path.u8string();
        finished->there.store(true, std::memory_order_release);
        return;
      }
      host::log("slippi: no free file name for the replay in %s", folder.c_str());
    });
    host::file_write_end();
  }).detach();
}

// The room's match cast to the room's other PCs (lobby_watch.h): the recording's bytes as they are made.
size_t g_cast_fed = 0;
void cast_more() {
  if (!g_recording) return;
  const std::vector<uint8_t>& e = g_recording->events();
  if (e.size() > g_cast_fed) watch::node().feed(e.data() + g_cast_fed, e.size() - g_cast_fed);
  g_cast_fed = e.size();
}
void cast_begin() {
  g_cast_fed = 0;
  watch::node().feed_begin();
  const std::vector<uint8_t> head = g_recording->payload_sizes();
  watch::node().feed(head.data(), head.size());
  cast_more();
}

void h_replay_event(uint8_t command, const uint8_t* payload, uint32_t size) {
  if (!payload) return;
  if (g_replay) {   // playing a replay: the check
    if (command == 0x38) replay_check_post_frame(payload, size);
    return;
  }
  if (phillip_ai::live_ports()) {   // he sees the match as the replay records it, the command byte first (exi_slippi.cpp)
    static std::vector<uint8_t> event;
    event.assign(1, command);
    event.insert(event.end(), payload, payload + size);
    guarded([&] { phillip_ai::on_event(event.data(), (uint32_t)event.size()); });
  }
  if (command == 0x36) {   // Game Start: a new recording
    g_finished_match.reset();
    g_recording = std::make_unique<slippi::NativeReplayStream>();
    g_clip_pending = INT32_MIN;
    host::input_take_clip_events();   // a press from the menus before the match does not count
    end_native_savestates();   // a new match: its snapshots are computed again at its first capture
    const bool online = slippi::online::session_mode() >= 0;
    const std::vector<uint8_t> codes = online
        ? std::vector<uint8_t>(native_online_recording_codes, native_online_recording_codes + sizeof native_online_recording_codes)
        : std::vector<uint8_t>(native_recording_codes, native_recording_codes + sizeof native_recording_codes);
    if (!g_recording->begin_slippi(std::vector<uint8_t>(payload, payload + size), codes, (int64_t)std::time(nullptr)))
      host::log("slippi: cannot start the recording (%s)", g_recording->error().c_str());
    else
      cast_begin();
    return;
  }
  // An online game's end (Game End, 0x39): the online layer stops its per-game work, as the Recomp's
  // Slippi device does when the game sends it (exi_slippi.cpp): input suggestions, the late read, and
  // the in-game menu comes back.
  if (command == 0x39 && slippi::online::session_mode() >= 0) slippi::online::game_ended();
  if (!g_recording || !g_recording->active()) return;
  g_recording->append(command, payload, size);
  cast_more();
  if (command == 0x3C) recording_clip_event(payload, size);
}

// A VS match is about to be built (MuHostApi::match_start): the CPUs Phillip's AI plays.
int32_t h_match_start(const mu::MuMatchSlot players[4]) {
  int taken = 0;
  guarded([&] {
    if (!players || g_replay) { phillip_ai::match_start(nullptr, false); return; }
    phillip_ai::Slot setup[4];
    for (int i = 0; i < 4; ++i) setup[i] = {players[i].character, players[i].type, players[i].controller};
    // A lobby room's match: the room says whom he plays (this PC's own settings don't count there). Between PCs the
    // game's setup still holds the select's ports here (InitOnlinePlay fills in the match's), so the room's are read.
    namespace svc = online::lobby::service;
    const svc::View v = svc::view();
    // The contest of single-player modes says whom he plays, in a room too, not the settings. Between PCs his port is a
    // player's to every game, and his pads take that player's place on this PC.
    int pad = -1;
    if (phillip_ai::Room contest; phillip_menu::match_ai(contest.ai, &pad)) {
      contest.online = slippi::online::session_mode() >= 0;
      for (int i = 0; i < 4 && contest.online; ++i)
        if (!contest.ai[i].empty()) setup[i].controller = pad + 1;
      const int his = phillip_ai::match_start(setup, false, &contest);
      taken = contest.online ? 0 : his;
      return;
    }
    if (v.in_room) {
      phillip_ai::Room room;
      room.online = v.net != 0;
      for (int i = 0; i < 4; ++i) {
        const bool there = v.phase == 2 && v.playing && i < (int)v.port.size();
        const svc::PortView p = there ? v.port[(size_t)i] : svc::PortView{};
        if (room.online) setup[i] = {p.character, p.kind == (int)online::lobby::SeatKind::Human ? 0 : 3, 0};
        if (v.teams) setup[i].team = p.team;
        if (!p.ai.empty() && (!room.online || p.local == svc::kPhillipHere)) { room.ai[i] = p.ai; room.like[i] = p.like; }
      }
      const int his = phillip_ai::match_start(setup, false, &room);
      taken = room.online ? 0 : his;   // between PCs his ports are players already
      return;
    }
    taken = phillip_ai::match_start(setup, false);
  });
  return taken;
}

// Who plays a CPU, for the character select's window (MuHostApi::phillip).
int32_t h_phillip(int32_t op, int32_t a, int32_t b, void* io) {
  int32_t answer = 0;
  guarded([&] { answer = phillip_menu::call(op, a, b, io); });
  return answer;
}

// The port's audio settings on Melee's Options > Sound (MuHostApi::sound_menu).
int32_t h_sound_menu(int32_t op, int32_t a, int32_t b, void* io) {
  int32_t answer = 0;
  guarded([&] { answer = sound_menu::call(op, a, b, io); });
  return answer;
}

// The port's video settings on Melee's Options > Screen Display, Video (MuHostApi::video_menu).
int32_t h_video_menu(int32_t op, int32_t a, int32_t b, void* io) {
  int32_t answer = 0;
  guarded([&] { answer = video_menu::call(op, a, b, io); });
  return answer;
}

// The controllers' settings on Melee's Options > Rumble, Controllers (MuHostApi::controllers_menu).
int32_t h_controllers_menu(int32_t op, int32_t a, int32_t b, void* io) {
  int32_t answer = 0;
  guarded([&] { answer = app::controllers_menu::call(op, a, b, io); });
  return answer;
}

// The online settings on Online Play > Settings and Options > Online (MuHostApi::online_menu).
int32_t h_online_menu(int32_t op, int32_t a, int32_t b, void* io) {
  int32_t answer = 0;
  guarded([&] { answer = app::online_menu::call(op, a, b, io); });
  return answer;
}

int g_replay_exit = 0;
void h_replay_finished() {
  if (g_live) { live_end(); return; }   // a watched game: no exit
  if (g_lab_playing) { lab_played(); return; }   // left before the part began
  if (!g_replay) { recording_write(); end_native_savestates(); return; }   // an ordinary match: its recording
  const bool clean = g_check.fighter_frames > 0 && g_check.differing == 0;
  host::log("replay check: %s: %llu fighter-frames compared (frames %d to %d of %d), %llu differ%s, %llu not in the "
            "replay. %s", g_replay_path.c_str(), (unsigned long long)g_check.fighter_frames, g_check.first_frame,
            g_check.last_frame, g_replay->GetLatestIndex(), (unsigned long long)g_check.differing,
            g_check.first_bad != INT32_MIN ? (" (first at frame " + std::to_string(g_check.first_bad) + ")").c_str() : "",
            (unsigned long long)g_check.missing,
            clean ? "The Source Port played the same game." : "The Source Port played a different game.");
  g_replay_exit = clean ? 0 : 3;
  host::request_exit(g_replay_exit);
}

// ---- our settings ----
// settings.ini reaches the shared flags (gecko::option_*, the jukebox's Music level) in main.cpp's
// apply_settings, before the game starts and again after the launcher; the game reads these live.
// Slippi's optional codes, as the recomp plays them: no screen shake, PAL stock icons, Widescreen 16:9, and the
// presentation-only ones (center 2P HUD, red flash on a missed L-cancel, friendly indicators).
// Slippi's online menus (Online Play on the main menu) are on when Slippi's game files are served
// (load_slippi_files): online play runs through h_slippi_command.
std::atomic<bool> g_css64{false};      // the character select's Smash 64 style (set_css64)
std::atomic<int> g_css64_pose{0};
std::atomic<int> g_css_try{0};          // try_select's style + 1, until the game takes it
uint32_t h_game_options() {
  return (g_slippi_menus ? MU_GAME_OPT_SLIPPI_MENUS : 0u) | (gecko::option_no_screen_shake ? MU_GAME_OPTION_NO_SCREEN_SHAKE : 0u) |
         (gecko::option_center_2p_hud ? MU_GAME_OPTION_CENTER_2P_HUD : 0u) |
         (gecko::option_flash_red_lcancel ? MU_GAME_OPTION_FLASH_RED_LCANCEL : 0u) |
         (gecko::option_friendly_indicators ? MU_GAME_OPTION_FRIENDLY_INDICATORS : 0u) |
         (gecko::option_pal_stock_icons ? MU_GAME_OPTION_PAL_STOCK_ICONS : 0u) |
         (gecko::option_widescreen ? MU_GAME_OPTION_WIDESCREEN : 0u) |
         (g_css64.load() ? MU_GAME_OPTION_CSS64 | (uint32_t)g_css64_pose.load() << MU_GAME_OPTION_CSS64_POSE_SHIFT : 0u);
}
// Display only. "Lagless FoD" off (our default) keeps Fountain of Dreams' reflections, offline and online.
uint32_t h_display_options() {
  return (gecko::option_lagless_fod ? 0u : MU_DISPLAY_OPTION_FOD_REFLECTIONS) |
         (gecko::option_freeze_fd ? MU_DISPLAY_OPTION_FREEZE_FD : 0u);
}
// The Music level (0-100). The jukebox applies it to the songs it plays; the game scales its own
// music voices by it too, which matters only when the jukebox is off (MELEE_NO_JUKEBOX).
uint32_t h_music_volume() { return (uint32_t)slippi::jukebox::user_volume(); }

// The port's rows in Melee's own menus, Options > Port Settings and Data > Replay (mn/mnmain.c under
// MU_NATIVE, shim/mu_port_rows.c): the same rows as the Recomp's (options_entry.h), with the same
// labels and descriptions (options_label.h). Shown only when main.cpp set up the in-game menu for this
// session and its memory is ready.
std::atomic<bool> g_menu_rows{false};
// The lobby match whose connection the online layer runs (game thread only).
std::string g_lobby_net_match;
// The ping display's colour for a game port (slippi_online.h port_color): the player colour of a lobby room's player,
// as the game's mu_player_color takes it (in a room, free for all, a human's port); -1 for the port's own.
int ping_port_color(int port) {
  namespace svc = online::lobby::service;
  const svc::View v = svc::view();
  if (!v.in_room || v.teams || port < 0 || port >= (int)v.port.size()) return -1;
  const svc::PortView& p = v.port[(size_t)port];
  if ((p.kind != 1 && p.kind != 4) || p.color < 0 || p.color > 0xFFFFFF) return -1;
  return p.color;
}

// ---- a room's match whose games have not connected yet: the window over the stage select (the user, 2026-12-23) ----
// The netplay keeps trying (NetplayClient keep_trying); from the second try the window shows who is connected and who is
// still being reached, with the try's number. B from one of the match's players calls the match off for the room
// (lobby_authority "matchOff"): every game shows who went back, then returns to the room's character select.
// While the window is up the game is told the connection is not there yet (MuLobbyView::net 1, or the view as it was),
// so the stage select waits for the window's ending instead of cutting it off.
struct LinkState {
  launcher::LinkWindow w;
  bool on = false, closing = false;
  bool opened = false;          // it opened the notice's pictures itself
  bool pressed = false;         // B here
  bool left = false;            // the room has left the match
  int decline = 0;              // frames until this player's "no" to the relay is forgotten
  uint16_t buttons = 0xFFFF;    // the controllers' buttons last frame (A and X on the window)
  std::string match;
  double try_from = 0;          // when the try shown began
  uint32_t off_seen = 0;
  int port[4] = {-1, -1, -1, -1};   // each player's entry in the view's ports
  mu::MuLobbyView held{};
  bool have_held = false;
};
LinkState g_link;
constexpr int kLinkEnter = 34, kLinkRide = 60, kLinkTick = 36, kLinkWho = 80;
constexpr double kLinkTry = 8.0;

void link_close_now() {
  LinkState& L = g_link;
  if (L.opened && !g_practice.on && !g_event_news.on && !g_select.on && !spect_on()) launcher::notice_close();
  L = LinkState();
}

// From h_lobby_view, with the room's view (several times a frame: nothing here counts frames).
void link_update(const online::lobby::service::View& v) {
  namespace svc = online::lobby::service;
  {
    int try_no = 0, pcs = 0;
    uint32_t connected = 0;
    slippi::NetplayClient::LinkProgress(&try_no, &connected, &pcs);
    svc::link_report(try_no, connected, pcs);
    // The relay's stand-ins, once both players said yes: the netplay asks there in place of the PC's own address.
    for (size_t i = 0; i < 3; ++i) slippi::NetplayClient::SetRelayPort((int)i, i < v.relay_port.size() ? (uint16_t)v.relay_port[i] : 0);
  }
  LinkState& L = g_link;
  const bool linking = v.in_room && v.phase == 2 && v.net == 2 && v.playing && g_lobby_screen.load() == mu::MU_LOBBY_SCREEN_SSS;
  if (!L.on) {
    L.off_seen = v.off_serial;
    if (!linking || v.link_try < 2 || false) return;
    launcher::LinkWindow w;
    int reach = 0;
    for (int side = 0; side < 2; ++side)   // the connected first
      for (size_t i = 0; i < v.port.size() && i < v.link.size() && w.n < 4; ++i) {
        if (v.link[i] != side + 1) continue;
        launcher::LinkWindow::Player& p = w.p[w.n];
        p.name = v.port[i].name.empty() ? "Player" : v.port[i].name;
        p.character = v.port[i].character;
        p.costume = v.port[i].costume;
        p.away = side == 1;
        reach += side;
        L.port[w.n++] = (int)i;
      }
    if (!reach) return;
    w.try_no = v.link_try;
    w.can_back = !v.set_on;   // (a set's game: Slippi's screen has the pad there)
    L.w = w;
    L.on = true;
    L.closing = L.pressed = L.left = L.have_held = false;
    L.match = v.match_id;
    L.try_from = practice_seconds() + kLinkEnter / 60.0;
    L.opened = false;
    if (!g_practice.on && !g_event_news.on && !g_select.on && !spect_on()) { launcher::notice_open(); L.opened = true; }
    host::log("lobby: the match has not connected (try %d): the window is up, %d of %d players still to reach", v.link_try, reach, w.n);
    return;
  }
  if (L.closing || L.w.who) {
    L.left = !(v.in_room && v.phase == 2 && v.match_id == L.match);
    if (L.w.who == 2 && L.w.who_name.empty() && v.off_serial != L.off_seen) L.w.who_name = v.off_by;
    return;
  }
  if (!v.in_room || v.match_id != L.match || v.phase != 2) {
    if (v.in_room && v.phase != 2) {   // called off
      L.left = true;
      L.w.who = v.off_serial != L.off_seen && v.off_by.empty() ? 1 : 2;
      if (v.off_serial != L.off_seen) L.w.who_name = v.off_by;
      L.w.wq = 0;
      host::log("lobby: the match was called off before it connected");
    } else {
      link_close_now();   // out of the room, or another match already
    }
    return;
  }
  if (v.net == 3) { link_close_now(); return; }   // it failed outright: the select's own way back
  {   // the relay: offered from the third try, asked of the other player, answered
    launcher::LinkWindow& w = L.w;
    w.relay = false;
    for (int port : v.relay_port) w.relay |= port != 0;
    w.can_relay = v.relay_can && v.link_from == 1 && w.try_no >= 3 && !w.relay;
    if (w.relay) w.ask = 0;
    else if (w.ask == 0 && !v.relay_ask.empty() && v.relay_say == 0 && L.decline == 0) { w.ask = 3; w.ask_name = v.relay_ask; }
    else if (w.ask == 2 && !v.relay_no.empty()) { svc::relay_answer(0); w.ask = 0; w.said = 90; w.ask_name = v.relay_no; }
    else if (w.ask == 3 && v.relay_ask.empty()) w.ask = 0;   // they took it back
    else if ((w.ask == 1 || w.ask == 2) && !v.relay_can) { if (w.ask == 2) svc::relay_answer(0); w.ask = 0; }
  }
  if (v.link_try > L.w.try_no) {
    L.w.try_no = v.link_try;
    L.w.pop = 0;
    L.try_from = practice_seconds();
  }
  for (int i = 0; i < L.w.n; ++i) {
    launcher::LinkWindow::Player& p = L.w.p[i];
    const int at = L.port[i];
    const bool reach = at >= 0 && at < (int)v.link.size() && v.link[(size_t)at] == 2;
    if (p.away && !p.ok && p.run <= 0 && !reach) p.run = 0.0001f;   // reached: the beam goes out to them (link_tick)
  }
}

// The view the game gets while the window is up.
void link_hold(mu::MuLobbyView* out) {
  LinkState& L = g_link;
  if (!L.on) return;
  if ((L.w.who || L.closing) && L.have_held) { *out = L.held; return; }
  if (out->net == 2) out->net = 1;
  L.held = *out;
  L.have_held = true;
}

// B on the stage select while the window is up: this player calls the match off. False: not ours (the room's B).
bool link_back() {
  LinkState& L = g_link;
  if (!L.on) return false;
  bool done = true;
  for (int i = 0; i < L.w.n; ++i) if (L.w.p[i].away) done &= L.w.p[i].ok || L.w.p[i].run > 0;
  if (L.w.who || L.closing || done || L.w.open < 9) return true;   // (nothing to do, and not the room's B either)
  if (L.w.ask == 1) { L.w.ask = 0; return true; }                                       // keep trying
  if (L.w.ask == 2) { online::lobby::service::relay_answer(0); L.w.ask = 0; return true; }   // take it back
  if (L.w.ask == 3) { online::lobby::service::relay_answer(2); L.w.ask = 0; L.decline = 180; return true; }   // no
  online::lobby::service::match_off();
  L.pressed = true;
  L.w.who = 1;
  L.w.wq = 0;
  return true;
}

// Once a finished frame (h_frame_overlay): the window's motion, and its picture.
void link_tick() {
  LinkState& L = g_link;
  if (!L.on) return;
  launcher::LinkWindow& w = L.w;
  ++w.q;
  ++w.pop;
  if (w.said > 0) --w.said;
  if (L.decline > 0 && --L.decline == 0) online::lobby::service::relay_answer(0);
  {   // A and X, from any of this PC's controllers (B comes from the stage select itself: link_back)
    host::PadState pads[4];
    host::input_last_pads(pads);
    uint16_t now = 0;
    for (const host::PadState& p : pads) if (p.err == 0) now |= p.button;
    const uint16_t pressed = (uint16_t)(now & ~L.buttons);
    L.buttons = now;
    bool done = w.n > 0;
    for (int i = 0; i < w.n; ++i) if (w.p[i].away) done &= w.p[i].ok || w.p[i].run > 0;
    if (!w.who && !L.closing && !done && w.open >= 9) {
      std::string first;
      for (int i = 0; i < w.n && first.empty(); ++i) if (w.p[i].away && !w.p[i].ok && w.p[i].run <= 0) first = w.p[i].name;
      if (w.ask == 1 && (pressed & 0x0100)) { online::lobby::service::relay_answer(1); w.ask = 2; w.ask_name = first; }
      else if (w.ask == 3 && (pressed & 0x0100)) { online::lobby::service::relay_answer(1); w.ask = 0; }
      else if (w.ask == 0 && w.can_relay && (pressed & 0x0400)) w.ask = 1;
    }
  }
  if (L.closing) {
    if (--w.open <= 0) { link_close_now(); return; }
  } else {
    w.open = std::min(9, w.open + 1);
  }
  const double t = (practice_seconds() - L.try_from) / kLinkTry;
  w.lap = t < 0 ? (float)std::max(-1.0, t * kLinkTry * 60.0 / kLinkEnter) : (float)std::min(1.0, t);
  if (w.who) {
    ++w.wq;
    // Shown for a moment, then back with the room. Refused (the match connected meanwhile): the window goes on.
    if (w.wq >= kLinkWho && L.left) L.closing = true;
    else if (w.wq >= 300 && !L.left) { w.who = 0; L.pressed = false; }
  } else if (!L.closing) {
    bool all = w.n > 0, riding = false;
    for (int i = 0; i < w.n; ++i) {
      launcher::LinkWindow::Player& p = w.p[i];
      if (!p.away) continue;
      if (p.run > 0 && !p.ok && !riding) {   // one at a time
        riding = true;
        p.run += 1.0f / kLinkRide;
        if (p.run >= 1) { p.run = 1; p.ok = true; }
      }
      all &= p.ok;
    }
    if (all && ++w.dq >= kLinkTick) L.closing = true;
  }
  launcher::notice_link(w);
}

int32_t h_lobby_view(MuLobbyView* out) {
  namespace svc = online::lobby::service;
  if (!out) return 0;
  const svc::View v = svc::view();
  link_update(v);
  // The match's connection, here on the game thread where the online layer runs: started when the lobby has
  // the ticket, dropped once the room has left that match (the select, after the results).
  svc::MatchStart m;
  if (svc::take_match(m)) {
    slippi::online::LobbyMatch lm;
    lm.ticket = m.ticket; lm.port = m.port; lm.teams = m.teams;
    lm.character = m.character; lm.costume = m.costume; lm.team = m.team; lm.stage = m.stage; lm.seed = m.seed;
    for (const svc::MatchStart::Guest& g : m.guests) lm.guests.push_back({g.net, g.character, g.costume, g.team});
    if (slippi::online::start_lobby_match(lm)) { g_lobby_net_match = m.match_id; svc::net_alive(true); }
  }
  if (!g_lobby_net_match.empty() && slippi::online::lobby_match_left(v.phase == 2 && v.match_id == g_lobby_net_match,
                                                                     g_lobby_screen.load() == mu::MU_LOBBY_SCREEN_MATCH)) {
    slippi::online::end_lobby_match();
    g_lobby_net_match.clear();
    svc::net_alive(false);
  }
  std::memset(out, 0, sizeof *out);
  for (int8_t& p : out->choose_port) p = -1;
  out->profile_port = -1;
  {   // the room's CPUs, for the select's CPU Type window
    phillip_menu::RoomView room;
    room.on = v.in_room;
    room.set = svc::phillip;
    for (size_t i = 0; i < v.port.size() && i < 4; ++i)
      room.port[i] = {v.port[i].ai, v.port[i].like, v.port[i].ai_may, v.port[i].ai_mine, v.port[i].ai_pct};
    phillip_menu::set_room(room);
  }
  slippi::online::set_net_ports(nullptr);   // the ping display's ports: set again below for a lobby match
  if (!v.in_room) {
    // (the window's goodbye is still up: the game stays on the stage select until it has gone)
    if (g_link.on && (g_link.w.who || g_link.closing) && g_link.have_held) { *out = g_link.held; return 1; }
    return 0;
  }
  out->rev = (uint32_t)v.rev;
  out->event = v.event;
  out->local_port = (int8_t)v.local_port;
  out->hand_port = (int8_t)v.hand_port;
  out->ports = (uint8_t)std::min<int>(v.ports, 6);
  out->phase = (uint8_t)v.phase;
  out->teams = v.teams ? 1 : 0;
  out->playing = v.playing ? 1 : 0;
  out->owner_port = (int8_t)(v.owner_port >= 0 && v.owner_port < 6 ? v.owner_port : -1);
  out->random_stages = 0;
  for (int s : v.rules.random_stages)
    if (s >= 0 && s < 64) out->random_stages |= 1ull << s;
  // The connected match's ports (the user, 2026-12-20: ports 1 and 4 played as 1 and 2). Slippi's netplay numbers the
  // humans 0..n-1: by the ticket's seat order, or in a 1v1 by who decides. Every game knows its own index and port,
  // and the others take the remaining indices in seat order, so every game builds the same map. Only lobby matches.
  // This PC's own is its first human in the match (match_port): a guest when its player sits out or comes later.
  if (v.net == 2 && v.playing && v.match_port >= 0 && v.match_port < 4) {
    std::vector<int> humans = svc::net_ports(v.port);   // every player's port; one past port 4 has no game port to keep: no map
    if (!humans.empty() && *std::max_element(humans.begin(), humans.end()) >= 4) humans.clear();
    const int me = slippi::online::local_player_index();
    const int n = (int)humans.size();
    if (n >= 2 && n <= 4 && me >= 0 && me < n && std::find(humans.begin(), humans.end(), v.match_port) != humans.end()) {
      int map[4] = {-1, -1, -1, -1};
      bool used[4] = {};
      map[me] = v.match_port;
      used[v.match_port] = true;
      size_t h = 0;
      for (int k = 0; k < n; ++k) {
        if (k == me) continue;
        while (h < humans.size() && humans[h] == v.match_port) ++h;
        map[k] = humans[h++];
        used[map[k]] = true;
      }
      int free_port = 0;
      for (int k = n; k < 4; ++k) {
        while (used[free_port]) ++free_port;
        map[k] = free_port;
        used[free_port] = true;
      }
      out->net_map = 1;
      for (int k = 0; k < 4; ++k) out->net_port[k] = (int8_t)map[k];
      const int8_t ports[4] = {(int8_t)map[0], (int8_t)map[1], (int8_t)map[2], (int8_t)map[3]};
      slippi::online::set_net_ports(ports);
    }
  }
  out->can_start = v.blocker.empty() && v.phase == 0 ? 1 : 0;   // the blocker is worked out on the select only
  out->menus = v.menus ? 1 : 0;
  out->net = (uint8_t)v.net;
  out->stage = v.stage;
  out->seed = v.seed;
  for (size_t i = 0; i < v.port.size() && i < 6; ++i) {
    const svc::PortView& p = v.port[i];
    MuLobbyPort& o = out->port[i];
    o.kind = (int8_t)p.kind; o.character = (int8_t)p.character; o.costume = (uint8_t)p.costume;
    o.team = (uint8_t)p.team; o.cpu_level = (uint8_t)p.cpu_level; o.handicap = (uint8_t)p.handicap;
    o.iron_stocks = (uint8_t)std::clamp(p.stocks, 0, 99); o.iron_percent = (uint16_t)std::clamp(p.percent, 0, 999);
    o.mine = p.mine ? 1 : 0; o.busy = (uint8_t)p.busy;
    {   // File sync: a human's game still receiving the room's files (the select's SYNC bar under their tag)
      const int pct = p.kind != 1 ? -1 : svc::sync_percent(p.mine || p.local >= 0 ? std::string() : p.id.empty() ? std::string("?") : online::lobby::machine_of(p.id));
      o.sync = pct < 0 ? 0 : (uint8_t)(1 + std::min(pct, 99));
    }
    std::snprintf(o.name, sizeof o.name, "%s", p.name.c_str());
    std::memset(o.tag, 0, sizeof o.tag);
    std::memcpy(o.tag, p.tag.data(), std::min(p.tag.size(), sizeof o.tag - 1));
    o.ready = p.ready ? 1 : 0;
    std::snprintf(o.practice, sizeof o.practice, "%s", p.practice.c_str());
    std::snprintf(o.adjuster, sizeof o.adjuster, "%s", p.adjuster.c_str());
    o.asked = (uint8_t)p.asked;
    o.asked_character = (int8_t)p.asked_character;
    o.asked_costume = (uint8_t)p.asked_costume;
    std::snprintf(o.asked_name, sizeof o.asked_name, "%s", p.asked_name.c_str());
    o.local = (int8_t)p.local;
    o.color_on = p.color >= 0 && p.color <= 0xFFFFFF ? 1 : 0;
    o.color_r = (uint8_t)(p.color >> 16); o.color_g = (uint8_t)(p.color >> 8); o.color_b = (uint8_t)p.color;
    if (p.local >= 0) {
      const svc::Wear w = svc::wear(p.local);
      o.wear = w.serial;
      o.wear_pick = w.pick ? 1 : 0;
      o.wear_character = (int8_t)(w.character >= 0 && w.character < 26 ? w.character : -1);
      o.wear_costume = (uint8_t)w.costume;
      std::memcpy(o.wear_tag, w.tag.data(), std::min(w.tag.size(), sizeof o.wear_tag - 1));
      if (g_select.profile_ctrl >= 0 && p.controller == g_select.profile_ctrl) out->profile_port = (int8_t)i;
    }
  }
  if (g_select.on) {
    const GuestPorts& g = g_select.guests;
    out->spare = (uint8_t)g.spare;
    for (int k = 0; k < 4; ++k) {
      out->choose_port[k] = (int8_t)g.looks[k];
      std::snprintf(out->choose_name[k], sizeof out->choose_name[k], "%s", g.name[k].c_str());
    }
  }
  out->own_port = (int8_t)v.own_port;
  // Smashketball and Soccer: a Stock match whose stocks are the goals (the rules screen names its row Goals).
  // King of the Hill's are its seconds.
  const bool goals = online::lobby::goals_mode(v.rules.special), hold = online::lobby::hold_mode(v.rules.special);
  out->rule_mode = goals || hold ? 1 : (uint8_t)v.rules.mode;
  out->rule_time = (uint8_t)v.rules.time_minutes;
  out->rule_stocks = (uint8_t)(goals ? v.rules.goals : hold ? v.rules.hold : v.rules.stocks);
  out->rule_handicap = (uint8_t)v.rules.handicap;
  out->rule_damage = (uint8_t)v.rules.damage_ratio_tenths;
  out->rule_stage_sel = (uint8_t)v.rules.stage_select;
  out->may_edit = v.may_edit ? 1 : 0;
  out->is_owner = v.is_owner ? 1 : 0;
  out->room_ports = (uint8_t)v.rules.ports;
  out->room_editors = (uint8_t)v.rules.editors;
  out->room_ports_by = (uint8_t)v.rules.ports_by;
  out->room_set = (uint8_t)v.rules.set;
  out->room_rotation = (uint8_t)v.rules.rotation;
  out->room_rotation_wins = (uint8_t)v.rules.rotation_wins;
  out->room_stage_choice = v.rules.stage_select == 5 ? 1 : 0;   // Strike: Stage Selection's 5
  out->room_first_strike = (uint8_t)v.rules.first_strike;
  out->room_spectators = v.rules.spectators ? 1 : 0;
  out->room_joining = v.rules.joining ? 1 : 0;
  out->rule_special = (uint8_t)v.rules.special;
  out->room_set_ps = v.rules.set_ps_starter ? 1 : 0;
  out->room_runback = (uint8_t)v.rules.runback;
  out->runback_ok = v.runback ? 1 : 0;
  out->skip_results = v.skip_results ? 1 : 0;
  out->pick_port = (int8_t)v.pick_port;
  out->pick_mine = v.pick_mine ? 1 : 0;
  out->forced_stage = (int16_t)v.forced_stage;
  if (v.set_on) {
    out->set_on = 1;
    out->set_seat = (int8_t)v.set_seat;
    out->set_port[0] = (int8_t)v.set_port[0];
    out->set_port[1] = (int8_t)v.set_port[1];
    out->set_wins[0] = (uint8_t)std::min(v.set_wins[0], 255);
    out->set_wins[1] = (uint8_t)std::min(v.set_wins[1], 255);
    out->set_game = (uint16_t)v.set_game;
    out->set_prev = (int8_t)v.set_prev;
    out->set_bans = (uint8_t)v.set_bans;
    out->set_target = (uint8_t)v.set_target;
    out->set_mask[0] = (uint8_t)(v.set_mask[0] & 0xFF);
    out->set_mask[1] = (uint8_t)(v.set_mask[1] & 0xFF);
    out->set_barred = v.set_barred;
    for (int k = 0; k < 5; ++k) out->set_starters[k] = (uint8_t)v.set_starters[k];
    for (int k = 0; k < 6; ++k) out->set_stages[k] = (uint8_t)v.set_stages[k];
    out->set_played = (uint8_t)std::min(v.set_results.size(), sizeof out->set_results);
    for (size_t k = 0; k < out->set_played; ++k) out->set_results[k] = (uint8_t)v.set_results[k];
    out->set_step_count = (uint8_t)std::min<size_t>(v.set_steps.size(), 5);
    for (size_t k = 0; k < out->set_step_count; ++k)
      for (size_t b = 0; b < 5 && b < v.set_steps[k].size(); ++b) out->set_steps[k][b] = (uint8_t)v.set_steps[k][b];
  }
  out->set_end_serial = (uint16_t)(v.set_end_serial & 0xFFFF);
  out->set_end_mask[0] = (uint8_t)(v.set_end_mask[0] & 0xFF);
  out->set_end_mask[1] = (uint8_t)(v.set_end_mask[1] & 0xFF);
  out->set_end_wins[0] = (uint8_t)std::clamp(v.set_end_wins[0], 0, 255);
  out->set_end_wins[1] = (uint8_t)std::clamp(v.set_end_wins[1], 0, 255);
  out->set_end_target = (uint8_t)std::clamp(v.set_end_target, 0, 255);
  out->iron_loser = v.rules.iron_loser ? 1 : 0;
  out->iron_hidden = v.rules.iron_hidden ? 1 : 0;
  out->iron_count = (uint8_t)v.rules.iron_count;
  out->iron_keep_stocks = v.rules.iron_keep_stocks ? 1 : 0;
  out->iron_keep_percent = v.rules.iron_keep_percent ? 1 : 0;
  out->iron_pick = v.rules.iron_pick ? 1 : 0;
  out->iron_picking = v.iron.picking ? 1 : 0;
  out->iron_mine = (uint8_t)(v.iron_mine & 0xFF);
  out->iron_known = (uint8_t)(v.iron_known & 0xFF);
  out->iron_started = v.iron.started ? 1 : 0;
  out->iron_end_how = (uint8_t)v.iron.end_how;
  out->iron_win = (uint8_t)(v.iron.win & 0xFF);
  out->iron_lose = (uint8_t)(v.iron.lose & 0xFF);
  out->iron_forfeit = (uint8_t)(v.iron_forfeit & 0xFF);
  out->iron_serial = (uint16_t)(v.iron.serial & 0xFFFF);
  out->iron_end_serial = (uint16_t)(v.iron.end_serial & 0xFFFF);
  out->iron_end_run = (uint16_t)(v.iron.end_run & 0xFFFF);
  for (size_t i = 0; i < 6; ++i) {
    std::memset(out->iron[i].line, -1, sizeof out->iron[i].line);
    if (i >= v.iron.rows.size() || !v.iron.rows[i].on) continue;
    const online::lobby::IronRow& w = v.iron.rows[i];
    mu::MuIronRow& o = out->iron[i];
    o.on = 1;
    o.out = w.out ? 1 : 0;
    o.quit = w.quit ? 1 : 0;
    o.count = (uint8_t)std::clamp(w.count, 0, MU_IRON_LINE);
    o.at = (uint8_t)std::clamp(w.at, 0, (int)o.count);
    for (size_t k = 0; k < w.line.size() && k < o.count; ++k) o.line[k] = (int8_t)w.line[k];
    out->iron_picked[i] = (uint8_t)std::clamp(w.picked, 0, (int)o.count);
    if (w.done) out->iron_done |= (uint8_t)(1u << i);
    if (w.live()) {
      out->iron_left_stocks[i] = (uint8_t)std::clamp(w.stocks, 0, 99);
      out->iron_left_percent[i] = (uint16_t)std::clamp(w.percent, 0, 999);
    }
  }
  out->set_local_port[0] = (int8_t)v.set_local_port[0];
  out->set_local_port[1] = (int8_t)v.set_local_port[1];
  out->match_port = (int8_t)(v.match_port < 4 ? v.match_port : -1);
  std::snprintf(out->room_name, sizeof out->room_name, "%s", v.room_name.c_str());
  out->strike = v.strike ? 1 : 0;
  out->strike_mine = v.strike_mine ? 1 : 0;
  out->strike_left = (uint8_t)v.strike_left;
  out->strike_port = (int8_t)v.strike_port;
  out->strike_stages = v.strike_stages;
  out->strike_cx = v.strike_cursor ? (int16_t)std::clamp(v.strike_cx, -32767, 32767) : (int16_t)-32768;
  out->strike_cy = v.strike_cursor ? (int16_t)std::clamp(v.strike_cy, -32767, 32767) : (int16_t)-32768;
  std::snprintf(out->blocker, sizeof out->blocker, "%s", v.blocker.c_str());
  std::snprintf(out->match_id, sizeof out->match_id, "%s", v.match_id.c_str());
  // Watching the room's match (lobby_watch.h): its stream's newest game is ready and this player doesn't play it.
  live_pull();
  const bool can_watch = v.phase == 2 && !v.playing && v.rules.spectators;
  // Never into Training by itself (the user, 2026-12-23). On the select, not playing it: the spectate window opens over the
  // select (4; the user, 2026-12-24: as it works in the lobby), and with it open the match starts in it.
  out->watch = can_watch && live_ready() && !skins_wait(v) && !g_practice.asked && !g_practice.lab && !g_spect.asked ? 1 : 0;
  if (out->watch && !g_spect.on && !g_spect_full) out->watch = v.match_id == g_spect_shut ? 0 : 4;
  if (g_spect.on) out->watch = out->watch && g_spect.show.playing() && g_spect.show.tune() >= launcher::spectate::kScan;   // the scan is up: it covers the load
  if (g_spect.closing) out->watch = g_spect.then == SpectRun::Lobby ? 3 : 0;   // B: the select goes back to the lobby's page
  // From the lobby straight to the match: no longer, the select shows.
  if (g_watch_until > 0 && !out->watch && (!can_watch || watch_done(v) || practice_seconds() > g_watch_until)) {
    g_watch_until = 0;
    gx::release_picture();
  }
  link_hold(out);
  return 1;
}
// Solo practice: the match of the player's room, which they don't play, into the window (lobby_practice.h Window).
void practice_live() {
  PracticeRun& p = g_practice;
  live_pull();
  const online::lobby::service::View v = online::lobby::service::view();
  if (launcher::practice_live_lost()) { p.live_match.clear(); p.live_game = 0; p.live_fed = 0; }
  const bool mine = v.phase == 2 && !v.playing && v.rules.spectators && !v.match_id.empty() && g_next_match == v.match_id;
  const bool same = p.live_match == g_next_match && p.live_game == g_next_game && p.live_fed <= g_next_bytes.size();
  if (mine && !same && !g_next_bytes.empty() && !skins_wait(v)) {
    p.live_match = g_next_match;
    p.live_game = g_next_game;
    p.live_fed = 0;
    p.live_seats = match_seats(v);
    launcher::practice_live_reset(g_next_match, g_next_game);
  }
  if (!p.live_match.empty() && p.live_match == g_next_match && p.live_game == g_next_game && p.live_fed < g_next_bytes.size()) {
    launcher::practice_live_feed(g_next_bytes.data() + p.live_fed, g_next_bytes.size() - p.live_fed);
    p.live_fed = g_next_bytes.size();
  }
  p.live = launcher::practice::LiveSees();
  if (!launcher::practice_live_step()) return;
  bool over = false;
  const replay::Summary* s = launcher::practice_live_summary(&over);
  if (!s || (v.phase == 2 && p.live_match != v.match_id)) return;   // (another match has begun: not the old one's picture)
  p.live.ready = true;
  p.live.over = over;
  live_words(*s, p.live_seats, p.live);
}
// ---- the results screen's highlights (MuHostApi::results, docs/results-highlights-2026-12-21.md) ----
std::string utc_text(int64_t when) {   // "2026-11-17T22:20:34Z", as a replay's startAt
  const time_t t = (time_t)when;
  char s[32] = {};
  if (const std::tm* u = std::gmtime(&t)) std::strftime(s, sizeof s, "%Y-%m-%dT%H:%M:%SZ", u);
  return s;
}
mu::MuResults g_results{};   // where this frame's picture goes, while `play`
bool g_results_practise = false;   // the timeline's Practice in Training CE may be pressed (lab_part)
bool practice_there();   // below, with solo practice
// The big window's tabs: what they may open from here, and what they are given.
void results_tabs(const mu::MuResults& io, launcher::HighlightsTabs& t) {
  t.big = io.big != 0;
  const auto on = [&](uint32_t bit) { return (io.held & bit) != 0; };
  launcher::Buttons& b = t.held;
  b.left = on(1 | mu::MU_RESULTS_LEFT); b.right = on(2 | mu::MU_RESULTS_RIGHT);
  b.down = on(4 | mu::MU_RESULTS_DOWN); b.up = on(8 | mu::MU_RESULTS_UP);
  b.z = on(0x10); b.r = on(0x20); b.l = on(0x40); b.a = on(0x100); b.b = on(0x200); b.x = on(0x400);
  b.c_left = on(mu::MU_RESULTS_C_LEFT); b.c_right = on(mu::MU_RESULTS_C_RIGHT);
  b.c_down = on(mu::MU_RESULTS_C_DOWN); b.c_up = on(mu::MU_RESULTS_C_UP);
  if (g_finished_file && g_finished_file->there.load(std::memory_order_acquire)) t.path = g_finished_file->path;
  if (!slippi::online::menu_allowed()) t.manager = "Not during an online match";
  if (io.stay || !t.manager.empty()) t.practice = "Not from this match";
  else if (in_open_room() && !practice_there()) t.practice = "Training CE isn't there";
  t.timeline = io.timeline;
  t.page = io.page;
  const uintptr_t card = (uintptr_t)io.card;
  if (card >= 0x80000000u && card < 0x84000000u && io.card_format < 8) {
    t.card.addr = (uint32_t)(card - 0x80000000u);
    t.card.width = (uint16_t)io.card_width;
    t.card.height = (uint16_t)io.card_height;
    t.card.format = (uint8_t)io.card_format;
  }
}

// Training CE's event menu's television (shim/mu_event_stage.c).
int32_t h_event_clip(mu::MuEventClip* io) {
  if (!io) { launcher::clips_close(); return 0; }
  const source_port::ClipFile* f = g_menu_memory ? source_port::event_clip_file(io->name) : nullptr;
  if (!f) return 0;
  launcher::ClipAsk ask;
  ask.name = f->name;
  ask.file = f->bytes;
  ask.size = f->size;
  ask.frame = io->frame;
  ask.x0 = io->x0; ask.y0 = io->y0; ask.x1 = io->x1; ask.y1 = io->y1;
  ask.bright = io->bright;
  launcher::ClipNow now;
  const int state = launcher::clips_step(ask, now);
  if (state != 2) return state;
  const auto way = [](int8_t v) { return std::max(-1.0f, std::min(1.0f, v / 80.0f)); };   // 80: a stick held all the way
  io->length = now.length;
  io->buttons = now.pad.buttons;
  io->stick[0] = way(now.pad.stick_x);
  io->stick[1] = way(now.pad.stick_y);
  io->c[0] = way(now.pad.sub_x);
  io->c[1] = way(now.pad.sub_y);
  return state;
}

void h_event_clip_draw() { launcher::clips_draw(); }

int32_t h_results(int32_t op, mu::MuResults* io) {
  if (op == mu::MU_RESULTS_CLOSE) {
    launcher::highlights_close();
    g_results = {};
    g_finished_match.reset();
    g_finished_file.reset();
    return 0;
  }
  if (op == mu::MU_RESULTS_OPEN) {
    g_results = {};
    if (!g_finished_match || !g_menu_memory || g_practice.on) return 0;
    launcher::highlights_open([match = g_finished_match] {
      std::vector<uint8_t> s = match->payload_sizes();
      const std::vector<uint8_t>& e = match->events();
      s.insert(s.end(), e.begin(), e.end());
      return s;
    }, g_finished_match->clip_frames(), utc_text(g_finished_match->start_time()));
    return launcher::highlights_state() != 0;
  }
  const int state = launcher::highlights_state();
  launcher::HighlightNow now;
  g_results = {};
  launcher::HighlightsTabs tabs;
  if (io) {
    results_tabs(*io, tabs);
    if (state != 1) io->tab = 0;   // (loading again, after the menu over it: it stays where it was)
    io->flags = 0;
    g_results_practise = tabs.practice.empty();
  }
  if (io && state == 2 && launcher::highlights_step(io->play != 0, now, tabs)) {
    io->tab = tabs.tab;
    io->flags = (tabs.playing ? mu::MU_RESULTS_PLAYING : 0) | (tabs.cut ? mu::MU_RESULTS_CUT : 0) | (tabs.use ? mu::MU_RESULTS_USE : 0) |
                (tabs.zoom == 2 ? mu::MU_RESULTS_CLOSEST : tabs.zoom < 0 ? mu::MU_RESULTS_SIMPLE : 0) | (tabs.back ? mu::MU_RESULTS_BACK : 0) | (tabs.practise ? mu::MU_RESULTS_PRACTISE : 0);
    if (tabs.practise) g_lab_from_results = true;
    if (tabs.open_manager) options_entry::request("replay:" + tabs.path);   // between this frame and the next
    io->by = now.by;
    io->who = now.who;
    io->ko = now.ko;
    io->hits = now.hits;
    io->damage = now.damage;
    io->bright = now.bright;
    g_results = *io;
  }
  g_results_practise = false;
  return state == 2 ? mu::MU_RESULTS_READY : state == 1 ? mu::MU_RESULTS_LOADING : mu::MU_RESULTS_NONE;
}

// MuHostApi::cosmetics: the match's files as they are loaded, for the players' own skins (cosmetics_host.h).
void h_cosmetics(const mu::MuLoadedFile* files, int32_t count) {
  guarded([&] {
    if (!files || count < 1) return;
    auto of = [](const mu::MuLoadedFile& f) {
      cosmetics::match::Loaded l;
      l.name = f.name ? f.name : "";
      l.data = (uint8_t*)f.data;
      l.from_root = f.from_root != 0;
      l.port = f.player; l.kind = f.kind; l.costume = f.costume; l.slot = f.added;
      return l;
    };
    if (files[0].player == -2) cosmetics::match::stage_part(of(files[0]));   // a file the stage reads beside its own
    else if (files[0].player < 0) cosmetics::match::stage(of(files[0]));
    else if (count > 1) cosmetics::match::fighter(of(files[0]), of(files[1]));
  });
}

// MuHostApi::cosmetics_ask: added costumes and the pictures that go with a skin.
int32_t h_cosmetics_ask(mu::MuCosmeticsAsk* a) {
  int32_t out = a && a->op == mu::MU_COSM_BASE ? -1 : 0;
  guarded([&] {
    if (!a) return;
    if (a->op == mu::MU_COSM_BEGIN) { cosmetics_host::begin_match(); return; }
    if (a->op == mu::MU_COSM_TRY) { out = g_css_try.exchange(0); return; }
    if (a->op == mu::MU_COSM_MODEL) {
      out = a->file ? cosmetics_host::model_file(a->port, a->file, (int)a->key, a->costume, a->added, a->picture != 0, a->to, a->room)
                    : cosmetics_host::model_stamp();
      return;
    }
    if (a->op == mu::MU_COSM_STAGE) {
      static std::vector<uint8_t> f;                    // made when its size is asked for, taken with the next call
      if (!a->file) return;
      if (!a->to) { f = cosmetics::match::stage_copy(a->file, cosmetics_host::wearer(-1), cosmetics_host::online()); out = (int32_t)f.size(); return; }
      if (f.size() <= a->room) { std::memcpy(a->to, f.data(), f.size()); out = (int32_t)f.size(); }
      f = {};
      return;
    }
    const int subject = a->character >= 0 ? a->character : a->file ? cosmetics::subject_of(a->file) : -1;
    if (subject < 0 || subject > 26) return;
    const cosmetics::match::Wearer who = a->match ? cosmetics_host::wearer(a->port) : cosmetics_host::select_wearer(a->port);
    switch (a->op) {
      case mu::MU_COSM_SLOTS: out = (int32_t)cosmetics::match::slots(subject, who); break;
      case mu::MU_COSM_BASE: out = cosmetics::match::base_costume(subject, a->added, who); break;
      case mu::MU_COSM_FILE: {
        static std::vector<uint8_t> f;                  // made when its size is asked for, taken with the next call
        if (!a->to) { f = cosmetics::match::costume_copy(subject, a->added, who, cosmetics_host::online()); out = (int32_t)f.size(); break; }
        if (f.size() <= a->room) { std::memcpy(a->to, f.data(), f.size()); out = (int32_t)f.size(); }
        f = {};
        break;
      }
      case mu::MU_COSM_EFFECT: {
        static std::vector<uint8_t> f;                  // as MU_COSM_FILE's
        if (!a->to) { f = cosmetics::match::effect_copy(subject, a->costume, a->added, who); out = (int32_t)f.size(); break; }
        if (f.size() <= a->room) { std::memcpy(a->to, f.data(), f.size()); out = (int32_t)f.size(); }
        f = {};
        break;
      }
      case mu::MU_COSM_PICTURE: {
        const auto p = cosmetics::match::picture(a->picture ? cosmetics::Which::Portrait : cosmetics::Which::Stock, subject, a->costume, a->added, who);
        if (!p || p->texels.size() > a->room) break;
        if (p->key == a->key) { out = 1; break; }
        std::memcpy(a->to, p->texels.data(), p->texels.size());
        a->key = p->key;
        out = 2;
        break;
      }
    }
  });
  return out;
}

// MuHostApi::match_stats: Slippi's statistics of the match the results screen is about.
int32_t h_match_stats(mu::MuMatchStats out[4]) {
  const replay::Stats* all = nullptr;
  const int state = launcher::highlights_stats(all);
  if (!all) return state;
  for (int port = 0; port < 4; ++port) out[port] = {};
  for (const replay::PlayerStats& p : all->players) {
    if (p.port < 0 || p.port > 3) continue;
    mu::MuMatchStats& s = out[p.port];
    s.kills = p.kills;
    s.openings = p.openings;
    s.conversions = p.successful;
    s.damage = p.damage_done;
    s.neutral_wins = p.neutral_wins;
    s.counter_hits = p.counter_hits;
    s.good_trades = p.beneficial_trades;
    s.rolls = p.rolls;
    s.air_dodges = p.air_dodges;
    s.spot_dodges = p.spot_dodges;
    s.wavedashes = p.wavedashes;
    s.wavelands = p.wavelands;
    s.dash_dances = p.dash_dances;
    s.ledge_grabs = p.ledge_grabs;
    s.inputs = (float)p.inputs_per_minute;
    s.digital = (float)p.digital_per_minute;
    s.l_cancels = p.l_cancels;
    s.l_cancels_missed = p.l_cancel_misses;
  }
  return 1;
}

void select_step();   // below, with the lobby's requests

// MuHostApi::frame_overlay: each finished frame, before its display copy: the windows over the game. The results screen: the highlights' picture.
void h_frame_overlay() {
  if (g_spect.asked) spect_begin();
  if (spect_on()) {
    if (g_spect.on) spect_step(false);
    else if (practice_seconds() > g_spect.closed_at + 8.0) { host::log("spectate: nothing followed it"); spect_off(); gx::release_picture(); }
    return;
  }
  launcher::clips_tick();   // (the event menu draws them itself: h_event_clip_draw)
  if (g_results.play) launcher::highlights_draw(g_results.x0, g_results.y0, g_results.x1, g_results.y1, g_results.alpha);
  if (g_practice.on) {
    practice_live();
    launcher::notice_draw(g_practice.caller.window(), g_practice.caller.hold(), g_practice.buttons, &g_practice.room, g_practice.steps);
    g_practice.steps = 0;
  }
  if (g_event_news.on) launcher::notice_draw(g_event_news.news.window(), 0, 0);
  if (g_event_news.on && g_event_news.sync > 0) launcher::notice_sync(g_event_news.sync, g_event_news.sync_t);
  link_tick();
  select_step();
}

// ---- solo practice from a lobby (docs/solo-practice-2026-12-21.md) ----
double practice_seconds() {
  return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
std::string practice_name(int page, int place) {
  const int i = place < 0 ? -1 : launcher::practice::event_at(page, place);
  return i < 0 ? std::string("Training CE") : std::string(launcher::practice::event(i).name);
}
// The lobby's screen (and h_practice, for a room's select): what is saved, as what the game opens.
std::string practice_ask(const launcher::practice::Settings& s, int controller, const launcher::LobbyProfile* mine) {
  namespace pr = launcher::practice;
  const pr::Event* e = s.event >= 0 && s.event < pr::kEvents ? &pr::event(s.event) : nullptr;
  mu::MuPractice g{};
  g.page = e ? e->page : 1;
  g.event = e ? pr::event_place(s.event) : -1;
  g.character = mine && pr::can_play(e, mine->character) ? mine->character : -1;
  g.costume = g.character >= 0 ? mine->costume : 0;
  const pr::Rival r = pr::rival(s, e);
  g.opponent = r.kind == pr::Rival::Nobody || (e && e->opponent >= 0) ? -2 : r.kind == pr::Rival::Known ? r.character : -1;
  g.opponent_costume = g.opponent >= 0 ? r.costume : 0;
  g.port = std::clamp(controller, 0, 3);
  g_practice.go = g;
  g_practice.controller = g.port;
  g_practice.buttons = s.buttons;
  g_practice.asked = true;
  return "";
}
// The last opponent in a lobby match (Settings > Opponent: Last fought), as the match ends.
void practice_last_fought() {
  const online::lobby::service::View v = online::lobby::service::view();
  if (v.phase != 2 || !v.playing || v.match_port < 0 || v.match_port >= (int)v.port.size()) return;
  const int team = v.port[(size_t)v.match_port].team;
  for (const online::lobby::service::PortView& p : v.port) {
    if (p.kind != (int)online::lobby::SeatKind::Human || p.local >= 0 || p.character < 0 || (v.teams && p.team == team)) continue;
    launcher::practice::Settings s = launcher::practice_settings();
    if (s.last.character == p.character && s.last.costume == p.costume && s.last.name == p.name) return;
    s.last = {p.character, p.costume, p.name};
    launcher::practice_save(s);
    return;
  }
}
void select_end();
bool practice_there() { return g_menu_rows && g_menu_memory && !g_tce_files.empty(); }

#include "spectate_window.inc"

int32_t h_practice(int32_t op, mu::MuPractice* io) {
  namespace svc = online::lobby::service;
  PracticeRun& p = g_practice;
  if (!io) return 0;
  if (op == mu::MU_PRACTICE_SPECTATES) return spectates(svc::view(), svc::screen()) ? 1 : 0;
  if (op == mu::MU_PRACTICE_GO) {
    if (p.lab) {   // a part of the match just played (the results screen's Practice in Training CE)
      const svc::View v = svc::view();
      const double now = practice_seconds();
      if (!v.in_room || now > p.lab_until) { lab_give_up(v.in_room ? "the room has gone on" : "the room is gone"); return 0; }
      if (!may_practise_in_room(v)) return 0;   // (the room hasn't heard yet that they are back from the match)
      host::PadState pads[4]{};
      host::input_last_pads(pads);
      p.go = mu::MuPractice{};
      p.go.page = 1;                 // the Training Lab; its fighters are the part's (mu_practice_go)
      p.go.character = p.go.opponent = -1;
      p.go.port = p.controller = std::max(0, lobby_main_controller(pads));
      p.buttons = launcher::practice_settings().buttons;
      p.lab = false;
      p.asked = p.part = true;
    }
    if (!p.asked && (spect_on() || g_spect.asked)) { p.combo_ready = false; return 0; }   // the window has the buttons, and asks by itself
    if (!p.asked) {   // a room's select: the player who waits there presses the practice buttons
      if (g_lobby_screen.load() != 1 || !practice_there()) { p.combo_ready = false; return 0; }
      if (!p.combo_ready) {
        p.combo_ready = true;
        p.combo = {};
        p.buttons = launcher::practice_settings().buttons;
        host::PadState pads[4]{};
        host::input_last_pads(pads);
        p.controller = std::max(0, lobby_main_controller(pads));
        return 0;
      }
      if (!p.combo.step(p.held, p.buttons) || !may_practise_in_room(svc::view())) return 0;
      launcher::LobbyProfile mine;
      const bool have = launcher::practice_profile(p.controller, mine);
      practice_ask(launcher::practice_settings(), p.controller, have ? &mine : nullptr);
    }
    p.asked = p.combo_ready = false;
    if (svc::menu_status().state != svc::MenuState::Open) return 0;
    if (g_spect.closing) spect_off();   // asked from the spectate window
    *io = p.go;
    p.on = true;
    p.caller.reset();
    p.last = practice_seconds();
    p.owed = 0;
    p.released = false;
    p.live_match.clear();
    p.live_game = 0;
    p.live_fed = 0;
    p.live = launcher::practice::LiveSees();
    p.keys.reset();
    p.ready = ReadyUp();
    p.room = launcher::spectate::Room();
    p.steps = p.busy = 0;
    p.page = p.go.page;
    p.event = p.go.event;
    gx::hold_picture(240, false);   // what is on screen (the lobby's page faded out) stays until Training CE's first frame
    launcher::notice_open(svc::view().in_room);
    svc::practising(practice_name(p.page, p.event));
    p.sit_out = SitOut();
    const std::vector<int> leaves = practice_leaves(svc::view());   // on a port with others there: they sit out for it
    for (int port : leaves) svc::seat(port, "leave", 0);
    if (!leaves.empty()) p.sit_out.begin(p.last);
    const svc::View at = svc::view();
    const bool ready = at.local_port >= 0 && at.local_port < (int)at.port.size() && at.port[(size_t)at.local_port].ready;
    host::log("practice: to %s%s%s", practice_name(p.page, p.event).c_str(), leaves.empty() ? "" : ", sitting out", ready ? ", still ready" : "");
    return 1;
  }
  if (op == mu::MU_PRACTICE_HINT) {   // the room's select: what its message box says of practising
    if (p.on || g_lobby_screen.load() != 1) return 0;
    const svc::View v = svc::view();
    io->port = !g_spect_full && may_spectate(v) ? 1 : 0;   // Y opens the spectate window
    if (!practice_there() || !p.combo_ready || !may_practise_in_room(v)) return io->port;
    const svc::Screen s = svc::screen();
    io->page = spectates(v, s) ? -1 : lobby_sees(v, s).line;
    char name[16] = {};
    std::snprintf(name, sizeof name, "%s", launcher::practice::buttons_name(p.buttons).c_str());
    int32_t w[4];
    std::memcpy(w, name, sizeof w);
    io->character = w[0]; io->costume = w[1]; io->opponent = w[2]; io->opponent_costume = w[3];
    return 1;
  }
  if (!p.on) return 0;
  if (op == mu::MU_PRACTICE_ROOM) return (int32_t)(p.caller.window().room() * 256.0f + 0.5f);
  if (op == mu::MU_PRACTICE_POLL) {
    if (g_lab_playing) { p.last = practice_seconds(); return 0; }   // a part's replay on its way to it, a second or two: nothing leaves it
    if (!p.released && !p.part) { p.released = true; p.last = practice_seconds(); gx::release_picture(); }
    if (io->event != p.event || (io->event >= 0 && io->page != p.page)) {
      p.page = io->page;
      p.event = io->event;
      svc::practising(practice_name(p.page, p.event));
    }
    // Real time, whatever the game does (paused, a frame at a time); not while the launcher is open over it.
    const double now = practice_seconds();
    // The room's buttons, each frame of the game.
    const bool in_match = (io->port & mu::MU_PRACTICE_IN_MATCH) != 0;
    if (!in_match) p.keys.reset();
    else {
      using Keys = launcher::practice::RoomKeys;
      const int busy = (io->port & mu::MU_PRACTICE_MENU ? Keys::Menu : 0) | (io->port & mu::MU_PRACTICE_EDITOR ? Keys::Editor : 0) |
                       (io->port & mu::MU_PRACTICE_STILL ? Keys::Still : 0) | (p.c_stick ? Keys::Camera : 0);
      if ((busy & Keys::Menu) && !(p.busy & Keys::Menu) && p.caller.window().big) p.caller.bigger();   // TM-CE's menu opened under it
      p.busy = busy;
      uint16_t own[3] = {p.buttons, 0, 0};
      launcher::practice_taken(own + 1);
      const Keys::Press press = p.keys.step(p.held, busy, own, 3);
      if (press == Keys::Zoom) p.caller.bigger();
      else if (press != Keys::None) {
        const svc::View v = svc::view();
        if (v.in_room) {
          const ReadyUp::Do say = p.ready.press(v, svc::screen(), press == Keys::Ready, now);
          if (say == ReadyUp::NotReady) svc::set_ready(false);
          if (p.ready.on) p.caller.answered();
          if (say == ReadyUp::Say) p.caller.say(p.ready.line, p.ready.news);
          host::log("practice: %s asked for in the room", press == Keys::Ready ? "ready" : "not ready");
        }
      }
    }
    p.owed = std::min(p.owed + (now - p.last) * 60.0, 6.0);
    p.last = now;
    if (p.owed < 1.0) return 0;
    const svc::View room = svc::view();
    const svc::Screen screen = svc::screen();
    launcher::practice::LobbySees sees = lobby_sees(room, screen);
    switch (p.ready.step(room, now)) {
      case ReadyUp::Take: svc::seat(p.ready.port, "take", 0); break;
      case ReadyUp::Ready: svc::set_ready(true); break;
      case ReadyUp::Say: p.caller.say(p.ready.line, p.ready.news); break;
      default: break;
    }
    if (p.sit_out.waits(room, now) || p.ready.quiet()) sees.playing = false;
    sees.keys = in_match && room.in_room;
    sees.select = sees.keys && room.event < 0;
    if (sees.select) {
      const bool over = p.live.ready && p.live.over;
      p.room = spectate_room(room, screen, over, over ? p.live.won : "");
    }
    const bool held = (p.held & p.buttons) == p.buttons;
    for (; p.owed >= 1.0; p.owed -= 1.0) {
      ++p.steps;
      const launcher::practice::Caller::Go go = p.caller.step(sees, held, p.live, (io->port & mu::MU_PRACTICE_UNDER) != 0);
      p.room.note = p.caller.window().said > 0 ? p.caller.window().say : "";
      if (go == launcher::practice::Caller::Stay) continue;
      host::log("practice: called back to %s", go == launcher::practice::Caller::Room ? "the room" : "the lobby");
      return go == launcher::practice::Caller::Room ? 2 : 1;
    }
    return 0;
  }
  if (op == mu::MU_PRACTICE_OVER) {
    const int to = io->scene ? io->scene : p.caller.leaving() == launcher::practice::Caller::Room ? 2 : 1;
    p.on = false;
    if (to == 1) g_spect.again = false;   // (else the spectate window opens again)
    // A game that ended in the window has been watched: the select doesn't leave for it again.
    if (p.live.over) { g_done_match = p.live_match; g_done_game = p.live_game; }
    svc::practising("");
    if (to == 1 && svc::view().in_room) svc::leave_room();   // an invitation answered from a room: the lobby's page is outside it
    p.to_match = to == 2 && svc::view().in_room && svc::view().playing;   // ready, and the room has started: the select isn't seen
    gx::hold_picture(240, false);   // until the lobby's page or the room's select draws
    launcher::notice_close();
    host::log("practice: over, to %s", to == 2 ? "the room" : "the lobby");
    return to;
  }
  return 0;
}

// ---- a lobby's players in a Training CE event (docs/training-ce-multiplayer-2026-12-22.md, "Online") ----
// The rows of its invite window: this player's group (when others are in it), then the lobby's players, those in no room
// first. Kept from LIST to ASK, so that the row asked is the one shown.
struct EventRow { std::string id, name, place; int character = -1, costume = 0, color = -1, state = 0; std::vector<std::string> ids; };
std::vector<EventRow> g_event_rows;

std::string event_place(const online::lobby::service::ScreenPlayer& p, const online::lobby::service::Screen& s) {
  using online::lobby::Status;
  if (!p.practice.empty()) return p.practice;
  for (const online::lobby::service::ScreenRoom& r : s.rooms)
    if (r.id == p.room) return p.playing ? "Playing in " + r.name : r.name;
  return p.status == (int)Status::Away ? "Away" : "In the lobby";
}

void event_rows(const online::lobby::service::View& v, const online::lobby::service::Screen& s, int code) {
  const bool made = v.in_room && v.event == code;
  std::string group;
  for (const online::lobby::service::ScreenPlayer& p : s.players) if (p.me) group = p.group;
  std::vector<EventRow> rows, busy;
  EventRow all;
  all.name = "Your group";
  for (const online::lobby::service::ScreenPlayer& p : s.players) {
    if (p.me || p.guest) continue;   // (a guest comes with their host)
    EventRow r;
    r.id = p.id;
    r.name = p.name;
    r.character = p.character;
    r.costume = p.costume;
    r.place = event_place(p, s);
    if (made && p.room == v.room) { r.state = 2; r.place = "Here"; }
    for (const online::lobby::service::PortView& q : v.port) if (made && q.asked == 1 && q.asked_id == p.id) { r.state = 1; r.place = "Invited"; }
    if (r.state == 0 && !group.empty() && p.group == group) all.ids.push_back(p.id);
    (p.room < 0 || r.state ? rows : busy).push_back(std::move(r));
  }
  rows.insert(rows.end(), busy.begin(), busy.end());
  const online::lobby::EventKind* kind = online::lobby::event_kind(code);
  if (all.ids.size() > 1 && (code < 0 ? v.rules.ports : kind ? kind->ports : 0) > 2) {   // (with one free port there is no room for a group)
    all.place = std::to_string(all.ids.size()) + " players";
    rows.insert(rows.begin(), std::move(all));
  }
  g_event_rows = std::move(rows);
}

// How the room's Stadium contest goes, for the lobby to tell those who watch (lobby_service.h Contest).
void h_contest_news(const mu::MuContestNews* n) {
  online::lobby::service::Contest c;
  if (n) {
    const auto text = [](const char* s, size_t most) { return std::string(s, strnlen(s, most)); };
    c.on = true;
    c.state = n->state; c.who = n->who; c.round = n->round; c.rounds = n->rounds; c.tries = n->tries; c.vote = n->vote != 0;
    c.event = text(n->event, sizeof n->event - 1);
    for (int i = 0; i < 4; ++i) {
      c.row[i].character = n->character[i]; c.row[i].costume = n->costume[i]; c.row[i].points = n->points[i];
      c.row[i].score = text(n->score[i], sizeof n->score[i] - 1);
    }
  }
  online::lobby::service::tell_contest(c);
}

int32_t h_event_room(int32_t op, mu::MuEventRoom* io) {
  namespace svc = online::lobby::service;
  if (!io) return 0;
  EventNews& n = g_event_news;
  if (op == mu::MU_EVENT_ROOM_OVER) {
    if (n.on) launcher::notice_close();
    n = EventNews();
    return 0;
  }
  if (svc::menu_status().state != svc::MenuState::Open) return 0;
  const int code = io->page < 0 ? -1 : online::lobby::event_code(io->page, io->event);   // (page -1: VS mode's room)
  switch (op) {
  case mu::MU_EVENT_ROOM_OPEN: {
    if (code < 0 ? !svc::view().in_room || svc::view().event >= 0 : !online::lobby::event_kind(code)) return 0;
    io->row = 0;
    for (const svc::ScreenPlayer& p : svc::screen().players) if (!p.me && !p.guest) ++io->row;
    return 1;
  }
  case mu::MU_EVENT_ROOM_LIST: {
    const svc::View v = svc::view();
    event_rows(v, svc::screen(), code);
    std::snprintf(io->name, sizeof io->name, "%s", v.in_room && v.event != code ? v.room_name.c_str() : "");
    return (int32_t)g_event_rows.size();
  }
  case mu::MU_EVENT_ROOM_ROW: {
    if (io->row < 0 || io->row >= (int)g_event_rows.size()) return 0;
    const EventRow& r = g_event_rows[(size_t)io->row];
    std::snprintf(io->name, sizeof io->name, "%s", r.name.c_str());
    std::snprintf(io->place, sizeof io->place, "%s", r.place.c_str());
    io->character = r.character; io->costume = r.costume; io->color = r.color; io->state = r.state;
    return 1;
  }
  case mu::MU_EVENT_ROOM_ASK: {
    if (io->row < 0 || io->row >= (int)g_event_rows.size() || io->port < 0 || io->port > 3) return 0;
    const EventRow& r = g_event_rows[(size_t)io->row];
    if (r.state) return 0;
    std::vector<svc::EventAsk> asks;
    if (r.ids.empty()) asks.push_back({r.id, io->port});
    else {   // the group: one on this port, the others on the other free ones
      int port = io->port;
      uint32_t left = io->ports & ~(1u << io->port);
      for (const std::string& id : r.ids) {
        if (port < 0) break;
        asks.push_back({id, port});
        port = -1;
        for (int k = 0; k < 4 && port < 0; ++k) if (left & (1u << k)) { port = k; left &= ~(1u << k); }
      }
    }
    const svc::View v = svc::view();
    if (v.in_room && v.event == code) {
      for (const svc::EventAsk& a : asks) svc::ask(a.to, a.port);
      return 1;
    }
    if (code < 0) return 0;
    std::vector<svc::EventCpu> cpus;
    for (int k = 0; k < 4; ++k)
      if (io->cpu_level[k] > 0) cpus.push_back({k, io->cpu_level[k], io->cpu_character[k] >= 0 ? io->cpu_character[k] : online::lobby::kNone, io->cpu_costume[k]});
    if (!svc::event_room(code, io->opener, cpus, asks)) return 0;
    // Whoever opened the event plays the lobby from here, with the controller they opened it with (a guest's stays theirs).
    bool guests = false;
    for (int k = 2; k <= online::lobby::kGuestsMax + 1; ++k) guests = guests || svc::guest_controller(k) == io->opener;
    if (!guests) svc::set_driver(io->opener);
    if (g_practice.on) {   // not practising alone any more: the select they are on becomes the room's
      g_practice.on = false;
      launcher::notice_close();
    }
    host::log("event room: %s, %d asked", online::lobby::event_kind(code)->name, (int)asks.size());
    return 1;
  }
  case mu::MU_EVENT_ROOM_UNASK: svc::unask(io->port); return 1;
  case mu::MU_EVENT_ROOM_NEWS: n.news.tell(io->name, io->place); return 1;
  case mu::MU_EVENT_ROOM_PLAY: {
    const double now = practice_seconds();
    if (!n.on) {
      n = EventNews();
      n.on = true;
      n.last = now;
      launcher::notice_open();
    }
    n.owed = std::min(n.owed + (now - n.last) * 60.0, 6.0);
    n.last = now;
    if (n.owed < 1.0) return 0;
    // Someone came to the select meanwhile: they wait there for the event to end.
    const svc::View v = svc::view();
    std::vector<std::string> here;
    for (const svc::RoomSeat& p : v.seats) {
      here.push_back(p.id);
      if (n.seen && std::find(n.here.begin(), n.here.end(), p.id) == n.here.end())
        n.news.tell(p.name, "is waiting\nto join.", p.character, p.costume);
    }
    n.here = std::move(here);
    n.seen = true;
    for (; n.owed >= 1.0; n.owed -= 1.0) {
      n.news.step();
      // The players on other PCs can't move yet: Syncing, in READY/GO's place, shut as the pads start.
      if (io->state) { n.sync = std::min(9, n.sync + 1); ++n.sync_t; }
      else if (n.sync > 0 && --n.sync == 0) n.sync_t = 0;
    }
    return 0;
  }
  default: return 0;
  }
}

void h_lobby_request(const MuLobbyRequest* r) {
  namespace svc = online::lobby::service;
  if (!r) return;
  switch (r->kind) {
  case MU_LOBBY_PICK: svc::pick(r->port, r->a, r->b, r->c, r->d); break;
  case MU_LOBBY_SEAT: {
    static const char* const actions[] = {"take", "leave", "close", "cpu", "tab", "standby"};
    if (r->a == mu::MU_LOBBY_SEAT_GUEST_OUT) {   // the guest on that port: their controller is free again
      const auto v = svc::view();
      if (r->port >= 0 && r->port < (int)v.port.size() && v.port[r->port].local >= 2 && v.port[r->port].controller >= 0)
        svc::remove_guest(v.port[r->port].controller);
    } else if (r->a >= 0 && r->a < 6) svc::seat(r->port, actions[r->a], r->b);
    break;
  }
  case MU_LOBBY_START: svc::set_ready(r->a != 0, r->port >= 0 && r->port < 6 ? r->port : -1); break;
  case MU_LOBBY_STAGE: svc::stage(r->a); break;
  case mu::MU_LOBBY_STRIKE: svc::strike(r->a); break;
  case mu::MU_LOBBY_STRIKE_CURSOR: svc::strike_cursor(r->a, r->b); break;
  case MU_LOBBY_TEAMS: svc::teams(r->a != 0); break;
  case MU_LOBBY_MATCH_END:
    practice_last_fought();
    svc::match_end(svc::view().match_id, (unsigned)r->a & 0x3Fu, ((unsigned)r->a & 0x100u) != 0,
                   ((unsigned)r->a & 0x200u) != 0 ? (int)r->b : -1, (unsigned)r->c & 0x3Fu);
    break;
  case mu::MU_LOBBY_STATUS:
    if (r->a == online::lobby::kBusyProfile) { svc::game_status(online::lobby::Status::Profile, r->b >= 1 && r->b <= online::lobby::kPortsMax ? r->b - 1 : -1); break; }
    if (r->a >= 0 && r->a <= (int)online::lobby::Status::Phillip) svc::game_status((online::lobby::Status)r->a, r->b >= 1 && r->b <= online::lobby::kPortsMax ? r->b - 1 : -1);
    break;
  case mu::MU_LOBBY_ROOM_RULES: {
    svc::RoomRows w;
    const unsigned a = (unsigned)r->a;
    w.ports = (int)(a & 15); w.editors = (int)(a >> 4 & 1); w.ports_by = (int)(a >> 5 & 1); w.set = (int)(a >> 8 & 15);
    w.rotation = (int)(a >> 12 & 15); w.rotation_wins = (int)(a >> 16 & 15); w.stage_choice = (int)(a >> 20 & 15);
    w.first_strike = (int)(a >> 24 & 15); w.spectators = (a >> 28 & 1) != 0; w.joining = (a >> 29 & 1) != 0;
    w.set_ps = (a >> 30 & 1) != 0;
    w.runback = r->b;
    svc::room_rules(w);
    break;
  }
  case mu::MU_LOBBY_GAME_MODE:
    if (r->c) svc::ironman(r->a, r->b != 0, (r->c & 1) != 0, (r->c & 2) != 0, (r->c >> 8) & 0xFF, (r->c & 4) != 0, (r->c & 8) != 0, (r->c & 16) != 0);
    else svc::game_mode(r->a, r->b != 0);
    break;
  case mu::MU_LOBBY_FORFEIT: svc::forfeit(r->port); break;
  case mu::MU_LOBBY_IRON_PICK: svc::iron_pick(r->port, r->a, r->b); break;
  case mu::MU_LOBBY_KEPT: svc::match_kept(r->port, r->a, r->b); break;
  case mu::MU_LOBBY_NAME_TAG: {
    char b[17] = {};
    const int32_t w[4] = {r->a, r->b, r->c, r->d};
    for (int k = 0; k < 16; ++k) b[k] = (char)(((uint32_t)w[k / 4] >> ((k % 4) * 8)) & 0xFF);
    svc::name_tag(r->port, std::string(b));
    break;
  }
  case mu::MU_LOBBY_PLAYER: svc::port_action(r->port, r->a); break;
  case mu::MU_LOBBY_STAGE_BACK:
    if (!link_back()) svc::stage_back();
    break;
  case mu::MU_LOBBY_SET_STEP: {
    std::vector<int> stages;
    const unsigned b = (unsigned)r->b;
    for (unsigned k = 0; k < (b >> 16 & 3) && k < 2; ++k) stages.push_back((int)(b >> (8 * k) & 0xFF));
    svc::set_step(r->a, stages, r->port);
    break;
  }
  case mu::MU_LOBBY_AGAIN: slippi::online::lobby_again(r->a != 0); break;
  case mu::MU_LOBBY_SKIP_RESULTS: svc::skip_results(r->a != 0); break;
  case mu::MU_LOBBY_WATCH:
    if (r->a == 4) {   // the select, with nothing open over it: the spectate window (b 1: Y was pressed)
      const svc::View v = svc::view();
      if (spect_on() || g_spect.asked || g_spect_full || g_practice.on || g_practice.asked || g_practice.lab || g_link.on) break;
      if (r->b != 0) {
        if (!may_spectate(v)) break;
        g_spect_shut.clear();
        if (v.phase == 2 && g_done_match == v.match_id && g_next_match == g_done_match && g_next_game == g_done_game) live_again();
        launcher::spectate_sound(launcher::kSoundSelect);
      } else if (!(v.phase == 2 && !v.playing && v.rules.spectators && live_ready())) break;
      g_spect.asked = g_spect.select = true;
      break;
    }
    live_arm();
    break;
  case mu::MU_LOBBY_RULES:
    svc::vs_rules(r->a & 0xFF, r->b, r->c, (r->a >> 8) & 0xFF, r->d, (r->a >> 16) & 0xFF);
    break;
  case mu::MU_LOBBY_RANDOM_STAGES: {
    const uint64_t bits = (uint64_t)(uint32_t)r->a | ((uint64_t)(uint32_t)r->b << 32);
    std::vector<int> list;
    for (int s = 0; s < 64; ++s)
      if (bits & (1ull << s)) list.push_back(s);
    svc::random_stages(list);
    break;
  }
  default: break;
  }
}
// ---- the room's select: guests, the queue's notice, the profile window (docs/lobby-ports-2026-12-23.md) ----
void select_names() {   // each controller's last profile, unless another controller here plays as it
  for (int k = 0; k < 4; ++k) {
    launcher::LobbyProfile p;
    g_select.profile[k] = launcher::practice_profile(k, p) ? p.name : std::string();
  }
}
bool select_name_free(int k) {   // nobody of this PC goes by controller k's profile now
  if (g_select.profile[k].empty()) return false;
  host::PadState pads[4]{};
  host::input_last_pads(pads);
  const int main = lobby_main_controller(pads);
  for (int o = 0; o < 4; ++o) {
    if (o == k) continue;
    bool plays = o == main || g_select.guests.looks[o] >= 0;
    for (int n = 2; n <= online::lobby::kGuestsMax + 1; ++n) plays |= online::lobby::service::guest_controller(n) == o;
    if (plays && g_select.profile[o] == g_select.profile[k]) return false;
  }
  return true;
}
void select_begin() {
  if (g_practice.on || g_event_news.on || g_link.on || spect_on() || g_spect.asked) return;
  launcher::select_open();   // its pictures, while the lobby's page still covers the screen
  g_select.on = true;
  if (!g_select.guests.said.empty()) g_select.invites = InviteNews();   // left before they were read: again
  g_select.guests = GuestPorts();
  g_select.notice = QueueNotice();
  g_select.profile_ctrl = -1;
  g_select.mute = 0;
  select_names();
}
void select_end() {
  if (!g_select.on) return;
  g_select.on = false;
  g_select.profile_ctrl = -1;
  g_select.mute = 0;
  launcher::profile_close();
  if (g_link.on) g_link.opened = true;   // the window over the stage select has the pictures now
  else if (!g_practice.on && !g_event_news.on && !spect_on()) launcher::notice_close();
}
// Once a finished frame.
void select_step() {
  namespace svc = online::lobby::service;
  if (g_practice.on || g_practice.lab || g_event_news.on || spect_on()) return;
  if (g_practice.to_match) {   // the select only passes to the stage select; the room has turned back: here after all
    const svc::View v = svc::view();
    if (g_lobby_screen.load() != 1 || (v.in_room && v.playing)) return;
    g_practice.to_match = false;
    gx::release_picture();
  }
  if (!g_select.on && g_lobby_screen.load() == 1) select_begin();   // (it was left for something over it)
  if (!g_select.on) return;
  launcher::select_keep();
  SelectRun& r = g_select;
  host::PadState pads[4]{};
  host::input_last_pads(pads);
  const svc::View v = svc::view();
  if (r.profile_ctrl >= 0 && (!v.in_room || !launcher::profile_step())) {   // closed
    launcher::profile_close();
    r.profile_ctrl = -1;
    select_names();
  }
  GuestPorts::Sees s;
  s.on = v.in_room && g_lobby_screen.load() == 1 && !g_link.on;
  s.main = lobby_main_controller(pads);
  bool any = false;
  for (int k = 0; k < 4; ++k) {
    s.plugged[k] = pads[k].err == 0;
    uint16_t held = (uint16_t)(pads[k].button & (GuestPorts::kLeft | GuestPorts::kRight | GuestPorts::kA | GuestPorts::kB | GuestPorts::kStart));
    if (pads[k].stick_x < -44) held |= GuestPorts::kLeft;
    if (pads[k].stick_x > 44) held |= GuestPorts::kRight;
    s.held[k] = held;
    any |= s.plugged[k] && k != s.main;
  }
  for (int n = 2; n <= online::lobby::kGuestsMax + 1; ++n)
    if (const int c = svc::guest_controller(n); c >= 0 && c < 4) { s.guest[c] = n; any = true; }
  if (any) {
    for (size_t p = 0; p < v.port.size() && p < 4; ++p) {
      const svc::PortView& q = v.port[p];
      s.free[p] = (int)p < v.ports && q.kind == 0 && q.asked != 1;
      if (q.local >= 2 && q.controller >= 0 && q.controller < 4) s.port[q.controller] = (int)p;
    }
    const svc::Screen scr = svc::screen();
    std::string me;
    for (const svc::ScreenPlayer& p : scr.players) if (p.me) me = p.id;
    for (const svc::ScreenPlayer& p : scr.players) {
      if (p.room == v.room && p.line > 0) ++s.waiting;
      for (int c = 0; c < 4; ++c) if (s.guest[c] && p.id == online::lobby::guest_id(me, s.guest[c])) { s.name[c] = p.name; s.line[c] = p.line; }
    }
    s.members = (int)std::max<size_t>(1, scr.group.size());
    for (int c = 0; c < 4; ++c) if (!s.guest[c] && c != s.main && select_name_free(c)) s.name[c] = r.profile[c];
  }
  for (const GuestPorts::Act& a : r.guests.step(s)) {
    using Act = GuestPorts::Act;
    switch (a.kind) {
    case Act::Add: {
      svc::Card c;
      launcher::LobbyProfile p;
      if (r.profile[a.controller] == a.name && launcher::practice_profile(a.controller, p)) c = launcher::profile_card(p);
      c.name = a.name;
      if (!svc::add_guest(a.controller, c, a.port)) host::log("lobby select: no guest for controller %d", a.controller + 1);
      else host::log("lobby select: a guest on controller %d, %s", a.controller + 1, a.port < 0 ? "in the line" : ("port " + std::to_string(a.port + 1)).c_str());
      launcher::spectate_sound(1);
      break;
    }
    case Act::Remove: svc::remove_guest(a.controller); launcher::spectate_sound(2); break;
    case Act::Full: launcher::spectate_sound(3); break;
    case Act::Choose: launcher::spectate_sound(1); break;
    case Act::Move: launcher::spectate_sound(0); break;
    case Act::Back: launcher::spectate_sound(2); break;
    }
  }
  static int invites_in = 0;
  if (--invites_in <= 0) {   // four times a second
    invites_in = 15;
    std::vector<InviteNews::One> now;
    for (const svc::GroupInvite& i : svc::screen().invites) now.push_back({i.from, i.name, i.event});
    for (const GuestPorts::Said& a : r.invites.step(now)) { r.guests.notify(a.a, a.b); launcher::spectate_sound(1); }
  }
  uint8_t mute = 0;
  for (int k = 0; k < 4; ++k) {
    const bool was = (r.mute.load(std::memory_order_relaxed) >> k) & 1;
    if (k == r.profile_ctrl || r.guests.quiet(k) || (was && pads[k].err == 0 && (pads[k].button & 0x1F70))) mute |= (uint8_t)(1u << k);
  }
  r.mute.store(mute, std::memory_order_relaxed);
  std::string a, b;
  int open = 0;
  if (!r.guests.said.empty()) {
    if (r.notice.step(r.guests.said.size() > 1, r.guests.said.front().long_)) r.guests.shown();
    else { a = r.guests.said.front().a; b = r.guests.said.front().b; open = r.notice.open(); }
  }
  launcher::select_draw(a, b, open);
}
// MuHostApi::lobby_profile.
int32_t h_lobby_profile(int32_t op, int32_t a, void* io) {
  namespace svc = online::lobby::service;
  if (op == mu::MU_PROFILE_OPEN) {
    const svc::View v = svc::view();
    if (!g_select.on || g_select.profile_ctrl >= 0 || !v.in_room || a < 0 || a >= (int)v.port.size() || a > 3) return 0;
    const svc::PortView& p = v.port[(size_t)a];
    host::PadState pads[4]{};
    host::input_last_pads(pads);
    const int c = p.local == 0 ? lobby_main_controller(pads) : p.local >= 2 ? p.controller : -1;
    if (c < 0 || c > 3 || !launcher::profile_open(c, p.local)) return 0;
    g_select.profile_ctrl = c;
    g_select.mute.fetch_or((uint8_t)(1u << c));
    return 1;
  }
  if (op == mu::MU_PROFILE_TAGS && io && a >= 0 && a <= 120) {
    std::vector<std::string> tags;
    for (int i = 0; i < a; ++i) {
      const char* t = (const char*)io + i * mu::MU_PROFILE_TAG;
      tags.emplace_back(t, strnlen(t, mu::MU_PROFILE_TAG - 1));
    }
    launcher::name_tags_set(std::move(tags));
    return 1;
  }
  if (op == mu::MU_PROFILE_NEW_TAG && io) {
    std::string t;
    if (!launcher::name_tag_take(t)) return 0;
    std::memset(io, 0, mu::MU_PROFILE_TAG);
    std::memcpy(io, t.data(), std::min<size_t>(t.size(), mu::MU_PROFILE_TAG - 1));
    return 1;
  }
  return 0;
}

void h_lobby_screen(int32_t screen) {
  const int before = g_lobby_screen.exchange(screen);
  if (screen != 1) select_end();
  if (before != screen) host::log("lobby: screen %d", (int)screen);
  // The room's select has just been made (mncharsel.c mu_lobby_css_enter): its first frame is the next one, so the
  // lobby screen's picture held since enter_select (launcher_host.cpp) goes now (it used to wait for a scene change,
  // which the first held frame had already made: the old picture stayed 4 s over the select; the user's report).
  if (g_practice.to_match && screen > 1) { g_practice.to_match = false; gx::release_picture(); }
  if (screen != 1) return;
  if (g_practice.to_match) { gx::hold_picture(240, false); return; }   // back from practice for the room's match (select_step)
  if (g_practice.lab) { gx::hold_picture(360, false); return; }   // to a part in the Lab, from the results: nor is it here
  if (g_practice.asked) return;   // to Training CE from the spectate window: the select isn't seen (h_practice's GO)
  if (g_spect.again) {   // and back from it: the window again, if they still spectate
    g_spect.again = false;
    const online::lobby::service::View room = online::lobby::service::view();
    const bool there = g_spect.select ? !plays_here(room) : room.local_port < 0 && room.own_port < 0;
    if (there && room.in_room && !room.playing) { g_spect.asked = true; g_spect.keep = true; return; }
    g_spect.select = false;
  }
  if (g_spect.closing && g_spect.then != SpectRun::Lobby) spect_off();
  if (spect_on() || g_spect.asked) return;   // the window is over it
  select_begin();
  // Come in to spectate (Y on the lobby's screen) while the room's match plays: straight to the match, the select unseen
  // (the user, 2026-12-23). Until its stream is here the lobby's picture stays; five seconds at most.
  const online::lobby::service::View v = online::lobby::service::view();
  if (before == 0 && v.in_room && v.phase == 2 && !v.playing && v.own_port < 0 && v.rules.spectators && !watch_done(v) &&
      v.match_id != g_spect_shut) {
    g_watch_until = practice_seconds() + 5.0;
    gx::hold_picture(360, false);
    return;
  }
  gx::release_picture();
}
// Online > Lobby: Create lobby, Enter code, Leave lobby, and what the menu shows of the lobby.
int32_t h_lobby_menu(int32_t op, const char* code, MuLobbyMenu* out) {
  namespace svc = online::lobby::service;
  namespace yg = online::yg::session;
  const yg::Snapshot sign_in = yg::snapshot();
  const bool signed_in = sign_in.state == yg::State::SignedIn;
  int32_t done = 1;
  std::string why;
  if (op == MU_LOBBY_MENU_CREATE || op == MU_LOBBY_MENU_JOIN) {
    int seats = 4;
    if (const char* n = std::getenv("MELEE_LOBBY_SEATS")) seats = std::atoi(n);
    if (!signed_in) {
      why = sign_in.state == yg::State::Checking ? "Checking the YouGame sign-in. Try again in a moment."
                                                 : "Sign in to YouGame first. Settings, CRT Recomp, YouGame.";
      done = 0;
    } else if (!svc::start(op == MU_LOBBY_MENU_CREATE ? std::string("create") : std::string(code ? code : ""), sign_in.name, seats, nullptr, online::lobby::history::own_code(sign_in.id))) {
      why = op == MU_LOBBY_MENU_JOIN ? "That is not a lobby code." : "A lobby is open already.";
      done = 0;
    }
    host::log("lobby menu: %s%s%s", op == MU_LOBBY_MENU_CREATE ? "create" : "join ", op == MU_LOBBY_MENU_JOIN && code ? code : "",
              done ? "" : (" refused: " + why).c_str());
  } else if (op == MU_LOBBY_MENU_LEAVE) {
    svc::leave();
    host::log("lobby menu: leave");
  } else if (op == mu::MU_LOBBY_MENU_GO) {   // asked every frame of the online menu: no log unless it goes
    done = svc::take_go_select() ? 1 : 0;
    if (done) host::log("lobby menu: the lobby's screen sent the player to their room");
  } else if (op == mu::MU_LOBBY_MENU_BACK) {   // B on the room's select: out of the room, back to the lobby
    const svc::MenuStatus m = svc::menu_status();
    done = m.state == svc::MenuState::Open && (m.in_room || m.put_out) ? 1 : 0;
    if (done) {
      svc::leave_room();   // (kicked: no room to leave; it clears put_out)
      if (spect_on()) {
        const bool page = !g_spect.select;
        spect_off();
        if (page) launcher::spectate_return();   // the page the window was over
      }
      // The select stays on screen until the lobby's screen draws (launcher_host.cpp menu_loop releases it).
      if (g_menu_rows && g_menu_memory) gx::hold_picture(240, false);
      host::log("lobby menu: backed out of the room's select: left the room, back to the lobby's screen");
    }
  }
  if (out) {
    const svc::MenuStatus m = svc::menu_status();
    std::memset(out, 0, sizeof *out);
    out->state = (uint8_t)m.state;
    out->players = (uint8_t)std::min(m.players, 255);
    out->in_room = m.in_room ? 1 : 0;
    out->signed_in = signed_in ? 1 : 0;
    std::snprintf(out->code, sizeof out->code, "%s", m.code.c_str());
    std::snprintf(out->message, sizeof out->message, "%s", (m.state == svc::MenuState::Stopped ? m.message : why).c_str());
  }
  return done;
}

int32_t h_port_menu_rows() { return g_menu_rows && g_menu_memory ? 1 : 0; }
void h_port_menu_open(const char* page) {
  guarded([&] {
    std::string name = page && *page ? page : "main";
    if (const size_t at = name.find('@'); at != std::string::npos) {   // "lobby@2": the controller that pressed the row
      const int c = std::atoi(name.c_str() + at + 1);
      online::lobby::service::set_driver(c);
      host::log("lobby: opened by controller %d", c + 1);
      name.resize(at);
    }
    options_entry::request(name);
  });
}
int32_t h_port_menu_label(const char* text, const mu::MuPlateLabelImage* labels, uint32_t count, uint8_t* out, uint32_t out_size) {
  using options_label::kHeight;
  using options_label::kWidth;
  const uint32_t bytes = (uint32_t)(((kWidth + 7) / 8 * 8) * ((kHeight + 3) / 4 * 4));
  if (!text || !labels || !out || out_size < bytes) return 0;
  auto label = [&](int n) {
    if (n < 0 || (uint32_t)n >= count) return options_label::Picture{};
    const mu::MuPlateLabelImage& l = labels[n];
    if (!l.pixels || l.format != 2 || l.width != kWidth || l.height != kHeight) return options_label::Picture{};
    return options_label::decode_ia4(l.pixels, l.width, l.height);
  };
  options_label::Picture pic;
  std::string why;
  if (!options_label::compose(text, label, pic, &why)) {
    host::log("options: the label \"%s\" could not be made (%s)", text, why.c_str());
    return 0;
  }
  const std::vector<uint8_t> ia4 = options_label::encode_ia4(pic);
  if (ia4.size() > out_size) return 0;
  std::memcpy(out, ia4.data(), ia4.size());
  return 1;
}
int32_t h_port_menu_description(const char* text, const uint8_t* model, uint32_t model_size, uint8_t* out,
                                 uint32_t out_capacity, uint32_t* out_size) {
  if (out_size) *out_size = 0;
  std::vector<uint8_t> header, tail, bytes;
  if (!text || !model || !out || !options_label::split_sis(model, model_size, header, tail) ||
      !options_label::encode_sis(text, header, tail, bytes) || bytes.size() > out_capacity) {
    host::log("options: the model description is not the one expected; \"%s\" keeps the game's", text ? text : "");
    return 0;
  }
  std::memcpy(out, bytes.data(), bytes.size());
  if (out_size) *out_size = (uint32_t)bytes.size();
  return 1;
}

// The game's Slippi commands. Only the jukebox for now: the game hands each song to it, as the
// recomp's Slippi codes do (StartSong D6, Stop D7, VolumeChange D8; shim/mu_audio.c). Matchmaking,
// rollback and the rest come with online play; until then they answer "unknown" (-1).
int32_t h_slippi_command(uint8_t command, const uint8_t* payload, uint32_t payload_size,
                         uint8_t* response, uint32_t response_capacity, uint32_t* response_size) {
  if (response_size) *response_size = 0;
  if (command == 0xD6 && payload && payload_size == 8) {
    guarded([&] { stage_music::on_song(be32(payload), be32(payload + 4)); slippi::jukebox::start_song(be32(payload), be32(payload + 4)); });   // (the player's Menu list picks first)
    return 0;
  }
  if (command == 0xD7) { slippi::jukebox::stop(); return 0; }
  if (command == 0xD8 && payload && payload_size == 1) { slippi::jukebox::set_melee_volume(payload[0]); return 0; }
  if (command == 0xEC) { guarded([&] { stage_music::on_fighter(payload, payload_size); }); return 0; }   // a fighter's victory theme or credits song, just before it starts (gm/gmresult.c, gm/gmstaffroll.c)
  if (command == 0xEB) { guarded([&] { stage_music::on_stage(payload, payload_size); }); return 0; }   // a stage's songs, just before it starts one (gr/ground.c): the player's list picks
  if (command == 0xFA && payload && payload_size == 5) {   // a replay's next frame (shim/mu_replay.c)
    if (!response || response_capacity < 1) return -2;
    response[0] = 0;
    if (payload[4] == 1) {   // go back: the state is put back here, at the top of a frame
      guarded([&] { spect_restore(); });
      if (response_size) *response_size = 1;
      return 0;
    }
    guarded([&] { response[0] = replay_gate((int32_t)be32(payload)); });
    if (response_size) *response_size = 1;
    return 0;
  }
  // Rollback snapshots: this host's own (above), never the Recomp's console-memory savestates.
  if (command == 0xB1 || command == 0xB2) {
    if (!payload || payload_size != 32) return -2;
    const int32_t frame = (int32_t)be32(payload);
    bool ok = false;
    guarded([&] { ok = command == 0xB1 ? native_capture(frame) : native_load(frame, payload); });
    return ok ? 0 : -1;
  }
  // An online game's first frame: no snapshot of the last one may be left. A new recording ends them too, but a game that
  // records nothing (an event restarted, a scene of Stadium) kept them, and its own low frames were the ones dropped:
  // no rollback could load until it was longer than the last.
  if (command == 0xB0 && payload && payload_size >= 4 && be32(payload) == 1) guarded([&] { end_native_savestates(); });
  // Slippi Online (Unranked, Direct, Teams on Slippi's servers) and its menus: the runtime's Slippi
  // online layer, the same one the Recomp's Slippi device answers from (slippi_online.cpp).
  std::vector<uint8_t> reply;
  bool owned = false;
  guarded([&] { owned = slippi::online::handle(command, payload, payload_size, reply); });
  if (!owned) {
    char what[48];
    std::snprintf(what, sizeof what, "Slippi command %02X", command);
    unserved(what);
    return -1;
  }
  if (reply.size() > response_capacity || (!reply.empty() && !response)) {
    host::log("slippi: command %02X answered %zu bytes, the game has room for %u", command, reply.size(), response_capacity);
    return -2;
  }
  if (!reply.empty()) std::memcpy(response, reply.data(), reply.size());
  if (response_size) *response_size = (uint32_t)reply.size();
  return 0;
}

MuHostApi make_host() {
  MuHostApi h{};
  h.version = MU_HOST_API_VERSION;
  h.log = h_log; h.panic = h_panic; h.ticks = h_ticks; h.boot_time = h_boot_time; h.poll = h_poll;
  h.gx_fifo = h_gx_fifo;
  h.vi_configure = h_vi_configure; h.vi_set_next_framebuffer = h_vi_set_next_framebuffer; h.vi_flush = h_vi_flush;
  h.vi_retrace_count = h_vi_retrace_count; h.vi_next_field = h_vi_next_field; h.vi_set_black = h_vi_set_black;
  h.vi_wait_retrace = h_vi_wait_retrace; h.vi_idle_step = h_vi_idle_step;
  h.pad_read = h_pad_read; h.pad_rumble = h_pad_rumble;
  h.disc_entrynum = h_disc_entrynum; h.disc_file = h_disc_file; h.disc_read = h_disc_read;
  h.disc_status = h_disc_status; h.disc_id = h_disc_id;
  h.card_probe = h_card_probe; h.card_mount = h_card_mount; h.card_unmount = h_card_unmount;
  h.card_open = h_card_open; h.card_close = h_card_close; h.card_create = h_card_create;
  h.card_delete = h_card_delete; h.card_rename = h_card_rename; h.card_read = h_card_read;
  h.card_write = h_card_write; h.card_stat = h_card_stat; h.card_set_stat = h_card_set_stat;
  h.card_free_blocks = h_card_free_blocks; h.card_format = h_card_format;
  h.ai_init_dma = h_ai_init_dma; h.ai_start_dma = h_ai_start_dma; h.ai_set_sample_rate = h_ai_set_sample_rate;
  h.ai_set_stream_volume = h_ai_set_stream_volume; h.dsp_mail = h_dsp_mail; h.dsp_mail_pending = h_dsp_mail_pending;
  h.aram_base = h_aram_base; h.aram_size = h_aram_size; h.aram_dma = h_aram_dma;
  h.native_alloc = h_native_alloc; h.native_free = h_native_free; h.mem1_size = h_mem1_size;
  h.sound_mode = h_sound_mode; h.set_sound_mode = h_set_sound_mode;
  h.progressive_mode = h_progressive_mode; h.set_progressive_mode = h_set_progressive_mode;
  h.reset_code = h_reset_code; h.reset_switch = h_reset_switch; h.stop = h_stop;
  h.game_options = h_game_options; h.display_options = h_display_options; h.music_volume = h_music_volume;
  h.slippi_command = h_slippi_command; h.resim_phase = h_resim_phase;
  h.replay_start = h_replay_start; h.replay_frame = h_replay_frame; h.replay_stock_steal = h_replay_stock_steal;
  h.replay_event = h_replay_event; h.replay_finished = h_replay_finished;
  h.port_menu_rows = h_port_menu_rows; h.port_menu_open = h_port_menu_open;
  h.port_menu_label = h_port_menu_label; h.port_menu_description = h_port_menu_description;
  h.lobby_view = h_lobby_view; h.lobby_request = h_lobby_request; h.lobby_screen = h_lobby_screen;
  h.lobby_menu = h_lobby_menu;
  h.frame_overlay = h_frame_overlay;
  h.practice = h_practice;
  h.event_room = h_event_room;
  h.contest_news = h_contest_news;
  h.sound_menu = h_sound_menu;
  h.lobby_profile = h_lobby_profile;
  h.video_menu = h_video_menu;
  h.controllers_menu = h_controllers_menu;
  h.work_memory = h_work_memory;
  h.event_clip = h_event_clip;
  h.event_clip_draw = h_event_clip_draw;
  h.online_menu = h_online_menu;
  h.match_start = h_match_start;
  h.results = h_results;
  h.match_stats = h_match_stats;
  h.cosmetics = h_cosmetics;
  h.cosmetics_ask = h_cosmetics_ask;
  h.lab_state = h_lab_state;
  h.training_ce_record = h_training_ce_record;
  h.console_function = h_console_function;
  h.lab_part = h_lab_part;
  h.phillip = h_phillip;
  // Everything else stays null: the game library checks each before calling it and goes on with
  // its own default (replays, online, the scripted-run hooks, display and audio options).
  return h;
}

// A crash inside the game library: its offset, for the log, before the program's own crash report.
LONG CALLBACK on_game_exception(EXCEPTION_POINTERS* info) {
  const uintptr_t pc = (uintptr_t)info->ExceptionRecord->ExceptionAddress;
  const DWORD code = info->ExceptionRecord->ExceptionCode;
  const bool fatal = code == EXCEPTION_ACCESS_VIOLATION || code == EXCEPTION_ILLEGAL_INSTRUCTION ||
                     code == EXCEPTION_INT_DIVIDE_BY_ZERO || code == EXCEPTION_STACK_OVERFLOW;
  if (fatal && pc >= GAME_IMAGE_BASE && pc < GAME_IMAGE_BASE + host::game_image_size) {
    static std::atomic<bool> once{false};
    if (!once.exchange(true))
      host::log("game crash: exception %08lX at melee_game.dll+0x%llX", code, (unsigned long long)(pc - GAME_IMAGE_BASE));
  }
  return EXCEPTION_CONTINUE_SEARCH;
}

}  // namespace

bool reserve_memory() {
  g_mem1_hold.release();
  g_locked_cache_hold.release();
  // Write-watched, so an online rollback snapshot copies only the pages written since the last one.
  void* mem1 = VirtualAlloc((void*)MEM1_BASE, MEM1_SIZE, MEM_RESERVE | MEM_COMMIT | MEM_WRITE_WATCH, PAGE_READWRITE);
  void* lc = VirtualAlloc((void*)LOCKED_CACHE_BASE, LOCKED_CACHE_SIZE, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
  if (mem1 != (void*)MEM1_BASE || lc != (void*)LOCKED_CACHE_BASE) {
    char msg[200];
    std::snprintf(msg, sizeof msg, "Could not reserve the game's memory at 0x80000000 (%p) or 0xE0000000 (%p).", mem1, lc);
    MessageBoxA(nullptr, msg, "slippi-crt-recomp", MB_ICONERROR | MB_OK);
    return false;
  }
  host::ram = (uint8_t*)MEM1_BASE;
  host::ram_size = 64u << 20;   // MEM1 and the game image after it: everything GX can address
  return true;
}

void set_replay(const std::string& path) { g_replay_path = path; }
bool menu_memory() { return g_menu_memory; }
std::string lab_part(const std::string& replay, int32_t start, int32_t end, int you, bool still, bool now) {
  if (now && g_game.run && !g_results_practise) {   // the game runs under the launcher: it goes there from its main menu
    if (g_pad_polls.load() - g_lab_menu_poll.load() > 3) return "Go to the main menu first";
    if (online::lobby::service::menu_status().state == online::lobby::service::MenuState::Open) return "Leave the lobby first";
  }
  if (host::training_ce_folder().empty()) return "Training CE's files aren't there";
  std::string why;
  const std::filesystem::path file = lab_parts::write(lab_folder(), replay, start, end, you, still, now, &why);
  if (file.empty()) return why.empty() ? "It could not be written" : why;
  if (now) g_lab_go = file.u8string();
  host::log("lab part: %s, frames %d to %d, port %d%s: %s", replay.c_str(), start, end, you + 1, still ? ", the opponent still" : "",
            now ? "to the Lab" : file.u8string().c_str());
  return "";
}
void set_menu_rows(bool on) { g_menu_rows = on; }
void set_css_style(bool smash64, int pose) { g_css64 = smash64; g_css64_pose = std::clamp(pose, 0, 4); select_files::want(smash64); }
void try_select(int style) { g_css_try = std::clamp(style, 0, 1) + 1; }

void release_reservations() {
  g_mem1_hold.release();
  g_locked_cache_hold.release();
  g_game_image_reservation.release();
  g_model_memory_hold.release();
  g_work_memory_hold.release();
  g_picture_memory_hold.release();
}

int run(void (*shutdown)(int)) {
  g_shutdown = shutdown;
  cosmetics_host::set_practising([] { return g_practice.on; });
  cosmetics_host::set_playback([] { return g_replay && !g_lab_playing; });   // a replay, or a match being watched
  // The launcher may have drawn into MEM1 before the game: the game starts from cleared memory.
  std::memset((void*)MEM1_BASE, 0, MEM1_SIZE);
  host::init_state_digest();
  if (!host::aram) host::aram = (uint8_t*)std::calloc(MU_HOST_ARAM_BYTES, 1);
  if (!host::cpu) host::cpu = new ppc::Context();   // only its timebase is used: the clock both engines share
  if (!host::aram) host::die("out of memory for the game's sound memory");
  ax::set_memory({ax_native_rd16, ax_native_rd32, ax_native_wr16, ax_native_wr32, host::aram, MU_HOST_ARAM_BYTES});
  ax::reset();
  audio_core::reset(g_audio);
  if (!read_fst())
    host::die("this disc image has no readable file table. Use a clean, uncompressed Melee NTSC 1.02 ISO");
  load_training_ce_files();
  load_slippi_files();
  if (!g_replay_path.empty() && !replay_load()) host::die("the replay %s cannot be played", g_replay_path.c_str());
  // VS matches are recorded (as the Recomp records them), except while a replay plays.
  _putenv_s("MELEE_SOURCE_RECORD", g_replay_path.empty() ? "1" : "");

  // The library goes where its disc pointers and GX's addresses expect it.
  g_game_image_reservation.release();
  HMODULE module = LoadLibraryA(kGameLibrary);
  if (!module) {
    const DWORD error = GetLastError();
    if (error == ERROR_MOD_NOT_FOUND)
      host::die("%s is missing beside the program, so the Native engine can't start (build.bat builds it). "
                "Settings > Game > Engine switches back to Recomp.", kGameLibrary);
    if (error == 4551) host::die("Windows blocked %s (Smart App Control or an app control policy, error 4551)", kGameLibrary);
    host::die("cannot load %s (error %lu)", kGameLibrary, error);
  }
  if ((uintptr_t)module != GAME_IMAGE_BASE)
    host::die("%s loaded at %p, not at %llX: Windows moved it (a relocation policy such as Mandatory ASLR). "
              "Mapping it ourselves is not in this host yet.", kGameLibrary, (void*)module, (unsigned long long)GAME_IMAGE_BASE);
  const auto* nt = (const IMAGE_NT_HEADERS*)((const uint8_t*)module + ((const IMAGE_DOS_HEADER*)module)->e_lfanew);
  host::game_image = (uint8_t*)module;
  host::game_image_size = nt->OptionalHeader.SizeOfImage;
  {
    wchar_t path[MAX_PATH * 2];
    const DWORD n = GetModuleFileNameW(module, path, (DWORD)(sizeof path / sizeof path[0]));
    if (n && n < sizeof path / sizeof path[0]) g_game_library_path.assign(path, n);
  }
  // The game library's work memory, then the models' (what is left of it).
  const auto commit = [](uintptr_t at, uint32_t size) {
    return VirtualAlloc((void*)at, size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE) == (void*)at;
  };
  g_work_memory_hold.release();
  g_model_memory_hold.release();
  uint32_t model_size = MODEL_MEMORY_SIZE;
  uintptr_t work_at = WORK_MEMORY_BASE;
  if (!commit(work_at, WORK_MEMORY_SIZE)) {
    model_size -= WORK_MEMORY_SIZE;
    work_at = MODEL_MEMORY_BASE + model_size;
    if (!commit(work_at, WORK_MEMORY_SIZE))
      host::die("another program's library is in the game's work memory (%08llX, error %lu)", (unsigned long long)work_at, GetLastError());
  }
  g_work_memory = (uint8_t*)work_at;
  const bool models = commit(MODEL_MEMORY_BASE, model_size);
  host::ram_size = (uint32_t)(work_at - MEM1_BASE) + WORK_MEMORY_SIZE;   // what GX may read
  host::log("source port: %u KB of work memory at %08llX", WORK_MEMORY_SIZE >> 10, (unsigned long long)work_at);
  // The in-game menu's memory, in the free range after the image.
  const uintptr_t image_end = (GAME_IMAGE_BASE + host::game_image_size + 0xFFFFu) & ~(uintptr_t)0xFFFFu;   // Windows reserves by 64 KB
  const uintptr_t menu_base = std::max(MENU_MEMORY_LOWEST, image_end);
  g_picture_memory_hold.release();
  const bool pictures = commit(PICTURE_MEMORY_BASE, PICTURE_MEMORY_SIZE);
  if (menu_base + (pictures ? PALETTE_MEMORY_LEAST : MENU_MEMORY_LEAST) <= MENU_MEMORY_END &&
      VirtualAlloc((void*)menu_base, MENU_MEMORY_END - menu_base, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE) == (void*)menu_base) {
    const uint32_t low = (uint32_t)(menu_base - MEM1_BASE), low_end = (uint32_t)(MENU_MEMORY_END - MEM1_BASE);
    if (pictures) {
      const uint32_t base = (uint32_t)(PICTURE_MEMORY_BASE - MEM1_BASE);
      launcher::Canvas::set_picture_region(base, base + PICTURE_MEMORY_SIZE, low, low_end);
      host::ram_size = base + PICTURE_MEMORY_SIZE;
    } else {
      launcher::Canvas::set_region(low, low_end);
    }
    g_menu_memory = true;
    if (models) {
      launcher::Canvas::set_high_region((uint32_t)(MODEL_MEMORY_BASE - MEM1_BASE), (uint32_t)(MODEL_MEMORY_BASE - MEM1_BASE) + model_size);
    } else {
      launcher::Canvas::set_high_region(0, 0);
    }
    host::log("source port: the in-game menu's memory at %08X, %u KB for its pictures, %u KB for palettes, %u KB more for models",
              0x80000000u | launcher::Canvas::kFirst, (launcher::Canvas::kLimit - launcher::Canvas::kFirst) >> 10,
              (launcher::Canvas::kPaletteLimit - launcher::Canvas::kPaletteFirst) >> 10, models ? model_size >> 10 : 0u);
  } else {
    host::log("source port: no room for the in-game menu after %s (%u KB); the menu stays closed",
              kGameLibrary, host::game_image_size >> 10);
  }

  const auto entry = (MuGameEntry)GetProcAddress(module, "mu_game_entry");
  if (!entry) host::die("%s has no mu_game_entry", kGameLibrary);
  static MuHostApi api = make_host();
  if (entry(&api, &g_game) != 0)
    host::die("%s refused host API version %u: build.bat builds the game library and this program together", kGameLibrary, api.version);
  if (g_game.version != MU_GAME_API_VERSION || !g_game.run || !g_game.retrace || !g_game.fire_alarms)
    host::die("%s has game API version %u, expected %u: build.bat builds the game library and this program together",
              kGameLibrary, g_game.version, MU_GAME_API_VERSION);

  host::native_retrace = native_retrace;
  host::native_scene = native_scene;
  slippi::online::port_color = ping_port_color;
  if (g_menu_memory && !g_tce_files.empty()) launcher::set_practice_start(practice_ask);
  if (g_menu_memory) launcher::set_watch_start([] { g_spect.asked = true; g_spect.select = false; });
  else g_spect_full = true;
  AddVectoredExceptionHandler(1, on_game_exception);
  host::log("source port: %s at %p, MEM1 %u MB at %08llX", kGameLibrary, (void*)module, MEM1_SIZE >> 20,
            (unsigned long long)MEM1_BASE);
  int code = 0;
  guarded([&] { code = g_game.run(); });
  host::log("game returned %d", code);
  return code;
}

}  // namespace source_port
