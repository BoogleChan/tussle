// SPDX-License-Identifier: GPL-2.0-or-later
#include "yg_http.h"
#include <cctype>
#include <mutex>
#ifdef _WIN32
#include <windows.h>
#include <winhttp.h>
#endif

namespace online::yg::http {
namespace {
std::mutex g_mx;
Transport g_transport;
constexpr size_t kMaxBody = 4u << 20;   // a site answer is small; anything larger is refused

#ifdef _WIN32
std::wstring wide(const std::string& s) {
  if (s.empty()) return {};
  const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
  std::wstring w(n, L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n);
  return w;
}

Reply winhttp(const std::string& method, const std::string& url, const std::vector<std::string>& headers,
              const std::string& body, int timeout_ms, size_t most = kMaxBody) {
  Reply r;
  URL_COMPONENTSW c{};
  c.dwStructSize = sizeof c;
  c.dwHostNameLength = c.dwUrlPathLength = c.dwExtraInfoLength = (DWORD)-1;
  const std::wstring w = wide(url);
  if (!WinHttpCrackUrl(w.c_str(), 0, 0, &c)) { r.error = "bad address"; return r; }
  const bool secure = c.nScheme == INTERNET_SCHEME_HTTPS;
  const std::wstring host(c.lpszHostName, c.dwHostNameLength);
  if (!secure && host != L"127.0.0.1" && host != L"localhost") { r.error = "not a secure address"; return r; }
  const std::wstring path = std::wstring(c.lpszUrlPath, c.dwUrlPathLength) +
                            std::wstring(c.lpszExtraInfo ? c.lpszExtraInfo : L"", c.dwExtraInfoLength);
  HINTERNET session = WinHttpOpen(L"slippi-crt-recomp", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                                  WINHTTP_NO_PROXY_BYPASS, 0);
  if (!session) { r.error = "networking is unavailable"; return r; }
  HINTERNET conn = WinHttpConnect(session, host.c_str(), c.nPort, 0);
  HINTERNET req = conn ? WinHttpOpenRequest(conn, wide(method).c_str(), path.c_str(), nullptr, WINHTTP_NO_REFERER,
                                            WINHTTP_DEFAULT_ACCEPT_TYPES, secure ? WINHTTP_FLAG_SECURE : 0)
                       : nullptr;
  bool ok = false;
  if (req) {
    WinHttpSetTimeouts(req, timeout_ms, timeout_ms, timeout_ms, timeout_ms);
    std::string h;
    for (const auto& line : headers) h += line + "\r\n";
    const std::wstring wh = wide(h);
    ok = WinHttpSendRequest(req, wh.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : wh.c_str(), wh.empty() ? 0 : (DWORD)-1,
                            (LPVOID)(body.empty() ? nullptr : body.data()), (DWORD)body.size(), (DWORD)body.size(), 0) &&
         WinHttpReceiveResponse(req, nullptr);
    if (ok) {
      DWORD status = 0, size = sizeof status;
      WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                          &status, &size, WINHTTP_NO_HEADER_INDEX);
      r.status = (int)status;
      char buf[8192];
      DWORD got = 0;
      while (WinHttpReadData(req, buf, sizeof buf, &got) && got) {
        r.body.append(buf, got);
        if (r.body.size() > most) { ok = false; r.status = 0; r.body.clear(); r.error = "answer too large"; break; }
      }
    } else {
      r.error = "no answer (error " + std::to_string(GetLastError()) + ")";
    }
    WinHttpCloseHandle(req);
  } else {
    r.error = "could not connect";
  }
  if (conn) WinHttpCloseHandle(conn);
  WinHttpCloseHandle(session);
  return r;
}
#endif
}  // namespace

Reply request(const std::string& method, const std::string& url, const std::vector<std::string>& headers,
              const std::string& body, int timeout_ms) {
  Transport t;
  { std::lock_guard<std::mutex> lock(g_mx); t = g_transport; }
  if (t) return t(method, url, headers, body);
#ifdef _WIN32
  return winhttp(method, url, headers, body, timeout_ms);
#else
  (void)method; (void)url; (void)headers; (void)body; (void)timeout_ms;
  Reply r;
  r.error = "no HTTPS client in this build";
  return r;
#endif
}

Reply fetch_file(const std::string& url, const std::vector<std::string>& headers, size_t most, int timeout_ms) {
  Transport t;
  { std::lock_guard<std::mutex> lock(g_mx); t = g_transport; }
  if (t) return t("GET", url, headers, std::string());
#ifdef _WIN32
  return winhttp("GET", url, headers, std::string(), timeout_ms, most);
#else
  (void)url; (void)headers; (void)most; (void)timeout_ms;
  Reply r;
  r.error = "no HTTPS client in this build";
  return r;
#endif
}

void set_transport_for_tests(Transport t) {
  std::lock_guard<std::mutex> lock(g_mx);
  g_transport = std::move(t);
}

std::string form_part(const std::string& v) {
  static const char* hexd = "0123456789ABCDEF";
  std::string o;
  for (unsigned char c : v) {
    if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') o += (char)c;
    else { o += '%'; o += hexd[c >> 4]; o += hexd[c & 15]; }
  }
  return o;
}

}  // namespace online::yg::http
