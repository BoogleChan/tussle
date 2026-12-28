// SPDX-License-Identifier: GPL-2.0-or-later
#include "yg_ws.h"
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#ifdef _WIN32
#include <windows.h>
#include <winhttp.h>
#endif

namespace online::yg::ws {
using json = nlohmann::json;
namespace {
std::mutex g_factory_mx;
std::function<std::unique_ptr<Socket>()> g_factory;

#ifdef _WIN32
std::wstring wide(const std::string& s) {
  if (s.empty()) return {};
  const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
  std::wstring w(n, L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n);
  return w;
}

class WinSocket final : public Socket {
 public:
  ~WinSocket() override { close(); }
  bool open(const std::string& url_in, std::string* error, int timeout_ms) override {
    close();
    std::string url = url_in;
    if (url.rfind("wss://", 0) == 0) url.replace(0, 6, "https://");
    else if (url.rfind("ws://", 0) == 0) url.replace(0, 5, "http://");
    URL_COMPONENTSW c{};
    c.dwStructSize = sizeof c;
    c.dwHostNameLength = c.dwUrlPathLength = c.dwExtraInfoLength = (DWORD)-1;
    const std::wstring w = wide(url);
    if (!WinHttpCrackUrl(w.c_str(), 0, 0, &c)) { *error = "YouGame's rooms address is invalid"; return false; }
    const bool secure = c.nScheme == INTERNET_SCHEME_HTTPS;
    const std::wstring host(c.lpszHostName, c.dwHostNameLength);
    if (!secure && host != L"127.0.0.1" && host != L"localhost") { *error = "YouGame's rooms address is not secure"; return false; }
    const std::wstring path = std::wstring(c.lpszUrlPath, c.dwUrlPathLength) +
                              std::wstring(c.lpszExtraInfo ? c.lpszExtraInfo : L"", c.dwExtraInfoLength);
    session_ = WinHttpOpen(L"slippi-crt-recomp", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session_) { *error = "Networking is unavailable"; return false; }
    HINTERNET conn = WinHttpConnect(session_, host.c_str(), c.nPort, 0);
    HINTERNET req = conn ? WinHttpOpenRequest(conn, L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER,
                                              WINHTTP_DEFAULT_ACCEPT_TYPES, secure ? WINHTTP_FLAG_SECURE : 0)
                         : nullptr;
    DWORD status = 0, size = sizeof status;
    bool ok = false;
    if (req) {
      WinHttpSetTimeouts(req, timeout_ms, timeout_ms, timeout_ms, timeout_ms);
      ok = WinHttpSetOption(req, WINHTTP_OPTION_UPGRADE_TO_WEB_SOCKET, nullptr, 0) &&
           WinHttpSendRequest(req, WINHTTP_NO_ADDITIONAL_HEADERS, 0, nullptr, 0, 0, 0) &&
           WinHttpReceiveResponse(req, nullptr) &&
           WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                               &status, &size, WINHTTP_NO_HEADER_INDEX) &&
           status == 101;
      if (ok) ws_ = WinHttpWebSocketCompleteUpgrade(req, 0);
      WinHttpCloseHandle(req);
    }
    if (conn) WinHttpCloseHandle(conn);
    http_status_ = (int)status;
    if (!ws_) {
      *error = status == 403 ? "YouGame refused the ticket" : status == 409 ? "The room is full"
             : status ? "YouGame refused the connection (HTTP " + std::to_string(status) + ")" : "Could not connect to YouGame";
      WinHttpCloseHandle(session_); session_ = nullptr;
      return false;
    }
    DWORD forever = 0;
    WinHttpSetOption(ws_, WINHTTP_OPTION_RECEIVE_TIMEOUT, &forever, sizeof forever);
    closed_ = false; close_code_ = 1006;
    reader_ = std::thread([this] { read_loop(); });
    return true;
  }
  bool send(const json& j) override {
    std::lock_guard<std::mutex> lock(send_mx_);
    if (!ws_ || closed_) return false;
    const std::string data = j.dump();
    return WinHttpWebSocketSend(ws_, WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE, (PVOID)data.data(), (DWORD)data.size()) == NO_ERROR;
  }
  bool next(json& out, int timeout_ms) override {
    std::unique_lock<std::mutex> lock(mx_);
    cv_.wait_for(lock, std::chrono::milliseconds(timeout_ms), [this] { return !queue_.empty() || closed_; });
    if (queue_.empty()) return false;
    out = std::move(queue_.front());
    queue_.pop_front();
    return true;
  }
  void close() override {
    HINTERNET ws = nullptr;
    {
      std::lock_guard<std::mutex> lock(send_mx_);
      ws = ws_;
      if (ws && !closed_) WinHttpWebSocketClose(ws, WINHTTP_WEB_SOCKET_SUCCESS_CLOSE_STATUS, nullptr, 0);
    }
    if (reader_.joinable()) reader_.join();
    {
      std::lock_guard<std::mutex> lock(send_mx_);
      if (ws_) { WinHttpCloseHandle(ws_); ws_ = nullptr; }
    }
    if (session_) { WinHttpCloseHandle(session_); session_ = nullptr; }
    closed_ = true;
    cv_.notify_all();
  }
  bool closed() const override { return closed_; }
  int close_code() const override { return close_code_; }
  int http_status() const override { return http_status_; }

 private:
  void read_loop() {
    std::string msg;
    std::vector<char> buf(64 * 1024);
    for (;;) {
      DWORD got = 0;
      WINHTTP_WEB_SOCKET_BUFFER_TYPE type{};
      if (WinHttpWebSocketReceive(ws_, buf.data(), (DWORD)buf.size(), &got, &type) != NO_ERROR) break;
      if (type == WINHTTP_WEB_SOCKET_CLOSE_BUFFER_TYPE) {
        USHORT status = 0; DWORD len = 0; char reason[128];
        if (WinHttpWebSocketQueryCloseStatus(ws_, &status, reason, sizeof reason, &len) == NO_ERROR) close_code_ = status;
        break;
      }
      msg.append(buf.data(), got);
      if (msg.size() > (4u << 20)) break;   // a room frame is small
      if (type == WINHTTP_WEB_SOCKET_UTF8_FRAGMENT_BUFFER_TYPE || type == WINHTTP_WEB_SOCKET_BINARY_FRAGMENT_BUFFER_TYPE) continue;
      if (type == WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE) {
        json j = json::parse(msg, nullptr, false);
        if (j.is_object()) {
          std::lock_guard<std::mutex> lock(mx_);
          if (queue_.size() < 4096) queue_.push_back(std::move(j));
          cv_.notify_all();
        }
      }
      msg.clear();
    }
    closed_ = true;
    cv_.notify_all();
  }
  HINTERNET session_ = nullptr, ws_ = nullptr;
  std::thread reader_;
  std::mutex mx_, send_mx_;
  std::condition_variable cv_;
  std::deque<json> queue_;
  std::atomic<bool> closed_{true};
  std::atomic<int> close_code_{1006};
  int http_status_ = 0;
};
#endif

class NoSocket final : public Socket {
 public:
  bool open(const std::string&, std::string* error, int) override { *error = "No WebSocket client in this build"; return false; }
  bool send(const json&) override { return false; }
  bool next(json&, int) override { return false; }
  void close() override {}
  bool closed() const override { return true; }
  int close_code() const override { return 1006; }
  int http_status() const override { return 0; }
};
}  // namespace

std::unique_ptr<Socket> make() {
  {
    std::lock_guard<std::mutex> lock(g_factory_mx);
    if (g_factory) return g_factory();
  }
#ifdef _WIN32
  return std::make_unique<WinSocket>();
#else
  return std::make_unique<NoSocket>();
#endif
}

void set_factory_for_tests(std::function<std::unique_ptr<Socket>()> f) {
  std::lock_guard<std::mutex> lock(g_factory_mx);
  g_factory = std::move(f);
}

}  // namespace online::yg::ws
