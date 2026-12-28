// YouGame online: where runtime/online writes its log lines. The program points it at its own log
// (launcher_host.cpp: host::log); until then nothing is written. Never ids, tokens or addresses.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdarg>
#include <cstdio>
#include <functional>
#include <string>

namespace online::yg::log {
inline std::function<void(const std::string&)>& sink() { static std::function<void(const std::string&)> s; return s; }
inline void set(std::function<void(const std::string&)> f) { sink() = std::move(f); }
inline void line(const char* fmt, ...) {
  if (!sink()) return;
  char buf[512];
  va_list ap;
  va_start(ap, fmt);
  std::vsnprintf(buf, sizeof buf, fmt, ap);
  va_end(ap);
  sink()(std::string("yougame: ") + buf);
}
}  // namespace online::yg::log
