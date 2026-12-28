  // ---------------------------------------------------------------- Join lobby: history, friends, this player's code
  // (in lobby_screen.cpp's painter; lobby_home_input.inc). Where everything is: mockups/lobby-history/history.js.
  const LobbyHome& home() const { static const LobbyHome none; return u.home ? *u.home : none; }
  // 1 open, -1 not open, 0 not known.
  int home_up(const LobbyHome::Past& p) const {
    const auto it = u.home_shut.find(p.code);
    return p.up ? p.up : it != u.home_shut.end() && u.time - it->second < kShutFor ? -1 : 0;
  }
  void home_page() const {
    const LobbyHome& h = home();
    if (!notice(false)) header("Join a lobby.");
    const bool top = u.home_area == LobbyUi::AtButtons;
    plate(54, 100, 122, 0.8f, top && u.home_button == 0);
    caps("Enter code", 67, 100, 0.4f, 0.48f, Tx().box(82).fit());
    plate(179, 100, 181, 0.8f, top && u.home_button == 1, 74, 148);
    caps("Your lobby", 192, 100, 0.4f, 0.48f, Tx().box(58).fit());
    caps(h.own_code, 255, 100, 0.42f, 0.48f, Tx().box(70).mid().fit());
    const int n = (int)h.past.size();
    if (window(54, 118, 360, 409, "HISTORY", n > kPastRows ? std::to_string(u.home_top + 1) + "-" + std::to_string(std::min(n, u.home_top + kPastRows)) + " of " + std::to_string(n) : "", a.win)) {
      for (int r = 0; r < kPastRows && r + u.home_top < n; ++r) {
        const LobbyHome::Past& p = h.past[(size_t)(r + u.home_top)];
        const float y = 158.5f + (float)r * 30.4f;
        const bool known = h.checked, open = known && p.up == 1;
        k.rect(c, 63, y - 14, 351, y + 14, Col(0, 0, 0, 0.72f));
        stock(p.character, p.costume, 67, y, 22, known && !open ? 0.6f : 1);
        text(p.name.empty() ? "Lobby " + p.code : p.name, 95, y - 6, 0.46f, 0.52f, Tx().box(160).fit().col(open || !known ? kW : Col(0.78f, 0.78f, 0.8f)));
        text("Owner " + p.owner, 95, y + 7.4f, 0.32f, 0.37f, Tx().box(150).fit().col(kGreyC));
        text(!known ? "Checking" : open ? "Open" : home_up(p) < 0 ? "Not open" : "Unknown", 262, y - 6, 0.42f, 0.48f, Tx().box(84).right().col(open ? kGreen : kGreyC));
        const std::string in = p.players >= 0 ? std::to_string(p.players) + (p.players == 1 ? " player" : " players") : std::to_string(p.friends) + (p.friends == 1 ? " friend" : " friends");
        text(open ? in : p.when == "Today" || p.when == "Yesterday" ? p.when : "Played " + p.when, 262, y + 7.4f, 0.32f, 0.37f, Tx().box(84).right().fit().col(kGreyC));
        if (u.home_area == LobbyUi::AtPast && u.home_row == r + u.home_top) cursor(63, y - 14, 351, y + 14);
      }
      if (!n) text("Lobbies you play in are kept here.", 62, 250, 0.44f, 0.5f, Tx().box(290).mid().fit().col(kGreyC));
    }
    const std::vector<FriendLine> lines = friend_lines(h);
    const int online = (int)std::count_if(h.friends.begin(), h.friends.end(), [](const LobbyHome::Friend& f) { return f.link == LobbyHome::Friends && f.online; });
    if (!window(367, 86, 586, 409, "FRIENDS", h.friends_known ? std::to_string(online) + " online" : "", a.win)) return;
    for (int r = 0; r < kFriendRows && r + u.home_friend_top < (int)lines.size(); ++r) {
      const FriendLine& q = lines[(size_t)(r + u.home_friend_top)];
      const float y = 121 + (float)r * 18.2f;
      if (q.heading) { text(q.heading, 378, y + 1, 0.3f, 0.34f, Tx().col(!std::strcmp(q.heading, "REQUESTS") ? kGoldC : kGreyC)); continue; }
      const LobbyHome::Friend& f = *q.f;
      const bool asks = f.link == LobbyHome::Incoming, lit = f.online || asks;
      k.rect(c, 376, y - 8.4f, 577, y + 8.4f, Col(0, 0, 0, 0.72f));
      stock(f.character, f.costume, 379, y, 15, lit ? 1 : 0.5f);
      text(f.name, 399, y, 0.42f, 0.48f, Tx().box(74).fit().col(lit ? kW : kDim));
      text(asks ? "Wants to be friends" : f.link == LobbyHome::Requested ? "Request sent" : f.lobby.empty() ? "" : f.lobby_name.empty() ? "In a lobby" : f.lobby_name,
           476, y, 0.33f, 0.38f, Tx().box(97).right().fit().col(asks ? kGoldC : f.link == LobbyHome::Requested ? kGreyC : kGreen));
      if (u.home_area == LobbyUi::AtFriends && u.home_friend == r + u.home_friend_top) cursor(376, y - 8.4f, 577, y + 8.4f);
    }
    if (!lines.empty()) return;
    const auto say = two_lines(!h.message.empty() ? h.message : h.friends_known ? "Your YouGame friends show here." : "Asking YouGame...", 0.4f, 195);
    text(say.first, 377, 240, 0.4f, 0.46f, Tx().box(199).mid().fit().col(kGreyC));
    text(say.second, 377, 256, 0.4f, 0.46f, Tx().box(199).mid().fit().col(kGreyC));
  }
  Said mine_window() const {
    if (modal(150, 150, 490, 346, "YOUR LOBBY")) {
      text(home().own_code, 170, 204, 1, 1.3f, Tx().box(300).mid());
      text("This code is always yours. Friends can keep it.", 166, 233, 0.38f, 0.44f, Tx().box(308).mid().fit().col(kGreyC));
      rows(170, 470, 264, 26, 0.74f, {plain("Open it"), plain("Copy code"), plain("Get a new code")}, u.home_win_row, 0, 3);
    }
    return {"Your own lobby.", {{"A", "Choose"}, {"B", "Back"}}};
  }
  Said answer_window() const {
    if (modal(150, 160, 490, 322, "FRIEND REQUEST")) {
      int ch = -1, costume = 0;
      for (const LobbyHome::Friend& f : home().friends) if (f.username == u.home_user) { ch = f.character; costume = f.costume; }
      stock(ch, costume, 196, 212, 34);
      text(u.home_name + " wants to be friends.", 242, 212, 0.56f, 0.62f, Tx().box(230).fit());
      rows(170, 470, 258, 26, 0.74f, {plain("Accept"), plain("Decline")}, u.home_win_row, 0, 2);
    }
    return {"Be friends?", {{"A", "Choose"}, {"B", "Later"}}};
  }
  Hints home_hints() const {
    if (u.home_area == LobbyUi::AtButtons) return {{"A", u.home_button ? "Your lobby" : "Enter code"}, {"B", "Back"}};
    if (u.home_area == LobbyUi::AtPast) return {{"A", "Join"}, {"Y", "Remove"}, {"B", "Back"}};
    const std::vector<FriendLine> lines = friend_lines(home());
    const LobbyHome::Friend* f = u.home_friend >= 0 && u.home_friend < (int)lines.size() ? lines[(size_t)u.home_friend].f : nullptr;
    if (f && f->link == LobbyHome::Incoming) return {{"A", "Answer"}, {"B", "Back"}};
    if (f && !f->lobby.empty()) return {{"A", "Join their lobby"}, {"B", "Back"}};
    return {{"B", "Back"}};
  }
