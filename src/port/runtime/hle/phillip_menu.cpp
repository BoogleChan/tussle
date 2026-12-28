// Phillip's AIs for the character select (phillip_menu.h).
// SPDX-License-Identifier: GPL-2.0-or-later
#include "phillip_menu.h"

#include "phillip_ai.h"
#include "phillip_models.h"

namespace mu {
#include "mu_host.h"
}

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <map>
#include <mutex>
#include <set>
#include <thread>
#include <vector>

namespace phillip_menu {
namespace {

using phillip_models::Model;
using phillip_models::Preset;

// CharacterKind (the select's) -> the internal id the AIs are listed by; Nana is part of the Ice Climbers.
constexpr int kInternal[26] = {2, 3, 1, 24, 4, 5, 6, 17, 0, 18, 16, 8, 9, 12, 10, 15, 13, 14, 19, 7, 22, 20, 21, 26, 23, 25};
int kind_of(int internal) {
  for (int k = 0; k < 26; ++k) if (kInternal[k] == internal) return k;
  return -1;
}

// A preset's number: Auto 1, the others from MU_PHILLIP_PRESET_ID.
const Preset* preset_of(int id) {
  if (id == 1) return &phillip_models::presets()[0];
  const int n = id - mu::MU_PHILLIP_PRESET_ID;
  return n > 0 && n < (int)phillip_models::presets().size() ? &phillip_models::presets()[(size_t)n] : nullptr;
}
int id_of(const Preset* p) {
  const int n = (int)(p - phillip_models::presets().data());
  return n == 0 ? 1 : mu::MU_PHILLIP_PRESET_ID + n;
}

struct Row {
  std::string name;
  bool pro = false;                 // only its preset plays it: in no list
  int id = 0;
  mu::MuPhillipAi ai{};
  std::vector<std::string> names;   // the players it can play like, its default first
};

struct Shared {
  std::mutex m;
  std::condition_variable wake;
  std::deque<std::function<void()>> jobs;
  bool started = false;
  std::vector<Row> rows;            // in the list's order
  std::map<std::string, int> ids;   // never reused
  std::string date;
  int refresh = 0;
  bool ready = false;
  int runs = 0;
  std::atomic<uint64_t> built{0};   // phillip_models' generation the rows were made at
  uint32_t serial = 1;              // of what is above
  std::function<void(int, const std::string&, const std::string&)> save;
};
Shared& sh() { static Shared* s = new Shared; return *s; }   // never destroyed: its thread may outlive main

template <size_t N> void put(char (&to)[N], const std::string& s) { std::snprintf(to, N, "%s", s.c_str()); }

std::string lower(std::string s) {
  for (char& c : s) c = (char)std::tolower((unsigned char)c);
  return s;
}

// "falco_d21_vs_marth_v6.2" -> "v6.2"; none in the older names.
std::string version_text(const std::string& name) {
  const size_t v = name.rfind("_v");
  if (v == std::string::npos || v + 2 >= name.size() || !std::isdigit((unsigned char)name[v + 2])) return {};
  return name.substr(v + 1);
}

std::string names_of(const std::vector<int>& ids, size_t most) {
  if (ids.size() > most) return std::to_string(ids.size()) + " fighters";
  std::string s;
  for (size_t i = 0; i < ids.size(); ++i) s += (i ? ", " : "") + phillip_models::character_name(ids[i]);
  return s;
}

Row row_of(const Model& m) {
  Row r;
  r.name = m.name;
  r.pro = !m.pro.empty();
  mu::MuPhillipAi& a = r.ai;
  a.who = a.foe = -1;
  for (int id : m.characters)
    if (const int k = kind_of(id); k >= 0) { a.mask |= 1u << k; if (a.who < 0) a.who = (int8_t)k; }
  a.single = m.characters.size() == 1;
  if (m.opponents.size() == 1) a.foe = (int8_t)kind_of(m.opponents[0]);
  // One fighter: "Fox vs Marth". The ones that play many go by their own name ("Diamond").
  std::string label;
  if (a.single && m.opponents.size() <= 1) label = phillip_models::label(m);
  else if (a.single) {
    Model any = m;
    any.opponents.clear();
    label = phillip_models::label(any);   // "Fox vs all"
    if (m.opponents.size() < 10) label.replace(label.size() - 3, 3, std::to_string(m.opponents.size()));
  } else {
    label = m.name;
    std::replace(label.begin(), label.end(), '_', ' ');
    if (!label.empty()) label[0] = (char)std::toupper((unsigned char)label[0]);
    if (const Preset* p = phillip_models::preset("@" + m.name)) label = p->name;   // "Super GM"
  }
  if (r.pro)   // "Mang0 vs Fox"
    if (const Preset* p = phillip_models::preset("@" + m.pro)) label = p->name + label.substr(label.find(" vs "));
  put(a.label, label);
  put(a.plays, names_of(m.characters, 3));
  put(a.against, m.opponents.empty() || m.opponents.size() >= 10 ? std::string("Anyone") : names_of(m.opponents, 3));
  put(a.learned, m.agent_type == "imitation" ? "Human matches" : m.agent_type == "rl" ? "Playing itself" : m.agent_type);
  put(a.version, version_text(m.name));
  a.here = m.present;
  a.download = (int8_t)m.download;
  a.percent = (uint8_t)std::clamp((int)(m.progress * 100.0), 0, 100);
  a.delay = (uint8_t)std::clamp(m.delay, 0, 255);
  a.mb = (int32_t)((m.size + 500000) / 1000000);
  a.likes = -1;
  return r;
}

// On the list's thread: everything the window shows, made again. The files of AIs not read yet come last, so the list
// is there before the names in them.
void build() {
  Shared& s = sh();
  std::vector<Row> rows;
  for (const Model& m : phillip_models::models()) if (!m.characters.empty()) rows.push_back(row_of(m));
  // The same words twice: the version tells them apart.
  std::map<std::string, int> times;
  for (const Row& r : rows) ++times[r.ai.label];
  for (Row& r : rows)
    if (r.ai.single && times[r.ai.label] > 1 && r.ai.version[0]) put(r.ai.label, std::string(r.ai.label) + " " + r.ai.version);
  const std::string date = phillip_models::index_date();
  const int refresh = phillip_models::refresh_state();
  auto publish = [&] {
    std::lock_guard<std::mutex> lk(s.m);
    for (Row& r : rows) {
      auto at = s.ids.emplace(r.name, (int)s.ids.size() + 2).first;
      r.id = at->second;
    }
    s.rows = rows;
    s.date = date;
    s.refresh = refresh;
    s.ready = true;
    ++s.serial;
  };
  bool unread = false;
  {
    std::lock_guard<std::mutex> lk(s.m);
    std::map<std::string, const Row*> old;
    for (const Row& r : s.rows) if (r.ai.likes >= 0) old[r.name] = &r;
    for (Row& r : rows) {
      if (!r.ai.here) continue;
      if (auto it = old.find(r.name); it != old.end()) { r.names = it->second->names; r.ai.likes = it->second->ai.likes; }
      else unread = true;
    }
  }
  publish();
  if (!unread) return;
  for (Row& r : rows)
    if (r.ai.here && r.ai.likes < 0) {
      r.names = phillip_models::info(r.name).names;
      r.ai.likes = (int32_t)r.names.size();
    }
  publish();
  if (s.runs == 0) {   // the first AI here: can one play at all
    const int runs = phillip_ai::runtime_available() ? 1 : 2;
    std::lock_guard<std::mutex> lk(s.m);
    s.runs = runs;
    ++s.serial;
  }
}

void run() {
  Shared& s = sh();
  for (;;) {
    std::function<void()> job;
    {
      std::unique_lock<std::mutex> lk(s.m);
      s.wake.wait(lk, [&] { return !s.jobs.empty() || phillip_models::generation() != s.built; });
      if (!s.jobs.empty()) { job = std::move(s.jobs.front()); s.jobs.pop_front(); }
    }
    if (job) { job(); continue; }
    s.built = phillip_models::generation();
    build();
    std::this_thread::sleep_for(std::chrono::milliseconds(50));   // a download says how far it is ten times a second
  }
}

void start_locked() {
  Shared& s = sh();
  if (s.started) return;
  s.started = true;
  std::thread(run).detach();
}

// The AIs changed (a download went on, or is done): the list is made again. Nothing else tells its thread, so whatever
// asks about an AI does, not only the select's MU_PHILLIP_STATE: Stadium's page waited for ever for a file that was here.
void nudge() {
  if (phillip_models::generation() != sh().built.load()) sh().wake.notify_one();
}

const Row* find_locked(int id) {
  for (const Row& r : sh().rows) if (r.id == id) return &r;
  return nullptr;
}

RoomView g_room;             // the game's thread only
uint32_t g_room_serial = 0;
bool g_match_on = false;     // MU_PHILLIP_MATCH; the game's thread only
std::string g_match_ai[4];
int g_match_pad = -1;
constexpr int kRoomAi = 99990;   // + port: a room's AI this PC has never heard of (its label is its name)

int32_t state(mu::MuPhillipState* io) {
  Shared& s = sh();
  static uint32_t serial = 0, list_seen = 0, set_seen = 0, room_seen = 0;   // the game's thread only
  std::lock_guard<std::mutex> lk(s.m);
  start_locked();
  const uint32_t set = phillip_ai::settings_serial();
  if (s.serial != list_seen || set != set_seen || g_room_serial != room_seen) {
    list_seen = s.serial; set_seen = set; room_seen = g_room_serial;
    ++serial;
  }
  if (io->serial == serial) return 0;
  *io = mu::MuPhillipState{};
  io->serial = serial;
  for (int p = 0; p < 4; ++p) {
    std::string model, name;
    if (g_room.on) {
      const RoomPort& r = g_room.port[p];
      model = r.ai; name = r.like;
      io->room[p] = (uint8_t)(1 | (r.may ? 2 : 0) | (r.mine ? 4 : 0));
      io->pct[p] = (int8_t)r.pct;
    } else phillip_ai::port_setting(p, &model, &name);
    if (model.empty()) continue;
    put(io->like[p], name);
    if (const Preset* pre = phillip_models::preset(model)) { io->ai[p] = id_of(pre); continue; }
    auto it = s.ids.find(model);
    const Row* r = it != s.ids.end() ? find_locked(it->second) : nullptr;
    if (g_room.on) { io->ai[p] = r ? r->id : kRoomAi + p; continue; }
    io->ai[p] = r && r->ai.here ? r->id : 1;   // one that isn't here: as Auto (phillip_models::choose)
  }
  for (const Row& r : s.rows) {
    if (r.pro) continue;
    ++io->server;
    if (r.ai.here) { ++io->here; io->plays |= r.ai.mask; }
  }
  put(io->date, s.date);
  io->refresh = (int8_t)s.refresh;
  io->ready = s.ready;
  io->runs = (uint8_t)s.runs;
  return 1;
}

int32_t list(int others, int first, int32_t* out) {
  std::lock_guard<std::mutex> lk(sh().m);
  int n = 0;
  for (int pass = 0; pass < 2; ++pass)
    for (const Row& r : sh().rows) {
      const bool plays = first >= 0 && first < 26 && (r.ai.mask >> first & 1);
      if (r.pro || (r.ai.here != 0) == (others != 0) || plays != (pass == 0) || n >= 512) continue;
      out[n++] = r.id;
    }
  return n;
}

int32_t like(int id, int kind, char (*out)[24]) {
  std::lock_guard<std::mutex> lk(sh().m);
  std::vector<std::string> names;
  const Preset* pre = preset_of(id);
  const Row* one = pre ? nullptr : find_locked(id);
  if (pre && pre->kind == Preset::Level)   // one AI, once it is here
    for (const Row& r : sh().rows) if (r.name == pre->id + 1 && r.ai.here) one = &r;
  if (one || !pre) {
    if (one) names = one->names;
  } else {
    std::set<std::string> have;
    for (const Row& r : sh().rows)
      if (!r.pro && r.ai.here && (kind < 0 || kind > 25 || (r.ai.mask >> kind & 1)))
        for (const std::string& n : r.names) if (have.insert(lower(n)).second) names.push_back(n);
    std::sort(names.begin(), names.end(), [](const std::string& a, const std::string& b) { return lower(a) < lower(b); });
  }
  int n = 0;
  for (const std::string& name : names) if (n < 512 && name.size() < 24) put(out[n++], name);
  return n;
}

int32_t presets(int kind, int32_t* out) {
  const auto& all = phillip_models::presets();
  const int self = kind >= 0 && kind < 26 ? kInternal[kind] : -2;
  int n = 0;
  auto add = [&](auto&& want) { for (const Preset& p : all) if (n < 32 && want(p)) out[n++] = id_of(&p); };
  add([](const Preset& p) { return p.kind == Preset::Auto; });
  add([&](const Preset& p) { return p.kind == Preset::Pro && p.fighter == self; });
  add([](const Preset& p) { return p.kind == Preset::Level || p.kind == Preset::Basic; });
  add([&](const Preset& p) { return p.kind == Preset::Pro && p.fighter != self; });
  return n;
}

std::string name_of(int id) {
  std::lock_guard<std::mutex> lk(sh().m);
  const Row* r = find_locked(id);
  return r ? r->name : std::string();
}

}  // namespace

int32_t call(int32_t op, int32_t a, int32_t b, void* io) {
  nudge();
  switch (op) {
    case mu::MU_PHILLIP_STATE: return state((mu::MuPhillipState*)io);
    case mu::MU_PHILLIP_LIST: return list(a, b, (int32_t*)io);
    case mu::MU_PHILLIP_AI: {
      std::lock_guard<std::mutex> lk(sh().m);
      const Row* r = find_locked(a);
      if (r) *(mu::MuPhillipAi*)io = r->ai;
      else if (g_room.on && a >= kRoomAi && a < kRoomAi + 4) {
        auto* out = (mu::MuPhillipAi*)io;
        *out = mu::MuPhillipAi{};
        put(out->label, g_room.port[a - kRoomAi].ai);
        out->mask = 0x3FFFFFF;
        out->who = out->foe = -1;
        return 1;
      }
      return r != nullptr;
    }
    case mu::MU_PHILLIP_PICK:
    case mu::MU_PHILLIP_WANT: {
      const int kind = b & 255, foe = (b >> 8 & 255) - 1;
      const Preset* pre = preset_of(a);
      { std::lock_guard<std::mutex> lk(sh().m); if (!sh().ready) return 0; }   // the list is read on its own thread
      const std::string choice = pre ? std::string(pre->id) : name_of(a);
      if (kind > 25 || choice.empty()) return 0;
      const int self = kInternal[kind], opponent = foe >= 0 && foe < 26 ? kInternal[foe] : -1;
      const std::string name = op == mu::MU_PHILLIP_WANT ? phillip_models::wants(self, opponent, choice)
                                                         : phillip_models::choose(self, opponent, choice, false);
      std::lock_guard<std::mutex> lk(sh().m);
      auto it = sh().ids.find(name);
      return it != sh().ids.end() ? it->second : 0;
    }
    case mu::MU_PHILLIP_PRESETS: return presets(a, (int32_t*)io);
    case mu::MU_PHILLIP_PRESET: {
      const Preset* p = preset_of(a);
      if (!p) return 0;
      auto* out = (mu::MuPhillipPreset*)io;
      *out = mu::MuPhillipPreset{};
      put(out->name, p->name);
      out->kind = (int8_t)p->kind;
      out->who = (int8_t)(p->fighter >= 0 ? kind_of(p->fighter) : -1);
      out->costume = (int8_t)p->costume;
      return 1;
    }
    case mu::MU_PHILLIP_LIKE: return like(a, b, (char (*)[24])io);
    case mu::MU_PHILLIP_SET: {
      if (a < 0 || a > 3) return 0;
      const Preset* pre = preset_of(b);
      std::string model = pre ? std::string(pre->id) : b > 1 ? name_of(b) : "";
      if (g_room.on && b >= kRoomAi && b < kRoomAi + 4) model = g_room.port[b - kRoomAi].ai;
      if (b > 1 && model.empty()) return 0;
      if (g_room.on) {
        if (g_room.set) g_room.set(a, model, io ? std::string((const char*)io) : std::string());
        return 1;
      }
      std::string old, name;
      phillip_ai::port_setting(a, nullptr, &old);
      name = b && io ? std::string((const char*)io) : old;   // Melee's CPU: what he was like stays for next time
      if (sh().save) sh().save(a, model, name);
      return 1;
    }
    case mu::MU_PHILLIP_MATCH: {
      if (a > 3) return 0;
      for (std::string& ai : g_match_ai) ai.clear();
      g_match_on = a >= 0;
      g_match_pad = a >= 0 && io ? *(const int32_t*)io : -1;   // between PCs: whose place he takes here
      if (!g_match_on || b == 0) return 1;
      const Preset* pre = preset_of(b);
      g_match_ai[a] = pre ? std::string(pre->id) : name_of(b);
      return 1;
    }
    case mu::MU_PHILLIP_DOWNLOAD:
      if (const std::string name = name_of(a); !name.empty()) post([name, first = b != 0] { phillip_models::download(name, first); });
      return 1;
    case mu::MU_PHILLIP_REFRESH: post([] { phillip_models::refresh(); }); return 1;
  }
  return 0;
}

bool match_ai(std::string ai[4], int* pad) {
  if (pad) *pad = g_match_pad;
  for (int p = 0; p < 4; ++p) ai[p] = g_match_ai[p];
  return g_match_on;
}

void set_room(const RoomView& room) {
  bool same = room.on == g_room.on;
  for (int p = 0; p < 4 && same && room.on; ++p) {
    const RoomPort &a = room.port[p], &b = g_room.port[p];
    same = a.ai == b.ai && a.like == b.like && a.may == b.may && a.mine == b.mine && a.pct == b.pct;
  }
  if (same) return;
  g_room = room;
  ++g_room_serial;
}

int room_ai(const std::string& ai, int fighter, int foe) {
  using Clock = std::chrono::steady_clock;
  static std::map<std::string, Clock::time_point> tried;   // the lobby's thread only: what failed is tried again after 15 s
  static Clock::time_point listed{};
  Shared& s = sh();
  nudge();
  int refresh = 0;
  bool untried = false;
  {
    std::lock_guard<std::mutex> lk(s.m);
    start_locked();
    if (!s.ready) return 0;   // the list is read on its own thread
    if (s.runs == 2) return -1;
    refresh = s.refresh;
    untried = s.runs == 0;   // whether an AI can play here is found out with the first one (build): with none, get it first
  }
  if (fighter < 0 || fighter > 25) return 0;
  const Preset* pre = phillip_models::preset(ai);
  const int self = kInternal[fighter], opponent = foe >= 0 && foe < 26 ? kInternal[foe] : -1;
  const std::string have = phillip_models::choose(self, opponent, ai, false);
  if (foe < 0 && !(pre && pre->kind == Preset::Level)) return have.empty() ? 0 : 100;   // nobody to fight yet
  const std::string want = phillip_models::wants(self, opponent, ai);
  const auto due = [](Clock::time_point& at) {
    const auto now = Clock::now();
    if (at != Clock::time_point{} && now - at < std::chrono::seconds(15)) return false;
    at = now;
    return true;
  };
  if (!want.empty() && want == have) return untried ? 99 : 100;
  if (want.empty()) {   // nothing for it in the list this PC has: the server's may say more
    if (refresh > 0) return 0;
    if (due(listed)) { post([] { phillip_models::refresh(); }); return have.empty() ? 0 : 100; }
    return have.empty() ? -1 : 100;
  }
  mu::MuPhillipAi a{};
  {
    std::lock_guard<std::mutex> lk(s.m);
    for (const Row& r : s.rows) if (r.name == want) a = r.ai;
  }
  if (a.download > 0) return std::min<int>(a.percent, 99);
  const bool failed = a.download < 0;
  if (due(tried[want])) post([want] { phillip_models::download(want, true); });
  return !failed ? 0 : have.empty() ? -1 : 100;
}

void set_save(std::function<void(int, const std::string&, const std::string&)> save) { sh().save = std::move(save); }

void post(std::function<void()> job) {
  Shared& s = sh();
  { std::lock_guard<std::mutex> lk(s.m); s.jobs.push_back(std::move(job)); start_locked(); }
  s.wake.notify_one();
}

}  // namespace phillip_menu
