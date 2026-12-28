// YouGame online, module yg_env: which YouGame site this game uses. Production unless switched to staging
// (a tester's choice). Every other module asks here; nothing else names a site.
// Reference: melee-unlocked 1.0.95 port/app/launcher_yougame.cpp kProduction / kStaging, yougame_env.h.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <atomic>
#include <string>

namespace online::yg::env {

// The game as YouGame knows it. Melee Unlocked's creator allows forks to play under its listing (user, 2026-12-18).
inline constexpr const char* kSlug = "melee-unlocked";

// Our builds' own tag in the room key (yg_compat): YouGame only pairs copies of this game with each other,
// never with a Melee Unlocked player, until this game has a YouGame listing of its own (the user, 2026-12-18).
inline constexpr const char* kOwnTag = "crt";

inline std::atomic<bool>& staging_flag() { static std::atomic<bool> s{false}; return s; }
inline void set_staging(bool on) { staging_flag() = on; }
inline bool staging() { return staging_flag(); }
inline std::string site() { return staging() ? "https://staging.yougame.co" : "https://yougame.co"; }
inline std::string id() { return staging() ? "staging" : "production"; }

}  // namespace online::yg::env
