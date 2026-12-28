// The lobby, module lobby_yg (see lobby_yg.h).
// SPDX-License-Identifier: GPL-2.0-or-later
#include "lobby_yg.h"

#include <chrono>
#include <random>
#include "sha256.h"
#include "yg_env.h"
#include "yg_log.h"
#include "yg_ticket.h"

namespace online::lobby::yg {
namespace {
void yg_left_log(const std::string& how, const std::string& id) {
  online::yg::log::line("lobby: %s left the lobby's room (%s)", id.c_str(), how.c_str());
}
const char kAlphabet[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";   // 32: no 0/O, 1/I
constexpr size_t kCodeLength = 6;
std::string str(const json& j, const char* k) { return j.is_object() && j.count(k) && j[k].is_string() ? j[k].get<std::string>() : std::string(); }
}  // namespace

std::string new_code() {
  std::random_device rd;
  std::string out;
  for (size_t i = 0; i < kCodeLength; ++i) out += kAlphabet[rd() % 32];
  return out;
}

std::string player_code(const std::string& account_id) {
  if (account_id.empty()) return {};
  const std::string text = "crt lobby:" + account_id;   // never change: it would change everyone's code
  const Sha256::Digest d = Sha256::of(text.data(), text.size());
  std::string out;
  for (size_t i = 0; i < kCodeLength; ++i) out += kAlphabet[d[i] % 32];
  return out;
}

std::string typed_code(const std::string& text) {
  std::string out;
  for (unsigned char c : text) {
    if (c == ' ' || c == '-' || c == '\t') continue;
    if (c >= 'a' && c <= 'z') c = (unsigned char)(c - 'a' + 'A');
    bool ok = false;
    for (const char* a = kAlphabet; *a; ++a) if (*a == (char)c) ok = true;
    if (!ok) return {};
    out += (char)c;
  }
  return out.size() == kCodeLength ? out : std::string();
}

std::string room_code(const std::string& lobby_code) {
  std::string out = "crtlb";
  for (char c : lobby_code) out += (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
  return out;
}

RoomTransport::RoomTransport(std::unique_ptr<online::yg::rooms::Room> room) : room_(std::move(room)) {
  for (const auto& s : room_->seats()) seen_.insert(s.connection);
}

RoomTransport::~RoomTransport() {
  if (room_ && !room_->closed()) room_->leave();
}

std::vector<std::string> RoomTransport::gone(const std::set<std::string>& before, const std::set<std::string>& now) {
  std::vector<std::string> out;
  for (const std::string& c : before) if (!now.count(c)) out.push_back(c);
  return out;
}

std::string RoomTransport::left_id(const json& frame) {
  if (frame.is_object() && frame.count("player") && frame["player"].is_object()) {
    const std::string id = str(frame["player"], "id");
    if (!id.empty()) return id;
  }
  return str(frame, "id");
}

bool RoomTransport::present(const json& frame, std::set<std::string>* out) {
  if (!frame.is_object() || !frame.count("players") || !frame["players"].is_array()) return false;
  std::set<std::string> now;
  for (const json& p : frame["players"]) {
    if (!p.is_object()) continue;
    const auto away = p.find("away");
    if (away != p.end() && away->is_boolean() && away->get<bool>()) continue;
    const std::string id = str(p, "id");
    if (!id.empty()) now.insert(id);
  }
  *out = std::move(now);
  return true;
}

// One frame from the room. A player who leaves or whose game drops (closed, crashed, lost the network)
// is named by a "leave"/"away" frame; the player list that follows marks them away. Either one tells
// the lobby, once. The seat list is not used for this: YouGame keeps a dropped player's seat in it.
void RoomTransport::read(const json& frame) {
  const std::string t = str(frame, "t");
  if (t == "leave" || t == "away") {
    const std::string id = left_id(frame);
    if (!id.empty() && id != room_->me() && seen_.erase(id)) {
      yg_left_log(t, id);
      events_.push_back({Event::Left, id, json()});
    }
  }
  std::set<std::string> now;
  if (present(frame, &now)) {
    for (const std::string& id : gone(seen_, now))
      if (id != room_->me()) {
        yg_left_log("players", id);
        events_.push_back({Event::Left, id, json()});
      }
    seen_ = std::move(now);
  }
}

bool RoomTransport::poll(Event& out) {
  if (events_.empty()) {
    room_->pump_raw(0, [&](const json& frame) { read(frame); });
    online::yg::rooms::Message m;
    while (room_->take(m)) events_.push_back({Event::Message, m.from, m.d});
  }
  if (events_.empty()) return false;
  out = std::move(events_.front());
  events_.pop_front();
  return true;
}

Opened open_room(const std::string& lobby_code, int players, const std::atomic<bool>* cancel) {
  Opened o;
  online::yg::ticket::Search s;
  s.mode = online::yg::compat::Mode::Unranked;   // with a room: a private room, not the queue
  s.static_engine = false;                       // the lobby is the Native engine's
  s.tag = online::yg::env::kOwnTag;
  s.room = room_code(lobby_code);
  s.players = players;
  const online::yg::ticket::Ticket t = online::yg::ticket::request(s);
  if (!t.ok) {
    online::yg::log::line("lobby: ticket refused (%s)", t.code.empty() ? "no code" : t.code.c_str());
    o.error = t.error.empty() ? "YouGame refused the lobby's room" : t.error;
    return o;
  }
  auto room = std::make_unique<online::yg::rooms::Room>();
  if (!room->open(t, &o.error)) return o;
  // The welcome names this connection; the lobby can't start without it.
  const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(10);
  while (room->me().empty()) {
    if (cancel && *cancel) { room->leave(); o.error = "Cancelled"; return o; }
    if (!room->pump(200)) { o.error = room->error().empty() ? "Lost the connection to the lobby's room" : room->error(); return o; }
    if (!room->error().empty()) { o.error = room->error(); room->leave(); return o; }
    if (std::chrono::steady_clock::now() >= until) { o.error = "The lobby's room didn't answer"; room->leave(); return o; }
  }
  online::yg::log::line("lobby: in the lobby's room with %d seat(s)", (int)room->seats().size());
  for (const auto& seat : room->seats()) if (seat.connection != room->me()) o.others = true;
  o.transport = std::make_unique<RoomTransport>(std::move(room));
  return o;
}

}  // namespace online::lobby::yg
