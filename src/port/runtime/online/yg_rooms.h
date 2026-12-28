// YouGame online, module yg_rooms: one room on YouGame's rooms server, and the Direct join.
//
// A ticket (yg_ticket) names the server (url), a pass for it (5 minutes) and, for Direct and private rooms,
// the room's code. The room is a WebSocket of JSON frames:
//   open   <url>/room/<code>?ticket=<pass>      (a matchmaking queue is <url>/match?ticket=<pass>: Unranked, later)
//   in     {"t":"welcome","me":<my connection id>,"participants":[...],"matchId"?}
//          any frame with "participants": the seats now. A seat: {id, connectionId, slot, localIndex, links?}
//          {"t":"msg","from":<connection>,"d":{...}}   another seat's message to us
//          {"t":"leave"|"away","id":<connection>}     a seat went
//          {"t":"error","error":...}
//   out    {"t":"msg","to":<connection>,"d":{...}}     to one seat ({"t":"msg","d":...} to all)
//          {"t":"ping","at":<ms>}                       every 5 s while waiting
//          {"t":"leave"}
// Slot n plays Slippi's player n (controller port n + 1), whatever order the seats are listed in.
// Reference: melee-unlocked 1.0.96 port/runtime/hle/yougame_link.cpp search (open_session, the seat wait),
// yougame_room.h (connection_seat, leave_id), yougame_transport.h (candidate).
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <atomic>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include <nlohmann/json.hpp>
#include "yg_ticket.h"
#include "yg_ws.h"

namespace online::yg::rooms {

struct Seat {
  std::string id, connection;
  int slot = -1, local_index = 0;
};
struct Message { std::string from; nlohmann::json d; };

class Room {
 public:
  // Opens the ticket's room (or its queue when it names none). *error: why not.
  bool open(const ticket::Ticket& t, std::string* error, int timeout_ms = 10000);
  // Reads frames for up to timeout_ms and keeps the room's state; pings while it runs. False once closed.
  bool pump(int timeout_ms);
  bool pump_raw(int timeout_ms, const std::function<void(const nlohmann::json&)>& each);   // and each frame to `each`
  const std::string& me() const { return me_; }
  const std::string& code() const { return code_; }
  const std::string& match_id() const { return match_id_; }
  std::vector<Seat> seats() const;
  int my_slot() const;                    // -1 until the room seats this connection
  bool seated(int size) const;            // every seat filled and this connection among them
  int opponents_left() const { return left_; }
  std::string error() const { return error_; }   // the room's own "error" frame, if any
  bool send_to(const std::string& connection, const nlohmann::json& d);
  bool take(Message& out);                // the oldest seat message not yet taken
  void leave();                           // says leave and closes
  bool closed() const { return !socket_ || socket_->closed(); }
  int close_code() const { return socket_ ? socket_->close_code() : 1006; }

 private:
  void read(const nlohmann::json& m);
  std::unique_ptr<ws::Socket> socket_;
  std::string me_, code_, match_id_, error_;
  nlohmann::json participants_ = nlohmann::json::array();
  std::deque<Message> inbox_;
  uint64_t last_ping_ = 0;
  int left_ = 0;
  bool logged_pong_ = false, logged_close_ = false;
};

// The slot of a connection's first player in a seat list (pure; -1 when absent).
int connection_seat(const nlohmann::json& participants, const std::string& connection);

struct Joined {
  bool ok = false;
  std::string error;
  std::unique_ptr<Room> room;
  int my_slot = -1;
  Seat opponent;
};
// Direct: a ticket for the other player's YouGame connect code, then the room it names, until both players
// are seated (or *cancel, wait_ms, the room closing or the opponent leaving). Blocking.
Joined join_direct(const std::string& code, bool static_engine, const std::atomic<bool>* cancel, int wait_ms = 120000);
// Any search: a ticket for s; a room it names (Direct), or YouGame's queue (Unranked: <url>/match, until
// {"t":"matched","room",ticket?}); then the room until both players are seated. Blocking; wait_ms counts
// from the room (Unranked waits for the queue as long as *cancel allows).
Joined join(const ticket::Search& s, const std::atomic<bool>* cancel, int wait_ms = 120000);

}  // namespace online::yg::rooms
