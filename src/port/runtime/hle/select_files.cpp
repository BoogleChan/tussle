// The character select's fighters in memory (select_files.h).
// SPDX-License-Identifier: GPL-2.0-or-later
#include "select_files.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <fstream>
#include <memory>
#include <mutex>
#include <thread>

#include "../cosmetics/skin.h"

namespace select_files {
namespace {
constexpr uint32_t kMagic = 0x3146534D, kVersion = 1;   // "MSF1"; the version: what is gathered changed
constexpr int kFighters = 27;

struct Head { uint32_t magic, version; uint64_t image_size, image_time; uint32_t count, bytes; uint64_t sum; };

uint32_t be(const std::vector<uint8_t>& b, size_t at) {
  return at + 4 <= b.size() ? (uint32_t)b[at] << 24 | (uint32_t)b[at + 1] << 16 | (uint32_t)b[at + 2] << 8 | b[at + 3] : 0;
}

uint64_t sum_of(const uint8_t* p, size_t n) {   // a file cut short or damaged, not a forged one
  uint64_t h = 0x9E3779B97F4A7C15ull ^ n;
  for (; n >= 8; p += 8, n -= 8) {
    uint64_t v;
    std::memcpy(&v, p, 8);
    h = (h ^ v) * 0x100000001B3ull;
    h ^= h >> 29;
  }
  for (; n; ++p, --n) h = (h ^ *p) * 0x100000001B3ull;
  return h;
}

std::string text(const std::vector<uint8_t>& b, size_t at) {
  std::string s;
  for (; at < b.size() && b[at] && s.size() < 128; ++at) s += (char)b[at];
  return s;
}
}  // namespace

bool idle_of(const std::vector<uint8_t>& own, uint32_t& at, uint32_t& size) {
  const uint32_t data = be(own, 4), relocations = be(own, 8), roots = be(own, 12);
  const size_t names = 0x20 + (size_t)data + 4 * (size_t)relocations;
  uint32_t root = 0;
  bool have = false;
  for (uint32_t i = 0; i < roots && i < 16 && !have; ++i)
    if (text(own, names + 8 * (size_t)roots + 8 * (size_t)be(own, 0x10) + be(own, names + 8 * i + 4)).compare(0, 6, "ftData") == 0) {
      root = be(own, names + 8 * i);
      have = true;
    }
  if (!have) return false;
  const uint32_t list = be(own, 0x20 + (size_t)root + 0x0C);   // the actions: name, place, size, script, flags, one more
  int found = -1;
  if (!list) return false;
  for (int i = 0; i < 64; ++i) {                               // as the game's side looks (mu_posed.c, poses_load)
    const uint32_t name = be(own, 0x20 + (size_t)list + 0x18 * i);
    const std::string s = name ? text(own, 0x20 + (size_t)name) : std::string();
    if (s.find("_ACTION_Wait1_") != std::string::npos) { found = i; break; }
    if (found < 0 && s.find("_ACTION_Wait_") != std::string::npos) found = i;
  }
  if (found < 0) return false;
  at = be(own, 0x20 + (size_t)list + 0x18 * found + 4);
  size = be(own, 0x20 + (size_t)list + 0x18 * found + 8);
  return size != 0 && size <= 0x10000;
}

Pieces gather(const Disc& disc) {
  Pieces out;
  auto keep = [&](uint32_t at, uint32_t size) -> const std::vector<uint8_t>* {
    host::DiscPatch p;
    p.at = at;
    p.bytes.resize(((size_t)size + 31) & ~(size_t)31);   // the game reads in 32s
    if (!size || !disc.read(at, p.bytes.data(), (uint32_t)p.bytes.size())) return nullptr;
    out.push_back(std::move(p));
    return &out.back().bytes;
  };
  auto file = [&](const std::string& name) -> const std::vector<uint8_t>* {
    uint32_t at = 0, size = 0;
    if (name.empty() || !disc.find(name, &at, &size) || size > (4u << 20)) return nullptr;
    return keep(at, size);
  };
  // The US game's own copy of a file is another file (.usd): both, as either may be the one read.
  auto both = [&](const std::string& name) { file(name.substr(0, name.size() - 3) + "usd"); return file(name); };
  for (const char* name : {"PlCo.dat", "EfCoData.dat", "EfZdData.dat"}) both(name);
  for (int i = 0; i < kFighters; ++i) {
    const std::string costume = cosmetics::costume_file(i, 0);
    if (costume.size() < 8) continue;
    const std::string pl = costume.substr(0, 4);
    both(costume);
    if (const std::vector<uint8_t>* own = both(pl + ".dat")) {
      uint32_t at = 0, size = 0, start = 0, whole = 0;
      if (idle_of(*own, at, size) && disc.find(pl + "AJ.dat", &start, &whole) && at < whole && size <= whole - at) keep(start + at, size);
    }
    both("GmRstM" + pl.substr(2) + ".dat");
  }
  both("GmRstMPn.dat");   // the Ice Climbers' together
  // Their sounds, which the select reads while a fighter stands in a door (mu_audio_fighters).
  for (const char* bank : {"captain", "clink", "dk", "drmario", "emblem", "falco", "fox", "ganon", "gw", "ice", "kirby", "koopa", "link",
                           "luigi", "mario", "mars", "mewtwo", "ness", "peach", "pichu", "pikachu", "purin", "samus", "yoshi", "zs"})
    for (const char* folder : {"audio/us/", "audio/"}) file(std::string(folder) + bank + ".ssm");   // either VOICES
  std::sort(out.begin(), out.end(), [](const host::DiscPatch& a, const host::DiscPatch& b) { return a.at < b.at; });
  Pieces apart;
  for (host::DiscPatch& p : out)
    if (apart.empty() || (uint64_t)apart.back().at + apart.back().bytes.size() <= p.at) apart.push_back(std::move(p));
  return apart;
}

bool load(const std::filesystem::path& file, const Image& image, Pieces& out) {
  out.clear();
  std::error_code ec;
  const uintmax_t whole = std::filesystem::file_size(file, ec);
  if (ec || whole < sizeof(Head) || whole > (256u << 20)) return false;
  std::ifstream f(file, std::ios::binary);   // (by its path: a folder's name may have any letters)
  if (!f) return false;
  std::vector<uint8_t> all((size_t)whole);
  const bool read = (bool)f.read((char*)all.data(), (std::streamsize)all.size());
  f.close();
  Head h;
  std::memcpy(&h, all.data(), sizeof h);
  if (!read || h.magic != kMagic || h.version != kVersion || h.image_size != image.size || h.image_time != image.time ||
      h.count > 4096 || sizeof h + 8 * (size_t)h.count + h.bytes != all.size() || sum_of(all.data() + sizeof h, all.size() - sizeof h) != h.sum)
    return false;
  size_t at = sizeof h + 8 * (size_t)h.count;
  uint64_t after = 0;
  for (uint32_t i = 0; i < h.count; ++i) {
    uint32_t e[2];
    std::memcpy(e, all.data() + sizeof h + 8 * (size_t)i, 8);
    if (e[1] > all.size() - at || e[0] < after) { out.clear(); return false; }
    host::DiscPatch p;
    p.at = e[0];
    p.bytes.assign(all.begin() + at, all.begin() + at + e[1]);
    at += e[1];
    after = (uint64_t)e[0] + e[1];
    out.push_back(std::move(p));
  }
  return !out.empty();
}

bool save(const std::filesystem::path& file, const Image& image, const Pieces& pieces) {
  std::vector<uint8_t> body(8 * pieces.size());
  size_t bytes = 0;
  for (size_t i = 0; i < pieces.size(); ++i) {
    const uint32_t e[2] = {pieces[i].at, (uint32_t)pieces[i].bytes.size()};
    std::memcpy(body.data() + 8 * i, e, 8);
    body.insert(body.end(), pieces[i].bytes.begin(), pieces[i].bytes.end());
    bytes += pieces[i].bytes.size();
  }
  const Head h = {kMagic, kVersion, image.size, image.time, (uint32_t)pieces.size(), (uint32_t)bytes, sum_of(body.data(), body.size())};
  std::filesystem::path part = file;   // whole or not there
  part += ".part";
  std::ofstream f(part, std::ios::binary | std::ios::trunc);
  if (!f) return false;
  f.write((const char*)&h, sizeof h);
  f.write((const char*)body.data(), (std::streamsize)body.size());
  f.close();
  const bool ok = !f.fail();
  std::error_code ec;
  if (ok) std::filesystem::rename(part, file, ec);
  if (!ok || ec) { std::filesystem::remove(part, ec); return false; }
  return true;
}

#ifndef SELECT_FILES_TEST
namespace {
std::mutex g_mutex;
bool g_want = false, g_running = false;
std::atomic<bool> g_ready{false};

bool wanted() { std::lock_guard<std::mutex> lock(g_mutex); return g_want; }

void read_all() {
  while (!host::disc_settled()) {   // the disc isn't open yet, or the first start copies its files
    if (!wanted()) return;
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
  }
  const auto begin = std::chrono::steady_clock::now();
  Image image;
  host::disc_image(&image.size, &image.time);
  const std::filesystem::path file = host::beside_program("select_cache.bin");
  Pieces pieces;
  const bool cached = load(file, image, pieces);
  if (!cached) {
    pieces = gather({[](const std::string& n, uint32_t* at, uint32_t* size) { return host::disc_find_file(n, at, size); },
                     [](uint32_t at, void* to, uint32_t size) { return host::disc_read_plain(at, to, size); }});
    if (pieces.empty()) return;
  }
  size_t bytes = 0;
  for (const host::DiscPatch& p : pieces) bytes += p.bytes.size();
  auto kept = std::make_shared<const Pieces>(std::move(pieces));
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_want) return;
    host::set_disc_kept(kept);
    g_ready = true;
  }
  host::log("select: the fighters are in memory (%zu pieces, %.1f MB, %s, %.0f ms)", kept->size(), bytes / 1048576.0,
            cached ? "from select_cache.bin" : "from the disc",
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count());
  if (!cached && !save(file, image, *kept)) host::log("select: select_cache.bin can't be written; the disc is read again next time");
}
}  // namespace

void want(bool on) {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_want = on;
  if (!on) {
    if (g_ready.exchange(false)) host::set_disc_kept(nullptr);
    return;
  }
  if (g_running || g_ready) return;
  g_running = true;
  std::thread([] {
    try { read_all(); } catch (const std::exception& e) { host::log("select: %s", e.what()); }
    std::lock_guard<std::mutex> lock(g_mutex);
    g_running = false;   // what couldn't be read is tried again with the next want()
  }).detach();
}

bool ready() { return g_ready.load(); }
#endif

}  // namespace select_files
