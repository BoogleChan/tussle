// A lobby match whose rounds go on without who dropped (Stadium's scenes, online::lobby_goes_on): three PCs, one is lost
// in mid-round or between two rounds. The other two must stay connected, settle on the same despawn frame, and get each
// other's inputs in the next round, with the lost player's pads neutral from its start.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "slippi_net.h"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <thread>
using namespace slippi;
using Status = NetplayClient::ConnectStatus;
static int failed = 0;
#define CHECK(x) do { if (!(x)) { ++failed; std::printf("FAIL %s: line %d: %s\n", name, __LINE__, #x); } } while (0)
static void sel(NetplayClient& c, int p, int r) {
  PlayerSelections s; s.player_idx = (uint8_t)p; s.character_id = (uint8_t)(p + 1);
  s.is_character_selected = s.is_stage_selected = true; s.stage_id = 31; s.rng_offset = 100 + r;
  c.SetMatchSelections(s);
}
static void pad(NetplayClient& c, int p, int f) { auto x = std::make_unique<Pad>(f); std::memset(x->buf, 0x10 + p, PAD_WIRE_SIZE); c.SendSlippiPad(std::move(x)); }
static void sleep_ms(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
template <class F> static bool wait_for(F f, int ms) {
  for (auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms); !f(); sleep_ms(1))
    if (std::chrono::steady_clock::now() > end) return false;
  return true;
}
// between: the third PC is lost once `a` has begun the next round and `b` has not.
static void scenario(const char* name, uint16_t base, bool between) {
  const uint16_t p0 = base, p1 = base + 1, p2 = base + 2;
  NetplayClient a({"127.0.0.1", "127.0.0.1"}, {p1, p2}, 2, p0, true, 0);
  NetplayClient b({"127.0.0.1", "127.0.0.1"}, {p0, p2}, 2, p1, false, 1);
  auto c = std::make_unique<NetplayClient>(std::vector<std::string>{"127.0.0.1", "127.0.0.1"}, std::vector<uint16_t>{p0, p1}, 2, p2, false, 2);
  NetplayClient* all[3] = {&a, &b, c.get()};
  for (auto* n : all) CHECK(wait_for([&] { return n->GetSlippiConnectStatus() == Status::CONNECTED; }, 5000));
  for (int i = 0; i < 3; ++i) sel(*all[i], i, 0);
  for (auto* n : all) CHECK(wait_for([&] { auto m = n->GetMatchInfo(); return m.remote[0].is_character_selected && m.remote[1].is_character_selected; }, 3000));
  for (auto* n : all) n->StartSlippiGame();
  for (int f = 1; f <= 120; ++f) { for (int i = 0; i < 3; ++i) pad(*all[i], i, f); sleep_ms(4); }
  sleep_ms(60);
  if (!between) {
    c.reset();
    int fa = 0, fb = 0;
    CHECK(wait_for([&] { fa = a.GetSlippiRemotePad(1, 128)->despawn_frame; fb = b.GetSlippiRemotePad(1, 128)->despawn_frame; return fa && fb; }, 8000));
    CHECK(fa == fb && fa == 120 + DROP_DESPAWN_FRAMES);
    for (int f = 121; f <= 160; ++f) { pad(a, 0, f); pad(b, 1, f); sleep_ms(4); }
    a.BeginLobbyRound(); sel(a, 0, 1);
    b.BeginLobbyRound(); sel(b, 1, 1);
  } else {
    a.BeginLobbyRound(); sel(a, 0, 1);
    c.reset();
    CHECK(wait_for([&] { return a.GetActivePlayerIndices().size() == 1 && b.GetActivePlayerIndices().size() == 1; }, 8000));
    b.BeginLobbyRound(); sel(b, 1, 1);
  }
  CHECK(a.GetSlippiConnectStatus() == Status::CONNECTED && b.GetSlippiConnectStatus() == Status::CONNECTED);
  CHECK(wait_for([&] { return a.GetMatchInfo().remote[0].is_character_selected && b.GetMatchInfo().remote[0].is_character_selected; }, 3000));
  a.StartSlippiGame(); b.StartSlippiGame();
  for (int f = 1; f <= 100; ++f) {
    pad(a, 0, f); pad(b, 1, f); sleep_ms(4);
    if (f == 80) sleep_ms(DROP_REPORT_WAIT_MS + 50);
  }
  CHECK(wait_for([&] { return a.GetSlippiRemotePad(0, 128)->latest_frame >= 100 && b.GetSlippiRemotePad(0, 128)->latest_frame >= 100; }, 2000));
  for (NetplayClient* n : {&a, &b}) {
    n->FillDroppedPlayerInputs(100);
    auto gone = n->GetSlippiRemotePad(1, 128);
    CHECK(gone->is_disconnected && gone->despawn_frame == 96 && gone->latest_frame == 100);
    bool neutral = true;
    for (uint8_t x : gone->data) neutral = neutral && x == 0;
    CHECK(neutral);
  }
}
int main() {
  enet_ready();
  std::thread one([] { scenario("lost in mid-round", 52300, false); });
  scenario("lost between rounds", 52310, true);
  one.join();
  std::printf("%s: lobby rounds without who dropped\n", failed ? "FAIL" : "PASS");
  return failed != 0;
}
