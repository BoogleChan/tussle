// SPDX-License-Identifier: GPL-2.0-or-later
#include "yg_match.h"
#include <chrono>
#include <cstdio>
#include <memory>
#include <mutex>
#include <random>
#include <thread>
#include "net_connect.h"
#include "yg_account.h"
#include "yg_env.h"
#include "yg_log.h"
#include "yg_rooms.h"
#include "yg_ticket.h"

namespace online::yg::match {
using json = nlohmann::json;
namespace {
uint64_t now_ms() {
  return (uint64_t)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
std::string str(const json& j, const char* k) { return j.is_object() && j.count(k) && j[k].is_string() ? j[k].get<std::string>() : std::string(); }
std::string hex64(uint64_t v) { char b[20]; std::snprintf(b, sizeof b, "%016llx", (unsigned long long)v); return b; }
uint64_t random64() {
  static std::mt19937_64 rng((uint64_t)std::chrono::high_resolution_clock::now().time_since_epoch().count() ^ 0x9E3779B97F4A7C15ull);
  return rng();
}

// The room kept for the match being played: pumped (pings, frames) on its own thread until end_match().
std::mutex g_mx;
std::unique_ptr<rooms::Room> g_room;
std::shared_ptr<std::atomic<bool>> g_keep_stop;
std::thread g_keep;

void keep(std::unique_ptr<rooms::Room> room) {
  end_match();
  std::lock_guard<std::mutex> lock(g_mx);
  g_room = std::move(room);
  auto stop = g_keep_stop = std::make_shared<std::atomic<bool>>(false);
  rooms::Room* r = g_room.get();
  g_keep = std::thread([r, stop] { while (!*stop && r->pump(250)) {} });
}
}  // namespace

void end_match() {
  std::unique_ptr<rooms::Room> room;
  std::thread t;
  {
    std::lock_guard<std::mutex> lock(g_mx);
    if (g_keep_stop) *g_keep_stop = true;
    t = std::move(g_keep);
    room = std::move(g_room);
  }
  if (t.joinable()) t.join();
  if (room) { room->leave(); log::line("match: left the room"); }
}

json ticket_for(const Side& me, const Side& them) {
  auto player = [](const Side& s, bool local) {
    const std::string ext = s.ext.empty() ? s.lan : s.ext;
    return json{{"uid", s.uid}, {"displayName", s.name.empty() ? s.code : s.name}, {"connectCode", s.code},
                {"port", s.slot + 1}, {"isLocalPlayer", local}, {"ipAddress", ext}, {"ipAddressLan", s.lan.empty() ? ext : s.lan}};
  };
  json players = json::array();
  // By port: Slippi reads the player list in port order.
  if (me.slot < them.slot) { players.push_back(player(me, true)); players.push_back(player(them, false)); }
  else { players.push_back(player(them, false)); players.push_back(player(me, true)); }
  const Side& first = me.slot == 0 ? me : them;
  return json{{"type", "get-ticket-resp"}, {"matchId", "yougame." + (first.match.empty() ? std::string("match") : first.match)},
              {"players", players}, {"isHost", me.slot == 0}, {"stages", json::array({0x2, 0x3, 0x8, 0x1C, 0x1F, 0x20})}};
}

bool read_candidate(const json& d, const std::string& compat, Side* out) {
  if (str(d, "kind") != "mu-cand" || !d.count("v") || !d["v"].is_number_integer() || d["v"].get<int>() != 2) return false;
  if (str(d, "compat") != compat) return false;
  out->lan = str(d, "lan"); out->ext = str(d, "ext");
  if (!out->lan.empty() && !net::valid_endpoint(out->lan)) out->lan.clear();
  if (!out->ext.empty() && !net::valid_endpoint(out->ext)) out->ext.clear();
  if (out->lan.empty() && out->ext.empty()) return false;
  out->code = str(d, "code").substr(0, 16);
  out->match = str(d, "match").substr(0, 64);
  out->name = str(d, "name").substr(0, 31);
  out->uid = str(d, "uid").substr(0, 64);
  return true;
}

Found find(compat::Mode mode, const std::string& direct_code, const std::atomic<bool>* cancel, bool static_engine) {
  Found f;
  end_match();   // a room left from the last match
  const account::Account me_account = account::fetch();
  if (!me_account.ok) { f.error = me_account.signed_out ? "Sign in to YouGame in Settings > Online > YouGame." : me_account.error; return f; }
  ticket::Search s;
  s.mode = mode;
  s.static_engine = static_engine;
  s.direct_code = direct_code;
  s.tag = env::kOwnTag;
  const std::string compat = compat::key(s.mode, s.static_engine, s.rules_digest, s.tag);
  rooms::Joined j = rooms::join(s, cancel);
  if (!j.ok) { f.error = j.error; return f; }
  // The match port: the address we tell the other side is the netplay's own.
  const net::Local local = net::prepare();
  if (!local.ok) { j.room->leave(); f.error = local.error; return f; }
  Side me;
  me.slot = j.my_slot; me.uid = me_account.id; me.name = me_account.name; me.code = me_account.code;
  me.lan = local.lan; me.ext = local.ext; me.match = hex64(random64());
  const json cand = {{"kind", "mu-cand"}, {"v", 2}, {"compat", compat}, {"code", me.code}, {"match", me.match},
                     {"lan", me.lan}, {"ext", me.ext}, {"token", hex64(random64() | 1)}, {"links", false},
                     {"name", me.name}, {"uid", me.uid}};
  Side them;
  them.slot = j.opponent.slot;
  bool have = false;
  uint64_t sent = 0;
  const uint64_t until = now_ms() + 15000;
  while (!have && !(cancel && *cancel)) {
    if (now_ms() - sent >= 1000) { j.room->send_to(j.opponent.connection, cand); sent = now_ms(); }
    if (!j.room->pump(100)) { f.error = "Lost the connection to the room"; return f; }
    if (j.room->opponents_left()) { j.room->leave(); f.error = "The other player left"; return f; }
    rooms::Message m;
    while (j.room->take(m))
      if (m.from == j.opponent.connection && read_candidate(m.d, compat, &them)) have = true;
    if (!have && now_ms() >= until) { j.room->leave(); f.error = "The other player didn't answer"; return f; }
  }
  if (!have) { j.room->leave(); f.error = "Cancelled"; return f; }
  j.room->send_to(j.opponent.connection, cand);   // once more: they may have joined our sends late
  them.slot = j.opponent.slot;
  log::line("match: both addresses known; connecting (I'm slot %d, %s)", me.slot,
            net::ip_of(me.ext) == net::ip_of(them.ext) && !them.lan.empty() ? "same network" : "over the internet");
  f.ticket = ticket_for(me, them);
  f.local_port = local.port;
  f.ok = true;
  keep(std::move(j.room));
  return f;
}

}  // namespace online::yg::match
