// The online session, for a match that was arranged outside Slippi's matchmaking (online/lobby_match.cpp, our lobby).
// Everything else uses slippi_online.h. Game thread only. Defined in slippi_online.cpp.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "slippi_net.h"

namespace slippi::online::session {
// Drops whatever connection there is, ready for a new one. False (the game shows the error) without networking.
bool prepare();
// Connects with the search's ticket: the game then reads the match state as after any search.
void start(const PlayerSelections& mine, const Matchmaking::MatchSearchSettings& search);
void drop();
NetplayClient* netplay();              // null until the match state has taken it over from matchmaking
PlayerSelections& local_selections();
}  // namespace slippi::online::session
