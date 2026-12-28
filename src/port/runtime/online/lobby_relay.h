// The lobby, module lobby_relay: a match's packets through the room, for two PCs that cannot reach each other directly
// (the user, 2026-12-23: offered in the window of a match that has not connected, with what it costs, when both agree).
//
// The idea is Melee Unlocked 1.0.95's room relay (yougame_room_relay.h): each datagram of the netplay goes in base64
// inside a room message to the other PC. Ours needs no change to ENet: for each other PC this PC opens a stand-in, a
// UDP socket on 127.0.0.1, and the netplay connects to that address in place of the PC's own. What the netplay sends
// to the stand-in is queued for the room; what the room brings from that PC is sent to the netplay from the stand-in.
//
// The room's frames are small here (lobby_wire.h kFrameMax, 1,024 bytes), so a relayed connection uses ENet's smallest
// packet size (576 bytes) and one note carries one large datagram or several small ones.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstddef>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>
#include <nlohmann/json.hpp>

namespace online::lobby::relay {
using json = nlohmann::json;

inline constexpr size_t kMaxDatagram = 600;     // ENet's packet size for a relayed peer is 576
inline constexpr size_t kNoteBytes = 860;       // a note's datagrams in base64: the room frame stays under 1,024 bytes
inline constexpr uint64_t kFlushMs = 16;        // one flush a frame, as Melee Unlocked's
inline constexpr int kNotesPerFlush = 2;        // the room allows 120 messages a second from one game
inline constexpr size_t kMaxQueued = 256;       // datagrams waiting for a flush; the oldest is dropped first (as UDP loss)

std::string b64(const void* data, size_t n);
// Strict: padded, no other characters, at most `max` bytes out.
bool unb64(const std::string& text, std::string& out, size_t max = kMaxDatagram);

// One note's worth from the front of `queue`: a JSON array of base64 strings (empty when the queue is).
json pack(std::deque<std::string>& queue);
// The datagrams of a note's array; what is malformed or too large is left out.
std::vector<std::string> unpack(const json& p);

// One other PC's stand-in on this PC. Not thread-safe: the lobby's loop calls it.
class StandIn {
 public:
  StandIn() = default;
  ~StandIn();
  StandIn(const StandIn&) = delete;
  StandIn& operator=(const StandIn&) = delete;
  bool open();                       // a UDP socket on 127.0.0.1, any free port
  uint16_t port() const { return port_; }
  // Reads everything the netplay has sent to the stand-in into the queue (never waits).
  void pump();
  std::deque<std::string>& queue() { return out_; }
  // A datagram from the other PC: to the netplay, once it has sent something (its address is learnt from that).
  void deliver(const std::string& datagram);
  uint64_t sent = 0, received = 0, dropped = 0;   // datagrams taken from the netplay, given to it, lost here

 private:
  intptr_t socket_ = -1;
  uint16_t port_ = 0;
  uint32_t game_host_ = 0;
  uint16_t game_port_ = 0;
  bool have_game_ = false;
  std::deque<std::string> out_;
};

}  // namespace online::lobby::relay
