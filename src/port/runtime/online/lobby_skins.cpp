// The lobby, module lobby_skins (lobby_skins.h).
// SPDX-License-Identifier: GPL-2.0-or-later
#include "lobby_skins.h"

#include <algorithm>
#include <cstdio>

namespace online::lobby::skins {
namespace {
bool is_hash(const json& j) {
  if (!j.is_string()) return false;
  const std::string& s = j.get_ref<const std::string&>();
  return s.size() == 16 && s.find_first_not_of("0123456789abcdef") == std::string::npos;
}
bool whole(const json& d, const char* key, int64_t least, int64_t most, int& out) {
  const auto it = d.find(key);
  if (it == d.end() || !it->is_number_integer()) return false;
  const int64_t v = it->get<int64_t>();
  if (v < least || v > most) return false;
  out = (int)v;
  return true;
}
template <class T> bool in(const std::vector<T>& v, const T& x) { return std::find(v.begin(), v.end(), x) != v.end(); }
}  // namespace

std::string hash_of(const std::string& text) {   // FNV-1a, 64 bits
  uint64_t h = 0xcbf29ce484222325ull;
  for (unsigned char c : text) h = (h ^ c) * 0x100000001b3ull;
  char s[17];
  std::snprintf(s, sizeof s, "%016llx", (unsigned long long)h);
  return s;
}

void Node::step(const std::vector<std::string>& others, const std::vector<std::string>& mine, bool want, bool quiet, uint64_t now,
                const std::vector<Session::Note>& notes, const Send& send, const Got& got) {
  // ---- what we have
  std::vector<std::string> hashes;
  std::map<std::string, std::string> texts;
  for (const std::string& t : mine) {
    if (t.empty() || t.size() > kTextMax || hashes.size() >= kHasMax) continue;
    const std::string h = hash_of(t);
    if (texts.emplace(h, t).second) hashes.push_back(h);
  }
  if (hashes != my_hashes_) { my_hashes_ = hashes; say_ = true; }
  mine_.swap(texts);
  if (others != others_) { others_ = others; say_ = true; }

  // ---- what came
  for (const Session::Note& n : notes) {
    if (n.op == "skins") {
      const auto has = n.d.find("has");
      if (has == n.d.end() || !has->is_array() || has->size() > kHasMax) continue;
      std::vector<std::string> list;
      for (const json& h : *has) if (is_hash(h) && !in(list, h.get<std::string>())) list.push_back(h.get<std::string>());
      if (!games_.count(n.from) && games_.size() >= kGamesMax) continue;
      Game& g = games_[n.from];
      if (g.has != list) { g.has = std::move(list); g.dirty = true; }
    } else if (n.op == "skinWant") {
      const auto h = n.d.find("skin");
      if (h == n.d.end() || !is_hash(*h) || !in(others_, n.from) || out_.size() >= 64) continue;
      const std::string hash = h->get<std::string>();
      if (!mine_.count(hash)) continue;
      if (std::any_of(out_.begin(), out_.end(), [&](const Out& o) { return o.to == n.from && o.hash == hash; })) continue;
      out_.push_back({n.from, hash, 0});
    } else if (n.op == "skin") {
      const auto h = n.d.find("skin");
      if (h == n.d.end() || !is_hash(*h)) continue;
      const std::string hash = h->get<std::string>();
      const auto a = asked_.find(hash);
      if (a == asked_.end() || a->second.from != n.from) continue;   // nobody asked them
      int i = 0, count = 0;
      const auto data = n.d.find("data");
      std::string piece;
      if (!whole(n.d, "n", 1, (int64_t)(kTextMax / kPieceBytes + 1), count) || !whole(n.d, "i", 0, count - 1, i) ||
          data == n.d.end() || !data->is_string() || !wire::unbase64(data->get_ref<const std::string&>(), &piece) || piece.size() > kPieceBytes) continue;
      Asked& q = a->second;
      if (q.n != count) { q.n = count; q.parts.clear(); }
      q.parts[i] = std::move(piece);
      q.at = now;
      if ((int)q.parts.size() < q.n) continue;
      std::string text;
      for (auto& p : q.parts) text += p.second;
      asked_.erase(a);
      if (hash_of(text) != hash) continue;
      if (have_bytes_ + text.size() > kKeepBytes) {                  // keep only what is on offer now
        for (auto it = have_.begin(); it != have_.end();) {
          const bool used = std::any_of(games_.begin(), games_.end(), [&](const auto& g) { return in(g.second.has, it->first); });
          if (used) ++it; else { have_bytes_ -= it->second.size(); it = have_.erase(it); }
        }
        if (have_bytes_ + text.size() > kKeepBytes) continue;
      }
      have_bytes_ += text.size();
      have_[hash] = std::move(text);
      for (auto& g : games_) if (in(g.second.has, hash)) g.second.dirty = true;
    }
  }

  // ---- saying it: at a change, and now and then
  if (say_ || (!quiet && !my_hashes_.empty() && now - said_ >= kSayAgainMs)) {
    json d = {{"has", json::array()}};
    for (const std::string& h : my_hashes_) d["has"].push_back(h);
    for (const std::string& to : others_) send(to, "skins", d);
    say_ = false;
    said_ = now;
  }

  // ---- asking: one at a time from each game, in the order they gave
  if (want && !quiet)
    for (const std::string& m : others_) {
      const auto g = games_.find(m);
      if (g == games_.end()) continue;
      for (const std::string& h : g->second.has) {
        if (have_.count(h)) continue;
        const auto a = asked_.find(h);
        if (a != asked_.end() && now - a->second.at < kAskAgainMs) { if (a->second.from == m) break; continue; }
        asked_[h] = Asked{m, now, 0, {}};
        send(m, "skinWant", {{"skin", h}});
        break;
      }
    }

  // ---- answering, a piece at a time
  while (!out_.empty() && (!in(others_, out_.front().to) || !mine_.count(out_.front().hash))) out_.pop_front();
  if (!out_.empty() && now - sent_ >= kPieceMs) {
    Out& o = out_.front();
    const std::string& text = mine_[o.hash];
    const int n = (int)((text.size() + kPieceBytes - 1) / kPieceBytes);
    send(o.to, "skin", {{"skin", o.hash}, {"i", o.next}, {"n", n}, {"data", wire::base64(text.substr((size_t)o.next * kPieceBytes, kPieceBytes))}});
    sent_ = now;
    if (++o.next >= n) out_.pop_front();
  }

  // ---- who wears what
  for (auto it = games_.begin(); it != games_.end();) {
    Game& g = it->second;
    const bool here = in(others_, it->first);
    if (g.dirty || (!here && !g.shown.empty())) {
      std::vector<std::string> now_shown, list;
      if (here)
        for (const std::string& h : g.has) if (const auto t = have_.find(h); t != have_.end()) { now_shown.push_back(h); list.push_back(t->second); }
      if (now_shown != g.shown) { g.shown = now_shown; got(it->first, list); }
      g.dirty = !here;                                               // told again once they are in the room
    }
    ++it;
  }
}

bool Node::waiting(const std::vector<std::string>& machines) const {
  for (const std::string& m : machines) {
    if (!in(others_, m)) continue;
    const auto g = games_.find(m);
    if (g == games_.end()) return true;
    for (const std::string& h : g->second.has) if (!have_.count(h)) return true;
  }
  return false;
}

void Node::stop(const Got& got) {
  for (auto& g : games_) if (!g.second.shown.empty()) got(g.first, {});
  *this = Node();
}

}  // namespace online::lobby::skins
