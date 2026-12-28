// The port's audio settings on Melee's own Options > Sound, for Native (docs/sound-menu-mockup-2026-12-23.md):
// MuHostApi::sound_menu. The sound devices are listed on a thread, so the game never waits for Windows.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <functional>
#include <string>

namespace sound_menu {
// abi/mu_host.h's MU_SOUND_MASTER ... (checked in sound_menu.cpp).
enum Setting { Volume = 0, Output = 1, Buffer = 2, Device = 3, Replay = 4, Voices = 5 };
// The settings, kept by main.cpp; all on the game's thread.
struct Link {
  std::function<int(int setting)> get;                 // all but the device
  std::function<void(int setting, int value)> set;
  std::function<std::string()> device;                 // its id, "" Windows' default
  std::function<void(const std::string& id)> set_device;
  std::function<void()> save;                          // the settings file
  std::function<void(std::function<void()>)> post;     // runs a job off the game's thread
};
void link(Link link);   // none: the screen is the game's alone
int32_t call(int32_t op, int32_t a, int32_t b, void* io);
// A device's name in the letters the game's font has; `number` when none are left.
std::string font_name(const std::string& utf8, int number);
}  // namespace sound_menu
