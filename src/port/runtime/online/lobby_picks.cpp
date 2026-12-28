// The lobby, module lobby_picks (see lobby_picks.h).
// SPDX-License-Identifier: GPL-2.0-or-later
#include "lobby_picks.h"
#include <algorithm>

namespace online::lobby::picks {
namespace {

constexpr int kSheik = 19;              // no line has her: she is Zelda's
constexpr uint64_t kAgainMs = 1000;
constexpr uint64_t kTellAgainMs = 2000;   // to teammates, while picking: one who was a state behind took no note of it

const IronRow* row_of(const Room& r, const std::string& who, size_t* port = nullptr) {
  for (size_t i = 0; i < r.iron.rows.size() && i < r.seats.size(); ++i)
    if (r.iron.rows[i].on && r.iron.rows[i].who == who && r.seats[i].kind == SeatKind::Human && r.seats[i].player == who) {
      if (port) *port = i;
      return &r.iron.rows[i];
    }
  return nullptr;
}

bool picks_here(const Room* r) { return r && r->rules.special == Special::Ironman && r->match < 0 && r->rules.iron_pick; }

// The player's teammates' games: none without Team Battle.
std::vector<std::string> mates(const Room& r, size_t port, const std::string& me) {
  std::vector<std::string> out;
  if (!r.rules.teams) return out;
  for (size_t i = 0; i < r.seats.size(); ++i) {
    if (i == port || r.seats[i].kind != SeatKind::Human || r.seats[i].team != r.seats[port].team || r.seats[i].player.empty()) continue;
    const std::string m = machine_of(r.seats[i].player);
    if (m != me && std::find(out.begin(), out.end(), m) == out.end()) out.push_back(m);
  }
  return out;
}

bool mate_of_mine(const Room& r, const std::string& who, const std::string& me) {
  size_t port = 0;
  if (!row_of(r, who, &port) || !r.rules.teams) return false;
  for (size_t i = 0; i < r.seats.size(); ++i)
    if (i != port && r.seats[i].kind == SeatKind::Human && !r.seats[i].player.empty() && machine_of(r.seats[i].player) == me &&
        r.seats[i].team == r.seats[port].team)
      return true;
  return false;
}

}  // namespace

void hide(Iron* n, bool hidden) {
  for (IronRow& w : n->rows) {
    if (n->picking) w.line.clear();
    else if (hidden && (int)w.line.size() > w.at + 1) w.line.resize((size_t)w.at + 1);
  }
}

void Picks::follow(const Room* room, const std::string& me, bool owner_changed) {
  if (!picks_here(room) || room->id != room_) { mine_.clear(); theirs_.clear(); }
  room_ = room ? room->id : -1;
  picking_ = picks_here(room) && room->iron.picking;
  count_ = room ? room->rules.iron_count : 0;
  if (!picks_here(room)) return;
  const auto gone = [&](const std::pair<const std::string, Line>& e) { return e.second.run != room->iron.serial || !row_of(*room, e.first); };
  for (auto it = mine_.begin(); it != mine_.end();) if (gone(*it)) it = mine_.erase(it); else ++it;
  for (auto it = theirs_.begin(); it != theirs_.end();) if (gone(*it)) it = theirs_.erase(it); else ++it;
  for (size_t i = 0; i < room->iron.rows.size() && i < room->seats.size(); ++i) {
    const Seat& s = room->seats[i];
    if (!room->iron.picking || s.kind != SeatKind::Human || s.player.empty() || machine_of(s.player) != me || !row_of(*room, s.player)) continue;
    if (mine_.count(s.player)) continue;
    Line l;
    l.run = room->iron.serial;
    l.sent = l.version;   // an empty line is nothing to tell
    mine_[s.player] = l;
  }
  if (owner_changed) for (auto& e : mine_) ++e.second.version;   // the new owner never had it
}

bool Picks::act(const std::string& who, int what, int character, const std::function<uint32_t()>& random) {
  const auto it = mine_.find(who);
  if (it == mine_.end()) return false;
  Line& l = it->second;
  const int count = count_;   // as the room had them when it was last followed
  const auto has = [&](int c) { return std::find(l.line.begin(), l.line.end(), c) != l.line.end(); };
  if (!picking_) return false;
  switch (what) {
  case Add:
    if (l.done || (int)l.line.size() >= count || character < 0 || character >= kCharacters || character == kSheik || has(character)) return false;
    l.line.push_back(character);
    break;
  case Undo:
    if (l.done) l.done = false;
    else if (l.line.empty()) return false;
    else l.line.pop_back();
    break;
  case Fill: {
    if (l.done || (int)l.line.size() >= count) return false;
    std::vector<int> left;
    for (int c = 0; c < kCharacters; ++c) if (c != kSheik && !has(c)) left.push_back(c);
    while ((int)l.line.size() < count && !left.empty()) {
      const size_t k = (size_t)(random() % (uint32_t)left.size());
      l.line.push_back(left[k]);
      left.erase(left.begin() + (std::ptrdiff_t)k);
    }
    break;
  }
  case Done:
    if (l.done || (int)l.line.size() != count) return false;
    l.done = true;
    break;
  default: return false;
  }
  ++l.version;
  return true;
}

void Picks::step(const Room* room, const std::string& me, uint64_t now, const Send& send, const Tell& tell) {
  if (!picks_here(room)) return;
  for (auto& e : mine_) {
    Line& l = e.second;
    size_t port = 0;
    const IronRow* w = row_of(*room, e.first, &port);
    if (!w) continue;
    // The owner: how many, and the line once it is confirmed. After the deal only to a new owner (l.sent behind).
    const bool says = !room->iron.picking || (w->picked == (int)l.line.size() && w->done == l.done);
    if (l.sent != l.version || (!says && now - l.at >= kAgainMs)) {
      json f = {{"run", l.run}, {"n", (int)l.line.size()}, {"done", l.done}};
      if (l.done) f["line"] = l.line;
      send(is_guest(e.first) ? e.first : std::string(), f);
      l.sent = l.version;
      l.at = now;
    }
    if (!room->iron.picking) continue;
    const std::vector<std::string> to = mates(*room, port, me);
    for (auto it = l.told.begin(); it != l.told.end();) if (std::find(to.begin(), to.end(), it->first) == to.end()) it = l.told.erase(it); else ++it;
    if (now - l.told_at >= kTellAgainMs) { l.told.clear(); l.told_at = now; }
    for (const std::string& m : to) {
      if (l.told[m] == l.version) continue;
      l.told[m] = l.version;
      tell(m, {{"who", e.first}, {"run", l.run}, {"line", l.line}});
    }
  }
}

void Picks::got(const Room* room, const std::string& me, const std::string& from, const json& d) {
  if (!picks_here(room) || !d.is_object() || !d.count("who") || !d["who"].is_string() || !d.count("run") || !d["run"].is_number_integer() ||
      !d.count("line") || !d["line"].is_array() || (int)d["line"].size() > room->rules.iron_count)
    return;
  const std::string who = d["who"].get<std::string>();
  // Only a player's own game says what they picked. Kept whatever the teams are here now (the state may be a step behind the
  // note); show() asks again.
  if (machine_of(who) != from || machine_of(who) == me || !room->rules.teams || !row_of(*room, who)) return;
  Line l;
  const int64_t run = d["run"].get<int64_t>();
  if (run != room->iron.serial) return;
  l.run = (int)run;
  for (const auto& c : d["line"]) {
    if (!c.is_number_integer() || c.get<int64_t>() < 0 || c.get<int64_t>() >= kCharacters || c.get<int64_t>() == kSheik) return;
    if (std::find(l.line.begin(), l.line.end(), c.get<int>()) != l.line.end()) return;
    l.line.push_back(c.get<int>());
  }
  theirs_[who] = std::move(l);
}

unsigned Picks::show(const Room& room, const std::string& me, Iron* n) const {
  unsigned known = 0;
  if (!picks_here(&room)) return known;
  for (size_t i = 0; i < n->rows.size() && i < room.seats.size(); ++i) {
    IronRow& w = n->rows[i];
    if (!w.on || room.seats[i].kind != SeatKind::Human) continue;
    const Line* l = nullptr;
    const auto a = mine_.find(w.who);
    if (a != mine_.end() && a->second.run == n->serial) l = &a->second;
    else if (const auto b = theirs_.find(w.who); b != theirs_.end() && b->second.run == n->serial && mate_of_mine(room, w.who, me)) l = &b->second;
    if (!l) continue;
    if (n->picking) {
      w.line = l->line;
      if (a != mine_.end()) { w.picked = (int)l->line.size(); w.done = l->done; }   // at once, not when the room answers
      else w.picked = std::max(w.picked, (int)l->line.size());
    } else if ((int)l->line.size() == w.count && w.line.size() <= l->line.size() && std::equal(w.line.begin(), w.line.end(), l->line.begin())) {
      w.line = l->line;   // hidden lines: this PC knows it already
      known |= 1u << i;
    }
  }
  return known;
}

}  // namespace online::lobby::picks
