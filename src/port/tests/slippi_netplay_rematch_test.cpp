// Four real loopback clients: every opponent must discard its previous game's
// input queue and accept the new match's confirmed input numbering.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "slippi_net.h"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <functional>
#include <stdexcept>
#include <thread>

using namespace slippi;
namespace {
void require(bool condition, const char* why) {
  if (!condition) throw std::runtime_error(why);
}
void await(const std::function<bool()>& condition, const char* why) {
  const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(8);
  while (!condition()) {
    require(std::chrono::steady_clock::now() < end, why);
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
}
void select(NetplayClient& client, int player, int round) {
  PlayerSelections s;
  s.player_idx = (uint8_t)player; s.character_id = (uint8_t)(player + 1);
  s.is_character_selected = s.is_stage_selected = true;
  s.stage_id = 31; s.rng_offset = 100 + round;
  client.SetMatchSelections(s);
}
void send(NetplayClient& client, int player, int frame, int round) {
  auto pad = std::make_unique<Pad>(frame);
  std::memset(pad->buf, round * 16 + player, PAD_WIRE_SIZE);
  client.SendSlippiPad(std::move(pad));
}
}
int main() {
  try {
    require(enet_ready(), "ENet initialization");
    std::unique_ptr<NetplayClient> clients[4];
    constexpr uint16_t base = 51970;
    for (int i = 0; i < 4; ++i) {
      std::vector<std::string> addresses(3, "127.0.0.1");
      std::vector<uint16_t> ports;
      for (int j = 0; j < 4; ++j) if (i != j) ports.push_back(base + j);
      clients[i] = std::make_unique<NetplayClient>(addresses, ports, 3, base + i, i == 0, (uint8_t)i);
    }
    await([&] {
      for (auto& c : clients) if (c->GetSlippiConnectStatus() != NetplayClient::ConnectStatus::CONNECTED) return false;
      return true;
    }, "four peers failed to connect");
    for (int i = 0; i < 4; ++i) select(*clients[i], i, 0);
    await([&] {
      for (auto& c : clients) for (const auto& r : c->GetMatchInfo().remote)
        if (!r.is_character_selected) return false;
      return true;
    }, "initial selections did not arrive");
    for (auto& c : clients) c->StartSlippiGame();
    for (int frame = 1; frame <= 90; ++frame)
      for (int i = 0; i < 4; ++i) send(*clients[i], i, frame, 0);
    await([&] {
      for (auto& c : clients) for (int p = 0; p < 3; ++p)
        if (c->GetSlippiRemotePad(p, 128)->latest_frame != 90) return false;
      return true;
    }, "initial confirmed inputs did not arrive");
    // All three selection orders vary between sockets. A shared started flag
    // only clears the first remote, leaving two queues headed at frame 90.
    for (int i : {2, 0, 3, 1}) select(*clients[i], i, 1);
    await([&] {
      for (auto& c : clients) for (const auto& r : c->GetMatchInfo().remote)
        if (r.rng_offset != 101) return false;
      return true;
    }, "rematch selections did not arrive");
    for (auto& c : clients) for (int p = 0; p < 3; ++p)
      require(c->GetSlippiRemotePad(p, 128)->latest_frame == 0, "stale doubles input survived rematch selection");
    for (auto& c : clients) c->StartSlippiGame();
    for (int frame = 1; frame <= 3; ++frame)
      for (int i = 0; i < 4; ++i) send(*clients[i], i, frame, 1);
    await([&] {
      for (auto& c : clients) for (int p = 0; p < 3; ++p)
        if (c->GetSlippiRemotePad(p, 128)->latest_frame != 3) return false;
      return true;
    }, "rematch did not restart at frame one for every peer");
    for (auto& c : clients) for (int p = 0; p < 3; ++p) {
      auto pad = c->GetSlippiRemotePad(p, 128);
      require(!pad->data.empty() && pad->data[0] == 16 + pad->player_idx,
              "rematch used another player's or previous game's input");
    }
    // A lobby room's next round (Sudden Death, the runback): on the same connection a moment after the match. Player 1
    // starts the round at once, before the others' acknowledgements of its last input are back: those late ones must
    // not make the round's inputs look delivered (nothing was sent; the other game froze at frame 12; the user's
    // report, 2026-12-20).
    for (int frame = 4; frame <= 90; ++frame)
      for (int i = 0; i < 4; ++i) send(*clients[i], i, frame, 1);
    await([&] {
      for (auto& c : clients) for (int p = 0; p < 3; ++p)
        if (c->GetSlippiRemotePad(p, 128)->latest_frame != 90) return false;
      return true;
    }, "the match's inputs did not arrive before the lobby round");
    send(*clients[0], 0, 91, 1);   // its last input: the others acknowledge it a moment later
#ifndef ROUND_GUARD_OFF
    clients[0]->BeginLobbyRound();
#endif
    select(*clients[0], 0, 2);
    clients[0]->StartSlippiGame();
    std::this_thread::sleep_for(std::chrono::milliseconds(200));   // the acknowledgements land
#ifndef ROUND_GUARD_OFF
    for (int i : {3, 1, 2}) clients[i]->BeginLobbyRound();
#endif
    for (int i : {3, 1, 2}) select(*clients[i], i, 2);
    await([&] {
      for (int i = 1; i < 4; ++i) for (const auto& r : clients[i]->GetMatchInfo().remote)
        if (r.rng_offset != 102) return false;
      return true;
    }, "lobby round selections did not arrive");
    for (int i = 1; i < 4; ++i) clients[i]->StartSlippiGame();
    for (int frame = 1; frame <= 3; ++frame)
      for (int i = 0; i < 4; ++i) send(*clients[i], i, frame, 2);
    await([&] {
      for (auto& c : clients) for (int p = 0; p < 3; ++p)
        if (c->GetSlippiRemotePad(p, 128)->latest_frame != 3) return false;
      return true;
    }, "the lobby round's inputs did not arrive");
    for (auto& c : clients) for (int p = 0; p < 3; ++p) {
      auto pad = c->GetSlippiRemotePad(p, 128);
      require(!pad->data.empty() && pad->data[0] == 32 + pad->player_idx, "the lobby round used the match's input");
    }
    // Past frame 48 the guard is off: the round's own frames go on as any game's.
    for (int frame = 4; frame <= 120; ++frame)
      for (int i = 0; i < 4; ++i) send(*clients[i], i, frame, 2);
    await([&] {
      for (auto& c : clients) for (int p = 0; p < 3; ++p)
        if (c->GetSlippiRemotePad(p, 128)->latest_frame != 120) return false;
      return true;
    }, "the lobby round stopped after its start");
    std::puts("PASS: four loopback peers cleared every stale queue and received new rematch inputs");
    return 0;
  } catch (const std::exception& error) {
    std::fprintf(stderr, "FAIL: %s\n", error.what());
    return 1;
  }
}
