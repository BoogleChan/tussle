// The lobby, module lobby_session (see lobby_session.h).
// SPDX-License-Identifier: GPL-2.0-or-later
#include "lobby_session.h"

namespace online::lobby {
namespace {
constexpr uint64_t kHelloRetryMs = 2000;   // a joiner says hello again until the owner's state comes
// How long an owner has to answer before the lobby is made: alone in the room as far as YouGame says, and not (two
// more hellos: a seat may be a dropped player's, or a friend's who is waiting for this lobby too).
constexpr int64_t kAloneMs = 1500, kOthersMs = 5000;
}

std::unique_ptr<Session> Session::create(Transport& t, const std::string& code, const std::string& name, int max_players,
                                         std::function<uint32_t()> random) {
  std::unique_ptr<Session> s(new Session(t, name, random));
  s->authority_ = std::make_unique<Authority>(random);
  s->authority_->create(code, t.me(), name, max_players);
  s->state_ = s->authority_->state();
  s->have_state_ = true;
  s->assembler_.reset();
  s->broadcast_state();   // anyone already in the room learns who owns it
  return s;
}

std::unique_ptr<Session> Session::join(Transport& t, const std::string& name, std::function<uint32_t()> random) {
  std::unique_ptr<Session> s(new Session(t, name, random));
  s->hello_due_ = true;   // sent on the first pump (to everyone: only the owner answers)
  return s;
}

std::unique_ptr<Session> Session::join_or_create(Transport& t, const std::string& code, const std::string& name,
                                                 int max_players, std::function<uint32_t()> random, bool others,
                                                 const std::function<int64_t()>& tick, bool* created) {
  *created = false;
  std::unique_ptr<Session> s = join(t, name, random);
  for (int64_t now = 0; now >= 0 && now < (others ? kOthersMs : kAloneMs); now = tick()) {
    s->pump((uint64_t)now + 1);
    if (s->has_state() || !s->error().empty()) return s;
  }
  *created = true;
  return create(t, code, name, max_players, random);
}

void Session::broadcast_state() {
  for (const json& piece : wire::state_pieces(state_)) t_.send("", piece);
}

void Session::send_state_to(const std::string& to) {
  for (const json& piece : wire::state_pieces(state_)) t_.send(to, piece);
}

// The owner's handling of one outcome: the new state to everyone, or the refusal back to the sender.
void Session::own(const Outcome& o, const std::string& from, uint32_t req) {
  if (o.changed) {
    state_ = authority_->state();
    broadcast_state();
  } else if (o.sync && from != t_.me()) {
    send_state_to(from);
  }
  if (!o.refused.empty()) {
    if (from == t_.me()) refusals_.push_back({req, o.refused});
    else t_.send(from, wire::refused(req, o.refused));
  }
}

uint32_t Session::send(const char* op, json fields) {
  const uint32_t req = next_req_++;
  json m = wire::request(op, req);
  for (auto it = fields.begin(); it != fields.end(); ++it) m[it.key()] = it.value();
  if (authority_) own(authority_->apply(t_.me(), m), t_.me(), req);
  else if (have_state_) t_.send(state_.owner, m);
  else refusals_.push_back({req, "not in the lobby yet"});
  return req;
}

bool Session::take_refusal(Refusal& out) {
  if (refusals_.empty()) return false;
  out = refusals_.front();
  refusals_.pop_front();
  return true;
}

void Session::on_message(const std::string& from, const json& d) {
  const std::string op = wire::op_of(d);
  if (op.empty()) return;   // not ours (Slippi's or YouGame's own traffic shares the room)
  if (op == "state") {
    Lobby l;
    std::string why;
    if (!assembler_.add(d, &l, &why)) return;   // incomplete, old, or damaged (why says which; nothing to do)
    // Only the owner the state names may send it: a stale owner's or a stranger's state is ignored.
    if (l.owner != from) return;
    if (authority_) {
      // Two owners at once (a hand-over race): the higher revision wins, ties to the earlier-joined owner.
      const Player* mine = l.player(t_.me());
      const Player* theirs = l.player(from);
      const bool yield = l.rev > state_.rev || (l.rev == state_.rev && theirs && mine && theirs->joined < mine->joined);
      if (!yield) return;
      authority_.reset();
    }
    state_ = std::move(l);
    have_state_ = true;
    hello_due_ = false;
    return;
  }
  if (wire::is_note(op)) {   // a note between games (tell_all), not a request
    if (notes_.size() < 64) notes_.push_back({from, op, d});
    return;
  }
  if (op == "refused") {
    if (!have_state_ || from != state_.owner) return;
    const auto req = d.find("req");
    const auto why = d.find("why");
    if (req == d.end() || !req->is_number_unsigned() || why == d.end() || !why->is_string()) return;
    refusals_.push_back({req->get<uint32_t>(), why->get<std::string>()});
    return;
  }
  // A request: only the owner answers.
  if (!authority_) return;
  const auto req = d.find("req");
  const uint32_t n = req != d.end() && req->is_number_unsigned() ? req->get<uint32_t>() : 0;
  own(authority_->apply(from, d), from, n);
}

void Session::tell_all(const char* op, json fields) { tell("", op, std::move(fields)); }
void Session::tell(const std::string& to, const char* op, json fields) {
  json m = wire::envelope(op);
  for (auto it = fields.begin(); it != fields.end(); ++it) m[it.key()] = it.value();
  t_.send(to, m);
}

bool Session::take_note(Note& out) {
  if (notes_.empty()) return false;
  out = std::move(notes_.front());
  notes_.pop_front();
  return true;
}

void Session::take_over(const std::string& gone) {
  authority_ = std::make_unique<Authority>(random_);
  authority_->adopt(state_, t_.me());
  authority_->remove_player(gone);
  state_ = authority_->state();
  broadcast_state();
}

void Session::on_left(const std::string& id) {
  if (authority_) {
    own(authority_->remove_player(id), id, 0);
    return;
  }
  if (!have_state_ || id != state_.owner) return;
  // The owner went: the earliest-joined player left takes over from the state everyone last had.
  if (next_owner(state_, id) == t_.me()) take_over(id);
  // Otherwise the new owner's state arrives soon, and requests go to it from then on.
}

void Session::pump(uint64_t now_ms) {
  if (!t_.open()) {
    if (error_.empty()) error_ = "Lost the connection to the lobby";
    return;
  }
  if (hello_due_ && !t_.me().empty() && (last_hello_ == 0 || now_ms - last_hello_ >= kHelloRetryMs)) {
    json m = wire::request("hello", next_req_++);
    m["name"] = name_;
    t_.send("", m);
    last_hello_ = now_ms ? now_ms : 1;
  }
  Transport::Event e;
  while (t_.poll(e)) {
    if (e.kind == Transport::Event::Left) on_left(e.from);
    else on_message(e.from, e.d);
  }
  if (authority_ && now_ms - last_second_ >= 1000) {   // a tournament's clocks (nothing for any other lobby)
    last_second_ = now_ms;
    own(authority_->second(), t_.me(), 0);
  }
  // Joined: say hello to the state's owner once more if the state came without us in it (a missed hello).
  if (have_state_ && !authority_ && !state_.player(t_.me()) && now_ms - last_hello_ >= kHelloRetryMs) {
    json m = wire::request("hello", next_req_++);
    m["name"] = name_;
    t_.send(state_.owner, m);
    last_hello_ = now_ms ? now_ms : 1;
  }
}

}  // namespace online::lobby
