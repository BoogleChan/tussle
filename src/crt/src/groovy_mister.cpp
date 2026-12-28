// SPDX-License-Identifier: GPL-3.0-or-later
#include "crt/groovy_mister.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <windows.h>
#else
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <set>
#include <thread>

#include "lz4.h"

namespace crt {
namespace mister {

// ---------------------------------------------------------------- packets

Status parse_ack(const uint8_t a[13]) {
  auto u32 = [&](int i) { return uint32_t(a[i]) | uint32_t(a[i + 1]) << 8 | uint32_t(a[i + 2]) << 16 | uint32_t(a[i + 3]) << 24; };
  auto u16 = [&](int i) { return uint16_t(a[i] | a[i + 1] << 8); };
  Status s;
  s.frame_echo = u32(0);
  s.vcount_echo = u16(4);
  s.frame = u32(6);
  s.vcount = u16(10);
  const uint8_t b = a[12];
  s.vram_ready = b & 0x01; s.vram_end_frame = b & 0x02; s.vram_synced = b & 0x04; s.frameskip = b & 0x08;
  s.vblank = b & 0x10; s.field1 = b & 0x20; s.audio = b & 0x40; s.vram_queue = b & 0x80;
  return s;
}

static void put16(uint8_t* p, uint16_t v) { p[0] = uint8_t(v); p[1] = uint8_t(v >> 8); }
static void put32(uint8_t* p, uint32_t v) { for (int i = 0; i < 4; ++i) p[i] = uint8_t(v >> (8 * i)); }

void build_init(uint8_t out[5], bool lz4) {
  out[0] = kInit;
  out[1] = lz4 ? 1 : 0;
  out[2] = 0;   // no audio: the PC plays the sound
  out[3] = 0;
  out[4] = 0;   // BGR888
}

void build_switchres(uint8_t out[26], const Modeline& m) {
  out[0] = kSwitchres;
  uint64_t bits;
  std::memcpy(&bits, &m.pclock_mhz, 8);
  for (int i = 0; i < 8; ++i) out[1 + i] = uint8_t(bits >> (8 * i));
  put16(out + 9, m.h_active); put16(out + 11, m.h_begin); put16(out + 13, m.h_end); put16(out + 15, m.h_total);
  put16(out + 17, m.v_active); put16(out + 19, m.v_begin); put16(out + 21, m.v_end); put16(out + 23, m.v_total);
  out[25] = m.interlace;
}

int build_blit(uint8_t out[12], uint32_t frame, uint8_t field, uint16_t vsync_line, uint32_t lz4_size) {
  out[0] = kBlitFieldVsync;
  put32(out + 1, frame);
  out[5] = field;
  put16(out + 6, vsync_line);
  if (!lz4_size) return 8;
  put32(out + 8, lz4_size);
  return 12;
}

std::string Modeline::describe() const {
  char buf[256];
  std::snprintf(buf, sizeof buf, "%.6f MHz  %d %d %d %d  %d %d %d %d  %s (%.4f kHz, %.6f Hz)", pclock_mhz, h_active, h_begin,
                h_end, h_total, v_active, v_begin, v_end, v_total, interlaced() ? "interlace" : "progressive",
                line_s() > 0 ? 1e-3 / line_s() : 0.0, field_hz());
  return buf;
}

// ---------------------------------------------------------------- the socket

#ifdef _WIN32
using Sock = SOCKET;
static const Sock kNoSock = INVALID_SOCKET;
static bool would_block() { return WSAGetLastError() == WSAEWOULDBLOCK; }
static void close_sock(Sock s) { closesocket(s); }
static void set_nonblocking(Sock s) { u_long on = 1; ioctlsocket(s, FIONBIO, &on); }
struct WinsockUser {
  bool ok = false;
  WinsockUser() { WSADATA d; ok = WSAStartup(MAKEWORD(2, 2), &d) == 0; }
  ~WinsockUser() { if (ok) WSACleanup(); }
};
#else
using Sock = int;
static const Sock kNoSock = -1;
static bool would_block() { return errno == EAGAIN || errno == EWOULDBLOCK; }
static void close_sock(Sock s) { ::close(s); }
static void set_nonblocking(Sock s) { fcntl(s, F_SETFL, fcntl(s, F_GETFL, 0) | O_NONBLOCK); }
struct WinsockUser { bool ok = true; };
#endif

class Link {
 public:
  ~Link() { if (sock_ != kNoSock) close_sock(sock_); }

  bool open(const std::string& host, uint16_t port, std::string* error) {
    if (!wsa_.ok) { *error = "the network could not be started (WSAStartup)"; return false; }
    addrinfo hints{}, *res = nullptr;
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;
    if (getaddrinfo(host.c_str(), nullptr, &hints, &res) != 0 || !res) { *error = "no address for \"" + host + "\""; return false; }
    std::memcpy(&to_, res->ai_addr, sizeof to_);
    freeaddrinfo(res);
    to_.sin_port = htons(port);
    sock_ = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock_ == kNoSock) { *error = "no UDP socket"; return false; }
    // A whole picture fits in the send buffer, so streaming it only copies; the receive side holds a
    // burst of ACKs.
    int big = 4 << 20;
    setsockopt(sock_, SOL_SOCKET, SO_SNDBUF, (const char*)&big, sizeof big);
    int rbig = 256 << 10;
    setsockopt(sock_, SOL_SOCKET, SO_RCVBUF, (const char*)&rbig, sizeof rbig);
    set_nonblocking(sock_);
    return true;
  }

  // False on a hard error. Waits out a full send buffer.
  bool send(const void* data, size_t bytes) {
    for (int tries = 0; tries < 20000; ++tries) {
      const long long r = (long long)sendto(sock_, (const char*)data, (int)bytes, 0, (const sockaddr*)&to_, sizeof to_);
      if (r == (long long)bytes) return true;
      if (r < 0 && would_block()) { std::this_thread::yield(); continue; }
      return false;
    }
    return false;
  }

  // Waits up to `seconds` for a datagram to read; false on timeout.
  bool wait_readable(double seconds) {
    fd_set set;
    FD_ZERO(&set);
    FD_SET(sock_, &set);
    timeval tv;
    tv.tv_sec = 0;
    tv.tv_usec = (long)(seconds * 1e6);
    return select((int)sock_ + 1, &set, nullptr, nullptr, &tv) > 0;
  }

  // One datagram from the MiSTer, if one is waiting: its length, else -1.
  int receive(uint8_t* buf, int cap) {
    for (;;) {
      sockaddr_in from{};
#ifdef _WIN32
      int len = sizeof from;
#else
      socklen_t len = sizeof from;
#endif
      const auto r = recvfrom(sock_, (char*)buf, cap, 0, (sockaddr*)&from, &len);
      if (r < 0) {
#ifdef _WIN32
        // A port-unreachable from an earlier send shows up here on Windows: not a datagram, read on.
        if (WSAGetLastError() == WSAECONNRESET) continue;
#endif
        return -1;
      }
      if (from.sin_addr.s_addr != to_.sin_addr.s_addr) continue;   // someone else
      return (int)r;
    }
  }

 private:
  WinsockUser wsa_;
  Sock sock_ = kNoSock;
  sockaddr_in to_{};
};

// ---------------------------------------------------------------- discovery

std::vector<std::string> find(double wait_s) {
  std::vector<std::string> found;
  WinsockUser wsa;
  if (!wsa.ok) return found;
  Sock s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
  if (s == kNoSock) return found;
  int on = 1;
  setsockopt(s, SOL_SOCKET, SO_BROADCAST, (const char*)&on, sizeof on);
  set_nonblocking(s);
  std::set<uint32_t> targets;   // host order
  targets.insert(0xFFFFFFFFu);
  auto add_net = [&](uint32_t ip, uint32_t mask) {
    if ((ip >> 24) == 127 || !mask) return;
    targets.insert(ip | ~mask);   // the network's broadcast
    // Every host of a small network too: some setups drop broadcasts.
    if (~mask <= 0x3FFu)
      for (uint32_t h = 1; h < ~mask; ++h) targets.insert((ip & mask) | h);
  };
#ifdef _WIN32
  ULONG size = 16 << 10;
  std::vector<uint8_t> buf(size);
  if (GetAdaptersAddresses(AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER, nullptr,
                           (IP_ADAPTER_ADDRESSES*)buf.data(), &size) == ERROR_BUFFER_OVERFLOW) {
    buf.resize(size);
  }
  if (GetAdaptersAddresses(AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER, nullptr,
                           (IP_ADAPTER_ADDRESSES*)buf.data(), &size) == NO_ERROR) {
    for (auto* a = (IP_ADAPTER_ADDRESSES*)buf.data(); a; a = a->Next) {
      if (a->OperStatus != IfOperStatusUp) continue;
      for (auto* u = a->FirstUnicastAddress; u; u = u->Next) {
        if (u->Address.lpSockaddr->sa_family != AF_INET) continue;
        const uint32_t ip = ntohl(((sockaddr_in*)u->Address.lpSockaddr)->sin_addr.s_addr);
        const int prefix = std::clamp<int>(u->OnLinkPrefixLength, 0, 32);
        add_net(ip, prefix ? ~0u << (32 - prefix) : 0);
      }
    }
  }
#else
  ifaddrs* list = nullptr;
  if (getifaddrs(&list) == 0) {
    for (ifaddrs* i = list; i; i = i->ifa_next) {
      if (!i->ifa_addr || i->ifa_addr->sa_family != AF_INET || !i->ifa_netmask || !(i->ifa_flags & IFF_UP)) continue;
      add_net(ntohl(((sockaddr_in*)i->ifa_addr)->sin_addr.s_addr), ntohl(((sockaddr_in*)i->ifa_netmask)->sin_addr.s_addr));
    }
    freeifaddrs(list);
  }
#endif
  const uint8_t ask = kGetVersion;
  for (uint32_t t : targets) {
    sockaddr_in to{};
    to.sin_family = AF_INET;
    to.sin_port = htons(kPort);
    to.sin_addr.s_addr = htonl(t);
    sendto(s, (const char*)&ask, 1, 0, (const sockaddr*)&to, sizeof to);
  }
  const auto until = std::chrono::steady_clock::now() + std::chrono::duration<double>(wait_s);
  while (std::chrono::steady_clock::now() < until) {
    uint8_t reply[64];
    sockaddr_in from{};
#ifdef _WIN32
    int len = sizeof from;
#else
    socklen_t len = sizeof from;
#endif
    const auto r = recvfrom(s, (char*)reply, sizeof reply, 0, (sockaddr*)&from, &len);
    if (r == 1 && ntohs(from.sin_port) == kPort) {
      char ip[INET_ADDRSTRLEN] = {};
      inet_ntop(AF_INET, &from.sin_addr, ip, sizeof ip);
      if (std::find(found.begin(), found.end(), ip) == found.end()) found.push_back(ip);
    } else if (r < 0) {
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
  }
  close_sock(s);
  return found;
}

// ---------------------------------------------------------------- the beam

Beam::Beam(Link& link, Clock& clock, const Modeline& m) : link_(link), clock_(clock), mode_(m) {
  const bool il = m.interlaced();
  field_lines_ = il ? m.v_total / 2.0 : m.v_total;
  line_s_ = m.line_s();
  timing_.period_lines = il ? (m.v_total + 1) / 2 : m.v_total;
  timing_.active_lines = il ? m.v_active / 2 : m.v_active;
  timing_.period_s = m.field_s();
  // ACKs are read and timed on a thread of their own the moment they land: the game's threads may be
  // busy or asleep for milliseconds, and an ACK read late reads as a beam that is behind.
  receiver_ = std::thread([this] {
    uint8_t buf[64];
    while (!stop_.load(std::memory_order_relaxed)) {
      if (!link_.wait_readable(0.02)) continue;
      for (;;) {
        const int n = link_.receive(buf, sizeof buf);
        if (n < 0) break;
        if (n < 13) continue;
        const double now = clock_.now();
        std::lock_guard<std::mutex> lock(queue_mutex_);
        if (queue_.size() < 256) queue_.push_back({parse_ack(buf), now});
      }
    }
  });
}

Beam::~Beam() {
  stop_ = true;
  if (receiver_.joinable()) receiver_.join();
}

int Beam::raw_field_line(uint16_t vcount) const {
  // vcount counts from 1. Interlaced: the frame's line numbers, so field 1 on the odd ones and
  // field 2 on the even ones, two per scanned line.
  const int v = std::max<int>(vcount, 1) - 1;
  return mode_.interlaced() ? v >> 1 : v;
}

double Beam::raw_at(double t) const { return anchor_raw_ + (t - anchor_time_) / line_s_; }

void Beam::anchor(const Status& s, double received) {
  // The FPGA read its counters when the request reached it: half a round trip before the ACK came.
  // An ACK that was held up anywhere (the MiSTer busy taking a picture, the PC's network stack) makes
  // the beam look earlier than it is, never later. So the newest anchor stands only if it puts the
  // beam at least as far on as the current model does; an earlier one moves the model back by a
  // hair at most, which still follows any drift between the two clocks (a few lines a minute).
  const double t = received - one_way_s_;
  const double raw = s.frame * field_lines_ + raw_field_line(s.vcount);
  last_recv_ = received;
  last_ = s;
  if (have_anchor_) {
    const double model = raw_at(t);
    if (std::fabs(raw - model) < field_lines_) {   // else: a jump (a new mode): take it as it is
      if (raw < model) {
        anchor_raw_ = model - std::min(model - raw, 0.05);
        anchor_time_ = t;
        return;
      }
    }
  }
  anchor_time_ = t;
  anchor_raw_ = raw;
  have_anchor_ = true;
}

bool Beam::poll() {
  std::lock_guard<std::mutex> lock(mutex_);
  return poll_locked();
}

bool Beam::poll_locked() {
  std::vector<Received> got;
  {
    std::lock_guard<std::mutex> lock(queue_mutex_);
    got.swap(queue_);
  }
  for (const Received& r : got) {
    if (r.status.frame_echo) note_echo(r.status);
    anchor(r.status, r.time);
  }
  return !got.empty();
}

bool Beam::wait_status(double seconds, double* received) {
  const double until = clock_.now() + seconds;
  for (;;) {
    double t = 0;
    {
      std::lock_guard<std::mutex> lock(queue_mutex_);
      if (!queue_.empty()) t = queue_.back().time;
    }
    if (t > 0) {
      poll();
      if (received) *received = t;
      return true;
    }
    if (clock_.now() >= until) return false;
    clock_.sleep_for(0.0002);
  }
}

void Beam::request_status() {
  const uint8_t c = kGetStatus;
  link_.send(&c, 1);
}

ScanState Beam::read() {
  std::lock_guard<std::mutex> lock(mutex_);
  poll_locked();
  ScanState st;
  const double now = clock_.now();
  // No pictures going out (the game loading, a menu without frames): ask for the beam now and then,
  // so the model never goes stale.
  if (now - last_recv_ > 0.05 && now - last_request_ > 0.02) {
    last_request_ = now;
    const uint8_t c = kGetStatus;
    link_.send(&c, 1);
  }
  if (!have_anchor_ || now - last_recv_ > 0.5) return st;   // no word from the MiSTer: frame delay runs on the clock
  const double r = raw_at(now + one_way_s_ + margin_s_);
  const double in_field = r - std::floor(r / field_lines_) * field_lines_;
  const int line = timing_.wrap((int)std::floor(in_field) - picture_start_);
  st.ok = true;
  st.counter = line;
  st.in_vblank = line >= timing_.active_lines;
  return st;
}

void Beam::target_for_send(double send_time, uint32_t* frame, uint16_t* vsync_line) {
  std::lock_guard<std::mutex> lock(mutex_);
  if (!have_anchor_) { *frame = 1; *vsync_line = 1; return; }
  const double arrive = raw_at(send_time + one_way_s_);
  const double field = std::floor(arrive / field_lines_);
  const double in_field = arrive - field * field_lines_;
  const double m = in_field - picture_start_ < 0 ? in_field - picture_start_ + field_lines_ : in_field - picture_start_;
  // The picture is for the field whose first picture line comes next; one that lands in the top of
  // a picture (a late frame) is still that field's.
  const double start = m < timing_.active_lines / 2 ? arrive - m : arrive + (field_lines_ - m);
  *frame = (uint32_t)std::floor((start + 0.5) / field_lines_);
  const int l = (int)in_field;
  *vsync_line = (uint16_t)(mode_.interlaced() ? 2 * l + 1 : l + 1);
  planned_[planned_at_] = {*frame, arrive};
  planned_at_ = (planned_at_ + 1) % 8;
}

void Beam::note_echo(const Status& s) {
  for (const Planned& p : planned_) {
    if (p.frame != s.frame_echo || !p.frame) continue;
    const double actual = s.frame * field_lines_ + raw_field_line(s.vcount);
    const double err = actual - p.raw;
    if (std::fabs(err) > field_lines_) return;   // a counter jump (mode change, a reset): not a timing sample
    echo_sum_ += err;
    if (std::fabs(err) > std::fabs(echo_worst_)) echo_worst_ = err;
    ++echo_n_;
    // Any hold-up on the way only makes a header land later, so the earliest landings of the last
    // second show the network alone. A one-way time off by d puts the model d ahead and the planned
    // landing 2d ahead: correct by half the smallest error, once a second, and gently.
    window_min_ = std::min(window_min_, err);
    if (++window_n_ >= 60) {
      one_way_s_ = std::clamp(one_way_s_ + 0.5 * 0.5 * window_min_ * line_s_, 0.00005, 0.008);
      window_min_ = 1e9;
      window_n_ = 0;
    }
    return;
  }
}

std::string Beam::learn_picture_start(const std::vector<std::pair<int, bool>>& samples) {
  const int n = (int)std::ceil(field_lines_);
  std::vector<int> blank(n, 0), pic(n, 0);
  for (const auto& sv : samples) {
    if (sv.first < 0 || sv.first >= n) continue;
    (sv.second ? blank : pic)[sv.first]++;
  }
  // Majority per line; lines never seen take their neighbour's.
  std::vector<int> state(n, -1);
  for (int l = 0; l < n; ++l) if (blank[l] + pic[l]) state[l] = blank[l] > pic[l] ? 1 : 0;
  int seen = 0;
  for (int v : state) seen += v >= 0;
  char note[160];
  if (seen < n / 2) {
    std::snprintf(note, sizeof note, "picture start: too few status samples (%d of %d lines seen); line 0 assumed", seen, n);
    return note;
  }
  for (int pass = 0; pass < n; ++pass)
    for (int l = 0; l < n; ++l) if (state[l] < 0 && state[(l + n - 1) % n] >= 0) state[l] = state[(l + n - 1) % n];
  int start = -1, picture = 0;
  for (int l = 0; l < n; ++l) {
    picture += state[l] == 0;
    if (state[(l + n - 1) % n] == 1 && state[l] == 0) start = start < 0 ? l : start;
  }
  const int expect = timing_.active_lines;
  if (start < 0 || std::abs(picture - expect) > 8) {
    std::snprintf(note, sizeof note, "picture start: blanking not clear (%d picture lines seen, %d expected); line 0 assumed",
                  picture, expect);
    return note;
  }
  {
    std::lock_guard<std::mutex> lock(mutex_);
    picture_start_ = start;
  }
  std::snprintf(note, sizeof note, "picture starts at FPGA field line %d (%d picture lines seen, %d expected)", start, picture, expect);
  return note;
}

// ---------------------------------------------------------------- the session

Output::Output(Clock& clock) : clock_(clock) {}
Output::~Output() { close(); }

static bool wait_ack(Link& link, Clock& clock, double seconds, Status* out, double* when) {
  const double until = clock.now() + seconds;
  uint8_t buf[64];
  while (clock.now() < until) {
    const int n = link.receive(buf, sizeof buf);
    if (n >= 13) { *out = parse_ack(buf); if (when) *when = clock.now(); return true; }
    if (n < 0) clock.sleep_for(0.0002);
  }
  return false;
}

bool Output::open(const OutputConfig& cfg, const Modeline& mode, std::string* error) {
  close();
  cfg_ = cfg;
  mode_ = mode;
  auto fail = [&](const std::string& why) { if (error) *error = why; beam_.reset(); link_.reset(); return false; };
  if (!(mode.pclock_mhz > 0) || !mode.h_total || !mode.v_total || !mode.h_active || !mode.v_active) return fail("no modeline");
  link_ = std::make_unique<Link>();
  std::string why;
  if (!link_->open(cfg.host, cfg.port, &why)) return fail(why);

  // CMD_INIT; the ACK says a Groovy core is there.
  uint8_t init[5];
  build_init(init, cfg.lz4);
  Status st;
  double when = 0;
  bool answered = false;
  for (int attempt = 0; attempt < 4 && !answered; ++attempt) {
    link_->send(init, sizeof init);
    answered = wait_ack(*link_, clock_, 0.5, &st, &when);
  }
  if (!answered)
    return fail("no answer from a MiSTer at " + cfg.host + " (is the Groovy core loaded, with MiSTer_groovy as its main?)");

  uint8_t sw[26];
  build_switchres(sw, mode);
  link_->send(sw, sizeof sw);
  beam_ = std::make_unique<Beam>(*link_, clock_, mode);
  beam_->set_margin_s(cfg.margin_s);

  // The round trip: the median of a few status requests.
  std::vector<double> rtt;
  for (int i = 0; i < 40; ++i) {
    beam_->poll();   // nothing old left over
    const double t0 = clock_.now();
    beam_->request_status();
    if (beam_->wait_status(0.05, &when)) rtt.push_back(when - t0);
  }
  if (rtt.size() < 10) return fail("the MiSTer at " + cfg.host + " stopped answering (" + std::to_string(rtt.size()) + " of 40 status requests)");
  std::sort(rtt.begin(), rtt.end());
  const double median = rtt[rtt.size() / 2];
  beam_->set_one_way_s(std::max(0.00005, median / 2));

  // The mode settles on black fields sent on the beam, while status samples show where its picture is.
  packed_.assign((size_t)width() * height() * 3, 0);
  lz4_.resize((size_t)LZ4_compressBound((int)packed_.size()));
  std::vector<std::pair<int, bool>> samples;
  const double settle_until = clock_.now() + cfg.settle_s;
  double next_frame = clock_.now();
  while (clock_.now() < settle_until) {
    beam_->request_status();
    clock_.sleep_for(0.0008);
    if (beam_->poll()) samples.push_back({beam_->raw_field_line(beam_->last().vcount), beam_->last().vblank});
    if (clock_.now() >= next_frame) {
      set_black();
      send_picture();
      next_frame += mode.field_s();
    }
  }
  note_ = beam_->learn_picture_start(samples);
  char rt[96];
  std::snprintf(rt, sizeof rt, "; round trip %.3f ms (best %.3f, worst %.3f)", median * 1e3, rtt.front() * 1e3, rtt.back() * 1e3);
  note_ += rt;
  // Fresh anchors with the learned picture start.
  for (int i = 0; i < 3; ++i) { beam_->request_status(); clock_.sleep_for(0.002); beam_->poll(); }
  if (!beam_->have_anchor()) return fail("the MiSTer at " + cfg.host + " stopped answering");
  beam_->reset_echo_stats();
  delay_ = std::make_unique<FrameDelay>(*beam_, clock_, beam_->timing(), CounterMap{}, cfg.delay, cfg.budget);
  return true;
}

void Output::close() {
  delay_.reset();
  if (link_) {
    const uint8_t c = kClose;
    link_->send(&c, 1);
  }
  beam_.reset();
  link_.reset();
  have_picture_ = false;
}

std::string Output::describe() const {
  return "MiSTer " + cfg_.host + ": " + mode_.describe() + (cfg_.lz4 ? ", LZ4" : ", raw") + "\nbeam: " + note_;
}

void Output::set_black() {
  std::fill(packed_.begin(), packed_.end(), 0);
  payload_ = packed_.size();
  if (cfg_.lz4) payload_ = (size_t)LZ4_compress_default((const char*)packed_.data(), (char*)lz4_.data(), (int)packed_.size(), (int)lz4_.size());
  have_picture_ = true;
}

void Output::set_picture_rgba(const uint8_t* rgba, int w, int h, size_t pitch) {
  const int ow = width(), oh = height();
  if (!rgba || w <= 0 || h <= 0 || packed_.size() != (size_t)ow * oh * 3) return;
  // Nearest, at pixel centres, as the CRT renderer's present does: 640x480 to 640x480 is a copy, and
  // 480 lines to 240p take every other line.
  std::vector<int> xs(ow);
  for (int x = 0; x < ow; ++x) xs[x] = std::min(w - 1, (int)((x + 0.5) * w / ow));
  uint8_t* out = packed_.data();
  for (int y = 0; y < oh; ++y) {
    const uint8_t* row = rgba + pitch * (size_t)std::min(h - 1, (int)((y + 0.5) * h / oh));
    if (w == ow) {
      for (int x = 0; x < ow; ++x, out += 3, row += 4) { out[0] = row[2]; out[1] = row[1]; out[2] = row[0]; }
    } else {
      for (int x = 0; x < ow; ++x, out += 3) { const uint8_t* p = row + 4 * xs[x]; out[0] = p[2]; out[1] = p[1]; out[2] = p[0]; }
    }
  }
  payload_ = packed_.size();
  if (cfg_.lz4) payload_ = (size_t)LZ4_compress_default((const char*)packed_.data(), (char*)lz4_.data(), (int)packed_.size(), (int)lz4_.size());
  have_picture_ = payload_ > 0;
}

bool Output::send_picture() {
  if (!have_picture_ || !link_ || !beam_) return false;
  const double t0 = clock_.now();
  uint32_t frame = 0;
  uint16_t vsync = 0;
  beam_->target_for_send(t0, &frame, &vsync);
  uint8_t header[12];
  // Field 0: on an interlaced mode the core takes both fields from the whole frame sent (interlace 2).
  const int hl = build_blit(header, frame, 0, vsync, cfg_.lz4 ? (uint32_t)payload_ : 0);
  bool ok = link_->send(header, hl);
  const uint8_t* data = cfg_.lz4 ? lz4_.data() : packed_.data();
  for (size_t at = 0; ok && at < payload_; at += kChunk) ok = link_->send(data + at, std::min<size_t>(kChunk, payload_ - at));
  have_picture_ = false;
  last_send_s_ = clock_.now() - t0;
  if (ok) ++sent_; else ++send_errors_;
  return ok;
}

}  // namespace mister
}  // namespace crt
