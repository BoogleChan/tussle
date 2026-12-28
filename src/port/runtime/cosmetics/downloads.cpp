// Cosmetics, module downloads: see downloads.h.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "downloads.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>

#include <nlohmann/json.hpp>

#include "../online/sha256.h"

namespace cosmetics::downloads {
namespace {

namespace fs = std::filesystem;
using json = nlohmann::json;

std::mutex g_mutex;
fs::path g_folder;
std::map<std::string, Entry> g_entries;

bool hash_name(const std::string& s) {
  if (s.size() != 64) return false;
  for (char c : s) if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
  return true;
}

std::string words(const json& j, const char* key, size_t most) {
  const auto it = j.find(key);
  std::string out;
  if (it == j.end() || !it->is_string()) return out;
  for (unsigned char c : it->get_ref<const std::string&>()) if (out.size() < most && c >= ' ' && c < 127) out += (char)c;
  return out;
}
int64_t number(const json& j, const char* key, int64_t least, int64_t most, int64_t otherwise) {
  const auto it = j.find(key);
  if (it == j.end() || !it->is_number_integer()) return otherwise;
  const int64_t v = it->get<int64_t>();
  return v < least || v > most ? otherwise : v;
}

bool write(const fs::path& to, const void* data, size_t size) {
  // Whole or not at all: beside it first, then in its place.
  const fs::path part = fs::path(to).concat(".part");
  {
    std::ofstream f(part, std::ios::binary | std::ios::trunc);
    if (!f.write((const char*)data, (std::streamsize)size)) return false;
    f.flush();
    if (!f) return false;
  }
  std::error_code ec;
  fs::rename(part, to, ec);
  if (ec) { fs::remove(part, ec); return false; }
  return true;
}

std::string note(const Entry& e) {
  json j = {{"sha256", e.sha256}, {"id", e.id}, {"mod", e.mod}, {"size", e.size}, {"kind", nucleus::type_name(e.kind)},
            {"title", e.title}, {"creator", e.creator}, {"file", e.file}, {"page", e.page}, {"subject", e.subject}, {"costume", e.costume}, {"stage", e.stage}};
  return j.dump(1, ' ', false, json::error_handler_t::replace);
}
bool from_note(const std::string& text, Entry& e) {
  const json j = json::parse(text, nullptr, false);
  if (!j.is_object()) return false;
  e.sha256 = words(j, "sha256", 64);
  const std::string kind = words(j, "kind", 16);
  if (!hash_name(e.sha256) || (kind != "costume" && kind != "stage_skin" && kind != "effects")) return false;
  e.kind = kind == "costume" ? nucleus::Kind::Costume : kind == "stage_skin" ? nucleus::Kind::StageSkin : nucleus::Kind::Effects;
  e.id = number(j, "id", 1, 0x7FFFFFFF, 0);
  e.mod = number(j, "mod", 1, 0x7FFFFFFF, 0);
  e.size = number(j, "size", 1, nucleus::kFileMost, 0);
  e.title = words(j, "title", 64);
  e.creator = words(j, "creator", 40);
  e.file = words(j, "file", 48);
  e.page = words(j, "page", 600);
  if (!nucleus::own_address(e.page)) e.page.clear();
  e.subject = (int)number(j, "subject", 0, 26, -1);
  e.costume = (int)number(j, "costume", 0, 5, -1);
  e.stage = (int)number(j, "stage", 0, 64, -1);
  return e.id && e.mod && e.size;
}

}  // namespace

std::string sha256_of(const std::vector<uint8_t>& bytes) {
  online::Sha256 h;
  h.add(bytes.data(), bytes.size());
  const online::Sha256::Digest d = h.done();
  static const char* const kHex = "0123456789abcdef";
  std::string out;
  for (uint8_t b : d) { out += kHex[b >> 4]; out += kHex[b & 15]; }
  return out;
}

void open(const std::string& folder) {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_folder = fs::u8path(folder) / "nucleus";
  g_entries.clear();
  std::error_code ec;
  for (fs::directory_iterator it(g_folder, ec), end; !ec && it != end && g_entries.size() < kMost; it.increment(ec)) {
    if (it->path().extension() != ".json") continue;
    std::ifstream f(it->path(), std::ios::binary);
    const std::string text((std::istreambuf_iterator<char>(f)), {});
    Entry e;
    if (text.size() > 8192 || !from_note(text, e) || it->path().stem().u8string() != e.sha256) continue;
    const auto size = fs::file_size(g_folder / (e.sha256 + ".dat"), ec);
    if (ec || (int64_t)size != e.size) { ec.clear(); continue; }
    g_entries[e.sha256] = std::move(e);
  }
}

std::vector<Entry> list() {
  std::lock_guard<std::mutex> lock(g_mutex);
  std::vector<Entry> out;
  for (const auto& e : g_entries) out.push_back(e.second);
  std::stable_sort(out.begin(), out.end(), [](const Entry& a, const Entry& b) { return a.title < b.title; });
  return out;
}
bool find(const std::string& sha256, Entry& out) {
  std::lock_guard<std::mutex> lock(g_mutex);
  const auto it = g_entries.find(sha256);
  if (it == g_entries.end()) return false;
  out = it->second;
  return true;
}
bool have(const std::string& sha256) {
  std::lock_guard<std::mutex> lock(g_mutex);
  return g_entries.count(sha256) != 0;
}

Took put(const nucleus::Card& card, const std::vector<uint8_t>& bytes) {
  if (!card.ready() || !hash_name(card.sha256)) return Took::NotACard;
  if ((int64_t)bytes.size() != card.size) return Took::WrongSize;
  if (sha256_of(bytes) != card.sha256) return Took::WrongHash;
  Entry e;
  e.sha256 = card.sha256;
  e.id = card.id; e.mod = card.mod; e.size = card.size; e.kind = card.kind;
  e.title = card.title; e.creator = card.creator; e.file = card.file; e.page = card.page;
  e.subject = card.subject; e.costume = card.costume;
  e.stage = card.kind == nucleus::Kind::StageSkin ? nucleus::stage_of(card.stage_file) : -1;
  std::lock_guard<std::mutex> lock(g_mutex);
  if (g_folder.empty()) return Took::NotWritten;
  if (g_entries.count(e.sha256)) return Took::Had;
  if (g_entries.size() >= kMost) return Took::NotWritten;
  std::error_code ec;
  fs::create_directories(g_folder, ec);
  const std::string text = note(e);
  if (!write(g_folder / (e.sha256 + ".dat"), bytes.data(), bytes.size()) || !write(g_folder / (e.sha256 + ".json"), text.data(), text.size())) return Took::NotWritten;
  g_entries[e.sha256] = std::move(e);
  return Took::Kept;
}

bool read(const std::string& sha256, std::vector<uint8_t>& out) {
  out.clear();
  fs::path folder;
  int64_t size = 0;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    const auto it = g_entries.find(sha256);
    if (it == g_entries.end()) return false;
    folder = g_folder;
    size = it->second.size;
  }
  {
    std::ifstream f(folder / (sha256 + ".dat"), std::ios::binary);
    out.assign(std::istreambuf_iterator<char>(f), {});
  }
  if ((int64_t)out.size() == size && sha256_of(out) == sha256) return true;
  out.clear();
  remove(sha256);                     // not the file it was
  return false;
}

bool remove(const std::string& sha256) {
  std::lock_guard<std::mutex> lock(g_mutex);
  if (!hash_name(sha256) || !g_entries.erase(sha256)) return false;
  std::error_code ec;
  fs::remove(g_folder / (sha256 + ".dat"), ec);
  fs::remove(g_folder / (sha256 + ".json"), ec);
  return true;
}

}  // namespace cosmetics::downloads
