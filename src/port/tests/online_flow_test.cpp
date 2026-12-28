// The online layer end to end (hle/slippi_online.cpp over hle/slippi_net.cpp, with online/lobby_match.cpp and
// online/lobby_net.cpp): two copies of this program on loopback send the game's own commands (B3 match state, B0
// inputs) and check every input that comes back. Three kinds of match:
//   slippi  a two-player match as Slippi's menus start one (local peering, no server)
//   lobby   a two-player lobby match, then Sudden Death on the same connection
//   guests  a lobby match of three on two PCs (the first has a guest), then Sudden Death
// Lines beginning "=" are the same on every run: compare them before and after a change to the netcode.
// Run with no arguments: it starts its own second copy. SPDX-License-Identifier: GPL-2.0-or-later
#include "host.h"
#include "lobby_match.h"
#include "slippi_commands.h"
#include "slippi_net.h"
#include "slippi_online.h"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

using namespace slippi;
using namespace slippi::online;   // the command ids
namespace {
constexpr int kDelay = 2, kFrames = 150, kRemotes = 3;
int checks = 0;
void require(bool ok, const std::string& why) { ++checks; if (!ok) throw std::runtime_error(why); }
void pause_ms(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
void put32(uint8_t* p, uint32_t v) { for (int i = 0; i < 4; ++i) p[i] = (uint8_t)(v >> (24 - 8 * i)); }
uint32_t get32(const uint8_t* p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
// A netplay port's pad for a frame: never zero, and different by port, round and frame.
uint8_t mark(int net, int frame, int round) { return (uint8_t)(1 + round * 96 + net * 24 + frame % 23); }
std::vector<uint8_t> command(uint8_t cmd, const std::vector<uint8_t>& payload = {}) {
  std::vector<uint8_t> q;
  require(online::handle(cmd, payload.data(), (uint32_t)payload.size(), q), "command refused");
  return q;
}
uint32_t hash(const std::vector<uint8_t>& v) { uint32_t h = 2166136261u; for (uint8_t b : v) h = (h ^ b) * 16777619u; return h; }

std::string player(int port, uint16_t udp, bool local, int partner) {
  const std::string at = "127.0.0.1:" + std::to_string(udp);
  return "{\"uid\":\"u" + std::to_string(port) + "\",\"displayName\":\"P" + std::to_string(port) + "\",\"connectCode\":\"\",\"port\":" +
         std::to_string(port) + ",\"isLocalPlayer\":" + (local ? "true" : "false") + ",\"ipAddress\":\"" + at +
         "\",\"ipAddressLan\":\"" + at + "\"" + (partner ? ",\"partnerOf\":" + std::to_string(partner) : "") + "}";
}

// The match state until both sides are ready: the reply the game sets its match up from.
std::vector<uint8_t> wait_ready() {
  for (int n = 0; n < 1500; ++n) {
    std::vector<uint8_t> q = command(CMD_GET_MATCH_STATE);
    require(q.size() > 4 && q[0] != Matchmaking::ERROR_ENCOUNTERED, "the match state reports an error");
    if (q[0] == Matchmaking::CONNECTION_SUCCESS && q[1] && q[2]) return q;
    pause_ms(10);
  }
  throw std::runtime_error("the match never got ready");
}

// `me`: this side's netplay index; `guest`: its guest's, or -1; `others`: the match's other players.
void play(int me, int guest, int others, int round) {
  int finalized = 0, confirmed[kRemotes] = {}, retries = 0;
  for (int frame = 1; frame <= kFrames;) {
    std::vector<uint8_t> tx(guest >= 0 ? 57 : 27, 0);
    put32(&tx[0], (uint32_t)frame);
    put32(&tx[4], (uint32_t)finalized);
    tx[12] = kDelay;
    std::memset(&tx[13], mark(me, frame + kDelay, round), PAD_WIRE_SIZE);
    if (guest >= 0) {
      for (int s = 0; s < 3; ++s) tx[27 + s * 10] = 0xFF;
      tx[37] = (uint8_t)guest;   // the second slot, so the host has to look for it
      std::memset(&tx[38], mark(guest, frame + kDelay, round), PAD_WIRE_SIZE);
    }
    const std::vector<uint8_t> q = command(CMD_ONLINE_INPUTS, tx);
    require(!q.empty() && q[0] != 3, "disconnected in the match");
    require(q[1] == others, "the reply counts the other players");
    const size_t latest_at = 2 + 8 * kRemotes, pads_at = latest_at + 4 * kRemotes + 4;
    require(q.size() >= pads_at + (size_t)kRemotes * ROLLBACK_MAX_FRAMES * PAD_FULL_SIZE, "the reply's size");
    for (int i = 0; i < others; ++i) {
      const int net = i < me ? i : i + 1;
      const int latest = (int)get32(&q[latest_at + 4 * i]);
      require(latest <= frame, "a latest frame past this one");
      if (net == guest && q[0] != 2) require(latest == frame, "this PC's guest is never waited for");
      const uint8_t* pads = &q[pads_at + (size_t)i * ROLLBACK_MAX_FRAMES * PAD_FULL_SIZE];
      for (int k = 0; k < ROLLBACK_MAX_FRAMES && latest - k > 0; ++k) {
        const int f = latest - k;
        const uint8_t want = f <= kDelay ? 0 : mark(net, f, round);
        if (f <= finalized && k > 0) break;   // dropped by now
        for (int b = 0; b < PAD_INPUT_SIZE; ++b)
          require(pads[k * PAD_FULL_SIZE + b] == want, "round " + std::to_string(round) + " frame " + std::to_string(f) + ": player " +
                  std::to_string(net + 1) + "'s input is wrong");
      }
      confirmed[i] = std::max(confirmed[i], latest);
    }
    pause_ms(4);
    if (q[0] == 2) { require(++retries < 3000, "frame " + std::to_string(frame) + ": the inputs stopped coming"); continue; }
    finalized = std::min(frame, (int)get32(&q[latest_at + 4 * kRemotes]));
    ++frame;
  }
  std::printf("= round %d: %d frames, every input right for %d other players\n", round, kFrames, others);
}

void run_side(const std::string& kind, bool first, uint16_t base) {
  auto& c = online::config();
  c.user_dir = (std::filesystem::temp_directory_path() / ("crt-online-flow-" + std::to_string(base) + (first ? "a" : "b"))).string();
  c.delay = kDelay;
  static uint8_t image[16];
  host::game_image = image;                  // the Native engine: no snapshots of the console's memory here
  host::native_retrace = [] {};
  const bool guests = kind == "guests", lobby = kind != "slippi";
  int me = first ? 0 : guests ? 2 : 1, others = guests ? 2 : 1;
  const int guest = guests && first ? 1 : -1;
  online::init();
  if (lobby) {
    online::LobbyMatch m;
    m.port = first ? base : (uint16_t)(base + 1);
    m.character = first ? 2 : 20; m.costume = first ? 1 : 3; m.stage = 31; m.seed = 4242;
    if (guest >= 0) m.guests.push_back({guest, 9, 2, 0});
    m.ticket = "{\"type\":\"get-ticket-resp\",\"matchId\":\"crtlobby.test\",\"players\":[" + player(1, base, first, 0) + "," +
               (guests ? player(2, base, false, 1) + "," : std::string()) + player(guests ? 3 : 2, (uint16_t)(base + 1), !first, 0) +
               "],\"isHost\":" + (first ? "true" : "false") + ",\"stages\":[31]}";
    require(online::start_lobby_match(m), "the lobby match starts");
    require(online::lobby_match(), "the session is a lobby match");
  } else {
    auto& lp = Matchmaking::local_peer;
    lp.enabled = true; lp.local_index = first ? 0 : 1;
    lp.local_port = first ? base : (uint16_t)(base + 1);
    lp.remotes = {"127.0.0.1:" + std::to_string(first ? base + 1 : base)};
    lp.test_stage = 31;
    command(CMD_SET_MATCH_SELECTIONS, {0, (uint8_t)(first ? 2 : 20), 0, 1, 0, 31, 1, 0, 0});
    std::vector<uint8_t> find(19, 0);
    find[0] = Matchmaking::UNRANKED;
    command(CMD_FIND_OPPONENT, find);
    require(!online::lobby_match(), "a Slippi match is no lobby match");
  }
  // The lobby's replies are the same every run (its seed is the room's); a Slippi match draws its own.
  const std::vector<uint8_t> state = wait_ready();
  if (lobby) std::printf("= match state %zu bytes, %08X\n", state.size(), hash(state));
  me = online::local_player_index();
  std::printf("= this side is player %d of %d\n", me + 1, others + 1);
  require(online::session_mode() == (lobby ? Matchmaking::DIRECT : Matchmaking::UNRANKED), "the session's mode");
  play(me, guest, others, 0);
  if (lobby) {
    require(online::lobby_again(), "Sudden Death starts");
    const std::vector<uint8_t> again = wait_ready();
    std::printf("= sudden death state %zu bytes, %08X\n", again.size(), hash(again));
    play(me, guest, others, 1);
    pause_ms(600);
    online::game_ended();
    require(online::session_mode() >= 0 && online::is_online_match(), "the session stays until its connection is dropped");
    require(!online::lobby_match_left(true, true) && !online::lobby_match_left(false, true) && !online::lobby_match_left(true, false),
            "not in the match or on its results, nor while the room is in it");
    require(online::lobby_match_left(false, false), "back on the select, the room out of the match: it is left");
    online::end_lobby_match();
    require(online::session_mode() < 0 && !online::is_online_match(), "the next match on this PC is an offline one: its delay counts");
    require(!online::lobby_match(), "the lobby match is over");
    require(!online::lobby_again(), "no Sudden Death without a match");
  } else {
    require(!online::lobby_again(), "a Slippi match has no Sudden Death round");
    online::end_lobby_match();   // must leave a Slippi match alone
    require(online::is_online_match(), "ending the lobby's match left the Slippi match running");
    pause_ms(600);
    command(CMD_CLEANUP_CONNECTION);
  }
  require(command(CMD_ONLINE_INPUTS, std::vector<uint8_t>(27, 0))[0] == 3, "the match is gone");
  online::shutdown();
  std::error_code ec;
  std::filesystem::remove_all(c.user_dir, ec);
}
}  // namespace

int main(int argc, char** argv) {
  if (argc >= 4) {
    try {
      run_side(argv[1], argv[2][0] == 'a', (uint16_t)std::atoi(argv[3]));
      std::printf("= %s %s: PASS\n", argv[1], argv[2]);
      std::fflush(stdout);
      pause_ms(300);   // the connection's own thread finishes its goodbye
      std::quick_exit(0);
    } catch (const std::exception& e) { std::printf("= %s %s: FAIL: %s\n", argv[1], argv[2], e.what()); std::fflush(stdout); std::quick_exit(1); }
  }
  int failed = 0, base = 52410;
  for (const char* kind : {"slippi", "lobby", "guests"}) {
    char exe[MAX_PATH];
    GetModuleFileNameA(nullptr, exe, MAX_PATH);
    PROCESS_INFORMATION p[2] = {};
    for (int i = 0; i < 2; ++i) {
      STARTUPINFOA si = {};
      si.cb = sizeof si;
      std::string cmd = std::string("\"") + exe + "\" " + kind + (i ? " b " : " a ") + std::to_string(base);
      if (!CreateProcessA(nullptr, cmd.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &si, &p[i])) { std::printf("cannot start %s\n", cmd.c_str()); return 1; }
    }
    for (auto& x : p) {
      DWORD code = 1;
      if (WaitForSingleObject(x.hProcess, 60000) != WAIT_OBJECT_0) TerminateProcess(x.hProcess, 1);
      GetExitCodeProcess(x.hProcess, &code);
      if (code) ++failed;
      CloseHandle(x.hProcess); CloseHandle(x.hThread);
    }
    base += 10;
  }
  std::printf(failed ? "online flow: %d sides FAILED\n" : "online flow: PASS\n", failed);
  return failed ? 1 : 0;
}
