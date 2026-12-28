// YouGame online, module yg_http: one HTTPS request at a time (WinHTTP). Nothing YouGame-specific here.
// The rest of runtime/online uses this through a replaceable function, so tests can answer for the site.
// Reference: melee-unlocked 1.0.95 port/app/launcher_yougame.cpp http().
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <functional>
#include <string>
#include <vector>

namespace online::yg::http {

struct Reply {
  int status = 0;        // the HTTP status; 0: no answer (no network, a timeout, a refused connection)
  std::string body;
  std::string error;     // why there was no answer, for the log and the player
};

// Blocking: never call it on the window thread. Only https, except to this computer (tests).
Reply request(const std::string& method, const std::string& url, const std::vector<std::string>& headers,
              const std::string& body, int timeout_ms = 15000);

// A GET whose answer may be a file larger than a site's answer (Cosmetics' downloads): up to `most` bytes. Redirects
// are followed. Blocking, as request.
Reply fetch_file(const std::string& url, const std::vector<std::string>& headers, size_t most, int timeout_ms = 60000);

// Tests: replaces the network for every request (an empty function restores it).
using Transport = std::function<Reply(const std::string& method, const std::string& url,
                                      const std::vector<std::string>& headers, const std::string& body)>;
void set_transport_for_tests(Transport t);

// Percent-encoding for form bodies and query strings (RFC 3986 unreserved characters kept).
std::string form_part(const std::string& v);

}  // namespace online::yg::http
