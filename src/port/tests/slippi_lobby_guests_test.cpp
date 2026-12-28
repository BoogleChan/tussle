// A lobby match with a guest (docs/lobby-design-2026-12-18.md, "Groups, guests and profiles"): three players on two PCs.
// PC A holds ports 1 (its player) and 2 (a guest on its second controller); PC B holds port 3. Real loopback clients:
// A's guest has no connection of its own; its pads go out in A's pad message (NP_MSG_CRT_PADS) and are A's remote 0
// at once; B gets them as its remote 1 under port 2. Selections, a lost packet's frames sent again, and a Sudden Death
// round on the same connection.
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
int checks = 0;
void require(bool condition, const char* why) {
  ++checks;
  if (!condition) throw std::runtime_error(why);
}
void await(const std::function<bool()>& condition, const char* why) {
  const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(8);
  while (!condition()) {
    require(std::chrono::steady_clock::now() < end, why);
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
}
PlayerSelections selection(int character, int round) {
  PlayerSelections s;
  s.character_id = (uint8_t)character;
  s.is_character_selected = s.is_stage_selected = true;
  s.stage_id = 31; s.rng_offset = 100 + round;
  return s;
}
// Port p's pad for a frame: every byte the same, telling port, frame and round apart.
uint8_t mark(int port, int frame, int round) { return (uint8_t)(round * 64 + port * 16 + frame % 16); }
void send(NetplayClient& c, int port, int frame, int round, int guest_port = -1) {
  auto pad = std::make_unique<Pad>(frame);
  std::memset(pad->buf, mark(port, frame, round), PAD_WIRE_SIZE);
  uint8_t guest[PAD_WIRE_SIZE];
  if (guest_port >= 0) std::memset(guest, mark(guest_port, frame, round), PAD_WIRE_SIZE);
  c.SendSlippiPad(std::move(pad), guest_port >= 0 ? guest : nullptr);
}
// Remote `index`'s pads up to `frame`, each the one its port sent.
bool pads_right(NetplayClient& c, int index, int frame, int round) {
  auto r = c.GetSlippiRemotePad(index, 128);
  if (r->latest_frame != frame) return false;
  const int n = (int)(r->data.size() / PAD_FULL_SIZE);
  for (int k = 0; k < n; ++k) {   // newest first
    const int f = frame - k;
    if (r->data[(size_t)k * PAD_FULL_SIZE] != mark(r->player_idx, f, round)) return false;
  }
  return true;
}
}  // namespace

int main() {
  try {
    require(enet_ready(), "ENet initialization");
    // The ticket: port 2 plays with port 1 (partnerOf), so only A and B connect.
    const std::vector<int8_t> partner_of = {-1, 0, -1, -1};
    constexpr uint16_t base = 52970;
    NetplayClient a({"127.0.0.1"}, {(uint16_t)(base + 1)}, 2, base, true, 0, partner_of);
    NetplayClient b({"127.0.0.1"}, {base}, 2, base + 1, false, 2, partner_of);
    require(a.LocalGuestCount() == 1 && a.LocalGuestPort(0) == 1, "A has its guest on port 2");
    require(b.LocalGuestCount() == 0, "B has no guest");
    await([&] {
      return a.GetSlippiConnectStatus() == NetplayClient::ConnectStatus::CONNECTED &&
             b.GetSlippiConnectStatus() == NetplayClient::ConnectStatus::CONNECTED;
    }, "the two PCs failed to connect");

    for (int round = 0; round < 2; ++round) {
      if (round == 1) { a.BeginLobbyRound(); b.BeginLobbyRound(); }
      a.SetGuestSelections({selection(9, round)});
      PlayerSelections sa = selection(2, round), sb = selection(20, round);
      a.SetMatchSelections(sa);
      b.SetMatchSelections(sb);
      await([&] {
        for (auto* c : {&a, &b})
          for (int i = 0; i < 2; ++i) {
            const PlayerSelections r = c->GetMatchInfo().remote[i];
            if (!r.is_character_selected || r.rng_offset != 100 + round) return false;
          }
        return true;
      }, "the selections (the guest's too) did not arrive");
      require(a.GetMatchInfo().remote[0].character_id == 9 && b.GetMatchInfo().remote[0].character_id == 2 &&
              b.GetMatchInfo().remote[1].character_id == 9 && a.GetMatchInfo().remote[1].character_id == 20,
              "each player's selection under their port");
      a.StartSlippiGame();
      b.StartSlippiGame();
      for (int frame = 1; frame <= 90; ++frame) {
        send(a, 0, frame, round, 1);
        send(b, 2, frame, round);
        // The guest's pad is A's at once: no wait for the network.
        require(pads_right(a, 0, frame, round), "A's guest's pad is there at once");
      }
      await([&] { return pads_right(a, 1, 90, round) && pads_right(b, 0, 90, round) && pads_right(b, 1, 90, round); },
            "every port's pads arrived on the other PC");
      require(b.GetSlippiRemotePad(1, 1)->player_idx == 1, "B's remote 1 is port 2");
      require(!b.GetSlippiRemotePad(1, 1)->is_disconnected, "the guest is no dropped player");
    }

    // Skipped frames send the unacknowledged ones again, the guest's with them.
    a.SendSlippiPad(nullptr);
    send(a, 0, 91, 1, 1);
    await([&] { return pads_right(b, 1, 91, 1); }, "the guest's next frame came after a skip");

    // B leaving drops A's other PC, not A's own guest; A then counts every other player gone.
    b.ForceDisconnect();
    await([&] { return a.GetSlippiConnectStatus() == NetplayClient::ConnectStatus::DISCONNECTED; },
          "A did not see B leave");
    std::printf("slippi_lobby_guests_test: %d checks passed\n", checks);
    return 0;
  } catch (const std::exception& e) {
    std::printf("slippi_lobby_guests_test: FAILED: %s (after %d checks)\n", e.what(), checks);
    return 1;
  }
}
