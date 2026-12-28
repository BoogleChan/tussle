// SPDX-License-Identifier: GPL-2.0-or-later
#include "online_menu.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <string>

#include "slippi_online.h"
#include "slippi_spectate.h"
#include "sound_menu.h"
#include "yg_session.h"

namespace mu {
#include "mu_host.h"
}

namespace app::online_menu {
namespace {
namespace yg = online::yg::session;
Link g_link;
bool g_changed = false;
bool g_none = false;   // the last look for a Slippi account found none
bool g_code = false;   // a YouGame code was shown when last asked,
bool g_ran_out = false;   // and it ran out before it was approved

int get(int k) {
  const Settings& s = *g_link.settings;
  switch (k) {
    case mu::MU_ONLINE_DELAY: return std::clamp(s.delay, 1, 9);
    case mu::MU_ONLINE_OFFLINE: return std::clamp(s.offline_delay, 0, 9);
    case mu::MU_ONLINE_AUTO: return s.auto_delay;
    case mu::MU_ONLINE_VARIABLE: return s.variable_delay;
    case mu::MU_ONLINE_SUGGEST: return s.input_suggestions;
    case mu::MU_ONLINE_CHAT: return std::clamp(s.chat, 0, 2);
    case mu::MU_ONLINE_SPECTATORS: return s.spectator;
    case mu::MU_ONLINE_PING: return s.ping_display;
    case mu::MU_ONLINE_SKINS: return s.other_skins != 0;
    case mu::MU_ONLINE_EARLY: return s.early_inputs;
    default: return 0;
  }
}

bool set(int k, int v) {
  Settings& s = *g_link.settings;
  const bool on = v != 0;
  switch (k) {
    case mu::MU_ONLINE_DELAY: s.delay = std::clamp(v, 1, 9); break;
    case mu::MU_ONLINE_OFFLINE: s.offline_delay = std::clamp(v, 0, 9); break;
    case mu::MU_ONLINE_AUTO: s.auto_delay = on; break;
    case mu::MU_ONLINE_VARIABLE: s.variable_delay = on; break;
    case mu::MU_ONLINE_SUGGEST: s.input_suggestions = on; break;
    case mu::MU_ONLINE_CHAT: s.chat = std::clamp(v, 0, 2); break;
    case mu::MU_ONLINE_SPECTATORS:
      s.spectator = on;
      g_link.post([on, port = s.spectator_port] { slippi::spectate::set(on, port); });   // it waits for its thread
      break;
    case mu::MU_ONLINE_PING: s.ping_display = on; break;
    case mu::MU_ONLINE_SKINS: s.other_skins = on; break;
    case mu::MU_ONLINE_EARLY: s.early_inputs = on; break;
    default: return false;
  }
  g_link.apply();
  g_changed = true;
  return true;
}

template <size_t N> void copy(char (&to)[N], const std::string& s) {
  const size_t n = std::min(N - 1, s.size());
  std::memcpy(to, s.data(), n);
  to[n] = 0;
}
// A name in the letters the game's font has; one with none of them is told by its code.
std::string plain(const std::string& name, const std::string& code) {
  const std::string s = sound_menu::font_name(name, 0);
  return s == "Device 0" ? code : s;
}

void status(mu::MuOnlineStatus& s) {
  std::memset(&s, 0, sizeof s);
  const int looked = slippi::online::account_looked();
  const slippi::online::Account me = slippi::online::account_now();
  if (looked == 1) g_none = !me.in;
  if (me.in) g_none = false;
  s.slippi = looked == 0 ? mu::MU_SLIPPI_LOOKING : me.in ? mu::MU_SLIPPI_IN : g_none ? mu::MU_SLIPPI_NONE : mu::MU_SLIPPI_OUT;
  if (me.in) { copy(s.slippi_name, plain(me.name, me.code)); copy(s.slippi_code, me.code); }
  g_link.show_code();
  const yg::Snapshot y = yg::snapshot();
  if (y.state == yg::State::ShowingCode) g_code = true;
  else if (g_code) { g_code = false; g_ran_out = y.state == yg::State::SignedOut && !y.message.empty(); }
  switch (y.state) {
    case yg::State::SignedOut: s.yougame = mu::MU_YOUGAME_OUT; s.ran_out = g_ran_out; break;
    case yg::State::Checking: s.yougame = mu::MU_YOUGAME_CHECKING; break;
    case yg::State::GettingCode: s.yougame = mu::MU_YOUGAME_ASKING; break;
    case yg::State::ShowingCode: {
      s.yougame = mu::MU_YOUGAME_CODE;
      copy(s.user_code, y.user_code);
      const double now = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
      s.left = y.lasts_s > 0 ? std::clamp((int)((y.runs_out - now) / y.lasts_s * 1000), 0, 1000) : 1000;
      break;
    }
    case yg::State::SignedIn: s.yougame = mu::MU_YOUGAME_IN; copy(s.name, plain(y.name, y.code)); copy(s.code, y.code); break;
    case yg::State::Error: s.yougame = mu::MU_YOUGAME_FAILED; copy(s.message, y.message); break;
  }
}
}  // namespace

void link(Link link) { g_link = std::move(link); }

int32_t call(int32_t op, int32_t a, int32_t b, void* io) {
  if (!g_link.settings) return 0;
  switch (op) {
    case mu::MU_ONLINE_OP_OPEN: g_none = g_changed = g_code = g_ran_out = false; g_link.yougame(); return 1;
    case mu::MU_ONLINE_OP_GET: return get(a);
    case mu::MU_ONLINE_OP_SET: return set(a, b);
    case mu::MU_ONLINE_OP_STATUS: status(*(mu::MuOnlineStatus*)io); return 1;
    case mu::MU_ONLINE_OP_LOG_IN: g_none = false; slippi::online::account_look(); return 1;
    case mu::MU_ONLINE_OP_LOG_OUT: slippi::online::account_log_out(); return 1;
    case mu::MU_ONLINE_OP_SIGN_IN:
      g_code = g_ran_out = false;
      if (yg::snapshot().state == yg::State::ShowingCode) yg::cancel();
      yg::begin_sign_in();
      return 1;
    case mu::MU_ONLINE_OP_CANCEL: g_code = false; yg::cancel(); return 1;
    case mu::MU_ONLINE_OP_SIGN_OUT: yg::sign_out(); return 1;
    case mu::MU_ONLINE_OP_CLOSE:
      if (g_changed) g_link.save();
      g_changed = false;
      return 1;
    default: return 0;
  }
}
}  // namespace app::online_menu
