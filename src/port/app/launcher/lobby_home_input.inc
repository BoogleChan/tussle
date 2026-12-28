// Join lobby (in lobby_screen.cpp): the lobbies this player has been in, their friends, their own lobby's code; and the
// friend requests of a lobby's players list. docs/lobby-history-2026-12-26.md, mockups/lobby-history.
// SPDX-License-Identifier: GPL-2.0-or-later
namespace {
constexpr int kPastRows = 8, kFriendRows = 16;   // in view
constexpr double kShutFor = 120;                 // a lobby nobody answered in reads Not open this long, in seconds

bool same_user(const std::string& a, const std::string& b) {
  return !a.empty() && a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](unsigned char x, unsigned char y) { return std::tolower(x) == std::tolower(y); });
}
// The friends window's lines: requests first, then who is on.
struct FriendLine { const char* heading = nullptr; const LobbyHome::Friend* f = nullptr; };
std::vector<FriendLine> friend_lines(const LobbyHome& h) {
  std::vector<FriendLine> out;
  auto part = [&](const char* name, auto in) {
    bool any = false;
    for (const LobbyHome::Friend& f : h.friends) {
      if (!in(f)) continue;
      if (!any) out.push_back({name, nullptr});
      any = true;
      out.push_back({nullptr, &f});
    }
  };
  part("REQUESTS", [](const LobbyHome::Friend& f) { return f.link == LobbyHome::Incoming; });
  part("ONLINE", [](const LobbyHome::Friend& f) { return f.link == LobbyHome::Friends && f.online; });
  part("OFFLINE", [](const LobbyHome::Friend& f) { return f.link == LobbyHome::Friends && !f.online; });
  part("YOU ASKED", [](const LobbyHome::Friend& f) { return f.link == LobbyHome::Requested; });
  return out;
}
// What a player of the lobby is to this one: nothing yet (they can be asked), a friend, one who asked, one who was asked;
// Unknown: no username came with them (a guest, an older game).
int friend_link(const LobbyUi& u, const LobbyView::Player& p) {
  if (p.me || p.guest || p.user.empty() || !u.home) return LobbyHome::Unknown;
  for (const LobbyHome::Friend& f : u.home->friends) if (same_user(f.username, p.user)) return f.link;
  return LobbyHome::Stranger;
}
// A on a player: what can be done, in the window's order.
struct PlayerRow { enum What { Invite, Friend, Kick } what; std::string name; };
std::vector<PlayerRow> player_rows(const LobbyUi& u, const LobbyView::Player& p) {
  const LobbyView& v = u.view;
  std::vector<PlayerRow> out;
  std::string mine;
  for (const LobbyView::Player& q : v.players) if (q.me) mine = q.group;
  if (!p.me && !p.guest && p.group != mine && !p.invited && v.group_leader && (int)v.group.size() < 4) out.push_back({PlayerRow::Invite, "Invite to group"});
  switch (friend_link(u, p)) {
    case LobbyHome::Stranger: out.push_back({PlayerRow::Friend, "Send friend request"}); break;
    case LobbyHome::Incoming: out.push_back({PlayerRow::Friend, "Accept friend request"}); break;
    case LobbyHome::Requested: out.push_back({PlayerRow::Friend, "Request sent"}); break;
    default: break;
  }
  if (p.kick) out.push_back({PlayerRow::Kick, p.kick == 2 ? "Kick from lobby" : "Kick from room"});
  return out;
}
bool only_kick(const std::vector<PlayerRow>& r) { return r.size() == 1 && r[0].what == PlayerRow::Kick; }
}  // namespace

// Every frame: the page's data, what came of a request, and a player of this lobby who asks to be friends.
void Menu::home_step() {
  LobbyUi& u = *lobby_;
  const bool page = u.screen == LobbyUi::Home, open = u.screen == LobbyUi::InLobby && u.view.state == LobbyView::Open;
  if (!env_.lobby.home || (!page && !open)) return;
  u.home = env_.lobby.home(page);
  if (!u.home) return;
  const LobbyHome& h = *u.home;
  auto note = [&](const std::string& s, bool bad) { u.note = s; u.note_until = u.time + 3.0; u.note_bad = bad; };
  if (!u.home_said_primed) { u.home_said = h.said_n; u.home_said_primed = true; }
  else if (u.home_said != h.said_n) {
    u.home_said = h.said_n;
    const std::string who = u.friend_asked.empty() ? h.said_to : u.friend_asked;
    note(!h.said_ok ? h.said : h.said_accept ? "You and " + who + " are friends." : "Friend request sent to " + who + ".", !h.said_ok);
    if (h.said_ok && open && env_.lobby.tell_friend)
      for (const LobbyView::Player& p : u.view.players) if (!p.me && same_user(p.user, h.said_to)) env_.lobby.tell_friend(p.id);
  }
  if (open)
    for (const LobbyView::Player& p : u.view.players)
      if (friend_link(u, p) == LobbyHome::Incoming && LobbyUi::friends_seen.insert(p.user).second) note(p.name + " wants to be friends.", false);
}
void Menu::friend_send(const std::string& username, const std::string& name, bool accept) {
  LobbyUi& u = *lobby_;
  const bool sent = env_.lobby.friend_request && env_.lobby.friend_request(username, accept);
  if (sent) u.friend_asked = name;
  else { u.note = "One moment: the last request is still on its way."; u.note_until = u.time + 3.0; u.note_bad = true; }
  if (env_.sound) env_.sound(sent ? kSoundSelect : kSoundError);
}
// Remove a lobby from the history, or a new code: yes or no.
void Menu::home_answer(const Buttons& in) {
  LobbyUi& u = *lobby_;
  auto sound = [this](int s) { if (env_.sound) env_.sound(s); };
  if (in.left || in.right || in.up || in.down) { u.ask_yes = !u.ask_yes; sound(kSoundMove); }
  if (!in.a && !in.b) return;
  const int what = u.home_ask;
  u.asking = false;
  u.home_ask = LobbyUi::NoAsk;
  if (in.b || !u.ask_yes) { sound(kSoundBack); return; }
  if (what == LobbyUi::AskForget && env_.lobby.forget_lobby) env_.lobby.forget_lobby(u.home_code);
  if (what == LobbyUi::AskNewCode && env_.lobby.new_code) {
    const std::string code = env_.lobby.new_code();
    u.note = code.empty() ? std::string("Sign in to YouGame first.") : "Your new code is " + code + ".";
    u.note_until = u.time + 3.0;
    u.note_bad = code.empty();
  }
  sound(kSoundSelect);
}

void Menu::update_home(const Buttons& in) {
  LobbyUi& u = *lobby_;
  auto sound = [this](int s) { if (env_.sound) env_.sound(s); };
  auto note = [&](const std::string& s, bool bad) { u.note = s; u.note_until = u.time + 3.0; u.note_bad = bad; };
  auto ask = [&](int what, const std::string& words) { u.asking = true; u.ask_yes = false; u.home_ask = what; u.home_words = words; u.ask_kick.clear(); sound(kSoundSelect); };
  static const LobbyHome none;
  const LobbyHome& h = u.home ? *u.home : none;
  auto join = [&](const std::string& code) {
    const std::string why = env_.lobby.join ? env_.lobby.join(code) : "No lobby in this build.";
    if (!why.empty()) { note(why, true); sound(kSoundError); return; }
    u.code = code;
    u.screen = LobbyUi::InLobby; u.area = 0; u.top = 0; u.room = 0;
    u.connect = 1; u.connect_at = u.time; u.connect_create = false; u.connect_home = true;
    sound(kSoundSelect);
  };
  // ---- its windows
  if (u.home_win == LobbyUi::Mine) {
    if (in.up || in.down) { u.home_win_row = (u.home_win_row + (in.down ? 1 : 2)) % 3; sound(kSoundMove); }
    if (in.b) { u.home_win = LobbyUi::NoHomeWin; sound(kSoundBack); }
    else if (in.a) {
      u.home_win = LobbyUi::NoHomeWin;
      if (h.own_code.empty()) { note("Sign in to YouGame first.", true); sound(kSoundError); }
      else if (u.home_win_row == 0) { u.screen = LobbyUi::Create; u.editing = false; u.create_row = 0; u.create_top = 0; u.draft = LobbySettingsView{}; sound(kSoundSelect); }
      else if (u.home_win_row == 1) { if (env_.lobby.copy) env_.lobby.copy(h.own_code); note("Code " + h.own_code + " copied.", false); sound(kSoundSelect); }
      else ask(LobbyUi::AskNewCode, "Friends must get the new code. Go on?");
    }
    return;
  }
  if (u.home_win == LobbyUi::Answer) {
    if (in.up || in.down) { u.home_win_row ^= 1; sound(kSoundMove); }
    if (in.b) { u.home_win = LobbyUi::NoHomeWin; sound(kSoundBack); }
    else if (in.a) {
      u.home_win = LobbyUi::NoHomeWin;
      if (u.home_win_row == 0) friend_send(u.home_user, u.home_name, true);
      else { if (env_.lobby.friend_decline) env_.lobby.friend_decline(u.home_user); note("Declined.", false); sound(kSoundBack); }
    }
    return;
  }
  // ---- the cursor stays on its lobby and its friend while the lists change
  const int lobbies = (int)h.past.size();
  for (int i = 0; i < lobbies; ++i) if (h.past[(size_t)i].code == u.home_code) u.home_row = i;
  u.home_row = std::clamp(u.home_row, 0, std::max(0, lobbies - 1));
  const std::vector<FriendLine> lines = friend_lines(h);
  const int rows = (int)lines.size();
  for (int i = 0; i < rows; ++i) if (lines[(size_t)i].f && lines[(size_t)i].f->username == u.home_user) u.home_friend = i;
  u.home_friend = std::clamp(u.home_friend, 0, std::max(0, rows - 1));
  if (rows && !lines[(size_t)u.home_friend].f) ++u.home_friend;   // (a heading always has someone under it)
  auto step = [&](int d) {
    int i = u.home_friend + d;
    while (i >= 0 && i < rows && !lines[(size_t)i].f) i += d;
    if (i < 0 || i >= rows) return false;
    u.home_friend = i;
    return true;
  };
  if (u.home_area == LobbyUi::AtPast && !lobbies) u.home_area = LobbyUi::AtButtons;
  if (u.home_area == LobbyUi::AtFriends && !rows) u.home_area = LobbyUi::AtButtons;

  if (in.b) { u.screen = LobbyUi::Main; u.main_row = 1; sound(kSoundBack); return; }
  if (u.home_area == LobbyUi::AtButtons) {
    if (in.left && u.home_button) { u.home_button = 0; sound(kSoundMove); }
    else if (in.right && !u.home_button) { u.home_button = 1; sound(kSoundMove); }
    else if (in.right && rows) { u.home_area = LobbyUi::AtFriends; sound(kSoundMove); }
    else if (in.down && lobbies) { u.home_area = LobbyUi::AtPast; sound(kSoundMove); }
    else if (in.a && u.home_button) { u.home_win = LobbyUi::Mine; u.home_win_row = 0; sound(kSoundSelect); }
    else if (in.a) { u.screen = LobbyUi::Join; u.code.clear(); u.code_row = u.code_col = 0; sound(kSoundSelect); return; }
  } else if (u.home_area == LobbyUi::AtPast) {
    if (in.down && u.home_row < lobbies - 1) { ++u.home_row; sound(kSoundMove); }
    else if (in.up) { if (u.home_row) --u.home_row; else u.home_area = LobbyUi::AtButtons; sound(kSoundMove); }
    else if (in.right && rows) { u.home_area = LobbyUi::AtFriends; sound(kSoundMove); }
    const LobbyHome::Past& p = h.past[(size_t)u.home_row];
    u.home_code = p.code;
    if (in.a) { join(p.code); return; }
    if (in.y) ask(LobbyUi::AskForget, "Remove " + (p.name.empty() ? "lobby " + p.code : p.name) + "?");
  } else {
    if (in.down && step(1)) sound(kSoundMove);
    else if (in.up) { if (!step(-1)) { u.home_area = LobbyUi::AtButtons; u.home_button = 1; } sound(kSoundMove); }
    else if (in.left) { u.home_area = lobbies ? LobbyUi::AtPast : LobbyUi::AtButtons; sound(kSoundMove); }
    const LobbyHome::Friend& f = *lines[(size_t)u.home_friend].f;
    u.home_user = f.username;
    if (in.a) {
      if (f.link == LobbyHome::Incoming) { u.home_win = LobbyUi::Answer; u.home_win_row = 0; u.home_name = f.name; sound(kSoundSelect); }
      else if (!f.lobby.empty()) { join(f.lobby); return; }
      else {
        note(f.name + (f.link == LobbyHome::Requested ? " has not answered yet." : f.online ? " is not in a lobby." : " is offline."), false);
        sound(kSoundError);
      }
    }
  }
  u.home_top = std::clamp(std::clamp(u.home_top, u.home_row - kPastRows + 1, u.home_row), 0, std::max(0, lobbies - kPastRows));
  const int shown = u.home_friend == 1 ? 0 : u.home_friend;   // the first one's heading with it
  u.home_friend_top = std::clamp(std::clamp(u.home_friend_top, u.home_friend - kFriendRows + 1, shown), 0, std::max(0, rows - kFriendRows));
}
