// The lobby, module lobby_watch: a room's match streamed to the room's other PCs (see lobby_watch.h).
// SPDX-License-Identifier: GPL-2.0-or-later
#include "lobby_watch.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <deque>
#include <future>
#include <map>
#include <mutex>
#include <set>
#include <thread>
#include <enet/enet.h>
#include "net_connect.h"
#include "yg_log.h"

namespace online::lobby::watch {
namespace log = online::yg::log;

namespace {
constexpr uint64_t kNoteEveryMs = 1000;   // "watch" / "cast" while a side still waits for the other
constexpr uint64_t kRetryMs = 3000;       // a connect attempt that failed is tried again after this
constexpr size_t kPacketBytes = 16 * 1024;
constexpr uint8_t kHello = 1, kData = 2, kWhere = 3, kHave = 4;
constexpr size_t kPeers = 256;            // up to four connections a watcher (two addresses, both ways) in a lobby of 64
// What a late watcher is behind by goes out at a limited rate, shared by all who catch up, so that a player's own match
// keeps its connection: slower while the watchers' pings rise, faster while they don't. What is made now always goes.
constexpr size_t kLiveBytes = 16 * 1024;  // no further behind than this: with the match
constexpr double kRateMin = 64 * 1024, kRateMax = 512 * 1024, kRateFirst = 256 * 1024;   // bytes a second
constexpr uint32_t kPingRise = 60;        // ms over the lowest seen
constexpr uint32_t kQueueMax = 48 * 1024; // sent and not yet answered, for one who catches up
constexpr uint64_t kWhereEveryMs = 100, kWhereAnywayMs = 500;
constexpr uint64_t kForgetMs = 5000;      // a watcher without a connection that no longer asks
// A big room: the match's PC sends to this many, and each of those on to a few more.
constexpr size_t kDirect = 8, kRelayed = 6;
constexpr uint64_t kSoonMs = 5000;        // for one of the eight to be ready to
constexpr uint64_t kRelayMs = 8000;       // not reached through another watcher by then: from the match's PC

void put32(std::vector<uint8_t>& b, uint32_t v) {
  for (int i = 0; i < 4; ++i) b.push_back(uint8_t(v >> (8 * i)));
}
uint32_t get32(const uint8_t* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }

bool to_address(const std::string& endpoint, ENetAddress& out) {
  const size_t colon = endpoint.rfind(':');
  if (colon == std::string::npos || !online::net::valid_endpoint(endpoint)) return false;
  if (enet_address_set_host(&out, endpoint.substr(0, colon).c_str()) != 0) return false;
  out.port = (uint16_t)std::atoi(endpoint.c_str() + colon + 1);
  return true;
}

std::string text(const json& d, const char* key) {
  return d.is_object() && d.count(key) && d[key].is_string() ? d[key].get<std::string>() : std::string();
}

bool enet_ready() {
  static const bool ok = enet_initialize() == 0;
  return ok;
}

// A connect attempt toward one side, on both of its addresses (LAN and internet).
struct Attempts {
  std::vector<ENetPeer*> peers;   // not connected yet
  uint64_t at = 0;
};
}  // namespace

struct Node::Impl {
  // The caster's recording (game thread -> lobby thread).
  struct Game { uint32_t id = 0; std::vector<uint8_t> bytes; };
  mutable std::mutex feed_mx;
  std::atomic<bool> casting{false};
  std::deque<Game> games;
  uint32_t next_game = 0;
  std::atomic<bool> playing{false};   // this PC is one of the match's
  bool open = false;                  // its game now goes into `games`

  // The watcher's stream (lobby thread -> game thread).
  mutable std::mutex in_mx;
  std::deque<Chunk> in;
  std::atomic<bool> receiving{false};

  // The lobby thread's.
  std::string match;
  bool caster = false, watcher = false;
  std::future<online::net::Local> prepare;
  online::net::Local local;
  bool prepared = false, failed = false;
  ENetHost* host = nullptr;
  uint64_t last_note = 0;
  uint64_t asked_at = 0;      // the watcher's first note; told = no answer has been logged
  bool told = false;
  // Those this PC sends to, by id: the caster's watchers, or the ones a watcher passes the match on to.
  struct Viewer {
    std::string lan, ext;
    ENetPeer* peer = nullptr;   // connected, said hello
    Attempts tries;
    uint32_t game = 0;
    size_t offset = 0;
    uint64_t asked = 0;         // its last note, or its connection's end
    uint64_t since = 0;         // connected
    uint64_t where_at = 0;
    size_t where = 0;           // the total it was told last
    uint32_t ping = 0;          // the lowest seen
    bool relays = false;        // it can pass the match on
  };
  std::map<std::string, Viewer> viewers;
  // The caster's: watchers that get the match from another watcher.
  struct Via { std::string from; uint64_t at = 0, asked = 0; };
  std::map<std::string, Via> via;
  std::map<std::string, uint64_t> soon;   // waiting for one who can (when it first asked)
  std::set<std::string> direct;   // the other way didn't reach them
  double rate = kRateFirst, budget = 0;
  uint64_t stepped = 0, rated = 0;
  // The watcher's caster.
  std::string caster_lan, caster_ext;
  ENetPeer* caster_peer = nullptr;
  Attempts caster_tries;
  std::string from;               // who sends it: the caster, or the watcher it named
  uint32_t in_game = 0;
  size_t in_have = 0;
  uint64_t heard_at = 0;
  uint32_t in_got_game = 0;       // in_game and in_have for the game's thread (in_mx)
  size_t in_got = 0;
  uint32_t where_game = 0;        // how much of a game its caster has made (in_mx)
  size_t where = 0;
  std::atomic<bool> linked{false};
  std::atomic<uint64_t> sent{0}, received{0};

  void drop_connections() {
    if (host) {   // the other sides hear it at once
      for (size_t i = 0; i < host->peerCount; ++i)
        if (host->peers[i].state == ENET_PEER_STATE_CONNECTED) enet_peer_disconnect_now(&host->peers[i], 0);
      enet_host_destroy(host);
      host = nullptr;
    }
    viewers.clear();
    via.clear();
    soon.clear();
    direct.clear();
    caster_lan.clear(); caster_ext.clear();
    caster_peer = nullptr;
    caster_tries = {};
    from.clear();
    receiving = linked = false;
    rate = kRateFirst; budget = 0; stepped = rated = 0;
  }
  void reset() {
    drop_connections();
    if (prepare.valid()) {   // net::prepare blocks for up to ~3 s: the lobby loop doesn't wait for it
      std::thread([f = std::move(prepare)]() mutable { f.wait(); }).detach();
    }
    local = {};
    prepared = failed = false;
    last_note = 0;
    asked_at = 0; told = false;
    in_game = 0; in_have = 0;
    heard_at = 0;
    std::lock_guard<std::mutex> lock(in_mx);
    where_game = in_got_game = 0; where = in_got = 0;
  }
  // Another PC casts from here on: the connections begin anew, on the port there is.
  void drop_streams_source() {
    source("");
    for (auto& v : viewers) if (v.second.peer) enet_peer_disconnect_now(v.second.peer, 0);
    viewers.clear();
    last_note = asked_at = 0;
    told = false;
  }
  // The watcher gets the match from someone else: what it has stays.
  void source(const std::string& id) {
    if (from == id) return;
    from = id;
    for (ENetPeer* p : caster_tries.peers) enet_peer_reset(p);
    caster_tries = {};
    if (caster_peer) enet_peer_disconnect_now(caster_peer, 0);
    caster_peer = nullptr;
    receiving = linked = false;
    caster_lan.clear(); caster_ext.clear();
  }

  void connect_to(Attempts& a, const std::string& lan, const std::string& ext, uint64_t now) {
    if (!host || !a.peers.empty() || (a.at && now - a.at < kRetryMs) || (lan.empty() && ext.empty())) return;
    a.at = now;
    for (const std::string* e : {&lan, &ext}) {
      ENetAddress addr;
      if (e->empty() || !to_address(*e, addr)) continue;
      if (ENetPeer* p = enet_host_connect(host, &addr, 1, 0)) a.peers.push_back(p);
    }
  }
  static void forget(Attempts& a, ENetPeer* p) { a.peers.erase(std::remove(a.peers.begin(), a.peers.end(), p), a.peers.end()); }

  void on_connect(ENetPeer* p) {
    for (auto& v : viewers) forget(v.second.tries, p);
    forget(caster_tries, p);
    if (watcher) {   // every connection says who this is; the caster keeps the first per watcher
      std::vector<uint8_t> b{kHello};
      b.insert(b.end(), me.begin(), me.end());
      enet_peer_send(p, 0, enet_packet_create(b.data(), b.size(), ENET_PACKET_FLAG_RELIABLE));
      if (in_game) {   // it goes on from what is here already
        b.assign(1, kHave);
        put32(b, in_game);
        put32(b, (uint32_t)in_have);
        enet_peer_send(p, 0, enet_packet_create(b.data(), b.size(), ENET_PACKET_FLAG_RELIABLE));
      }
      if (!caster_peer) { caster_peer = p; linked = true; heard_at = now; }
    }
  }
  void on_disconnect(ENetPeer* p) {
    for (auto& v : viewers) {
      forget(v.second.tries, p);
      if (v.second.peer == p) {
        v.second.peer = nullptr;
        v.second.game = 0; v.second.offset = 0;   // again from the game's start, or where it says it is (kHave)
        v.second.asked = now;
        log::line("lobby: watch: a watcher's connection went");
      }
    }
    forget(caster_tries, p);
    if (caster_peer == p) {
      caster_peer = nullptr;
      receiving = linked = false;
      log::line("lobby: watch: the caster's connection went");
    }
  }
  void on_receive(ENetPeer* p, const uint8_t* b, size_t n) {
    if (n < 1) return;
    if (b[0] == kHello) {
      const std::string id(reinterpret_cast<const char*>(b + 1), n - 1);
      if (id.empty() || std::find(pcs.begin(), pcs.end(), id) != pcs.end()) return;   // a player of the match
      if (!caster && !viewers.count(id)) return;   // a watcher sends only to those the caster gave it
      auto it = viewers.emplace(id, Viewer()).first;   // its "watch" note may still be on its way
      if (!it->second.peer) {
        it->second.peer = p;
        it->second.game = 0; it->second.offset = 0;
        it->second.since = it->second.asked = now;
        it->second.where_at = 0; it->second.where = 0; it->second.ping = 0;
        log::line("lobby: watch: a watcher connected (%zu %s)", connected_viewers(), caster ? "watching" : "from this PC");
      }
      return;
    }
    if (b[0] == kHave && n >= 9) {
      for (auto& v : viewers) {
        if (v.second.peer != p) continue;
        std::lock_guard<std::mutex> lock(feed_mx);
        if (games.empty() || games.back().id != get32(b + 1)) break;
        v.second.game = games.back().id;
        v.second.offset = std::max(v.second.offset, std::min<size_t>(get32(b + 5), games.back().bytes.size()));
      }
      return;
    }
    if (watcher && b[0] == kWhere && n >= 9 && (p == caster_peer || !caster_peer)) {
      heard_at = now;
      std::lock_guard<std::mutex> lock(in_mx);
      const uint32_t game = get32(b + 1);
      const size_t total = get32(b + 5);
      if (game > where_game) { where_game = game; where = total; }
      else if (game == where_game) where = std::max(where, total);
      return;
    }
    if (watcher && b[0] == kData && n >= 9) {
      if (!caster_peer) { caster_peer = p; linked = true; }   // (its first connection went, this one stayed)
      if (p == caster_peer) heard_at = now;
      const uint32_t game = get32(b + 1);
      const size_t offset = get32(b + 5), size = n - 9;
      if (game < in_game) return;
      if (game != in_game) {
        if (offset != 0) return;   // a game's bytes come from its start
        in_game = game; in_have = 0;
      }
      if (offset > in_have || offset + size <= in_have) return;
      const size_t skip = in_have - offset;
      Chunk c;
      c.match = match; c.game = game;
      c.bytes.assign(b + 9 + skip, b + n);
      {   // kept to pass on
        std::lock_guard<std::mutex> lock(feed_mx);
        if (games.empty() || games.back().id != game) games.push_back({game, {}});
        while (games.size() > 1) games.pop_front();
        games.back().bytes.insert(games.back().bytes.end(), c.bytes.begin(), c.bytes.end());
      }
      in_have += c.bytes.size();
      received += c.bytes.size();
      if (!receiving.exchange(true)) log::line("lobby: watch: the match's stream is coming");
      std::lock_guard<std::mutex> lock(in_mx);
      in_got_game = game; in_got = in_have;
      in.push_back(std::move(c));
    }
  }
  size_t connected_viewers() const {
    size_t n = 0;
    for (const auto& v : viewers) n += v.second.peer != nullptr;
    return n;
  }
  // How much of the game its caster has made: this PC's own, or as this watcher was told.
  size_t made(const Game& g) {
    if (caster) return g.bytes.size();
    std::lock_guard<std::mutex> lock(in_mx);
    return where_game == g.id ? std::max(where, g.bytes.size()) : g.bytes.size();
  }
  void send(Viewer& w, const Game& g, size_t most) {
    while (w.offset < g.bytes.size() && most > 0) {
      const size_t size = std::min({kPacketBytes, g.bytes.size() - w.offset, most});
      std::vector<uint8_t> b{kData};
      put32(b, g.id);
      put32(b, (uint32_t)w.offset);
      b.insert(b.end(), g.bytes.begin() + (ptrdiff_t)w.offset, g.bytes.begin() + (ptrdiff_t)(w.offset + size));
      if (enet_peer_send(w.peer, 0, enet_packet_create(b.data(), b.size(), ENET_PACKET_FLAG_RELIABLE)) != 0) break;
      w.offset += size;
      most -= size;
      sent += size;
    }
  }
  // Sent to a peer and not answered yet, waiting in its queue or on its way.
  static size_t unanswered(ENetPeer* p) {
    size_t n = 0;
    for (ENetList* l : {&p->sentReliableCommands, &p->outgoingReliableCommands})
      for (ENetListIterator i = enet_list_begin(l); i != enet_list_end(l); i = enet_list_next(i))
        n += reinterpret_cast<ENetOutgoingCommand*>(i)->fragmentLength;
    return n;
  }
  void send_games() {
    const uint64_t passed = stepped ? std::min<uint64_t>(now - stepped, 250) : 0;
    stepped = now;
    std::lock_guard<std::mutex> lock(feed_mx);
    if (games.empty()) return;
    const Game& g = games.back();
    const size_t total = made(g);
    std::vector<Viewer*> late;
    bool rises = false;
    for (auto& v : viewers) {
      Viewer& w = v.second;
      if (!w.peer || w.peer->state != ENET_PEER_STATE_CONNECTED) continue;
      if (w.game != g.id) { w.game = g.id; w.offset = 0; w.where = 0; w.where_at = 0; }
      if (w.peer->lastReceiveTime && w.since + 1000 < now) {
        w.ping = w.ping ? std::min(w.ping, w.peer->roundTripTime) : w.peer->roundTripTime;
        rises |= w.peer->roundTripTime > w.ping + kPingRise;
      }
      // (told out of order, so it isn't behind the bytes themselves)
      if ((total != w.where && now - w.where_at >= kWhereEveryMs) || now - w.where_at >= kWhereAnywayMs) {
        if (caster || (linked && now - heard_at < 2000)) {
          std::vector<uint8_t> b{kWhere};
          put32(b, g.id);
          put32(b, (uint32_t)total);
          enet_peer_send(w.peer, 0, enet_packet_create(b.data(), b.size(), ENET_PACKET_FLAG_UNSEQUENCED));
          w.where = total;
          w.where_at = now;
        }
      }
      if (g.bytes.size() - w.offset <= kLiveBytes) send(w, g, kLiveBytes);
      else late.push_back(&w);
    }
    if (late.empty()) { budget = 0; return; }
    if (now - rated >= 250) {
      rated = now;
      rate = rises ? std::max(kRateMin, rate * 0.6) : std::min(kRateMax, rate + 32 * 1024);
    }
    budget = std::min(budget + rate * (double)passed / 1000.0, 64.0 * 1024);
    size_t left = late.size();
    for (Viewer* w : late) {
      const size_t share = (size_t)(budget / (double)left--);
      const size_t queued = unanswered(w->peer);
      const size_t before = w->offset;
      if (queued < kQueueMax && share >= 1024) send(*w, g, std::min(share, kQueueMax - queued));
      budget -= (double)(w->offset - before);
    }
  }
  // The caster: who sends to this watcher, asking now. Empty: this PC does.
  std::string give(const std::string& id, bool passes_on) {
    if (auto it = via.find(id); it != via.end()) {
      it->second.asked = now;
      const auto from_it = viewers.find(it->second.from);
      if (now - it->second.at < kRelayMs && from_it != viewers.end() && from_it->second.peer) return it->second.from;
      if (now - it->second.at >= kRelayMs && now - it->second.at < 2 * kRelayMs) direct.insert(id);   // it was never reached that way
      via.erase(it);
    }
    if (viewers.count(id) || direct.count(id) || !passes_on || viewers.size() < kDirect) return {};
    std::string best;
    size_t least = kRelayed;
    for (const auto& v : viewers) {
      if (!v.second.peer || !v.second.relays || now - v.second.since < 1000) continue;
      size_t n = 0;
      for (const auto& c : via) n += c.second.from == v.first;
      if (n < least) { least = n; best = v.first; }
    }
    if (!best.empty()) { via[id] = {best, now, now}; soon.erase(id); return best; }
    // Everyone came at once: those who can pass it on are still connecting. It asks again in a second.
    const uint64_t first = soon.emplace(id, now).first->second;
    return now - first < kSoonMs ? "?" : std::string();
  }

  uint64_t now = 0;
  std::string me;
  std::vector<std::string> pcs;
};

Node::Node() : d_(new Impl) {}
Node::~Node() { stop(); delete d_; }

void Node::feed_begin() {
  if (!d_->playing.load()) return;
  std::lock_guard<std::mutex> lock(d_->feed_mx);
  ++d_->next_game;   // (every PC of the match counts: another may have to cast the next one)
  d_->open = d_->casting.load();
  if (!d_->open) return;
  d_->games.push_back({d_->next_game, {}});
  while (d_->games.size() > 2) d_->games.pop_front();
}
void Node::feed(const uint8_t* data, size_t size) {
  if (!d_->casting.load() || !data || !size) return;
  std::lock_guard<std::mutex> lock(d_->feed_mx);
  if (d_->games.empty() || !d_->open) return;
  std::vector<uint8_t>& b = d_->games.back().bytes;
  if (b.size() + size > 64u * 1024u * 1024u) return;   // a game is a few megabytes at most
  b.insert(b.end(), data, data + size);
}
bool Node::casting() const { return d_->casting.load(); }

bool Node::take(Chunk& out) {
  std::lock_guard<std::mutex> lock(d_->in_mx);
  if (d_->in.empty()) return false;
  out = std::move(d_->in.front());
  d_->in.pop_front();
  while (!d_->in.empty() && d_->in.front().match == out.match && d_->in.front().game == out.game) {
    out.bytes.insert(out.bytes.end(), d_->in.front().bytes.begin(), d_->in.front().bytes.end());
    d_->in.pop_front();
  }
  return true;
}
bool Node::receiving() const { return d_->receiving.load(); }
bool Node::linked() const { return d_->linked.load(); }
size_t Node::to_come(uint32_t game) const {
  std::lock_guard<std::mutex> lock(d_->in_mx);
  const size_t have = d_->in_got_game == game ? d_->in_got : 0;
  return d_->where_game == game && d_->where > have ? d_->where - have : 0;
}

void Node::step(const std::string& me, const std::string& match, const std::vector<std::string>& pcs, bool allowed,
                uint64_t now, const std::vector<Session::Note>& notes, const Tell& tell_all) {
  Impl& k = *d_;
  k.now = now;
  const bool in_match = !match.empty() && !pcs.empty() && !me.empty();
  const bool caster = in_match && pcs.front() == me;
  const bool watcher = in_match && allowed && std::find(pcs.begin(), pcs.end(), me) == pcs.end();
  if (match == k.match && !k.pcs.empty() && !pcs.empty() && pcs.front() != k.pcs.front() && caster != k.caster && caster) {
    // The PC that cast the match left it and it goes on: this one casts, from its next game on (this one's recording isn't
    // the bytes the watchers have).
    log::line("lobby: watch: match %s: its caster left; this PC casts the next game", match.c_str());
    k.reset();
    k.caster = true;
    k.pcs = pcs;
    { std::lock_guard<std::mutex> lock(k.feed_mx); k.games.clear(); k.open = false; }
    k.casting = true;
  } else if (match == k.match && watcher && k.watcher && !k.pcs.empty() && pcs.front() != k.pcs.front()) {
    log::line("lobby: watch: match %s: another PC casts it now", match.c_str());
    k.drop_streams_source();
    k.pcs = pcs;
  }
  if (match != k.match || caster != k.caster || watcher != k.watcher) {
    k.reset();
    k.match = match;
    k.caster = caster;
    k.watcher = watcher;
    k.me = me;
    k.pcs = pcs;
    {
      std::lock_guard<std::mutex> lock(k.feed_mx);
      k.games.clear();
      k.next_game = 0;   // a match's games are counted from 1
    }
    k.casting = caster;
    k.playing = in_match && std::find(pcs.begin(), pcs.end(), me) != pcs.end();
    if (watcher) {
      { std::lock_guard<std::mutex> lock(k.in_mx); k.in.clear(); }   // what is left of a stream from before isn't this one's
      k.prepare = std::async(std::launch::async, [] { return online::net::prepare(); });
      log::line("lobby: watch: match %s: watching it (finding this PC's address)", match.c_str());
    } else if (caster) {
      log::line("lobby: watch: match %s: this PC casts it to the room's other PCs", match.c_str());
    }
  }
  k.pcs = pcs;
  if (!caster && !watcher) return;

  // The other side's addresses.
  for (const Session::Note& n : notes) {
    if (text(n.d, "match") != match) continue;
    std::string lan = text(n.d, "lan"), ext = text(n.d, "ext");
    if (!lan.empty() && !online::net::valid_endpoint(lan)) lan.clear();
    if (!ext.empty() && !online::net::valid_endpoint(ext)) ext.clear();
    if (lan.empty() && ext.empty()) continue;
    if (caster && n.op == "watch" && std::find(pcs.begin(), pcs.end(), n.from) == pcs.end()) {
      const bool passes_on = n.d.count("relay") && n.d["relay"].is_boolean() && n.d["relay"].get<bool>();
      const std::string from = k.give(n.from, passes_on);
      if (from == "?") continue;
      if (!from.empty()) {
        if (k.via[n.from].at == now) log::line("lobby: watch: a watcher asked: it gets the match from another watcher (%zu do)", k.via.size());
        continue;
      }
      Impl::Viewer& v = k.viewers[n.from];
      if (v.lan.empty() && v.ext.empty()) log::line("lobby: watch: a watcher asked (%zu)", k.viewers.size());
      v.lan = lan; v.ext = ext;
      v.asked = now;
      v.relays = passes_on;
      if (!k.prepared && !k.prepare.valid())
        k.prepare = std::async(std::launch::async, [] { return online::net::prepare(); });
    } else if (watcher && n.op == "watch" && n.from != me) {   // one that this PC sends to still looks for it
      if (auto it = k.viewers.find(n.from); it != k.viewers.end()) { it->second.lan = lan; it->second.ext = ext; it->second.asked = now; }
    } else if (watcher && n.op == "cast" && n.from == pcs.front()) {
      std::string from = pcs.front();
      bool mine = !n.d.count("to");   // (a version before 2026-12-27 names nobody: it is for everyone)
      if (const auto to = n.d.find("to"); to != n.d.end() && to->is_array())
        for (const auto& id : *to) mine |= id.is_string() && id.get<std::string>() == me;
      if (const auto via = n.d.find("via"); via != n.d.end() && via->is_object()) {
        for (auto it = via->begin(); it != via->end(); ++it) {
          const std::string by = text(it.value(), "from");
          if (by == me && it.key() != me) {
            Impl::Viewer& v = k.viewers[it.key()];
            if (!v.asked) v.asked = now;
          } else if (it.key() == me && !by.empty()) {
            const std::string l = text(it.value(), "lan"), e = text(it.value(), "ext");
            from = by;
            mine = true;
            lan = online::net::valid_endpoint(l) ? l : std::string();
            ext = online::net::valid_endpoint(e) ? e : std::string();
          }
        }
      }
      if (!mine || k.caster_peer) continue;   // (told to others)
      k.source(from);
      if (k.caster_lan.empty() && k.caster_ext.empty())
        log::line("lobby: watch: the address came of %s", from == pcs.front() ? "the caster" : "a watcher who passes the match on");
      k.caster_lan = lan; k.caster_ext = ext;
    }
  }
  // Watchers that went without a word: they ask once a second for as long as they have no connection.
  for (auto it = k.viewers.begin(); it != k.viewers.end();) {
    if (it->second.peer || now - it->second.asked < kForgetMs) { ++it; continue; }
    for (ENetPeer* p : it->second.tries.peers) enet_peer_reset(p);
    it = k.viewers.erase(it);
  }

  if (!k.prepared && k.prepare.valid() && k.prepare.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
    k.local = k.prepare.get();
    k.prepared = true;
    if (!k.local.ok || !enet_ready()) {
      k.failed = true;
      log::line("lobby: watch: no port for watching (%s)", k.local.error.c_str());
    } else {
      ENetAddress a;
      a.host = ENET_HOST_ANY;
      a.port = k.local.port;
      k.host = enet_host_create(&a, kPeers, 1, 0, 0);
      if (!k.host) { k.failed = true; log::line("lobby: watch: cannot open the watching port"); }
    }
  }
  if (!k.host) return;

  ENetEvent ev;
  while (enet_host_service(k.host, &ev, 0) > 0) {
    switch (ev.type) {
      case ENET_EVENT_TYPE_CONNECT: k.on_connect(ev.peer); break;
      case ENET_EVENT_TYPE_DISCONNECT: k.on_disconnect(ev.peer); break;
      case ENET_EVENT_TYPE_RECEIVE:
        k.on_receive(ev.peer, ev.packet->data, ev.packet->dataLength);
        enet_packet_destroy(ev.packet);
        break;
      default: break;
    }
  }

  // Each side tells its address while it still waits for the other, and connects to the other's.
  const bool waiting = watcher ? !k.caster_peer
      : std::any_of(k.viewers.begin(), k.viewers.end(), [](const auto& v) { return !v.second.peer; }) ||
        std::any_of(k.via.begin(), k.via.end(), [&](const auto& v) { return now - v.second.asked < 2 * kNoteEveryMs; });
  if (waiting && (k.last_note == 0 || now - k.last_note >= kNoteEveryMs)) {
    json note = {{"match", match}, {"lan", k.local.lan}, {"ext", k.local.ext}};
    if (watcher) note["relay"] = true;
    else {
      note["to"] = json::array();
      for (const auto& v : k.viewers) if (!v.second.peer) note["to"].push_back(v.first);
    }
    if (caster) for (const auto& c : k.via) {
      const auto by = k.viewers.find(c.second.from);
      if (by != k.viewers.end() && now - c.second.asked < 2 * kNoteEveryMs)
        note["via"][c.first] = {{"from", by->first}, {"lan", by->second.lan}, {"ext", by->second.ext}};
    }
    tell_all(watcher ? "watch" : "cast", note);
    k.last_note = now;
    if (!k.asked_at) k.asked_at = now;
  }
  if (watcher && !k.caster_peer && !k.told && k.asked_at && now - k.asked_at >= 10000) {
    k.told = true;
    log::line("lobby: watch: %s", k.caster_lan.empty() && k.caster_ext.empty()
              ? "no answer from the match's PC after 10 s (a version of the game that doesn't cast?)"
              : "no connection to the match's PC after 10 s");
  }
  if (watcher && !k.caster_peer) k.connect_to(k.caster_tries, k.caster_lan, k.caster_ext, now);
  for (auto& v : k.viewers)
    if (!v.second.peer) k.connect_to(v.second.tries, v.second.lan, v.second.ext, now);

  k.send_games();
  enet_host_flush(k.host);
}

void Node::stop() {
  d_->reset();
  d_->match.clear();
  d_->caster = d_->watcher = false;
  d_->casting = d_->playing = false;
  d_->pcs.clear();
  {
    std::lock_guard<std::mutex> lock(d_->feed_mx);
    d_->games.clear();
  }
  std::lock_guard<std::mutex> lock(d_->in_mx);
  d_->in.clear();
}

Stats Node::stats() const {
  Stats s;
  s.watchers = (int)d_->viewers.size();
  s.connected = (int)d_->connected_viewers();
  s.sent = d_->sent.load();
  s.received = d_->received.load();
  s.relayed = (int)d_->via.size();
  return s;
}

Node& node() {
  static Node n;
  return n;
}

}  // namespace online::lobby::watch
