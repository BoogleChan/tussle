// The lobby's relay (runtime/online/lobby_relay.h): the notes' packing, and two ENet hosts that connect and exchange
// packets with every datagram carried between two stand-ins as notes would carry it (packed, unpacked, late).
// Run (from src/port): gcc -c third_party/enet/*.c -Ithird_party/enet/include (into a folder), then
//   g++ -std=c++17 -Ithird_party -Ithird_party/enet/include tests/yougame_online/lobby_relay_test.cpp
//   runtime/online/lobby_relay.cpp <ENet's objects> -lws2_32 -lwinmm -o lobby_relay_test
// SPDX-License-Identifier: GPL-2.0-or-later
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <enet/enet.h>
#include "../../runtime/online/lobby_relay.h"

using namespace online::lobby::relay;
static int g_checks = 0;
#define CHECK(x) do { ++g_checks; if (!(x)) { std::fprintf(stderr, "FAILED line %d: %s\n", __LINE__, #x); return 1; } } while (0)

int main() {
  // base64, both ways, every length; the strict reader
  for (size_t n = 1; n <= 600; ++n) {
    std::string bytes(n, '\0'), back;
    for (size_t i = 0; i < n; ++i) bytes[i] = (char)(i * 37 + n);
    CHECK(unb64(b64(bytes.data(), n), back) && back == bytes);
  }
  {
    std::string out;
    CHECK(!unb64("", out) && !unb64("abc", out) && !unb64("ab=c", out) && !unb64("a b=", out));
    CHECK(!unb64(b64(std::string(601, 'x').data(), 601), out));
  }
  // packing: a note stays under the room's frame; a full-size datagram goes alone; order is kept
  {
    std::deque<std::string> q;
    for (int i = 0; i < 40; ++i) q.push_back(std::string(60 + (size_t)i, (char)('a' + i % 26)));
    q.push_back(std::string(576, 'Z'));
    std::vector<std::string> got;
    int notes = 0;
    while (!q.empty()) {
      const json p = pack(q);
      ++notes;
      CHECK(!p.empty());
      const json note = {{"mu", 1}, {"op", "rl"}, {"p", p}};
      CHECK(note.dump().size() + 60 < 1024);   // with the room's own envelope round it
      for (std::string& s : unpack(p)) got.push_back(std::move(s));
    }
    CHECK(got.size() == 41 && notes >= 6);
    for (int i = 0; i < 40; ++i) CHECK(got[(size_t)i] == std::string(60 + (size_t)i, (char)('a' + i % 26)));
    CHECK(got[40] == std::string(576, 'Z'));
    CHECK(unpack(json::array({"!!!!", 5, b64("ok", 2)})).size() == 1);
    CHECK(unpack(json("x")).empty());
  }
  // Two ENet hosts, each told the other is its stand-in.
  CHECK(enet_initialize() == 0);
  StandIn for_b, for_a;   // on A: B's stand-in; on B: A's
  CHECK(for_b.open() && for_a.open() && for_b.port() && for_a.port() && for_b.port() != for_a.port());
  ENetAddress any;
  any.host = ENET_HOST_ANY;
  any.port = 0;
  ENetHost* a = enet_host_create(&any, 4, 3, 0, 0);
  ENetHost* b = enet_host_create(&any, 4, 3, 0, 0);
  CHECK(a && b);
  a->mtu = b->mtu = 576;
  ENetAddress to_b, to_a;
  enet_address_set_host(&to_b, "127.0.0.1");
  to_b.port = for_b.port();
  enet_address_set_host(&to_a, "127.0.0.1");
  to_a.port = for_a.port();
  ENetPeer* ab = enet_host_connect(a, &to_b, 3, 0);
  ENetPeer* ba = enet_host_connect(b, &to_a, 3, 0);   // both call, as the netplay does
  CHECK(ab && ba);
  int connected_a = 0, connected_b = 0, got_a = 0, got_b = 0;
  std::string big(3000, 'q');   // more than a packet: ENet splits it
  bool sent = false;
  std::deque<std::pair<int, json>> wire;   // notes on their way: (due step, payload), A to B and B to A
  std::deque<std::pair<int, json>> wire_ba;
  for (int step = 0; step < 1500 && !(got_a >= 21 && got_b >= 21); ++step) {
    ENetEvent ev;
    while (enet_host_service(a, &ev, 0) > 0) {
      if (ev.type == ENET_EVENT_TYPE_CONNECT) ++connected_a;
      if (ev.type == ENET_EVENT_TYPE_RECEIVE) { ++got_a; if (ev.packet->dataLength == big.size()) CHECK(std::memcmp(ev.packet->data, big.data(), big.size()) == 0); enet_packet_destroy(ev.packet); }
    }
    while (enet_host_service(b, &ev, 0) > 0) {
      if (ev.type == ENET_EVENT_TYPE_CONNECT) ++connected_b;
      if (ev.type == ENET_EVENT_TYPE_RECEIVE) { ++got_b; if (ev.packet->dataLength == big.size()) CHECK(std::memcmp(ev.packet->data, big.data(), big.size()) == 0); enet_packet_destroy(ev.packet); }
    }
    if (connected_a && connected_b && !sent) {
      sent = true;
      for (int i = 0; i < 20; ++i) {
        const std::string pad(40, (char)i);
        for (ENetHost* h : {a, b})
          for (size_t k = 0; k < h->peerCount; ++k)
            if (h->peers[k].state == ENET_PEER_STATE_CONNECTED) { enet_peer_send(&h->peers[k], 0, enet_packet_create(pad.data(), pad.size(), ENET_PACKET_FLAG_RELIABLE)); break; }
      }
      for (ENetHost* h : {a, b})
        for (size_t k = 0; k < h->peerCount; ++k)
          if (h->peers[k].state == ENET_PEER_STATE_CONNECTED) { enet_peer_send(&h->peers[k], 0, enet_packet_create(big.data(), big.size(), ENET_PACKET_FLAG_RELIABLE)); break; }
    }
    // The room: each side's queue packed into notes, delivered 12 steps (about 25 ms) later.
    for_b.pump();
    for_a.pump();
    for (int n = 0; n < kNotesPerFlush && !for_b.queue().empty(); ++n) wire.push_back({step + 12, pack(for_b.queue())});
    for (int n = 0; n < kNotesPerFlush && !for_a.queue().empty(); ++n) wire_ba.push_back({step + 12, pack(for_a.queue())});
    while (!wire.empty() && wire.front().first <= step) { for (const std::string& d : unpack(wire.front().second)) for_a.deliver(d); wire.pop_front(); }
    while (!wire_ba.empty() && wire_ba.front().first <= step) { for (const std::string& d : unpack(wire_ba.front().second)) for_b.deliver(d); wire_ba.pop_front(); }
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
  CHECK(connected_a >= 1 && connected_b >= 1);
  CHECK(got_a >= 21 && got_b >= 21);
  CHECK(for_b.sent > 3 && for_a.received > 3 && for_a.sent > 3 && for_b.received > 3);   // (datagrams: ENet puts several packets in one)
  enet_host_destroy(a);
  enet_host_destroy(b);
  std::printf("lobby_relay_test: %d checks passed (%llu datagrams A to B, %llu B to A, %llu dropped)\n", g_checks,
              (unsigned long long)for_b.sent, (unsigned long long)for_a.sent, (unsigned long long)(for_a.dropped + for_b.dropped));
  return 0;
}
