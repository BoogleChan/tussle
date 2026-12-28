// The online settings' host half (app/online_menu.cpp): each setting keeps its limits, is applied at once and saved once when the
// menu closes, and the two accounts are told to the game as they are. The accounts themselves are stood in for.
//   g++ -std=c++17 -DNOMINMAX -Iruntime -Iruntime/abi -Iruntime/hle -Iruntime/host -Iruntime/online -Iapp tests/online_menu_test.cpp app/online_menu.cpp
// SPDX-License-Identifier: GPL-2.0-or-later
#include <chrono>
#include <cstdio>
#include <cstring>
#include "online_menu.h"
#include "slippi_online.h"
#include "slippi_spectate.h"
#include "sound_menu.h"
#include "yg_session.h"
namespace mu {
#include "mu_host.h"
}
using namespace mu;
namespace yg = online::yg::session;

static int g_failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++g_failures; } } while (0)

static slippi::online::Account g_account;
static int g_looked = -1, g_looks = 0, g_spectate = -1, g_begun = 0, g_cancelled = 0;
static yg::Snapshot g_yg;
namespace slippi::online {
Account account_now() { return g_account; }
void account_look() { ++g_looks; g_looked = 0; }
int account_looked() { const int n = g_looked; if (n == 1) g_looked = -1; return n; }
void account_log_out() { g_account = {}; }
}
namespace slippi::spectate { void set(bool on, int) { g_spectate = on; } }
namespace sound_menu { std::string font_name(const std::string& s, int) { return (unsigned char)s[0] < 128 ? s : "Device 0"; } }
namespace online::yg::session {
Snapshot snapshot() { return g_yg; }
void begin_sign_in() { ++g_begun; g_yg = {}; g_yg.state = State::GettingCode; }
void cancel() { ++g_cancelled; g_yg = {}; }
void sign_out() { g_yg = {}; }
}

static int op(int o, int a = 0, int b = 0, void* io = nullptr) { return app::online_menu::call(o, a, b, io); }
static MuOnlineStatus now() { MuOnlineStatus s; op(MU_ONLINE_OP_STATUS, 0, 0, &s); return s; }

int main() {
  CHECK(op(MU_ONLINE_OP_OPEN) == 0);   // not linked: the menus stay the game's
  app::Settings set;
  int applied = 0, saved = 0, codes = 0, ready = 0;
  app::online_menu::Link l;
  l.settings = &set;
  l.apply = [&] { ++applied; };
  l.save = [&] { ++saved; };
  l.post = [](std::function<void()> f) { f(); };
  l.yougame = [&] { ++ready; };
  l.show_code = [&] { ++codes; };
  app::online_menu::link(l);

  CHECK(op(MU_ONLINE_OP_OPEN) == 1 && ready == 1);
  op(MU_ONLINE_OP_CLOSE);
  CHECK(saved == 0);   // nothing changed

  static const int most[MU_ONLINE_SETTINGS] = {9, 9, 1, 1, 1, 2, 1, 1, 1, 1};
  op(MU_ONLINE_OP_OPEN);
  for (int k = 0; k < MU_ONLINE_SETTINGS; ++k) {
    const int least = k == MU_ONLINE_DELAY;
    for (int v = least; v <= most[k]; ++v) { op(MU_ONLINE_OP_SET, k, v); CHECK(op(MU_ONLINE_OP_GET, k) == v); }
    op(MU_ONLINE_OP_SET, k, 99); CHECK(op(MU_ONLINE_OP_GET, k) == most[k]);
    op(MU_ONLINE_OP_SET, k, least); CHECK(op(MU_ONLINE_OP_GET, k) == least);
  }
  CHECK(op(MU_ONLINE_OP_SET, MU_ONLINE_SETTINGS, 1) == 0);
  CHECK(set.delay == 1 && set.offline_delay == 0 && !set.auto_delay && !set.ping_display && set.chat == 0 && g_spectate == 0);
  CHECK(applied > 20 && saved == 0);
  op(MU_ONLINE_OP_CLOSE);
  op(MU_ONLINE_OP_CLOSE);
  CHECK(saved == 1);

  // Slippi: looked for and not found, found, logged out.
  CHECK(now().slippi == MU_SLIPPI_OUT);
  op(MU_ONLINE_OP_LOG_IN);
  CHECK(g_looks == 1 && now().slippi == MU_SLIPPI_LOOKING);
  g_looked = 1;
  CHECK(now().slippi == MU_SLIPPI_NONE && now().slippi == MU_SLIPPI_NONE);
  op(MU_ONLINE_OP_LOG_IN);
  g_looked = 1; g_account = {true, "Plum", "PLUM#482"};
  MuOnlineStatus s = now();
  CHECK(s.slippi == MU_SLIPPI_IN && !std::strcmp(s.slippi_name, "Plum") && !std::strcmp(s.slippi_code, "PLUM#482"));
  g_account.name = "\xe3\x83\x97";   // no letter the game's font has: the code instead
  CHECK(!std::strcmp(now().slippi_name, "PLUM#482"));
  g_account.name.assign(500, 'x');
  CHECK(std::strlen(now().slippi_name) == sizeof s.slippi_name - 1);
  op(MU_ONLINE_OP_LOG_OUT);
  CHECK(now().slippi == MU_SLIPPI_OUT);

  // YouGame: a code, how long it lasts, run out, a new one, approved, signed out.
  CHECK(now().yougame == MU_YOUGAME_OUT);
  op(MU_ONLINE_OP_SIGN_IN);
  CHECK(g_begun == 1 && now().yougame == MU_YOUGAME_ASKING);
  const double t = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
  g_yg.state = yg::State::ShowingCode; g_yg.user_code = "WDJB-MJHT"; g_yg.lasts_s = 600; g_yg.runs_out = t + 300;
  s = now();
  CHECK(s.yougame == MU_YOUGAME_CODE && !std::strcmp(s.user_code, "WDJB-MJHT") && s.left >= 495 && s.left <= 500);
  g_yg = {}; g_yg.message = "The code ran out.";
  CHECK(now().yougame == MU_YOUGAME_OUT && now().ran_out);
  op(MU_ONLINE_OP_SIGN_IN);
  CHECK(g_begun == 2 && !now().ran_out);
  op(MU_ONLINE_OP_CANCEL);
  CHECK(g_cancelled == 1 && now().yougame == MU_YOUGAME_OUT && !now().ran_out);
  g_yg.state = yg::State::SignedIn; g_yg.name = "Plum"; g_yg.code = "PLUM#1";
  s = now();
  CHECK(s.yougame == MU_YOUGAME_IN && !std::strcmp(s.name, "Plum") && !std::strcmp(s.code, "PLUM#1"));
  op(MU_ONLINE_OP_SIGN_OUT);
  CHECK(now().yougame == MU_YOUGAME_OUT);
  g_yg.state = yg::State::Error; g_yg.message = std::string(400, 'e');
  s = now();
  CHECK(s.yougame == MU_YOUGAME_FAILED && std::strlen(s.message) == sizeof s.message - 1);
  CHECK(codes > 0);
  std::printf(g_failures ? "%d failed\n" : "online_menu: ok\n", g_failures);
  return g_failures != 0;
}
