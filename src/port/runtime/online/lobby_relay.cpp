// See lobby_relay.h. The base64 is Melee Unlocked 1.0.95's (yougame_room_relay.h, GPL-2.0-or-later).
// SPDX-License-Identifier: GPL-2.0-or-later
#include "lobby_relay.h"
#include <enet/enet.h>

namespace online::lobby::relay {

std::string b64(const void* data, size_t n) {
  static const char* t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  const auto* p = static_cast<const unsigned char*>(data);
  std::string out;
  out.reserve((n + 2) / 3 * 4);
  for (size_t i = 0; i < n; i += 3) {
    const uint32_t v = (uint32_t)p[i] << 16 | (i + 1 < n ? (uint32_t)p[i + 1] << 8 : 0) | (i + 2 < n ? p[i + 2] : 0);
    out += t[v >> 18 & 63];
    out += t[v >> 12 & 63];
    out += i + 1 < n ? t[v >> 6 & 63] : '=';
    out += i + 2 < n ? t[v & 63] : '=';
  }
  return out;
}

bool unb64(const std::string& s, std::string& out, size_t max) {
  out.clear();
  if (s.empty() || s.size() % 4 || s.size() / 4 * 3 > max + 2) return false;
  const auto val = [](char c) -> int {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    return c == '+' ? 62 : c == '/' ? 63 : -1;
  };
  for (size_t i = 0; i < s.size(); i += 4) {
    const bool last = i + 4 == s.size();
    const int a = val(s[i]), b = val(s[i + 1]);
    const int c = s[i + 2] == '=' && last ? -2 : val(s[i + 2]);
    const int d = s[i + 3] == '=' && last ? -2 : val(s[i + 3]);
    if (a < 0 || b < 0 || c == -1 || d == -1 || (c == -2 && d != -2)) return false;
    out += (char)(a << 2 | b >> 4);
    if (c >= 0) out += (char)((b & 15) << 4 | c >> 2);
    if (d >= 0) out += (char)((c & 3) << 6 | d);
  }
  return out.size() <= max;
}

json pack(std::deque<std::string>& queue) {
  json p = json::array();
  size_t size = 0;
  while (!queue.empty()) {
    const std::string& g = queue.front();
    const size_t entry = (g.size() + 2) / 3 * 4 + 3;   // "...",
    if (!p.empty() && size + entry > kNoteBytes) break;
    p.push_back(b64(g.data(), g.size()));
    size += entry;
    queue.pop_front();
  }
  return p;
}

std::vector<std::string> unpack(const json& p) {
  std::vector<std::string> out;
  if (!p.is_array()) return out;
  for (const json& e : p) {
    std::string bytes;
    if (e.is_string() && unb64(e.get<std::string>(), bytes) && !bytes.empty()) out.push_back(std::move(bytes));
    if (out.size() >= 32) break;
  }
  return out;
}

StandIn::~StandIn() {
  if (socket_ != -1) enet_socket_destroy((ENetSocket)socket_);
}

bool StandIn::open() {
  if (socket_ != -1) return true;
  const ENetSocket s = enet_socket_create(ENET_SOCKET_TYPE_DATAGRAM);
  if (s == ENET_SOCKET_NULL) return false;
  ENetAddress a;
  enet_address_set_host(&a, "127.0.0.1");
  a.port = 0;
  ENetAddress bound;
  if (enet_socket_bind(s, &a) < 0 || enet_socket_get_address(s, &bound) < 0 || bound.port == 0 ||
      enet_socket_set_option(s, ENET_SOCKOPT_NONBLOCK, 1) < 0) {
    enet_socket_destroy(s);
    return false;
  }
  enet_socket_set_option(s, ENET_SOCKOPT_RCVBUF, 256 * 1024);
  socket_ = (intptr_t)s;
  port_ = bound.port;
  return true;
}

void StandIn::pump() {
  if (socket_ == -1) return;
  for (int k = 0; k < 256; ++k) {
    char bytes[2048];
    ENetBuffer buffer;
    buffer.data = bytes;
    buffer.dataLength = sizeof bytes;
    ENetAddress from;
    const int n = enet_socket_receive((ENetSocket)socket_, &from, &buffer, 1);
    if (n <= 0) break;
    // Only this PC's own netplay talks to the stand-in.
    ENetAddress loop;
    enet_address_set_host(&loop, "127.0.0.1");
    if (from.host != loop.host) continue;
    game_host_ = from.host;
    game_port_ = from.port;
    have_game_ = true;
    if ((size_t)n > kMaxDatagram) { ++dropped; continue; }
    if (out_.size() >= kMaxQueued) { out_.pop_front(); ++dropped; }
    out_.emplace_back(bytes, (size_t)n);
    ++sent;
  }
}

void StandIn::deliver(const std::string& datagram) {
  if (socket_ == -1 || !have_game_ || datagram.empty() || datagram.size() > kMaxDatagram) { ++dropped; return; }
  ENetAddress to;
  to.host = game_host_;
  to.port = game_port_;
  ENetBuffer buffer;
  buffer.data = (void*)datagram.data();
  buffer.dataLength = datagram.size();
  if (enet_socket_send((ENetSocket)socket_, &to, &buffer, 1) > 0) ++received;
  else ++dropped;
}

}  // namespace online::lobby::relay
