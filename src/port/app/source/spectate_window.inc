// Spectating a lobby room in a window over the lobby's page, or over the room's select for those there who don't play: the host's part (source_host.cpp includes it; the window is
// app/launcher/lobby_spectate.h, its drawing lobby_spectate_draw.inc). The room's select and the match are the game's own
// scenes as before, never seen: the game's finished picture is taken for the window, and the picture shown is the window
// over the lobby's page, or over the select as it last was. While the game draws nothing (frames caught up on, a pause, a load), the window's frames are its own.
// docs/spectating-rework-2026-12-23.md
// SPDX-License-Identifier: GPL-2.0-or-later

void spect_off() {
  const bool again = g_spect.again, select = g_spect.select;
  g_spect = SpectRun();
  g_spect.again = again;
  g_spect.select = again && select;
  host::window_show_pointer(false);
  launcher::notice_close();
}

void spect_begin() {
  const bool select = g_spect.select, keep = g_spect.keep || select;
  if (select) select_end();   // its own windows and notices go: this one has their pictures' memory
  g_spect = SpectRun();
  g_spect.select = select;
  if (!keep && !g_live) {   // come into the room anew: its match comes from its start
    g_live_next.reset();
    g_next_match.clear();
    g_done_match.clear();
    g_next_game = g_done_game = 0;
    g_next_bytes.clear();
  }
  if (!launcher::spectate_open(select)) {   // the match then plays in the whole picture
    g_spect_full = true;
    launcher::notice_close();
    return;
  }
  g_spect.on = true;
  g_spect.buttons = launcher::practice_settings().buttons;
  g_spect.last = practice_seconds();
  g_spect.show.open();
  host::input_take_clip_events();
  host::log("spectate: the window is open%s", select ? " over the room's select" : "");
}

// What the window shows is over: `then` follows, the picture as it is until it is there.
void spect_end() {
  SpectRun& w = g_spect;
  host::window_show_pointer(false);
  w.on = false;
  w.stop = true;
  w.closed_at = practice_seconds();
  static const char* const kTo[] = {"", "back to the lobby", "to the room", "to Training CE"};
  host::log("spectate: over, %s", kTo[w.then]);
  if (w.then == SpectRun::Room && !g_live) {   // the select is under it
    spect_off();
    gx::release_picture();
    return;
  }
  w.closing = true;
  gx::hold_picture(600, false);
  if (w.then != SpectRun::Train) return;
  host::PadState pads[4]{};
  host::input_last_pads(pads);
  const int controller = std::max(0, lobby_main_controller(pads));
  launcher::LobbyProfile mine;
  const bool have = launcher::practice_profile(controller, mine);
  practice_ask(launcher::practice_settings(), controller, have ? &mine : nullptr);
  w.again = true;
}

// The match for the window: a number for each game, its recording read as it comes.
uint32_t spect_match(const online::lobby::service::View& v) {
  SpectRun& w = g_spect;
  live_pull();
  const bool next = !g_live && v.phase == 2 && !v.playing && g_next_match == v.match_id && live_ready();
  if (!g_live && !next) return 0;
  const std::string& id = g_live ? g_live_match : g_next_match;
  const uint32_t game = g_live ? g_live_game : g_next_game;
  if (w.match == 0 || w.match_id != id || w.game != game) {
    ++w.match;
    w.match_id = id;
    w.game = game;
    w.won.clear();
    w.finish = {};
    w.line = v.recorded;
    w.deaths.clear();
    w.record = std::make_unique<replay::LiveFrames>();
    w.fed = 0;
    w.scanned = replay::kFirstFrame;
    w.seats = match_seats(v);
    w.now = replay::kFirstFrame;
    w.to = w.picture = INT32_MIN;
    w.following = true;
    launcher::spectate_new_match();
  }
  return w.match;
}
void spect_read() {
  SpectRun& w = g_spect;
  if (!w.record || w.match_id != g_next_match || w.game != g_next_game || w.fed >= g_next_bytes.size()) return;
  w.record->append(g_next_bytes.data() + w.fed, g_next_bytes.size() - w.fed);
  w.fed = g_next_bytes.size();
  if (!w.record->started()) return;
  const int32_t to = w.record->finalized();
  if (to > w.scanned) { find_deaths(w.record->frames(), w.record->summary(), w.scanned, to, w.deaths); w.scanned = to; }
  if (w.record->ended() && w.won.empty()) {
    launcher::practice::LiveSees words;
    live_words(w.record->summary(), w.seats, words);
    w.won = words.won;
    w.finish = finish_of(w.record->summary(), w.line, w.seats, w.room.game, w.match);
  }
}

void spect_step(bool own) {
  namespace svc = online::lobby::service;
  namespace sp = launcher::spectate;
  SpectRun& w = g_spect;
  const double now = practice_seconds();
  w.owed = std::min(w.owed + (now - w.last) * 60.0, 6.0);
  w.last = w.drawn = now;
  const svc::View v = svc::view();
  const svc::Screen screen = svc::screen();

  const launcher::SpectateInput in = launcher::spectate_input();
  const auto either = [](bool& a, bool b) { a = a || b; };
  either(w.keys.left, in.keys.left); either(w.keys.right, in.keys.right); either(w.keys.a, in.keys.a); either(w.keys.b, in.keys.b);
  either(w.keys.x, in.keys.x); either(w.keys.y, in.keys.y); either(w.keys.clip, in.keys.clip);
  w.keys.mouse = in.keys.mouse; w.keys.down = in.keys.down; w.keys.mx = in.keys.mx; w.keys.my = in.keys.my;
  if (host::input_take_clip_events() & 2) w.keys.clip = true;   // the clip buttons, as in any match
  either(w.keys.train, w.combo.step(in.held, w.buttons) && practice_there());

  sp::Sees sees;
  sees.match = spect_match(v);
  spect_read();
  if (g_live && g_replay) sees.live = g_replay->IsProcessingComplete() ? g_replay->GetLatestIndex() : g_replay->GetLastFinalizedFrame();
  sees.now = w.now;
  sees.loaded = g_live && g_live_seen && !g_live_unseen && w.to == INT32_MIN && w.restore == INT32_MIN && w.order == w.show.order().n;
  sees.clips = w.clips;
  sees.clip = w.clip;
  sees.can_line = window_seat(v) != launcher::spectate::Room::Fixed;
  w.room = spectate_room(v, screen, watch_done(v), w.won);
  w.room.finish = w.finish;
  w.room.lost = watch_lost(v);
  sees.won = w.finish.n != 0;
  sees.on_results = w.room.on_results;
  launcher::practice::LobbySees lobby = lobby_sees(v, screen);
  lobby.window = true;

  int steps = 0;
  for (; w.owed >= 1.0 && w.on; w.owed -= 1.0, ++steps) {
    const launcher::practice::Caller::Go go = w.caller.step(lobby, (in.held & w.buttons) == w.buttons);
    // A port with nobody to play yet, or their match has begun: the select. (A port taken during the match watched: they
    // play the next one, and watch until then.)
    w.alone = v.local_port >= 0 && !lobby.playing && v.phase == 0 ? w.alone + 1 : 0;
    if (w.then == SpectRun::Nothing && w.show.state() != sp::Show::Shutting) {
      if (go == launcher::practice::Caller::Room || w.alone > 60 || v.playing) { w.then = SpectRun::Room; w.show.fade_out(sp::Ask::Train); }
      else if (go == launcher::practice::Caller::Lobby || !v.in_room || !lobby.open) { w.then = SpectRun::Lobby; w.show.shut(); }
    }
    const launcher::practice::Notice& n = w.caller.notice();
    sees.asked = (n.calls || n.offers) && !n.closing;
    const uint32_t order = w.show.order().n;
    const bool bar = w.show.bar_open(), paused = w.show.paused();
    const sp::Show::State state = w.show.state();
    const bool pressed = w.keys.left || w.keys.right || w.keys.a || w.keys.b || w.keys.x;
    const sp::Ask ask = w.show.step(w.keys, sees);
    w.keys.left = w.keys.right = w.keys.a = w.keys.b = w.keys.x = w.keys.y = w.keys.clip = w.keys.train = false;
    if (state != sp::Show::Shutting && w.show.state() == sp::Show::Shutting) launcher::spectate_sound(launcher::kSoundBack);
    else if (pressed && (order != w.show.order().n || bar != w.show.bar_open() || paused != w.show.paused())) launcher::spectate_sound(launcher::kSoundMove);
    if (ask == sp::Ask::Line) {
      if (w.room.seat == sp::Room::InLine) svc::get_in_line(!w.room.in_line);
      else svc::seat(v.local_port >= 0 ? v.local_port : v.own_port, "tab", 0);   // as their door's HMN button
      launcher::spectate_sound(launcher::kSoundSelect);
    } else if (ask == sp::Ask::Clip && g_live) {
      g_live_clips.push_back(w.now);
      w.clip = sees.clip = w.now;
      sees.clips = ++w.clips;
      launcher::spectate_sound(launcher::kSoundSelect);
      host::log("spectate: clip marked at frame %d", w.now);
    } else if (ask == sp::Ask::Train || ask == sp::Ask::Close) {
      if (w.then == SpectRun::Nothing) {
        w.then = ask == sp::Ask::Train ? SpectRun::Train : w.select ? SpectRun::Room : SpectRun::Lobby;
        if (w.then == SpectRun::Room && v.phase == 2) g_spect_shut = v.match_id;   // closed: not again by itself for this match
      }
      spect_end();
      if (!g_spect.closing) return;   // (the select is there: nothing more to draw)
      break;
    }
  }
  host::window_show_pointer(w.on && w.show.usable());
  if (!w.on) return;
  launcher::SpectateFrame f;
  f.show = &w.show;
  f.room = &w.room;
  f.deaths = &w.deaths;
  f.notice = &w.caller.window();
  f.hold = w.caller.hold();
  f.buttons = w.buttons;
  f.seen = own ? INT32_MIN : w.picture;
  f.steps = steps;
  f.own = own;
  f.behind = w.select && !own && !g_live && g_lobby_screen.load() == 1;
  if (!own) w.picture = INT32_MIN;
  launcher::spectate_draw(f);
}

void spect_own(double gap) {
  if (!g_spect.on || practice_seconds() - g_spect.drawn < gap || gx::busy()) return;
  host::window_pump();
  spect_step(true);
}

// The states are the ones a rollback has: the game's memory without what belongs to the machine (h_lab_state).
void spect_keep(int32_t frame) {
  SpectRun& w = g_spect;
  if (frame < replay::kFirstFrame + 3) return;   // (the frame before it is fetched again after a return)
  if (!w.states.active()) {
    if (!g_game.snapshot_ranges || !g_game.state_exclusions) return;
    auto exclusions = game_regions(g_game.state_exclusions);
    append_sound_driver_exclusions(exclusions);
    w.states.begin(native_savestate::subtract(game_regions(g_game.snapshot_ranges), exclusions));
  }
  const double from = practice_seconds();
  w.states.keep(frame);
  const double ms = (practice_seconds() - from) * 1000.0;
  if (w.states.kept() == 1 || ms > 6.0)
    host::log("spectate: state %zu kept at frame %d (%.1f ms, %zu MB in all)", w.states.kept(), frame, ms, w.states.bytes() >> 20);
}
void spect_restore() {
  SpectRun& w = g_spect;
  if (w.restore == INT32_MIN) return;
  gx::sync();   // the frames the GX thread may still draw read the game's memory
  const double from = practice_seconds();
  const bool ok = w.states.restore(w.restore);
  gx::mark_discontinuity(true);
  host::log("spectate: %s frame %d (%.1f ms)", ok ? "back at" : "no state for", w.restore, (practice_seconds() - from) * 1000.0);
  w.restore = INT32_MIN;
}

// replay_gate for the window: before each frame of the watched match. 0: played and seen; 2: unseen, on the way to where
// the timeline or the match is; 1: a state is put back first (spect_restore), and the game asks for the frame after it.
uint8_t spect_gate(int32_t frame) {
  SpectRun& w = g_spect;
  for (;;) {
    live_pull();
    if (w.stop || !w.on || host::exit_requested()) { live_unseen(false, frame, frame); return 0; }   // (h_replay_frame ends it)
    const bool over = g_replay->IsProcessingComplete();
    const int32_t newest = over ? g_replay->GetLatestIndex() : g_replay->GetLastFinalizedFrame();
    const launcher::spectate::Order o = w.show.order();
    if (o.n != w.order) {   // somewhere else in the match
      w.order = o.n;
      if (w.following && !o.follow) spect_keep(frame);   // to come back to quickly
      w.following = o.follow;
      g_live_seen = false;
      const int32_t target = o.follow ? newest : std::clamp(o.to, replay::kFirstFrame + 3, newest);
      w.to = o.follow ? INT32_MIN : target;
      int32_t key = 0;
      bool found = w.states.at_or_before(target, &key);
      if (!found && target < frame) {   // before the first one kept: that one
        for (int32_t at = target; !found && at < frame; ++at) found = w.states.at_or_before(at, &key);
        if (found && w.to != INT32_MIN) w.to = key;
      }
      if (found && (target < frame || key > frame)) {
        live_unseen(true, frame, newest);
        w.restore = key;
        w.picture = INT32_MIN;
        if (w.to == key) { w.to = INT32_MIN; g_live_seen = true; w.picture = key; live_unseen(false, key, newest); }
        return 1;
      }
      if (target < frame) w.to = INT32_MIN;   // nothing kept: from here
    }
    if (w.states.due(frame) || !w.states.active()) spect_keep(frame);
    if (w.to != INT32_MIN) {   // on the way to a frame of the timeline
      if (frame < w.to) {
        live_unseen(true, frame, w.to);
        spect_own(1.0 / 60);
        return 2;
      }
      w.to = INT32_MIN;
      live_unseen(false, frame, newest);
    } else if (o.follow) {   // where the players are
      const int32_t behind = newest - frame;
      const bool on = over ? (!g_live_seen || g_live_unseen) && behind > 90
                           : behind > (g_live_unseen ? 1 : g_live_seen ? 90 : 20) || ((g_live_unseen || !g_live_seen) && live_coming());
      live_unseen(on, frame, newest);
      if (on) { spect_own(1.0 / 60); return 2; }
    } else {
      live_unseen(false, frame, newest);
    }
    g_live_seen = true;
    if (!o.paused) { w.picture = frame; return 0; }
    // Paused: the window goes on by itself, the match stands.
    host::FramePacer* pacer = host::frame_pacer();
    double next = practice_seconds() + 1.0 / 60;
    while (w.on && !w.stop && w.show.order().paused && w.show.order().n == w.order && !host::exit_requested()) {
      gx::sync();
      if (pacer) pacer->begin_frame();
      host::window_pump();
      live_pull();
      spect_step(true);
      if (pacer) continue;
      const double left = next - practice_seconds();
      if (left > 0.001) std::this_thread::sleep_for(std::chrono::duration<double>(left - 0.0005));
      next = std::max(next, practice_seconds()) + 1.0 / 60;
    }
  }
}
