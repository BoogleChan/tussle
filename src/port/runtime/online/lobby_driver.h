// Which of this PC's controllers is its player's in a lobby: the one whose player pressed Online > Lobby, as the
// other online modes take theirs (gm_801677E8, the main port), whatever port it is plugged into. The lobby's screens,
// the room's select, the stage select, the match (source_host.cpp lobby_pads) and solo practice all ask here.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>

namespace online::lobby {

// driver: the controller that opened the lobby (0-3; -1 not known). on, guests: bit n for controller n, plugged in /
// played by a guest. While the driver is unplugged (or not known): the first one plugged in that no guest plays.
// -1: none. Port 1 always reads as plugged in when the keyboard feeds it, so "the first one" alone gave the room to
// the keyboard and left a controller in another port dead (the user, 2026-12-21).
inline int main_controller(int driver, uint8_t on, uint8_t guests) {
  const uint8_t free = (uint8_t)(on & ~guests & 15);
  if (driver >= 0 && driver < 4 && ((free >> driver) & 1)) return driver;
  for (int i = 0; i < 4; ++i) if ((free >> i) & 1) return i;
  return -1;
}

}  // namespace online::lobby
