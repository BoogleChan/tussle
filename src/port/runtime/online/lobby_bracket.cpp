// A tournament's rules (lobby_bracket.h).
// SPDX-License-Identifier: GPL-2.0-or-later
#include "lobby_bracket.h"

#include <algorithm>
#include <functional>
#include <numeric>

namespace online::lobby::tour {
namespace {
// A bracket's places for the seeds: the first and second meet in the final.
std::vector<int> order(int n) {
  std::vector<int> o{0};
  while ((int)o.size() < n) {
    std::vector<int> next;
    const int l = (int)o.size() * 2;
    for (int x : o) { next.push_back(x); next.push_back(l - 1 - x); }
    o = next;
  }
  return o;
}
int power(int n) { int p = 2; while (p < n) p *= 2; return p; }
Source loser(const Source& s) { Source r; if (s.kind == Source::Winner) { r.kind = Source::Loser; r.of = s.of; } return r; }
Source seed(int e) { Source r; r.kind = Source::Seed; r.of = e; return r; }
const char kLetters[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
}  // namespace

bool Settings::operator==(const Settings& o) const {
  return format == o.format && reset == o.reset && third == o.third && rounds == o.rounds && twice == o.twice && pool == o.pool &&
         advance == o.advance && after_single == o.after_single && by_entering == o.by_entering && by_hand == o.by_hand && fill == o.fill &&
         set == o.set && from == o.from && longer == o.longer && at_once == o.at_once && show_up == o.show_up && free_rooms == o.free_rooms &&
         play_ai == o.play_ai;
}
bool settings_ok(const Settings& s) {
  const auto in = [](int v, int lo, int hi) { return v >= lo && v <= hi; };
  return in(s.format, 0, 4) && (s.rounds == 0 || in(s.rounds, 3, 7)) && in(s.pool, 3, 8) && in(s.advance, 1, 4) && s.advance < s.pool &&
         (s.fill == 0 || s.fill == 4 || s.fill == 8 || s.fill == 16 || s.fill == 32 || s.fill == 64) && in(s.set, 0, 5) && in(s.longer, 0, 5) &&
         std::find(std::begin(kTops), std::end(kTops), s.from) != std::end(kTops) && in(s.at_once, 0, 8) && in(s.show_up, 0, 10);
}
int minimum(const Settings& s) { return s.format == Pools ? s.pool + 2 : 2; }
int games_to_win(int set) { static const int n[6] = {1, 2, 3, 3, 5, 10}; return n[std::clamp(set, 0, 5)]; }

double strength(const std::string& p) {
  static const std::pair<const char*, double> k[] = {{"@basic", 3}, {"@bronze", 1}, {"@silver", 2}, {"@gold", 3}, {"@plat", 4}, {"@diamond", 5},
                                                     {"@master", 6}, {"@gm", 7}, {"@super-gm", 8}, {"*", 7.5}, {"", 7.5}};
  for (const auto& q : k) if (p == q.first) return q.second;
  return 8;
}

// A result: the match's number in two letters, then who won it, whether it was drawn and both scores in two.
std::string log_text(const std::vector<Result>& log) {
  std::string s;
  for (const Result& r : log) {
    const int a = r.match < 0 ? r.side : r.match;
    const int b = (r.match < 0 ? 2048 : 0) | (r.match >= 0 && r.side ? 1024 : 0) | (r.drawn ? 512 : 0) | std::clamp(r.games[0], 0, 15) << 4 | std::clamp(r.games[1], 0, 15);
    for (int v : {a, b}) { s += kLetters[v >> 6 & 63]; s += kLetters[v & 63]; }
  }
  return s;
}
bool log_from(const std::string& s, std::vector<Result>* out) {
  out->clear();
  if (s.size() % 4 || s.size() > 4096 * 4) return false;
  for (size_t i = 0; i < s.size(); i += 4) {
    int v[4];
    for (int k = 0; k < 4; ++k) {
      const auto at = std::string(kLetters, 64).find(s[i + (size_t)k]);
      if (at == std::string::npos) return false;
      v[k] = (int)at;
    }
    const int a = v[0] << 6 | v[1], b = v[2] << 6 | v[3];
    Result r;
    if (b & 2048) r.side = a;
    else { r.match = a; r.side = b >> 10 & 1; r.drawn = (b & 512) != 0; r.games[0] = b >> 4 & 15; r.games[1] = b & 15; }
    out->push_back(r);
  }
  return true;
}

Source Bracket::add(char b, int round, const Source& x, const Source& y, int group) {
  if (x.kind == Source::None || y.kind == Source::None) return x.kind != Source::None ? x : y;
  Match m;
  m.id = (int)all.size(); m.bracket = b; m.round = round; m.group = group;
  m.from[0] = x; m.from[1] = y;
  all.push_back(m);
  Source w;
  w.kind = Source::Winner; w.of = m.id;
  return w;
}

// A bracket of these entrants, in seed order. An empty place is a bye: that match is never made.
void Bracket::eliminate(const std::vector<int>& list, bool two_sides) {
  std::vector<Source> cur;
  for (int i : order(power((int)list.size()))) cur.push_back(i < (int)list.size() ? seed(list[(size_t)i]) : Source());
  std::vector<std::vector<Source>> lost;
  int round = 0;
  for (; cur.size() > 1; ++round) {
    std::vector<Source> next, ls;
    for (size_t i = 0; i < cur.size(); i += 2) {
      const bool real = cur[i].kind != Source::None && cur[i + 1].kind != Source::None;
      const Source q = add('W', round, cur[i], cur[i + 1]);
      next.push_back(q);
      ls.push_back(real ? loser(q) : Source());
    }
    lost.push_back(ls);
    cur = next;
  }
  winners = round;
  const Source top = cur[0];
  if (!two_sides) {
    if (set.third && list.size() > 3) {
      const Match f = all[(size_t)top.of];
      Source a = f.from[0], b = f.from[1];
      a.kind = b.kind = Source::Loser;
      third = add('T', round - 1, a, b).of;
    }
    last = top.of;
    return;
  }
  // The losers' side: its own round, then one against those who just lost above, crossed over so rematches come late.
  std::vector<Source> l = lost[0];
  int lr = 0;
  const auto is = [](const Source& s) { return s.kind != Source::None; };
  for (size_t r = 1; r <= lost.size(); ++r) {
    if (l.size() > 1) {
      std::vector<Source> next;
      bool made = false;
      for (size_t i = 0; i < l.size(); i += 2) { made |= is(l[i]) && is(l[i + 1]); next.push_back(add('L', lr, l[i], l[i + 1])); }
      l = next;
      if (made) ++lr;
    }
    if (r < lost.size()) {
      std::vector<Source> d = lost[r];
      if (r % 2) std::reverse(d.begin(), d.end());
      else std::rotate(d.begin(), d.begin() + (long)(d.size() / 2), d.end());
      bool made = false;
      for (size_t i = 0; i < l.size(); ++i) { made |= is(l[i]) && is(d[i]); l[i] = add('L', lr, l[i], d[i]); }
      if (made) ++lr;
    }
  }
  losers = lr;
  last = add('F', round, top, l[0]).of;
  if (!set.reset) return;
  Source a, b;
  a.kind = b.kind = Source::Again;
  a.of = b.of = last;
  b.side = 1;
  again = add('R', round + 1, a, b).of;
  all[(size_t)again].off = true;
}

// Everyone against everyone: the circle method, one round at a time.
void Bracket::robin(const std::vector<int>& list, int group, bool twice) {
  std::vector<int> a = list;
  if (a.size() % 2) a.push_back(-1);
  const int k = (int)a.size(), each = k - 1;
  for (int t = 0; t < (twice ? 2 : 1); ++t) {
    std::vector<int> c = a;
    for (int r = 0; r < each; ++r) {
      for (int i = 0; i < k / 2; ++i) {
        int x = c[(size_t)i], y = c[(size_t)(k - 1 - i)];
        if (x < 0 || y < 0) continue;
        if ((r + i + t) % 2) std::swap(x, y);
        add('P', r + t * each, seed(x), seed(y), group);
      }
      std::rotate(c.begin() + 1, c.end() - 1, c.end());
    }
  }
  rounds = std::max(rounds, each * (twice ? 2 : 1));
}

bool Bracket::met(int a, int b) const {
  return std::any_of(all.begin(), all.end(), [&](const Match& m) { return m.bracket == 'P' && m.has(a) && m.has(b); });
}

// The next Swiss round: those with the same score meet, nobody twice while that can be helped, the lowest who hasn't had
// a free round gets it.
bool Bracket::swiss() {
  std::vector<int> s;
  for (const Row& r : table(-1)) if (!out(r.who)) s.push_back(r.who);
  if (s.size() < 2) return false;
  if (made_ == 0) std::sort(s.begin(), s.end());
  const auto had = [&](int e) { return std::any_of(all.begin(), all.end(), [&](const Match& m) { return m.bye && m.who[0] == e; }); };
  int bye = -1;
  if (s.size() % 2) {
    size_t i = s.size() - 1;
    while (i > 0 && had(s[i])) --i;
    if (had(s[i])) i = s.size() - 1;
    bye = s[i];
    s.erase(s.begin() + (long)i);
  }
  std::vector<std::pair<int, int>> pairs;
  if (made_ == 0) for (size_t i = 0, h = s.size() / 2; i < h; ++i) pairs.push_back({s[i], s[i + h]});
  else {
    int tries = 0;
    std::function<bool(std::vector<int>)> go = [&](std::vector<int> l) {
      if (l.empty()) return true;
      if (++tries > 20000) return false;
      for (size_t i = 1; i < l.size(); ++i) {
        if (met(l[0], l[i])) continue;
        std::vector<int> rest;
        for (size_t k = 1; k < l.size(); ++k) if (k != i) rest.push_back(l[k]);
        pairs.push_back({l[0], l[i]});
        if (go(rest)) return true;
        pairs.pop_back();
      }
      return false;
    };
    if (!go(s)) { pairs.clear(); for (size_t i = 0; i + 1 < s.size(); i += 2) pairs.push_back({s[i], s[i + 1]}); }
  }
  for (const auto& p : pairs) add('P', made_, seed(p.first), seed(p.second));
  if (bye >= 0) {
    Match m;
    m.id = (int)all.size(); m.bracket = 'P'; m.round = made_; m.bye = true; m.win = 0;
    m.from[0] = seed(bye);
    m.who[0] = bye;
    all.push_back(m);
  }
  ++made_;
  return true;
}

// Two from one pool don't meet in the bracket's first round while that can be helped: the later places in other orders.
std::vector<int> Bracket::apart(const std::vector<int>& list, int groups) const {
  const auto pool_of = [&](int e) { for (size_t g = 0; g < pools.size(); ++g) if (std::count(pools[g].begin(), pools[g].end(), e)) return (int)g; return -1; };
  const auto bad = [&](const std::vector<int>& l) {
    const std::vector<int> o = order(power((int)l.size()));
    int c = 0;
    for (size_t i = 0; i < o.size(); i += 2)
      if (o[i] < (int)l.size() && o[i + 1] < (int)l.size() && pool_of(l[(size_t)o[i]]) == pool_of(l[(size_t)o[i + 1]])) ++c;
    return c;
  };
  std::vector<int> best = list;
  int least = bad(best);
  for (int s = 1; s < groups && least && groups + s < (int)list.size(); ++s) {
    std::vector<int> q = list;
    std::rotate(q.begin() + groups, q.begin() + groups + s, q.end());
    if (const int c = bad(q); c < least) { least = c; best = q; }
  }
  return best;
}

Bracket::Bracket(int entrants, const Settings& s) : n(entrants), set(s), out_((size_t)entrants, 0) {
  std::vector<int> who((size_t)n);
  std::iota(who.begin(), who.end(), 0);
  switch (s.format) {
    case RoundRobin: pools = {who}; robin(who, 0, s.twice); break;
    case Swiss:
      if (s.rounds) rounds = s.rounds;
      else for (rounds = 1; (1 << rounds) < n;) ++rounds;
      rounds = std::min(rounds, n - 1 + n % 2);
      swiss();
      break;
    case Pools: {
      const int k = std::max(2, (n + s.pool - 1) / s.pool);
      pools.resize((size_t)k);
      for (int i = 0; i < n; ++i) pools[(size_t)(i / k % 2 ? k - 1 - i % k : i % k)].push_back(i);
      for (int g = 0; g < k; ++g) robin(pools[(size_t)g], g, false);
      break;
    }
    default: eliminate(who, s.format == Double);
  }
  settle();
}

// Carries results on: fills in who comes next, gives away the matches of a player who left, makes the next round or the bracket.
void Bracket::settle() {
  const auto comes = [&](const Source& s) {
    if (s.kind == Source::Seed) return s.of;
    if (s.kind == Source::None) return -1;
    const Match& m = all[(size_t)s.of];
    if (s.kind == Source::Again) return m.who[s.side];
    return m.win < 0 ? -1 : m.who[s.kind == Source::Winner ? m.win : 1 - m.win];
  };
  for (bool go = true; go;) {
    go = false;
    for (Match& m : all) {
      if (m.bracket == 'R') {
        const Match& f = all[(size_t)last];
        const bool on = f.win == 1 && !out(f.who[0]);
        if (on == m.off) { m.off = !on; go = true; }
      }
      if (m.bye || (m.win >= 0 && m.bracket == 'P')) continue;
      for (int i = 0; i < 2; ++i) if (const int e = comes(m.from[i]); e != m.who[i]) { m.who[i] = e; go = true; }
      if (m.ready() && (out(m.who[0]) || out(m.who[1]))) { m.win = out(m.who[0]) ? 1 : 0; m.walkover = true; go = true; }
    }
    if (go) continue;
    const bool played = std::all_of(all.begin(), all.end(), [](const Match& m) { return m.win >= 0; });
    if (set.format == Swiss && played && made_ < rounds) go = swiss();
    if (set.format == Pools && played && !bracket_made_) {
      for (int r = 0; r < set.advance; ++r) {
        std::vector<int> row;
        for (size_t g = 0; g < pools.size(); ++g) if (const std::vector<Row> t = table((int)g); r < (int)t.size()) row.push_back(t[(size_t)r].who);
        if (r % 2) std::reverse(row.begin(), row.end());
        through.insert(through.end(), row.begin(), row.end());
      }
      through = apart(through, (int)pools.size());
      bracket_made_ = true;
      eliminate(through, !set.after_single);
      go = true;
    }
  }
  const int here = n - (int)std::count(out_.begin(), out_.end(), 1);
  open_ = (int)std::count_if(all.begin(), all.end(), [](const Match& m) { return m.win < 0 && !m.off; });
  over = open_ == 0 && !(set.format == Swiss && made_ < rounds && here > 1);
  if (numbered_ != all.size()) number();
}

// The numbers people call matches by: in the order they are played.
void Bracket::number() {
  numbered_ = all.size();
  const auto key = [](const Match& m) {
    const int kind = m.bracket == 'W' ? 0 : m.bracket == 'L' ? 1 : m.bracket == 'T' ? 2 : m.bracket == 'F' ? 3 : m.bracket == 'R' ? 4 : 0;
    const int at = m.bracket == 'W' ? m.round * 4 : m.bracket == 'L' ? m.round * 2 + 3 : m.bracket == 'P' ? m.round : 9999;
    return std::make_pair(std::make_pair(m.bracket == 'P' ? 0 : 1, at), std::make_pair(kind, m.id));
  };
  std::vector<Match*> l;
  for (Match& m : all) if (!m.bye) l.push_back(&m);
  std::sort(l.begin(), l.end(), [&](const Match* a, const Match* b) { return key(*a) < key(*b); });
  int k = 0;
  for (Match* m : l) m->no = ++k;
}

bool Bracket::report(int id, int side, int g0, int g1, bool drawn) {
  if (id < 0 || id >= (int)all.size() || side < 0 || side > 1 || !all[(size_t)id].ready()) return false;
  Match& m = all[(size_t)id];
  m.win = side; m.games[0] = g0; m.games[1] = g1; m.drawn = drawn;
  log.push_back({id, side, {g0, g1}, drawn});
  if (m.bracket == 'P' && open_ > 1) { --open_; return true; }   // the rest of its round goes on: nothing follows yet
  settle();
  return true;
}
bool Bracket::leave(int e) {
  if (e < 0 || e >= n || out(e)) return false;
  out_[(size_t)e] = 1;
  log.push_back({-1, e, {0, 0}, false});
  settle();
  return true;
}
std::vector<int> Bracket::after(int id) const {
  std::vector<int> r;
  const std::function<void(int)> go = [&](int i) {
    for (const Match& m : all)
      for (const Source& s : m.from)
        if (s.kind != Source::Seed && s.kind != Source::None && s.of == i && std::find(r.begin(), r.end(), m.id) == r.end()) { r.push_back(m.id); go(m.id); }
  };
  go(id);
  return r;
}
bool Bracket::may_undo(int id) const {
  if (id < 0 || id >= (int)all.size()) return false;
  const Match& m = all[(size_t)id];
  if (m.win < 0 || m.bye || m.walkover) return false;
  return m.bracket != 'P' || (set.format == Swiss ? m.round == made_ - 1 : set.format != Pools || !bracket_made_);
}
std::vector<Result> Bracket::without(int id) const {
  std::vector<int> gone = after(id);
  gone.push_back(id);
  std::vector<Result> l;
  for (const Result& r : log) if (r.match < 0 || !std::count(gone.begin(), gone.end(), r.match)) l.push_back(r);
  return l;
}
std::shared_ptr<const Bracket> Bracket::follow(const std::shared_ptr<const Bracket>& was, int entrants, const Settings& s, const std::vector<Result>& log) {
  const auto same = [](const Result& a, const Result& b) { return a.match == b.match && a.side == b.side && a.drawn == b.drawn && a.games[0] == b.games[0] && a.games[1] == b.games[1]; };
  const bool on = was && was->n == entrants && was->set == s && was->log.size() <= log.size() && std::equal(was->log.begin(), was->log.end(), log.begin(), same);
  if (on && was->log.size() == log.size()) return was;
  std::shared_ptr<Bracket> b = on ? std::make_shared<Bracket>(*was) : std::make_shared<Bracket>(entrants, s);
  for (size_t i = on ? was->log.size() : 0; i < log.size(); ++i) {
    const Result& r = log[i];
    if (r.match < 0) b->leave(r.side);
    else b->report(r.match, r.side, r.games[0], r.games[1], r.drawn);
  }
  return b;
}
std::shared_ptr<const Bracket> Bracket::make(int entrants, const Settings& s, const std::vector<Result>& log) { return follow(nullptr, entrants, s, log); }

// Wins first; then the results between those level (a round robin) or how strong their opponents were (Swiss); then games.
std::vector<Bracket::Row> Bracket::table(int g) const {
  std::vector<Row> r;
  std::vector<int> at((size_t)n, -1);
  const auto put = [&](int e) { at[(size_t)e] = (int)r.size(); Row q; q.who = e; r.push_back(q); };
  if (g < 0) for (int e = 0; e < n; ++e) put(e);
  else for (int e : pools[(size_t)g]) put(e);
  const auto row = [&](int e) -> Row& { return r[(size_t)at[(size_t)e]]; };
  for (const Match& m : all) {
    if (m.bracket != 'P' || m.win < 0 || (g >= 0 && m.group != g)) continue;
    Row& a = row(m.who[m.win]);
    ++a.won;
    if (m.bye) continue;
    Row& b = row(m.who[1 - m.win]);
    ++b.lost;
    a.games_won += m.games[m.win]; a.games_lost += m.games[1 - m.win];
    b.games_won += m.games[1 - m.win]; b.games_lost += m.games[m.win];
  }
  for (const Match& m : all) {
    if (m.bracket != 'P' || m.win < 0 || m.bye || (g >= 0 && m.group != g)) continue;
    Row &a = row(m.who[0]), &b = row(m.who[1]);
    a.against += b.won;
    b.against += a.won;
    if (a.won == b.won) ++row(m.who[m.win]).level;
  }
  std::sort(r.begin(), r.end(), [&](const Row& a, const Row& b) {
    if (out(a.who) != out(b.who)) return out(b.who);
    if (a.won != b.won) return a.won > b.won;
    if (a.lost != b.lost) return a.lost < b.lost;
    const int x = set.format == Swiss ? a.against : a.level, y = set.format == Swiss ? b.against : b.level;
    if (x != y) return x > y;
    const int da = a.games_won - a.games_lost, db = b.games_won - b.games_lost;
    return da != db ? da > db : a.who < b.who;
  });
  return r;
}

std::vector<std::pair<int, int>> Bracket::places() const {
  std::vector<std::pair<int, int>> p;
  if (set.format == RoundRobin || set.format == Swiss) {
    for (const Row& r : table(set.format == Swiss ? -1 : 0)) p.push_back({r.who, (int)p.size() + 1});
    return p;
  }
  if (last < 0) return p;
  int at = 1;
  const auto one = [&](const Match& m, bool lost) { if (m.win >= 0) p.push_back({m.who[lost ? 1 - m.win : m.win], at}); ++at; };
  const auto lost_in = [&](char b, int round) {
    std::vector<int> l;
    int k = 0;
    for (const Match& m : all) if (m.bracket == b && m.round == round) { ++k; if (m.win >= 0) l.push_back(m.who[1 - m.win]); }
    std::sort(l.begin(), l.end());
    for (int e : l) p.push_back({e, at});
    at += k;
  };
  const Match& f = again >= 0 && !all[(size_t)again].off ? all[(size_t)again] : all[(size_t)last];
  one(f, false);
  one(f, true);
  if (is_double()) for (int r = losers - 1; r >= 0; --r) lost_in('L', r);
  else for (int r = winners - 2; r >= 0; --r) {
    if (third >= 0 && r == winners - 2) { one(all[(size_t)third], false); one(all[(size_t)third], true); }
    else lost_in('W', r);
  }
  if (set.format == Pools) {   // who didn't go on: by their place in their pool
    for (size_t i = 0, most = (size_t)n; i < most; ++i) {
      int k = 0;
      for (size_t g = 0; g < pools.size(); ++g) {
        std::vector<int> rest;
        for (const Row& r : table((int)g)) if (!std::count(through.begin(), through.end(), r.who)) rest.push_back(r.who);
        if (i < rest.size()) { p.push_back({rest[i], at}); ++k; }
      }
      if (!k) break;
      at += k;
    }
  }
  return p;
}
int Bracket::champion() const {
  if (!over) return -1;
  const auto p = places();
  return p.empty() ? -1 : p.front().first;
}

int Bracket::top(const Match& m) const {
  switch (m.bracket) {
    case 'F': case 'R': return 2;
    case 'T': return 4;
    case 'W': return std::min(through.empty() ? n : (int)through.size(), (1 << (winners - m.round)) * (is_double() ? 2 : 1));
    case 'L': {
      int k = 2;
      for (const Match& q : all) if (q.bracket == 'L' && q.round >= m.round) ++k;
      return k;
    }
    default: return 0;
  }
}
int Bracket::set_of(const Match& m) const {
  const int t = top(m);
  return set.from && t > 0 && t <= set.from ? set.longer : set.set;
}

std::string Bracket::round_name(const Match& m) const {
  if (m.bracket == 'F') return "Grand final";
  if (m.bracket == 'R') return "Grand final, again";
  if (m.bracket == 'T') return "Third place";
  const std::string r = std::to_string(m.round + 1);
  if (m.bracket == 'P') return (m.group >= 0 && pools.size() > 1 ? std::string("Pool ") + (char)('A' + m.group) + ", r" : std::string("R")) + "ound " + r;
  if (m.bracket == 'L') return m.round == losers - 1 ? "Losers final" : m.round == losers - 2 ? "Losers semifinal" : "Losers round " + r;
  const int k = winners - 1 - m.round;
  const bool d = is_double();
  return k == 0 ? (d ? "Winners final" : "Final") : k == 1 ? (d ? "Winners semifinal" : "Semifinal") : k == 2 && !d ? "Quarterfinal" : (d ? "Winners round " : "Round ") + r;
}

}  // namespace online::lobby::tour
