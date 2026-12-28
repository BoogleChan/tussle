// YouGame online, module yg_ws: one WebSocket to YouGame's rooms server (WinHTTP), JSON text frames.
// A reader thread queues every message; next() hands them out in order. Behind an interface so tests can
// play a room without the network.
// Reference: melee-unlocked 1.0.96 port/runtime/hle/yougame_link.cpp Socket (open_once, send, next).
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <functional>
#include <memory>
#include <string>
#include <nlohmann/json.hpp>

namespace online::yg::ws {

class Socket {
 public:
  virtual ~Socket() = default;
  // Blocking up to timeout_ms. wss:// and https:// are the same address here. *error: why not.
  virtual bool open(const std::string& url, std::string* error, int timeout_ms) = 0;
  virtual bool send(const nlohmann::json& j) = 0;
  // Up to timeout_ms for the next message. False on a timeout, or once closed and every message was read.
  virtual bool next(nlohmann::json& out, int timeout_ms) = 0;
  virtual void close() = 0;
  virtual bool closed() const = 0;
  virtual int close_code() const = 0;   // 1006 until the server names another
  virtual int http_status() const = 0;  // the status of a refused open (403 ticket, 409 room full...)
};

// A WinHTTP socket (none outside Windows: open() fails).
std::unique_ptr<Socket> make();
// Tests: every make() returns what this makes (an empty function restores WinHTTP).
void set_factory_for_tests(std::function<std::unique_ptr<Socket>()> f);

}  // namespace online::yg::ws
