// Slippi 3.7.0 matchmaking over a WebSocket, and STUN (see slippi_mm_ws.h).
// SPDX-License-Identifier: GPL-2.0-or-later
#include "slippi_mm_ws.h"
#include "host.h"
#include "test_env.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winhttp.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <optional>
#include <vector>
#include <mutex>
#include <random>
#include <thread>

#pragma comment(lib, "winhttp.lib")

namespace slippi::mmws {

// ---------------------------------------------------------------- STUN
namespace {
constexpr uint32_t MAGIC_COOKIE = 0x2112A442;
constexpr uint16_t BINDING_REQUEST = 0x0001, BINDING_SUCCESS = 0x0101;
constexpr uint16_t ATTR_MAPPED_ADDRESS = 0x0001, ATTR_XOR_MAPPED_ADDRESS = 0x0020;
uint16_t be16(const uint8_t* p) { return (uint16_t)((p[0] << 8) | p[1]); }
uint32_t be32(const uint8_t* p) { return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; }
bool decode_address(const uint8_t* v, size_t len, bool xored, StunAddress& out) {
  if (len < 8 || v[1] != 0x01) return false;   // IPv4 only
  uint16_t port = be16(v + 2);
  uint32_t ip = be32(v + 4);
  if (xored) { port ^= (uint16_t)(MAGIC_COOKIE >> 16); ip ^= MAGIC_COOKIE; }
  out.answered = true; out.ip = ip; out.port = port;
  return true;
}
}  // namespace

void stun_build_request(uint8_t out[STUN_REQUEST_LEN]) {
  out[0] = (uint8_t)(BINDING_REQUEST >> 8); out[1] = (uint8_t)BINDING_REQUEST;
  out[2] = 0; out[3] = 0;
  for (int i = 0; i < 4; ++i) out[4 + i] = (uint8_t)(MAGIC_COOKIE >> (24 - 8 * i));
  // The transaction ID only has to keep a stale or foreign response from passing for ours.
  static std::mutex m;
  static std::mt19937_64 rng(std::random_device{}() ^ (uint64_t)std::chrono::steady_clock::now().time_since_epoch().count());
  std::lock_guard<std::mutex> lk(m);
  const uint64_t a = rng(), b = rng();
  for (int i = 0; i < 8; ++i) out[8 + i] = (uint8_t)(a >> (8 * i));
  for (int i = 0; i < 4; ++i) out[16 + i] = (uint8_t)(b >> (8 * i));
}

bool stun_parse_response(const uint8_t request[STUN_REQUEST_LEN], const uint8_t* r, size_t len, StunAddress& out) {
  if (len < STUN_REQUEST_LEN || be16(r) != BINDING_SUCCESS || be32(r + 4) != MAGIC_COOKIE) return false;
  if (std::memcmp(r + 8, request + 8, 12) != 0) return false;
  const size_t body_len = std::min<size_t>(be16(r + 2), len - 20);
  const uint8_t* body = r + 20;
  StunAddress fallback;
  size_t off = 0;
  while (off + 4 <= body_len) {
    const uint16_t type = be16(body + off), alen = be16(body + off + 2);
    const size_t vstart = off + 4, vend = vstart + alen;
    if (vend > body_len) break;
    if (type == ATTR_XOR_MAPPED_ADDRESS) {
      StunAddress a;
      if (decode_address(body + vstart, alen, true, a)) { out = a; return true; }
    } else if (type == ATTR_MAPPED_ADDRESS && !fallback.answered) {
      decode_address(body + vstart, alen, false, fallback);
    }
    off = vend + ((4 - (alen % 4)) % 4);   // attributes are padded to four bytes
  }
  if (!fallback.answered) return false;
  out = fallback;
  return true;
}

const char* classify_nat(const StunAddress& a, const StunAddress& b) {
  if (!a.answered || !b.answered) return "unknown";
  return a.ip == b.ip && a.port == b.port ? "cone" : "symmetric";
}

std::string ip_string(uint32_t ip) {
  char buf[16];
  std::snprintf(buf, sizeof buf, "%u.%u.%u.%u", ip >> 24, (ip >> 16) & 255, (ip >> 8) & 255, ip & 255);
  return buf;
}

std::string service_url(const std::string& app_version) {
  if (const char* v = host::test_env::getenv("SLIPPI_MM_URL"); v && *v) return v;
  return app_version.find("dev") != std::string::npos ? "wss://matchmaking-dev.slippi.gg/v1/queue"
                                                      : "wss://matchmaking.slippi.gg/v1/queue";
}

// ---------------------------------------------------------------- the session
namespace {
using json = nlohmann::json;
using Clock = std::chrono::steady_clock;
constexpr auto CONNECT_TIMEOUT_MS = 5000;
constexpr auto HANDSHAKE_TIMEOUT_MS = 10000;
constexpr int CONNECT_ATTEMPTS = 3;
// How long after losing a queued ticket's connection resuming is worth trying: the service drops a
// silent ticket after thirty seconds.
constexpr auto RESUME_WINDOW = std::chrono::seconds(15);
constexpr auto RETRY_DELAY = std::chrono::seconds(1);
// How long a connection may go without the service acknowledging its join or resume.
constexpr auto JOIN_TIMEOUT = std::chrono::seconds(5);
// The service sends a status every few seconds while queued. After this long with nothing a ping goes
// out, and after the liveness timeout the connection counts as lost: a network that drops silently
// would otherwise leave the search running after the service had dropped the ticket.
constexpr auto PING_AFTER = std::chrono::seconds(5);
constexpr auto LIVENESS_TIMEOUT = std::chrono::seconds(15);

std::wstring widen(const std::string& s) {
  int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
  std::wstring w(n ? n - 1 : 0, 0);
  if (n) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, w.data(), n);
  return w;
}
}  // namespace

struct Session::Shared {
  std::string url, join_json;
  std::atomic<int> state{CONNECTING};
  std::atomic<bool> cancelled{false};
  mutable std::mutex mutex;   // result, error, latest_version, the live socket
  std::string result, error, latest_version;
  HINTERNET socket = nullptr;
  std::mutex send_mutex;

  void fail(const std::string& message) {
    host::log("slippi: matchmaking: %s", message.c_str());
    { std::lock_guard<std::mutex> lk(mutex); error = message; }
    state.store(FAILED);
  }
  // From any thread: the worker blocked in a receive returns at once.
  void close_socket() {
    std::lock_guard<std::mutex> lk(mutex);
    if (socket) { WinHttpCloseHandle(socket); socket = nullptr; }
  }
  bool send(const std::string& text) {
    std::lock_guard<std::mutex> sl(send_mutex);
    HINTERNET s;
    { std::lock_guard<std::mutex> lk(mutex); s = socket; }
    if (!s) return false;
    return WinHttpWebSocketSend(s, WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE, (PVOID)text.data(), (DWORD)text.size()) == NO_ERROR;
  }
  // Sleeps in small steps; true when cancelled meanwhile.
  bool sleep_unless_cancelled(std::chrono::milliseconds total) {
    const auto end = Clock::now() + total;
    while (Clock::now() < end) {
      if (cancelled.load()) { state.store(IDLE); return true; }
      std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    return false;
  }
};

namespace {
const wchar_t* USER_AGENT = L"SlippiDolphin (b: ishiiruka) (v: 3.7.0) (o: windows)";

struct Connection { HINTERNET session = nullptr, connect = nullptr; };
void close_connection(Connection& c) {
  if (c.connect) WinHttpCloseHandle(c.connect);
  if (c.session) WinHttpCloseHandle(c.session);
  c = {};
}

// Opens the WebSocket. Returns the socket handle or null with the reason in *why.
HINTERNET open_socket(const std::string& url, Connection& c, std::string* why) {
  std::string http_url = url;
  if (http_url.rfind("wss://", 0) == 0) http_url = "https://" + http_url.substr(6);
  else if (http_url.rfind("ws://", 0) == 0) http_url = "http://" + http_url.substr(5);
  std::wstring wurl = widen(http_url);
  URL_COMPONENTS uc{}; uc.dwStructSize = sizeof uc;
  wchar_t hostname[256]{}, path[2048]{};
  uc.lpszHostName = hostname; uc.dwHostNameLength = 256; uc.lpszUrlPath = path; uc.dwUrlPathLength = 2048;
  if (!WinHttpCrackUrl(wurl.c_str(), 0, 0, &uc)) { *why = "bad matchmaking URL"; return nullptr; }
#if defined(WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY)
  c.session = WinHttpOpen(USER_AGENT, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
#endif
  if (!c.session) c.session = WinHttpOpen(USER_AGENT, WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
  if (!c.session) { *why = "cannot open a WinHTTP session (error " + std::to_string(GetLastError()) + ")"; return nullptr; }
  // Receives on the open socket are bounded by the liveness check, which closes the socket; this
  // timeout only keeps a dead connection from blocking past it.
  WinHttpSetTimeouts(c.session, CONNECT_TIMEOUT_MS, CONNECT_TIMEOUT_MS, HANDSHAKE_TIMEOUT_MS, HANDSHAKE_TIMEOUT_MS * 3);
#ifdef WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3
  DWORD protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 | WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3;
#else
  DWORD protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
#endif
  if (!WinHttpSetOption(c.session, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof protocols)) {
    protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
    WinHttpSetOption(c.session, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof protocols);
  }
  c.connect = WinHttpConnect(c.session, hostname, uc.nPort, 0);
  if (!c.connect) { *why = "cannot reach the matchmaking server (error " + std::to_string(GetLastError()) + ")"; return nullptr; }
  HINTERNET req = WinHttpOpenRequest(c.connect, L"GET", path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                     uc.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0);
  if (!req) { *why = "cannot open the request (error " + std::to_string(GetLastError()) + ")"; return nullptr; }
  HINTERNET socket = nullptr;
  if (WinHttpSetOption(req, WINHTTP_OPTION_UPGRADE_TO_WEB_SOCKET, nullptr, 0) &&
      WinHttpSendRequest(req, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
      WinHttpReceiveResponse(req, nullptr)) {
    DWORD code = 0, size = sizeof code;
    WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &code, &size, WINHTTP_NO_HEADER_INDEX);
    if (code == 101) socket = WinHttpWebSocketCompleteUpgrade(req, 0);
    if (!socket) *why = code == 101 ? "the WebSocket upgrade failed (error " + std::to_string(GetLastError()) + ")"
                                    : "the matchmaking server answered " + std::to_string(code);
  } else {
    *why = "connecting failed (error " + std::to_string(GetLastError()) + ")";
  }
  WinHttpCloseHandle(req);
  return socket;
}

enum class Ended { Done, Lost, JoinTimeout };

struct Worker {
  std::shared_ptr<Session::Shared> sh;
  bool has_ticket = false;
  std::string ticket_id, token;
  bool has_resume_deadline = false;
  Clock::time_point resume_deadline;
  std::atomic<bool> acknowledged{false};
  std::atomic<int64_t> last_frame_ms{0};

  static int64_t now_ms() { return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count(); }

  bool give_up(int failures) {
    const bool done = has_resume_deadline ? Clock::now() >= resume_deadline : failures >= CONNECT_ATTEMPTS;
    if (done) sh->fail(has_ticket ? "Lost connection to the mm server" : "Failed to connect to mm server");
    return done;
  }

  // One server message; returns the end of the connection, if this is it.
  std::optional<Ended> handle(const std::string& text) {
    json m = json::parse(text, nullptr, false);
    if (m.is_discarded() || !m.is_object() || !m.count("type") || !m["type"].is_string()) {
      host::log("slippi: matchmaking: ignoring a malformed message");
      return std::nullopt;
    }
    const std::string type = m["type"].get<std::string>();
    auto str = [&](const char* k) { return m.count(k) && m[k].is_string() ? m[k].get<std::string>() : std::string(); };
    if (type == "joined") {
      if (m.count("ticketId") && m.count("token")) {
        ticket_id = str("ticketId"); token = str("token"); has_ticket = true;
        acknowledged = true;
        has_resume_deadline = false;   // taken back: the next drop gets a full resume window
        if (sh->state.load() != Session::QUEUED) host::log("slippi: matchmaking: in the queue");
        sh->state.store(Session::QUEUED);
      }
      return std::nullopt;
    }
    if (type == "status") return std::nullopt;
    if (type == "match") {
      host::log("slippi: matchmaking: match found (%s, host %d)", str("matchId").c_str(), m.value("isHost", false) ? 1 : 0);
      { std::lock_guard<std::mutex> lk(sh->mutex); sh->result = text; }
      sh->state.store(Session::MATCHED);
      return Ended::Done;
    }
    if (type == "error") {
      const std::string latest = str("latestVersion");
      if (!latest.empty()) { std::lock_guard<std::mutex> lk(sh->mutex); sh->latest_version = latest; }
      const std::string e = str("error");
      sh->fail(e.empty() ? "Received an error from the mm server" : e);
      return Ended::Done;
    }
    return std::nullopt;
  }

  // Runs one connection until the session ends or the connection drops. A watchdog thread sends
  // cancel and pings and closes the socket on a timeout; closing it ends the blocking receive here.
  Ended serve() {
    acknowledged = false;
    last_frame_ms = now_ms();
    const int64_t opened = now_ms();
    std::atomic<bool> stop{false}, join_timed_out{false}, cancelled_here{false};
    std::thread watchdog([&] {
      bool pinged = false;
      while (!stop.load()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        if (sh->cancelled.load()) {
          sh->send(R"({"type":"cancel"})");
          cancelled_here = true;
          sh->close_socket();
          return;
        }
        const int64_t now = now_ms();
        if (!acknowledged.load() && now - opened >= std::chrono::duration_cast<std::chrono::milliseconds>(JOIN_TIMEOUT).count()) {
          host::log("slippi: matchmaking: the server did not acknowledge the connection in time");
          join_timed_out = true;
          sh->close_socket();
          return;
        }
        const int64_t idle = now - last_frame_ms.load();
        if (idle >= std::chrono::duration_cast<std::chrono::milliseconds>(LIVENESS_TIMEOUT).count()) {
          host::log("slippi: matchmaking: nothing from the server for %lld ms, connection lost", (long long)idle);
          sh->close_socket();
          return;
        }
        if (idle < std::chrono::duration_cast<std::chrono::milliseconds>(PING_AFTER).count()) pinged = false;
        else if (!pinged) { pinged = true; sh->send(R"({"type":"ping"})"); }
      }
    });
    std::optional<Ended> ended;
    std::string message;
    std::vector<char> buf(16 * 1024);
    while (!ended) {
      HINTERNET s;
      { std::lock_guard<std::mutex> lk(sh->mutex); s = sh->socket; }
      if (!s) { ended = Ended::Lost; break; }
      DWORD got = 0;
      WINHTTP_WEB_SOCKET_BUFFER_TYPE type{};
      const DWORD err = WinHttpWebSocketReceive(s, buf.data(), (DWORD)buf.size(), &got, &type);
      if (err != NO_ERROR) { ended = Ended::Lost; break; }
      last_frame_ms = now_ms();
      if (type == WINHTTP_WEB_SOCKET_CLOSE_BUFFER_TYPE) { host::log("slippi: matchmaking: the server closed the connection"); ended = Ended::Lost; break; }
      if (type == WINHTTP_WEB_SOCKET_UTF8_FRAGMENT_BUFFER_TYPE || type == WINHTTP_WEB_SOCKET_BINARY_FRAGMENT_BUFFER_TYPE) {
        message.append(buf.data(), got);
        if (message.size() > 1024 * 1024) { ended = Ended::Lost; break; }
        continue;
      }
      message.append(buf.data(), got);
      if (type == WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE) ended = handle(message);
      message.clear();
    }
    stop = true;
    watchdog.join();
    sh->close_socket();
    if (cancelled_here.load() || sh->cancelled.load()) {
      if (sh->state.load() != Session::MATCHED && sh->state.load() != Session::FAILED) sh->state.store(Session::IDLE);
      return Ended::Done;
    }
    if (*ended == Ended::Lost && join_timed_out.load()) return has_ticket ? Ended::Lost : Ended::JoinTimeout;
    return *ended;
  }

  void run() {
    int failures = 0;
    for (;;) {
      if (sh->cancelled.load()) { sh->state.store(Session::IDLE); return; }
      Connection c;
      std::string why;
      HINTERNET socket = open_socket(sh->url, c, &why);
      if (sh->cancelled.load()) {
        if (socket) WinHttpCloseHandle(socket);
        close_connection(c);
        sh->state.store(Session::IDLE);
        return;
      }
      if (!socket) {
        close_connection(c);
        host::log("slippi: matchmaking: %s", why.c_str());
        if (give_up(++failures) || sh->sleep_unless_cancelled(RETRY_DELAY)) return;
        continue;
      }
      { std::lock_guard<std::mutex> lk(sh->mutex); sh->socket = socket; }
      const std::string first = has_ticket ? json{{"type", "resume"}, {"ticketId", ticket_id}, {"token", token}}.dump() : sh->join_json;
      if (!sh->send(first)) {
        host::log("slippi: matchmaking: sending the first message failed");
        sh->close_socket();
        close_connection(c);
        if (give_up(++failures) || sh->sleep_unless_cancelled(RETRY_DELAY)) return;
        continue;
      }
      failures = 0;
      const Ended ended = serve();
      close_connection(c);
      if (ended == Ended::Done) return;
      if (ended == Ended::JoinTimeout) { sh->fail("Failed to join mm queue"); return; }
      // Lost
      if (!has_ticket) { sh->fail("Lost connection to the mm server"); return; }
      if (!has_resume_deadline) { has_resume_deadline = true; resume_deadline = Clock::now() + RESUME_WINDOW; }
      else if (Clock::now() >= resume_deadline) { sh->fail("Lost connection to the mm server"); return; }
      host::log("slippi: matchmaking: connection lost, resuming the ticket");
      if (sh->sleep_unless_cancelled(RETRY_DELAY)) return;
    }
  }
};
}  // namespace

Session::Session(std::string url, std::string join_json) : shared_(std::make_shared<Shared>()) {
  shared_->url = std::move(url);
  shared_->join_json = std::move(join_json);
  host::log("slippi: matchmaking: connecting to %s", shared_->url.c_str());
  // Never joined: a cancel must not wait on a connect or TLS handshake in progress. The worker
  // touches nothing but its shared state once cancelled.
  std::thread([sh = shared_] {
    Worker w;
    w.sh = sh;
    try { w.run(); } catch (...) { sh->fail("Matchmaking failed on an unexpected error"); }
  }).detach();
}
Session::~Session() { cancel(); }
void Session::cancel() { shared_->cancelled.store(true); }
Session::State Session::state() const { return (State)shared_->state.load(); }
std::string Session::take_result_json() { std::lock_guard<std::mutex> lk(shared_->mutex); std::string r; r.swap(shared_->result); return r; }
std::string Session::error_message() const { std::lock_guard<std::mutex> lk(shared_->mutex); return shared_->error; }
std::string Session::latest_version() const { std::lock_guard<std::mutex> lk(shared_->mutex); return shared_->latest_version; }

}  // namespace slippi::mmws
