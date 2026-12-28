// Slippi Online command handling (see slippi_online.h): port of the online half of Dolphin's
// CEXISlippi plus SlippiSavestate. The game-side Slippi codes drive everything: they ask for
// the match state each frame in the lobby, send local inputs and fetch remote ones each frame
// in a match, and capture/load savestates around rollbacks.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "test_env.h"
#include "slippi_online.h"
#include "slippi_commands.h"
#include "slippi_net.h"
#include "slippi_account.h"
#include "slippi_session.h"
#include "lobby_match.h"
#include "slippi_input_suggestions.h"
#include "slippi_report.h"
#include "exi_slippi.h"
#include "host.h"
#include "late_read.h"
#include "early_input.h"
#include <chrono>
#include <thread>
#include "window.h"
#include "gx_core.h"
#include "gx_osd.h"
#include <algorithm>
#include <cmath>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <future>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <random>
#include <thread>
#include <unordered_map>

namespace slippi::online {
int (*port_color)(int port) = nullptr;
namespace {

Config g_config;

inline uint32_t be32(const uint8_t* p) { return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; }
inline uint16_t be16(const uint8_t* p) { return (uint16_t)((p[0] << 8) | p[1]); }
inline void append_u32(std::vector<uint8_t>& q, uint32_t v) { for (int i = 3; i >= 0; --i) q.push_back((uint8_t)(v >> (8 * i))); }

// ---------------------------------------------------------------- savestates
// Exactly Dolphin's SlippiSavestate: full RAM regions minus the sound/VI exclusions, with the
// main heap bounds read from the game (0x804d76b8/0x804d76bc).
struct PreserveBlock { uint32_t address, length; bool operator==(const PreserveBlock& o) const { return address == o.address && length == o.length; } };
struct PreserveHash { size_t operator()(const PreserveBlock& b) const { return b.address ^ b.length; } };

class Savestate {
 public:
  struct Loc { uint32_t start, end; std::vector<uint8_t> data; };
  static bool force_init;
  Savestate() { initBackupLocs(); for (auto& l : locs_) l.data.resize(l.end - l.start); }
  void Capture() { for (auto& l : locs_) std::memcpy(l.data.data(), host::ptr(l.start, l.end - l.start), l.end - l.start); }
  void Load(const std::vector<PreserveBlock>& blocks) {
    for (auto& b : blocks) {
      auto& keep = preservation_[b];
      keep.resize(b.length);
      std::memcpy(keep.data(), host::ptr(b.address, b.length), b.length);
    }
    for (auto& l : locs_) { std::memcpy(host::ptr(l.start, l.end - l.start), l.data.data(), l.end - l.start); host::mark_ram_write(l.start, l.end - l.start); }
    for (auto& b : blocks) { std::memcpy(host::ptr(b.address, b.length), preservation_[b].data(), b.length); host::mark_ram_write(b.address, b.length); }
  }
 private:
  static std::vector<Loc> processed_;
  std::vector<Loc> locs_;
  std::unordered_map<PreserveBlock, std::vector<uint8_t>, PreserveHash> preservation_;

  void initBackupLocs() {
    struct Region { uint32_t start, end; };
    std::vector<Region> full = {
        {0x80005520, 0x80005940}, {0x803b7240, 0x804DEC00}, {0x8065c000, 0x8071b000}, {0x80bd5c40, 0x811AD5A0},
    };
    std::vector<PreserveBlock> exclude = {
        {0x804031A0, 0x24}, {0x80407FB4, 0x34C}, {0x80433C64, 0x1EE80}, {0x804A8D78, 0x17A68}, {0x804C28E0, 0x399C}, {0x804D7474, 0x8},
        {0x804D74F0, 0x50}, {0x804D7548, 0x4}, {0x804D7558, 0x24}, {0x804D7580, 0xC}, {0x804D759C, 0x4}, {0x804D7720, 0x4},
        {0x804D7744, 0x4}, {0x804D774C, 0x8}, {0x804D7758, 0x8}, {0x804D7788, 0x10}, {0x804D77C8, 0x4}, {0x804D77D0, 0x4},
        {0x804D77E0, 0x4}, {0x804DE358, 0x80}, {0x804DE800, 0x70},
        {0x804d6030, 0x4}, {0x804d603c, 0x4}, {0x804d7218, 0x4}, {0x804d7228, 0x8}, {0x804d7740, 0x4}, {0x804d7754, 0x4},
        {0x804d77bc, 0x4}, {0x804de7f0, 0x10},
        {0x804c0980, 0x15F8},
    };
    if (!processed_.empty() && !force_init) { locs_ = processed_; for (auto& l : locs_) l.data.clear(); return; }
    force_init = false;
    full[3].start = host::rd32(0x804d76b8);
    full[3].end = host::rd32(0x804d76bc);
    host::log("slippi: savestate heap region %08X-%08X", full[3].start, full[3].end);
    // Not a heap inside the console's 24 MB: Dolphin's fixed bounds instead of a wrapped or wild range.
    if (full[3].start < 0x80000000u || full[3].end > 0x81800000u || full[3].end <= full[3].start) {
      host::log("slippi: the heap's bounds look wrong; using 80BD5C40-811AD5A0");
      full[3].start = 0x80bd5c40;
      full[3].end = 0x811AD5A0;
    }
    std::sort(exclude.begin(), exclude.end(), [](const PreserveBlock& a, const PreserveBlock& b) { return a.address < b.address; });
    std::vector<Loc> locs;
    for (auto& r : full) locs.push_back({r.start, r.end, {}});
    size_t idx = 0;
    for (PreserveBlock ipb : exclude) {
      while (ipb.length > 0) {
        while (idx < locs.size() && ipb.address >= locs[idx].end) ++idx;
        if (idx >= locs.size()) break;
        if (ipb.address < locs[idx].start) {
          int new_size = (int32_t)ipb.length - ((int32_t)locs[idx].start - (int32_t)ipb.address);
          ipb.length = new_size > 0 ? new_size : 0;
          ipb.address = locs[idx].start;
          continue;
        }
        int new_size = (int32_t)ipb.length - ((int32_t)locs[idx].end - (int32_t)ipb.address);
        if (locs[idx].end > ipb.address + ipb.length) locs.insert(locs.begin() + idx + 1, {ipb.address + ipb.length, locs[idx].end, {}});
        locs[idx].end = ipb.address;
        if (locs[idx].end <= locs[idx].start) locs.erase(locs.begin() + idx);
        new_size = new_size > 0 ? new_size : 0;
        ipb.address = ipb.address + (ipb.length - new_size);
        ipb.length = (uint32_t)new_size;
      }
    }
    processed_ = locs;
    locs_ = locs;
  }
};
bool Savestate::force_init = true;
std::vector<Savestate::Loc> Savestate::processed_;

// ---------------------------------------------------------------- state
std::unique_ptr<User> g_user;
std::unique_ptr<Matchmaking> g_matchmaking;
std::unique_ptr<NetplayClient> g_netplay;
std::unique_ptr<DirectCodes> g_direct_codes, g_teams_codes;
std::map<int32_t, std::unique_ptr<Savestate>> g_active_savestates;
std::deque<std::unique_ptr<Savestate>> g_available_savestates;
PlayerSelections g_local_selections;
Matchmaking::MatchSearchSettings g_last_search;
Matchmaking::MatchmakeResult g_recent_mm_result;
std::vector<uint16_t> g_allowed_stages = {0x2, 0x3, 0x8, 0x1C, 0x1F, 0x20};
std::vector<uint16_t> g_stage_pool;
std::vector<PlayerSelections> g_overwrite_selections;
std::string g_forced_error;
bool g_play_session_active = false;
uint8_t g_local_player_index = 0, g_remote_player_index = 1;
uint32_t g_stall_frame_counts[REMOTE_PLAYER_MAX] = {};
int g_latched_delay = 0;   // auto delay (chosen_delay): this match's, 0 until it is decided
int g_frames_to_skip = 0, g_frames_to_advance = 0, g_fall_behind = 0, g_fall_far_behind = 0;
bool g_currently_skipping = false, g_currently_advancing = false;
// A wait for inputs has just ended: time sync reads the gap again from samples taken since (see that check).
static bool g_sync_after_wait = false;
static int g_sync_wait_frame = 0;
std::mt19937 g_rng((uint32_t)time_ms());
uint64_t g_rollbacks = 0;
std::atomic<int> g_frames_captured{0};   // savestate captures since take_frames_simulated (CRT mode's frame budget)
// For the one-line summary at the end of an online game (delay, ping, rollbacks, stalls).
static uint64_t g_match_rollbacks_start = 0, g_match_stalls = 0, g_match_input_waits = 0, g_match_advances = 0;
static int g_input_wait_frames = 0;   // length of the wait for remote inputs that is running now
static int g_input_wait_latest = 0;   // the other player's newest frame when that wait began
static int g_match_delay = 0;
bool g_in_online_match = false;
bool g_online_game_running = false;   // an online game's first frame until its end (the in-game menu)
// Determinism oracle: the game hands us a checksum of its finalized state each frame and the
// opponent's client sends theirs; a mismatch is a desync between the two simulations.
std::map<int32_t, uint32_t> g_local_checksums;
uint32_t g_checksums_compared = 0, g_checksums_mismatched = 0;
int32_t g_last_checksum_frame[REMOTE_PLAYER_MAX] = {};   // per remote: every peer's checksums are compared, not only the first to report a frame

// The match's remote player count, never past the fixed per-remote arrays it indexes
// (g_stall_frame_counts, the per-frame pad results). Matchmaking refuses a ticket with more players
// and bounds its own answer; this is the bound at the point of use.
uint8_t bounded_remote_count() {
  const int n = g_matchmaking ? (int)g_matchmaking->RemotePlayerCount() : 0;
  return (uint8_t)std::min(n, REMOTE_PLAYER_MAX);
}

// The ping display (gx_osd.h): each other player of the running match, by port, with their name and last ping. From
// the online inputs command, so only while a match plays; a few times a second is enough.
int8_t g_net_ports[4] = {0, 1, 2, 3};
void publish_ping_lines() {
  if (!g_config.ping_display || !g_netplay || !g_matchmaking) return;
  static double last = 0;
  const double now = host::now_seconds();
  if (now - last < 0.25) return;
  last = now;
  std::string names[4];
  for (const UserInfo& p : g_matchmaking->GetPlayerInfo())
    if (p.port >= 1 && p.port <= 4) names[p.port - 1] = p.display_name;
  std::vector<gx::osd::PingLine> lines;
  const int remotes = bounded_remote_count();
  for (int i = 0; i < remotes; ++i) {
    if (g_netplay->RemoteIsLocal(i)) continue;   // a guest of this PC
    const int net = g_netplay->RemotePlayerIndex(i);
    if (net < 0 || net >= 4) continue;
    gx::osd::PingLine l;
    l.port = std::clamp((int)g_net_ports[net], 0, 3);
    l.name = names[net];
    l.ping_ms = g_netplay->RemotePingMs(g_netplay->RemoteConnection(i));
    l.color = port_color ? port_color(l.port) : -1;
    lines.push_back(l);
  }
  std::sort(lines.begin(), lines.end(), [](const gx::osd::PingLine& a, const gx::osd::PingLine& b) { return a.port < b.port; });
  gx::osd::set_ping_lines(lines);
}

bool is_disconnected() { return !g_netplay || g_netplay->GetSlippiConnectStatus() != NetplayClient::ConnectStatus::CONNECTED; }
bool chat_enabled() { return g_last_search.mode == Matchmaking::DIRECT ? (g_config.chat == 0 || g_config.chat == 1) : g_config.chat == 0; }

uint16_t random_stage() {
  if (g_stage_pool.empty()) g_stage_pool.insert(g_stage_pool.end(), g_allowed_stages.begin(), g_allowed_stages.end());
  int i = (int)(g_rng() % g_stage_pool.size());
  uint16_t s = g_stage_pool[i];
  g_stage_pool.erase(g_stage_pool.begin() + i);
  return s;
}

namespace late_read { static void end(); }   // the late controller read (below): a game or its session is over
// Early inputs: the sampler thread's way to the netplay client. It only queues a packet; the mutex keeps
// the client alive across the call, and the sampler is stopped before the client goes.
static std::mutex g_early_send_mutex;
static void send_early_pad(int32_t target, const uint8_t pad[host::early_input::kPadBytes]) {
  std::lock_guard<std::mutex> lk(g_early_send_mutex);
  if (g_netplay) g_netplay->SendEarlyPad(target, pad);
}
static void stop_early_inputs() {
  host::early_input::stop();
  stop_suggestion_sampler();
}
void cleanup_connection() {
  host::log("slippi: connection cleanup");
  stop_early_inputs();   // before the client goes: the sampler sends through it
  if (g_user) g_user->ResetOnlineCompatibility();
  if (g_matchmaking || g_netplay)
    std::thread([mm = std::move(g_matchmaking), nc = std::move(g_netplay)]() mutable { mm.reset(); nc.reset(); }).detach();
  g_matchmaking = std::make_unique<Matchmaking>(g_user.get());
  g_netplay = nullptr;
  g_local_selections.Reset();
  g_stage_pool.clear();
  g_forced_error.clear();
  g_overwrite_selections.clear();
  g_play_session_active = false;
  lobby_hooks::connection_dropped();
  g_in_online_match = false;
  g_online_game_running = false;
  suggestions::end_game();
  late_read::end();
  g_latched_delay = 0;
  host::set_emulation_speed(1.0);
}

// ---------------------------------------------------------------- per-frame online flow
// The remote player the current wait is for, and how far along they were when it began.
static int g_input_wait_player = 0;
// Why a frame is held back instead of sent.
enum class FrameSkip { NONE, STALL, TIME_SYNC };
FrameSkip should_skip_online_frame(int32_t frame, int32_t finalized_frame) {
  auto st = g_netplay->GetSlippiConnectStatus();
  if (st == NetplayClient::ConnectStatus::FAILED || st == NetplayClient::ConnectStatus::DISCONNECTED) return FrameSkip::NONE;
  bool any_needs_inputs = false;
  int behind = -1;
  uint8_t remote_count = bounded_remote_count();
  for (uint8_t i = 0; i < remote_count; ++i) {
    auto pad = g_netplay->GetSlippiRemotePad(i, ROLLBACK_MAX_FRAMES);
    // A dropped player has every input they need once their last one is settled. Until then it can
    // still change, so their inputs count as late like anyone else's (3.7.0).
    if (pad->is_disconnected && pad->despawn_frame != 0) { g_stall_frame_counts[i] = 0; continue; }
    int32_t latest = pad->latest_frame;
    bool enough = latest - finalized_frame >= (frame - finalized_frame - ROLLBACK_MAX_FRAMES);
    // Start in step (MU 1.0.95). The Source Port loads a match with no emulated disc time, so it reached
    // frame 1 well before a Slippi Dolphin opponent, ran into the countdown and froze at frame 8 (the
    // rollback limit) until they caught up, then time sync halted it again at frame 30: in one MU
    // player's log 47 of 49 matches froze there, up to 1.25 s. Holding frame 2 until the other side has
    // started puts that wait before anything moves, and the two games then start together. Frame 2,
    // not 1: both games have sent frame 1's inputs by then, so neither waits on the other forever.
    if (frame == 2 && latest < 1) enough = false;
    if (enough) { g_stall_frame_counts[i] = 0; continue; }
    g_stall_frame_counts[i]++;
    any_needs_inputs = true;
    if (behind < 0) behind = i;
    // 7 s without the other side's inputs means they are gone, except before their first frame (the
    // frame-2 hold above): they may still be loading the stage (13.3 s on a slow GPU in one MU match),
    // and were dropped as "opponent left" before the match began. Until then they get 30 s.
    const uint32_t stall_limit = latest < 1 ? 60 * 30 : 60 * 7;
    if (g_stall_frame_counts[i] > stall_limit) {
      host::log("slippi: force-disconnecting player %u after a %u s stall (frame %d, latest %d)", pad->player_idx,
                stall_limit / 60, frame, latest);
      g_netplay->ForceDisconnectPlayer(pad->player_idx);
      g_stall_frame_counts[i] = 0;
      continue;
    }
  }
  // A report of "it froze, then felt delayed" cannot be judged without knowing which side stopped.
  // The start and the end of every wait for the other player's inputs are logged for that.
  if (any_needs_inputs) {
    if (g_input_wait_frames++ == 0) {
      ++g_match_input_waits;
      // The player who is behind, not always the first one: with three others in a doubles match
      // this line used to name the first player's frame whoever the wait was for.
      g_input_wait_player = behind < 0 ? 0 : behind;
      auto pad = g_netplay->GetSlippiRemotePad(g_input_wait_player, ROLLBACK_MAX_FRAMES);
      g_input_wait_latest = pad->latest_frame;
      host::log("slippi: waiting for the other player's inputs on frame %d (player %d of %u others, their latest frame %d, ping %u ms)",
                frame, g_input_wait_player + 1, (unsigned)remote_count, pad->latest_frame, (unsigned)g_netplay->LastPingMs());
    }
    return FrameSkip::STALL;
  }
  if (g_input_wait_frames > 0) {
    // Which side stopped: while this side waited N frames, a game that kept running sent N or more
    // new frames, and they arrive together once the connection lets them through. A game that had
    // itself stopped comes back with few.
    auto pad = g_netplay->GetSlippiRemotePad(g_input_wait_player < (int)remote_count ? g_input_wait_player : 0, ROLLBACK_MAX_FRAMES);
    const int gained = pad->latest_frame - g_input_wait_latest;
    host::log("slippi: inputs arrived on frame %d after waiting %d frames (%.2f s); their latest frame went %d to %d: %s", frame,
              g_input_wait_frames, g_input_wait_frames / 60.0, g_input_wait_latest, pad->latest_frame,
              gained >= g_input_wait_frames ? "their game kept running, the inputs were held up on the way"
                                            : "their game fell behind too");
    g_input_wait_frames = 0;
    // Not for the wait at a match's very start: the ping the samples lean on is not measured yet, and the first
    // check (frame 30) has a full set of samples from after it anyway.
    if (frame >= 20) {
      g_netplay->ResetTimeOffsets();
      g_sync_after_wait = true;
      g_sync_wait_frame = frame;
    }
  }
  const int32_t frame_time = 16683, t1 = 10000;
  // Every 30 frames for the whole match: a strict threshold while the match starts (any offset over
  // the slack, up to five frames), then a frame is held only for a gap the other side's own catch-up
  // (advance, at most three frames) cannot cover: more than three frames plus one (MU 1.0.95). Holding
  // for smaller gaps corrected one gap twice: in an MU match over Wi-Fi, each time the laptop stalled
  // about three frames on a late packet, the wired side held one while the laptop ran three extra,
  // which left the laptop a frame ahead and closer to its next stall. Slippi Dolphin holds nothing after
  // frame 120. Checking only the first 120 frames left an instance that drifted far ahead there for the
  // rest of the match, predicting and rolling back; the backstop covers that.
  // After a wait for inputs the offset's samples were of the gap before the wait (it is an average of the last 30
  // frames'), and whether the wait closed that gap depends on whether the other game stood still too. Both ways went
  // wrong on old samples: a 3-player lobby match (2026-12-22) waited 7 frames on frame 30, then held 2 more for 33 ms
  // measured before the wait, and ran 81 ms behind until frame 120; taking the wait off the hold instead (the first
  // fix) left a 1v1 at 102 ms ping (2026-12-23) 51 ms ahead on frame 30 after 12 waited frames, 87 ms by frame 60. So
  // the samples are dropped when a wait ends and the check runs once kSyncFreshSamples new ones are in (about that
  // many frames later, or 30 frames at the latest), whatever the frame; the check on a 30th frame waits for it.
  constexpr int kSyncFreshSamples = 8;
  const bool fresh = g_sync_after_wait && (g_netplay->TimeOffsetSamples() >= kSyncFreshSamples ||
                                           frame - g_sync_wait_frame >= ONLINE_LOCKSTEP_INTERVAL);
  const bool due = g_sync_after_wait ? fresh : frame % ONLINE_LOCKSTEP_INTERVAL == 0;
  if (due && !g_currently_skipping) {
    int32_t offset = g_netplay->CalcTimeOffsetUs();
    const int32_t threshold = frame <= 120 ? t1 : t1 + 4 * frame_time;
    if (g_sync_after_wait) {
      g_sync_after_wait = false;
      host::log("slippi: time sync after the wait: offset %d us on frame %d", offset, frame);
    }
    if (offset > threshold) {
      g_currently_skipping = true;
      int max_skip = frame <= 120 ? 5 : 1;
      g_frames_to_skip = std::min(((offset - t1) / frame_time) + 1, max_skip);
      host::log("slippi: halting on frame %d for time sync (offset %d us, %d frames)", frame, offset, g_frames_to_skip);
    } else if (offset > t1 || offset < -t1) {
      host::log("slippi: time offset %d us on frame %d (no frame shed)", offset, frame);
    }
  }
  if (g_frames_to_skip > 0) { --g_frames_to_skip; return FrameSkip::TIME_SYNC; }
  g_currently_skipping = false;
  return FrameSkip::NONE;
}

bool opponent_runahead() {
  return g_matchmaking->AllRemotesAreBots();
}

// ---------------------------------------------------------------- late controller read
// host/late_read.h says what it is. Here: the game is given one frame less than the chosen delay when
// the connection has room, and each frame of that match waits between sending its pad and reading
// the other player's inputs. 1v1 against a human, on the Native engine only (the wait sits in the
// game library's frame; host::game_image is set only there). Off unless the player turns on
// "Variable online delay" (MU's owner: optional, never the default); MELEE_ONLINE_LATE_READ=0/1
// overrides it (tests). From Melee Unlocked 1.0.95's slippi_online.cpp, without its YouGame lobby,
// Triples and local-test parts.
namespace late_read {
using namespace host::late_read;
struct Latch { const void* connection = nullptr; int base = 0; bool on = false; };
static Latch latch;
static const void* soured = nullptr;   // the connection a game played this way went badly on: not offered there again
static bool engaged = false;
static int base_delay = 0;
static Control control;

// The delay the game is given for a chosen delay of `chosen` frames.
static int offer(int chosen) {
  if (!enabled() || !host::game_image || chosen < 2 || !g_netplay) return chosen;
  if (soured == g_netplay.get()) return chosen;
  if (latch.connection == g_netplay.get() && latch.base == chosen) return latch.on ? chosen - 1 : chosen;
  if (g_netplay->GetSlippiConnectStatus() != NetplayClient::ConnectStatus::CONNECTED) return chosen;
  if (bounded_remote_count() != 1 || opponent_runahead()) return chosen;
  const int ping = g_netplay->LastPingMs() > 0 ? g_netplay->LastPingMs()
                 : g_netplay->PreMatchPingMs() > 0 ? g_netplay->PreMatchPingMs() : g_netplay->RemotePingMs(0);
  if (ping <= 0) return chosen;   // no ping yet: the chosen delay as it is; the next ask looks again
  const double work = host::recent_sim_frame_work_ms();
  const bool on = has_room(chosen, ping, work) && host::recent_sim_frames_steady();
  if (!on && has_room(chosen, ping)) {   // a busy computer is not a final "no": the next ask looks again
    static unsigned busy_logged = 0;
    if (busy_logged++ % 300 == 0)
      host::log("slippi: late controller read: not now, this computer's frames are %s (%.1f ms of work, ping %d ms)",
                host::recent_sim_frames_steady() ? "too busy for the wait" : "missing their 60 Hz place, or too few seen yet", work, ping);
    return chosen;
  }
  latch = {g_netplay.get(), chosen, on};
  host::log("slippi: late controller read: %s (chosen delay %d, ping %d ms)",
            on ? "on, the game runs one frame less and waits inside each frame" : "off, the connection has no room for it", chosen, ping);
  return on ? chosen - 1 : chosen;
}

// Frame 1 of a game: `delay` is what the game took, `chosen` the delay chosen for it. A game running
// one frame less than its chosen delay got it from an answer above: the wait is on for that game.
static void begin(int delay, int chosen) {
  if (engaged && delay == base_delay - 1) return;   // frame 1 again, while the game waits for the other player
  engaged = enabled() && host::game_image && g_netplay && chosen >= 2 && delay == chosen - 1;
  base_delay = engaged ? chosen : 0;
  control.reset();
}
static void end() {
  if (engaged && control.frames())
    host::log("slippi: late controller read: this game waited %.1f ms a frame on average, so presses showed %.1f ms sooner than with delay %d",
              control.average_hold_ms(), control.saved_ms(), base_delay);
  if (engaged && g_netplay && control.went_badly()) {
    soured = g_netplay.get();
    host::log("slippi: late controller read: not offered again to this opponent (%llu pads came after their frame had started, %llu of %llu frames had no room for the wait)",
              (unsigned long long)control.late_arrivals(), (unsigned long long)control.short_frames(), (unsigned long long)control.frames());
  }
  engaged = false; base_delay = 0; latch = {};
}

// After this frame's pad went out, before the other player's inputs are read.
static void hold(int32_t frame, bool advancing) {
  if (!engaged || !g_netplay) return;
  double early = 0.0;
  const bool have_early = g_netplay->RemotePadEarlyMs(frame, &early);
  const double wait = control.step(frame, have_early, early, host::last_sim_frame_work_ms(), host::last_sim_frame_late());
  double waited = 0.0;
  if (!advancing) waited = host::tick_hold(wait / 1000.0) * 1000.0;   // a frame run to catch up does not wait
  control.note_waited(waited);
  if (control.frames() % 600 == 0)
    host::log("slippi: late controller read: wait %.1f ms now (%.1f waited this frame), %.1f on average; remote pads at least %.1f ms early without it; work %.1f ms; %.1f ms sooner than delay %d",
              wait, waited, control.average_hold_ms(), control.least_early_ms(), control.work_ms(), control.saved_ms(), base_delay);
}
}  // namespace late_read

// The input delay this match uses (MU 1.0.95's auto delay). Auto: a quarter of the round trip in frames,
// never under Slippi's default 2 nor over 4 (rollback covers the rest); with no ping measured, the set
// value. The game asks for it twice while a match is set up (the delay command, then the match state
// block), so the value is latched on the first ask that has a ping and held until the match ends: both
// asks must agree. A ping before the match exists only for an opponent on Melee Unlocked's build or
// ours (pre-match pings, 0xE2); Slippi Dolphin and older builds send none, and then the set delay is used.
static int chosen_delay() {
  if (!g_config.auto_delay) return g_config.delay;
  if (g_latched_delay > 0) return g_latched_delay;
  const int match_ping = g_netplay ? g_netplay->LastPingMs() : 0;
  const int ping = match_ping > 0 ? match_ping : g_netplay ? g_netplay->PreMatchPingMs() : 0;
  if (ping <= 0) {
    if (!g_netplay || g_netplay->GetSlippiConnectStatus() != NetplayClient::ConnectStatus::CONNECTED) return g_config.delay;
    bool received = false, pings = false;
    g_netplay->RemoteBuildPings(0, &received, &pings);
    const uint64_t now_ms = (uint64_t)std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
    const uint64_t connected_at = g_netplay->ConnectedAtMs();
    const bool waited = connected_at > 0 && now_ms > connected_at + 2000;
    if (!(received && !pings) && !waited) return g_config.delay;   // the ping is on its way: nothing latched yet
    g_latched_delay = g_config.delay;
    host::log("slippi: auto delay: no ping from this opponent, using the set delay %d", g_latched_delay);
    return g_latched_delay;
  }
  g_latched_delay = std::clamp((int)std::lround(ping / 4.0 / 16.683), 2, 4);
  host::log("slippi: auto delay: %s ping %d ms, %d frames", match_ping > 0 ? "match" : "pre-match", ping, g_latched_delay);
  return g_latched_delay;
}

// The delay the game is given: the chosen one, or one less with the late controller read. While a
// game runs it is the delay that game took.
int effective_delay() {
  if (g_in_online_match && late_read::engaged) return late_read::base_delay - 1;
  return late_read::offer(chosen_delay());
}

bool should_advance_online_frame(int32_t frame) {
  if (opponent_runahead()) return false;
  if (frame % ONLINE_LOCKSTEP_INTERVAL == 0) {
    // Right after a wait for inputs the samples are few (should_skip's check drops the old ones): no correction
    // from them here, the check there acts once enough are in.
    int32_t offset = g_sync_after_wait ? 0 : g_netplay->CalcTimeOffsetUs();
    float deviation = 0;
    // Slippi Dolphin's time sync: no correction from 250 us behind to 8 ms ahead, otherwise up to 1%.
    if (offset > -250 && offset < 8000) deviation = 0;
    else if (offset < 0) deviation = std::min(-offset / (3 * 16683.0f), 1.0f) * 0.01f;
    else deviation = std::min(offset / (3 * 16683.0f), 1.0f) * -0.005f;
    // Slippi Dolphin runs the console's 59.94 Hz (16683 us a frame) and its time sync is built on
    // that; the host ticks 16667 us, which left this side drifting ahead until the opponent sped up.
    host::set_emulation_speed(16667.0 / 16683.0 * (1.0 + deviation));
    const int32_t frame_time = 16683, t1 = 10000, t2 = frame_time + t1;
    g_fall_behind += offset < -t1 ? 1 : 0;
    g_fall_far_behind += offset < -t2 ? 1 : 0;
    bool slow = (offset < -t1 && g_fall_behind > 50) || (offset < -t2 && g_fall_far_behind > 15);
    if (slow && g_matchmaking->RemotePlayerCount() == 1)
      host::log("slippi: possible poor match performance detected (offset %d us)", offset);
    if (offset < -t2 && !g_currently_advancing) {
      g_currently_advancing = true;
      int max_adv = frame > 120 ? 3 : 0;
      g_frames_to_advance = std::min(((-offset - t1) / frame_time) + 1, max_adv);
      host::log("slippi: advancing on frame %d for time sync (offset %d us, %d frames)", frame, offset, g_frames_to_advance);
    }
  }
  if (g_frames_to_advance > 0) {
    if (frame % 5 != 0) return false;
    --g_frames_to_advance; ++g_match_advances;
    return true;
  }
  g_currently_advancing = false;
  return false;
}

// Returns whether the game is advancing a frame for time sync.
bool prepare_opponent_inputs(int32_t frame, bool should_skip, std::vector<uint8_t>& q) {
  q.clear();
  uint8_t frame_result = 1;
  auto st = g_netplay->GetSlippiConnectStatus();
  if (should_skip) frame_result = 2;
  else if (st != NetplayClient::ConnectStatus::CONNECTED) frame_result = 3;
  else if (should_advance_online_frame(frame)) frame_result = 4;
  q.push_back(frame_result);
  uint8_t remote_count = bounded_remote_count();
  q.push_back(remote_count);
  g_netplay->FillDroppedPlayerInputs(frame);
  std::unique_ptr<RemotePadOutput> results[REMOTE_PLAYER_MAX];
  int32_t latest_from_opps = -123 - 1;
  uint32_t last_checksum_frame = 0, last_checksum = 0;
  for (int i = 0; i < remote_count; ++i) {
    results[i] = g_netplay->GetSlippiRemotePad(i, ROLLBACK_MAX_FRAMES);
    if (results[i]->is_disconnected) continue;
    int32_t cf = results[i]->checksum_frame;
    if (cf > g_last_checksum_frame[i] && results[i]->checksum) {
      auto it = g_local_checksums.find(cf);
      if (it != g_local_checksums.end()) {
        g_last_checksum_frame[i] = cf; ++g_checksums_compared;
        if (it->second != results[i]->checksum) { ++g_checksums_mismatched; host::log("slippi: DESYNC: checksum mismatch at frame %d (ours %08X, player %u %08X)", cf, it->second, results[i]->player_idx, results[i]->checksum); }
        else if (g_checksums_compared % 20 == 0) host::log("slippi: checksums agree through frame %d (%u compared, %u mismatched)", cf, g_checksums_compared, g_checksums_mismatched);
      }
    }
    if (results[i]->latest_frame > latest_from_opps) {
      last_checksum_frame = (uint32_t)results[i]->checksum_frame;
      last_checksum = results[i]->checksum;
      latest_from_opps = results[i]->latest_frame;
    }
  }
  for (int i = 0; i < remote_count; ++i) {
    if (!results[i]->is_disconnected) { append_u32(q, (uint32_t)results[i]->checksum_frame); append_u32(q, results[i]->checksum); continue; }
    // A dropped player's checksums stop updating: the game gets someone else's to compare. Their frames
    // need no such trick, FillDroppedPlayerInputs keeps those up to date.
    append_u32(q, last_checksum_frame); append_u32(q, last_checksum);
  }
  for (int i = remote_count; i < REMOTE_PLAYER_MAX; ++i) { append_u32(q, 0); append_u32(q, 0); }
  int offset[REMOTE_PLAYER_MAX] = {};
  int32_t latest_read[REMOTE_PLAYER_MAX] = {};
  for (int i = 0; i < remote_count; ++i) {
    offset[i] = std::max(0, (results[i]->latest_frame - frame) * PAD_FULL_SIZE);
    int32_t latest = std::min(results[i]->latest_frame, frame);
    latest_read[i] = latest;
    append_u32(q, (uint32_t)latest);
  }
  for (int i = remote_count; i < REMOTE_PLAYER_MAX; ++i) { latest_read[i] = frame; append_u32(q, (uint32_t)frame); }
  append_u32(q, (uint32_t)*std::min_element(std::begin(latest_read), std::end(latest_read)));
  uint8_t latest_inputs[REMOTE_PLAYER_MAX][PAD_FULL_SIZE] = {};
  for (int i = 0; i < REMOTE_PLAYER_MAX; ++i) {
    std::vector<uint8_t> tx;
    if (i < remote_count && offset[i] < (int)results[i]->data.size()) tx.assign(results[i]->data.begin() + offset[i], results[i]->data.end());
    tx.resize(PAD_FULL_SIZE * ROLLBACK_MAX_FRAMES, 0);
    // The first input in the buffer is what the game loads when it has none for the frame
    std::memcpy(latest_inputs[i], tx.data(), PAD_FULL_SIZE);
    q.insert(q.end(), tx.begin(), tx.end());
  }
  // The frame each remote fighter despawns on, or 0. The game compares it with the frame it is
  // processing, which lands it on the same frame for everyone even during a rollback (3.7.0).
  for (int i = 0; i < REMOTE_PLAYER_MAX; ++i) append_u32(q, i < remote_count ? (uint32_t)results[i]->despawn_frame : 0u);
  // The inputs to use for each frame after each player's latest one, should the game have to predict
  // them: the latest input, or a newer input suggestion. Every prediction is checked against the real
  // input once it arrives, with a rollback where they differ.
  for (int i = 0; i < REMOTE_PLAYER_MAX; ++i) {
    uint8_t predictions[PAD_FULL_SIZE * ROLLBACK_MAX_FRAMES];
    for (int j = 0; j < ROLLBACK_MAX_FRAMES; ++j) std::memcpy(predictions + j * PAD_FULL_SIZE, latest_inputs[i], PAD_FULL_SIZE);
    if (i < remote_count) suggestions::fill_predictions(i, latest_read[i], results[i]->is_disconnected, latest_inputs[i], predictions);
    q.insert(q.end(), std::begin(predictions), std::end(predictions));
  }
  // Random bits the game sends with its next pad and mixes into the RNG seed. Not from the stage
  // generator: the opponent sees these and could work out its state from them.
  static std::random_device rng_bits;
  q.push_back((uint8_t)(rng_bits() & 0xFF));
  // Early inputs, Native only (its online code is native and reads past Slippi's reply; the Recomp's
  // game code reads the fixed reply and must get exactly that): per remote (three slots), a count and
  // then entries of target pad frame + 12-byte pad, for frames after that remote's latest confirmed
  // one. The game predicts a not-yet-confirmed frame from the newest entry up to it (shim/mu_online.c).
  if (host::game_image && early_inputs_accept()) {
    std::vector<host::early_input::Entry> entries;
    for (int i = 0; i < 3; ++i) {
      entries.clear();
      if (i < remote_count && !results[i]->is_disconnected) g_netplay->EarlyPads(i, latest_read[i], entries);
      if (entries.size() > (size_t)host::early_input::kMaxEntries) entries.resize(host::early_input::kMaxEntries);
      q.push_back((uint8_t)entries.size());
      for (const auto& e : entries) {
        append_u32(q, (uint32_t)e.target);
        q.insert(q.end(), e.pad, e.pad + host::early_input::kPadBytes);
        for (int k = host::early_input::kPadBytes; k < PAD_FULL_SIZE; ++k) q.push_back(0);
      }
    }
  }
  return frame_result == 4;
}

// Diagnostic, off unless MELEE_TRACE_ONLINE_FRAMES=1, Legacy only (it reads console addresses):
// each online command's frame beside the engine's frame counters (gm_80479D58: +0 bodies run,
// +8 unpaused bodies) and the pad queue (HSD_PadLibData: qread, qwrite, qcount). This is how the
// native engine's online frame numbering is matched to the console game's.
bool trace_online_frames() {
  static const bool on = [] {
    const char* v = std::getenv("MELEE_TRACE_ONLINE_FRAMES");
    return v && v[0] == '1';
  }();
  return on;
}
void trace_online_frame(const char* what, int32_t frame) {
  if (!trace_online_frames()) return;
  const uint32_t pad = 0x804C1F78u;
  host::log("online trace: %s frame %d engine unk0 %d unk8 %d pad qread %u qwrite %u qcount %u retrace %u",
            what, frame, (int32_t)host::rd32(0x80479D58u), (int32_t)host::rd32(0x80479D60u),
            host::rd8(pad + 1), host::rd8(pad + 2), host::rd8(pad + 3), host::retrace_count());
}

// Input suggestions (3.7.0) smooth the connection between two humans: a bot is expected to make the
// connection feel good on its own, so they are off whenever a bot is in the game, on either side.
void start_input_suggestions(uint8_t delay, uint8_t input_source_port) {
  bool bot = false;
  for (const auto& p : g_matchmaking->GetPlayerInfo()) bot |= p.is_bot;
  suggestions::GameConfig c;
  c.enabled = g_config.input_suggestions && !bot;
  c.local_player_idx = (uint8_t)std::clamp(g_matchmaking->LocalPlayerIndex(), 0, PLAYER_COUNT_MAX - 1);
  c.remote_player_count = bounded_remote_count();
  c.delay = delay;
  c.source_port = input_source_port < 4 ? host::input_port_adapter(input_source_port) : -1;
  // Any other controller: read about once a millisecond by the sampler (slippi_net.cpp).
  c.sample_port = c.source_port < 0 && input_source_port < 4 ? input_source_port : -1;
  suggestions::start_game(c);
  if (c.enabled && c.sample_port >= 0) start_suggestion_sampler();
}

// Tells input suggestions how many times the game has polled the controller, what it sent this frame
// and whether it is advancing a frame, so it knows which frame the next adapter reports are for.
void report_input_suggestions_frame(int32_t frame, bool is_skip, bool is_advancing, uint8_t input_source_port, const uint8_t* inputs) {
  suggestions::LocalFrame info;
  info.frame = frame;
  info.is_skip = is_skip;
  info.is_advancing = is_advancing;
  const int adapter_port = input_source_port < 4 ? host::input_port_adapter(input_source_port) : -1;
  if (adapter_port >= 0) { info.has_poll = true; info.poll_count = host::gcadapter_game_polls(adapter_port); }
  else if (input_source_port < 4) { info.has_poll = true; info.poll_count = host::input_game_polls(); }   // the sampler's count
  std::memcpy(info.sent_pad.data(), inputs, suggestions::PAD_SIZE);
  if (auto s = suggestions::on_local_frame(info); s && g_netplay) g_netplay->SendSlippiPadSuggestion(s->target_frame, s->seq, s->pad.data());
}

void handle_online_inputs(const uint8_t* payload, uint32_t payload_len, std::vector<uint8_t>& q) {
  q.clear();
  const uint8_t* guests = lobby_hooks::guest_pads(payload, payload_len);   // a lobby match's, else null
  int32_t frame = (int32_t)be32(payload), finalized = (int32_t)be32(payload + 4);
  trace_online_frame("inputs", frame);
  uint32_t finalized_checksum = be32(payload + 8);
  uint8_t delay = payload[12];
  const uint8_t* inputs = payload + 13;
  const uint8_t input_source_port = payload[25];   // the controller port the game reads the local player from
  const bool is_leaving = payload[26] != 0;         // the local player chose to leave (LRAS)
  if (frame == 1) {
    g_available_savestates.clear();
    g_active_savestates.clear();
    // The Recomp's snapshots only: the Native engine's host takes its own (B1/B2 never come here, source_host.cpp
    // native_capture). Built on Native they read the heap's bounds from the Recomp's addresses, which hold other data
    // there: 2.3 GB each, seven of them, at the first online frame (the user's lobby match, 2026-12-20).
    if (!host::native_retrace)
      for (int i = 0; i < ROLLBACK_MAX_FRAMES; ++i) g_available_savestates.push_back(std::make_unique<Savestate>());
    for (auto& c : g_stall_frame_counts) c = 0;
    g_frames_to_skip = 0; g_currently_skipping = false; g_sync_after_wait = false;
    g_frames_to_advance = 0; g_currently_advancing = false; g_fall_behind = 0; g_fall_far_behind = 0;
    g_local_selections.Reset();
    g_match_rollbacks_start = g_rollbacks; g_match_stalls = 0; g_match_delay = delay;
    g_match_input_waits = 0; g_match_advances = 0; g_input_wait_frames = 0;
    if (g_netplay) { g_netplay->GetAndResetAvgPingMs(); g_netplay->StartSlippiGame(); }
    host::log("slippi: online game starts, delay %d frames, direct peer to peer", (int)delay);
    g_in_online_match = true;
    g_online_game_running = true;
    if (g_user) g_user->ResetOnlineCompatibility();  // the next game needs its own fresh check
    host::input_mark_match_start();
    g_local_checksums.clear(); g_checksums_compared = 0; g_checksums_mismatched = 0; std::fill(std::begin(g_last_checksum_frame), std::end(g_last_checksum_frame), 0);
    start_input_suggestions(delay, input_source_port);
    const int chosen_for_game = chosen_delay();
    if (g_config.auto_delay) g_latched_delay = (int)delay;   // the delay the game took: later answers this match agree
    late_read::begin(delay, chosen_for_game);
    // Early inputs: watch the controller for the match; sent only to peers whose build takes them.
    host::early_input::reset_stats();
    // Movement updates only where every player is on this build: a lobby room's match (MELEE_EARLY_MOVEMENT=0|1: tests).
    {
      const char* v = std::getenv("MELEE_EARLY_MOVEMENT");
      host::early_input::set_movement(v && *v ? *v != '0' : lobby_match());
    }
    // The stick guess, in the same matches: a stick let go is sent at the centre (MELEE_EARLY_GUESS=0 off, 1 releases,
    // 2 releases and flicks). Its score is taken at the moment an early pad must leave to be used on this connection:
    // half the ping, less the frames of delay.
    {
      const char* v = std::getenv("MELEE_EARLY_GUESS");
      const int ping = g_netplay ? g_netplay->PreMatchPingMs() : 0;
      const double lead = ping > 0 ? (ping / 2.0 - delay * 16.683 + 1.0) / 1000.0 : 0.008;
      host::early_input::set_guess(v && *v ? std::atoi(v) : lobby_match() ? 2 : 0, lead);
    }
    if (early_inputs_enabled()) host::early_input::start(send_early_pad);
  }
  // Leaving ends the game here the same way as losing the connection; the others take it for a disconnect too.
  if (is_leaving && !is_disconnected()) g_netplay->ForceDisconnect();
  if (is_disconnected()) {
    q.push_back(3);
    return;
  }
  if (frame % 30 == 0) host::log("slippi: online frame %d wall %.3f s retrace %u rollbacks %llu", frame, host::now_seconds(), host::retrace_count(), (unsigned long long)g_rollbacks);
  if (finalized > 0 && finalized_checksum) { g_local_checksums[finalized] = finalized_checksum; while (g_local_checksums.size() > 600) g_local_checksums.erase(g_local_checksums.begin()); }
  g_netplay->DropOldRemoteInputs(finalized);
  const bool skip = should_skip_online_frame(frame, finalized) != FrameSkip::NONE;
  if (skip) { ++g_match_stalls; g_netplay->SendSlippiPad(nullptr); host::early_input::note_skipped(); }
  else {
    if (frame == 1) for (int i = 1; i <= delay; ++i) g_netplay->SendSlippiPad(std::make_unique<Pad>(i));
    g_netplay->SendSlippiPad(std::make_unique<Pad>(frame + delay, finalized, finalized_checksum, inputs), guests);
    host::input_note_pad_frame(frame);
    host::early_input::note_sent_pad(frame + delay, inputs);
    late_read::hold(frame, g_currently_advancing || g_frames_to_advance > 0);
  }
  // Input suggestions need to know whether the game advances a frame, decided while preparing the inputs
  const bool advancing = prepare_opponent_inputs(frame, skip, q);
  report_input_suggestions_frame(frame, skip, advancing, input_source_port, inputs);
  host::early_input::note_frame_done(skip, advancing, inputs);
}

void handle_capture_savestate(const uint8_t* payload) {
  if (is_disconnected()) return;
  int32_t frame = (int32_t)be32(payload);
  trace_online_frame("capture", frame);
  g_frames_captured.fetch_add(1, std::memory_order_relaxed);
  std::unique_ptr<Savestate> ss;
  if (!g_available_savestates.empty()) { ss = std::move(g_available_savestates.back()); g_available_savestates.pop_back(); }
  else if (!g_active_savestates.empty()) { auto it = g_active_savestates.begin(); ss = std::move(it->second); g_active_savestates.erase(it); }
  else {
    // Both pools are empty: no online game has started them, or this is the native game, which keeps
    // its own snapshots and creates none here. There is nothing to capture into.
    static bool logged = false;
    if (!logged) { logged = true; host::log("slippi: savestate capture for frame %d ignored: no savestate pool", frame); }
    return;
  }
  if (g_active_savestates.count(frame)) { g_available_savestates.push_back(std::move(g_active_savestates[frame])); g_active_savestates.erase(frame); }
  ss->Capture();
  g_active_savestates[frame] = std::move(ss);
}

void handle_load_savestate(const uint8_t* payload) {
  int32_t frame = (int32_t)be32(payload);
  trace_online_frame("load", frame);
  if (!g_active_savestates.count(frame)) { host::log("slippi: savestate for frame %d does not exist", frame); return; }
  std::vector<PreserveBlock> blocks;
  for (int i = 4; i + 8 <= 32 && be32(payload + i) != 0; i += 8)
    blocks.push_back({be32(payload + i), be32(payload + i + 4)});
  g_active_savestates[frame]->Load(blocks);
  ++g_rollbacks;
  // The next frame the game finishes continues from this older state, not from the frame on screen.
  // Blending the two (sub-frame animation) would draw positions that never existed on either
  // timeline, which on continuously animated stages showed as a glitch that only ever happened
  // online. The renderer holds exact frames across it instead. Training Mode's savestates use this
  // same load outside an online match; those are hard cuts.
  gx::mark_discontinuity(is_online_match());
  for (auto& kv : g_active_savestates) g_available_savestates.push_back(std::move(kv.second));
  g_active_savestates.clear();
}

// ---------------------------------------------------------------- lobby
void start_find_match(const uint8_t* payload) {
  Matchmaking::MatchSearchSettings search;
  search.mode = (Matchmaking::OnlinePlayMode)payload[0];
  // Ranked is Slippi's own client's: this build is not approved for it.
  if (search.mode == Matchmaking::RANKED) {
    g_forced_error = "Ranked is not available in this build. Play Unranked, Direct or Teams.";
    return;
  }
  std::string sj((const char*)payload + 1, 18);
  sj.erase(std::find(sj.begin(), sj.end(), '\0'), sj.end());
  if (search.mode == Matchmaking::DIRECT) g_direct_codes->AddOrUpdateCode(shiftjis_to_utf8(sj));
  else if (search.mode == Matchmaking::TEAMS) g_teams_codes->AddOrUpdateCode(shiftjis_to_utf8(sj));
  search.connect_code = sj;
  g_last_search = search;
  if (Matchmaking::IsFixedRulesMode(search.mode)) {
    if (g_local_selections.character_id >= 26) { g_forced_error = "The character you selected is not allowed in this mode"; return; }
    if (g_local_selections.is_stage_selected &&
        std::find(g_allowed_stages.begin(), g_allowed_stages.end(), g_local_selections.stage_id) == g_allowed_stages.end()) {
      g_forced_error = "The stage being requested is not allowed in this mode"; return;
    }
  } else if (search.mode == Matchmaking::TEAMS && g_local_selections.character_id >= 26) {
    g_forced_error = "The character you selected is not allowed in this mode"; return;
  }
  if (!enet_ready()) { g_forced_error = "Networking unavailable"; return; }
  g_matchmaking->FindMatch(search);
}

bool tag_matches_input(const uint8_t* input, uint8_t len, const std::string& tag) {
  std::string jis = utf8_to_shiftjis(tag);
  for (int i = 0; i < len; ++i) {
    uint8_t a = i * 2 < (int)jis.size() ? (uint8_t)jis[i * 2] : 0, b = i * 2 + 1 < (int)jis.size() ? (uint8_t)jis[i * 2 + 1] : 0;
    if (input[i * 3] != a || input[i * 3 + 1] != b) return false;
  }
  return true;
}

void handle_name_entry_load(const uint8_t* payload, std::vector<uint8_t>& q) {
  // The field holds 8 characters (24 bytes of payload); a longer length from the game is cut to that.
  uint8_t len = std::min<uint8_t>(payload[24], 8);
  uint32_t initial = be32(payload + 25);
  uint8_t scroll = payload[29], mode = payload[30];
  DirectCodes* history = mode == Matchmaking::TEAMS ? g_teams_codes.get() : g_direct_codes.get();
  uint32_t cur = initial;
  if (scroll == 1) ++cur;
  else if (scroll == 2) cur = cur > 0 ? cur - 1 : cur;
  else if (scroll == 3) cur = 0;
  std::string tag = "1";
  while (cur < (uint32_t)history->length()) {
    tag = history->get((int)cur);
    if (tag_matches_input(payload, len, tag)) break;
    cur = scroll == 2 ? cur - 1 : cur + 1;
  }
  tag = history->get((int)cur);
  if (tag == "1") {
    std::string init_tag = history->get((int)initial);
    if (tag_matches_input(payload, len, init_tag)) { tag = init_tag; cur = initial; }
  }
  q.clear();
  if (tag == "1") {
    q.push_back(0);
    q.insert(q.end(), payload, payload + 3 * len);
    q.insert(q.end(), 3 * (8 - len), 0);
    q.push_back(len);
    append_u32(q, initial);
    return;
  }
  q.push_back(1);
  std::string jis = utf8_to_shiftjis(tag);
  for (int i = 0; i < 8; ++i) {
    for (int j = i * 2; j < i * 2 + 2; ++j) q.push_back(j < (int)jis.size() ? (uint8_t)jis[j] : 0);
    q.push_back(0);
  }
  q.push_back((uint8_t)(jis.size() / 2));
  append_u32(q, cur);
}

void set_match_selections(const uint8_t* payload) {
  PlayerSelections s;
  s.team_id = payload[0];
  s.character_id = payload[1];
  s.character_color = payload[2];
  s.is_character_selected = payload[3] != 0;
  s.stage_id = be16(payload + 4);
  uint8_t stage_option = payload[6];
  s.alt_stage_mode = payload[8];
  s.is_stage_selected = stage_option == 1 || stage_option == 3;
  if (stage_option == 3) s.stage_id = random_stage();
  s.rng_offset = g_rng() % 0xFFFF;
  const auto& local_peer = Matchmaking::local_peer;
  if (local_peer.enabled && local_peer.test_stage >= 0) {
    s.stage_id = static_cast<uint16_t>(local_peer.test_stage);
    s.is_stage_selected = true;
    host::log("slippi: local regression stage forced to %u", s.stage_id);
  }
  g_local_selections.Merge(s);
  if (g_netplay) g_netplay->SetMatchSelections(g_local_selections);
}

void prepare_online_match_state(std::vector<uint8_t>& q);

// Retrace of the last CMD_GET_MATCH_STATE. The game polls it every frame the online menus are up
// (mode select, the online character select, waiting for the opponent) and never during a match,
// so it is the signal for "the player is in the online menus right now".
uint32_t g_last_match_state_retrace = 0;

void prepare_online_match_state(std::vector<uint8_t>& q) {
  g_last_match_state_retrace = host::retrace_count();
  host::set_emulation_speed(1.0);
  static std::vector<uint8_t> block = {
      0x32, 0x01, 0x86, 0x4C, 0xC3, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0x6E, 0x00, 0x1F, 0x00, 0x00,
      0x01, 0xE0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF,
      0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x3F, 0x80, 0x00, 0x00, 0x3F, 0x80, 0x00, 0x00, 0x3F, 0x80,
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x14, 0x00, 0x04, 0x01, 0x00, 0x00, 0x00, 0x00, 0x09, 0x00, 0x78, 0x00,
      0xC0, 0x00, 0x04, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x3F, 0x80, 0x00, 0x00, 0x3F, 0x80,
      0x00, 0x00, 0x3F, 0x80, 0x00, 0x00, 0x05, 0x00, 0x04, 0x01, 0x00, 0x01, 0x00, 0x00, 0x09, 0x00, 0x78, 0x00,
      0xC0, 0x00, 0x04, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x3F, 0x80, 0x00, 0x00, 0x3F, 0x80,
      0x00, 0x00, 0x3F, 0x80, 0x00, 0x00, 0x15, 0x03, 0x04, 0x00, 0x00, 0xFF, 0x00, 0x00, 0x09, 0x00, 0x78, 0x00,
      0xC0, 0x00, 0x04, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x3F, 0x80, 0x00, 0x00, 0x3F, 0x80,
      0x00, 0x00, 0x3F, 0x80, 0x00, 0x00, 0x15, 0x03, 0x04, 0x00, 0x00, 0xFF, 0x00, 0x00, 0x09, 0x00, 0x78, 0x00,
      0xC0, 0x00, 0x04, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x3F, 0x80, 0x00, 0x00, 0x3F, 0x80,
      0x00, 0x00, 0x3F, 0x80, 0x00, 0x00, 0x21, 0x03, 0x04, 0x00, 0x00, 0xFF, 0x00, 0x00, 0x09, 0x00, 0x78, 0x00,
      0x40, 0x00, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x3F, 0x80, 0x00, 0x00, 0x3F, 0x80,
      0x00, 0x00, 0x3F, 0x80, 0x00, 0x00, 0x21, 0x03, 0x04, 0x00, 0x00, 0xFF, 0x00, 0x00, 0x09, 0x00, 0x78, 0x00,
      0x40, 0x00, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x3F, 0x80, 0x00, 0x00, 0x3F, 0x80,
      0x00, 0x00, 0x3F, 0x80, 0x00, 0x00,
  };
  q.clear();
  Matchmaking::ProcessState mm_state = !g_forced_error.empty() ? Matchmaking::ERROR_ENCOUNTERED : g_matchmaking->GetMatchmakeState();
  q.push_back((uint8_t)mm_state);
  uint8_t local_ready = g_local_selections.is_character_selected ? 1 : 0;
  uint8_t remote_ready = 0;
  UserInfo me = g_user->GetUserInfo();
  uint16_t alt_stage_mode = 0;
  if (mm_state == Matchmaking::CONNECTION_SUCCESS) {
    g_local_player_index = (uint8_t)std::clamp(g_matchmaking->LocalPlayerIndex(), 0, PLAYER_COUNT_MAX - 1);
    if (!g_netplay) {
      g_netplay = g_matchmaking->GetNetplayClient();
      g_recent_mm_result = g_matchmaking->GetMatchmakeResult();
      g_allowed_stages = g_recent_mm_result.stages;
      if (g_allowed_stages.empty()) g_allowed_stages = {0x2, 0x3, 0x8, 0x1C, 0x1F, 0x20};
      g_stage_pool.clear();
      if (!lobby_match()) g_local_selections.stage_id = random_stage();   // a lobby match keeps the lobby's stage
      lobby_hooks::send_guest_selections(g_local_selections);
      g_netplay->SetMatchSelections(g_local_selections);
    }
    bool connected = g_netplay->GetSlippiConnectStatus() == NetplayClient::ConnectStatus::CONNECTED;
    const bool goes_on = lobby_goes_on();   // Stadium's scenes: without who dropped
    const auto there = g_netplay->GetActivePlayerIndices();
    if (there.size() != bounded_remote_count() && !goes_on) connected = false;
    if (connected) {
      const MatchInfo mi = g_netplay->GetMatchInfo();
      remote_ready = 1;
      uint8_t remote_count = bounded_remote_count();
      for (int i = 0; i < remote_count; ++i) if (!mi.remote[i].is_character_selected && !(goes_on && !there.count(mi.remote[i].player_idx))) remote_ready = 0;
      if (local_ready && remote_ready && !Matchmaking::local_peer.enabled && !lobby_match()) {
        std::string version_error;
        const int version = g_user->PollOnlineCompatibility(&version_error);
        if (version < 0) {
          cleanup_connection();
          g_forced_error = version_error;
          prepare_online_match_state(q);
          return;
        }
        if (version == 0) remote_ready = 0;  // fresh verification, including an existing connection's rematch
      }
      if (remote_count == 1) {
        bool decider = g_netplay->IsDecider();
        g_local_player_index = decider ? 0 : 1;
        g_remote_player_index = decider ? 1 : 0;
      }
    } else {
      cleanup_connection();
      prepare_online_match_state(q);
      return;
    }
    if (!g_play_session_active) g_play_session_active = true;
  } else {
    g_netplay = nullptr;
  }
  uint32_t rng_offset = 0;
  std::string local_name, opp_name;
  uint8_t chat_message_id = 0, chat_message_player_idx = 0, sent_chat_message_id = 0;
  q.push_back(local_ready);
  q.push_back(remote_ready);
  q.push_back(g_local_player_index);
  q.push_back(g_remote_player_index);
  if (g_netplay) {
    bool single = g_matchmaking && g_matchmaking->RemotePlayerCount() == 1;
    bool chat = chat_enabled();
    sent_chat_message_id = g_netplay->GetSlippiRemoteSentChatMessage(chat);
    if (sent_chat_message_id <= 0) {
      PlayerSelections rm = g_netplay->GetSlippiRemoteChatMessage(chat);
      chat_message_id = (uint8_t)rm.message_id;
      chat_message_player_idx = rm.player_idx;
      if (chat_message_id == CHAT_MSG_CHAT_DISABLED && !single) chat_message_id = chat_message_player_idx = 0;
    } else {
      chat_message_player_idx = g_local_player_index;
    }
    if (single || !g_matchmaking) chat_message_player_idx = sent_chat_message_id > 0 ? g_local_player_index : g_remote_player_index;
    local_name = me.display_name;
  }
  if (local_ready && remote_ready) {
    bool decider = g_netplay->IsDecider();
    uint8_t remote_count = bounded_remote_count();
    const MatchInfo mi = g_netplay->GetMatchInfo();
    PlayerSelections lps = mi.local;
    PlayerSelections rps[REMOTE_PLAYER_MAX];
    for (int i = 0; i < REMOTE_PLAYER_MAX; ++i) rps[i] = mi.remote[i];
    bool local_char_ok = lps.character_id < 26, remote_char_ok = true;
    for (int i = 0; i < remote_count; ++i) if (rps[i].character_id >= 26) remote_char_ok = false;
    std::vector<PlayerSelections*> ordered(remote_count + 1, nullptr);
    if (lps.player_idx < ordered.size()) ordered[lps.player_idx] = &lps;
    for (int i = 0; i < remote_count; ++i) if (rps[i].player_idx < ordered.size()) ordered[rps[i].player_idx] = &rps[i];
    for (auto& o : ordered) if (!o) o = &lps;   // defensive: never dereference a hole
    for (size_t i = 0; i < g_overwrite_selections.size() && i < ordered.size(); ++i) {
      ordered[i]->character_id = g_overwrite_selections[i].character_id;
      ordered[i]->character_color = g_overwrite_selections[i].character_color;
      ordered[i]->stage_id = g_overwrite_selections[i].stage_id;
    }
    uint16_t stage_id = 0x1F;
    for (auto* s : ordered) { if (!s->is_stage_selected) continue; stage_id = s->stage_id; alt_stage_mode = s->alt_stage_mode; break; }
    if (Matchmaking::local_peer.enabled && Matchmaking::local_peer.test_stage >= 0) {
      // Force the final host-built setup packet too: each test peer may have sent its menu choice
      // before the other peer finished connecting, so the earlier local selection override alone
      // is not sufficient to make a deterministic local regression match.
      stage_id = static_cast<uint16_t>(Matchmaking::local_peer.test_stage);
      host::log("slippi: local regression match stage %u", stage_id);
    }
    // A selection can arrive marked "stage picked" with stage 0, which is no stage (B-528: game 3 of a set; the stage
    // load found no music for it and stopped at ground.c). Both games then take the same legal stage, chosen by the
    // rng offset both sides already agree on, instead of starting a match on nothing.
    if (stage_id == 0) {
      static const uint16_t kLegal[] = {2, 3, 8, 28, 31, 32};   // FoD, Stadium, Yoshi's, Dream Land, Battlefield, FD
      const uint32_t agreed = decider ? lps.rng_offset : rps[0].rng_offset;
      stage_id = kLegal[agreed % 6];
      host::log("slippi: the selections named no stage (0); both games take stage %u", (unsigned)stage_id);
    }
    if (Matchmaking::IsFixedRulesMode(g_last_search.mode)) {
      if (!local_char_ok) { cleanup_connection(); g_forced_error = "The character you selected is not allowed in this mode"; prepare_online_match_state(q); return; }
      if (!remote_char_ok) { cleanup_connection(); prepare_online_match_state(q); return; }
      if (std::find(g_allowed_stages.begin(), g_allowed_stages.end(), stage_id) == g_allowed_stages.end()) { cleanup_connection(); prepare_online_match_state(q); return; }
    } else if (g_last_search.mode == Matchmaking::TEAMS) {
      if (!local_char_ok) { cleanup_connection(); g_forced_error = "The character you selected is not allowed in this mode"; prepare_online_match_state(q); return; }
      if (!remote_char_ok) { cleanup_connection(); prepare_online_match_state(q); return; }
    } else if (g_last_search.mode == Matchmaking::DIRECT) {
      // Characters and stages past the retail ones do not exist in this game.
      bool foreign = !local_char_ok || stage_id > 0x55;
      for (int i = 0; i < remote_count; ++i) if (rps[i].character_id >= 26) foreign = true;
      if (foreign) {
        cleanup_connection();
        g_forced_error = "Your opponent is on a different build (their character or stage is not in this game)";
        host::log("slippi: %s", g_forced_error.c_str());
        prepare_online_match_state(q);
        return;
      }
    }
    rng_offset = decider || lobby_goes_on() ? lps.rng_offset : rps[0].rng_offset;   // (a round's is the same from everyone)
    uint8_t first_team = ordered[0]->team_id;
    bool all_same_team = true;
    for (auto* s : ordered) if (s->team_id != first_team) all_same_team = false;
    static const uint8_t perms[6][4] = {{0, 0, 1, 1}, {1, 1, 0, 0}, {0, 1, 1, 0}, {1, 0, 0, 1}, {0, 1, 0, 1}, {1, 0, 1, 0}};
    const uint8_t* team_assign = perms[rng_offset % 6];
    bool teams = g_last_search.mode == Matchmaking::TEAMS;
    for (auto* s : ordered) {
      if (!s->is_character_selected) continue;
      uint8_t team = teams ? s->team_id : 0;
      if (teams && all_same_team) team = team_assign[s->player_idx];
      block[0x60 + s->player_idx * 0x24] = s->character_id;
      block[0x63 + s->player_idx * 0x24] = s->character_color;
      block[0x67 + s->player_idx * 0x24] = 0;
      block[0x69 + s->player_idx * 0x24] = team;
    }
    std::unordered_map<uint16_t, uint8_t> color_counts;
    for (int i = 0; i < PLAYER_COUNT_MAX; ++i) {
      if (block[0x61 + i * 0x24] != 0) continue;
      uint8_t char_id = block[0x60 + i * 0x24], color = block[0x63 + i * 0x24], team = block[0x69 + i * 0x24];
      char_id = char_id == 0x13 ? 0x12 : char_id;
      uint16_t key = (uint16_t)((char_id << 8) | (teams ? team : color));
      uint8_t& count = color_counts[key];
      block[0x67 + 0x24 * i] = count;
      count += 1;
    }
    block[0x8] = teams ? 1 : 0;
    block[0x61 + 2 * 0x24] = remote_count >= 2 ? 0 : 3;
    block[0x61 + 3 * 0x24] = remote_count >= 3 ? 0 : 3;
    block[0xE] = (uint8_t)(stage_id >> 8); block[0xF] = (uint8_t)stage_id;
    bool pause_allowed = g_last_search.mode == Matchmaking::DIRECT;
    block[2] = pause_allowed ? (block[2] & 0xF7) : (block[2] | 0x8);
    bool stage_selection_mode = g_last_search.mode == Matchmaking::DIRECT || g_last_search.mode == Matchmaking::TEAMS;
    if (!stage_selection_mode) alt_stage_mode = 0;
    // Every game starts at 4 stocks and 0%; the timer is written below.
    for (int i = 0; i < 4; ++i) {
      block[0x62 + i * 0x24] = 4;
      block[0x70 + i * 0x24] = 0; block[0x71 + i * 0x24] = 0;
    }
    // One line per distinct match setup (this runs every frame both sides are ready), so multi-
    // instance test logs show the teams, characters and stage every peer agreed on.
    {
      char setup[160];
      int len = std::snprintf(setup, sizeof setup, "teams %d stage %u rng %08X:", teams ? 1 : 0, (unsigned)stage_id, rng_offset);
      for (int i = 0; i < PLAYER_COUNT_MAX && len > 0 && len < (int)sizeof setup; ++i)
        if (block[0x61 + i * 0x24] == 0)
          len += std::snprintf(setup + len, sizeof setup - len, " P%d char %u color %u team %u", i + 1, block[0x60 + i * 0x24],
                               block[0x63 + i * 0x24], block[0x69 + i * 0x24]);
      static std::string last_setup;
      if (last_setup != setup) { last_setup = setup; host::log("slippi: match setup %s", setup); }
    }
  }
  // Every mode, Party included since 3.7.0: stocks with an 8 minute timer.
  {
    block[0x0] = 0x32; block[0x3] = 0x4C;
    uint32_t t = 8 * 60;
    // Tests only: MELEE_ONLINE_TEST_TIMER=<seconds> ends a match quickly so the
    // result reporting can be exercised.
    if (const char* test_timer = std::getenv("MELEE_ONLINE_TEST_TIMER")) t = (uint32_t)std::atoi(test_timer);
    block[0x10] = (uint8_t)(t >> 24); block[0x11] = (uint8_t)(t >> 16); block[0x12] = (uint8_t)(t >> 8); block[0x13] = (uint8_t)t;
  }
  block[0xB] = 0xFF;
  uint64_t items = 0xF80000000F000000ull;
  if (g_recent_mm_result.items != 0) { items |= (uint64_t)g_recent_mm_result.items << 28; block[0xB] = 3; }
  for (int i = 0; i < 8; ++i) block[0x23 + i] = (uint8_t)(items >> (56 - 8 * i));
  append_u32(q, rng_offset);
  q.push_back((uint8_t)effective_delay());
  q.push_back(sent_chat_message_id);
  q.push_back(chat_message_id);
  q.push_back(chat_message_player_idx);
  std::array<uint8_t, 2> ranks{};
  q.push_back(ranks[0]);
  q.push_back(ranks[1]);
  std::string ln = convert_string_for_game(local_name, 15);
  q.insert(q.end(), ln.begin(), ln.end());
  for (int i = 0; i < 4; ++i) { std::string n = convert_string_for_game(g_matchmaking->GetPlayerName((uint8_t)i), 15); q.insert(q.end(), n.begin(), n.end()); }
  std::vector<std::string> opponent_names;
  int team_idx = block[0x69 + g_local_player_index * 0x24];
  for (int i = 0; i < 4; ++i) {
    bool teams = g_last_search.mode == Matchmaking::TEAMS;
    bool same_team = block[0x69 + i * 0x24] == team_idx;
    bool human = block[0x61 + i * 0x24] == 0;
    if (g_local_player_index == i || !human || (same_team && teams)) continue;
    std::string n = g_matchmaking->GetPlayerName((uint8_t)i);
    if (!n.empty()) opponent_names.push_back(n);
  }
  size_t num_opp = opponent_names.empty() ? 1 : opponent_names.size();
  int chars_per_name = (int)((15 - (num_opp - 1)) / num_opp);
  std::string opp_text;
  for (auto& n : opponent_names) { if (!opp_text.empty()) opp_text += "/"; opp_text += truncate_length_char(n, chars_per_name); }
  opp_name = convert_string_for_game(opp_text, 15);
  q.insert(q.end(), opp_name.begin(), opp_name.end());
  auto players = g_matchmaking->GetPlayerInfo();
  for (int i = 0; i < 4; ++i) { std::string c = convert_connect_code_for_game(i < (int)players.size() ? players[i].connect_code : ""); q.insert(q.end(), c.begin(), c.end()); }
  for (int i = 0; i < 4; ++i) { std::string uid = i < (int)players.size() ? players[i].uid : ""; uid.resize(29); q.insert(q.end(), uid.begin(), uid.end()); }
  std::string err = convert_string_for_game(!g_forced_error.empty() ? g_forced_error : g_matchmaking->GetErrorMessage(), 120);
  q.insert(q.end(), err.begin(), err.end());
  q.insert(q.end(), block.begin(), block.end());
  std::string match_id = g_recent_mm_result.id;
  match_id.resize(51);
  q.insert(q.end(), match_id.begin(), match_id.end());
  q.push_back((uint8_t)alt_stage_mode);
  // Each player's rank standing and ranked mmr, then whether each is a bot account, which the game
  // records in the replay (3.7.0).
  for (int i = 0; i < 4; ++i) {
    const UserInfo info = i < (int)players.size() ? players[i] : UserInfo();
    uint32_t rating, mmr;
    std::memcpy(&rating, &info.ranked_rating, 4);
    std::memcpy(&mmr, &info.ranked_mmr, 4);
    append_u32(q, rating);
    append_u32(q, info.ranked_update_count);
    q.push_back((uint8_t)(info.ranked_global_placement >> 8)); q.push_back((uint8_t)info.ranked_global_placement);
    q.push_back((uint8_t)(info.ranked_regional_placement >> 8)); q.push_back((uint8_t)info.ranked_regional_placement);
    append_u32(q, mmr);
  }
  for (int i = 0; i < 4; ++i) q.push_back((uint8_t)(i < (int)players.size() && players[i].is_bot));
}

void prepare_online_status(std::vector<uint8_t>& q) {
  q.clear();
  g_user->AttemptLogin();
  UserInfo me = g_user->GetUserInfo();
  uint8_t app_state = 0;
  if (g_user->IsLoggedIn()) app_state = 1;   // version check: this port speaks SLIPPI_SEMVER; the server enforces the rest
  q.push_back(app_state);
  std::string name = convert_string_for_game(me.display_name, 15);
  q.insert(q.end(), name.begin(), name.end());
  std::string code = convert_connect_code_for_game(me.connect_code);
  q.insert(q.end(), code.begin(), code.end());
}

void handle_report_game(const uint8_t* p) {
  // ReportGameQuery (packed, big-endian fields): mode, frameLength, gameIndex, tiebreakIndex, winnerIdx, gameEndMethod, lrasInitiator, syncedTimer, players[4], gameInfoBlock[312]
  uint8_t mode = p[0];
  uint32_t frames = be32(p + 1), game_index = be32(p + 5), tiebreak = be32(p + 9);
  int8_t winner = (int8_t)p[13]; uint8_t end_method = p[14]; int8_t lras = (int8_t)p[15];
  const uint8_t* players = p + 20;
  const uint8_t* info_block = players + 4 * 9;
  int stage = be16(info_block + 0xE);
  host::log("slippi: game report: mode %u, %u frames, game %u, tiebreak %u, winner %d, end %u, lras %d, stage %d",
            mode, frames, game_index, tiebreak, winner, end_method, lras, stage);
  host::log("slippi: online game summary: delay %d frames, average ping %.1f ms, %llu rollbacks, %llu stalled frames, %llu waits for the other player, %llu frames advanced, %u frames",
            g_match_delay, g_netplay ? g_netplay->GetAndResetAvgPingMs() : 0.0,
            (unsigned long long)(g_rollbacks - g_match_rollbacks_start), (unsigned long long)g_match_stalls,
            (unsigned long long)g_match_input_waits, (unsigned long long)g_match_advances, frames);
  {
    // Exactly CEXISlippi::handleReportGame: one report per game with every slot's result.
    UserInfo me = g_user->GetUserInfo();
    report::GameReport r;
    r.uid = me.uid; r.play_key = me.play_key; r.match_id = g_recent_mm_result.id; r.replay_path = slippi::last_replay_path();
    r.online_mode = mode; r.duration_frames = frames; r.game_index = game_index; r.tiebreak_index = tiebreak;
    r.winner_index = winner; r.game_end_method = end_method; r.lras_initiator = lras; r.stage_id = stage;
    for (int i = 0; i < 4; ++i) {
      report::PlayerReport pr;
      pr.uid = g_recent_mm_result.players.size() > (size_t)i ? g_recent_mm_result.players[i].uid : "";
      pr.slot_type = players[i * 9]; pr.stocks_remaining = players[i * 9 + 1];
      uint32_t dmg = be32(players + i * 9 + 2); float dmg_f; std::memcpy(&dmg_f, &dmg, 4); pr.damage_done = dmg_f;
      pr.character_id = info_block[0x60 + 0x24 * i]; pr.color_id = info_block[0x63 + 0x24 * i];
      pr.starting_stocks = info_block[0x62 + 0x24 * i]; pr.starting_percent = be16(info_block + 0x70 + 0x24 * i);
      r.players.push_back(pr);
    }
    // A local two-instance test peering never went through Slippi's matchmaking, so there is no
    // server-side match: reporting it would file a fake game under the signed-in account.
    if (Matchmaking::local_peer.enabled) host::log("slippi: local test peering, game report not sent");
    else report::log_game(r);
  }
}

void handle_get_player_settings(std::vector<uint8_t>& q) {
  q.clear();
  std::vector<std::vector<std::string>> by_player(4);
  auto mine = g_user->GetUserChatMessages();
  if (mine.size() == 16) by_player[0] = mine;
  for (auto& p : g_matchmaking->GetPlayerInfo()) if (p.port >= 1 && p.port <= 4) by_player[p.port - 1] = p.chat_messages;
  for (int i = 0; i < 4; ++i) {
    if (by_player[i].size() != 16) by_player[i] = User::GetDefaultChatMessages();
    for (int j = 0; j < 16; ++j) {
      std::string s = convert_string_for_game(by_player[i][j], 25);
      s.resize(51);
      q.insert(q.end(), s.begin(), s.end());
    }
  }
}

}  // namespace

Config& config() { return g_config; }
void set_net_ports(const int8_t* ports4) {
  for (int i = 0; i < 4; ++i) g_net_ports[i] = ports4 && ports4[i] >= 0 && ports4[i] < 4 ? ports4[i] : (int8_t)i;
}
uint64_t rollback_count() { return g_rollbacks; }
void note_rollback() { ++g_rollbacks; }
int take_frames_simulated() { return g_frames_captured.exchange(0); }
bool is_online_match() { return g_in_online_match; }
void game_ended() {
  const auto e = host::early_input::stats();
  if (e.samples) host::log("slippi: early inputs: %llu changes sent as %llu early pads (%llu after a line was crossed, %llu movement updates), %llu received; %llu controller reads, %llu as the adapter delivered them",
                           (unsigned long long)e.changes, (unsigned long long)e.packets, (unsigned long long)e.follow_ups,
                           (unsigned long long)e.movement, (unsigned long long)e.received, (unsigned long long)e.samples,
                           (unsigned long long)e.on_report);
  if (e.guess_mode) host::log("slippi: stick guess (%s): %llu readings sent as a guess; %.0f ms before the poll a release guess changed the pad in %llu frames (right where the reading was wrong in %llu, wrong where the reading was right in %llu); a flick guess%s it in %llu (%llu, %llu)",
                              e.guess_mode >= 2 ? "releases and flicks" : "releases", (unsigned long long)e.guessed, e.score_lead * 1000.0,
                              (unsigned long long)e.release_scored, (unsigned long long)e.release_better, (unsigned long long)e.release_worse,
                              e.guess_mode >= 2 ? " changed" : ", not sent, would have changed", (unsigned long long)e.flick_scored,
                              (unsigned long long)e.flick_better, (unsigned long long)e.flick_worse);
  stop_early_inputs(); suggestions::end_game(); late_read::end(); g_online_game_running = false;
  g_latched_delay = 0;   // the next match picks its delay from its own ping
}
bool early_inputs_enabled() { return host::early_input::enabled(); }
bool early_inputs_accept() { return host::early_input::enabled() && host::game_image != nullptr; }
bool menu_allowed() { return !g_online_game_running; }
// For a match arranged elsewhere (slippi_session.h).
namespace session {
bool prepare() {
  if (!enet_ready()) { g_forced_error = "Networking unavailable"; return false; }
  cleanup_connection();   // whatever the last match left
  return true;
}
void start(const PlayerSelections& mine, const Matchmaking::MatchSearchSettings& search) {
  g_local_selections.Merge(mine);
  g_last_search = search;
  g_matchmaking->FindMatch(search);
}
void drop() { cleanup_connection(); }
NetplayClient* netplay() { return g_netplay.get(); }
PlayerSelections& local_selections() { return g_local_selections; }
}  // namespace session

bool lobby_match_starting() {
  if (!g_netplay || g_netplay->GetSlippiConnectStatus() != NetplayClient::ConnectStatus::CONNECTED) return false;
  const MatchInfo info = g_netplay->GetMatchInfo();
  if (!info.local.is_character_selected) return false;
  const int remotes = bounded_remote_count();
  for (int i = 0; i < remotes; ++i) if (!info.remote[i].is_character_selected) return false;
  return remotes > 0;
}
int local_player_slot() { return (int)g_local_player_index; }
int local_player_index() { return (int)g_local_player_index; }
int ping_ms() { return g_netplay ? g_netplay->LastPingMs() : 0; }

// g_last_search keeps the mode of the last search for the whole session, so it only means anything
// while an online session is actually up: searching, set up (the online character select screen),
// or in the match. Everywhere else this is offline and the answer is -1.
int match_delay() { return g_match_delay; }
int session_mode() {
  const bool session = g_in_online_match || g_play_session_active || (g_matchmaking && g_matchmaking->IsSearching());
  return session ? (int)g_last_search.mode : -1;
}
bool in_online_menus() {
  const uint32_t now = host::retrace_count();
  return g_last_match_state_retrace && now - g_last_match_state_retrace < 10;
}

void init() {
  // Authentication uses shared read-only discovery in User. Mutable code history and reports
  // always stay in the configured local profile, including after a Log In rediscovery.
  report::init(host::options.iso, g_config.user_dir);
  g_user = std::make_unique<User>(g_config.user_dir);
  g_matchmaking = std::make_unique<Matchmaking>(g_user.get());
  std::error_code ec;
  std::filesystem::create_directories(g_config.user_dir, ec);
  g_direct_codes = std::make_unique<DirectCodes>(g_config.user_dir + "/direct-codes.json");
  g_teams_codes = std::make_unique<DirectCodes>(g_config.user_dir + "/teams-codes.json");
  g_local_selections.Reset();
  Savestate::force_init = true;
  if (!g_user->IsLoggedIn()) host::log("slippi: not logged in; sign in with Slippi Launcher, then choose Log In in the game");
}

static std::future<account::Profile> g_account_look;
Account account_now() {
  Account a;
  if (!g_user || !g_user->IsLoggedIn()) return a;
  const UserInfo me = g_user->GetUserInfo();
  a.in = true; a.name = me.display_name; a.code = me.connect_code;
  return a;
}
void account_look() {
  if (g_user && !g_account_look.valid()) g_account_look = std::async(std::launch::async, [dir = g_config.user_dir] { return User::Find(dir); });
}
int account_looked() {
  if (!g_account_look.valid()) return -1;
  if (g_account_look.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return 0;
  account::Profile found;
  try { found = g_account_look.get(); } catch (const std::exception& e) { host::log("slippi: looking for the account failed (%s)", e.what()); }
  if (g_user->Adopt(found)) g_user->RefreshFromServer();
  else host::log("slippi: login requested: sign in with Slippi Launcher, then log in again");
  return 1;
}
void account_log_out() {
  if (!g_user) return;
  if (g_netplay || (g_matchmaking && g_matchmaking->IsSearching())) cleanup_connection();
  g_user->LogOut();
}

void flush_cmd_trace_at_exit();
void shutdown() {
  flush_cmd_trace_at_exit();
  report::shutdown();
  g_netplay.reset();
  g_matchmaking.reset();
  g_active_savestates.clear();
  g_available_savestates.clear();
}

bool valid_command_payload(uint8_t cmd, const uint8_t* payload, uint32_t payload_len) {
  return command_payload_valid(cmd, payload, payload_len);
}

namespace {
// MELEE_TRACE_SLIPPI_CMDS=1: one line per menu/online command, shared by both engines, so a
// static-recomp run and a native run can be compared with tools/slippi_trace_diff.py. Runs of
// identical (command, payload, reply) lines, like B3 every frame, collapse into one with a count.
bool trace_slippi_cmds() {
  static const bool on = [] { const char* v = std::getenv("MELEE_TRACE_SLIPPI_CMDS"); return v && v[0] == '1'; }();
  return on;
}
struct CmdTrace { std::string key; uint32_t count = 0, first_retrace = 0; uint64_t seq = 0; };
CmdTrace g_cmd_trace;
uint64_t g_cmd_seq = 0;
void flush_cmd_trace() {
  if (g_cmd_trace.count > 1)
    host::log("slippi-cmd: seq %llu retrace %u %s (x%u)", (unsigned long long)g_cmd_trace.seq,
              g_cmd_trace.first_retrace, g_cmd_trace.key.c_str(), g_cmd_trace.count);
}
void trace_cmd(uint8_t cmd, const uint8_t* payload, uint32_t payload_len, bool ok, const std::vector<uint8_t>& q) {
  char buf[16];
  std::string key;
  std::snprintf(buf, sizeof buf, "cmd %02X len %u", cmd, payload_len); key += buf;
  key += " payload ";
  const uint32_t shown = payload ? std::min<uint32_t>(payload_len, 64) : 0;
  for (uint32_t i = 0; i < shown; ++i) { std::snprintf(buf, sizeof buf, "%02X", payload[i]); key += buf; }
  if (shown < payload_len) key += "..";
  uint32_t h = 2166136261u;
  for (uint8_t b : q) { h ^= b; h *= 16777619u; }
  char tail[64];
  std::snprintf(tail, sizeof tail, " reply %u fnv %08X%s", ok ? (uint32_t)q.size() : 0u, ok ? h : 0u, ok ? "" : " unhandled");
  key += tail;
  ++g_cmd_seq;
  if (g_cmd_trace.count && key == g_cmd_trace.key) { ++g_cmd_trace.count; return; }
  flush_cmd_trace();
  g_cmd_trace = {key, 1, host::retrace_count(), g_cmd_seq};
  host::log("slippi-cmd: seq %llu retrace %u %s", (unsigned long long)g_cmd_seq, g_cmd_trace.first_retrace, key.c_str());
}
}  // namespace

void flush_cmd_trace_at_exit() { flush_cmd_trace(); g_cmd_trace = {}; }
bool handle_command(uint8_t cmd, const uint8_t* payload, uint32_t payload_len, std::vector<uint8_t>& q);

bool handle(uint8_t cmd, const uint8_t* payload, uint32_t payload_len, std::vector<uint8_t>& q) {
  if (!trace_slippi_cmds()) return handle_command(cmd, payload, payload_len, q);
  // The replay and match streams (B0-B2) run every frame and are not menu traffic.
  if (cmd == CMD_ONLINE_INPUTS || cmd == CMD_CAPTURE_SAVESTATE || cmd == CMD_LOAD_SAVESTATE)
    return handle_command(cmd, payload, payload_len, q);
  // The static recomp passes its EXI read queue, which still holds the previous reply for commands
  // that answer nothing; the native caller passes an empty vector. Trace what this command wrote.
  std::vector<uint8_t> reply;
  const bool ok = handle_command(cmd, payload, payload_len, reply);
  trace_cmd(cmd, payload, payload_len, ok, reply);
  if (!reply.empty()) q.swap(reply);
  return ok;
}

bool handle_command(uint8_t cmd, const uint8_t* payload, uint32_t payload_len, std::vector<uint8_t>& q) {
  if (!valid_command_payload(cmd, payload, payload_len)) {
    host::log("slippi: invalid payload for command %02X (%u bytes)", cmd, payload_len);
    return false;
  }
  if (!g_user) init();
  switch (cmd) {
    case CMD_ONLINE_INPUTS: handle_online_inputs(payload, payload_len, q); publish_ping_lines(); return true;
    case CMD_CAPTURE_SAVESTATE: handle_capture_savestate(payload); return true;
    case CMD_LOAD_SAVESTATE: handle_load_savestate(payload); return true;
    case CMD_GET_MATCH_STATE: prepare_online_match_state(q); return true;
    case CMD_FIND_OPPONENT: start_find_match(payload); return true;
    case CMD_SET_MATCH_SELECTIONS: set_match_selections(payload); return true;
    case CMD_OPEN_LOGIN:
      if (!g_user->AttemptLogin(true)) host::log("slippi: login requested: sign in with Slippi Launcher, then choose Log In again");
      return true;
    case CMD_LOGOUT: g_user->LogOut(); return true;
    case CMD_UPDATE: host::log("slippi: update requested by the game (ignored)"); return true;
    case CMD_GET_ONLINE_STATUS: prepare_online_status(q); return true;
    case CMD_CLEANUP_CONNECTION: cleanup_connection(); return true;   // the player leaves (Z, the menus)
    case CMD_SEND_CHAT_MESSAGE: if (chat_enabled() && g_netplay) g_netplay->SendChatMessage(payload[0]); return true;
    case CMD_GET_NEW_SEED: q.clear(); append_u32(q, g_rng() % 0xFFFFFFFFu); return true;
    case CMD_REPORT_GAME: handle_report_game(payload); return true;
    case CMD_FETCH_CODE_SUGGESTION: handle_name_entry_load(payload, q); return true;
    case CMD_OVERWRITE_SELECTIONS: {
      g_overwrite_selections.clear();
      uint16_t stage = be16(payload);
      for (int i = 0; i < 4; ++i) {
        const uint8_t* c = payload + 2 + i * 3;
        if (!c[0]) continue;
        PlayerSelections s;
        s.is_character_selected = true; s.character_id = c[1]; s.character_color = c[2];
        s.is_stage_selected = true; s.stage_id = stage; s.player_idx = (uint8_t)i;
        g_overwrite_selections.push_back(s);
      }
      return true;
    }
    // Ranked set flow (game prep steps, set and match status reports): no Ranked here.
    case CMD_GP_COMPLETE_STEP: case CMD_REPORT_SET_COMPLETE: case CMD_REPORT_MATCH_STATUS_UPDATE: return true;
    case CMD_GP_FETCH_STEP: q.assign(6, 0); return true;
    case CMD_GET_PLAYER_SETTINGS: handle_get_player_settings(q); return true;
    // Offline input now passes through the same host queue on both engines.
    // Disable the console's second offline queue so inputs are delayed once.
    case CMD_GET_DELAY: q.clear(); q.push_back(session_mode() >= 0 ? 1 : 0);
      q.push_back(session_mode() >= 0 ? (uint8_t)effective_delay() : 0); return true;
    // Ranks: never shown (visibility 0 hides every rank display; the rest reads as unranked).
    case CMD_GET_RANK: q.assign(16, 0); q[1] = 1; return true;
    case CMD_FETCH_RANK: return true;
    case CMD_GET_RANK_VISIBILITY: q.assign(1, 0); return true;
    default: return false;
  }
}

}  // namespace slippi::online
