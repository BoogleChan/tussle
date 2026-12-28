// YouGame online, module yg_account: who the signed-in player is on YouGame: their name, account id and
// connect code. Rank comes later (with Ranked).
//   GET /api/multiplayer/code  -> {code, account, name, username}
// Reference: melee-unlocked 1.0.95 port/app/launcher_yougame.cpp resume_token_impl, bridge mpCode.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <string>

namespace online::yg::account {

struct Account {
  bool ok = false;
  bool signed_out = false;   // YouGame says the sign-in has ended (or there is none)
  std::string name, id, code;
  std::string username;      // what their friends know them by ("ann-6530")
  std::string error;
};

// Blocking: one request.
Account fetch();

}  // namespace online::yg::account
