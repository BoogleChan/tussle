// YouGame online, module yg_session: the sign-in as the menus see it. Every request runs on its own
// thread; the menus only read a snapshot each frame and call begin/cancel/sign_out on a button press.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <string>

namespace online::yg::session {

enum class State {
  SignedOut,     // nothing saved, or signed out
  Checking,      // a saved sign-in is being checked with YouGame
  GettingCode,   // asking YouGame for a code
  ShowingCode,   // the code is on screen; waiting for the player to approve it
  SignedIn,
  Error,         // the last attempt failed (message says why); A tries again
};

struct Snapshot {
  State state = State::SignedOut;
  std::string user_code, link, link_short;   // ShowingCode
  std::string name, code;                    // SignedIn: the YouGame name and connect code
  std::string id;                            // SignedIn: the account's id
  std::string username;                      // SignedIn: what friends know the account by (yg_friends.h)
  std::string message;                       // Error, or a note (the code ran out)
  double runs_out = 0;                       // ShowingCode: when, in seconds of std::chrono::steady_clock
  int lasts_s = 0;                           // and how long the code lasts from the start
  uint64_t code_seq = 0;                     // goes up each time a new code is shown (copy it, open the link once)
  int listed = -1;                           // SignedIn: YouGame's page lists a release (1/0; -1 unread)
  std::string release;                       // that release: the one our tickets report
};

// Once: where the sign-in is kept (beside settings.ini), then checks a saved sign-in in the background.
void init(const std::string& settings_path);
Snapshot snapshot();
void begin_sign_in();   // SignedOut or Error: asks for a code
void cancel();          // ShowingCode or GettingCode: stops waiting
void sign_out();
// The YouGame page's rows (Settings > Online > YouGame): their values and descriptions.
std::string account_value(const Snapshot& s);       // "name (CODE#123)", "Not signed in", "Checking..."
std::string account_description(const Snapshot& s);
std::string sign_in_value(const Snapshot& s);       // the code while it waits for approval
std::string sign_in_description(const Snapshot& s);
// The page the player opens to approve the code: YouGame's own link, only on this site's address.
std::string approval_link(const Snapshot& s);

}  // namespace online::yg::session
