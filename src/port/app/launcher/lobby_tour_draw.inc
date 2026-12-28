  // The tournament's pages and windows (part of LobbyPainter, lobby_screen.cpp; docs/lobby-tournament-mode-2026-12-23.md).
  // The bracket is vanilla's (gmtoulib.c): 4.5-wide yellow lines, red along the winner's way, stock icons on the line ends.
  // SPDX-License-Identifier: GPL-2.0-or-later
  static constexpr Col kAi{0.72f, 0.78f, 0.95f}, kLate{1, 0.4f, 0.35f};
  struct Who { bool known = false, ai = false, mine = false, me = false, out = false; std::string name, like; int character = -1, costume = 0; Col col; };
  std::string preset_name(const std::string& id, bool like) const {
    for (const AiPreset& p : m.env_.ai.presets) if (p.id == id) return (like && !p.fighter.empty() ? "Like " : "") + p.name;
    return "Auto";
  }
  Who who_of(const tour::Entrant& e) const {
    Who w;
    w.known = true;
    w.name = e.name;
    w.ai = e.ai;
    if (e.ai) { w.character = e.character; w.costume = e.costume; w.like = preset_name(e.preset, true); w.col = kAi; return w; }
    const int here = tour_local(v, e.id);
    w.me = here == 0;
    w.mine = here >= 0;
    if (const LobbyView::Player* p = tour_player(v, e.id)) { w.character = p->character; w.costume = p->costume; }
    else if (const auto f = u.tour.faces.find(e.id); f != u.tour.faces.end()) { w.character = f->second.first; w.costume = f->second.second; }
    w.col = w.mine ? kGoldC : kW;
    return w;
  }
  Who who_at(int e) const {
    if (e < 0 || e >= (int)v.tour->list.size()) return Who();
    Who w = who_of(v.tour->list[(size_t)e]);
    if (v.tour->b && v.tour->b->out(e)) { w.out = true; w.col = kDim; }
    return w;
  }
  static std::string players_n(int n) { return std::to_string(n) + (n == 1 ? " player" : " players"); }
  // Who comes there: the winner or the loser of another match.
  std::string from_text(const tour::Match& q, int i) const {
    const tour::Source& s = q.from[i];
    if (s.kind != tour::Source::Winner && s.kind != tour::Source::Loser) return "";
    return (s.kind == tour::Source::Winner ? "Winner of " : "Loser of ") + std::to_string(v.tour->b->all[(size_t)s.of].no);
  }
  std::string set_text(const tour::Match& q) const { return kTourSet[std::clamp(v.tour->b->set_of(q), 0, 5)]; }
  bool playing_now(const tour::Match& q) const { const tour::Call* c = v.tour->call(q.id); return q.win < 0 && c && c->playing && begun(u.tour, q.id, a.tk); }
  std::string score_of(const tour::Match& q) const {
    if (q.win < 0) { const tour::Call* c = v.tour->call(q.id); return c ? std::to_string(c->games[0]) + " - " + std::to_string(c->games[1]) : ""; }
    if (q.drawn) return q.win ? "0 - 1" : "1 - 0";
    return std::to_string(q.games[0]) + " - " + std::to_string(q.games[1]);
  }

  // ---- the settings
  Said setup_window() const {
    const LobbyTourUi& t = u.tour;
    const std::vector<TourSetRow> l = tour_rows(t.draft.set);
    const int cur = std::clamp(t.set_row, 1, (int)l.size() - 1), row = l[(size_t)cur].row;
    if (modal(112, 86, 528, 409, "TOURNAMENT")) {
      std::vector<Row> it;
      for (const TourSetRow& r : l) {
        Row q;
        if (r.heading) q.heading = r.heading;
        else if (r.row == TsDone) { q = plain("Done"); q.gold = true; }
        else q = valued(tour_label(r.row), tour_value(t.draft, r.row, phillips_in(u)), tour_steps(r.row));
        it.push_back(q);
      }
      const int top = first_row(cur, 12, (int)it.size());
      rows(130, 510, 125, 21.6f, 0.64f, it, cur, top, 12, 176);
      more(134, 392, top, (int)it.size() - top - 12);
    }
    return {tour_say(t.draft.set, row), {{"A", row == TsPhillips ? "Add" : row == TsDone ? "Done" : "Next"}, {"X", "Defaults"}, {"B", "Done"}}};
  }

  // ---- a Phillip: a fighter, who he plays like, how many
  Said phillip_window() const {
    const LobbyTourUi& t = u.tour;
    const tour::Entrant& d = t.phil;
    const bool change = !d.id.empty();
    int n = 0;
    if (v.tour) n = playing_in(*v.tour);
    for (const LobbyTourUi::Wanted& w : t.pending) n += w.n;
    std::vector<Row> it = {valued("Character", kCharName[d.character], false), valued("Costume", "Costume " + std::to_string(d.costume + 1), true),
                           valued("Plays like", preset_name(d.preset, false), true)};
    if (!change) it.push_back(valued("How many", std::to_string(t.phil_n), true));
    it.push_back(plain(change ? "Done" : t.phil_n > 1 ? "Add them" : "Add him"));
    it.back().gold = true;
    if (modal(100, 110, 540, 372, change ? "CHANGE A PHILLIP" : "ADD A PHILLIP", std::to_string(n) + " / " + std::to_string(tour::kEntrantsMax))) {
      portrait(d.character, d.costume, 114, 142, 166, Col(0.36f, 0.36f, 0.42f));
      text(kCharName[d.character], 112, 334, 0.46f, 0.52f, Tx().box(132).mid().fit());
      text(preset_name(d.preset, true), 112, 352, 0.38f, 0.44f, Tx().box(132).mid().fit().col(kGoldC));
      rows(258, 528, 164, 31, 0.86f, it, t.phil_row, 0, 9, 108);
      const AiPreset* p = nullptr;
      for (const AiPreset& q : m.env_.ai.presets) if (q.id == d.preset) p = &q;
      const bool any = !p || p->id == "*", basic = p && p->id == "@basic", pro = p && !p->fighter.empty();
      const bool none = !any && !basic && !pro && std::find(std::begin(kNoLevel), std::end(kNoLevel), d.character) != std::end(kNoLevel);
      const std::string one = none ? std::string("No AI plays ") + kCharName[d.character] + " at this level." : any ? "The best AI for each opponent." : basic ? "Learned from people only. Weaker." :
                              pro ? "Learned to play like " + p->name + "." : "One AI, 196 MB, for this level.";
      text(one, 260, 330, 0.38f, 0.44f, Tx().box(266).mid().fit().col(none ? kLate : kGreyC));
      text(none ? "Melee's Level 9 CPU plays for him." : "The PC that plays him downloads it.", 260, 348, 0.38f, 0.44f, Tx().box(266).mid().fit().col(none ? kLate : kGreyC));
    }
    return {"Choose who he is.", {{"A", t.phil_row == 0 ? "Characters" : t.phil_row == (int)it.size() - 1 ? "Done" : "Next"}, {"START", change ? "Done" : "Add"}, {"B", "Back"}}};
  }

  // ---- the entrants
  void summary(float x0, float x1, float y0) const {
    const LobbyTour& T = *v.tour;
    const tour::Settings& s = T.set;
    const int n = playing_in(T);
    const bool lose_twice = s.format == tour::Double || (s.format == tour::Pools && !s.after_single);
    std::vector<std::pair<std::string, std::string>> l = {{"Format", kFormatName[s.format]}};
    if (s.format == tour::Swiss) l.push_back({"Rounds", std::to_string(swiss_rounds(std::max(2, n), s))});
    if (s.format == tour::Pools) l.push_back({"Pools", std::to_string(pools_of(n, s)) + ", " + std::to_string(s.advance) + " go on"});
    l.push_back({"Matches", n < tour::minimum(s) ? std::string("-") : (lose_twice ? "About " : "") + std::to_string(tour_matches(n, s))});
    l.push_back({"Set", kTourSet[s.set]});
    if (s.from && tour::knocks_out(s)) l.push_back({"From top " + std::to_string(s.from), kTourSet[s.longer]});
    l.push_back({"Rules", T.rules_name});
    l.push_back({"At once", s.at_once ? std::to_string(s.at_once) + (s.at_once > 1 ? " matches" : " match") : "Every match"});
    l.push_back({"Seeding", s.by_hand ? "By hand" : "Random"});
    for (size_t i = 0; i < l.size(); ++i) {
      const float y = y0 + (float)i * 18;
      text(l[i].first, x0, y, 0.4f, 0.46f, Tx().box(86).fit().col(kGreyC));
      text(l[i].second, x0 + 90, y, 0.42f, 0.48f, Tx().box(x1 - x0 - 90).right().fit());
    }
  }
  std::string owner_name() const {
    for (const LobbyView::Player& p : v.players) if (p.owner) return p.name;
    return "the owner";
  }
  std::string entrants_say() const {
    const LobbyTour& T = *v.tour;
    if (!u.tour.moving.empty()) return "Choose the new place.";
    if (T.started) return "The tournament is over.";
    if (playing_in(T) < tour::minimum(T.set)) return "It needs " + std::to_string(tour::minimum(T.set)) + " players.";
    if (!v.owner) {
      for (const tour::Entrant& e : T.list) if (!e.sits && tour_local(v, e.id) == 0) return "You are in.";
      return T.set.by_entering ? "Enter the tournament?" : "You sit this one out.";
    }
    return !u.tour.on_list ? "Set up the tournament." : T.set.by_hand ? "First seed on top." : "Who plays?";
  }
  void entrants_page() const {
    if (!v.tour) return;
    const LobbyTour& T = *v.tour;
    const LobbyTourUi& t = u.tour;
    constexpr int kShown = 13;
    const std::vector<int> order = tour_order(u);
    const int n = (int)order.size();
    if (window(54, 86, 334, 409, "ENTRANTS", players_n(playing_in(T)), a.win)) {
      int& top = const_cast<LobbyTourUi&>(t).top;
      if (t.row < top) top = t.row;
      if (t.row >= top + kShown) top = t.row - kShown + 1;
      top = std::clamp(top, 0, std::max(0, n - kShown));
      int seed = 0;
      float at = -1;
      for (int i = 0; i < n && i < top + kShown; ++i) {
        const tour::Entrant& e = T.list[(size_t)order[(size_t)i]];
        if (!e.sits) ++seed;
        if (i < top) continue;
        const float y = 121 + (float)(i - top) * 20.3f;
        const Who w = who_of(e);
        const bool numbered = T.set.by_hand || T.started;
        k.rect(c, 62, y - 9.4f, 326, y + 9.4f, !t.moving.empty() && e.id == t.moving ? Col(0.36f, 0.26f, 0.05f, 0.95f) : Col(0, 0, 0, 0.72f));
        text(e.sits ? "-" : numbered ? std::to_string(seed) : "?", 64, y, 0.4f, 0.46f, Tx().box(24).mid().col(e.sits ? kDim : numbered ? kGoldC : kGreyC));
        stock(w.character, w.costume, 92, y, 17, e.sits ? 0.45f : 1.0f);
        text(w.name, 115, y, 0.44f, 0.5f, Tx().box(94).fit().col(e.sits ? kDim : w.col));
        const LobbyView::Player* p = tour_player(v, e.id);
        const std::string kind = e.sits ? "Sits out" : e.ai ? std::string(kCharName[std::clamp(e.character, 0, 25)]) + ", " + w.like : w.me ? "You" : w.mine ? "This PC" : p && p->status == 5 ? "Away" : "";
        text(kind, 212, y, 0.36f, 0.42f, Tx().box(108).right().fit().col(kGreyC));
        if (t.on_list && t.row == i) at = y;
      }
      if (at > 0) cursor(62, at - 9.4f, 326, at + 9.4f);
      more(66, 396, top, n - top - kShown);
      if (!n) text("Nobody yet.", 62, 220, 0.5f, 0.56f, Tx().box(264).mid().col(kGreyC));
    }
    const std::vector<TourButton> b = tour_buttons(v);
    const bool low = !v.owner && !T.started;
    if (window(340, 86, 586, low ? 330 : 272, "FORMAT", "", a.win)) summary(352, 574, 121);
    for (size_t i = 0; i < b.size(); ++i) {
      if (a.win <= (int)i * 3 + 4) break;
      Row r = plain(b[i].name);
      r.gold = i == 0;
      rows(340, 586, low ? 350 : 290 + (float)i * 31, 30, 0.86f, {r}, !t.on_list && t.button == (int)i ? 0 : -1, 0, 1);
    }
    if (low) {
      if (!T.set.by_entering) text("Everyone here plays.", 344, 350, 0.44f, 0.5f, Tx().box(238).mid().col(kGreyC));
      text("Waiting for " + owner_name() + " to start it.", 344, 392, 0.38f, 0.44f, Tx().box(238).mid().fit().col(kGreyC));
    }
    if (!notice(false)) header(entrants_say());
  }
  Said entrant_window() const {
    const std::vector<std::pair<int, std::string>> o = who_options(u);
    const int at = v.tour ? v.tour->entrant(u.tour.who) : -1;
    if (at < 0 || o.empty()) return {};
    const float h = 38 + (float)o.size() * 26, y = std::min(395 - h, std::max(100.0f, 121 + (float)(u.tour.row - u.tour.top) * 20.3f));
    if (modal(150, y, 350, y + h, v.tour->list[(size_t)at].name)) {
      std::vector<Row> it;
      for (const auto& q : o) it.push_back(plain(q.second));
      rows(162, 338, y + 40, 26, 0.74f, it, u.tour.who_row, 0, 9);
    }
    return {entrants_say(), {{"A", "Choose"}, {"B", "Back"}}};
  }

  // ---- a match's two players, side by side
  void duo(const tour::Match& q, float x0, float x1, float y, float s) const {
    const float w = (x1 - x0) / 2;
    for (int i = 0; i < 2; ++i) {
      const float left = x0 + w * (float)i;
      const Who p = who_at(q.who[i]);
      if (!p.known) { text(from_text(q, i), left + 6, y, 0.42f, 0.48f, Tx().box(w - 12).mid().fit().col(kGreyC)); continue; }
      face(p.character, p.costume, left + w / 2, y, s);
      text(p.name, left + 6, y + 36 * s + 9, 0.625f * s, 0.7f * s, Tx().box(w - 12).mid().fit().col(p.mine ? kGoldC : kW));
    }
    text("VS", x0, y, 0.5f, 0.56f, Tx().box(x1 - x0).mid().col(kGreyC));
  }
  Said called_window() const {
    const LobbyTour& T = *v.tour;
    const tour::Call* call = T.b ? T.call(u.tour.match) : nullptr;
    if (!call) return {};
    const tour::Match& q = T.b->all[(size_t)u.tour.match];
    if (modal(150, 120, 490, 366, "YOUR MATCH", "")) {
      text(T.b->round_name(q), 260, 132, 0.42f, 0.46f, Tx().box(218).right().fit().col(Col(0.8f, 0.8f, 0.84f)));
      duo(q, 164, 476, 184, 0.9f);
      text(set_text(q) + ", " + T.rules_name, 166, 253, 0.42f, 0.48f, Tx().box(308).mid().fit());
      const int left = seconds_left(v, *call);
      text(left >= 0 ? "Be there in " + clock_of(left) + ", or you lose the set." : "Go when you are ready.", 166, 273, 0.38f, 0.44f, Tx().box(308).mid().fit().col(left >= 0 && left < 30 ? kLate : kGreyC));
      Row go = plain("Go to the match");
      go.gold = true;
      rows(200, 440, 304, 30, 0.84f, {go, plain("Not yet")}, u.tour.called_row, 0, 2);
    }
    return {"Your match is ready.", {{"A", "Choose"}, {"B", "Not yet"}}};
  }

  // ---- the doors of a match (vanilla's TOURNAMENT BATTLE)
  void battle_page() const {
    if (!v.tour || !v.tour->b || u.tour.door < 0 || u.tour.door >= (int)v.tour->b->all.size()) return;
    const tour::Bracket& b = *v.tour->b;
    const tour::Match& q = b.all[(size_t)u.tour.door];
    k.title(c, "TOURNAMENT BATTLE", 320, TourKit::py(20), (float)a.title / 51);
    for (int i = 0; i < 2; ++i) {
      const float x = i ? 13.0f : -13.0f, X = TourKit::px(x);
      const Who w = who_at(q.who[i]);
      const int st = u.tour.door_f[i];
      const float ci = w.ai ? 4.0f : (float)i;
      Play door;
      door.frame((float)(st <= 30 ? st : std::min(69, st + 20))).at(x, -2.5f);
      door.mesh_f = {{1, 0, ci}, {2, 0, ci}, {5, 0, ci}};
      door.hide = {13};
      k.draw(c, 4, 12, door);
      if (st < 22) continue;
      k.draw(c, 4, 9, Play().frame(ci).at(x + 0.3f, 10.1f, 0.1f));
      if (w.character >= 0) {
        emblem(w.character, X + 9, TourKit::py(3.4f), 86, Col(0.2f, 0.2f, 0.2f));
        const float f = (float)face_frame(w.character, w.costume);
        Play fp;
        fp.frame(f).at(x - 2.8f, 4.3f, 0.1f);
        fp.joint_f = {{1, 0.0f}, {2, f}};
        k.draw(c, 4, 4, fp);
      } else logo(X, TourKit::py(4.3f), 46);
      text(w.name, X - 36, TourKit::py(-0.45f), 0.5f, 0.72f, Tx().box(76).mid().fit().col(w.mine ? kGoldC : kW));
      if (w.ai) text(w.like, X - 36, TourKit::py(-4.6f), 0.42f, 0.5f, Tx().box(76).mid().fit().col(kGoldC));
      else if (st <= 30 && w.mine) k.draw(c, 4, 8, Play().frame((float)a.spin).at(x, -2.5f));
      else if (st <= 30) text("Coming", X - 36, TourKit::py(-4.6f), 0.42f, 0.5f, Tx().box(76).mid().col(kGreyC));
    }
    const float l = TourKit::px(-6.5f), w = TourKit::px(6.5f) - l;
    text(b.round_name(q), l + 2, TourKit::py(3), 0.4f, 0.46f, Tx().box(w - 4).mid().fit().col(kGoldC));
    text(set_text(q), l + 2, TourKit::py(0.8f), 0.4f, 0.46f, Tx().box(w - 4).mid().fit());
    text("VS", l, TourKit::py(-3), 0.8f, 0.9f, Tx().box(w).mid());
    const tour::Call* call = v.tour->call(q.id);
    const int left = call && !call->playing ? seconds_left(v, *call) : -1;
    if (left >= 0) text(clock_of(left), l + 2, TourKit::py(-6.2f), 0.44f, 0.5f, Tx().box(w - 4).mid().col(left < 30 ? kLate : kGreyC));
  }

  // ---- the bracket
  void label(const std::string& s, float x, float y, float size, const Col& col, float most) const {
    if (s.empty()) return;
    const float w = std::min(most, wide(s, size));
    k.rect(c, x - w / 2 - 2, y - 6.5f, x + w / 2 + 2, y + 6.5f, Col(0, 0, 0, 0.8f));
    text(s, x - most / 2, y, size, size * 1.16f, Tx().box(most).mid().fit().col(col));
  }
  void tree(const TourPage& page) const {
    const LobbyTourUi& t = u.tour;
    const tour::Bracket& b = *v.tour->b;
    const LobbyTourUi::Layout& l = tour_layout(t, b, page);
    if (l.nodes.empty() || !t.cam) return;
    const float z = t.cz, w = std::max(1.6f, 4.5f * z);
    const auto X = [&](float x) { return kMidX + (x - t.cx) * z; };
    const auto Y = [&](float y) { return kMidY - (y - t.cy) * z; };
    const auto seen = [&](const LobbyTourUi::Node& q) {
      const float low = std::min(q.foot[0].y, q.foot[1].y);
      return X(q.foot[1].x * kStepX) > kVX0 - 40 && X(q.foot[0].x * kStepX) < kVX1 + 40 && Y(low) > kVY0 - 40 && Y(q.y + kStepY * 0.5f) < kVY1 + 40;
    };
    const auto up = [&](float x, float y0, float y1, const Col& col) { k.rect(c, X(x) - w / 2, Y(std::max(y0, y1)) - w / 2, X(x) + w / 2, Y(std::min(y0, y1)) + w / 2, col); };
    const auto across = [&](float x0, float x1, float y, const Col& col) { k.rect(c, X(std::min(x0, x1)) - w / 2, Y(y) - w / 2, X(std::max(x0, x1)) + w / 2, Y(y) + w / 2, col); };
    c.set_clip(kVX0, kVY0, kVX1, kVY1);
    const Col yellow(1, 1, 0), red(1, 0, 0);
    for (int pass = 0; pass < 2; ++pass)   // the winners' way over everything
      for (const LobbyTourUi::Node& q : l.nodes) {
        if (!seen(q)) continue;
        const tour::Match& g = b.all[(size_t)q.match];
        const float cx = q.x * kStepX;
        if (!pass) {
          for (const auto& f : q.foot) up(f.x * kStepX, f.y, q.y, yellow);
          across(q.foot[0].x * kStepX, q.foot[1].x * kStepX, q.y, yellow);
          if (q.top) up(cx, q.y, q.y + kStepY * 0.5f, yellow);
        } else if (g.win >= 0 && shown_done(t, g) && arrived(t, b, q, a.tk)) {
          const auto& f = q.foot[g.win];
          up(f.x * kStepX, f.y, q.y, red);
          across(f.x * kStepX, cx, q.y, red);
          if (q.top) up(cx, q.y, q.y + kStepY * 0.5f, red);
        }
      }
    const bool big = z > 0.72f;
    const float hs = std::max(13.0f, 27 * z);
    for (const LobbyTourUi::Node& q : l.nodes) {
      if (!seen(q)) continue;
      const tour::Match& g = b.all[(size_t)q.match];
      const float cx = X(q.x * kStepX), cy = Y(q.y);
      const bool done = g.win >= 0 && shown_done(t, g) && arrived(t, b, q, a.tk), now = playing_now(g);
      if (big && !g.bye) {
        const tour::Call* call = v.tour->call(g.id);
        if (done && not_played(g)) label("Didn't play", cx, cy - 14, 0.38f, kGreyC, 70);
        else if (now) label(score_of(g), cx, cy - 14, 0.5f, kW, 70);
        else if (!done) label(call && g.win < 0 ? "Ready" : std::to_string(g.no), cx, cy + 14, 0.38f, call && g.win < 0 ? kGreen : kGreyC, 70);
        else if (!g.drawn)
          for (int i = 0; i < 2; ++i) label(std::to_string(g.games[i]), X(q.foot[i].x * kStepX) + (i ? -15.0f : 15.0f), cy - 11, 0.4f, g.win == i ? Col(1, 0.45f, 0.4f) : kGreyC, 16);
      }
      for (int i = 0; i < 2; ++i) {
        const auto& f = q.foot[i];
        if (g.who[i] < 0) {
          if (big && f.from < 0) label(from_text(g, i), X(f.x * kStepX), Y(f.y) + 7, 0.32f, kGreyC, 62);
          continue;
        }
        if (f.from >= 0) {   // still on their way in the match before
          const LobbyTourUi::Node& o = l.nodes[(size_t)l.of[(size_t)f.from]];
          if (!shown_done(t, b.all[(size_t)f.from]) || !arrived(t, b, o, a.tk)) continue;
        }
        if (g.win == i && done && !q.top) continue;   // gone on
        const Who p = who_at(g.who[i]);
        const std::pair<float, float> h = head_at(t, b, q, i, a.tk);
        const float x = X(h.first), y = g.win == i && done ? Y(q.y + kStepY * 0.5f) : Y(h.second);
        stock(p.character, p.costume, x - hs / 2, y, hs);
        if (big) label(p.name, x, y + 20, 0.38f, p.col, 62);
      }
    }
    c.clear_clip();
    if (a.scene != LobbyAnim::Bracket || t.sel < 0 || t.sel >= (int)l.of.size() || l.of[(size_t)t.sel] < 0) return;
    const LobbyTourUi::Node& s = l.nodes[(size_t)l.of[(size_t)t.sel]];
    const float sy = Y(s.y), x0 = std::max(kVX0 + 2, X(s.foot[0].x * kStepX) - hs * 0.8f), x1 = std::min(kVX1 - 2, X(s.foot[1].x * kStepX) + hs * 0.8f);
    const float y0 = std::max(kVY0 + 2, sy - hs * 0.75f), y1 = std::min(kVY1 - 2, std::max(y0 + 20, Y(std::min(s.foot[0].y, s.foot[1].y)) + (big ? 30.0f : hs * 0.7f)));
    if (x1 > x0 && y1 > y0) cursor(x0, y0, x1, y1);
  }
  // A page of standings: a pool, a round robin, a Swiss tournament; a round's matches beside it.
  void standings(const TourPage& page) const {
    const LobbyTourUi& t = u.tour;
    const tour::Bracket& b = *v.tour->b;
    const std::vector<tour::Bracket::Row> l = b.table(page.group);
    constexpr int kShown = 12, kGames = 7;
    const int n = (int)l.size(), on = b.set.format == tour::Pools ? b.set.advance : 0;
    if (window(54, 50, 322, kVY1, page.word, players_n(n), a.win)) {
      text("W - L", 218, 82, 0.32f, 0.37f, Tx().box(44).mid().col(kGreyC));
      text("Games", 262, 82, 0.32f, 0.37f, Tx().box(50).mid().col(kGreyC));
      const int top = std::clamp(t.table_top, 0, std::max(0, n - kShown));
      for (int i = top; i < n && i < top + kShown; ++i) {
        const tour::Bracket::Row& r = l[(size_t)i];
        const float y = 97 + (float)(i - top) * 17.3f;
        const Who p = who_at(r.who);
        k.rect(c, 62, y - 8, 314, y + 8, i < on ? Col(0.05f, 0.16f, 0.05f, 0.85f) : Col(0, 0, 0, 0.72f));
        text(std::to_string(i + 1), 64, y, 0.4f, 0.46f, Tx().box(22).mid().col(i ? kGreyC : kGoldC));
        stock(p.character, p.costume, 90, y, 15, p.out ? 0.4f : 1.0f);
        text(p.name, 110, y, 0.42f, 0.48f, Tx().box(104).fit().col(p.col));
        text(std::to_string(r.won) + " - " + std::to_string(r.lost), 218, y, 0.42f, 0.48f, Tx().box(44).mid());
        text(p.out ? std::string("Left") : std::to_string(r.games_won) + " - " + std::to_string(r.games_lost), 264, y, 0.38f, 0.44f, Tx().box(48).mid().fit().col(kGreyC));
      }
      more(66, 313, top, n - top - kShown);
      if (n <= kShown && on) text("Green: goes on to the bracket", 66, 313, 0.32f, 0.36f, Tx().col(kGreen));
      else if (n <= kShown && b.set.format == tour::Swiss) text("Level: whose opponents won more is ahead", 66, 313, 0.32f, 0.36f, Tx().box(244).fit().col(kGreyC));
    }
    const int last = last_round(b, page), rounds = b.set.format == tour::Swiss ? b.rounds : last + 1;
    if (!window(328, 50, 586, kVY1, "ROUND " + std::to_string(t.round + 1) + " OF " + std::to_string(rounds), "", a.win)) return;
    const std::vector<int> g = round_matches(b, page, t.round);
    const int at = (int)(std::find(g.begin(), g.end(), t.sel) - g.begin()), top = std::clamp(at - 3, 0, std::max(0, (int)g.size() - kGames));
    for (int i = top; i < (int)g.size() && i < top + kGames; ++i) {
      const tour::Match& q = b.all[(size_t)g[(size_t)i]];
      const float y = 93 + (float)(i - top) * 32.5f;
      const tour::Call* call = v.tour->call(q.id);
      const bool now = playing_now(q);
      k.rect(c, 336, y - 14, 578, y + 14, Col(0, 0, 0, 0.72f));
      for (int s = 0; s < 2; ++s) {
        const Who p = who_at(q.who[s]);
        const bool lost = q.win >= 0 && q.win != s;
        if (!p.known) { text("Free round", 470, y, 0.36f, 0.42f, Tx().box(104).right().col(kGreyC)); continue; }
        stock(p.character, p.costume, s ? 560.0f : 338.0f, y, 16, lost ? 0.45f : 1.0f);
        Tx o = Tx().box(78).fit().col(lost ? kDim : p.col);
        if (s) o.right();
        text(p.name, s ? 478.0f : 358.0f, y, 0.4f, 0.46f, o);
      }
      if (!q.bye) {
        const std::string s = q.win >= 0 ? (not_played(q) ? std::string("Left") : score_of(q)) : now ? score_of(q) : call ? "Ready" : "Next";
        text(s, 436, y, 0.4f, 0.46f, Tx().box(42).mid().fit().col(q.win >= 0 ? kW : now || call ? kGreen : kGreyC));
      }
      if (q.id == t.sel && a.scene == LobbyAnim::Bracket) cursor(336, y - 14, 578, y + 14);
    }
    more(334, 313, top, (int)g.size() - top - kGames);
    if (last > 0) arrows(552, 570, 62, true, a.arrow_l > 0, a.arrow_r > 0);
  }
  void match_info() const {
    const tour::Bracket& b = *v.tour->b;
    if (u.tour.sel < 0 || u.tour.sel >= (int)b.all.size()) return;
    const tour::Match& q = b.all[(size_t)u.tour.sel];
    if (!window(54, 328, 586, 409, q.bye ? "FREE ROUND" : "MATCH " + std::to_string(q.no), "", a.win)) return;
    std::string set = set_text(q);
    set[0] = (char)std::tolower((unsigned char)set[0]);
    text(b.round_name(q) + ", " + set, 160, 340, 0.38f, 0.44f, Tx().box(416).right().fit().col(kGreyC));
    const bool done = q.win >= 0 && shown_done(u.tour, q);   // the result isn't told before the bracket has shown it
    for (int i = 0; i < 2; ++i) {
      const float x = i ? 412.0f : 62.0f;
      const Who p = who_at(q.who[i]);
      const auto put = [&](const std::string& s, float at, float y, float w, float sx, float sy, const Col& col) {
        Tx o = Tx().box(w).fit().col(col);
        if (i) o.right();
        text(s, at, y, sx, sy, o);
      };
      if (!p.known) { if (!q.bye) put(from_text(q, i), x + 6, 380, 154, 0.44f, 0.5f, kGreyC); continue; }
      const bool lost = done && q.win != i;
      const Col grey(0.4f, 0.4f, 0.42f);
      face(p.character, p.costume, i ? x + 142 : x + 24, 380, 0.5f, lost ? &grey : nullptr);
      put(p.name, i ? x : x + 48, 374, 118, 0.52f, 0.58f, lost ? kDim : p.col);
      put(p.ai ? p.like : lost ? std::string() : done ? "Won" : "", i ? x : x + 48, 391, 118, 0.36f, 0.42f, kGoldC);
    }
    const tour::Call* call = v.tour->call(q.id);
    const bool now = playing_now(q), large = (done && !not_played(q) && !q.drawn && !q.bye) || now;
    const std::string s = q.bye ? "Nobody to play" : done ? (not_played(q) ? std::string("Not played") : q.drawn ? "Decided" : score_of(q)) : now ? score_of(q) : call ? "Ready" : q.ready() ? "Waits for a room" : "Not yet";
    text(s, 234, 373, large ? 0.8f : 0.5f, large ? 0.86f : 0.56f, Tx().box(172).mid().fit());
    if (done || q.bye || !call) return;
    const int left = seconds_left(v, *call);
    text(now ? std::string("Playing") : tour_mine(v, q) && left >= 0 ? "Be there in " + clock_of(left) : "They are on their way", 234, 394, 0.36f, 0.42f, Tx().box(172).mid().fit().col(kGreen));
  }
  void bracket_page() const {
    if (!v.tour || !v.tour->b) return;
    const tour::Bracket& b = *v.tour->b;
    const std::vector<TourPage> all = tour_pages(b);
    const int at = std::clamp(u.tour.view, 0, (int)all.size() - 1);
    const TourPage& page = all[(size_t)at];
    if (page.tree) { k.title(c, page.word, 320, TourKit::py(20), (float)a.title / 51); tree(page); }
    else standings(page);
    match_info();
    if (all.size() > 1) {
      std::string next = all[(size_t)(at + 1) % all.size()].word;
      for (char& ch : next) ch = (char)std::tolower((unsigned char)ch);
      text(!page.tree && next.compare(0, 4, "pool") == 0 ? std::string("L / R: next pool") : "L / R: " + next, 430, 40, 0.34f, 0.4f, Tx().box(150).right().col(kGoldC));
    }
  }

  // ---- places, now or at the end
  Said places_window() const {
    const tour::Bracket& b = *v.tour->b;
    const std::vector<std::pair<int, int>> done = b.places();
    std::vector<std::pair<int, int>> l;   // those still in first
    std::vector<char> placed((size_t)b.n, 0);
    for (const auto& p : done) placed[(size_t)p.first] = 1;
    for (int e = 0; e < b.n; ++e) if (!placed[(size_t)e]) l.push_back({e, 0});
    l.insert(l.end(), done.begin(), done.end());
    const bool two = b.n > 16;
    const int top = u.tour.places_top * 16;
    if (modal(two ? 60 : 170, 60, two ? 580 : 470, 409, b.over ? "FINAL PLACES" : "PLACES SO FAR", players_n(b.n))) {
      more(74, 400.5f, top, (int)l.size() - top - 32);
      for (int i = 0; i < 32 && top + i < (int)l.size(); ++i) {
        const auto [e, place] = l[(size_t)(top + i)];
        const float x = (two ? 70.0f : 184.0f) + (float)(i / 16) * 255, w = two ? 245.0f : 272.0f, y = 93 + (float)(i % 16) * 19.4f;
        const Who p = who_at(e);
        k.rect(c, x, y - 9, x + w, y + 9, place == 1 ? Col(0.3f, 0.22f, 0.03f, 0.9f) : Col(0, 0, 0, 0.72f));
        text(place ? std::to_string(place) : "-", x + 2, y, 0.44f, 0.5f, Tx().box(28).mid().col(place == 1 ? kGoldC : place ? kW : kGreyC));
        stock(p.character, p.costume, x + 34, y, 16);
        text(p.name, x + 56, y, 0.44f, 0.5f, Tx().box(106).fit().col(p.mine ? kGoldC : kW));
        text(p.out ? "Left" : place ? "" : "Still in", x + 166, y, 0.36f, 0.42f, Tx().box(w - 174).right().col(kGreyC));
      }
    }
    Hints h;
    if (b.n > 32) h.push_back({"Up / Down", "More"});
    h.push_back({"B", "Back"});
    return {"Places.", h};
  }
  Said match_window() const {
    const std::vector<MatchOption> o = match_options(v, u.tour.match);
    if (o.empty()) return {};
    const tour::Match& q = v.tour->b->all[(size_t)u.tour.match];
    const float h = 112 + (float)o.size() * 27, y = std::max(56.0f, 226 - h / 2);
    if (modal(170, y, 470, y + h, "MATCH " + std::to_string(q.no))) {
      text(v.tour->b->round_name(q), 280, y + 12, 0.42f, 0.46f, Tx().box(178).right().fit().col(Col(0.8f, 0.8f, 0.84f)));
      duo(q, 182, 458, y + 54, 0.66f);
      std::vector<Row> it;
      for (const MatchOption& x : o) { it.push_back(plain(x.name)); it.back().gold = x.kind <= MatchOption::Watch; }
      rows(190, 450, y + 108, 27, 0.76f, it, u.tour.match_row, 0, 9);
    }
    return {"This match.", {{"A", "Choose"}, {"B", "Back"}}};
  }

  // ---- the champion: vanilla's, over the finished bracket (GmTou3p model 0's third animation; its joint 1 carries the emblem)
  void champion_page() const {
    if (!v.tour || !v.tour->b) return;
    const tour::Bracket& b = *v.tour->b;
    const TourPage page = tour_page(u.tour, b);
    if (page.tree) tree(page);
    else { standings(page); k.rect(c, 47, 47, 593, 413, Col(0, 0, 0.02f, 0.72f)); }
    const int t = a.t - 12;
    if (t < 0 || !b.over) return;
    const Who w = who_at(b.champion());
    const float f = (float)std::min(110, t);
    const Mtx34 j = k.joint_at(3, 0, 1, f, 2);
    emblem(w.character, TourKit::px(j.m[0][3]), TourKit::py(j.m[1][3] + 5), 86 * 1.05f * std::hypot(j.m[0][0], j.m[1][0], j.m[2][0]), Col(1, 0.6f, 0.12f, 0.42f));
    Play p;
    p.frame(f).take(2).at(0, 5, 0);
    p.fog = false;
    k.draw(c, 3, 0, p);
    if (t > 84) text(w.name, 248, 252, 0.82f * std::min(1.0f, (float)(t - 84) / 14), 0.95f, Tx().box(144).mid().fit());
  }

  // ---- what the buttons do on these pages
  Hints tour_hints() const {
    if (!v.tour) return {};
    const LobbyTourUi& t = u.tour;
    if (a.scene == LobbyAnim::Champion) return {{"A", a.t > 125 ? "Final places" : "Skip"}};
    if (u.entering) return {{"B", "Cancel"}};
    if (a.scene == LobbyAnim::Entrants) {
      if (!t.moving.empty()) return {{"A", "Put here"}, {"B", "Put back"}};
      const bool open = !v.tour->started;
      Hints h;
      if (!t.on_list) { if (!tour_buttons(v).empty()) h.push_back({"A", "Select"}); }
      else if (open && v.owner) h.push_back({"A", "Choose"});
      else if (open && v.tour->set.by_entering && t.row < (int)v.tour->list.size() && tour_local(v, v.tour->list[(size_t)t.row].id) >= 0) h.push_back({"A", v.tour->list[(size_t)t.row].sits ? "Enter" : "Sit out"});
      if (t.on_list && v.owner && open && v.tour->set.by_hand) h.push_back({"X", "Move"});
      if (v.owner && open) h.push_back({"START", "Start"});
      h.push_back({"B", "Lobby"});
      return h;
    }
    if (!v.tour->b) return {};
    Hints h = {{"A", "Match"}, {"X", "Places"}};
    if (tour_page(t, *v.tour->b).tree) h.push_back({"Y", t.whole ? "Closer" : "Whole view"});
    if (v.tour->b->over) h.push_back({"START", "Champion"});
    h.push_back({"B", "Lobby"});
    return h;
  }
