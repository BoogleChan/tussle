// The lobby, module lobby_file_link (lobby_file_link.h).
// SPDX-License-Identifier: GPL-2.0-or-later
#include "lobby_file_link.h"

#include <algorithm>
#include <chrono>
#include <future>
#include <map>
#include <thread>

#include <enet/enet.h>

#include "net_connect.h"
#include "yg_log.h"

namespace online::lobby::files {
namespace log = online::yg::log;
namespace {
constexpr uint64_t kNoteEveryMs = 1000;    // "fileLink" while a side still waits for the other
constexpr uint64_t kRetryMs = 3000;        // a connect attempt that failed is tried again after this
constexpr uint64_t kIdleMs = 30000;        // a connection nothing went over for so long is closed
constexpr uint64_t kAskedMs = 10000;       // the other side asked: its addresses are tried for this long after its last note
constexpr size_t kPeers = 32;
constexpr size_t kInFlight = 512 * 1024;   // bytes on their way to one game before send() says "later"
constexpr size_t kMessageMax = 1 + 32 + 4 + 64 * 1024 * 8 / 16;   // the largest of lobby_files.h's (a 64 MB file's table), with room
constexpr uint8_t kHello = 1;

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
}  // namespace

struct Link::Impl {
  struct Other {
    std::string lan, ext;            // as its last note said
    uint64_t asked = 0;              // its last note
    uint64_t wanted = 0;             // we last wanted it
    uint64_t used = 0;               // something last went over it
    uint64_t tried = 0, told = 0;
    std::vector<ENetPeer*> tries;    // connecting
    ENetPeer* peer = nullptr;        // connected and said who it is: what we send on
  };
  std::string me;
  std::map<std::string, Other> others;
  std::map<ENetPeer*, std::string> who;   // every connection that said hello
  std::future<online::net::Local> prepare;
  online::net::Local local;
  bool prepared = false, failed = false;
  ENetHost* host = nullptr;
  std::vector<Packet> in;
  uint64_t now = 0;

  void reset() {
    if (host) { enet_host_destroy(host); host = nullptr; }
    if (prepare.valid()) std::thread([f = std::move(prepare)]() mutable { f.wait(); }).detach();   // (it blocks for up to ~3 s)
    local = {};
    prepared = failed = false;
    others.clear();
    who.clear();
    in.clear();
  }
  void forget(ENetPeer* p) {
    for (auto& o : others) {
      o.second.tries.erase(std::remove(o.second.tries.begin(), o.second.tries.end(), p), o.second.tries.end());
      if (o.second.peer == p) {
        o.second.peer = nullptr;
        for (const auto& w : who) if (w.second == o.first && w.first != p) { o.second.peer = w.first; break; }   // its other connection, if both sides made one
        if (!o.second.peer) log::line("lobby: files: a connection went");
      }
    }
    who.erase(p);
  }
};

Link::Link() : d_(new Impl) {}
Link::~Link() { d_->reset(); delete d_; }
void Link::stop() { d_->reset(); }

void Link::step(const std::string& me, const std::vector<std::string>& others, const std::vector<std::string>& wanted, uint64_t now,
                const std::vector<Session::Note>& notes, const Tell& tell) {
  Impl& k = *d_;
  k.now = now;
  k.me = me;
  // Games that left.
  for (auto it = k.others.begin(); it != k.others.end();) {
    if (std::find(others.begin(), others.end(), it->first) != others.end()) { ++it; continue; }
    for (ENetPeer* p : it->second.tries) enet_peer_reset(p);
    for (auto w = k.who.begin(); w != k.who.end();) if (w->second == it->first) { enet_peer_disconnect_later(w->first, 0); w = k.who.erase(w); } else ++w;
    it = k.others.erase(it);
  }
  for (const std::string& w : wanted)
    if (std::find(others.begin(), others.end(), w) != others.end()) k.others[w].wanted = now;
  // The other side's addresses.
  for (const Session::Note& n : notes) {
    if (n.op != "fileLink" || std::find(others.begin(), others.end(), n.from) == others.end()) continue;
    std::string lan = text(n.d, "lan"), ext = text(n.d, "ext");
    if (!lan.empty() && !online::net::valid_endpoint(lan)) lan.clear();
    if (!ext.empty() && !online::net::valid_endpoint(ext)) ext.clear();
    if (lan.empty() && ext.empty()) continue;
    Impl::Other& o = k.others[n.from];
    o.lan = lan; o.ext = ext;
    o.asked = now;
  }
  // Is a connection wanted at all, by us or by someone? Then this PC needs its port.
  bool any = false;
  for (auto& o : k.others) any = any || (o.second.wanted && now - o.second.wanted < kIdleMs) || (o.second.asked && now - o.second.asked < kAskedMs) || o.second.peer;
  if (!any) {
    if (k.host || k.prepare.valid()) k.reset();
    return;
  }
  if (!k.prepared && !k.prepare.valid() && !k.failed) k.prepare = std::async(std::launch::async, [] { return online::net::prepare(); });
  if (!k.prepared && k.prepare.valid() && k.prepare.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
    k.local = k.prepare.get();
    k.prepared = true;
    if (!k.local.ok || !enet_ready()) {
      k.failed = true;
      log::line("lobby: files: no port for sending files (%s)", k.local.error.c_str());
    } else {
      ENetAddress a;
      a.host = ENET_HOST_ANY;
      a.port = k.local.port;
      k.host = enet_host_create(&a, kPeers, 1, 0, 0);
      if (!k.host) { k.failed = true; log::line("lobby: files: cannot open the port for files"); }
    }
  }
  if (!k.host) return;

  ENetEvent ev;
  while (enet_host_service(k.host, &ev, 0) > 0) {
    switch (ev.type) {
      case ENET_EVENT_TYPE_CONNECT: {
        for (auto& o : k.others) o.second.tries.erase(std::remove(o.second.tries.begin(), o.second.tries.end(), ev.peer), o.second.tries.end());
        std::vector<uint8_t> b{kHello};   // every connection says who this is
        b.insert(b.end(), me.begin(), me.end());
        enet_peer_send(ev.peer, 0, enet_packet_create(b.data(), b.size(), ENET_PACKET_FLAG_RELIABLE));
        break;
      }
      case ENET_EVENT_TYPE_DISCONNECT: k.forget(ev.peer); break;
      case ENET_EVENT_TYPE_RECEIVE: {
        const uint8_t* b = ev.packet->data;
        const size_t n = ev.packet->dataLength;
        if (n >= 2 && n <= 129 && b[0] == kHello) {
          const std::string id(reinterpret_cast<const char*>(b + 1), n - 1);
          const auto o = k.others.find(id);
          if (o != k.others.end() && !k.who.count(ev.peer)) {
            k.who[ev.peer] = id;
            if (!o->second.peer) { o->second.peer = ev.peer; o->second.used = now; log::line("lobby: files: connected to a game of the room"); }
          }
        } else if (n >= 1 && n <= kMessageMax) {
          const auto w = k.who.find(ev.peer);
          if (w != k.who.end() && k.in.size() < 4096) {
            k.in.push_back({w->second, std::vector<uint8_t>(b, b + n)});
            const auto o = k.others.find(w->second);
            if (o != k.others.end()) o->second.used = now;
          }
        }
        enet_packet_destroy(ev.packet);
        break;
      }
      default: break;
    }
  }

  for (auto& e : k.others) {
    Impl::Other& o = e.second;
    const bool want = (o.wanted && now - o.wanted < 2000) || (o.asked && now - o.asked < kAskedMs);
    if (o.peer) {
      if (!want && now - o.used >= kIdleMs) {   // nothing for a while: closed, opened again when wanted
        for (auto w = k.who.begin(); w != k.who.end();) if (w->second == e.first) { enet_peer_disconnect_later(w->first, 0); w = k.who.erase(w); } else ++w;
        o.peer = nullptr;
      }
      continue;
    }
    if (!want) continue;
    // Tell it our address while we wait for it, and connect to its own.
    if (o.told == 0 || now - o.told >= kNoteEveryMs) {
      tell(e.first, "fileLink", json{{"lan", k.local.lan}, {"ext", k.local.ext}});
      o.told = now;
    }
    if (o.tries.empty() && (o.tried == 0 || now - o.tried >= kRetryMs) && !(o.lan.empty() && o.ext.empty())) {
      o.tried = now;
      for (const std::string* a : {&o.lan, &o.ext}) {
        ENetAddress addr;
        if (a->empty() || !to_address(*a, addr)) continue;
        if (ENetPeer* p = enet_host_connect(k.host, &addr, 1, 0)) o.tries.push_back(p);
      }
    }
  }
}

void Link::flush() { if (d_->host) enet_host_flush(d_->host); }

bool Link::send(const std::string& to, const std::vector<uint8_t>& bytes) {
  Impl& k = *d_;
  const auto o = k.others.find(to);
  if (o == k.others.end() || !o->second.peer || !k.host || bytes.empty() || bytes.size() > kMessageMax) return false;
  ENetPeer* p = o->second.peer;
  if (p->state != ENET_PEER_STATE_CONNECTED || p->reliableDataInTransit + enet_list_size(&p->outgoingReliableCommands) * 1400 > kInFlight) return false;
  if (enet_peer_send(p, 0, enet_packet_create(bytes.data(), bytes.size(), ENET_PACKET_FLAG_RELIABLE)) != 0) return false;
  o->second.used = k.now;
  return true;
}
std::vector<Packet> Link::take() {
  std::vector<Packet> out;
  out.swap(d_->in);
  return out;
}
bool Link::connected(const std::string& to) const {
  const auto o = d_->others.find(to);
  return o != d_->others.end() && o->second.peer != nullptr;
}
std::string Link::trouble() const { return d_->failed ? (d_->local.error.empty() ? std::string("no port") : d_->local.error) : std::string(); }

}  // namespace online::lobby::files
