// The lobby, module lobby_file_link: the direct connections lobby_files.h sends its pieces over. A game that wants a
// file of another's finds its own UDP address (net_connect.h: LAN and STUN), tells it to that game through the room
// ("fileLink", once a second until connected); that game answers the same way, and both connect to each other at once
// over ENet, which opens each NAT for the other: the way a room's match is watched (lobby_watch.h). A connection
// nobody has used for a while is closed.
//
// Wire (ENet channel 0, reliable): 0x01 hello, the sender's id; anything else is lobby_files.h's.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "lobby_files.h"

namespace online::lobby::files {

class Link {
 public:
  Link();
  ~Link();
  Link(const Link&) = delete;
  Link& operator=(const Link&) = delete;
  // Once a lobby frame, before Node::step. `wanted`: Node::links(); `others`: the room's other games.
  void step(const std::string& me, const std::vector<std::string>& others, const std::vector<std::string>& wanted, uint64_t now,
            const std::vector<Session::Note>& notes, const Tell& tell);
  // After Node::step: what it queued goes out.
  void flush();
  bool send(const std::string& to, const std::vector<uint8_t>& bytes);   // false: not connected, or enough is on its way
  std::vector<Packet> take();
  bool connected(const std::string& to) const;
  // "" while trying or fine; else why this PC can open no connection (no port).
  std::string trouble() const;
  void stop();

  struct Impl;
 private:
  Impl* d_;
};

}  // namespace online::lobby::files
