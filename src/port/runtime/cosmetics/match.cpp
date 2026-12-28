// Cosmetics, module match (match.h).
// SPDX-License-Identifier: GPL-2.0-or-later
#include "match.h"

#include <algorithm>
#include <cctype>
#include <condition_variable>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <thread>

#include "downloads.h"
#include "file_check.h"
#include "nucleus.h"
#include "portrait_pose.h"
#include "sheik_portrait.h"
#include "store.h"

namespace cosmetics::match {
namespace {

constexpr size_t kCacheBytes = 96u << 20;            // of prepared bytes; past it the ones not used for longest go

using Bytes = std::shared_ptr<const std::vector<Write>>;
struct Head { bool there = false; std::vector<uint8_t> header; uint32_t root = 0; };   // of a disc file: enough to know it in memory
struct Disc { std::string name; Head head; DatFile dat; };
struct Job { std::string file; int kind = -1, costume = 0; Skin skin; };
struct Cached { Bytes bytes; size_t size = 0; uint64_t used = 0; };
struct Sheik { int costume = 0; bool skinned = false; Skin skin; };   // a portrait of hers: the disc's colours or a skin's
struct Worn { int port = -1, costume = 0, slot = 0; };          // who wears a file in this match

std::mutex g_mutex;                                   // everything below
std::condition_variable g_idle;
Hooks g_hooks;
std::map<std::string, std::vector<Skin>> g_players;
std::map<std::string, Cached> g_cache;
std::map<std::string, std::shared_ptr<const Drawn>> g_drawn;   // the pictures, by picture_key; null: none of its own
std::map<std::string, Head> g_heads;                  // by the disc's name, each file read once
size_t g_cache_bytes = 0;
uint64_t g_clock = 0;
std::vector<Job> g_jobs;
std::vector<Skin> g_to_draw;
std::vector<Sheik> g_sheiks;                          // her portraits still to make
std::set<std::string> g_sheiks_asked;                 // by sheik_key, those and the one being made
bool g_working = false;
std::map<std::string, std::vector<Worn>> g_worn;      // by file, this match
std::set<std::string> g_written;                      // files with a skin written into them since the program started: a
                                                      // copy the game kept may still have it

std::string stem(const std::string& name) {
  const size_t slash = name.find_last_of('/');
  std::string s = name.substr(slash == std::string::npos ? 0 : slash + 1);
  s = s.substr(0, s.find('.'));
  for (char& c : s) c = (char)std::tolower((unsigned char)c);
  return s;
}
bool stage_file(const std::string& s) { return s.compare(0, 2, "gr") == 0; }
bool data_file(const std::string& s) { return s.compare(0, 2, "pl") == 0 && s.size() == 4; }   // "plfx": not a costume
bool effects_file(const std::string& s) { return s.compare(0, 2, "ef") == 0; }   // "effxdata"

bool changes(const Skin& s, const std::string& file) {
  for (const Edit& e : s.edits) if (stem(e.file) == file && e.changes()) return true;
  return false;
}

// The disc's copies of a file: the US game's (.usd) first, as the game itself looks (lbFileGetFullName).
std::shared_ptr<Disc> read_disc(const Hooks& h, const std::string& file, const char* ending) {
  std::vector<uint8_t> bytes;
  // The disc's names begin with capitals: "PlFxNr", "GrNBa". Its lookup falls back to any case.
  auto d = std::make_shared<Disc>();
  d->name = file + ending;
  if (h.disc_file && h.disc_file(d->name.c_str(), bytes) && bytes.size() >= 0x20) {
    d->head.header.assign(bytes.begin(), bytes.begin() + 0x20);
    if (d->dat.load(std::move(bytes)) && !d->dat.roots().empty()) { d->head.there = true; d->head.root = d->dat.roots()[0].second; }
  }
  std::lock_guard<std::mutex> lock(g_mutex);
  g_heads[d->name] = d->head;
  return d->head.there ? d : nullptr;
}

std::vector<Part> scan(const Disc& d, const std::string& file, const std::string& as, int kind, int costume) {
  if (stage_file(file)) return scan_stage(d.dat, as);
  if (data_file(file)) return scan_fighter(d.dat, as, kind, costume);
  if (effects_file(file)) return scan_effects(d.dat, as);
  return scan_costume(d.dat, as);
}

std::string cache_key(const std::string& disc_name, int kind, int costume, const Skin* skin) {
  const std::string file = stem(disc_name);
  std::string k = disc_name + "|" + (data_file(file) ? std::to_string(kind) + "|" + std::to_string(costume) : "") + "|";
  return skin ? k + to_json(*skin) : k;
}

Bytes make(const Disc& d, int kind, int costume, const Skin* skin) {
  const std::string file = stem(d.name);
  std::string as = d.name;                             // the name the skin's edits give this file
  if (skin) for (const Edit& e : skin->edits) if (stem(e.file) == file) { as = e.file; break; }
  return std::make_shared<const std::vector<Write>>(file_bytes(d.dat, scan(d, file, as, kind, costume), skin));
}

// g_mutex held.
void remember(const std::string& key, const Bytes& b) {
  size_t size = 0;
  for (const Write& w : *b) size += w.bytes.size() + sizeof(Write);
  Cached& c = g_cache[key];
  g_cache_bytes += size - c.size;
  c = {b, size, ++g_clock};
  while (g_cache_bytes > kCacheBytes && g_cache.size() > 1) {
    auto old = g_cache.end();
    for (auto it = g_cache.begin(); it != g_cache.end(); ++it)
      if (it->first != key && (old == g_cache.end() || it->second.used < old->second.used)) old = it;
    if (old == g_cache.end()) break;
    g_cache_bytes -= old->second.size;
    g_cache.erase(old);
  }
}

// ---- pictures
int pair_of(int subject) { return subject == 18 ? 19 : subject == 19 ? 18 : subject == 14 ? 26 : subject == 26 ? 14 : -1; }

// (`partner`: Nana's skin in the Ice Climbers' portrait, which shows both.)
std::string picture_key(Which w, const Skin& s, const Skin* partner = nullptr) {
  return std::string(w == Which::Stock ? "s|" : "p|") + to_json(s) + (w == Which::Portrait && partner ? "|" + to_json(*partner) : "");
}

// The disc's file of a picture, kept while several are made (g_work_files), else read for one.
std::shared_ptr<Disc> open_disc(const Hooks& h, const std::string& name) {
  const std::string stem_ = name.substr(0, name.find('.'));
  for (const char* ending : {".usd", ".dat"}) if (auto d = read_disc(h, stem_, ending)) return d;
  return nullptr;
}

// ---- a portrait posed from the skin's own model (portrait_pose.h): what a fighter with a pose has for one
PortraitMaker g_portrait_maker;       // g_mutex

// A skin's colours put into a file of the disc as read (`name`: the disc's name for it).
void wear(const std::string& name, std::vector<uint8_t>& bytes, const Skin& skin, int costume) {
  DatFile f;
  if (!f.load(bytes)) return;
  const std::string file = stem(name);
  std::string as = name;                               // the name the skin's edits give this file
  for (const Edit& e : skin.edits) if (stem(e.file) == file) { as = e.file; break; }
  for (const Write& w : file_bytes(f, data_file(file) ? scan_fighter(f, as, 0, costume) : effects_file(file) ? scan_effects(f, as) : scan_costume(f, as), &skin))
    if (0x20 + (size_t)w.at + w.bytes.size() <= bytes.size()) std::memcpy(bytes.data() + 0x20 + w.at, w.bytes.data(), w.bytes.size());
}

// `partner`: Nana's skin, with Popo's. `made`: false when no portrait could be posed (the disc's is painted then);
// a null result with it true: the skin changes nothing of the fighter, whose portrait stays the disc's.
std::shared_ptr<const Drawn> draw_posed(const Hooks& h, const Skin& s, const Skin* partner, bool* made) {
  *made = false;
  PortraitMaker maker;
  { std::lock_guard<std::mutex> lock(g_mutex); maker = g_portrait_maker; }
  if (!maker || !h.disc_file) return nullptr;
  // Whose files the skins change: the fighter's costume and its own data (its articles), and Nana's beside Popo's.
  struct Worn { std::string file; const Skin* skin; int costume; };
  std::vector<Worn> worn;
  auto add = [&](int subject, const Skin* skin) {
    const int costume = s.costume >= 0 && s.costume < costumes_of(subject) ? s.costume : 0;
    const std::string name = stem(costume_file(subject, costume));
    if (!skin) return;
    for (const std::string& file : {name, name.substr(0, 4)}) if (changes(*skin, file)) worn.push_back({file, skin, costume});
  };
  add(s.subject, &s);
  if (s.subject == 14) add(26, partner);
  *made = true;
  const bool sourced = !s.source.sha256.empty();   // made on a downloaded file: its own model is what is posed
  if (worn.empty() && !sourced) return nullptr;
  const int costume = s.costume >= 0 && s.costume < costumes_of(s.subject) ? s.costume : 0;
  const std::string own = stem(costume_file(s.subject, costume));
  const Bitmap b = maker([&](const char* name, std::vector<uint8_t>& out) {
    const std::string file = stem(name);
    if (!(sourced && file == own && downloads::read(s.source.sha256, out)) && !h.disc_file(name, out)) return false;
    for (const Worn& w : worn) if (w.file == file) wear(name, out, *w.skin, w.costume);
    return true;
  }, s.subject, costume);
  if (!b) { *made = false; return nullptr; }
  auto out = std::make_shared<Drawn>();
  out->width = b.width; out->height = b.height;
  out->texels = direct_texels(b);
  return out;
}

std::shared_ptr<const Drawn> draw(const Hooks& h, Which w, const Skin& s, const Disc* pictures, const Skin* partner = nullptr) {
  if (w == Which::Portrait && posed_portrait_known(s.subject)) {
    bool made = false;
    auto d = draw_posed(h, s, partner, &made);
    if (made) return d;
  }
  std::shared_ptr<Disc> own;
  if (!pictures) { own = open_disc(h, picture_file(w)); pictures = own.get(); }
  const auto costume = open_disc(h, costume_file(s.subject, s.costume));
  if (!pictures || !costume) return nullptr;
  std::vector<Part> parts = scan_costume(costume->dat, costume_file(s.subject, s.costume));
  std::vector<SkinColour> colours = skin_colours(costume->dat, parts, s);
  if (s.subject == 3)                                  // Mr. Game & Watch: his colours are in his own data
    if (const auto d = open_disc(h, "PlGw.dat")) colours = skin_colours(d->dat, scan_fighter(d->dat, "PlGw.dat", 24, s.costume), s);
  const PictureMap m = split(read_bitmap(pictures->dat, w, s.subject, s.costume), w, s.subject, s.costume);
  if (!m.bitmap) return nullptr;
  // A labelled stock icon follows the costume's materials (pictures.h): the fighter's other vanilla costumes are read for
  // them. This is the worker's thread, before the match; what it makes is kept (keep()).
  Vanilla vanilla;
  bool labelled = false;
  for (const PicturePart& p : m.parts) labelled = labelled || !p.material.empty();
  if (labelled && s.subject != 3 && !parts.empty() && parts[0].kind == Part::Costume) {
    const int n = costumes_of(s.subject);
    std::vector<std::shared_ptr<Disc>> discs((size_t)n);
    std::vector<std::vector<Part>> scans((size_t)n);
    std::vector<CostumeFile> list((size_t)n);
    for (int k = 0; k < n; ++k) {
      if (k == s.costume) { list[(size_t)k] = {&costume->dat, &parts[0]}; continue; }
      discs[(size_t)k] = open_disc(h, costume_file(s.subject, k));
      if (!discs[(size_t)k]) continue;
      scans[(size_t)k] = scan_costume(discs[(size_t)k]->dat, costume_file(s.subject, k));
      if (!scans[(size_t)k].empty() && scans[(size_t)k][0].kind == Part::Costume) list[(size_t)k] = {&discs[(size_t)k]->dat, &scans[(size_t)k][0]};
    }
    if (s.costume >= 0 && s.costume < n) {
      const std::vector<SkinColour> tones = tone_colours(costume->dat, parts[0], materials_of(s.subject, s.costume, list), s);
      if (!tones.empty()) { colours = tones; vanilla = read_vanilla(pictures->dat, w, s.subject, s.costume); }
    }
  }
  const std::vector<PartLook> l = looks(m, w, s, colours, vanilla.pictures.empty() ? nullptr : &vanilla);
  if (!changes(m, l)) return nullptr;
  auto out = std::make_shared<Drawn>();
  out->width = m.bitmap.width; out->height = m.bitmap.height;
  out->texels = direct_texels(paint(m, l));
  return out;
}

// g_mutex held.
std::shared_ptr<const Drawn> keep(const std::string& key, std::shared_ptr<const Drawn> d) {
  if (d) { auto k = std::make_shared<Drawn>(*d); k->key = ++g_clock; d = k; }
  if (g_drawn.size() > 400) g_drawn.clear();           // whoever shows one holds it
  return g_drawn[key] = d;
}

// ---- Sheik's portrait: the disc has none, so it is made from her model (sheik_portrait.h). A room's select asks for it.
std::string sheik_key(const Sheik& s) { return "k|" + std::to_string(s.costume) + "|" + (s.skinned ? to_json(s.skin) : ""); }

std::shared_ptr<const Drawn> draw_sheik(const Hooks& h, const Sheik& s, const Disc& data, const Disc& results) {
  const std::string name = costume_file(19, s.costume);
  std::vector<uint8_t> bytes;
  if (!h.disc_file || !(h.disc_file((name.substr(0, name.size() - 3) + "usd").c_str(), bytes) || h.disc_file(name.c_str(), bytes))) return nullptr;
  DatFile f;
  if (!f.load(bytes)) return nullptr;
  if (s.skinned) {
    for (const Write& w : file_bytes(f, scan_costume(f, name), &s.skin))
      if (0x20 + (size_t)w.at + w.bytes.size() <= bytes.size()) std::memcpy(bytes.data() + 0x20 + w.at, w.bytes.data(), w.bytes.size());
    if (!f.load(std::move(bytes))) return nullptr;
  }
  const Bitmap b = sheik_portrait(f, data.dat, results.dat);
  if (!b) return nullptr;
  auto out = std::make_shared<Drawn>();
  out->width = b.width; out->height = b.height;
  out->texels = direct_texels(b);
  return out;
}

void draw_sheiks(const Hooks& h, const std::vector<Sheik>& all) {
  const auto data = open_disc(h, "PlSk.dat"), results = open_disc(h, "GmRstMSk.dat");
  for (const Sheik& s : all) {
    const auto d = data && results ? draw_sheik(h, s, *data, *results) : nullptr;
    const std::string key = sheik_key(s);
    std::lock_guard<std::mutex> lock(g_mutex);
    keep(key, d);                                      // (null: none could be made; not asked for again)
    g_sheiks_asked.erase(key);
  }
}

void draw_all(const Hooks& h, const std::vector<Skin>& skins) {
  for (Which w : {Which::Stock, Which::Portrait}) {
    std::shared_ptr<Disc> file;
    for (const Skin& s : skins) {
      if (w == Which::Portrait && s.subject == 19) continue;   // made from her model, when it is asked for
      const Skin* partner = nullptr;                   // Nana's, worn with this one of Popo's
      if (s.subject == 14) for (const Skin& n : skins) if (n.subject == 26 && n.costume == s.costume && n.slot == s.slot) { partner = &n; break; }
      const std::string key = picture_key(w, s, partner);
      { std::lock_guard<std::mutex> lock(g_mutex); if (g_drawn.count(key)) continue; }
      if (!file && !(file = open_disc(h, picture_file(w)))) return;
      auto d = draw(h, w, s, file.get(), partner);
      std::lock_guard<std::mutex> lock(g_mutex);
      if (!g_drawn.count(key)) keep(key, d);
    }
  }
}

void work() {
  std::unique_lock<std::mutex> lock(g_mutex);
  while (!g_jobs.empty()) {
    const Job j = std::move(g_jobs.front());
    g_jobs.erase(g_jobs.begin());
    const Hooks hooks = g_hooks;
    if (g_cache.count(cache_key(j.file + ".usd", j.kind, j.costume, &j.skin)) || g_cache.count(cache_key(j.file + ".dat", j.kind, j.costume, &j.skin))) continue;
    lock.unlock();
    for (const char* ending : {".usd", ".dat"}) {
      const std::shared_ptr<Disc> d = read_disc(hooks, j.file, ending);
      if (!d) continue;
      const std::string key = cache_key(d->name, j.kind, j.costume, &j.skin);
      { std::lock_guard<std::mutex> l(g_mutex); if (g_cache.count(key)) break; }
      const Bytes b = make(*d, j.kind, j.costume, &j.skin);
      std::lock_guard<std::mutex> l(g_mutex);
      remember(key, b);
      break;                                           // the one the US game reads; the other language's is made when met
    }
    lock.lock();
  }
  while (!g_to_draw.empty()) {
    const std::vector<Skin> skins = std::move(g_to_draw);
    g_to_draw.clear();
    const Hooks hooks = g_hooks;
    lock.unlock();
    draw_all(hooks, skins);
    lock.lock();
    if (!g_jobs.empty()) { lock.unlock(); return work(); }
  }
  if (!g_sheiks.empty()) {
    const std::vector<Sheik> all = std::move(g_sheiks);
    g_sheiks.clear();
    const Hooks hooks = g_hooks;
    lock.unlock();
    draw_sheiks(hooks, all);
    return work();                                     // (what came meanwhile)
  }
  g_working = false;
  g_idle.notify_all();
}

// g_mutex held.
void queue(const std::vector<Skin>& skins) {
  for (const Skin& s : skins) {
    std::set<std::string> files;
    for (const Edit& e : s.edits) if (e.changes()) files.insert(stem(e.file));
    // Mr. Game & Watch's colours hang on his costume and kind (24); no other file's do.
    if (!s.stage) g_to_draw.push_back(s);
    for (const std::string& f : files) if (!s.slot || data_file(f)) g_jobs.push_back({f, !s.stage && s.subject == 3 ? 24 : 0, s.costume, s});
  }
  if ((g_jobs.empty() && g_to_draw.empty()) || g_working) return;
  g_working = true;
  std::thread(work).detach();
}

// Her portrait in a costume, or null while it is made (and when there is none).
std::shared_ptr<const Drawn> sheik(Sheik s) {
  const std::string key = sheik_key(s);
  std::lock_guard<std::mutex> lock(g_mutex);
  const auto it = g_drawn.find(key);
  if (it != g_drawn.end()) return it->second;
  if (!g_sheiks_asked.insert(key).second) return nullptr;
  g_sheiks.push_back(std::move(s));
  if (!g_working) {
    g_working = true;
    std::thread(work).detach();
  }
  return nullptr;
}

// The kind as the cache names it: only Mr. Game & Watch's matters (queue).
int kind_of(int kind) { return kind == 24 ? 24 : 0; }

void put(const Loaded& f, const Skin* skin) {
  const std::string file = stem(f.name);
  Hooks hooks;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!skin && !g_written.count(file)) return;       // the disc's own, as it is
    hooks = g_hooks;
  }
  // The copy of the file the game has: the one whose header is in memory.
  const char* found = nullptr;
  uint8_t* data = nullptr;
  for (const char* ending : {".usd", ".dat"}) {
    Head head;
    bool known;
    {
      std::lock_guard<std::mutex> lock(g_mutex);
      const auto it = g_heads.find(file + ending);
      known = it != g_heads.end();
      if (known) head = it->second;
    }
    if (!known) if (const auto d = read_disc(hooks, file, ending)) head = d->head;
    if (!head.there) continue;
    uint8_t* at = f.from_root ? f.data - head.root : f.data;
    if (std::memcmp(at - 0x20, head.header.data(), 0x20) != 0) continue;
    found = ending; data = at;
    break;
  }
  if (!found) {
    if (hooks.log) hooks.log("cosmetics: " + f.name + " in the game isn't the disc's; it stays as it is");
    return;
  }
  const int kind = kind_of(f.kind);
  const std::string key = cache_key(file + found, kind, f.costume, skin);
  Bytes bytes;
  {
    std::unique_lock<std::mutex> lock(g_mutex);
    auto it = g_cache.find(key);
    if (it != g_cache.end()) { it->second.used = ++g_clock; bytes = it->second.bytes; }
  }
  const bool ready = bytes != nullptr;
  if (!bytes) {
    const std::shared_ptr<Disc> disc = read_disc(hooks, file, found);
    if (!disc) return;
    bytes = make(*disc, kind, f.costume, skin);
    std::lock_guard<std::mutex> lock(g_mutex);
    remember(key, bytes);
  }
  size_t total = 0;
  for (const Write& w : *bytes) {
    std::memcpy(data + w.at, w.bytes.data(), w.bytes.size());
    if (hooks.wrote) hooks.wrote(data + w.at, (uint32_t)w.bytes.size());
    total += w.bytes.size();
  }
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (skin) g_written.insert(file);
  }
  if (hooks.log)
    hooks.log("cosmetics: " + file + found + (skin ? " wears \"" + skin->name + "\"" : std::string(" as on the disc")) + ", " +
              std::to_string(total / 1024) + " KB" + (ready ? "" : " (made now)"));
}

std::vector<Skin> skins_of(const Wearer& w, bool stage) {
  if (w.who == Wearer::Mine) return store::all_in_use(stage);
  if (w.who == Wearer::Other) {
    std::lock_guard<std::mutex> lock(g_mutex);
    auto it = g_players.find(w.player);
    if (it == g_players.end()) return {};
    std::vector<Skin> out;   // (a player's list holds both kinds: their fighters', and a room owner's stages')
    for (const Skin& s : it->second) if (s.stage == stage) out.push_back(s);
    return out;
  }
  return {};
}

// The skin a player wears in a costume: an added one, or the one that takes a vanilla costume's place.
bool worn_skin(int subject, int costume, int slot, const Wearer& w, Skin& out) {
  for (Skin& s : skins_of(w, false))
    if (!s.stage && s.subject == subject && s.slot == slot && (slot || s.costume == costume)) { out = std::move(s); return true; }
  return false;
}

// The skin of a player's that recolours the file, if any.
bool skin_of(const Wearer& w, bool stage, const std::string& file, int costume, int slot, bool of_data, Skin& out) {
  for (Skin& s : skins_of(w, stage))
    if (s.stage == stage && s.slot == slot && (!of_data || slot || s.costume == costume) && changes(s, file)) { out = std::move(s); return true; }
  return false;
}

// The stage skin of a player's that is made on a downloaded file (Skin::source), for the stage a file is ("GrNLa.dat",
// "/GrNLa.dat", "grnla").
bool sourced_stage(const std::string& file, const Wearer& w, Skin& out) {
  const int stage = nucleus::stage_of(file.substr(file.find_last_of("/\\") == std::string::npos ? 0 : file.find_last_of("/\\") + 1));
  if (stage < 0) return false;
  for (Skin& s : skins_of(w, true))
    if (s.stage && s.subject == stage && !s.source.sha256.empty()) { out = std::move(s); return true; }
  return false;
}

// The skin a port's fighter wears that recolours the file, if any.
bool skin_for(const std::string& file, int port, int costume, int slot, bool of_data, Skin& out) {
  std::function<Wearer(int)> who;
  { std::lock_guard<std::mutex> lock(g_mutex); who = g_hooks.wearer; }
  return skin_of(who ? who(port) : Wearer{}, port < 0, file, costume, slot, of_data, out);
}
void put_worn(const Loaded& f) {
  if (!f.data) return;
  const std::string file = stem(f.name);
  std::vector<Worn> worn;
  std::function<Wearer(int)> who;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_worn[file].push_back({f.port, f.costume, f.slot});
    worn = g_worn[file];
    who = g_hooks.wearer;
  }
  auto mine = [&](int port) { return !who || who(port).who == Wearer::Mine; };
  std::stable_sort(worn.begin(), worn.end(), [&](const Worn& a, const Worn& b) {
    const bool ma = mine(a.port), mb = mine(b.port);
    return ma != mb ? ma : a.port < b.port;
  });
  Skin skin;
  for (const Worn& w : worn) {
    if (!skin_for(file, w.port, w.costume, w.slot, data_file(file), skin)) continue;
    Loaded as = f;
    as.costume = w.costume;
    put(as, &skin);
    return;
  }
  put(f, nullptr);
}

}  // namespace

void set_portrait_maker(PortraitMaker maker) {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_portrait_maker = std::move(maker);
}

void set_hooks(Hooks h) {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_hooks = std::move(h);
}

void put_player(const std::string& player, std::vector<Skin> skins) {
  std::lock_guard<std::mutex> lock(g_mutex);
  queue(skins);
  if (skins.empty()) g_players.erase(player);
  else g_players[player] = std::move(skins);
}

void clear_players() {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_players.clear();
}

void prepare() {
  std::vector<Skin> skins = store::all_in_use(false), stages = store::all_in_use(true);
  skins.insert(skins.end(), std::make_move_iterator(stages.begin()), std::make_move_iterator(stages.end()));
  std::lock_guard<std::mutex> lock(g_mutex);
  queue(skins);
}

void wait() {
  std::unique_lock<std::mutex> lock(g_mutex);
  g_idle.wait(lock, [] { return !g_working; });
}

void stage(const Loaded& file) {
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_worn.clear();
  }
  if (!file.data) return;
  // A stage made on a downloaded file is not the disc's file in memory (stage_copy): nothing is written over it.
  {
    std::function<Wearer(int)> who;
    { std::lock_guard<std::mutex> lock(g_mutex); who = g_hooks.wearer; }
    Skin made;
    if (sourced_stage(file.name, who ? who(-1) : Wearer{}, made)) return;
  }
  Skin skin;
  const bool have = skin_for(stem(file.name), -1, 0, 0, false, skin);
  put(file, have ? &skin : nullptr);
}

std::vector<uint8_t> stage_copy(const std::string& file, const Wearer& who, bool online) {
  Hooks hooks;
  { std::lock_guard<std::mutex> lock(g_mutex); hooks = g_hooks; }
  Skin s;
  std::vector<uint8_t> own, disc, merged;
  if (!sourced_stage(file, who, s) || !hooks.disc_file) return {};
  const char* name = nucleus::stage_file_of(s.subject);
  if (!name || !downloads::read(s.source.sha256, own)) { if (hooks.log) hooks.log("cosmetics: the stage skin \"" + s.name + "\" is made on a downloaded file that is not on this PC"); return {}; }
  std::string leaf = file;
  if (const size_t slash = leaf.find_last_of("/\\"); slash != std::string::npos) leaf.erase(0, slash + 1);
  if (!hooks.disc_file(leaf.c_str(), disc) && !hooks.disc_file(name, disc)) return {};
  const check::Stage c = check::stage(own, disc, check::StageRules{s.subject, online}, &merged);
  if (!c.wearable()) { if (hooks.log) hooks.log("cosmetics: the stage skin \"" + s.name + "\" is not worn: " + c.why); return {}; }
  if (hooks.log) hooks.log("cosmetics: " + leaf + " with the look of \"" + s.name + "\", " + std::to_string(c.taken) + " of " + std::to_string(c.groups) + " parts, " + std::to_string(merged.size() / 1024) + " KB");
  return merged;
}

void stage_part(const Loaded& file) {
  if (!file.data || file.name.empty()) return;
  Skin skin;
  Loaded f = file;
  f.port = -1;
  const bool have = skin_for(stem(f.name), -1, 0, 0, false, skin);
  put(f, have ? &skin : nullptr);
}

void fighter(const Loaded& costume, const Loaded& data) {
  if (!costume.slot) put_worn(costume);
  put_worn(data);
}

void paint(const std::string& name, std::vector<uint8_t>& bytes, bool stage, int kind, int costume, int slot, int subject, const Wearer& who) {
  const std::string file = stem(name);
  if (stage_file(file) != stage || (!stage && file.compare(0, 2, "pl") != 0)) return;
  Skin skin;
  if (!skin_of(who, stage, file, costume, slot, data_file(file), skin) || (!stage && skin.subject != subject)) return;
  Disc d;
  d.name = name;
  if (!d.dat.load(bytes) || d.dat.roots().empty()) return;
  const Bytes made = make(d, kind_of(kind), costume, &skin);   // held while it is read: a range-for would let go of it at once
  for (const Write& w : *made)
    if (0x20 + (size_t)w.at + w.bytes.size() <= bytes.size()) std::memcpy(bytes.data() + 0x20 + w.at, w.bytes.data(), w.bytes.size());
}

bool paints(const std::string& name, int costume, int slot, int subject, const Wearer& who) {
  const std::string file = stem(name);
  Skin skin;
  return !stage_file(file) && file.compare(0, 2, "pl") == 0 && skin_of(who, false, file, costume, slot, data_file(file), skin) &&
         skin.subject == subject;
}

uint32_t slots(int subject, const Wearer& who) {
  uint32_t mask = 0;
  const int pair = pair_of(subject);
  for (const Skin& s : skins_of(who, false))
    if (!s.stage && s.slot >= 1 && s.slot <= kSlots && (s.subject == subject || s.subject == pair)) mask |= 1u << (s.slot - 1);
  return mask;
}

int base_costume(int subject, int slot, const Wearer& who) {
  if (slot < 1 || slot > kSlots) return -1;
  Skin s;
  if (worn_skin(subject, 0, slot, who, s) || (pair_of(subject) >= 0 && worn_skin(pair_of(subject), 0, slot, who, s)))
    return s.costume < costumes_of(subject) ? s.costume : 0;
  return -1;
}

std::vector<uint8_t> costume_copy(int subject, int slot, const Wearer& who, bool online) {
  Hooks hooks;
  { std::lock_guard<std::mutex> lock(g_mutex); hooks = g_hooks; }
  const int base = base_costume(subject, slot, who);
  std::vector<uint8_t> bytes;
  if (base < 0) return bytes;
  // The US game's own copy first, as the game looks (read_disc).
  auto read = [&](int costume, std::vector<uint8_t>& out) {
    const std::string n = costume_file(subject, costume);
    return hooks.disc_file && (hooks.disc_file((n.substr(0, n.size() - 3) + "usd").c_str(), out) || hooks.disc_file(n.c_str(), out));
  };
  const std::string name = costume_file(subject, base);
  if (!read(base, bytes)) return {};
  DatFile f;
  if (!f.load(bytes)) return {};
  Skin s;
  const bool have = worn_skin(subject, 0, slot, who, s);
  // One made on a file from SSBM Nucleus: that file instead of the disc's, once it has been read whole and found to be
  // a costume of this fighter's (file_check.h). Not on this PC, or not a costume the game can open: no file, and the
  // game shows neutral.
  const bool sourced = have && !s.source.sha256.empty();
  if (sourced) {
    std::vector<uint8_t> own;
    DatFile theirs;
    if (!downloads::read(s.source.sha256, own) || !theirs.load(own)) { if (hooks.log) hooks.log("cosmetics: \"" + s.name + "\" is made on a downloaded file that is not on this PC"); return {}; }
    const check::Costume c = check::costume(theirs, f);
    if (!c.wearable()) { if (hooks.log) hooks.log("cosmetics: \"" + s.name + "\" is not worn: " + c.why); return {}; }
    bytes = std::move(own);
    f = std::move(theirs);
  }
  auto put_in = [&](const std::vector<Write>& w) { for (const Write& x : w) std::memcpy(bytes.data() + 0x20 + x.at, x.bytes.data(), x.bytes.size()); };
  if (have) put_in(file_bytes(f, scan_costume(f, name), &s));
  if (online && (base != 0 || sourced)) {
    std::vector<uint8_t> neutral;
    DatFile n;
    std::vector<Write> w;
    if (!read(0, neutral) || !n.load(std::move(neutral)) || !skeleton_of(n, f, w)) return {};
    put_in(w);
  }
  if (hooks.log) hooks.log("cosmetics: " + name + " for an added costume" + (have ? ", \"" + s.name + "\"" : std::string()));
  return bytes;
}

std::vector<uint8_t> effect_copy(int subject, int costume, int slot, const Wearer& who) {
  const char* name = effect_file(subject);
  Skin s;
  if (!name || !worn_skin(subject, costume, slot, who, s) || !changes(s, stem(name))) return {};
  Hooks hooks;
  { std::lock_guard<std::mutex> lock(g_mutex); hooks = g_hooks; }
  std::vector<uint8_t> bytes;
  if (!hooks.disc_file || !hooks.disc_file(name, bytes)) return {};
  const std::vector<uint8_t> was = bytes;
  wear(name, bytes, s, costume);
  if (bytes == was) return {};
  if (hooks.log) hooks.log(std::string("cosmetics: ") + name + " for \"" + s.name + "\"");
  return bytes;
}

std::shared_ptr<const Drawn> picture(Which w, int subject, int costume, int slot, const Wearer& who) {
  Skin s;
  if (w == Which::Portrait && subject == 19) {
    Sheik k;
    k.costume = costume;
    k.skinned = worn_skin(subject, costume, slot, who, k.skin);
    return sheik(std::move(k));
  }
  if (w == Which::Portrait && subject == 18) picture(w, 19, costume, slot, who);   // her player may change into Sheik: hers is ready then
  if (!worn_skin(subject, costume, slot, who, s)) return nullptr;                  // (Nana has no picture)
  Skin nana;
  const bool both = w == Which::Portrait && subject == 14 && worn_skin(26, costume, slot, who, nana);
  const std::string key = picture_key(w, s, both ? &nana : nullptr);
  Hooks hooks;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    const auto it = g_drawn.find(key);
    if (it != g_drawn.end()) return it->second;
    hooks = g_hooks;
  }
  auto d = draw(hooks, w, s, nullptr, both ? &nana : nullptr);
  std::lock_guard<std::mutex> lock(g_mutex);
  return keep(key, d);
}

}  // namespace cosmetics::match
