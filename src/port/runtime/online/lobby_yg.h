// The lobby, module lobby_yg: a lobby carried by a YouGame room (yg_rooms), for lobby_session.
//
// A lobby has a short code its players type (6 letters and digits, no 0/O or 1/I). Its YouGame room is a
// private room named after the code ("crtlb" + the code in lower case), made by the first ticket that names
// it and joined by the rest; the room key carries our own tag (yg_env kOwnTag), so only our builds meet there.
// Nothing here is Melee Unlocked's lobby protocol: the lobby's messages are YouGame's plain room messages.
//
// For now one lobby is one YouGame room, so its size is the room's (Melee Unlocked's rooms are 2, 4 or 6
// seats; untested beyond). A bigger lobby needs several rooms: docs/lobby-design-2026-12-18.md.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <atomic>
#include <deque>
#include <memory>
#include <set>
#include <string>
#include "lobby_session.h"
#include "yg_rooms.h"

namespace online::lobby::yg {

// A new lobby code, and a typed one cleaned up (upper case, spaces and dashes dropped; empty when it isn't one).
std::string new_code();
// A player's own lobby code, from their YouGame account id: the same on every PC and after a reinstall. Empty for no id.
std::string player_code(const std::string& account_id);
std::string typed_code(const std::string& text);
// The YouGame room of a lobby code.
std::string room_code(const std::string& lobby_code);

class RoomTransport : public Transport {
 public:
  explicit RoomTransport(std::unique_ptr<online::yg::rooms::Room> room);
  ~RoomTransport() override;
  std::string me() const override { return room_->me(); }
  bool send(const std::string& to, const json& d) override { return room_->send_to(to, d); }
  bool poll(Event& out) override;
  bool open() const override { return !room_->closed(); }
  void leave() { room_->leave(); }

  // Pure: the connections that left between two seat lists (for tests).
  static std::vector<std::string> gone(const std::set<std::string>& before, const std::set<std::string>& now);
  // Pure: who a "leave"/"away" frame names (YouGame puts it in "player": {"id": ...}; older frames "id").
  static std::string left_id(const json& frame);
  // Pure: the connections a frame says are here: its "players" list without those marked "away" (the
  // seat list keeps a seat for a player who dropped). False when the frame has no such list.
  static bool present(const json& frame, std::set<std::string>* out);

 private:
  void read(const json& frame);
  std::unique_ptr<online::yg::rooms::Room> room_;
  std::deque<Event> events_;
  std::set<std::string> seen_;   // connections here as of the room's last player list
};

struct Opened {
  std::unique_ptr<RoomTransport> transport;
  std::string error;
  bool others = false;   // someone else has a seat in the room already
};
// Asks YouGame for the lobby's room and opens it (blocking, a few seconds). players: the room's seats.
Opened open_room(const std::string& lobby_code, int players, const std::atomic<bool>* cancel);

}  // namespace online::lobby::yg
