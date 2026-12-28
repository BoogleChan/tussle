// YouGame online, module net_connect: the address a match is played on. Binds a UDP port (the one the
// netplay will use), asks a STUN server through it what the internet sees (the NAT mapping the other
// player connects to), finds this computer's LAN address, then lets the port go for the netplay to bind.
// Slippi's own matchmaking does the same with its server; both players then connect at once (ENet), which
// opens each NAT for the other.
// Reference: melee-unlocked 1.0.96 yougame_link.cpp stun() / yougame_udp.h, RFC 5389 (STUN binding).
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace online::net {

struct Local {
  bool ok = false;
  uint16_t port = 0;   // the UDP port, free again when this returns: the netplay binds it next
  std::string lan;     // "a.b.c.d:port" on this network ("" when unknown)
  std::string ext;     // "a.b.c.d:port" as the internet sees it ("" when no STUN server answered)
  std::string error;
};
// Blocking (up to ~3 s). forced_port: 0 for a random one in 41000..50999 (as Slippi).
Local prepare(uint16_t forced_port = 0);
// Tests: prepare() answers with this instead of the network (an empty function restores it).
void set_prepare_for_tests(std::function<Local(uint16_t)> f);

// A STUN binding request with this transaction id (pure).
std::vector<uint8_t> stun_request(const std::array<uint8_t, 12>& tx);
// The mapped address in a STUN binding success answer for that transaction, "a.b.c.d:port", or "" (pure).
std::string stun_mapped(const uint8_t* data, size_t size, const std::array<uint8_t, 12>& tx);
// "a.b.c.d:port" with a usable IPv4 address and port (pure).
bool valid_endpoint(const std::string& s);
// The ip part of "a.b.c.d:port".
std::string ip_of(const std::string& endpoint);

}  // namespace online::net
