// Slippi 3.7.0 matchmaking: the WebSocket session with wss://matchmaking.slippi.gg/v1/queue, and the
// STUN lookup that finds the netplay socket's public address. Port of slippi-rust-extensions'
// matchmaking crate (client.rs, protocol.rs, stun.rs), over WinHTTP.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <memory>
#include <string>

namespace slippi::mmws {

// ---------------------------------------------------------------- STUN (RFC 5389, binding only)
constexpr size_t STUN_REQUEST_LEN = 20;
struct StunAddress { bool answered = false; uint32_t ip = 0; uint16_t port = 0; };   // ip in host order
void stun_build_request(uint8_t out[STUN_REQUEST_LEN]);
// The mapped address of a binding success response to `request`, XOR-MAPPED-ADDRESS first.
bool stun_parse_response(const uint8_t request[STUN_REQUEST_LEN], const uint8_t* response, size_t len, StunAddress& out);
// "cone" when two servers saw the same public address, "symmetric" when they did not, else "unknown".
const char* classify_nat(const StunAddress& first, const StunAddress& second);
std::string ip_string(uint32_t ip);

// ---------------------------------------------------------------- the service
// SLIPPI_MM_URL overrides; a version containing "dev" uses the dev service, as Slippi does.
std::string service_url(const std::string& app_version);

// One search. Starts its worker at once; destroying it leaves the queue (sends cancel when connected)
// without waiting on the network.
class Session {
 public:
  enum State : int { IDLE = 0, CONNECTING = 1, QUEUED = 2, MATCHED = 3, FAILED = 4 };
  Session(std::string url, std::string join_json);
  ~Session();
  Session(const Session&) = delete;
  Session& operator=(const Session&) = delete;
  State state() const;
  std::string take_result_json();       // the match message as the service sent it, once
  std::string error_message() const;
  std::string latest_version() const;   // from an error that named a newer Slippi, or empty
  void cancel();
  struct Shared;
 private:
  std::shared_ptr<Shared> shared_;
};

}  // namespace slippi::mmws
