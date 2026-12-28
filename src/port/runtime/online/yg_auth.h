// YouGame online, module yg_auth: signing in to YouGame by code (OAuth 2.0 device authorization), keeping
// the sign-in, and making signed-in requests to the site. The player approves a short code on any device,
// so this works from a controller with no browser or YouGame app on this PC.
//
// The refresh token is kept in one file (init's path), encrypted for this Windows user (DPAPI). The game
// never keeps a password. Access tokens live in memory only.
//
// Requests (reference: melee-unlocked 1.0.95 port/app/launcher_yougame.cpp codeflow, token_site):
//   GET  /oauth/game-client?game=melee-unlocked          -> {client_id}
//   POST /oauth/device_authorization  client_id, scope=player, device_label
//        -> {device_code, user_code, verification_uri[_complete], interval, expires_in}
//   POST /oauth/token  grant_type=urn:ietf:params:oauth:grant-type:device_code, device_code, client_id
//        -> {access_token, refresh_token, expires_in} or {error: authorization_pending | slow_down | ...}
//   POST /oauth/token  grant_type=refresh_token, refresh_token, client_id
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <atomic>
#include <string>
#include "yg_http.h"

namespace online::yg::auth {

// Once, before anything else: where the encrypted sign-in is kept (a file beside settings.ini).
void init(const std::string& store_path);

// A sign-in was saved before (it may still have ended on YouGame's side; account::fetch tells).
bool has_saved_sign_in();

struct CodePrompt {
  bool ok = false;
  std::string user_code;   // what the player types or sees, e.g. "ABCD-EFGH"
  std::string link;        // where: the complete link (with the code in it) when YouGame gives one
  std::string link_short;  // the plain link (yougame.co/link) to show beside the code
  int expires_s = 0;
  std::string error;
};
// Blocking. Asks YouGame for a code. Starting again replaces a code not yet approved.
CodePrompt start();

enum class Wait { SignedIn, Cancelled, Expired, Failed };
// Blocking until the player approves the code, it runs out, it's refused, or *cancel becomes true.
// SignedIn: the sign-in is saved. *why says what happened otherwise.
Wait wait(const std::atomic<bool>* cancel, std::string* why);

// Forgets the sign-in (the file too).
void sign_out();

// A request to the YouGame site with the signed-in player's token (path from the site's root, e.g.
// "/api/multiplayer/code"). A 401 renews the token once and tries again. status 401 in the reply: the
// sign-in has ended (signed out on YouGame, or revoked); status 0: no answer or not signed in (see error).
http::Reply call(const std::string& method, const std::string& path, const std::string& json_body = {});

}  // namespace online::yg::auth
