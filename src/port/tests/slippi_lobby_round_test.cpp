// A lobby room's next round (Sudden Death, the runback) on the match's connection, through a relay that delays every
// packet 43 ms (an 86 ms ping, as in the user's test, 2026-12-20). Player 1 sends its last input of the match and starts
// the round at once; player 2's acknowledgement of that input comes back after the round has begun. Without
// NetplayClient::BeginLobbyRound it made player 1's round inputs look delivered and they were never sent: player 2 froze
// (2 to 6 of 12 runs here). The test fails if any round's inputs stop reaching player 2.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "slippi_net.h"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <thread>
#include <winsock2.h>
#include <deque>
#include <mutex>
#include <atomic>
// A UDP relay that delays every packet: a talks to pa (as if b), b to pb (as if a).
struct Relay {
  SOCKET sa, sb; sockaddr_in to_a{}, to_b{}; std::atomic<bool> run{true}; std::thread t; int delay_ms;
  struct Q { std::chrono::steady_clock::time_point at; std::string data; bool to_b; };
  std::deque<Q> q;
  static SOCKET bind_at(uint16_t port) {
    SOCKET s = socket(AF_INET, SOCK_DGRAM, 0); sockaddr_in a{}; a.sin_family = AF_INET; a.sin_port = htons(port);
    a.sin_addr.s_addr = htonl(0x7F000001); bind(s, (sockaddr*)&a, sizeof a); u_long nb = 1; ioctlsocket(s, FIONBIO, &nb); return s;
  }
  Relay(uint16_t pa, uint16_t pb, uint16_t a_port, uint16_t b_port, int d) : delay_ms(d) {
    sa = bind_at(pa); sb = bind_at(pb);
    to_a.sin_family = to_b.sin_family = AF_INET; to_a.sin_addr.s_addr = to_b.sin_addr.s_addr = htonl(0x7F000001);
    to_a.sin_port = htons(a_port); to_b.sin_port = htons(b_port);
    t = std::thread([this] {
      char buf[4096];
      while (run) {
        int n;
        while ((n = recv(sa, buf, sizeof buf, 0)) > 0) q.push_back({std::chrono::steady_clock::now() + std::chrono::milliseconds(delay_ms), std::string(buf, n), true});
        while ((n = recv(sb, buf, sizeof buf, 0)) > 0) q.push_back({std::chrono::steady_clock::now() + std::chrono::milliseconds(delay_ms), std::string(buf, n), false});
        auto now = std::chrono::steady_clock::now();
        while (!q.empty() && q.front().at <= now) {
          auto& m = q.front();
          if (m.to_b) sendto(sb, m.data.data(), (int)m.data.size(), 0, (sockaddr*)&to_b, sizeof to_b);
          else sendto(sa, m.data.data(), (int)m.data.size(), 0, (sockaddr*)&to_a, sizeof to_a);
          q.pop_front();
        }
        std::this_thread::sleep_for(std::chrono::microseconds(200));
      }
    });
  }
  ~Relay() { run = false; t.join(); closesocket(sa); closesocket(sb); }
};
using namespace slippi;
static void sel(NetplayClient& c, int p, int r) {
  PlayerSelections s; s.player_idx = (uint8_t)p; s.character_id = (uint8_t)(p + 1);
  s.is_character_selected = s.is_stage_selected = true; s.stage_id = 31; s.rng_offset = 100 + r;
  c.SetMatchSelections(s);
}
static void pad(NetplayClient& c, int p, int f) { auto x = std::make_unique<Pad>(f); std::memset(x->buf, p, PAD_WIRE_SIZE); c.SendSlippiPad(std::move(x)); }
template <class F> static bool wait_for(F f, int ms) {
  auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
  while (!f()) { if (std::chrono::steady_clock::now() > end) return false; std::this_thread::sleep_for(std::chrono::milliseconds(1)); }
  return true;
}
// Rounds as Stadium's scenes follow one another, some only a page of 23 frames long (the wheel's, 2026-12-24: the last
// round's acknowledgement of frame 23 counted for the next one, and both games waited until they gave the connection
// up). Each side plays as the game does: no further than 7 frames past the other's inputs, sending again while it waits.
static const int kLengths[] = {467, 23, 23, 9, 23, 80, 23, 150, 30, 23};
static void play_rounds(NetplayClient& c, int me, std::atomic<bool>& ok) {
  int round = 0;
  for (int length : kLengths) {
    if (round > 0) c.BeginLobbyRound();
    sel(c, me, round);
    if (!wait_for([&] { return c.GetMatchInfo().remote[0].is_character_selected && c.GetMatchInfo().remote[0].rng_offset == (uint32_t)(100 + round); }, 4000)) {
      std::printf("side %d: round %d: no selections\n", me, round); ok = false; return;
    }
    c.StartSlippiGame();
    for (int f = 1; f <= length && ok; ++f) {
      auto x = std::make_unique<Pad>(f);
      std::memset(x->buf, 0, sizeof x->buf);
      x->buf[0] = (uint8_t)(round + 1); x->buf[1] = (uint8_t)f; x->buf[2] = (uint8_t)me;
      c.SendSlippiPad(std::move(x));
      c.DropOldRemoteInputs(f - 20);
      int latest = 0;
      const bool on = wait_for([&] {
        auto got = c.GetSlippiRemotePad(0, 128);
        latest = got->latest_frame;
        const int n = (int)(got->data.size() / PAD_FULL_SIZE);
        for (int k = 0; k < n && latest > 0; ++k) {   // newest first or last: each names its round and frame
          const uint8_t* d = got->data.data() + (size_t)k * PAD_FULL_SIZE;
          if (d[0] != round + 1 || d[2] != 1 - me) { std::printf("side %d: round %d has an input of round %d\n", me, round, d[0] - 1); ok = false; return true; }
        }
        if (latest >= f - 7) return true;
        c.SendSlippiPad(nullptr);
        std::this_thread::sleep_for(std::chrono::milliseconds(8));
        return false;
      }, 3000);
      if (!on) { std::printf("side %d: round %d: stuck on frame %d, the other's latest is %d\n", me, round, f, latest); ok = false; }
      std::this_thread::sleep_for(std::chrono::milliseconds(8));
    }
    if (!ok) return;
    // The scene's held end: the other's inputs have come up to where nothing can change any more.
    if (!wait_for([&] { c.SendSlippiPad(nullptr); std::this_thread::sleep_for(std::chrono::milliseconds(4)); return c.GetSlippiRemotePad(0, 128)->latest_frame >= length - 7; }, 3000)) {
      std::printf("side %d: round %d: its end never came\n", me, round); ok = false; return;
    }
    ++round;
  }
}
static bool short_rounds() {
  std::atomic<bool> ok{true};
  Relay relay(52192, 52193, 52190, 52191, 43);
  NetplayClient a({"127.0.0.1"}, {52192}, 1, 52190, true, 0);
  NetplayClient b({"127.0.0.1"}, {52193}, 1, 52191, false, 1);
  wait_for([&] { return a.GetSlippiConnectStatus() == NetplayClient::ConnectStatus::CONNECTED &&
                        b.GetSlippiConnectStatus() == NetplayClient::ConnectStatus::CONNECTED; }, 5000);
  std::thread other([&] { play_rounds(b, 1, ok); });
  play_rounds(a, 0, ok);
  other.join();
  std::printf("%s: %d rounds in a row, some of 9 to 30 frames\n", ok ? "PASS" : "FAIL", (int)(sizeof kLengths / sizeof *kLengths));
  return ok;
}
int main(int argc, char** argv) {
  const bool guard = !(argc > 1 && argv[1][0] == '0');   // 0: without the guard, to see the race
  enet_ready();
  int stuck = 0, runs = 6;
  for (int run = 0; run < runs; ++run) {
    const uint16_t base = (uint16_t)(52100 + run * 4);
    Relay relay((uint16_t)(base + 2), (uint16_t)(base + 3), base, (uint16_t)(base + 1), 43);
    NetplayClient a({"127.0.0.1"}, {(uint16_t)(base + 2)}, 1, base, true, 0);
    NetplayClient b({"127.0.0.1"}, {(uint16_t)(base + 3)}, 1, (uint16_t)(base + 1), false, 1);
    wait_for([&] { return a.GetSlippiConnectStatus() == NetplayClient::ConnectStatus::CONNECTED &&
                          b.GetSlippiConnectStatus() == NetplayClient::ConnectStatus::CONNECTED; }, 5000);
    sel(a, 0, 0); sel(b, 1, 0);
    wait_for([&] { return a.GetMatchInfo().remote[0].is_character_selected && b.GetMatchInfo().remote[0].is_character_selected; }, 3000);
    a.StartSlippiGame(); b.StartSlippiGame();
    for (int f = 1; f <= 120; ++f) { pad(a, 0, f); pad(b, 1, f); std::this_thread::sleep_for(std::chrono::milliseconds(16)); }
    // b's selections first (it was quicker to the results), then a finishes its match and starts the round at once.
    if (guard) b.BeginLobbyRound();
    sel(b, 1, 1);
    std::this_thread::sleep_for(std::chrono::milliseconds(60));
    pad(a, 0, 121);   // a's last frame of the match
    if (guard) a.BeginLobbyRound();
    sel(a, 0, 1);
    a.StartSlippiGame();
    for (int f = 1; f <= 20; ++f) { pad(a, 0, f); std::this_thread::sleep_for(std::chrono::milliseconds(16)); }
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    b.StartSlippiGame();
    bool ok = wait_for([&] { return b.GetSlippiRemotePad(0, 128)->latest_frame >= 20; }, 1500);
    for (int f = 21; f <= 60 && !ok; ++f) { pad(a, 0, f); ok = wait_for([&] { return b.GetSlippiRemotePad(0, 128)->latest_frame >= 20; }, 16); }
    if (!ok) std::printf("run %d: b got a's round inputs up to frame %d only\n", run, b.GetSlippiRemotePad(0, 128)->latest_frame);
    if (!ok) ++stuck;
  }
  std::printf("%s: %d of %d lobby rounds stuck (player 2 never got player 1's round inputs)%s\n", stuck ? "FAIL" : "PASS",
              stuck, runs, guard ? "" : ", without the guard");
  const bool rounds = !guard || short_rounds();
  return stuck || !rounds ? 1 : 0;
}
