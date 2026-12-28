// SPDX-License-Identifier: GPL-2.0-or-later
#include "net_connect.h"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <random>
#include "yg_log.h"
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#pragma comment(lib, "ws2_32.lib")
#else
#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#endif

namespace online::net {
namespace {
constexpr uint32_t kMagic = 0x2112A442;
#ifdef _WIN32
using Sock = SOCKET;
const Sock kBad = INVALID_SOCKET;
void close_sock(Sock s) { closesocket(s); }
#else
using Sock = int;
const Sock kBad = -1;
void close_sock(Sock s) { ::close(s); }
#endif
std::string endpoint(uint32_t ip_host_order, uint16_t port) {
  char b[32];
  std::snprintf(b, sizeof b, "%u.%u.%u.%u:%u", ip_host_order >> 24, (ip_host_order >> 16) & 255, (ip_host_order >> 8) & 255,
                ip_host_order & 255, port);
  return b;
}
}  // namespace

std::vector<uint8_t> stun_request(const std::array<uint8_t, 12>& tx) {
  std::vector<uint8_t> r = {0x00, 0x01, 0x00, 0x00, 0x21, 0x12, 0xA4, 0x42};   // binding request, no attributes
  r.insert(r.end(), tx.begin(), tx.end());
  return r;
}

std::string stun_mapped(const uint8_t* d, size_t n, const std::array<uint8_t, 12>& tx) {
  if (n < 20 || d[0] != 0x01 || d[1] != 0x01) return {};            // binding success response
  const size_t len = ((size_t)d[2] << 8) | d[3];
  if (20 + len > n) return {};
  if (((uint32_t)d[4] << 24 | (uint32_t)d[5] << 16 | (uint32_t)d[6] << 8 | d[7]) != kMagic) return {};
  if (std::memcmp(d + 8, tx.data(), 12) != 0) return {};
  std::string plain;
  for (size_t at = 20; at + 4 <= 20 + len;) {
    const uint16_t type = (uint16_t)(d[at] << 8 | d[at + 1]), alen = (uint16_t)(d[at + 2] << 8 | d[at + 3]);
    const uint8_t* v = d + at + 4;
    if (at + 4 + alen > 20 + len) break;
    if ((type == 0x0020 || type == 0x0001) && alen >= 8 && v[1] == 0x01) {   // (XOR-)MAPPED-ADDRESS, IPv4
      uint16_t port = (uint16_t)(v[2] << 8 | v[3]);
      uint32_t ip = (uint32_t)v[4] << 24 | (uint32_t)v[5] << 16 | (uint32_t)v[6] << 8 | v[7];
      if (type == 0x0020) { port ^= (uint16_t)(kMagic >> 16); ip ^= kMagic; return endpoint(ip, port); }
      plain = endpoint(ip, port);
    }
    at += 4 + ((alen + 3u) & ~3u);
  }
  return plain;
}

bool valid_endpoint(const std::string& s) {
  unsigned a, b, c, d, p;
  char tail;
  if (std::sscanf(s.c_str(), "%u.%u.%u.%u:%u%c", &a, &b, &c, &d, &p, &tail) != 5) return false;
  return a < 256 && b < 256 && c < 256 && d < 256 && p > 0 && p < 65536 && !(a == 0 && b == 0 && c == 0 && d == 0);
}

std::string ip_of(const std::string& e) { const size_t c = e.rfind(':'); return c == std::string::npos ? e : e.substr(0, c); }

namespace { std::function<Local(uint16_t)> g_fake; }
void set_prepare_for_tests(std::function<Local(uint16_t)> f) { g_fake = std::move(f); }

Local prepare(uint16_t forced_port) {
  if (g_fake) return g_fake(forced_port);
  Local out;
#ifdef _WIN32
  WSADATA wsa;
  WSAStartup(MAKEWORD(2, 2), &wsa);   // counted: harmless when ENet already started it
#endif
  static std::mt19937 rng((uint32_t)std::chrono::steady_clock::now().time_since_epoch().count());
  Sock s = kBad;
  for (int tries = 0; tries < 15 && s == kBad; ++tries) {
    const uint16_t port = forced_port ? forced_port : (uint16_t)(41000 + rng() % 10000);
    Sock t = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (t == kBad) break;
    sockaddr_in a{};
    a.sin_family = AF_INET; a.sin_port = htons(port); a.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(t, (sockaddr*)&a, sizeof a) == 0) { s = t; out.port = port; break; }
    close_sock(t);
    if (forced_port) break;
  }
  if (s == kBad) { out.error = "Couldn't open a UDP port for the match"; return out; }
#ifdef _WIN32
  DWORD ms = 700;
  setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char*)&ms, sizeof ms);
#else
  timeval tv{0, 700000};
  setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
#endif
  // STUN through the match's own port: the mapping it makes is the one the other player reaches.
  static const char* servers[][2] = {{"stun.l.google.com", "19302"}, {"stun.cloudflare.com", "3478"}};
  for (auto& srv : servers) {
    addrinfo hints{}, *res = nullptr;
    hints.ai_family = AF_INET; hints.ai_socktype = SOCK_DGRAM;
    if (getaddrinfo(srv[0], srv[1], &hints, &res) != 0 || !res) continue;
    std::array<uint8_t, 12> tx;
    for (auto& b : tx) b = (uint8_t)rng();
    const std::vector<uint8_t> req = stun_request(tx);
    for (int attempt = 0; attempt < 2 && out.ext.empty(); ++attempt) {
      sendto(s, (const char*)req.data(), (int)req.size(), 0, res->ai_addr, (int)res->ai_addrlen);
      uint8_t buf[512];
      const int n = (int)recv(s, (char*)buf, sizeof buf, 0);
      if (n > 0) out.ext = stun_mapped(buf, (size_t)n, tx);
    }
    freeaddrinfo(res);
    if (!out.ext.empty()) break;
  }
  close_sock(s);
  // The LAN address: the interface the system would use toward the internet (nothing is sent).
  Sock l = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
  if (l != kBad) {
    sockaddr_in a{};
    a.sin_family = AF_INET; a.sin_port = htons(53);
    inet_pton(AF_INET, "8.8.8.8", &a.sin_addr);
    if (connect(l, (sockaddr*)&a, sizeof a) == 0) {
      sockaddr_in me{};
      socklen_t len = sizeof me;
      if (getsockname(l, (sockaddr*)&me, &len) == 0) out.lan = endpoint(ntohl(me.sin_addr.s_addr), out.port);
    }
    close_sock(l);
  }
  yg::log::line("connect: UDP port ready, STUN %s, LAN %s", out.ext.empty() ? "none" : "ok", out.lan.empty() ? "none" : "ok");
  out.ok = !out.ext.empty() || !out.lan.empty();
  if (!out.ok) out.error = "Couldn't find this computer's address for the match";
  return out;
}

}  // namespace online::net
