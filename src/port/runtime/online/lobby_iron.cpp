// The lobby, module lobby_iron: the run of a room in Ironman (docs/ironman-mode-2026-12-24.md).
//
// Every port that plays has a line of fighters in a random order. Nobody picks: a match's winner goes on to their next
// fighter, or who came last does (Rules::iron_loser). Winner advances: the first one through their line wins the run. Loser
// advances: out of fighters is out, and the last one left wins. With Team Battle on a whole side goes on and wins together.
// Whoever takes a port once the run has begun waits for the next one; whoever leaves or sits out takes their line along.
//
// Rules::iron_pick: everyone picks their own line first (Iron::picking). Until all have confirmed theirs, every game knows how
// many each has and no more; the picks are the picking PC's and its player's teammates' (lobby_picks.h). CPUs' are random.
//
// The room's owner holds all of it. A new run is dealt the moment the last one ends: every game shows the end first
// (Iron::end_*, the win on the doors), and the next match needs everyone's START, so nobody misses it.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "lobby_authority.h"
#include <algorithm>

namespace online::lobby {
namespace {

constexpr int kSheik = 19;   // no line has her: she is Zelda's

// The side a port plays for: its team, or itself.
int side_of(const Room& r, size_t port) { return r.rules.teams ? r.seats[port].team : (int)port; }

std::vector<int> live_sides(const Room& r) {
  std::vector<int> out;
  for (size_t i = 0; i < r.seats.size(); ++i)
    if (seat_plays(r, i) && std::find(out.begin(), out.end(), side_of(r, i)) == out.end()) out.push_back(side_of(r, i));
  return out;
}

}  // namespace

// Fighters for a line that has fewer than its count: a new one's all, or, on a game that has just taken over the lobby, those
// its last owner had kept hidden. None comes twice.
void Authority::iron_fill(IronRow& w) {
  std::vector<int> left;
  for (int c = 0; c < kCharacters; ++c)
    if (c != kSheik && std::find(w.line.begin(), w.line.end(), c) == w.line.end()) left.push_back(c);
  while ((int)w.line.size() < w.count && !left.empty()) {
    const size_t k = (size_t)(random_() % (uint32_t)left.size());
    w.line.push_back(left[k]);
    left.erase(left.begin() + (std::ptrdiff_t)k);
  }
}

void Authority::iron_deal(Room& r) {
  Iron& n = r.iron;
  ++n.serial;
  n.started = n.picking = false;
  n.rows.assign(r.seats.size(), IronRow());
}

// After every change: rows for the ports there are, the run over when nobody is left to play it, and each port's fighter.
void Authority::iron_settle(Room& r) {
  Iron& n = r.iron;
  if (r.rules.special != Special::Ironman || r.match >= 0) { n.rows.clear(); n.started = n.picking = false; return; }
  if (n.serial == 0 || n.rows.empty()) iron_deal(r);
  // A line goes with its player to another port; one whose port is somebody else's now, or nobody's, is gone.
  std::vector<IronRow> was = n.rows;
  n.rows.assign(r.seats.size(), IronRow());
  bool lost = false;
  for (int pass = 0; pass < 2; ++pass)   // the ports that stayed theirs first
    for (size_t i = 0; i < r.seats.size(); ++i) {
      if (!fights(r.seats[i].kind) || n.rows[i].on) continue;
      for (size_t k = 0; k < was.size(); ++k)
        if (was[k].on && was[k].who == r.seats[i].player && (pass == 0 ? k == i : !was[k].who.empty())) {
          n.rows[i] = was[k];
          was[k] = IronRow();
          break;
        }
    }
  for (const IronRow& w : was) lost |= w.on;
  // Somebody left a run that had begun: with one side left, or only CPUs, it is over and nobody won it.
  if (n.started && lost) {
    bool human = false;
    for (size_t i = 0; i < r.seats.size(); ++i) human |= r.seats[i].kind == SeatKind::Human && n.rows[i].live();
    if (live_sides(r).size() < 2 || !human) iron_deal(r);
  }
  for (size_t i = 0; i < r.seats.size(); ++i) {
    Seat& s = r.seats[i];
    IronRow& w = n.rows[i];
    if (!w.on && !n.started && fights(s.kind)) {
      w.on = true;
      w.who = s.player;
      w.count = r.rules.iron_count;
    }
  }
  iron_picking(r);
  for (size_t i = 0; i < r.seats.size(); ++i) {
    Seat& s = r.seats[i];
    IronRow& w = n.rows[i];
    if (!w.on) continue;
    if (n.picking) {   // no fighter yet
      s.character = kNone;
      s.costume = 0;
      s.ready = false;
      continue;
    }
    if (r.rules.iron_pick && s.kind == SeatKind::Human && (int)w.line.size() < w.count) w.lost = true;
    iron_fill(w);
    if (!r.rules.iron_keep_stocks) w.stocks = 0;
    if (!r.rules.iron_keep_percent) w.percent = 0;
    if (!w.live() || w.at >= (int)w.line.size() || s.character == w.line[(size_t)w.at]) continue;
    // The fighter whose turn it is, in the first costume nobody else has with them.
    s.character = w.line[(size_t)w.at];
    s.ready = false;
    const int count = costumes_of(s.character);
    for (s.costume = 0; s.costume < count; ++s.costume) {
      bool taken = false;
      for (size_t k = 0; k < r.seats.size(); ++k)
        taken |= k != i && fights(r.seats[k].kind) && r.seats[k].character == s.character && r.seats[k].costume == s.costume;
      if (!taken) break;
    }
    if (s.costume >= count) s.costume = 0;
  }
}

// Are the lines still being picked? Until everyone in the run has confirmed theirs and there is somebody to play. Once a match
// counted nobody picks any more: whoever comes waits for the next run.
void Authority::iron_picking(Room& r) {
  Iron& n = r.iron;
  n.picking = false;
  if (!r.rules.iron_pick || n.started) return;
  int rows = 0;
  bool all = true;
  for (size_t i = 0; i < n.rows.size(); ++i) {
    IronRow& w = n.rows[i];
    if (!w.on) continue;
    ++rows;
    if (r.seats[i].kind != SeatKind::Human) { iron_fill(w); w.picked = w.count; w.done = true; }
    else if ((int)w.line.size() != w.count) w.done = false;   // (this game took the lobby over: theirs sends the line again)
    all &= w.done;
  }
  n.picking = rows < 2 || !all;
}

// {run, n, done, line}: a player's own line: how many they have picked, and once it is confirmed the line itself. Taking the
// confirmation back takes the line back.
Outcome Authority::iron_line(Room& r, const std::string& from, const json& m) {
  Iron& n = r.iron;
  int run = 0, picked = 0;
  if (r.rules.special != Special::Ironman || r.match >= 0 || !r.rules.iron_pick) return refuse("no lines to pick");
  if (!m.count("run") || !m["run"].is_number_integer() || !m.count("n") || !m["n"].is_number_integer() || !m.count("done") || !m["done"].is_boolean())
    return refuse("bad line");
  run = (int)std::clamp<int64_t>(m["run"].get<int64_t>(), 0, 0x7FFFFFFF);
  picked = (int)std::clamp<int64_t>(m["n"].get<int64_t>(), -1, kIronFighters + 1);
  if (run != n.serial) return {};   // another run by now
  const int port = room_port(r, from);
  if (port < 0 || port >= (int)n.rows.size() || r.seats[(size_t)port].kind != SeatKind::Human || r.seats[(size_t)port].player != from ||
      !n.rows[(size_t)port].on)
    return refuse("not in the run");
  IronRow& w = n.rows[(size_t)port];
  const bool done = m["done"].get<bool>();
  if (picked < 0 || picked > w.count || (done && picked != w.count)) return refuse("bad line");
  std::vector<int> line;
  if (done) {
    if (!m.count("line") || !m["line"].is_array() || (int)m["line"].size() != w.count) return refuse("bad line");
    for (const auto& c : m["line"]) {
      if (!c.is_number_integer() || c.get<int64_t>() < 0 || c.get<int64_t>() >= kCharacters || c.get<int64_t>() == kSheik) return refuse("bad line");
      if (std::find(line.begin(), line.end(), c.get<int>()) != line.end()) return refuse("bad line");
      line.push_back(c.get<int>());
    }
  }
  if (!n.picking) {
    // Dealt already. Only a game that took the lobby over may still lack the hidden rest of a line: theirs has it.
    if (!w.lost || !done || !std::equal(line.begin(), line.begin() + std::min(w.at + 1, w.count), w.line.begin())) return {};
    w.line = line;
    w.lost = false;
    return changed();
  }
  if (w.done == done && w.picked == picked && w.line == line) return {};
  w.done = done;
  w.picked = picked;
  w.line = line;
  return changed();
}

// The run is over: who won it (a bit per port), everybody else in it lost. Who plays next goes by it, as by a set.
void Authority::iron_over(Room& r, unsigned win, int how) {
  Iron& n = r.iron;
  ++n.end_serial;
  n.end_run = n.serial;
  n.end_how = how;
  n.win = win;
  n.lose = 0;
  std::vector<std::string> winners;
  std::vector<Seat> played;
  for (size_t i = 0; i < n.rows.size(); ++i) {
    if (!n.rows[i].on) continue;
    played.push_back(r.seats[i]);
    if (win >> i & 1) {
      if (!r.seats[i].player.empty()) winners.push_back(r.seats[i].player);
    } else {
      n.lose |= 1u << i;
    }
  }
  end_round(r, winners, true, &played);
  if (r.phase == Phase::Css) rotate(r);   // nobody is still on the results: the ports change hands now
  iron_deal(r);
}

// Is the run over now that somebody is out? One side left has won it; with only CPUs left, the one with the most fighters to go.
bool Authority::iron_check(Room& r, int how) {
  const std::vector<int> sides = live_sides(r);
  int best = -1, most = -1;
  bool human = false;
  for (size_t i = 0; i < r.seats.size(); ++i) {
    if (!seat_plays(r, i)) continue;
    human |= r.seats[i].kind == SeatKind::Human;
    const IronRow& w = r.iron.rows[i];
    const int to_go = r.rules.iron_loser ? w.count - w.at : w.at;
    if (to_go > most) { most = to_go; best = side_of(r, i); }
  }
  if (sides.empty() || (sides.size() > 1 && human)) return false;
  unsigned win = 0;
  for (size_t i = 0; i < r.seats.size(); ++i) if (seat_plays(r, i) && side_of(r, i) == best) win |= 1u << i;
  iron_over(r, win, how);
  return true;
}

// The room's match, from its first report: the ports that won and those in last place, in the frozen setup's numbers. Nobody
// goes on after a tie, or a match nobody won. kept: what each port had left; whoever was alive takes it to their next match,
// with a new fighter too (Rules::iron_keep_*), and whoever was out starts afresh.
void Authority::iron_result(Room& r, const std::vector<int>& winners, const std::vector<int>& last, const std::vector<Kept>& kept) {
  Iron& n = r.iron;
  if (n.playing != n.serial || r.rules.special != Special::Ironman) return;   // that run is over already
  n.playing = -1;
  const auto& seats = r.setup.seats;
  const auto row_of = [&](size_t p) -> IronRow* {   // (their line may be on another port by now)
    for (size_t i = 0; i < n.rows.size(); ++i)
      if (IronRow& w = n.rows[i]; w.live() && w.who == seats[p].player && (!w.who.empty() || i == p)) return &w;
    return nullptr;
  };
  for (size_t p = 0; p < seats.size(); ++p)
    if (IronRow* w = fights(seats[p].kind) ? row_of(p) : nullptr) {
      const bool alive = p < kept.size() && kept[p].stocks > 0;
      w->stocks = alive && r.rules.iron_keep_stocks ? kept[p].stocks : 0;
      w->percent = alive && r.rules.iron_keep_percent ? kept[p].percent : 0;
    }
  const std::vector<int>& on = r.rules.iron_loser ? last : winners;
  if (on.empty()) return;
  const int team = seats[(size_t)on.front()].team;
  for (int p : on) if (r.setup.rules.teams ? seats[(size_t)p].team != team : on.size() > 1) return;   // a tie
  n.started = true;
  unsigned through = 0;
  for (size_t p = 0; p < seats.size(); ++p) {
    if (!fights(seats[p].kind) || (r.setup.rules.teams ? seats[p].team != team : (int)p != on.front())) continue;
    IronRow* w = row_of(p);
    if (!w || ++w->at < w->count) continue;
    w->at = w->count;
    if (r.rules.iron_loser) w->out = true;
    else through |= 1u << (size_t)(w - n.rows.data());
  }
  if (r.rules.iron_loser) { iron_check(r, 1); return; }
  if (!through) return;
  if (r.rules.teams)   // the side wins together
    for (size_t i = 0; i < r.seats.size(); ++i)
      for (size_t k = 0; k < r.seats.size(); ++k)
        if ((through >> k & 1) && seat_plays(r, i) && side_of(r, i) == side_of(r, k)) through |= 1u << i;
  iron_over(r, through, 0);
}

Outcome Authority::iron_forfeit(Room& r, const std::string& from) {
  if (!iron_can_forfeit(r, from)) return refuse("not in the run");
  const int port = room_port(r, from);
  IronRow& w = r.iron.rows[(size_t)port];
  w.out = w.quit = true;
  r.iron.started = true;
  r.seats[(size_t)port].ready = false;
  iron_check(r, 2);
  return changed();
}

}  // namespace online::lobby
