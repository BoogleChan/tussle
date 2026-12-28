// The lobby, module lobby_authority: what the lobby's owner does with each request (lobby_wire.h).
//
// The owner's game holds the Lobby and runs every request through Authority::apply. A request either changes
// the state (the revision goes up and the owner sends the new state to everyone) or changes nothing and is
// refused with a reason, sent back to its sender only. Every game can run this code: when the owner leaves,
// the next owner (lobby_state next_owner) carries on from the last state it received.
//
// First scope (the user's order of work, 2026-12-18): vanilla VS mode in rooms. A room behaves like Melee's
// VS mode: ports opened and closed, CPUs, picks, Team Battle, rules, Start, then the stage select (the first
// stage chosen wins, as the design's casual rooms), then the match. Sets, striking and Who plays next came after.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include "lobby_state.h"

namespace online::lobby {

// The 29 VS stages by internal id (the stage select's; 2-32 without 21 and 26), Random Stage Select's
// list when a room sets none.
bool vs_stage(int stage);
inline constexpr int kRandomStage = -1;     // "stage": -1 asks the owner to draw from the room's list

struct Outcome {
  bool changed = false;       // send the new state to everyone
  std::string refused;        // non-empty: send this back to the sender, nothing changed
  bool sync = false;          // send the whole state to the sender
};

class Authority {
 public:
  // random: the source of match seeds (the owner's own; tests pass a fixed one).
  explicit Authority(std::function<uint32_t()> random) : random_(std::move(random)) {}

  // A new lobby held by `owner`.
  void create(const std::string& code, const std::string& owner, const std::string& owner_name, int max_players,
              const std::string& mode = "casual");
  // Taking over a lobby from its last state (the owner left; this game is next_owner).
  void adopt(const Lobby& l, const std::string& me);

  // One request from player `from` (their YouGame connection), as received.
  Outcome apply(const std::string& from, const json& request);
  // Every room on the select whose playing humans are all ready (and nothing else holds the Start) goes to the stage
  // select. Run after every change (apply, remove_player), so the last ready, or a blocker going, moves the room.
  void advance_ready_rooms();
  // The transport saw `id` go (left the YouGame room, or the connection dropped).
  Outcome remove_player(const std::string& id);
  // Once a second: a tournament's time to show up, and its Phillips' matches decided at once (lobby_tour.cpp).
  Outcome second();

  const Lobby& state() const { return lobby_; }

 private:
  Outcome refuse(const std::string& why) { Outcome o; o.refused = why; return o; }
  Outcome changed() { ++lobby_.rev; Outcome o; o.changed = true; return o; }
  Outcome request(const std::string& from, const json& request);   // apply's work
  void leave_room(Player& p);
  // Groups and guests (docs/lobby-design-2026-12-18.md, "Groups, guests and profiles").
  void seat_player(Room& r, int port, const std::string& id);   // a human on a port: their card's character, their group's team
  void leave_group(const std::string& id);                      // out of their group, with their guests
  void forget(const std::string& id);                           // a player gone: their invites, joins and groups
  Outcome begin_group_join(const std::string& from, int room_id, int first_port, const std::vector<std::string>* waiting = nullptr);
  bool finish_group_joins();                                    // every group whose members all picked goes in
  Outcome as_guest(const std::string& from, const json& request);
  void end_match_if_all_back(Room& r);
  void close_empty_room(int room_id);
  bool may_edit(const Room& r, const std::string& from) const;
  int draw(uint32_t* state, int n);
  void begin_strike(Room& r);              // at Start: the sides, the list, who strikes first
  void freeze_match(Room& r, int stage);   // the match everyone starts (stage: kRandomStage draws one)
  // Sets (Room Rules' Set row): the two players a set is between, once two are ready; who of them strikes first.
  void begin_stage(Room& r);   // the room's stage select by its Stage Selection
  bool begin_set(Room& r, const std::vector<std::string> sides[2], const int team[2]);
  std::string set_blocker(const Room& r, const SetPlay& p) const;
  std::string set_names(const SetPlay& p, int side) const;   // "Ann", or a team's "Ann & Cid"
  void score_set(Room& r, int winner_seat);
  // Who plays next (Room Rules): the room's line (lobby_state Room::line).
  // A match, a set or Ironman's run ended: who leaves. played: its seats (none given: the frozen match's).
  void end_round(Room& r, const std::vector<std::string>& winners, bool decided, const std::vector<Seat>* played = nullptr);
  void rotate(Room& r);                                      // the match is over: those give up their ports to the line
  void give_port(Room& r, int port, std::string id);         // `id`, from the line, onto `port`, on its player's team
  std::vector<std::string> next_team(Room& r, size_t n);     // who goes onto n ports of one team: a group together
  void fill_from_line(Room& r);                              // a free port goes to the next in line
  void settle_lines();                                       // every room, after every change
  void enter_asked(Player& p, int room, int port);           // a yes to an event: on the port kept for them, their guests too
  void settle_asked();                                       // askings whose port was taken, or whose player came or went

  // Ironman's run (lobby_iron.cpp).
  void iron_fill(IronRow& w);
  void iron_deal(Room& r);
  void iron_settle(Room& r);
  void iron_picking(Room& r);
  struct Kept { int stocks = 0, percent = 0; };   // a port at its match's end; no stocks: it was out
  void iron_result(Room& r, const std::vector<int>& winners, const std::vector<int>& last, const std::vector<Kept>& kept);
  bool iron_check(Room& r, int how);
  void iron_over(Room& r, unsigned win, int how);
  Outcome iron_forfeit(Room& r, const std::string& from);
  Outcome iron_line(Room& r, const std::string& from, const json& m);   // a player's picks

  // A tournament (lobby_tour.cpp).
  Outcome tour_request(const std::string& op, const std::string& from, const json& m);
  std::shared_ptr<const tour::Bracket> bracket();
  bool tour_report(int match, int side, int g0, int g1, bool drawn);
  void tour_list();                                          // before it starts: who is on the list
  void tour_settle();                                        // after every change: calls, rooms, who goes in and out
  bool tour_there(const Room& r, int side) const;            // the match's player of that side is in its room
  void tour_enter(Room& r, int side);
  void tour_leave_rooms(bool all);                           // out of the rooms that are done, once nobody plays there
  void tour_room(Room& r);                                   // a match's room on the select: its next game
  void tour_strikes(Room& r);                                // Phillip's part of the striking
  void tour_game(Room& r, int side);                         // that side won a game
  void take_step(Room& r, const SetStep& step, std::vector<int> picked);   // a set's step, checked already
  void settle();

  Lobby lobby_;
  std::shared_ptr<const tour::Bracket> bracket_;
  std::function<uint32_t()> random_;
  uint32_t matches_ = 0;
};

}  // namespace online::lobby
