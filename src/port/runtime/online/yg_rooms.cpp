// SPDX-License-Identifier: GPL-2.0-or-later
#include "yg_rooms.h"
#include <chrono>
#include "yg_http.h"
#include "yg_log.h"

namespace online::yg::rooms {
using json = nlohmann::json;
namespace {
uint64_t now_ms() {
  return (uint64_t)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
std::string str(const json& j, const char* k) { return j.is_object() && j.count(k) && j[k].is_string() ? j[k].get<std::string>() : std::string(); }
int num(const json& j, const char* k, int fallback) { return j.is_object() && j.count(k) && j[k].is_number_integer() ? j[k].get<int>() : fallback; }
}  // namespace

int connection_seat(const json& participants, const std::string& connection) {
  if (!participants.is_array()) return -1;
  for (const auto& p : participants)
    if (str(p, "connectionId") == connection && num(p, "localIndex", 0) == 0) return num(p, "slot", -1);
  return -1;
}

bool Room::open(const ticket::Ticket& t, std::string* error, int timeout_ms) {
  code_ = t.room;
  const std::string url = t.url + (t.room.empty() ? "/match" : "/room/" + http::form_part(t.room)) + "?ticket=" + http::form_part(t.pass);
  socket_ = ws::make();
  if (!socket_->open(url, error, timeout_ms)) {
    log::line("room: open refused (HTTP %d)", socket_->http_status());
    return false;
  }
  last_ping_ = now_ms();
  return true;
}

void Room::read(const json& m) {
  const std::string t = str(m, "t");
  // Every frame's type and the seat count, for the log (no ids, names or addresses). Pings' answers too
  // often to log: only the first.
  {
    const bool seats = m.count("participants") && m["participants"].is_array();
    if (t != "pong" || !logged_pong_) {
      if (t == "pong") logged_pong_ = true;
      std::string keys;
      for (auto it = m.begin(); it != m.end() && keys.size() < 120; ++it) keys += (keys.empty() ? "" : ",") + it.key();
      log::line("room: frame '%s'%s (keys %s)", t.c_str(),
                seats ? (" with " + std::to_string(m["participants"].size()) + " seat(s)").c_str() : "", keys.c_str());
    }
  }
  if (t == "welcome") me_ = str(m, "me");
  const json* src = m.count("matchId") ? &m : (m.count("room") && m["room"].is_object() && m["room"].count("matchId")) ? &m["room"] : nullptr;
  if (src && (*src)["matchId"].is_string()) match_id_ = (*src)["matchId"].get<std::string>().substr(0, 128);
  if (m.count("participants") && m["participants"].is_array()) participants_ = m["participants"];
  if (t == "msg" && m.count("d") && m["d"].is_object()) {
    if (inbox_.size() < 256) inbox_.push_back({str(m, "from"), m["d"]});
  }
  if ((t == "leave" || t == "away") && !me_.empty() && str(m, "id") != me_) ++left_;
  if (t == "error") error_ = str(m, "error").substr(0, 200);
}

bool Room::pump(int timeout_ms) { return pump_raw(timeout_ms, nullptr); }

bool Room::pump_raw(int timeout_ms, const std::function<void(const json&)>& each) {
  if (!socket_) return false;
  if (socket_->closed() && !logged_close_) { logged_close_ = true; log::line("room: closed (code %d)", socket_->close_code()); }
  const uint64_t until = now_ms() + (uint64_t)std::max(0, timeout_ms);
  for (;;) {
    if (now_ms() - last_ping_ >= 5000) { socket_->send({{"t", "ping"}, {"at", now_ms()}}); last_ping_ = now_ms(); }
    const uint64_t now = now_ms();
    json m;
    if (socket_->next(m, now < until ? (int)std::min<uint64_t>(until - now, 250) : 0)) { read(m); if (each) each(m); continue; }
    if (socket_->closed()) return false;
    if (now_ms() >= until) return true;
  }
}

std::vector<Seat> Room::seats() const {
  std::vector<Seat> out;
  for (const auto& p : participants_) {
    if (!p.is_object()) continue;
    out.push_back({str(p, "id"), str(p, "connectionId"), num(p, "slot", -1), num(p, "localIndex", 0)});
  }
  return out;
}

int Room::my_slot() const { return me_.empty() ? -1 : connection_seat(participants_, me_); }

bool Room::seated(int size) const { return participants_.is_array() && (int)participants_.size() == size && my_slot() >= 0; }

bool Room::send_to(const std::string& connection, const json& d) {
  if (!socket_) return false;
  json m = {{"t", "msg"}, {"d", d}};
  if (!connection.empty()) m["to"] = connection;
  return socket_->send(m);
}

bool Room::take(Message& out) {
  if (inbox_.empty()) return false;
  out = std::move(inbox_.front());
  inbox_.pop_front();
  return true;
}

void Room::leave() {
  if (!socket_) return;
  socket_->send({{"t", "leave"}});
  socket_->close();
}

namespace {
// The room from a ticket's own room, until both players are seated.
Joined seat(std::unique_ptr<Room> room, const std::atomic<bool>* cancel, int wait_ms) {
  Joined j;
  log::line("room: in the room, waiting for the other player");
  const uint64_t until = now_ms() + (uint64_t)wait_ms;
  while (!(cancel && *cancel)) {
    if (!room->pump(200)) { j.error = room->error().empty() ? "Lost the connection to the room" : room->error(); return j; }
    if (!room->error().empty()) { j.error = room->error(); room->leave(); return j; }
    if (room->opponents_left()) { j.error = "The other player left"; room->leave(); return j; }
    if (room->seated(2)) {
      j.my_slot = room->my_slot();
      for (const Seat& seat : room->seats())
        if (seat.connection != room->me() && seat.local_index == 0) j.opponent = seat;
      log::line("room: both players seated (I'm slot %d)", j.my_slot);
      j.ok = true;
      j.room = std::move(room);
      return j;
    }
    if (now_ms() >= until) {
      log::line("room: gave up after %d s with %d seat(s) in the room", wait_ms / 1000, (int)room->seats().size());
      j.error = "The other player didn't join"; room->leave(); return j;
    }
  }
  log::line("room: cancelled with %d seat(s) in the room", (int)room->seats().size());
  room->leave();
  j.error = "Cancelled";
  return j;
}
}  // namespace

Joined join(const ticket::Search& s, const std::atomic<bool>* cancel, int wait_ms) {
  Joined j;
  ticket::Ticket t = ticket::request(s);
  if (!t.ok) {
    log::line("search: ticket refused (%s)", t.code.empty() ? "no code" : t.code.c_str());
    j.error = t.code == "unknown_code" ? t.error + " YouGame codes differ from Slippi codes: ask for their YouGame one." : t.error;
    return j;
  }
  if (t.room.empty()) {
    if (s.mode == compat::Mode::Direct) { j.error = "YouGame didn't name a room for this Direct match"; return j; }
    // The queue: YouGame names the room once it has found an opponent.
    Room queue;
    if (!queue.open(t, &j.error)) return j;
    log::line("search: in YouGame's queue");
    std::string room_code, room_pass;
    while (!(cancel && *cancel)) {
      if (!queue.pump_raw(200, [&](const json& m) {
            const std::string kind = str(m, "t");
            if (kind == "matched" && m.count("room") && m["room"].is_string()) {
              room_code = m["room"].get<std::string>();
              room_pass = str(m, "ticket");
            }
          })) {
        j.error = "Lost the connection to YouGame's queue (" + std::to_string(queue.close_code()) + ")";
        return j;
      }
      if (!queue.error().empty()) { j.error = queue.error(); queue.leave(); return j; }
      if (!room_code.empty()) break;
    }
    if (room_code.empty()) { queue.leave(); j.error = "Cancelled"; return j; }
    queue.leave();
    log::line("search: matched; joining the room");
    t.room = room_code;
    if (!room_pass.empty()) t.pass = room_pass;   // a fresh pass for this room, when the queue gave one
  }
  auto room = std::make_unique<Room>();
  if (!room->open(t, &j.error)) return j;
  return seat(std::move(room), cancel, wait_ms);
}

Joined join_direct(const std::string& code, bool static_engine, const std::atomic<bool>* cancel, int wait_ms) {
  ticket::Search s;
  s.mode = compat::Mode::Direct;
  s.static_engine = static_engine;
  s.direct_code = code;
  return join(s, cancel, wait_ms);
}

}  // namespace online::yg::rooms
