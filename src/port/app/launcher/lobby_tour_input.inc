// The tournament's screens, their buttons (part of lobby_screen.cpp; the look and the words: docs/lobby-tournament-mode-2026-12-23.md).
// SPDX-License-Identifier: GPL-2.0-or-later

void Menu::tour_note(const std::string& s, bool bad) {
  LobbyUi& u = *lobby_;
  u.note = s; u.note_until = u.time + 3.0; u.note_bad = bad;
  if (bad && env_.sound) env_.sound(kSoundError);
}

// The settings window: over Create lobby or Lobby settings (they go with the lobby's), or over Entrants (sent as it closes).
void Menu::tour_setup_open() {
  LobbyUi& u = *lobby_;
  LobbyTourUi& t = u.tour;
  if (!u.presets_loaded) { u.presets_loaded = true; if (env_.lobby.load_presets) u.preset_store = env_.lobby.load_presets(); }
  if (u.view.tour && u.view.tour->started) { tour_note(u.view.tour->going() ? "The tournament has started." : "Start a new tournament first.", true); return; }
  if (u.screen == LobbyUi::Create && u.draft.tour) t.draft = *u.draft.tour;
  else {
    t.draft = LobbyTourChoice();
    if (u.view.tour) { t.draft.set = u.view.tour->set; t.draft.rules_name = u.view.tour->rules_name; }
  }
  t.rules_set = !u.view.tour || (u.screen == LobbyUi::Create && u.draft.tour && !u.draft.tour->rules_name.empty());
  if (t.draft.rules_name.empty()) t.draft.rules_name = u.view.tour ? u.view.tour->rules_name : "Standard";
  t.set_row = 1;
  t.windows.push_back(LobbyTourUi::Setup);
  if (env_.sound) env_.sound(kSoundSelect);
}

// The lobby page's Tournament button: the entrants, or the bracket while it goes on.
void Menu::tour_open() {
  LobbyUi& u = *lobby_;
  LobbyTourUi& t = u.tour;
  if (!u.view.tour) return;
  t.windows.clear();
  t.moving.clear();
  t.on_list = false;
  t.button = 0;
  t.page = LobbyTourUi::Entrants;
  if (u.view.tour->going()) {
    t.page = LobbyTourUi::Bracket;
    t.whole = false;
    t.sel = -1;
    show_match(t, *u.view.tour->b, my_match(u.view, false));
  }
  t.cam = false;
  if (env_.sound) env_.sound(kSoundSelect);
}

// The doors of a match: both players stand by there, then the game goes to its select.
void Menu::tour_go(int match) {
  LobbyUi& u = *lobby_;
  LobbyTourUi& t = u.tour;
  if (!u.view.tour || !u.view.tour->call(match)) { tour_note("That match has no room yet.", true); return; }
  t.windows.clear();
  t.page = LobbyTourUi::Bracket;
  t.door = match;
  t.door_f[0] = t.door_f[1] = t.door_both = 0;
  if (env_.sound) env_.sound(kSoundSelect);
}
void Menu::tour_watch(int room) {
  LobbyUi& u = *lobby_;
  for (const LobbyView::Room& r : u.view.rooms) {
    if (r.id != room) continue;
    if (!r.spectators) { tour_note("That room has no spectators.", true); return; }
    u.entering = u.entering_to_watch = true;
    u.enter_room = r.id;
    u.enter_since_room = u.view.my_room;
    u.enter_since = u.time;
    if (env_.lobby.join_room) env_.lobby.join_room(r.id, -2);
    tour_note("Spectating " + r.name + ".", false);
    if (env_.sound) env_.sound(kSoundSelect);
  }
}

// Yes or No: Start, Play it again, out for good.
void Menu::tour_answer(const Buttons& in) {
  LobbyUi& u = *lobby_;
  LobbyTourUi& t = u.tour;
  auto sound = [this](int s) { if (env_.sound) env_.sound(s); };
  if (in.left || in.right || in.up || in.down) { u.ask_yes = !u.ask_yes; sound(kSoundMove); }
  if (!in.a && !in.b) return;
  const int ask = t.ask;
  u.asking = false;
  t.ask = LobbyTourUi::NoQuestion;
  if (in.b || !u.ask_yes) { sound(kSoundBack); return; }
  if (ask == LobbyTourUi::AskStart) { if (env_.lobby.tour) env_.lobby.tour("tourStart"); }
  else if (ask == LobbyTourUi::AskUndo) { if (env_.lobby.tour_undo) env_.lobby.tour_undo(t.ask_match); }
  else if (env_.lobby.tour_who) env_.lobby.tour_who("tourDrop", t.ask_who);
  sound(kSoundSelect);
}

void Menu::update_tour_window(const Buttons& in) {
  LobbyUi& u = *lobby_;
  LobbyTourUi& t = u.tour;
  const LobbyView& v = u.view;
  auto sound = [this](int s) { if (env_.sound) env_.sound(s); };
  const int ud = in.up ? -1 : in.down ? 1 : 0, lr = in.left ? -1 : in.right ? 1 : 0;
  auto close = [&](int s) { t.windows.pop_back(); sound(s); };
  auto turn = [&](int& cur, int n) { if (ud && n > 0) { cur = (cur + ud + n) % n; sound(kSoundMove); } };
  auto wrap = [](int x, int step, int lo, int hi) { return x + step > hi ? lo : x + step < lo ? hi : x + step; };
  auto phillip = [&](const tour::Entrant& e) {
    t.phil = e;
    t.phil_n = 1;
    t.phil_row = 0;
    t.windows.push_back(LobbyTourUi::Phillip);
    sound(kSoundSelect);
  };
  tour::Entrant fresh;
  fresh.ai = true;
  fresh.character = 2;
  fresh.preset = "*";
  const int room = tour::kEntrantsMax - (v.tour ? playing_in(*v.tour) : 0);
  switch (t.win()) {
  case LobbyTourUi::Setup: {
    if (v.tour && v.tour->started) { t.windows.clear(); return; }
    std::vector<TourSetRow> rows = tour_rows(t.draft.set);
    const auto move = [&](int step) {
      const int n = (int)rows.size();
      do t.set_row = (t.set_row + step + n) % n; while (rows[(size_t)t.set_row].heading);
      sound(kSoundMove);
    };
    t.set_row = std::clamp(t.set_row, 1, (int)rows.size() - 1);
    if (ud) move(ud);
    const int row = rows[(size_t)t.set_row].row;
    if (lr && row == TsRules) {
      const std::vector<const presets::Preset*> l = tour_rulesets(u.preset_store);
      int at = 0;
      for (size_t i = 0; i < l.size(); ++i) if (l[i]->name == t.draft.rules_name) at = (int)i;
      at = (at + lr + (int)l.size()) % (int)l.size();
      t.draft.rules = l[(size_t)at]->rules;
      t.draft.rules_name = l[(size_t)at]->name;
      t.rules_set = true;
      sound(kSoundMove);
    } else if (lr && tour_steps(row)) { tour_change(t.draft.set, row, lr); sound(kSoundMove); }
    if (in.x) {
      t.draft = LobbyTourChoice();
      t.rules_set = true;
      t.pending.clear();
      tour_note("Back to the defaults.", false);
      sound(kSoundSelect);
    } else if (in.b || in.start || (in.a && row == TsDone)) {
      LobbyTourChoice c = t.draft;
      if (!t.rules_set) c.rules_name.clear();   // as they are
      if (u.screen == LobbyUi::Create) u.draft.tour = std::make_shared<const LobbyTourChoice>(c);
      else if (env_.lobby.tour_settings) env_.lobby.tour_settings(c);
      close(in.b ? kSoundBack : kSoundSelect);
    } else if (in.a && row == TsPhillips) {
      if (room <= 0) tour_note("64 players at most.", true); else phillip(fresh);
    } else if (in.a) move(1);
    return;
  }
  case LobbyTourUi::Phillip: {
    const bool change = !t.phil.id.empty();
    const int n = change ? 4 : 5;
    turn(t.phil_row, n);
    const std::vector<AiPreset>& like = env_.ai.presets;
    if (lr && t.phil_row == 1) { t.phil.costume = wrap(t.phil.costume, lr, 0, costumes(t.phil.character) - 1); sound(kSoundMove); }
    if (lr && t.phil_row == 2 && !like.empty()) {   // a pro's AI plays his own fighter only: it comes with him
      int at = 0;
      for (size_t i = 0; i < like.size(); ++i) if (like[i].id == t.phil.preset) at = (int)i;
      const AiPreset& p = like[(size_t)wrap(at, lr, 0, (int)like.size() - 1)];
      t.phil.preset = p.id;
      for (int k = 0; k < 26 && !p.fighter.empty(); ++k) if (p.fighter == kCharName[k] && k != t.phil.character) { t.phil.character = k; t.phil.costume = 0; break; }
      sound(kSoundMove);
    }
    if (lr && t.phil_row == 3 && !change) { t.phil_n = wrap(t.phil_n, lr, 1, std::clamp(room, 1, 8)); sound(kSoundMove); }
    if (in.b) { close(kSoundBack); return; }
    if (in.a && t.phil_row == 0) {
      t.phil_was = t.phil;
      t.phil_grid = 10;
      for (int i = 0; i < kGridCells; ++i) if (kGrid[i] == t.phil.character) t.phil_grid = i;
      t.windows.push_back(LobbyTourUi::Characters);
      sound(kSoundSelect);
    } else if (in.start || (in.a && t.phil_row == n - 1)) {
      if (v.tour && !v.tour->started) {
        if (env_.lobby.tour_phillip) env_.lobby.tour_phillip(t.phil.id, t.phil.preset, t.phil.character, t.phil.costume, t.phil_n);
      } else if (!v.tour) t.pending.push_back({t.phil, t.phil_n});   // added once the lobby is a tournament's
      tour_note(change ? "Changed." : t.phil_n > 1 ? std::to_string(t.phil_n) + " Phillips are in." : "Phillip is in.", false);
      close(kSoundSelect);
    } else if (in.a) { ++t.phil_row; sound(kSoundMove); }
    return;
  }
  case LobbyTourUi::Characters: {
    tour::Entrant& d = t.phil;
    if (move_grid(t.phil_grid, in.up, in.down, in.left, in.right)) {
      if (const int ch = kGrid[t.phil_grid]; ch >= 0 && ch != d.character) {
        d.character = ch;
        d.costume = 0;
        for (const AiPreset& p : env_.ai.presets) if (p.id == d.preset && !p.fighter.empty() && p.fighter != kCharName[ch]) { d.preset = "*"; break; }
      }
      sound(kSoundMove);
    }
    if ((in.x || in.y) && kGrid[t.phil_grid] >= 0) { d.costume = wrap(d.costume, in.y ? 1 : -1, 0, costumes(d.character) - 1); sound(kSoundMove); }
    if (in.b) { d = t.phil_was; close(kSoundBack); }
    else if ((in.a || in.start) && kGrid[t.phil_grid] < 0) tour_note("Phillip needs a character.", true);
    else if (in.a || in.start) close(kSoundSelect);
    return;
  }
  case LobbyTourUi::Entrant: {
    const std::vector<std::pair<int, std::string>> o = who_options(u);
    if (o.empty() || !v.tour || v.tour->started) { t.windows.clear(); return; }
    t.who_row = std::clamp(t.who_row, 0, (int)o.size() - 1);
    turn(t.who_row, (int)o.size());
    if (in.b) { close(kSoundBack); return; }
    if (!in.a) return;
    const tour::Entrant e = v.tour->list[(size_t)v.tour->entrant(t.who)];
    close(kSoundSelect);
    switch (o[(size_t)t.who_row].first) {
      case WhoMove: t.moving = e.id; t.move_from = t.move_to = v.tour->entrant(e.id); break;
      case WhoChange: phillip(e); break;
      case WhoOut:
        if (e.fill) tour_note("Fill with Phillips put him here.", true);
        else if (env_.lobby.tour_who) env_.lobby.tour_who("tourOut", e.id);
        break;
      default: if (env_.lobby.tour_enter) env_.lobby.tour_enter(e.id, e.sits); break;
    }
    return;
  }
  case LobbyTourUi::Called: {
    if (!v.tour || !v.tour->call(t.match)) { close(kSoundBack); return; }   // decided meanwhile
    turn(t.called_row, 2);
    if (in.start || (in.a && t.called_row == 0)) tour_go(t.match);
    else if (in.b || in.a) close(kSoundBack);
    return;
  }
  case LobbyTourUi::Places: {
    if (!v.tour || !v.tour->b) { t.windows.clear(); return; }
    const int most = std::max(0, (v.tour->b->n - 32 + 15) / 16), was = t.places_top;
    t.places_top = std::clamp(t.places_top + ud, 0, most);
    if (was != t.places_top) sound(kSoundMove);
    if (in.a || in.b || in.x) close(kSoundBack);
    return;
  }
  case LobbyTourUi::Match: {
    const std::vector<MatchOption> o = match_options(v, t.match);
    if (o.empty()) { close(kSoundBack); return; }   // what it offered has gone
    t.match_row = std::clamp(t.match_row, 0, (int)o.size() - 1);
    turn(t.match_row, (int)o.size());
    if (in.b) { close(kSoundBack); return; }
    if (!in.a) return;
    const MatchOption& q = o[(size_t)t.match_row];
    const tour::Call* c = v.tour->call(t.match);
    close(kSoundSelect);
    auto ask = [&](int what, const std::string& words) { u.asking = true; u.ask_yes = false; u.ask_kick.clear(); t.ask = what; t.ask_words = words; t.ask_match = t.match; };
    switch (q.kind) {
      case MatchOption::Go: tour_go(t.match); break;
      case MatchOption::Watch: tour_watch(c->room); break;
      case MatchOption::Run:
        if (env_.lobby.tour_stand) env_.lobby.tour_stand(t.match, true, "");
        u.entering = true;
        u.entering_to_watch = false;
        u.enter_room = c->room;
        u.enter_since_room = v.my_room;
        u.enter_since = u.time;
        break;
      case MatchOption::Win: if (env_.lobby.tour_result) env_.lobby.tour_result(t.match, q.side); break;
      case MatchOption::Undo: {
        int k = 0;
        for (int i : v.tour->b->after(t.match)) k += v.tour->b->all[(size_t)i].win >= 0 ? 1 : 0;
        ask(LobbyTourUi::AskUndo, !k ? std::string("Undo this result?") : "This also undoes " + std::to_string(k) + (k > 1 ? " others." : " other."));
        break;
      }
      case MatchOption::Drop:
        t.ask_who = v.tour->list[(size_t)v.tour->b->all[(size_t)t.match].who[q.side]].id;
        ask(LobbyTourUi::AskDrop, q.name + " for good?");
        break;
    }
    return;
  }
  default: t.windows.clear(); return;
  }
}

// The doors of a match. True: the page has the frame (out: Play once they are in).
bool Menu::update_tour_doors(const Buttons& in, const uint16_t press[4], Outcome& out) {
  LobbyUi& u = *lobby_;
  LobbyTourUi& t = u.tour;
  const LobbyView& v = u.view;
  if (t.door < 0) return false;
  auto sound = [this](int s) { if (env_.sound) env_.sound(s); };
  const tour::Call* c = v.tour && v.tour->b ? v.tour->call(t.door) : nullptr;
  if (!c) { t.door = -1; tour_note("That match is over.", false); return true; }
  const tour::Match& m = v.tour->b->all[(size_t)t.door];
  u.room_seen = v.my_room;
  if (c->playing && v.my_room == c->room) {   // both went in: the doors close, then the room's select
    if (t.door_both <= 30) return true;
    t.door = -1;
    t.kept.back = true;
    u.room_seen = -2;
    u.entering = false;
    lobby_left_.reset();
    lobby_return_ = false;
    if (env_.lobby.enter_select) env_.lobby.enter_select();
    sound(kSoundSelect);
    out = Outcome::Play;
    return true;
  }
  int side_of_main = -1;
  for (int i = 0; i < 2; ++i) if (side_local(v, m, i) == 0) side_of_main = i;
  bool stands = false;
  for (int i = 0; i < 2; ++i) {
    const int here = side_local(v, m, i);
    if (here < 0) continue;
    const std::string& id = v.tour->list[(size_t)m.who[i]].id;
    bool yes = false, no = false;
    if (here == 0 || side_of_main < 0) { yes = in.start || in.a; no = in.b; }
    if (here >= 2)
      for (const LobbyView::Member& g : v.group)
        if (g.id == id && g.controller >= 0 && g.controller < 4) { yes |= (press[g.controller] & (kPadStart | kPadA)) != 0; no |= (press[g.controller] & kPadB) != 0; }
    if (yes && !c->stood[i] && t.door_f[i] >= 30) { if (env_.lobby.tour_stand) env_.lobby.tour_stand(t.door, true, id); sound(kSoundSelect); }
    else if (no && c->stood[i]) { if (env_.lobby.tour_stand) env_.lobby.tour_stand(t.door, false, id); sound(kSoundBack); return true; }
    stands |= c->stood[i];
  }
  if (in.b && !stands) {
    t.door = -1;
    t.quiet = u.anim.tk + 240;
    sound(kSoundBack);
  }
  return true;
}

// In the lobby: Entrants, the bracket, the Champion, and the call to a match. True: they have the frame.
bool Menu::update_tour(const Buttons& in) {
  LobbyUi& u = *lobby_;
  LobbyTourUi& t = u.tour;
  const LobbyView& v = u.view;
  const LobbyAnim& a = u.anim;
  auto sound = [this](int s) { if (env_.sound) env_.sound(s); };
  if (!v.tour) { t.page = LobbyTourUi::Off; t.windows.clear(); t.moving.clear(); return false; }
  const LobbyTour& T = *v.tour;
  if (!t.pending.empty() && v.owner && !T.started) {   // the Phillips added while its settings were made
    for (const LobbyTourUi::Wanted& w : t.pending) if (env_.lobby.tour_phillip) env_.lobby.tour_phillip("", w.e.preset, w.e.character, w.e.costume, w.n);
    t.pending.clear();
  }
  auto bracket = [&](int match) {
    t.page = LobbyTourUi::Bracket;
    t.cam = false;
    t.whole = false;
    t.sel = -1;
    if (match >= 0) show_match(t, *T.b, match);
  };
  // It started, or a new one is being made: the page that has it.
  if (t.page == LobbyTourUi::Entrants && T.going()) { t.windows.clear(); t.moving.clear(); u.asking = false; t.ask = LobbyTourUi::NoQuestion; bracket(my_match(v, false)); return true; }
  if (t.page > LobbyTourUi::Entrants && !T.b) { t.windows.clear(); t.page = LobbyTourUi::Entrants; t.button = 0; t.on_list = false; }
  if (!t.windows.empty()) { if (a.window_t >= 9) update_tour_window(in); return true; }
  // Your match is ready: called on the lobby's page and on the bracket.
  if ((tour_settled(a, LobbyAnim::Lobby) || (tour_settled(a, LobbyAnim::Bracket) && a.t > 40)) && T.going() && a.tk >= t.quiet && !u.player_menu && !u.invite_window && !u.room_rules && !u.picking) {
    const int mine = my_match(v, true);
    const tour::Call* c = mine >= 0 ? T.call(mine) : nullptr;
    if (c && c->room != t.kept.called) {
      t.kept.called = c->room;
      t.match = mine;
      t.called_row = 0;
      if (t.page == LobbyTourUi::Bracket) show_match(t, *T.b, mine);
      t.windows.push_back(LobbyTourUi::Called);
      sound(kSoundSelect);
      return true;
    }
  }
  if (t.over_t > 150 && T.b && T.b->over && !t.kept.shown) {   // everybody sees who won it, once
    t.kept.shown = true;
    t.page = LobbyTourUi::Champion;
    t.sel = T.b->last;
    t.view = 0;
    if (T.b->last >= 0) show_match(t, *T.b, T.b->last);
    t.cam = false;
    return true;
  }
  if (t.page == LobbyTourUi::Off) return false;
  if (t.page == LobbyTourUi::Champion) {
    if (!in.a && !in.b && !in.start) return true;
    if (!tour_settled(a, LobbyAnim::Champion)) return true;
    if (a.t < 125) { u.anim.t = 125; return true; }
    bracket(-1);
    t.view = 0;
    if (T.b->last >= 0) show_match(t, *T.b, T.b->last);
    t.whole = true;
    t.places_top = 0;
    t.windows.push_back(LobbyTourUi::Places);
    sound(kSoundSelect);
    return true;
  }
  auto to_lobby = [&] { t.page = LobbyTourUi::Off; t.moving.clear(); u.area = 0; u.top = 0; sound(kSoundBack); };
  if (t.page == LobbyTourUi::Entrants) {
    const std::vector<TourButton> buttons = tour_buttons(v);
    const int n = (int)T.list.size(), plays = playing_in(T);
    const bool over = T.started;
    if (buttons.empty() && n) t.on_list = true;
    if (!n) t.on_list = false;
    t.button = std::clamp(t.button, 0, std::max(0, (int)buttons.size() - 1));
    t.row = std::clamp(t.row, 0, std::max(0, n - 1));
    if (!t.moving.empty()) {   // Up and Down carry them, A puts them there
      const int at = T.entrant(t.moving);
      if (at < 0 || T.list[(size_t)at].sits) { t.moving.clear(); return true; }
      if (in.up && t.move_to > 0) { --t.move_to; sound(kSoundMove); }
      if (in.down && t.move_to < plays - 1) { ++t.move_to; sound(kSoundMove); }
      t.row = t.move_to;
      if (in.b) { t.row = t.move_from; t.moving.clear(); sound(kSoundBack); }
      else if (in.a || in.x || in.start) {
        if (t.move_to != at && env_.lobby.tour_move) env_.lobby.tour_move(t.moving, t.move_to);
        t.moving.clear();
        sound(kSoundSelect);
      }
      return true;
    }
    auto start = [&] {
      const int least = tour::minimum(T.set);
      if (plays < least) { tour_note("It needs " + std::to_string(least) + " players.", true); return; }
      u.asking = true; u.ask_yes = true; u.ask_kick.clear();
      t.ask = LobbyTourUi::AskStart;
      t.ask_words = "Start with " + std::to_string(plays) + " players?";
      sound(kSoundSelect);
    };
    auto op = [&](const char* name) { if (env_.lobby.tour) env_.lobby.tour(name); sound(kSoundSelect); };
    if (in.b) { to_lobby(); return true; }
    if (in.start && v.owner && !over) { start(); return true; }
    if (!t.on_list) {
      if (in.up && t.button > 0) { --t.button; sound(kSoundMove); }
      if (in.down && t.button < (int)buttons.size() - 1) { ++t.button; sound(kSoundMove); }
      if (in.left && n) { t.on_list = true; sound(kSoundMove); }
      else if (in.a && !buttons.empty()) switch (buttons[(size_t)t.button].kind) {
        case TourButton::Start: start(); break;
        case TourButton::Add:
          if (plays >= tour::kEntrantsMax) tour_note("64 players at most.", true);
          else {
            t.phil = tour::Entrant(); t.phil.ai = true; t.phil.character = 2; t.phil.preset = "*";
            t.phil_n = 1; t.phil_row = 0;
            t.windows.push_back(LobbyTourUi::Phillip);
            sound(kSoundSelect);
          }
          break;
        case TourButton::Mix: op("tourMix"); tour_note("New order.", false); break;
        case TourButton::All: op("tourAll"); tour_note("Everyone plays.", false); break;
        case TourButton::Settings: tour_setup_open(); break;
        case TourButton::Enter: case TourButton::Out: {
          std::string me;
          for (const LobbyView::Player& p : v.players) if (p.me) me = p.id;
          if (env_.lobby.tour_enter) env_.lobby.tour_enter(me, buttons[(size_t)t.button].kind == TourButton::Enter);
          sound(kSoundSelect);
          break;
        }
        case TourButton::Results: bracket(T.b->last); t.whole = true; sound(kSoundSelect); break;
        case TourButton::New: op("tourNew"); t.button = 0; break;
      }
      return true;
    }
    if (in.up && t.row > 0) { --t.row; sound(kSoundMove); }
    if (in.down && t.row < n - 1) { ++t.row; sound(kSoundMove); }
    if (in.right && !buttons.empty()) { t.on_list = false; sound(kSoundMove); return true; }
    if (t.row >= n) return true;
    const tour::Entrant& e = T.list[(size_t)t.row];
    if (in.x && v.owner && !over && T.set.by_hand && !e.sits) { t.moving = e.id; t.move_from = t.move_to = t.row; sound(kSoundSelect); }
    else if (in.a && v.owner && !over) { t.who = e.id; t.who_row = 0; t.windows.push_back(LobbyTourUi::Entrant); sound(kSoundSelect); }
    else if (in.a && !v.owner && !over && T.set.by_entering && tour_local(v, e.id) >= 0) {   // themselves, or a guest of theirs
      if (env_.lobby.tour_enter) env_.lobby.tour_enter(e.id, e.sits);
      sound(kSoundSelect);
    }
    return true;
  }
  // ---- the bracket
  if (!tour_settled(a, LobbyAnim::Bracket)) return true;
  const tour::Bracket& b = *T.b;
  keep_choice(t, v);
  const TourPage p = tour_page(t, b);
  if (in.b) { to_lobby(); return true; }
  if (in.x) { t.places_top = 0; t.windows.push_back(LobbyTourUi::Places); sound(kSoundSelect); return true; }
  if (in.start && b.over) { t.page = LobbyTourUi::Champion; if (b.last >= 0) show_match(t, b, b.last); sound(kSoundSelect); return true; }
  if (in.y && p.tree) { t.whole = !t.whole; sound(kSoundSelect); return true; }
  if (in.l || in.r) {
    const int n = (int)tour_pages(b).size();
    if (n > 1) { t.view = (t.view + (in.r ? 1 : n - 1)) % n; t.cam = false; t.sel = -1; t.table_top = 0; u.anim.win = 0; sound(kSoundMove); }
    return true;
  }
  if (in.a) {
    const tour::Match& m = b.all[(size_t)t.sel];
    if (match_options(v, t.sel).empty())
      tour_note(m.bye ? "A free round: nobody to play." : m.win >= 0 ? "This match is over." : m.ready() ? "This match waits for a free room." : "Its players aren't known yet.", false);
    else { t.match = t.sel; t.match_row = 0; t.windows.push_back(LobbyTourUi::Match); sound(kSoundSelect); }
    return true;
  }
  const int was = t.sel;
  if (p.tree) {
    if (in.up || in.down) near_match(t, b, in.up ? 1 : -1, 0);
    else if (in.left || in.right) near_match(t, b, 0, in.right ? 1 : -1);
  } else {   // a round's matches: Left and Right the rounds; past the ends the standings scroll
    const std::vector<int> l = round_matches(b, p, t.round);
    const int at = (int)(std::find(l.begin(), l.end(), t.sel) - l.begin());
    if (in.down) { if (at + 1 < (int)l.size()) t.sel = l[(size_t)at + 1]; else ++t.table_top; }
    else if (in.up) { if (at > 0 && at < (int)l.size()) t.sel = l[(size_t)at - 1]; else t.table_top = std::max(0, t.table_top - 1); }
    else if (in.left && t.round > 0) { --t.round; t.sel = -1; }
    else if (in.right && t.round < last_round(b, p)) { ++t.round; t.sel = -1; }
    keep_choice(t, v);
  }
  if (was != t.sel) sound(kSoundMove);
  return true;
}
