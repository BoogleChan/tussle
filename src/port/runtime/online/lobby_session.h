// The lobby, module lobby_session: one game's part in a lobby, over any transport that carries messages
// between the lobby's games (lobby_yg.h: a YouGame room; tests: an in-memory hub).
//
// Every game runs a Session. The owner's Session holds the Authority (lobby_authority.h): it decides every
// request, its own included, and sends the state to everyone when it changes. The others send requests to
// the owner and keep the last state they received. When the owner's connection goes, each game works out the
// next owner from its last state (lobby_state next_owner); that game adopts the state and carries on, and
// the others send their requests to it from then on.
//
// Not thread-safe: one thread calls pump() and the requests (the lobby screen's).
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <string>
#include "lobby_authority.h"
#include "lobby_wire.h"

namespace online::lobby {

// What carries the lobby's messages. `to` empty: every other game in the lobby.
class Transport {
 public:
  struct Event {
    enum Kind { Message, Left } kind = Message;
    std::string from;     // Message: the sender's id. Left: who went.
    json d;
  };
  virtual ~Transport() = default;
  virtual std::string me() const = 0;            // this game's id (its YouGame connection); empty until known
  virtual bool send(const std::string& to, const json& d) = 0;
  virtual bool poll(Event& out) = 0;             // the next event, false when none is waiting
  virtual bool open() const = 0;                 // false once the transport is gone
};

struct Refusal { uint32_t req = 0; std::string why; };

class Session {
 public:
  // Creating a lobby: this game owns it from the start.
  static std::unique_ptr<Session> create(Transport& t, const std::string& code, const std::string& name, int max_players,
                                         std::function<uint32_t()> random);
  // Joining one: says hello and waits for the owner's state.
  static std::unique_ptr<Session> join(Transport& t, const std::string& name, std::function<uint32_t()> random);

  // Opening a lobby whose code is used again and again (the player's own): it may be up already, held by a friend or
  // by this player's other PC. Asks first, and creates it only when nobody answers, so one code never has two
  // lobbies. others: someone else is in the room (waits longer). tick: waits a moment and gives the time in ms since
  // the start, negative to give up. *created: which it was. Blocking.
  static std::unique_ptr<Session> join_or_create(Transport& t, const std::string& code, const std::string& name,
                                                 int max_players, std::function<uint32_t()> random, bool others,
                                                 const std::function<int64_t()>& tick, bool* created);

  // Reads what has arrived and does the owner's work. now_ms: any steady clock (resends a hello not answered).
  void pump(uint64_t now_ms);

  // A request (lobby_wire.h's list without "req"). Returns its number; a refusal comes back with it.
  uint32_t send(const char* op, json fields = json::object());

  bool has_state() const { return have_state_; }
  const Lobby& state() const { return state_; }
  bool owner() const { return authority_ != nullptr; }
  std::string me() const { return t_.me(); }
  // Revision of the last state seen: a screen redraws when it changes.
  uint64_t rev() const { return have_state_ ? state_.rev : 0; }
  bool take_refusal(Refusal& out);
  // Messages between the lobby's games that are not requests to the owner (the match's addresses,
  // lobby_service.cpp): sent to every other game, and read here in the order they came.
  void tell_all(const char* op, json fields = json::object());
  void tell(const std::string& to, const char* op, json fields = json::object());   // to one game
  struct Note { std::string from; std::string op; json d; };
  bool take_note(Note& out);
  // A reason the session can't go on (the transport closed, a state that can't be read); empty while fine.
  const std::string& error() const { return error_; }

 private:
  Session(Transport& t, std::string name, std::function<uint32_t()> random) : t_(t), name_(std::move(name)), random_(std::move(random)) {}
  void own(const Outcome& o, const std::string& from, uint32_t req);
  void broadcast_state();
  void send_state_to(const std::string& to);
  void on_message(const std::string& from, const json& d);
  void on_left(const std::string& id);
  void take_over(const std::string& gone);

  Transport& t_;
  std::string name_;
  std::function<uint32_t()> random_;
  std::unique_ptr<Authority> authority_;   // set while this game owns the lobby
  Lobby state_;
  bool have_state_ = false;
  wire::Assembler assembler_;
  uint32_t next_req_ = 1;
  std::deque<Refusal> refusals_;
  std::deque<Note> notes_;
  uint64_t last_hello_ = 0, last_second_ = 0;
  bool hello_due_ = false;
  std::string error_;
};

}  // namespace online::lobby
