// The lobby, module lobby_files (lobby_files.h).
// SPDX-License-Identifier: GPL-2.0-or-later
#include "lobby_files.h"

#include <algorithm>
#include <cstring>

#include "sha256.h"

namespace online::lobby::files {
namespace {
constexpr uint8_t kWant = 0x10, kTable = 0x11, kGet = 0x12, kPiece = 0x13, kNone = 0x14;

uint32_t pieces_of(uint32_t size) { return (size + kPieceBytes - 1) / kPieceBytes; }
uint32_t piece_size(uint32_t size, uint32_t piece) { return std::min(kPieceBytes, size - piece * kPieceBytes); }
void put32(std::vector<uint8_t>& b, uint32_t v) { for (int i = 0; i < 4; ++i) b.push_back((uint8_t)(v >> (8 * i))); }
uint32_t get32(const uint8_t* p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
std::vector<uint8_t> message(uint8_t op, const std::string& hash) {
  std::vector<uint8_t> b{op};
  Sha256::Digest d{};
  Sha256::from_hex(hash, d);
  b.insert(b.end(), d.begin(), d.end());
  return b;
}
bool find(const std::vector<Offer>& v, const std::string& hash, Offer* out = nullptr) {
  for (const Offer& o : v) if (o.hash == hash) { if (out) *out = o; return true; }
  return false;
}
// An offer as a note has it: [hash, kind, size], of a kind that travels and no larger than that kind may be.
bool read_offer(const json& j, Offer& o) {
  if (!j.is_array() || j.size() != 3 || !j[0].is_string() || !j[1].is_number_unsigned() || !j[2].is_number_unsigned()) return false;
  o.hash = j[0].get<std::string>();
  Sha256::Digest d;
  if (!Sha256::from_hex(o.hash, d)) return false;
  const uint64_t kind = j[1].get<uint64_t>(), size = j[2].get<uint64_t>();
  if (kind == 0 || kind >= kKinds || size == 0 || size > size_max((uint8_t)kind)) return false;
  o.kind = (uint8_t)kind; o.size = (uint32_t)size;
  return true;
}
// A list no longer than a game may offer, each file once.
void trim(std::vector<Offer>& v) {
  std::vector<Offer> out;
  uint64_t bytes = 0;
  for (const Offer& o : v) {
    if (out.size() >= kOffersMax || bytes + o.size > kOfferedBytesMax || find(out, o.hash) || o.size == 0 || o.size > size_max(o.kind)) continue;
    bytes += o.size;
    out.push_back(o);
  }
  v.swap(out);
}
}  // namespace

uint32_t size_max(uint8_t kind) { return kind == kSong ? kSongMax : 0; }

void Node::strike(const std::string& machine, uint64_t now) {
  const auto g = games_.find(machine);
  if (g == games_.end()) return;
  if (++g->second.strikes >= kStrikes) { g->second.strikes = 0; g->second.struck = now + kStruckMs; }
}
bool Node::usable(const std::string& machine, uint64_t now) const {
  const auto g = games_.find(machine);
  return g != games_.end() && now >= g->second.struck;
}

void Node::stop() {
  games_.clear();
  fetches_.clear();
  refused_.clear();
  tables_.clear();
  others_.clear();
  mine_.clear();
  say_ = true;
  budget_ = 0; budget_at_ = 0;
}

void Node::step(const std::vector<std::string>& others, const std::vector<Offer>& mine, uint32_t take, bool quiet, uint64_t now,
                const std::vector<Session::Note>& notes, const std::vector<Packet>& packets, const Tell& tell, const Send& send, const Store& store) {
  take_ = take;
  // ---- who is here
  if (others != others_) {
    others_ = others;
    for (auto it = games_.begin(); it != games_.end();)
      if (std::find(others.begin(), others.end(), it->first) == others.end()) it = games_.erase(it); else ++it;
    for (const std::string& o : others) games_[o];   // (a new one has told == false)
  }
  // ---- what the others offer
  for (const Session::Note& n : notes) {
    if (n.op != "files") continue;
    const auto g = games_.find(n.from);
    if (g == games_.end() || !n.d.is_object() || !n.d.count("i") || !n.d.count("n") || !n.d.count("has")) continue;
    const json& i = n.d["i"], &count = n.d["n"], &has = n.d["has"];
    if (!i.is_number_unsigned() || !count.is_number_unsigned() || !has.is_array() || has.size() > kPerNote) continue;
    const uint64_t at = i.get<uint64_t>(), parts = count.get<uint64_t>();
    if (parts == 0 || parts > kOffersMax / kPerNote || at >= parts) continue;
    Game& game = g->second;
    if (at == 0) { game.partial.clear(); game.parts = 0; }
    // Its first list: that game is ready to listen now. Ours may have reached it before it was (a game that has
    // just joined drops notes until it has the lobby's state), so ours is said to it again, once.
    if (at == 0 && !game.heard) { game.heard = true; game.told = false; }
    if ((uint64_t)game.parts != at) continue;   // out of order: the next whole list will do
    for (const json& e : has) { Offer o; if (read_offer(e, o)) game.partial.push_back(std::move(o)); }
    if ((uint64_t)++game.parts == parts) { trim(game.partial); game.has.swap(game.partial); game.partial.clear(); game.parts = 0; }
  }
  // ---- what we offer: ours, and what we have of the others' (so a third game can take it from us too)
  std::vector<Offer> offer = mine;
  for (const auto& g : games_)
    for (const Offer& o : g.second.has)
      if (!find(offer, o.hash) && store.have && store.have(o.hash)) offer.push_back(o);
  trim(offer);
  if (!(offer == mine_)) {
    mine_ = offer;
    say_ = true;
    for (auto it = tables_.begin(); it != tables_.end();) if (!find(mine_, it->first)) it = tables_.erase(it); else ++it;
  }
  if (say_ || now - said_ >= kSayAgainMs) {
    for (auto& g : games_) g.second.told = false;
    say_ = false;
    said_ = now;
  }
  for (auto& g : games_) {
    if (g.second.told) continue;
    g.second.told = true;
    const size_t parts = std::max<size_t>(1, (mine_.size() + kPerNote - 1) / kPerNote);
    for (size_t p = 0; p < parts; ++p) {
      json has = json::array();
      for (size_t k = p * kPerNote; k < mine_.size() && k < (p + 1) * kPerNote; ++k) has.push_back(json::array({mine_[k].hash, mine_[k].kind, mine_[k].size}));
      tell(g.first, "files", json{{"i", p}, {"n", parts}, {"has", has}});
    }
  }
  // ---- what came over the direct connections
  for (const Packet& p : packets) {
    const auto g = games_.find(p.from);
    if (g == games_.end() || p.bytes.size() < 33) continue;
    Game& game = g->second;
    const uint8_t op = p.bytes[0];
    Sha256::Digest d;
    std::memcpy(d.data(), p.bytes.data() + 1, 32);
    const std::string hash = Sha256::hex(d);
    const uint8_t* body = p.bytes.data() + 33;
    const size_t size = p.bytes.size() - 33;
    if (op == kWant && size == 0) {
      if (game.tables.size() < 8 && std::find(game.tables.begin(), game.tables.end(), hash) == game.tables.end()) game.tables.push_back(hash);
    } else if (op == kGet && size == 4) {
      if (game.queue.size() < kQueueMax) game.queue.emplace_back(hash, get32(body));
    } else if (op == kTable) {
      const auto f = fetches_.find(hash);
      if (f == fetches_.end() || f->second.table_from != p.from || !f->second.table.empty()) continue;
      Fetch& fetch = f->second;
      const uint32_t count = pieces_of(fetch.file.size);
      if (size != 4 + (size_t)count * 8 || get32(body) != fetch.file.size) { fetch.bad.insert(p.from); fetch.table_from.clear(); strike(p.from, now); continue; }
      fetch.table.assign(body + 4, body + size);
      fetch.state.assign(count, 0);
      fetch.data.assign(fetch.file.size, 0);
      fetch.done = 0;
    } else if (op == kPiece && size >= 4) {
      const auto f = fetches_.find(hash);
      if (f == fetches_.end() || f->second.table.empty()) continue;
      Fetch& fetch = f->second;
      const uint32_t piece = get32(body);
      const auto ask = std::find_if(fetch.asks.begin(), fetch.asks.end(), [&](const Fetch::Ask& a) { return a.from == p.from && a.piece == piece; });
      if (ask == fetch.asks.end()) continue;   // nobody asked this game for it
      fetch.asks.erase(ask);
      if (piece >= fetch.state.size() || fetch.state[piece] == 2) continue;
      const uint32_t want = piece_size(fetch.file.size, piece);
      const Sha256::Digest got = Sha256::of(body + 4, size - 4);
      if (size - 4 != want || std::memcmp(got.data(), fetch.table.data() + (size_t)piece * 8, 8) != 0) { fetch.state[piece] = 0; strike(p.from, now); continue; }
      std::memcpy(fetch.data.data() + (size_t)piece * kPieceBytes, body + 4, want);
      fetch.state[piece] = 2;
      ++fetch.done;
      received_ += want;
      game.strikes = 0;
    } else if (op == kNone && size == 0) {
      game.has.erase(std::remove_if(game.has.begin(), game.has.end(), [&](const Offer& o) { return o.hash == hash; }), game.has.end());
      const auto f = fetches_.find(hash);
      if (f == fetches_.end()) continue;
      Fetch& fetch = f->second;
      if (fetch.table_from == p.from && fetch.table.empty()) fetch.table_from.clear();
      for (auto a = fetch.asks.begin(); a != fetch.asks.end();)
        if (a->from == p.from) { if (a->piece < fetch.state.size() && fetch.state[a->piece] == 1) fetch.state[a->piece] = 0; a = fetch.asks.erase(a); } else ++a;
    }
  }
  if (quiet) {   // this PC plays: nothing is asked for and nothing sent; what was asked is asked again afterwards
    for (auto& f : fetches_) {
      for (const Fetch::Ask& a : f.second.asks) if (a.piece < f.second.state.size() && f.second.state[a.piece] == 1) f.second.state[a.piece] = 0;
      f.second.asks.clear();
      if (f.second.table.empty()) f.second.table_from.clear();
    }
    for (auto& g : games_) { g.second.queue.clear(); g.second.tables.clear(); }
    budget_at_ = now;
    return;
  }
  // ---- what to fetch: everything offered of a kind we take that we haven't got
  for (auto it = fetches_.begin(); it != fetches_.end();) {   // nobody offers it any more: let go
    bool offered = false;
    for (const auto& g : games_) offered = offered || find(g.second.has, it->first);
    if (!offered) it = fetches_.erase(it); else ++it;
  }
  for (const auto& g : games_)
    for (const Offer& o : g.second.has) {
      if ((int)fetches_.size() >= kFetchesMax) break;
      if (!(take_ >> o.kind & 1) || fetches_.count(o.hash) || refused_.count(o.hash) || find(mine, o.hash) || (store.have && store.have(o.hash))) continue;
      fetches_[o.hash].file = o;
    }
  for (auto it = fetches_.begin(); it != fetches_.end();) {
    Fetch& f = it->second;
    std::vector<std::string> sources;
    for (const auto& g : games_) if (find(g.second.has, it->first) && usable(g.first, now) && !f.bad.count(g.first)) sources.push_back(g.first);
    if (f.table.empty()) {
      if (!f.table_from.empty() && now - f.table_at >= kPieceWaitMs) { strike(f.table_from, now); f.table_from.clear(); }
      if (f.table_from.empty() && !sources.empty()) {
        // The next game after the one asked last, so a silent one is not asked for ever.
        const size_t start = (size_t)(f.table_at % sources.size());
        for (size_t k = 0; k < sources.size(); ++k) {
          const std::string& s = sources[(start + k) % sources.size()];
          if (send(s, message(kWant, it->first))) { f.table_from = s; f.table_at = now; break; }
        }
      }
      ++it;
      continue;
    }
    for (auto a = f.asks.begin(); a != f.asks.end();)
      if (now - a->at >= kPieceWaitMs) { if (f.state[a->piece] == 1) f.state[a->piece] = 0; strike(a->from, now); a = f.asks.erase(a); } else ++a;
    uint32_t next = 0;
    for (const std::string& s : sources) {
      int open = (int)std::count_if(f.asks.begin(), f.asks.end(), [&](const Fetch::Ask& a) { return a.from == s; });
      while (open < kWindow) {
        while (next < f.state.size() && f.state[next] != 0) ++next;
        if (next >= f.state.size()) break;
        std::vector<uint8_t> m = message(kGet, it->first);
        put32(m, next);
        if (!send(s, m)) break;
        f.state[next] = 1;
        f.asks.push_back({s, next, now});
        ++open;
      }
    }
    if (f.done == f.state.size()) {   // all of it: is it the file its name says?
      if (Sha256::hex(Sha256::of(f.data.data(), f.data.size())) != it->first) {
        f.bad.insert(f.table_from);   // its table led here
        strike(f.table_from, now);
        f.table.clear(); f.state.clear(); f.data.clear(); f.asks.clear(); f.table_from.clear(); f.done = 0;
        ++it;
        continue;
      }
      if (!store.keep || !store.keep(f.file, f.data)) refused_.insert(it->first);
      it = fetches_.erase(it);
      continue;
    }
    ++it;
  }
  // ---- what the others asked of us, no faster than kSendRate
  if (budget_at_ == 0 || now < budget_at_) budget_at_ = now;
  budget_ = std::min<double>(kSendRate / 4.0, budget_ + (double)(now - budget_at_) * kSendRate / 1000.0);
  budget_at_ = now;
  bool more = true;
  while (more) {
    more = false;
    for (auto& g : games_) {
      Game& game = g.second;
      if (!game.tables.empty()) {
        const std::string hash = game.tables.front();
        Offer o;
        if (!find(mine_, hash, &o) || !store.read) { game.tables.pop_front(); send(g.first, message(kNone, hash)); continue; }
        auto t = tables_.find(hash);
        if (t == tables_.end()) {
          std::vector<uint8_t> table, piece;
          bool ok = true;
          for (uint32_t i = 0; ok && i < pieces_of(o.size); ++i) {
            ok = store.read(hash, i * kPieceBytes, piece_size(o.size, i), piece) && piece.size() == piece_size(o.size, i);
            if (ok) { const Sha256::Digest d = Sha256::of(piece.data(), piece.size()); table.insert(table.end(), d.begin(), d.begin() + 8); }
          }
          if (!ok) { game.tables.pop_front(); send(g.first, message(kNone, hash)); continue; }
          t = tables_.emplace(hash, std::move(table)).first;
        }
        std::vector<uint8_t> m = message(kTable, hash);
        put32(m, o.size);
        m.insert(m.end(), t->second.begin(), t->second.end());
        if (send(g.first, m)) { game.tables.pop_front(); sent_ += m.size(); }
        continue;
      }
      if (game.queue.empty()) continue;
      const auto [hash, piece] = game.queue.front();
      Offer o;
      if (!find(mine_, hash, &o) || piece >= pieces_of(o.size) || !store.read) { game.queue.pop_front(); send(g.first, message(kNone, hash)); more = true; continue; }
      const uint32_t size = piece_size(o.size, piece);
      if (budget_ < size) continue;
      std::vector<uint8_t> bytes;
      if (!store.read(hash, piece * kPieceBytes, size, bytes) || bytes.size() != size) { game.queue.pop_front(); send(g.first, message(kNone, hash)); more = true; continue; }
      std::vector<uint8_t> m = message(kPiece, hash);
      put32(m, piece);
      m.insert(m.end(), bytes.begin(), bytes.end());
      if (!send(g.first, m)) continue;   // the connection is full for now: later
      game.queue.pop_front();
      budget_ -= size;
      sent_ += size;
      more = true;
    }
  }
}

std::vector<std::string> Node::links() const {
  std::vector<std::string> out;
  for (const auto& g : games_) {
    bool wanted = false;
    for (const Offer& o : g.second.has)
      wanted = wanted || fetches_.count(o.hash) != 0;
    if (wanted) out.push_back(g.first);
  }
  return out;
}
std::vector<Offer> Node::offered(const std::string& machine) const {
  const auto g = games_.find(machine);
  return g == games_.end() ? std::vector<Offer>() : g->second.has;
}
std::vector<Coming> Node::coming() const {
  std::vector<Coming> out;
  for (const auto& f : fetches_) {
    Coming c;
    c.file = f.second.file;
    c.have = (uint32_t)std::min<uint64_t>(f.second.file.size, (uint64_t)f.second.done * kPieceBytes);
    for (const auto& g : games_) if (find(g.second.has, f.first)) ++c.sources;
    out.push_back(std::move(c));
  }
  return out;
}

}  // namespace online::lobby::files
