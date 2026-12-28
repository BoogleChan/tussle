// The online settings on Native, on Melee's Online Play > Settings and Options > Online: the game's pages
// (src/sourceport/game/shim/mu_online_settings*.c) through MuHostApi::online_menu. docs/online-settings-mockup-2026-12-24.md.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <functional>
#include "settings.h"

namespace app::online_menu {
struct Link {
  Settings* settings = nullptr;
  std::function<void()> apply;       // the settings, into effect
  std::function<void()> save;        // and into the file
  std::function<void(std::function<void()>)> post;   // a job off the game's thread
  std::function<void()> yougame;     // YouGame's sign-in is ready to ask about (launcher::yougame_ready)
  std::function<void()> show_code;   // each frame: a new code is copied and YouGame's page opened (launcher::yougame_show_code)
};
void link(Link link);
int32_t call(int32_t op, int32_t a, int32_t b, void* io);   // on the game's thread
}  // namespace app::online_menu
