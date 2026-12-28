// The tournament's screens, what they work with (part of lobby_screen.cpp; docs/lobby-tournament-mode-2026-12-23.md): the
// settings' rows, who is on the list, where a bracket's matches are, and each match's movements as vanilla's bracket has them
// (gmtoulib.c). Nothing here draws or sends.
// SPDX-License-Identifier: GPL-2.0-or-later
namespace {
const char* const kFormatName[5] = {"Single elimination", "Double elimination", "Round robin", "Swiss", "Pools, then bracket"};
const char* const kTourSet[6] = {"Single game", "Best of 3", "Best of 5", "First to 3", "First to 5", "First to 10"};
constexpr int kFills[6] = {0, 4, 8, 16, 32, 64}, kShowUps[6] = {0, 1, 2, 3, 5, 10};
// The fighters no skill level's AI plays: Bowser, Kirby, Mewtwo, Pichu, Pikachu, Mr. Game & Watch, Roy, Zelda.
constexpr int kNoLevel[8] = {5, 4, 10, 24, 13, 3, 23, 18};

enum TourRow { TsFormat = 0, TsReset, TsThird, TsRounds, TsTwice, TsPool, TsAdvance, TsAfter, TsEntry, TsSeeding, TsFill, TsPhillips, TsAiGames,
               TsRules, TsSet, TsFrom, TsLonger, TsAtOnce, TsShowUp, TsFree, TsDone };
struct TourSetRow { const char* heading; int row; };
std::vector<TourSetRow> tour_rows(const tour::Settings& s) {
  std::vector<TourSetRow> v = {{"FORMAT", -1}, {nullptr, TsFormat}};
  const bool pools = s.format == tour::Pools;
  if (s.format == tour::Double || (pools && !s.after_single)) v.push_back({nullptr, TsReset});
  if (s.format == tour::Single || (pools && s.after_single)) v.push_back({nullptr, TsThird});
  if (s.format == tour::Swiss) v.push_back({nullptr, TsRounds});
  if (s.format == tour::RoundRobin) v.push_back({nullptr, TsTwice});
  if (pools) for (int r : {TsPool, TsAdvance, TsAfter}) v.push_back({nullptr, r});
  v.push_back({"ENTRANTS", -1});
  for (int r : {TsEntry, TsSeeding, TsFill, TsPhillips, TsAiGames}) v.push_back({nullptr, r});
  v.push_back({"MATCHES", -1});
  for (int r : {TsRules, TsSet}) v.push_back({nullptr, r});
  if (tour::knocks_out(s)) { v.push_back({nullptr, TsFrom}); if (s.from) v.push_back({nullptr, TsLonger}); }
  v.push_back({"ROOMS", -1});
  for (int r : {TsAtOnce, TsShowUp, TsFree, TsDone}) v.push_back({nullptr, r});
  return v;
}
const char* tour_label(int row) {
  static const char* const name[] = {"Format", "Final again if needed", "Third place match", "Rounds", "Everyone meets", "Players in a pool", "Go on from a pool",
                                     "The bracket", "Who plays", "Seeding", "Fill with Phillips to", "Phillips", "Phillip against Phillip", "Rules", "Set",
                                     "Longer set from", "Longer set", "Matches at once", "Time to show up", "Rooms while you wait", "Done"};
  return name[row];
}
int from_at(const tour::Settings& s) { return (int)(std::find(std::begin(tour::kTops), std::end(tour::kTops), s.from) - std::begin(tour::kTops)) % 12; }
std::string tour_value(const LobbyTourChoice& d, int row, int phillips) {
  const tour::Settings& s = d.set;
  switch (row) {
    case TsFormat: return kFormatName[s.format];
    case TsReset: return s.reset ? "On" : "Off";
    case TsThird: return s.third ? "On" : "Off";
    case TsRounds: return s.rounds ? std::to_string(s.rounds) : "By itself";
    case TsTwice: return s.twice ? "Twice" : "Once";
    case TsPool: return std::to_string(s.pool);
    case TsAdvance: return std::to_string(s.advance);
    case TsAfter: return s.after_single ? "Single elimination" : "Double elimination";
    case TsEntry: return s.by_entering ? "Those who enter" : "Everyone here";
    case TsSeeding: return s.by_hand ? "By hand" : "Random";
    case TsFill: return s.fill ? std::to_string(s.fill) + " players" : "Off";
    case TsPhillips: return phillips ? std::to_string(phillips) + (phillips > 1 ? " of them" : "") : "Add one";
    case TsAiGames: return s.play_ai ? "Play it" : "Decide at once";
    case TsRules: return d.rules_name;
    case TsSet: return kTourSet[s.set];
    case TsFrom: return s.from ? "Top " + std::to_string(s.from) : "Off";
    case TsLonger: return kTourSet[s.longer];
    case TsAtOnce: return s.at_once ? std::to_string(s.at_once) : "All";
    case TsShowUp: return s.show_up ? std::to_string(s.show_up) + (s.show_up > 1 ? " minutes" : " minute") : "No limit";
    case TsFree: return s.free_rooms ? "On" : "Off";
    default: return "";
  }
}
std::string tour_say(const tour::Settings& s, int row) {
  static const char* const format[5] = {"Lose once and you are out.", "Lose twice and you are out.", "Everyone plays everyone.", "You play others with your score.",
                                        "Small groups first, then a bracket."};
  switch (row) {
    case TsFormat: return format[s.format];
    case TsReset: return s.reset ? "The unbeaten player must lose twice too." : "One final decides it.";
    case TsThird: return "The semifinals' losers play for third.";
    case TsRounds: return "By itself: enough for one unbeaten player.";
    case TsTwice: return "How often each pair plays.";
    case TsPool: return "Each pool is a small round robin.";
    case TsAdvance: return "How many of each pool reach the bracket.";
    case TsAfter: return "The bracket after the pools.";
    case TsEntry: return s.by_entering ? "Each player enters by hand." : "All players in the lobby are in.";
    case TsSeeding: return s.by_hand ? "You put the players in order." : "Drawn when you start.";
    case TsFill: return "Empty places go to Phillips.";
    case TsPhillips: return "AI players that fill the bracket.";
    case TsAiGames: return s.play_ai ? "A PC here plays it. Anyone can watch." : "Drawn by strength, as Melee does with CPUs.";
    case TsRules: return "A preset. Its own set length isn't used.";
    case TsSet: return "How long a set is.";
    case TsFrom: return !s.from ? "Every set is the same length." : s.from == 2 ? "Only the final is longer." : "Longer once " + std::to_string(s.from) + " players are left.";
    case TsLonger: return "How long those sets are.";
    case TsAtOnce: return "Every match starts when both are free.";
    case TsShowUp: return "Who isn't there by then loses the set.";
    case TsFree: return s.free_rooms ? "Anyone can make rooms between matches." : "Only the tournament's matches.";
    default: return "Back to where you were.";
  }
}
template <size_t N> int next_of(const int (&list)[N], int value, int step) {
  int i = (int)(std::find(std::begin(list), std::end(list), value) - std::begin(list));
  if (i >= (int)N) i = 0;
  return list[(i + step + (int)N) % (int)N];
}
void tour_change(tour::Settings& s, int row, int step) {
  const auto wrap = [&](int v, int lo, int hi) { return v + step > hi ? lo : v + step < lo ? hi : v + step; };
  switch (row) {
    case TsFormat: s.format = wrap(s.format, 0, 4); break;
    case TsReset: s.reset = !s.reset; break;
    case TsThird: s.third = !s.third; break;
    case TsRounds: { static const int k[6] = {0, 3, 4, 5, 6, 7}; s.rounds = next_of(k, s.rounds, step); break; }
    case TsTwice: s.twice = !s.twice; break;
    case TsPool: s.pool = wrap(s.pool, 3, 8); s.advance = std::min(s.advance, s.pool - 1); break;
    case TsAdvance: s.advance = wrap(s.advance, 1, 4); s.pool = std::max(s.pool, s.advance + 1); break;
    case TsAfter: s.after_single = !s.after_single; break;
    case TsEntry: s.by_entering = !s.by_entering; break;
    case TsSeeding: s.by_hand = !s.by_hand; break;
    case TsFill: s.fill = next_of(kFills, s.fill, step); break;
    case TsAiGames: s.play_ai = !s.play_ai; break;
    case TsSet: s.set = wrap(s.set, 0, 5); break;
    case TsFrom: s.from = next_of(tour::kTops, s.from, step); break;
    case TsLonger: s.longer = wrap(s.longer, 0, 5); break;
    case TsAtOnce: s.at_once = wrap(s.at_once, 0, 8); break;
    case TsShowUp: s.show_up = next_of(kShowUps, s.show_up, step); break;
    case TsFree: s.free_rooms = !s.free_rooms; break;
    default: break;
  }
}
bool tour_steps(int row) { return row != TsPhillips && row != TsDone; }
// The presets a tournament's matches can be played by: ours and the player's own, without the team ones.
std::vector<const presets::Preset*> tour_rulesets(const presets::Store& s) {
  std::vector<const presets::Preset*> v;
  for (const presets::Preset& p : presets::ours()) if (!p.rules.teams) v.push_back(&p);
  for (const presets::Preset& p : s.list) if (!p.rules.teams) v.push_back(&p);
  return v;
}
// How many rounds and matches so many players make (without making the bracket).
int swiss_rounds(int n, const tour::Settings& s) {
  int r = 1;
  while ((1 << r) < n) ++r;
  return std::min(s.rounds ? s.rounds : r, n - 1 + n % 2);
}
int pools_of(int n, const tour::Settings& s) { return std::max(2, (n + s.pool - 1) / s.pool); }
int tour_matches(int n, const tour::Settings& s) {
  if (n < 2) return 0;
  const auto knock = [&](int k, bool single) { return single ? k - 1 + (s.third && k > 3 ? 1 : 0) : 2 * k - 2; };
  switch (s.format) {
    case tour::Single: return knock(n, true);
    case tour::Double: return knock(n, false);
    case tour::RoundRobin: return n * (n - 1) / 2 * (s.twice ? 2 : 1);
    case tour::Swiss: return n / 2 * swiss_rounds(n, s);
    default: {
      const int k = pools_of(n, s);
      int all = 0, on = 0;
      for (int g = 0; g < k; ++g) { const int size = n / k + (g < n % k ? 1 : 0); all += size * (size - 1) / 2; on += std::min(size, s.advance); }
      return all + knock(on, s.after_single);
    }
  }
}

// ---- who is on the list
int playing_in(const LobbyTour& t) { return (int)std::count_if(t.list.begin(), t.list.end(), [](const tour::Entrant& e) { return !e.sits; }); }
int phillips_in(const LobbyUi& u) {
  int n = 0;
  if (u.view.tour) for (const tour::Entrant& e : u.view.tour->list) n += e.ai ? 1 : 0;
  for (const LobbyTourUi::Wanted& w : u.tour.pending) n += w.n;
  return n;
}
const LobbyView::Player* tour_player(const LobbyView& v, const std::string& id) {
  for (const LobbyView::Player& p : v.players) if (p.id == id) return &p;
  return nullptr;
}
// This PC's: 0 its player, 2-4 a guest; -1 nobody here.
int tour_local(const LobbyView& v, const std::string& id) {
  if (const LobbyView::Player* p = tour_player(v, id); p && p->me) return 0;
  for (const LobbyView::Member& m : v.group) if (m.id == id && m.local >= 0) return m.local;
  return -1;
}
int side_local(const LobbyView& v, const tour::Match& m, int side) {
  return m.who[side] < 0 || !v.tour || m.who[side] >= (int)v.tour->list.size() ? -1 : tour_local(v, v.tour->list[(size_t)m.who[side]].id);
}
bool tour_mine(const LobbyView& v, const tour::Match& m) { return side_local(v, m, 0) >= 0 || side_local(v, m, 1) >= 0; }
// Their next match: this PC's player's, else a guest's; -1 none.
int my_match(const LobbyView& v, bool called) {
  if (!v.tour || !v.tour->going()) return -1;
  int guest = -1;
  for (const tour::Match& m : v.tour->b->all) {
    if (!m.ready() || (called && !v.tour->call(m.id))) continue;
    if (side_local(v, m, 0) == 0 || side_local(v, m, 1) == 0) return m.id;
    if (guest < 0 && tour_mine(v, m)) guest = m.id;
  }
  return guest;
}
std::string tour_name(const LobbyTour& t, int e) { return e >= 0 && e < (int)t.list.size() ? t.list[(size_t)e].name : std::string(); }
// The lobby's rooms show a match's players before they are in it.
void tour_fill(LobbyView& v) {
  if (!v.tour || !v.tour->b) return;
  for (LobbyView::Room& r : v.rooms) {
    if (r.match < 0 || r.match >= (int)v.tour->b->all.size()) continue;
    const tour::Match& m = v.tour->b->all[(size_t)r.match];
    r.seats.resize(2);
    r.port_kinds.assign(2, 1);
    r.open = false;
    for (int k = 0; k < 2; ++k) {
      LobbyView::Seat& s = r.seats[(size_t)k];
      if (m.who[k] < 0) continue;
      const tour::Entrant& e = v.tour->list[(size_t)m.who[k]];
      if (s.there && s.id == e.id) continue;
      if (s.there && e.ai) { s.name = e.name; continue; }
      s = LobbyView::Seat();
      s.id = e.id; s.name = e.name; s.port = k; s.there = true;
      if (e.ai) { s.character = e.character; s.costume = e.costume; }
      else if (const LobbyView::Player* p = tour_player(v, e.id)) { s.character = p->character; s.costume = p->costume; s.me = p->me; }
    }
  }
}

// ---- the bracket's pages
struct TourPage { bool tree = false; int group = -1; const char* kinds = ""; std::string word; };
std::vector<TourPage> tour_pages(const tour::Bracket& b) {
  std::vector<TourPage> p;
  for (size_t g = 0; g < b.pools.size(); ++g) p.push_back({false, (int)g, "P", b.pools.size() > 1 ? std::string("POOL ") + (char)('A' + g) : std::string("STANDINGS")});
  if (b.set.format == tour::Swiss) p.push_back({false, -1, "P", "STANDINGS"});
  if (b.last >= 0) {
    const bool lost = std::any_of(b.all.begin(), b.all.end(), [](const tour::Match& m) { return m.bracket == 'L'; });
    p.push_back({true, -1, "WFRT", lost ? "WINNERS" : "TOURNAMENT"});
    if (lost) p.push_back({true, -1, "L", "LOSERS"});
  }
  return p;
}
bool on_page(const TourPage& p, const tour::Match& m) { return std::strchr(p.kinds, m.bracket) && (p.tree || p.group < 0 || p.group == m.group); }
TourPage tour_page(const LobbyTourUi& t, const tour::Bracket& b) {
  const std::vector<TourPage> p = tour_pages(b);
  return p[(size_t)std::clamp(t.view, 0, (int)p.size() - 1)];
}
void show_match(LobbyTourUi& t, const tour::Bracket& b, int match) {   // its page, with it chosen
  if (match < 0 || match >= (int)b.all.size()) return;
  const std::vector<TourPage> p = tour_pages(b);
  for (size_t i = 0; i < p.size(); ++i) if (on_page(p[i], b.all[(size_t)match])) { t.view = (int)i; break; }
  if (b.all[(size_t)match].bracket == 'P') t.round = b.all[(size_t)match].round;
  t.sel = match;
}

constexpr float kStepX = 68, kStepY = 72;                        // between lines, between rounds
constexpr float kVX0 = 54, kVX1 = 586, kVY0 = 50, kVY1 = 322;    // the bracket's part of the picture
constexpr float kMidX = 320, kMidY = 186;

const LobbyTourUi::Layout& tour_layout(const LobbyTourUi& t, const tour::Bracket& b, const TourPage& page) {
  LobbyTourUi::Layout& l = t.layout;
  const bool again = b.again >= 0 && !b.all[(size_t)b.again].off;
  std::string key = std::to_string(t.times_serial) + "/" + std::to_string(b.n) + "/" + std::to_string(b.all.size()) + "/" + std::to_string(b.last) + page.kinds + (again ? "+" : "");
  if (l.key == key) return l;
  l = LobbyTourUi::Layout();
  l.key = std::move(key);
  l.of.assign(b.all.size(), -1);
  float next = 0, most_x = 0, most_y = 0;
  const std::function<int(int)> node = [&](int id) -> int {
    const tour::Match& m = b.all[(size_t)id];
    LobbyTourUi::Node q;
    q.match = id;
    for (int i = 0; i < 2; ++i) {
      const tour::Source& s = m.from[i];
      LobbyTourUi::Node::Foot& f = q.foot[i];
      if (s.kind == tour::Source::Winner && std::strchr(page.kinds, b.all[(size_t)s.of].bracket)) {
        const LobbyTourUi::Node& c = l.nodes[(size_t)node(s.of)];
        f.x = c.x; f.y = c.y; f.from = s.of;
      } else {
        f.x = m.bracket == 'F' && i ? q.foot[0].x + 2 : next++;
        f.y = (float)m.round * kStepY;
      }
    }
    q.x = (q.foot[0].x + q.foot[1].x) / 2;
    q.y = (float)(m.round + 1) * kStepY;
    most_x = std::max(most_x, q.foot[1].x);
    most_y = std::max(most_y, q.y);
    l.of[(size_t)id] = (int)l.nodes.size();
    l.nodes.push_back(q);
    return (int)l.nodes.size() - 1;
  };
  if (*page.kinds == 'W') {
    const LobbyTourUi::Node f = l.nodes[(size_t)node(b.last)];
    if (again) {
      LobbyTourUi::Node q = f;
      q.match = b.again;
      for (auto& s : q.foot) { s.y = f.y; s.from = -1; }
      q.y = f.y + kStepY;
      most_y = q.y;
      l.of[(size_t)b.again] = (int)l.nodes.size();
      l.nodes.push_back(q);
    }
    if (b.third >= 0) { next = most_x + 1; node(b.third); }
  } else {
    int last = -1;
    for (const tour::Match& m : b.all) if (m.bracket == 'L') last = m.id;
    if (last >= 0) node(last);
  }
  for (LobbyTourUi::Node& q : l.nodes) {
    q.top = !(q.match == b.last && again);
    for (const LobbyTourUi::Node& o : l.nodes) for (const auto& s : o.foot) if (s.from == q.match) q.top = false;
  }
  l.w = std::max(1.0f, most_x);
  l.h = most_y + kStepY * 0.6f;
  return l;
}

// ---- a match's movements
int climbed(long t) {   // vanilla's: each frame a sixth of the frames so far
  const int n = (int)(t / 6), r = (int)t - n * 6;
  return 3 * n * (n - 1) + n * (r + 1);
}
constexpr int kStop[10] = {30, -20, 15, -12, 10, -8, 6, -4, 2, 1};   // and its shake as they stop (lbl_803B7C80)
const LobbyTourUi::Times& times_of(const LobbyTourUi& t, int match) {
  static const LobbyTourUi::Times none;
  return match >= 0 && match < (int)t.times.size() ? t.times[(size_t)match] : none;
}
bool begun(const LobbyTourUi& t, int match, long now) { const long at = times_of(t, match).at; return at != LobbyTourUi::kNever && now >= at; }
bool shown_done(const LobbyTourUi& t, const tour::Match& m) { return m.win >= 0 && (m.bye || times_of(t, m.id).done != LobbyTourUi::kNever); }
// The winner has reached the middle of the bar (nobody yet: yes, nothing moves).
bool arrived(const LobbyTourUi& t, const tour::Bracket& b, const LobbyTourUi::Node& q, long now) {
  const tour::Match& m = b.all[(size_t)q.match];
  if (m.win < 0) return true;
  if (!shown_done(t, m)) return false;
  const float d = std::fabs(q.foot[m.win].x - q.x) * kStepX;
  return (float)(now - times_of(t, m.id).done) * 2 * std::max(1.0f, d / 90) >= d;
}
// Where an entrant's icon is on their match's line: at its foot, climbing, at the bar, gone on to the middle, or back down.
std::pair<float, float> head_at(const LobbyTourUi& t, const tour::Bracket& b, const LobbyTourUi::Node& q, int i, long now) {
  const tour::Match& m = b.all[(size_t)q.match];
  const LobbyTourUi::Times& w = times_of(t, m.id);
  const LobbyTourUi::Node::Foot& f = q.foot[i];
  const float height = q.y - f.y;
  float x = f.x * kStepX, y = f.y;
  if (w.at != LobbyTourUi::kNever && now >= w.at) {
    const long n = std::min(now - w.at, 1000L);
    const float c = (float)climbed(n);
    if (c < height) y = f.y + c;
    else {
      long k = 0;
      while ((float)climbed(k) < height) ++k;
      y = q.y + (n - k < 10 ? (float)kStop[n - k] * 0.1f : 0);
    }
  }
  if (m.win >= 0 && w.done != LobbyTourUi::kNever) {
    const float n = (float)std::min(now - w.done, 100000L);
    if (m.win == i) {
      const float d = q.x * kStepX - x;
      x += (d < 0 ? -1.0f : 1.0f) * std::min(std::fabs(d), n * 2 * std::max(1.0f, std::fabs(d) / 90));
      y = q.y;
    } else y = std::max(f.y, q.y - n * 2);
  }
  return {x, y};
}
bool not_played(const tour::Match& m) { return m.win >= 0 && !m.bye && !m.drawn && m.games[0] + m.games[1] == 0; }   // somebody left, or didn't come

// ---- choosing a match
template <class In> int first_match(const LobbyView& v, const tour::Bracket& b, const In& in) {
  int mine = -1, ready = -1, last = -1, any = -1;
  for (const tour::Match& m : b.all) {
    if (!in(m)) continue;
    if (any < 0) any = m.id;
    if (m.bye || m.off) continue;
    last = m.id;
    if (!m.ready()) continue;
    if (ready < 0) ready = m.id;
    if (mine < 0 && tour_mine(v, m)) mine = m.id;
  }
  return mine >= 0 ? mine : ready >= 0 ? ready : last >= 0 ? last : any;
}
std::vector<int> round_matches(const tour::Bracket& b, const TourPage& p, int round) {
  std::vector<int> l;
  for (const tour::Match& m : b.all) if (m.bracket == 'P' && on_page(p, m) && m.round == round) l.push_back(m.id);
  return l;
}
int last_round(const tour::Bracket& b, const TourPage& p) {
  int r = 0;
  for (const tour::Match& m : b.all) if (m.bracket == 'P' && on_page(p, m)) r = std::max(r, m.round);
  return r;
}
// The chosen match is one the page shows.
void keep_choice(LobbyTourUi& t, const LobbyView& v) {
  const tour::Bracket& b = *v.tour->b;
  t.view = std::clamp(t.view, 0, (int)tour_pages(b).size() - 1);
  const TourPage p = tour_page(t, b);
  if (p.tree) {
    const LobbyTourUi::Layout& l = tour_layout(t, b, p);
    if (t.sel < 0 || t.sel >= (int)l.of.size() || l.of[(size_t)t.sel] < 0)
      t.sel = first_match(v, b, [&](const tour::Match& m) { return l.of[(size_t)m.id] >= 0; });
  } else {
    t.round = std::clamp(t.round, 0, last_round(b, p));
    if (t.sel < 0 || t.sel >= (int)b.all.size() || !on_page(p, b.all[(size_t)t.sel]) || b.all[(size_t)t.sel].round != t.round)
      t.sel = first_match(v, b, [&](const tour::Match& m) { return on_page(p, m) && m.round == t.round; });
    t.table_top = std::clamp(t.table_top, 0, std::max(0, (int)b.table(p.group).size() - 12));
  }
}
void near_match(LobbyTourUi& t, const tour::Bracket& b, int up, int right) {
  const LobbyTourUi::Layout& l = tour_layout(t, b, tour_page(t, b));
  if (t.sel < 0 || t.sel >= (int)l.of.size() || l.of[(size_t)t.sel] < 0) return;
  const LobbyTourUi::Node& s = l.nodes[(size_t)l.of[(size_t)t.sel]];
  const bool again = b.again >= 0 && l.of[(size_t)b.again] >= 0;
  int to = -1;
  if (up > 0) {
    for (const auto& q : l.nodes) for (const auto& f : q.foot) if (f.from == s.match) to = q.match;
    if (to < 0 && s.match == b.last && again) to = b.again;
  } else if (up < 0) {
    if (s.match == b.again) to = b.last;
    else {
      float best = -1;
      for (const auto& f : s.foot) if (f.from >= 0 && f.y > best) { best = f.y; to = f.from; }
    }
  } else {
    float best = 1e9f;
    for (const auto& q : l.nodes) {
      if ((q.x - s.x) * (float)right <= 0.01f) continue;
      const float d = std::fabs(q.y - s.y) * 3 / kStepY + std::fabs(q.x - s.x);
      if (d < best) { best = d; to = q.match; }
    }
  }
  if (to >= 0) t.sel = to;
}

// ---- what can be done
struct TourButton { enum Kind { Start, Add, Mix, All, Settings, Enter, Out, Results, New } kind; const char* name; };
std::vector<TourButton> tour_buttons(const LobbyView& v) {
  const LobbyTour& t = *v.tour;
  std::vector<TourButton> b;
  if (t.started && t.b && t.b->over) {
    b.push_back({TourButton::Results, "See the results"});
    if (v.owner) b.push_back({TourButton::New, "New tournament"});
  } else if (v.owner) {
    b = {{TourButton::Start, "Start the tournament"}, {TourButton::Add, "Add a Phillip"}};
    b.push_back(t.set.by_hand ? TourButton{TourButton::Mix, "Mix the order"} : TourButton{TourButton::All, "Take everyone in"});
    b.push_back({TourButton::Settings, "Settings"});
  } else if (t.set.by_entering) {
    bool in = false;
    for (const tour::Entrant& e : t.list) in |= !e.sits && tour_local(v, e.id) == 0;
    b.push_back(in ? TourButton{TourButton::Out, "Leave it"} : TourButton{TourButton::Enter, "Enter"});
  }
  return b;
}
// The list as shown: with the player being moved where they would go.
std::vector<int> tour_order(const LobbyUi& u) {
  std::vector<int> o;
  for (size_t i = 0; i < u.view.tour->list.size(); ++i) o.push_back((int)i);
  if (u.tour.moving.empty()) return o;
  const int at = u.view.tour->entrant(u.tour.moving);
  if (at < 0) return o;
  o.erase(o.begin() + at);
  o.insert(o.begin() + std::clamp(u.tour.move_to, 0, (int)o.size()), at);
  return o;
}
enum { WhoMove, WhoChange, WhoOut, WhoIn, WhoSit };
std::vector<std::pair<int, std::string>> who_options(const LobbyUi& u) {
  std::vector<std::pair<int, std::string>> o;
  const LobbyTour& t = *u.view.tour;
  const int at = t.entrant(u.tour.who);
  if (at < 0) return o;
  const tour::Entrant& e = t.list[(size_t)at];
  if (t.set.by_hand && !e.sits) o.push_back({WhoMove, "Move"});
  if (e.ai) { o.push_back({WhoChange, "Change"}); o.push_back({WhoOut, "Take out"}); }
  else o.push_back(e.sits ? std::make_pair((int)WhoIn, std::string("Let them play")) : std::make_pair((int)WhoSit, std::string(tour_local(u.view, e.id) == 0 ? "Sit out" : "Sits out")));
  return o;
}
struct MatchOption { enum Kind { Go, Run, Watch, Win, Undo, Drop } kind; int side; std::string name; };
std::vector<MatchOption> match_options(const LobbyView& v, int match) {
  std::vector<MatchOption> o;
  if (!v.tour || !v.tour->b || match < 0 || match >= (int)v.tour->b->all.size()) return o;
  const LobbyTour& t = *v.tour;
  const tour::Bracket& b = *t.b;
  const tour::Match& m = b.all[(size_t)match];
  if (m.bye || m.off) return o;
  const tour::Call* c = t.call(match);
  const auto ai = [&](int k) { return m.who[k] >= 0 && t.list[(size_t)m.who[k]].ai; };
  const LobbyView::Room* room = nullptr;
  if (c) for (const LobbyView::Room& r : v.rooms) if (r.id == c->room) room = &r;
  if (m.ready() && c && tour_mine(v, m)) o.push_back({MatchOption::Go, 0, "Go to the match"});
  else if (m.ready() && c && room) {
    if (ai(0) && ai(1) && !c->playing && my_match(v, true) < 0) o.push_back({MatchOption::Run, 0, "Play it on this PC"});
    if (room->spectators) o.push_back({MatchOption::Watch, 0, "Watch"});
  }
  for (int i = 0; i < 2 && v.owner && m.ready(); ++i) o.push_back({MatchOption::Win, i, tour_name(t, m.who[i]) + (side_local(v, m, i) == 0 ? " win the set" : " wins the set")});
  if (v.owner && m.win >= 0 && b.may_undo(match)) o.push_back({MatchOption::Undo, 0, "Play it again"});
  for (int i = 0; i < 2 && !b.over; ++i) {
    const int here = side_local(v, m, i);
    if (m.who[i] >= 0 && !b.out(m.who[i]) && (v.owner || here >= 0)) o.push_back({MatchOption::Drop, i, tour_name(t, m.who[i]) + (here == 0 ? " leave" : " leaves")});
  }
  return o;
}
std::string clock_of(int seconds) {
  char s[16];
  std::snprintf(s, sizeof s, "%d:%02d", seconds / 60, seconds % 60);
  return s;
}
int seconds_left(const LobbyView& v, const tour::Call& c) { return c.left < 0 ? -1 : std::max(0, c.left - v.tour_age); }
// The lobby page's top buttons, by kind: 0 the code, 1 Create room, 2 Lobby settings (the owner's), 3 Tournament.
std::vector<int> lobby_tops(const LobbyView& v) {
  std::vector<int> t;
  if (v.tour) t.push_back(3);
  t.push_back(1);
  if (v.owner) t.push_back(2);
  t.push_back(0);
  return t;
}
bool tour_settled(const LobbyAnim& a, int scene) { return a.scene == scene && (a.page == 2 ? a.bz >= 49 && a.bz < 80 : a.bz >= 89); }

// ---- every frame: what has begun and been decided since, the picture's movement, the doors
void tick_tour(LobbyUi& u) {
  LobbyTourUi& t = u.tour;
  LobbyAnim& a = u.anim;
  const LobbyView& v = u.view;
  LobbyTourUi::Kept& kept = LobbyTourUi::kept;
  for (const LobbyView::Player& p : v.players) if (p.character >= 0) t.faces[p.id] = {p.character, p.costume};
  if (!v.tour || !v.tour->b) { t.times.clear(); t.times_serial = -1; t.over_t = 0; return; }
  const LobbyTour& T = *v.tour;
  const tour::Bracket& b = *T.b;
  if (kept.code != v.code || kept.serial != T.serial) {   // first seen: as it is
    kept = LobbyTourUi::Kept();
    kept.code = v.code;
    kept.serial = T.serial;
    for (const tour::Match& m : b.all) kept.seen.push_back(m.win >= 0 ? 1 : 0);
    kept.shown = b.over;
  }
  kept.seen.resize(b.all.size(), 0);
  if (t.times_serial != T.serial) {
    t.times_serial = T.serial;
    t.times.assign(b.all.size(), {});
    t.cam = false;
    for (const tour::Match& m : b.all) {
      if (kept.seen[(size_t)m.id]) t.times[(size_t)m.id] = {LobbyTourUi::kLongAgo, LobbyTourUi::kLongAgo};
      else if (const tour::Call* c = T.call(m.id); c && c->playing) t.times[(size_t)m.id].at = LobbyTourUi::kLongAgo;
    }
  }
  t.times.resize(b.all.size());
  const bool on = tour_settled(a, LobbyAnim::Bracket), show = on && a.t > 30 && t.windows.empty();
  bool all = true;
  for (const tour::Match& m : b.all) {
    LobbyTourUi::Times& w = t.times[(size_t)m.id];
    const tour::Call* c = T.call(m.id);
    if (m.win < 0 || m.bye) {
      if (w.done != LobbyTourUi::kNever || (!c && w.at != LobbyTourUi::kNever)) { w = {}; kept.seen[(size_t)m.id] = 0; }
      if (show && c && c->playing && w.at == LobbyTourUi::kNever) w.at = a.tk;
    } else if (w.done == LobbyTourUi::kNever) {
      if (show) {
        w.done = a.tk;
        if (w.at == LobbyTourUi::kNever) w.at = a.tk - 60;
        w.at = std::min(w.at, a.tk - 60);
        kept.seen[(size_t)m.id] = 1;
      } else all = false;
    }
  }
  if (!b.over) { kept.shown = false; t.over_t = 0; }
  else if (!kept.shown && t.windows.empty() && !u.asking && !u.entering && ((on && all) || tour_settled(a, LobbyAnim::Lobby))) ++t.over_t;
  if (a.scene == LobbyAnim::Bracket || a.scene == LobbyAnim::Champion) {
    keep_choice(t, v);
    const TourPage p = tour_page(t, b);
    if (p.tree && t.sel >= 0) {   // the whole of it, or close to the chosen match, never past its edges
      const LobbyTourUi::Layout& l = tour_layout(t, b, p);
      const LobbyTourUi::Node& s = l.nodes[(size_t)std::max(0, l.of[(size_t)t.sel])];
      const float fit = std::max(0.19f, std::min({1.0f, (kVX1 - kVX0 - 50) / (l.w * kStepX + 40), (kVY1 - kVY0 - 20) / (l.h + 46)}));
      const float z = t.whole || a.scene == LobbyAnim::Champion ? fit : 1, hw = (kVX1 - kVX0) / 2 / z, hh = (kVY1 - kVY0) / 2 / z;
      const auto keep = [](float q, float lo, float hi) { return lo > hi ? (lo + hi) / 2 : std::clamp(q, lo, hi); };
      const float x = keep(s.x * kStepX, -44 + hw, l.w * kStepX + 44 - hw), y = keep(s.y - 18, -46 + hh, l.h + 8 - hh);
      const auto ease = [](float& q, float to, float least) {
        const float d = to - q, step = std::fabs(d) / 7 + least;
        q = std::fabs(d) <= step ? to : q + (d < 0 ? -step : step);
      };
      if (!t.cam) { t.cam = true; t.cx = x; t.cy = y; t.cz = z; }
      else { ease(t.cx, x, 1); ease(t.cy, y, 1); ease(t.cz, z, 0.004f); }
    }
  }
  if (t.door >= 0 && tour_settled(a, LobbyAnim::Port)) {   // GmTou4p model 12: open to 30, then the player steps in (50-69, 30-49 here)
    const tour::Call* c = T.call(t.door);
    const tour::Match* m = t.door < (int)b.all.size() ? &b.all[(size_t)t.door] : nullptr;
    for (int i = 0; i < 2 && c && m && m->who[i] >= 0; ++i) {
      const bool in = c->playing || c->stood[i] || T.list[(size_t)m->who[i]].ai;
      int& f = t.door_f[i];
      if (f < 30) ++f;
      else if (!in) f = 30;
      else if (f < 49) ++f;
    }
    t.door_both = t.door_f[0] >= 49 && t.door_f[1] >= 49 ? t.door_both + 1 : 0;
  }
}
}  // namespace
