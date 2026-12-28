// The replay library (replay_library.h). The file layout is Slippi's (project-slippi/slippi-wiki
// SPEC.md): a UBJSON object whose "raw" array holds the game's events and whose "metadata" object
// follows it. The statistics follow the definitions of Slippi's own (slippi-js stats: conversions,
// openings, actions, inputs), written anew here.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "replay_library.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <set>
#include <sstream>

namespace replay {
namespace {

namespace fs = std::filesystem;
using json = nlohmann::json;

constexpr uint8_t kPayloads = 0x35, kGameStart = 0x36, kPre = 0x37, kPost = 0x38, kGameEnd = 0x39, kFrameStart = 0x3A,
                  kItem = 0x3B, kBookend = 0x3C, kFodPlatform = 0x3F, kWind = 0x40, kGround = 0x41;

uint16_t be16(const uint8_t* p) { return (uint16_t)(p[0] << 8 | p[1]); }
uint32_t be32(const uint8_t* p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
float bef(const uint8_t* p) { const uint32_t u = be32(p); float f; std::memcpy(&f, &u, 4); return std::isfinite(f) ? f : 0.f; }

bool read_file(const std::string& path, std::vector<uint8_t>& out) {
  std::ifstream f(fs::u8path(path), std::ios::binary);
  if (!f) return false;
  f.seekg(0, std::ios::end);
  const std::streamoff n = f.tellg();
  if (n <= 0 || n > (256 << 20)) return false;
  out.resize((size_t)n);
  f.seekg(0);
  return (bool)f.read((char*)out.data(), n);
}

// The file: {U\3raw[$U#l <length> <events> U\x08metadata{...}}
struct File {
  std::vector<uint8_t> bytes;
  size_t raw = 0, raw_len = 0;      // the events
  size_t meta = 0;                  // the metadata object's '{', 0 if none
  bool closed = false;
  std::map<uint8_t, uint32_t> sizes;
  size_t first_event = 0;           // after the payload sizes event
};

// The payload sizes event at the start of the events.
bool event_table(File& f, std::string* why) {
  auto fail = [&](const char* w) { if (why) *why = w; return false; };
  const uint8_t* r = f.bytes.data() + f.raw;
  if (f.raw_len < 2 || r[0] != kPayloads) return fail("no event table");
  const uint32_t n = r[1];
  if (n + 1 > f.raw_len) return fail("broken event table");
  for (uint32_t i = 2; i + 2 < n + 1; i += 3) f.sizes[r[i]] = be16(r + i + 1);
  f.first_event = 1 + n;
  // A game begun again in the same file (its recording cut off and restarted): the sizes come a second time, and the
  // match is what follows them.
  for (size_t pos = f.first_event; pos < f.raw_len;) {
    if (r[pos] == kPayloads && pos + 1 < f.raw_len && r[pos + 1] == n && pos + 1 + n < f.raw_len && r[pos + 1 + n] == kGameStart &&
        std::memcmp(r + pos, r, 1 + n) == 0) { pos += 1 + n; f.first_event = pos; continue; }
    auto it = f.sizes.find(r[pos]);
    if (it == f.sizes.end()) break;
    pos += 1 + (size_t)it->second;
  }
  return true;
}

bool open(const std::string& path, File& f, std::string* why) {
  auto fail = [&](const char* w) { if (why) *why = w; return false; };
  if (!read_file(path, f.bytes)) return fail("cannot be read");
  const auto& b = f.bytes;
  static const uint8_t head[11] = {'{', 'U', 3, 'r', 'a', 'w', '[', '$', 'U', '#', 'l'};
  if (b.size() < 20 || std::memcmp(b.data(), head, 11) != 0) return fail("not a Slippi replay");
  f.raw = 15;
  f.raw_len = be32(&b[11]);
  f.closed = f.raw_len != 0;
  if (!f.closed || f.raw + f.raw_len > b.size()) f.raw_len = b.size() - f.raw;   // never closed: the rest
  if (!event_table(f, why)) return false;
  if (f.closed) {
    const size_t m = f.raw + f.raw_len;
    static const uint8_t key[10] = {'U', 8, 'm', 'e', 't', 'a', 'd', 'a', 't', 'a'};
    if (m + 11 <= b.size() && std::memcmp(&b[m], key, 10) == 0 && b[m + 10] == '{') f.meta = m + 10;
  }
  return true;
}

// Calls fn(command, payload pointer, payload size including the command byte) for each event.
template <typename Fn> void events(const File& f, Fn fn) {
  const uint8_t* r = &f.bytes[f.raw];
  size_t pos = f.first_event;
  while (pos < f.raw_len) {
    const uint8_t cmd = r[pos];
    auto it = f.sizes.find(cmd);
    if (it == f.sizes.end() || pos + 1 + it->second > f.raw_len) break;
    if (!fn(cmd, r + pos, (size_t)it->second + 1, pos)) break;
    pos += 1 + it->second;
  }
}

// ---- UBJSON (the metadata): a small reader into nlohmann::json --------------------------------
bool ub_value(const std::vector<uint8_t>& b, size_t& at, uint8_t type, json& out, int depth);
bool ub_length(const std::vector<uint8_t>& b, size_t& at, int64_t& n) {
  if (at >= b.size()) return false;
  json v;
  if (!ub_value(b, at, b[at++], v, 0) || !v.is_number_integer()) return false;
  n = v.get<int64_t>();
  return n >= 0;
}
bool ub_value(const std::vector<uint8_t>& b, size_t& at, uint8_t type, json& out, int depth) {
  if (depth > 32) return false;
  auto need = [&](size_t n) { return at + n <= b.size(); };
  switch (type) {
    case 'Z': out = nullptr; return true;
    case 'T': out = true; return true;
    case 'F': out = false; return true;
    case 'i': if (!need(1)) return false; out = (int8_t)b[at]; at += 1; return true;
    case 'U': if (!need(1)) return false; out = b[at]; at += 1; return true;
    case 'I': if (!need(2)) return false; out = (int16_t)be16(&b[at]); at += 2; return true;
    case 'l': if (!need(4)) return false; out = (int32_t)be32(&b[at]); at += 4; return true;
    case 'L': if (!need(8)) return false; out = (int64_t)((uint64_t)be32(&b[at]) << 32 | be32(&b[at + 4])); at += 8; return true;
    case 'd': if (!need(4)) return false; out = bef(&b[at]); at += 4; return true;
    case 'D': {
      if (!need(8)) return false;
      uint64_t u = (uint64_t)be32(&b[at]) << 32 | be32(&b[at + 4]);
      double d; std::memcpy(&d, &u, 8); out = d; at += 8; return true;
    }
    case 'S': case 'H': {
      int64_t n; if (!ub_length(b, at, n) || !need((size_t)n)) return false;
      out = std::string((const char*)&b[at], (size_t)n); at += (size_t)n; return true;
    }
    case '[': {
      out = json::array();
      while (at < b.size() && b[at] != ']') { json v; const uint8_t t = b[at++]; if (!ub_value(b, at, t, v, depth + 1)) return false; out.push_back(v); }
      if (at >= b.size()) return false;
      ++at;
      return true;
    }
    case '{': {
      out = json::object();
      while (at < b.size() && b[at] != '}') {
        int64_t n; if (!ub_length(b, at, n) || !need((size_t)n)) return false;
        std::string k((const char*)&b[at], (size_t)n); at += (size_t)n;
        if (at >= b.size()) return false;
        json v; const uint8_t t = b[at++];
        if (!ub_value(b, at, t, v, depth + 1)) return false;
        out[k] = v;
      }
      if (at >= b.size()) return false;
      ++at;
      return true;
    }
    default: return false;
  }
}
json metadata(const File& f) {
  if (!f.meta) return json::object();
  size_t at = f.meta + 1;
  json m;
  if (!ub_value(f.bytes, at, '{', m, 0)) return json::object();
  return m;
}

// Shift-JIS names and codes, as far as ASCII and full-width ASCII go ("SANA＃937" -> "SANA#937").
std::string sjis(const uint8_t* p, size_t n) {
  std::string s;
  for (size_t i = 0; i < n && p[i];) {
    const uint8_t c = p[i];
    if (c < 0x80) { s += (char)c; ++i; continue; }
    if (i + 1 >= n) break;
    const uint16_t w = (uint16_t)(c << 8 | p[i + 1]);
    if (w == 0x8194) s += '#';
    else if (w >= 0x824F && w <= 0x8258) s += (char)('0' + (w - 0x824F));
    else if (w >= 0x8260 && w <= 0x8279) s += (char)('A' + (w - 0x8260));
    else if (w >= 0x8281 && w <= 0x829A) s += (char)('a' + (w - 0x8281));
    else if (w == 0x8140) s += ' ';
    else s += '?';
    i += 2;
  }
  return s;
}

void read_start(const uint8_t* p, size_t n, Summary& s) {
  char v[32];
  std::snprintf(v, sizeof v, "%d.%d.%d", p[1], p[2], p[3]);
  s.version = v;
  if (n > 0x14) s.stage = be16(p + 0x13);
  if (n > 0x18) s.timer = (int)be32(p + 0x15);
  if (n > 0x1A2) s.frozen_stadium = p[0x1A2] != 0;
  if (n > 0x0D) {
    for (int k = 0; k < 4; ++k) s.rules[k] = p[5 + k];
    s.teams = p[0x0D] != 0;
  }
  for (int i = 0; i < 4; ++i) {
    PlayerSummary& pl = s.players[i];
    pl.port = i;
    if (n <= (size_t)(0x68 + 0x24 * i)) continue;
    pl.character = p[0x65 + 0x24 * i];
    pl.type = p[0x66 + 0x24 * i];
    pl.start_stocks = pl.end_stocks = p[0x67 + 0x24 * i];
    pl.color = p[0x68 + 0x24 * i];
    if (n > (size_t)(0x6E + 0x24 * i)) pl.team = p[0x6E + 0x24 * i];
    pl.present = pl.type != 3;
    if (n >= (size_t)(0x1A5 + 0x1F * (i + 1))) pl.name = sjis(p + 0x1A5 + 0x1F * i, 0x1F);
    if (n >= (size_t)(0x221 + 0xA * (i + 1))) pl.code = sjis(p + 0x221 + 0xA * i, 0xA);
  }
}

void read_meta(const json& m, Summary& s) {
  if (m.count("startAt") && m["startAt"].is_string()) s.start_at = m["startAt"].get<std::string>();
  if (m.count("lastFrame") && m["lastFrame"].is_number_integer() && s.last_frame == kFirstFrame) s.last_frame = m["lastFrame"].get<int32_t>();
  if (m.count("clipFrames") && m["clipFrames"].is_array())
    for (const json& f : m["clipFrames"]) if (f.is_number_integer()) s.clips.push_back(f.get<int32_t>());
  if (m.count("clipStart") && m["clipStart"].is_number_integer()) s.clip_start = m["clipStart"].get<int32_t>();
  if (m.count("labYou") && m["labYou"].is_number_integer()) {
    s.lab.set = true;
    s.lab.you = m["labYou"].get<int>();
    s.lab.still = m.count("labStill") && m["labStill"].is_number_integer() && m["labStill"].get<int>() != 0;
  }
  if (m.count("phillipPort") && m["phillipPort"].is_number_integer()) s.phillip_port = m["phillipPort"].get<int>();
  if (m.count("phillipPorts") && m["phillipPorts"].is_number_integer()) s.phillip_ports = m["phillipPorts"].get<int>() & 0xF;
  if (!s.phillip_ports && s.phillip_port >= 0 && s.phillip_port < 4) s.phillip_ports = 1 << s.phillip_port;
  if (m.count("phillipModel") && m["phillipModel"].is_string()) s.phillip_model = m["phillipModel"].get<std::string>();
  // Older replays name online players only here.
  if (m.count("players") && m["players"].is_object())
    for (auto it = m["players"].begin(); it != m["players"].end(); ++it) {
      const int i = std::atoi(it.key().c_str());
      if (i < 0 || i > 3 || !it.value().is_object() || !it.value().count("names")) continue;
      const json& names = it.value()["names"];
      if (s.players[i].name.empty() && names.count("netplay") && names["netplay"].is_string()) s.players[i].name = names["netplay"].get<std::string>();
      if (s.players[i].code.empty() && names.count("code") && names["code"].is_string()) s.players[i].code = names["code"].get<std::string>();
    }
}

void decide_winner(Summary& s, const int8_t placements[4], bool have_placements) {
  if (have_placements) {
    int first = -1, count = 0;
    for (int i = 0; i < 4; ++i) if (s.players[i].present && placements[i] == 0) { first = i; ++count; }
    for (int i = 0; i < 4; ++i) s.players[i].placement = placements[i];
    if (count == 1) { s.winner = first; return; }
  }
  if (s.end_method == 7 || !s.finished) return;   // a quit or an unfinished file has no winner without placements
  // Most stocks, then the lowest percent (as the game's results screen for a 1v1).
  int best = -1;
  for (int i = 0; i < 4; ++i) {
    const PlayerSummary& p = s.players[i];
    if (!p.present) continue;
    if (best < 0 || p.end_stocks > s.players[best].end_stocks ||
        (p.end_stocks == s.players[best].end_stocks && p.end_percent < s.players[best].end_percent)) best = i;
  }
  int ties = 0;
  for (int i = 0; i < 4; ++i)
    if (s.players[i].present && best >= 0 && s.players[i].end_stocks == s.players[best].end_stocks &&
        s.players[i].end_percent == s.players[best].end_percent) ++ties;
  s.winner = ties == 1 ? best : -1;
}

bool summarize_file(const File& f, Summary& s) {
  bool started = false, have_placements = false;
  int8_t placements[4] = {-1, -1, -1, -1};
  events(f, [&](uint8_t cmd, const uint8_t* p, size_t n, size_t) {
    switch (cmd) {
      case kGameStart: read_start(p, n, s); started = true; break;
      case kPost: {
        if (n < 0x22) break;
        const int32_t frame = (int32_t)be32(p + 1);
        const int port = p[5];
        if (port > 3 || p[6]) break;   // leaders only
        s.last_frame = std::max(s.last_frame, frame);
        s.players[port].end_stocks = p[0x21];
        s.players[port].end_percent = bef(p + 0x16);
        break;
      }
      case kBookend: if (n >= 5) s.last_frame = std::max(s.last_frame, (int32_t)be32(p + 1)); break;
      case kGameEnd:
        if (n >= 2) s.end_method = p[1];
        if (n >= 3) s.lras = (int8_t)p[2];
        if (n >= 7) { have_placements = true; for (int i = 0; i < 4; ++i) placements[i] = (int8_t)p[3 + i]; }
        break;
      default: break;
    }
    return true;
  });
  if (!started) return false;
  s.finished = f.closed;
  read_meta(metadata(f), s);
  decide_winner(s, placements, have_placements);
  s.ok = true;
  return true;
}

// ---- the index --------------------------------------------------------------------------------------
json to_json(const Summary& s, const std::string& rel) {
  json j = {{"path", rel}, {"size", s.size}, {"mtime", s.mtime}, {"version", s.version}, {"stage", s.stage}, {"last", s.last_frame},
            {"method", s.end_method}, {"lras", s.lras}, {"winner", s.winner}, {"startAt", s.start_at}, {"clips", s.clips},
            {"clipStart", s.clip_start}, {"phillipPort", s.phillip_port}, {"phillipPorts", s.phillip_ports}, {"phillipModel", s.phillip_model},
            {"finished", s.finished}};
  json pl = json::array();
  for (const PlayerSummary& p : s.players)
    pl.push_back({{"present", p.present}, {"char", p.character}, {"color", p.color}, {"type", p.type}, {"name", p.name}, {"code", p.code},
                  {"stocks0", p.start_stocks}, {"stocks", p.end_stocks}, {"percent", p.end_percent}, {"place", p.placement}});
  j["players"] = pl;
  return j;
}
bool from_json(const json& j, Summary& s) {
  try {
    s.size = j.at("size").get<uint64_t>();
    s.mtime = j.at("mtime").get<int64_t>();
    s.version = j.at("version").get<std::string>();
    s.stage = j.at("stage").get<int>();
    s.last_frame = j.at("last").get<int32_t>();
    s.end_method = j.at("method").get<int>();
    s.lras = j.at("lras").get<int>();
    s.winner = j.at("winner").get<int>();
    s.start_at = j.at("startAt").get<std::string>();
    s.clips = j.at("clips").get<std::vector<int32_t>>();
    s.clip_start = j.at("clipStart").get<int>();
    s.phillip_port = j.at("phillipPort").get<int>();
    s.phillip_ports = j.value("phillipPorts", s.phillip_port >= 0 && s.phillip_port < 4 ? 1 << s.phillip_port : 0) & 0xF;   // (an index from before it)
    s.phillip_model = j.at("phillipModel").get<std::string>();
    s.finished = j.at("finished").get<bool>();
    const json& pl = j.at("players");
    for (int i = 0; i < 4 && i < (int)pl.size(); ++i) {
      PlayerSummary& p = s.players[i];
      p.port = i;
      p.present = pl[i].at("present").get<bool>();
      p.character = pl[i].at("char").get<int>();
      p.color = pl[i].at("color").get<int>();
      p.type = pl[i].at("type").get<int>();
      p.name = pl[i].at("name").get<std::string>();
      p.code = pl[i].at("code").get<std::string>();
      p.start_stocks = pl[i].at("stocks0").get<int>();
      p.end_stocks = pl[i].at("stocks").get<int>();
      p.end_percent = pl[i].at("percent").get<float>();
      p.placement = pl[i].at("place").get<int>();
    }
    s.ok = true;
    return true;
  } catch (const json::exception&) {
    return false;
  }
}

int64_t file_mtime(const fs::path& p) {
  std::error_code ec;
  const auto t = fs::last_write_time(p, ec);
  return ec ? 0 : (int64_t)std::chrono::duration_cast<std::chrono::seconds>(t.time_since_epoch()).count();
}

// ---- statistics ----------------------------------------------------------------------------------
struct Pre { bool have = false; uint16_t buttons = 0; float jx = 0, jy = 0, cx = 0, cy = 0, lt = 0, rt = 0; };
struct Post {
  bool have = false;
  uint16_t action = 0;
  float x = 0, y = 0, percent = 0;
  uint8_t stocks = 0, last_attack = 0, last_hit_by = 6, airborne = 0, lcancel = 0;
  int8_t stun = -1;   // in hitstun; -1: the replay is from before Slippi 2.0
};

bool damaged(int a) { return a >= 0x4B && a <= 0x5B; }
bool grabbed(int a) { return a >= 0xDF && a <= 0xE8; }
bool command_grabbed(int a) { return ((a >= 0x10A && a <= 0x130) || (a >= 0x147 && a <= 0x152)) && a != 0x125; }
bool in_control(int a) { return (a >= 0x0E && a <= 0x18) || (a >= 0x27 && a <= 0x29) || (a >= 0x2C && a <= 0x40) || a == 0xD4; }
bool dead(int a) { return a <= 0x0A; }

int region(float x, float y) {
  constexpr float t = 0.2875f;
  if (x >= t && y >= t) return 1;
  if (x >= t && y <= -t) return 2;
  if (x <= -t && y <= -t) return 3;
  if (x <= -t && y >= t) return 4;
  if (y >= t) return 5;
  if (x >= t) return 6;
  if (y <= -t) return 7;
  if (x <= -t) return 8;
  return 0;
}
int bits(uint32_t v) { int n = 0; while (v) { v &= v - 1; ++n; } return n; }

// UBJSON writing (the clip's metadata).
void ub_key(std::vector<uint8_t>& m, const std::string& k) { m.push_back('U'); m.push_back((uint8_t)k.size()); m.insert(m.end(), k.begin(), k.end()); }
void ub_i32(std::vector<uint8_t>& m, int32_t v) { m.push_back('l'); for (int s = 24; s >= 0; s -= 8) m.push_back((uint8_t)((uint32_t)v >> s)); }
void ub_str(std::vector<uint8_t>& m, const std::string& v) { m.push_back('S'); m.push_back('U'); m.push_back((uint8_t)std::min<size_t>(v.size(), 255)); m.insert(m.end(), v.begin(), v.begin() + std::min<size_t>(v.size(), 255)); }

}  // namespace

bool summarize(const std::string& path, Summary& out, std::string* why) {
  File f;
  out = Summary{};
  out.path = path;
  if (!open(path, f, why)) return false;
  out.size = f.bytes.size();
  out.mtime = file_mtime(fs::u8path(path));
  if (!summarize_file(f, out)) { if (why) *why = "no game start"; return false; }
  return true;
}

namespace {
struct Found { std::string rel; fs::path path; uint64_t size = 0; int64_t mtime = 0; };

// Every .slp under `root`. The size and time come with the folder's listing (no file is opened).
std::vector<Found> find_replays(const fs::path& root, const std::function<bool()>& stop = {}) {
  std::vector<Found> files;
  std::error_code ec;
  for (fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
    if (stop && stop()) break;
    std::error_code e;
    if (!it->is_regular_file(e)) continue;
    std::string ext = it->path().extension().u8string();
    for (char& c : ext) c = (char)std::tolower((unsigned char)c);
    if (ext != ".slp") continue;
    Found f;
    f.path = it->path();
    f.rel = f.path.lexically_relative(root).generic_u8string();
    f.size = (uint64_t)it->file_size(e);
    if (e) f.size = 0;
    const auto t = it->last_write_time(e);   // file_mtime's, from the listing
    f.mtime = e ? 0 : (int64_t)std::chrono::duration_cast<std::chrono::seconds>(t.time_since_epoch()).count();
    files.push_back(std::move(f));
  }
  return files;
}

std::map<std::string, Summary> read_index(const fs::path& path) {
  std::map<std::string, Summary> known;
  std::ifstream in(path, std::ios::binary);
  if (!in) return known;
  const json j = json::parse(in, nullptr, false);
  if (j.is_object() && j.value("version", 0) == 1 && j.count("replays") && j["replays"].is_array())
    for (const json& e : j["replays"]) {
      Summary s;
      if (e.count("path") && e["path"].is_string() && from_json(e, s)) known[e["path"].get<std::string>()] = s;
    }
  return known;
}

void write_index(const fs::path& path, const std::vector<std::pair<std::string, const Summary*>>& replays) {
  json list = json::array();
  for (const auto& [rel, s] : replays) list.push_back(to_json(*s, rel));
  std::error_code ec;
  if (path.has_parent_path()) fs::create_directories(path.parent_path(), ec);
  fs::path tmp = path;
  tmp += ".tmp";
  std::ofstream o(tmp, std::ios::binary);
  o << json({{"version", 1}, {"replays", list}}).dump(-1, ' ', false, json::error_handler_t::replace);
  o.close();
  if (o) fs::rename(tmp, path, ec);
}

bool unchanged(const Summary& s, const Found& f) { return s.size == f.size && s.mtime == f.mtime; }

Summary read_summary(const Found& f) {
  Summary s;
  summarize(f.path.u8string(), s);
  s.path = f.path.u8string();
  s.size = f.size;
  s.mtime = f.mtime;
  return s;
}

void sort_newest(std::vector<Summary>& v) {
  std::sort(v.begin(), v.end(), [](const Summary& a, const Summary& b) {
    if (a.start_at != b.start_at && !a.start_at.empty() && !b.start_at.empty()) return a.start_at > b.start_at;
    return a.mtime != b.mtime ? a.mtime > b.mtime : a.path > b.path;
  });
}

// The same file by whatever way it was reached.
std::string same_file_key(const fs::path& p) {
  std::error_code ec;
  fs::path full = fs::absolute(p, ec).lexically_normal();
  std::string k = (ec ? p : full).generic_u8string();
#ifdef _WIN32
  for (char& c : k) if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
#endif
  return k;
}
}  // namespace

std::vector<Summary> scan(const std::string& folder, void (*progress)(size_t, size_t)) {
  const fs::path root = fs::u8path(folder), index = root / ".replay-index";
  const std::map<std::string, Summary> known = read_index(index);
  const std::vector<Found> files = find_replays(root);
  std::vector<Summary> out;
  bool changed = known.size() != files.size();
  for (const Found& f : files) {
    auto it = known.find(f.rel);
    if (it != known.end() && unchanged(it->second, f)) {
      out.push_back(it->second);
      out.back().path = f.path.u8string();
    } else {
      changed = true;
      out.push_back(read_summary(f));
    }
    if (progress) progress(out.size(), files.size());
  }
  if (changed) {
    std::vector<std::pair<std::string, const Summary*>> list;
    for (size_t i = 0; i < files.size(); ++i) list.emplace_back(files[i].rel, &out[i]);
    write_index(index, list);
  }
  sort_newest(out);
  return out;
}

// ---- several folders, on a thread --------------------------------------------------------------------
Library::~Library() {
  { std::lock_guard<std::mutex> l(mutex_); stop_ = true; }
  wake_.notify_all();
  if (thread_.joinable()) thread_.join();
}

void Library::refresh(const std::vector<Folder>& folders) {
  {
    std::lock_guard<std::mutex> l(mutex_);
    if (!(folders == folders_)) first_ = false;
    folders_ = folders;
    again_ = true;
  }
  if (!thread_.joinable()) thread_ = std::thread([this] { run(); });
  wake_.notify_all();
}

void Library::wait_first(int ms) {
  std::unique_lock<std::mutex> l(mutex_);
  wake_.wait_for(l, std::chrono::milliseconds(ms), [this] { return first_; });
}

std::vector<Summary> Library::list() const { std::lock_guard<std::mutex> l(mutex_); return list_; }
uint64_t Library::generation() const { std::lock_guard<std::mutex> l(mutex_); return generation_; }
bool Library::reading(size_t* done, size_t* total) const {
  std::lock_guard<std::mutex> l(mutex_);
  if (done) *done = done_;
  if (total) *total = total_;
  return done_ < total_ || (!first_ && thread_.joinable());
}

// A pass gives way to a newer refresh only between folders' files: what it read is in the index by then.
bool Library::stopping() const { std::lock_guard<std::mutex> l(mutex_); return stop_ || again_; }

void Library::publish(std::vector<Summary> all, size_t done, size_t total) {
  sort_newest(all);
  {
    std::lock_guard<std::mutex> l(mutex_);
    list_ = std::move(all);
    done_ = done;
    total_ = total;
    first_ = true;
    ++generation_;
  }
  wake_.notify_all();
}

void Library::run() {
  if (on_thread_) on_thread_();
  for (;;) {
    std::vector<Folder> folders;
    {
      std::unique_lock<std::mutex> l(mutex_);
      wake_.wait(l, [this] { return stop_ || again_; });
      if (stop_) return;
      again_ = false;
      folders = folders_;
    }
    try {
      pass(folders);
    } catch (const std::exception&) {   // a name the system can't take, a drive pulled out: what there is stays
      { std::lock_guard<std::mutex> l(mutex_); first_ = true; total_ = done_; ++generation_; }
      wake_.notify_all();
    }
  }
}

void Library::pass(const std::vector<Folder>& folders) {
  struct Part { fs::path index; std::vector<Found> files; std::vector<Summary> summaries; std::vector<char> have; bool changed = false, there = false; };
  std::vector<Part> parts;
  std::set<std::string> seen;
  size_t total = 0;
  for (const Folder& folder : folders) {
    Part part;
    std::error_code ec;
    const fs::path root = fs::u8path(folder.path);
    part.index = folder.index.empty() ? root / ".replay-index" : fs::u8path(folder.index);
    part.there = !folder.path.empty() && fs::is_directory(root, ec);   // a drive that isn't there keeps its index
    if (part.there) {
      const std::map<std::string, Summary> known = read_index(part.index);
      for (Found& f : find_replays(root, [this] { return stopping(); })) {
        if (!seen.insert(same_file_key(f.path)).second) continue;
        auto it = known.find(f.rel);
        const bool have = it != known.end() && unchanged(it->second, f);
        part.summaries.push_back(have ? it->second : Summary{});
        part.summaries.back().path = f.path.u8string();
        part.have.push_back(have);
        total += !have;
        part.files.push_back(std::move(f));
      }
      part.changed = known.size() != part.files.size();
    }
    if (stopping()) return;   // the listing is not whole: nothing is shown or written from it
    parts.push_back(std::move(part));
  }
  auto gather = [&] {
    std::vector<Summary> all;
    for (const Part& p : parts) for (size_t i = 0; i < p.files.size(); ++i) if (p.have[i]) all.push_back(p.summaries[i]);
    return all;
  };
  auto save = [&](Part& p) {
    if (!p.there || !p.changed) return;
    p.changed = false;
    std::vector<std::pair<std::string, const Summary*>> list;
    for (size_t i = 0; i < p.files.size(); ++i) if (p.have[i]) list.emplace_back(p.files[i].rel, &p.summaries[i]);
    write_index(p.index, list);
  };
  publish(gather(), 0, total);
  // The newest first: they are what the list opens on.
  std::vector<std::pair<size_t, size_t>> todo;
  for (size_t p = 0; p < parts.size(); ++p) for (size_t i = 0; i < parts[p].files.size(); ++i) if (!parts[p].have[i]) todo.emplace_back(p, i);
  std::sort(todo.begin(), todo.end(), [&](const auto& a, const auto& b) { return parts[a.first].files[a.second].mtime > parts[b.first].files[b.second].mtime; });
  auto shown = std::chrono::steady_clock::now() - std::chrono::milliseconds(850);   // the first few soon, then once a second
  size_t done = 0;
  for (const auto& [p, i] : todo) {
    if (stopping()) break;
    Part& part = parts[p];
    part.summaries[i] = read_summary(part.files[i]);
    part.have[i] = 1;
    part.changed = true;
    ++done;
    if (const auto now = std::chrono::steady_clock::now(); now - shown > std::chrono::seconds(1)) { publish(gather(), done, total); shown = std::chrono::steady_clock::now(); }
  }
  for (Part& p : parts) save(p);
  if (!todo.empty()) publish(gather(), done, done);
}

std::vector<std::string> slippi_folders(const std::string& launcher_settings, const std::string& documents) {
  std::vector<std::string> out;
  std::string root = documents.empty() ? std::string() : (fs::u8path(documents) / "Slippi").u8string();
  const json j = json::parse(launcher_settings, nullptr, false);
  auto s = j.is_object() ? j.find("settings") : j.end();
  if (j.is_object() && s != j.end() && s->is_object()) {
    if (auto r = s->find("rootSlpPath"); r != s->end() && r->is_string() && !r->get<std::string>().empty()) root = r->get<std::string>();
    if (!root.empty()) out.push_back(root);
    if (auto e = s->find("extraSlpPaths"); e != s->end() && e->is_array())
      for (const json& x : *e) if (x.is_string() && !x.get<std::string>().empty()) out.push_back(x.get<std::string>());
    return out;
  }
  if (!root.empty()) out.push_back(root);
  return out;
}

namespace {
// Room for `frame` in the frames' vectors: within `last` (a file's last frame), or grown to it when `last` is -1
// (a live stream: frames come as they are played).
bool grow(Frames& out, int32_t frame, int32_t last) {
  if (frame < kFirstFrame || (last != -1 && frame > last)) return false;
  const size_t need = (size_t)(frame - kFirstFrame) + 1;
  if (out.items.size() < need) {
    const size_t to = std::max(need, out.items.size() + 600);   // a few seconds at a time
    for (auto& port : out.fighters) for (auto& v : port) v.resize(to, FighterFrame{});
    out.items.resize(to);
    out.seeds.resize(to, 0);
  }
  if (frame > out.last) out.last = frame;
  return true;
}
// One event into the frames (load_frames, LiveFrames).
bool frame_event(Frames& out, uint8_t cmd, const uint8_t* p, size_t n, int32_t last) {
    if (cmd == kGameStart && n >= 0x141) {
      out.start_seed = be32(p + 0x13D);
      out.has_seeds = true;
      out.items_on = (int8_t)p[5 + 0x0B] >= 0;
      return true;
    }
    // A block of the match's code list (0x3D, sent 512 bytes at a time in 0x10): codes start on 8 bytes.
    if (cmd == 0x10 && n >= 517 && p[515] == 0x3D) {
      for (size_t k = 0; k + 8 <= std::min<size_t>(512, be16(p + 513)); k += 8)
        if ((be32(p + 1 + k) & 0xFEFFFFFFu) == 0xC21D24FCu) out.stadium_box = true;
      return true;
    }
    if (cmd == kFrameStart && n >= 9) {
      const int32_t frame = (int32_t)be32(p + 1);
      if (grow(out, frame, last)) {
        out.seeds[(size_t)(frame - kFirstFrame)] = be32(p + 5);
        out.items[(size_t)(frame - kFirstFrame)].clear();   // played again after a rollback: its items come again
        while (!out.fod_platforms.empty() && out.fod_platforms.back().frame >= frame) out.fod_platforms.pop_back();
      }
      return true;
    }
    if (cmd == kFodPlatform && n >= 0x0A) {
      FodPlatform fp;
      fp.frame = (int32_t)be32(p + 1);
      fp.platform = p[5];
      fp.height = bef(p + 6);
      out.fod_platforms.push_back(fp);
      return true;
    }
    if ((cmd == kWind && n >= 6) || (cmd == kGround && n >= 9)) {
      StageEvent e;
      e.frame = (int32_t)be32(p + 1);
      e.what = cmd == kWind ? p[5] : (uint8_t)be16(p + 5);
      e.kind = cmd == kWind ? 0 : (uint8_t)be16(p + 7);
      auto& list = cmd == kWind ? out.wind : out.grounds;
      while (!list.empty() && list.back().frame >= e.frame) list.pop_back();   // a frame played again (a rollback)
      list.push_back(e);
      ++out.stage_changes;
      return true;
    }
    if (cmd == kItem && n >= 0x26) {
      const int32_t frame = (int32_t)be32(p + 1);
      if (!grow(out, frame, last)) return true;
      ItemFrame it;
      it.kind = be16(p + 5);
      it.state = p[7];
      it.facing = bef(p + 8) < 0 ? -1.0f : 1.0f;
      it.vx = bef(p + 0x0C); it.vy = bef(p + 0x10);
      it.x = bef(p + 0x14); it.y = bef(p + 0x18);
      it.timer = bef(p + 0x1E);
      it.spawn = be32(p + 0x22);
      for (int k = 0; k < 4; ++k) it.misc[k] = p[0x26 + k];
      if (n > 0x2A) it.owner = (int8_t)p[0x2A];
      out.items[(size_t)(frame - kFirstFrame)].push_back(it);
      return true;
    }
    if (cmd == kPre && n >= 0x2D) {
      const int32_t frame = (int32_t)be32(p + 1);
      const int port = p[5], follower = p[6] ? 1 : 0;
      if (port > 3 || !grow(out, frame, last)) return true;
      FighterFrame& pre = out.fighters[port][follower][(size_t)(frame - kFirstFrame)];
      pre.trigger = bef(p + 0x29);
      if (n > 0x32) pre.lr = (be16(p + 0x31) & 0x60) != 0 || pre.trigger >= 1.0f;
      if (n > 0x30) pre.a = (be32(p + 0x2D) & 0x100) != 0;
      pre.stick_x = bef(p + 0x19);
      pre.stick_y = bef(p + 0x1D);
      return true;
    }
    if (cmd != kPost || n < 0x22) return true;
    const int32_t frame = (int32_t)be32(p + 1);
    const int port = p[5], follower = p[6] ? 1 : 0;
    if (port > 3 || !grow(out, frame, last)) return true;
    FighterFrame& d = out.fighters[port][follower][(size_t)(frame - kFirstFrame)];
    d.have = true;
    d.character = p[7];
    d.action = be16(p + 8);
    d.x = bef(p + 0x0A); d.y = bef(p + 0x0E);
    d.facing = bef(p + 0x12) < 0 ? -1.0f : 1.0f;
    d.percent = bef(p + 0x16);
    d.shield = bef(p + 0x1A);
    d.stocks = p[0x21];
    d.last_hit_by = p[0x20];
    if (n >= 0x26) d.action_frame = bef(p + 0x22);
    if (n >= 0x2F) d.hitstun = bef(p + 0x2B);
    if (n > 0x2F) d.airborne = p[0x2F] != 0;
    if (n > 0x32) d.jumps = p[0x32];
    if (n > 0x31) d.ground = be16(p + 0x30);
    if (n > 0x34) d.hurtbox = p[0x34];
    if (n >= 0x39) d.air_vx = bef(p + 0x35);
    if (n >= 0x45) { d.air_vy = bef(p + 0x39); d.kb_vx = bef(p + 0x3D); d.kb_vy = bef(p + 0x41); }
    if (n >= 0x49) d.ground_vx = bef(p + 0x45);
    if (n >= 0x4D) d.hitlag = bef(p + 0x49);
    if (n >= 0x51) d.anim = (int)(int32_t)be32(p + 0x4D);
    return true;
}
}  // namespace

bool load_frames(const std::string& path, Frames& out, std::string* why) {
  out = Frames{};
  File f;
  if (!open(path, f, why)) return false;
  Summary s;
  s.path = path;
  if (!summarize_file(f, s)) { if (why) *why = "no game start"; return false; }
  out.stage = s.stage;
  out.timer = s.timer;
  out.frozen_stadium = s.frozen_stadium;
  for (int k = 0; k < 4; ++k) out.rules[k] = s.rules[k];
  out.teams = s.teams;
  out.last = s.last_frame;
  const int32_t frames = s.last_frame - kFirstFrame + 1;
  if (frames <= 1) { if (why) *why = "no frames"; return false; }
  for (auto& port : out.fighters) for (auto& v : port) v.assign((size_t)frames, FighterFrame{});
  out.items.assign((size_t)frames, {});
  out.seeds.assign((size_t)frames, 0);
  const int32_t last = s.last_frame;
  events(f, [&](uint8_t cmd, const uint8_t* p, size_t n, size_t) { return frame_event(out, cmd, p, n, last); });
  out.ok = true;
  return true;
}

struct LiveFile : File {};
// ---- a live stream (lobby_watch.h: the caster's payload sizes event, then its events as they come) ----
void LiveFrames::append(const uint8_t* bytes, size_t size) {
  static const uint8_t head[15] = {'{', 'U', 3, 'r', 'a', 'w', '[', '$', 'U', '#', 'l', 0, 0, 0, 0};
  if (!file_) {
    file_ = std::make_shared<LiveFile>();
    file_->bytes.assign(head, head + sizeof head);
  }
  File& f = *file_;
  f.bytes.insert(f.bytes.end(), bytes, bytes + size);
  f.raw = sizeof head;
  f.raw_len = f.bytes.size() - f.raw;
  const uint8_t* r = &f.bytes[f.raw];
  if (f.sizes.empty()) {   // the payload sizes event, once it is all in
    if (f.raw_len < 2 || r[0] != kPayloads || 1 + (size_t)r[1] > f.raw_len) return;
    const uint32_t n = r[1];
    for (uint32_t i = 2; i + 2 < n + 1; i += 3) f.sizes[r[i]] = be16(r + i + 1);
    f.first_event = 1 + n;
    pos_ = f.first_event;
  }
  while (pos_ < f.raw_len) {
    const uint8_t cmd = r[pos_];
    auto it = f.sizes.find(cmd);
    if (it == f.sizes.end()) { pos_ = f.raw_len; broken_ = true; return; }   // not this stream's: stop reading it
    const size_t n = (size_t)it->second + 1;
    if (pos_ + n > f.raw_len) return;   // the rest of the event is still to come
    if (cmd == kGameStart && !summary_.ok) {
      summarize_file(f, summary_);   // the game start is in: the match's stage, characters, rules
      summary_.ok = true;
      out_->stage = summary_.stage;
      out_->timer = summary_.timer;
      out_->frozen_stadium = summary_.frozen_stadium;
      out_->stadium_box = true;   // our own online matches always run with it
      for (int k = 0; k < 4; ++k) out_->rules[k] = summary_.rules[k];
      out_->teams = summary_.teams;
      out_->last = kFirstFrame - 1;
      out_->ok = true;
    }
    if (cmd == kBookend && n >= 9) finalized_ = std::max(finalized_, (int32_t)be32(r + pos_ + 5));
    if (cmd == kGameEnd) {
      ended_ = true;
      Summary all;   // the whole game is in: who won
      if (summarize_file(f, all)) {
        summary_.winner = all.winner;
        summary_.end_method = all.end_method;
        summary_.lras = all.lras;
        for (int k = 0; k < 4; ++k) summary_.players[k].placement = all.players[k].placement;
      }
    }
    frame_event(*out_, cmd, r + pos_, n, -1);
    pos_ += n;
  }
}

static bool stats_of(const File& f, Stats& out, std::string* why);

bool compute_stats(const std::string& path, Stats& out, std::string* why) {
  out = Stats{};
  File f;
  if (!open(path, f, why)) return false;
  out.summary.path = path;
  return stats_of(f, out, why);
}

bool compute_stats(const std::vector<uint8_t>& stream, Stats& out, std::string* why) {
  out = Stats{};
  File f;
  f.bytes = stream;
  f.raw_len = f.bytes.size();
  f.closed = true;
  return event_table(f, why) && stats_of(f, out, why);
}

static bool stats_of(const File& f, Stats& out, std::string* why) {
  Summary& s = out.summary;
  s.size = f.bytes.size();
  if (!summarize_file(f, s)) { if (why) *why = "no game start"; return false; }
  const int32_t frames = s.last_frame - kFirstFrame + 1;
  if (frames <= 1) { if (why) *why = "no frames"; return false; }
  std::vector<std::array<Pre, 4>> pre((size_t)frames);
  std::vector<std::array<Post, 4>> post((size_t)frames);
  events(f, [&](uint8_t cmd, const uint8_t* p, size_t n, size_t) {
    if ((cmd != kPre && cmd != kPost) || n < 8) return true;
    const int32_t frame = (int32_t)be32(p + 1);
    const int port = p[5];
    if (port > 3 || p[6] || frame < kFirstFrame || frame > s.last_frame) return true;
    const size_t i = (size_t)(frame - kFirstFrame);
    if (cmd == kPre && n >= 0x3B) {
      Pre& d = pre[i][port];
      d.have = true;
      d.jx = bef(p + 0x19); d.jy = bef(p + 0x1D); d.cx = bef(p + 0x21); d.cy = bef(p + 0x25);
      d.buttons = be16(p + 0x31);
      d.lt = bef(p + 0x33); d.rt = bef(p + 0x37);
    } else if (cmd == kPost && n >= 0x22) {
      Post& d = post[i][port];
      d.have = true;
      d.action = be16(p + 8);
      d.x = bef(p + 0x0A); d.y = bef(p + 0x0E);
      d.percent = bef(p + 0x16);
      d.last_attack = p[0x1E];
      d.last_hit_by = p[0x20];
      d.stocks = p[0x21];
      if (n > 0x29) d.stun = p[0x29] >> 1 & 1;   // state flags 4
      if (n > 0x2F) d.airborne = p[0x2F];
      if (n > 0x33) d.lcancel = p[0x33];
    }
    return true;
  });
  std::vector<int> ports;
  for (int i = 0; i < 4; ++i) if (s.players[i].present) ports.push_back(i);
  auto other = [&](int me) { for (int p : ports) if (p != me) return p; return -1; };
  PlayerStats ps[4];
  for (int i = 0; i < 4; ++i) ps[i].port = i;

  // Per port: the graph, stocks lost, actions, inputs, L-cancels.
  constexpr int32_t kFirstPlayable = -39;
  for (int port : ports) {
    PlayerStats& st = ps[port];
    out.percent[port].assign((size_t)frames, 0.f);
    out.stocks[port].assign((size_t)frames, 0);
    int last3[3] = {-1, -1, -1};
    bool airdodge_from_jumpsquat = false;
    int prev_action = -1;
    int32_t jumpsquat_end = -1000;   // the last frame spent in jumpsquat (KneeBend)
    for (int32_t i = 0; i < frames; ++i) {
      const Post& d = post[(size_t)i][port];
      const Post* before = i ? &post[(size_t)i - 1][port] : nullptr;
      out.percent[port][(size_t)i] = d.have ? d.percent : (i ? out.percent[port][(size_t)i - 1] : 0.f);
      out.stocks[port][(size_t)i] = d.have ? d.stocks : (i ? out.stocks[port][(size_t)i - 1] : 0);
      if (!d.have) continue;
      st.peak_percent = std::max(st.peak_percent, d.percent);
      if (before && before->have && d.stocks < before->stocks) {
        ++st.deaths;
        out.deaths[port].push_back(kFirstFrame + i);
      }
      if (d.lcancel == 1) ++st.l_cancels;
      else if (d.lcancel == 2) ++st.l_cancel_misses;
      const int a = d.action;
      if (a == 0x18) jumpsquat_end = i;
      if (a != prev_action) {
        switch (a) {
          case 0xE9: case 0xEA: ++st.rolls; break;
          case 0xEB: ++st.spot_dodges; break;
          case 0xEC: ++st.air_dodges; airdodge_from_jumpsquat = i - jumpsquat_end <= 4; break;   // out of jumpsquat (a jump frame or two between)
          case 0xFC: ++st.ledge_grabs; break;
          case 0x2B:
            if (prev_action == 0xEC) {
              --st.air_dodges;   // that air dodge was a wavedash or a waveland
              if (airdodge_from_jumpsquat) ++st.wavedashes; else ++st.wavelands;
            }
            break;
          default: break;
        }
        last3[0] = last3[1]; last3[1] = last3[2]; last3[2] = a;
        if (last3[0] == 0x14 && last3[1] == 0x12 && last3[2] == 0x14) ++st.dash_dances;
        prev_action = a;
      }
    }
    // Inputs: button presses, analog trigger presses, and stick moves into another region.
    int jr = 0, cr = 0;
    bool lt = false, rt = false;
    uint16_t buttons = 0;
    int32_t playable = 0;
    for (int32_t i = kFirstPlayable - kFirstFrame; i < frames; ++i) {
      const Pre& d = pre[(size_t)i][port];
      if (!d.have) continue;
      ++playable;
      const uint16_t now = d.buttons & 0x1F7F;
      const int pressed = bits((uint16_t)(now & ~buttons) & 0x1F70);   // A B X Y Z L R Start (not the D-pad)
      buttons = now;
      st.digital_inputs += pressed;
      st.inputs += pressed;
      const int j = region(d.jx, d.jy), c = region(d.cx, d.cy);
      if (j != jr && j != 0) ++st.inputs;
      if (c != cr && c != 0) ++st.inputs;
      jr = j; cr = c;
      const bool lnow = d.lt >= 0.3f, rnow = d.rt >= 0.3f;
      if (lnow && !lt) ++st.inputs;
      if (rnow && !rt) ++st.inputs;
      lt = lnow; rt = rnow;
    }
    const double minutes = playable / 3600.0;
    if (minutes > 0) { st.inputs_per_minute = st.inputs / minutes; st.digital_per_minute = st.digital_inputs / minutes; }
  }

  // Damage, kills and conversions, per defender.
  // With two players whatever happens to one is the other's doing, as in Slippi's stats. With more it is the last
  // hitter's, never a teammate's; an opening then begins with its first damage, when who did it is known.
  constexpr int kReset = 45;
  const bool two = ports.size() == 2;
  for (int d : ports) {
    Conversion cur;
    bool active = false;
    int reset = 0;
    int hitter = -1;   // who last hit this stock (the game clears it as the fighter dies)
    for (int32_t i = 1; i < frames; ++i) {
      const Post& now = post[(size_t)i][d];
      const Post& prev = post[(size_t)i - 1][d];
      if (!now.have || !prev.have) continue;
      int by = now.last_hit_by <= 3 && now.last_hit_by != d && s.players[now.last_hit_by].present ? now.last_hit_by : two ? other(d) : -1;
      if (!two && by >= 0 && s.teams && s.players[by].team == s.players[d].team) by = -1;
      const float taken = now.percent - prev.percent;
      const bool lost = now.stocks < prev.stocks;
      if (taken > 0 && by >= 0) { ps[by].damage_done += taken; ps[d].damage_taken += taken; }
      if (prev.last_hit_by <= 3 && prev.last_hit_by != d) hitter = prev.last_hit_by;
      if (lost) {
        // A stock lost with nobody's hit on it is a self-destruct. In a 1v1 every stock the other
        // player loses counts as a kill, as in Slippi's stats.
        if (hitter < 0) ++ps[d].self_destructs;
        if (two) ++ps[other(d)].kills;
        else if (hitter >= 0 && !(s.teams && s.players[hitter].team == s.players[d].team)) ++ps[hitter].kills;
        hitter = -1;
      }
      const int a = now.action;
      const bool hurt = damaged(a) || grabbed(a) || command_grabbed(a);
      if (hurt && !active && by >= 0 && (two || taken > 0)) {
        active = true;
        cur = Conversion{};
        cur.attacker = by;
        cur.defender = d;
        cur.start = kFirstFrame + i;
        cur.start_percent = prev.percent;
        reset = 0;
      }
      if (!active) continue;
      if (taken > 0) {
        const Post& att = post[(size_t)i][cur.attacker];
        cur.moves.push_back({kFirstFrame + i, att.last_attack, taken});
      }
      cur.end_percent = now.percent;
      if (hurt) reset = 0;
      else if (reset > 0 || in_control(a)) ++reset;
      if (lost || reset > kReset || i == frames - 1) {
        cur.killed = lost;
        cur.end = kFirstFrame + i;
        if (lost) cur.end_percent = prev.percent;
        out.conversions.push_back(cur);
        active = false;
      }
    }
  }
  // The combos, for the timeline.
  std::vector<ComboFrame> seen[4];
  for (int p : ports) {
    seen[p].resize((size_t)frames);
    for (int32_t i = 0; i < frames; ++i) {
      const Post& d = post[(size_t)i][p];
      seen[p][(size_t)i] = {d.have, d.action, d.percent, d.stocks, d.last_attack, d.last_hit_by, d.stun};
    }
  }
  out.combos = find_combos(seen, ports, kFirstFrame, [&](int a, int b) { return s.teams && s.players[a].team == s.players[b].team; });
  // How each conversion began: the other side's conversion still running at its start makes it a
  // counter hit (a trade when both began on the same frame); otherwise it won neutral.
  std::sort(out.conversions.begin(), out.conversions.end(), [](const Conversion& a, const Conversion& b) {
    return a.start != b.start ? a.start < b.start : a.attacker < b.attacker;
  });
  for (Conversion& c : out.conversions) {
    c.opening = Conversion::NeutralWin;
    for (const Conversion& o : out.conversions) {
      if (&o == &c || o.attacker != c.defender || o.defender != c.attacker) continue;
      if (o.start == c.start) { c.opening = Conversion::Trade; break; }
      if (o.start < c.start && o.end > c.start) c.opening = Conversion::CounterHit;
    }
  }
  for (const Conversion& c : out.conversions) {
    PlayerStats& st = ps[c.attacker];
    ++st.openings;
    if (c.moves.size() > 1) ++st.successful;
    if (c.opening == Conversion::NeutralWin) ++st.neutral_wins;
    else if (c.opening == Conversion::CounterHit) ++st.counter_hits;
    else if (c.opening == Conversion::Trade) {
      ++st.trades;
      // A trade is good for whoever did more damage in it.
      float theirs = 0;
      for (const Conversion& o : out.conversions)
        if (o.start == c.start && o.attacker == c.defender && o.defender == c.attacker) theirs = o.end_percent - o.start_percent;
      if (c.end_percent - c.start_percent > theirs) ++st.beneficial_trades;
    }
  }
  for (int p : ports) out.players.push_back(ps[p]);
  out.ok = true;
  return true;
}

bool write_clip(const std::string& source, int32_t start, int32_t end, const std::string& dest, std::string* why,
                const LabMark* lab) {
  File f;
  if (!open(source, f, why)) return false;
  Summary s;
  summarize_file(f, s);
  end = std::min(end, s.last_frame);
  start = std::clamp(start, kFirstFrame, end);
  if (end <= kFirstFrame) { if (why) *why = "nothing to keep"; return false; }
  // The events up to the end frame's own (rollbacks rewrite frames: a later frame's event stops it).
  const uint8_t* r = &f.bytes[f.raw];
  size_t stop = f.first_event;
  events(f, [&](uint8_t cmd, const uint8_t* p, size_t n, size_t pos) {
    if ((cmd == kFrameStart || cmd == kPre || cmd == kPost || cmd == kItem || cmd == kBookend) && n >= 5 && (int32_t)be32(p + 1) > end) return false;
    if (cmd == kGameEnd) return false;
    stop = pos + n;
    return true;
  });
  std::vector<uint8_t> raw(r, r + stop);
  // A game end of the file's own size: unresolved, nobody quit, no placements.
  auto it = f.sizes.find(kGameEnd);
  if (it != f.sizes.end()) {
    std::vector<uint8_t> e((size_t)it->second + 1, 0);
    e[0] = kGameEnd;
    if (e.size() > 2) e[2] = 0xFF;
    for (size_t k = 3; k < e.size() && k < 7; ++k) e[k] = 0xFF;
    raw.insert(raw.end(), e.begin(), e.end());
  }
  std::vector<uint8_t> out = {'{', 'U', 3, 'r', 'a', 'w', '[', '$', 'U', '#', 'l'};
  for (int sh = 24; sh >= 0; sh -= 8) out.push_back((uint8_t)(raw.size() >> sh));
  out.insert(out.end(), raw.begin(), raw.end());
  std::vector<uint8_t> m = {'U', 8, 'm', 'e', 't', 'a', 'd', 'a', 't', 'a', '{'};
  if (!s.start_at.empty()) { ub_key(m, "startAt"); ub_str(m, s.start_at); }
  ub_key(m, "lastFrame"); ub_i32(m, end);
  ub_key(m, "playedOn"); ub_str(m, "dolphin");
  ub_key(m, "clipStart"); ub_i32(m, start);
  if (lab && lab->set) { ub_key(m, "labYou"); ub_i32(m, lab->you); ub_key(m, "labStill"); ub_i32(m, lab->still ? 1 : 0); }
  std::vector<int32_t> kept;
  for (int32_t c : s.clips) if (c >= start && c <= end) kept.push_back(c);
  if (!kept.empty()) { ub_key(m, "clipFrames"); m.push_back('['); for (int32_t c : kept) ub_i32(m, c); m.push_back(']'); }
  if (s.phillip_port >= 0) {
    ub_key(m, "phillipPort"); ub_i32(m, s.phillip_port);
    ub_key(m, "phillipPorts"); ub_i32(m, s.phillip_ports);
    ub_key(m, "phillipModel"); ub_str(m, s.phillip_model);
  }
  m.push_back('}');
  out.insert(out.end(), m.begin(), m.end());
  out.push_back('}');
  std::error_code ec;
  fs::create_directories(fs::u8path(dest).parent_path(), ec);
  const fs::path tmp = fs::u8path(dest + ".tmp");
  {
    std::ofstream o(tmp, std::ios::binary);
    o.write((const char*)out.data(), (std::streamsize)out.size());
    if (!o) { if (why) *why = "cannot write " + dest; return false; }
  }
  fs::rename(tmp, fs::u8path(dest), ec);
  if (ec) { if (why) *why = "cannot write " + dest; return false; }
  return true;
}

std::string clock(int32_t frames) {
  const int s = std::max(0, frames) / 60;
  char b[16];
  std::snprintf(b, sizeof b, "%d:%02d", s / 60, s % 60);
  return b;
}

}  // namespace replay
