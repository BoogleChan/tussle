// Options > Controllers on Native (Melee's Rumble with the controllers' settings beside it): the game's pages
// (src/sourceport/game/shim/mu_controllers*.c) through MuHostApi::controllers_menu. docs/controllers-menu-mockup-2026-12-24.md.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <functional>
#include "settings.h"

namespace app::controllers_menu {
struct Link {
  Settings* settings = nullptr;
  std::function<void()> apply;   // the settings, into effect
  std::function<void()> save;    // and into the file
};
void link(Link link);
int32_t call(int32_t op, int32_t a, int32_t b, void* io);   // on the game's thread
}  // namespace app::controllers_menu
