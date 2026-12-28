// The lobby, module lobby_file_cache (lobby_file_cache.h).
// SPDX-License-Identifier: GPL-2.0-or-later
#include "lobby_file_cache.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>

#include "sha256.h"

namespace online::lobby::files::cache {
namespace {
namespace fs = std::filesystem;
std::mutex g_mutex;
fs::path g_folder;
uint64_t g_cap = kCapDefault;
Check g_check;
struct Known { std::string hash; uint64_t size = 0; fs::file_time_type time; };
std::map<std::string, Known> g_hashed;        // a path's hash, while its size and time stay
std::map<std::string, fs::path> g_own;        // hash -> path, on offer now
std::map<std::string, uint64_t> g_kept;       // hash -> size, in the folder

bool good_name(const std::string& s) { Sha256::Digest d; return Sha256::from_hex(s, d); }
bool read_at(const fs::path& p, uint64_t offset, uint32_t size, std::vector<uint8_t>& out) {
  std::ifstream f(p, std::ios::binary);
  if (!f) return false;
  f.seekg((std::streamoff)offset);
  out.resize(size);
  f.read((char*)out.data(), (std::streamsize)size);
  return (uint32_t)f.gcount() == size;
}
// Past the cap: the files used longest ago go first.
void evict_locked() {
  uint64_t total = 0;
  for (const auto& k : g_kept) total += k.second;
  if (total <= g_cap) return;
  std::vector<std::pair<fs::file_time_type, std::string>> by_age;
  std::error_code ec;
  for (const auto& k : g_kept) by_age.emplace_back(fs::last_write_time(g_folder / k.first, ec), k.first);
  std::sort(by_age.begin(), by_age.end());
  for (const auto& a : by_age) {
    if (total <= g_cap) break;
    total -= g_kept[a.second];
    fs::remove(g_folder / a.second, ec);
    g_kept.erase(a.second);
  }
}
}  // namespace

void open(const std::string& folder, uint64_t cap, Check check) {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_folder = fs::u8path(folder);
  g_cap = cap;
  g_check = std::move(check);
  g_kept.clear();
  std::error_code ec;
  fs::create_directories(g_folder, ec);
  for (fs::directory_iterator it(g_folder, ec), end; !ec && it != end; it.increment(ec)) {
    std::error_code ec2;
    const std::string name = it->path().filename().u8string();
    if (!it->is_regular_file(ec2)) continue;
    if (!good_name(name)) { if (it->path().extension() == ".new") fs::remove(it->path(), ec2); continue; }   // a write cut short
    g_kept[name] = fs::file_size(it->path(), ec2);
  }
  evict_locked();
}

std::vector<Offer> offer(const std::vector<Own>& files) {
  std::vector<Offer> out;
  std::map<std::string, fs::path> own;
  for (const Own& f : files) {
    const fs::path p = fs::u8path(f.path);
    std::error_code ec;
    const uint64_t size = fs::file_size(p, ec);
    if (ec || size == 0 || size > size_max(f.kind)) continue;
    const fs::file_time_type time = fs::last_write_time(p, ec);
    std::string hash;
    {
      std::lock_guard<std::mutex> lock(g_mutex);
      const auto k = g_hashed.find(f.path);
      if (k != g_hashed.end() && k->second.size == size && k->second.time == time) hash = k->second.hash;
    }
    if (hash.empty()) {   // (not under the lock: a 16 MB file takes a moment)
      std::vector<uint8_t> bytes;
      if (!read_at(p, 0, (uint32_t)size, bytes)) continue;
      hash = Sha256::hex(Sha256::of(bytes.data(), bytes.size()));
      std::lock_guard<std::mutex> lock(g_mutex);
      g_hashed[f.path] = {hash, size, time};
    }
    own[hash] = p;
    out.push_back({hash, f.kind, (uint32_t)size});
  }
  std::lock_guard<std::mutex> lock(g_mutex);
  g_own.swap(own);
  return out;
}

std::string hash_of(const std::string& path) {
  const fs::path p = fs::u8path(path);
  std::error_code ec;
  const uint64_t size = fs::file_size(p, ec);
  if (ec || size == 0 || size > (64ull << 20)) return {};
  const fs::file_time_type time = fs::last_write_time(p, ec);
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    const auto k = g_hashed.find(path);
    if (k != g_hashed.end() && k->second.size == size && k->second.time == time) return k->second.hash;
  }
  std::vector<uint8_t> bytes;
  if (!read_at(p, 0, (uint32_t)size, bytes)) return {};
  const std::string hash = Sha256::hex(Sha256::of(bytes.data(), bytes.size()));
  std::lock_guard<std::mutex> lock(g_mutex);
  g_hashed[path] = {hash, size, time};
  return hash;
}

Store store() {
  Store s;
  s.have = [](const std::string& hash) { std::lock_guard<std::mutex> lock(g_mutex); return g_own.count(hash) != 0 || g_kept.count(hash) != 0; };
  s.read = [](const std::string& hash, uint32_t offset, uint32_t size, std::vector<uint8_t>& out) {
    fs::path p;
    {
      std::lock_guard<std::mutex> lock(g_mutex);
      const auto o = g_own.find(hash);
      if (o != g_own.end()) p = o->second;
      else if (g_kept.count(hash)) p = g_folder / hash;
      else return false;
    }
    return read_at(p, offset, size, out);
  };
  s.keep = [](const Offer& file, const std::vector<uint8_t>& bytes) {
    Check check;
    fs::path folder;
    {
      std::lock_guard<std::mutex> lock(g_mutex);
      check = g_check;
      folder = g_folder;
    }
    if (folder.empty() || !good_name(file.hash) || bytes.size() != file.size || !check || !check(file.kind, bytes)) return false;
    fs::path tmp = folder / (file.hash + ".new");
    std::error_code ec;
    {
      std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
      f.write((const char*)bytes.data(), (std::streamsize)bytes.size());
      f.flush();
      if (!f) { f.close(); fs::remove(tmp, ec); return false; }
    }
    fs::rename(tmp, folder / file.hash, ec);
    if (ec) { std::error_code ec2; fs::remove(tmp, ec2); return false; }
    std::lock_guard<std::mutex> lock(g_mutex);
    g_kept[file.hash] = bytes.size();
    evict_locked();
    return g_kept.count(file.hash) != 0;
  };
  return s;
}

std::string path(const std::string& hash) {
  std::lock_guard<std::mutex> lock(g_mutex);
  const auto o = g_own.find(hash);
  if (o != g_own.end()) return o->second.u8string();
  if (!g_kept.count(hash)) return {};
  const fs::path p = g_folder / hash;
  std::error_code ec;
  fs::last_write_time(p, fs::file_time_type::clock::now(), ec);   // used now: the last to go
  return p.u8string();
}
uint64_t bytes() {
  std::lock_guard<std::mutex> lock(g_mutex);
  uint64_t total = 0;
  for (const auto& k : g_kept) total += k.second;
  return total;
}
void clear() {
  std::lock_guard<std::mutex> lock(g_mutex);
  std::error_code ec;
  for (const auto& k : g_kept) fs::remove(g_folder / k.first, ec);
  g_kept.clear();
}

}  // namespace online::lobby::files::cache
