// SPDX-License-Identifier: GPL-3.0-or-later
#include "update_files.h"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <set>
#include "../../third_party/nlohmann/json.hpp"
#include "../cosmetics/png_file.h"
#include "sha256.h"

namespace online::update {
namespace fs = std::filesystem;
using nlohmann::json;
namespace {

constexpr uint64_t kLargestFile = 256u << 20;
constexpr size_t kMostFiles = 5000;
constexpr int kTries = 2;   // starts of a new version that never got as far as the launcher, before the old one goes back

fs::path home(const fs::path& program) { return program / "update"; }
fs::path at(const fs::path& base, const std::string& path) { return base / fs::u8path(path); }

std::string lower(std::string s) {
  for (char& c : s) c = (char)std::tolower((unsigned char)c);
  return s;
}

std::string read_text(const fs::path& p) {
  std::ifstream f(p, std::ios::binary);
  return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

// Written whole or not at all: a half-written list must never be believed.
bool write_text(const fs::path& p, const std::string& text) {
  std::error_code ec;
  fs::create_directories(p.parent_path(), ec);
  fs::path part = p;
  part += ".new";
  {
    std::ofstream f(part, std::ios::binary | std::ios::trunc);
    f.write(text.data(), (std::streamsize)text.size());
    f.flush();
    if (!f) return false;
  }
  fs::rename(part, p, ec);
  return !ec;
}

bool move_file(const fs::path& from, const fs::path& to) {
  std::error_code ec;
  fs::create_directories(to.parent_path(), ec);
  fs::rename(from, to, ec);
  return !ec;
}

// A running program's file can't be deleted, only moved: it goes to old\ under a free name and is deleted later.
bool clear_away(const fs::path& program, const fs::path& file) {
  std::error_code ec;
  if (!fs::exists(file, ec)) return true;
  if (fs::remove(file, ec) && !ec) return true;
  for (int i = 0; i < 100; ++i) {
    const fs::path to = home(program) / "old" / ("away." + std::to_string(i));
    if (!fs::exists(to, ec)) return move_file(file, to);
  }
  return false;
}

struct Undo {
  int from = 0, to = 0, starts = 0;
  bool done = false;
  std::vector<std::string> replaced, added;   // removed files are in `replaced`: they have an old copy too
};

fs::path undo_file(const fs::path& program) { return home(program) / "undo.json"; }

bool save(const fs::path& program, const Undo& u) {
  return write_text(undo_file(program), json{{"from", u.from}, {"to", u.to}, {"starts", u.starts}, {"done", u.done},
                                             {"replaced", u.replaced}, {"added", u.added}}.dump(1));
}

bool load(const fs::path& program, Undo& u) {
  const json j = json::parse(read_text(undo_file(program)), nullptr, false);
  if (!j.is_object()) return false;
  try {
    u.from = j.at("from"); u.to = j.at("to"); u.starts = j.at("starts"); u.done = j.at("done");
    u.replaced = j.at("replaced").get<std::vector<std::string>>();
    u.added = j.at("added").get<std::vector<std::string>>();
  } catch (const std::exception&) { return false; }
  for (const auto* list : {&u.replaced, &u.added})
    for (const std::string& p : *list) if (!path_allowed(p)) return false;
  return true;
}

// Puts the old files back. Safe to run again after it was cut short: a file whose old copy is gone is already back.
bool put_back(const fs::path& program, const Undo& u) {
  std::error_code ec;
  bool all = true;
  for (const std::string& p : u.replaced) {
    const fs::path old = at(home(program) / "old", p);
    if (!fs::exists(old, ec)) continue;
    if (!clear_away(program, at(program, p)) || !move_file(old, at(program, p))) all = false;
  }
  for (const std::string& p : u.added) if (!clear_away(program, at(program, p))) all = false;
  if (all) fs::remove(undo_file(program), ec);
  return all;
}

void drop_ready(const fs::path& program) {
  std::error_code ec;
  fs::remove(home(program) / "ready.json", ec);
  fs::remove_all(home(program) / "files", ec);
}

// The release's own list of what it holds, shipped in it (files.json): a file the last release had and the new one
// doesn't is removed. A file no release listed is the player's, and stays.
std::vector<std::string> gone_files(const fs::path& program, const Release& r) {
  std::set<std::string> now;
  for (const File& f : r.files) now.insert(lower(f.path));
  std::vector<std::string> gone;
  const json j = json::parse(read_text(program / "files.json"), nullptr, false);
  if (!j.is_object() || !j.count("files") || !j["files"].is_array()) return gone;
  std::error_code ec;
  for (const json& p : j["files"])
    if (p.is_string() && path_allowed(p) && !now.count(lower(p)) && fs::is_regular_file(at(program, p), ec)) gone.push_back(p);
  return gone;
}

bool put_in(const fs::path& program, int build, const Release& r, const Log& log) {
  std::vector<File> files = changed_files(program, r);
  for (const File& f : files)
    if (sha_of(home(program) / "files" / f.sha) != f.sha) { log("update: " + f.path + " is not whole; it is downloaded again"); return false; }
  // The program itself last: until then a start after a power cut is the old version's, which undoes the rest.
  std::stable_sort(files.begin(), files.end(), [](const File& a, const File& b) {
    auto exe = [](const File& f) { return f.path.size() > 4 && lower(f.path.substr(f.path.size() - 4)) == ".exe"; };
    return !exe(a) && exe(b);
  });
  std::error_code ec;
  fs::remove_all(home(program) / "old", ec);
  Undo u;
  u.from = build; u.to = r.build;
  for (const File& f : files) (fs::exists(at(program, f.path), ec) ? u.replaced : u.added).push_back(f.path);
  const std::vector<std::string> gone = gone_files(program, r);
  u.replaced.insert(u.replaced.end(), gone.begin(), gone.end());
  if (!save(program, u)) { log("update: the program's folder can't be written"); return false; }
  auto swap = [&](const std::string& path, const fs::path* fresh) {
    const fs::path here = at(program, path);
    if (fs::exists(here, ec) && !move_file(here, at(home(program) / "old", path))) return false;
    return !fresh || move_file(*fresh, here);
  };
  std::string failed;
  for (const std::string& p : gone) if (failed.empty() && !swap(p, nullptr)) failed = p;
  for (const File& f : files) {
    if (!failed.empty()) break;
    // Two files with the same contents share one download.
    const bool again = std::count_if(files.begin(), files.end(), [&](const File& o) { return o.sha == f.sha; }) > 1;
    fs::path fresh = home(program) / "files" / f.sha;
    if (again) {
      const fs::path copy = home(program) / "files" / (f.sha + ".copy");
      fs::copy_file(fresh, copy, fs::copy_options::overwrite_existing, ec);
      if (ec) { failed = f.path; break; }
      fresh = copy;
    }
    if (!swap(f.path, &fresh)) failed = f.path;
  }
  u.done = failed.empty();
  if (u.done && !save(program, u)) { u.done = false; failed = "the list of what changed"; }
  if (!u.done) {
    log("update: could not replace " + failed + (put_back(program, u) ? "; everything is as it was" : "; the rest is put back at the next start"));
    return false;
  }
  log("update: build " + std::to_string(build) + " is now build " + std::to_string(r.build) + " (" + std::to_string(files.size()) + " files)");
  return true;
}

}  // namespace

bool path_allowed(const std::string& path) {
  if (path.empty() || path.size() > 200 || path.front() == '/' || path.back() == '/') return false;
  size_t from = 0;
  std::vector<std::string> parts;
  while (from <= path.size()) {
    const size_t to = std::min(path.find('/', from), path.size());
    const std::string part = path.substr(from, to - from);
    if (part.empty() || part.front() == '.' || part.back() == '.' || part.back() == ' ') return false;
    for (unsigned char c : part) if (c < 32 || c > 126 || std::string("\\:*?\"<>|").find((char)c) != std::string::npos) return false;
    parts.push_back(lower(part));
    from = to + 1;
  }
  // The folders a release has; at the top, only its kinds of file. Everything else beside the program is the player's.
  if (parts.size() > 1) {
    const std::string& top = parts[0];
    if (top == "sys" || top == "sysplayback") return parts.back() != "gamesetup_gui.dat" && parts.back() != "slpcss.dat";
    if (top == "deltas") return true;
    if (top == "phillip") return parts.size() == 2 && parts[1] == "falco_d18_mang0_v1.onnx";
    return parts.size() == 3 && top == "shadercache" && parts[1] == "shipped";
  }
  const std::string& name = parts[0];
  if (name == "license" || name == "notice" || name == "files.json" || name == "melee_game.snapexcl" || name == "melee_game.confn") return true;
  const std::string end = name.size() > 4 ? name.substr(name.size() - 4) : "";
  return end == ".exe" || end == ".dll";
}

bool parse_release(const std::string& text, Release& out, std::string* why) {
  out = Release();
  auto no = [&](const std::string& w) { if (why) *why = w; return false; };
  const json j = json::parse(text, nullptr, false);
  if (!j.is_object()) return no("not a list of files");
  try {
    if (j.at("format") != 1) return no("made for a newer updater");
    out.build = j.at("build");
    out.version = j.at("version").get<std::string>();
    out.zip = j.at("zip").get<std::string>();
    if (out.build <= 0 || out.zip.empty() || out.zip.find_first_of("/\\?#%:") != std::string::npos) return no("no build or zip");
    const json& files = j.at("files");
    if (!files.is_array() || files.empty() || files.size() > kMostFiles) return no("no files");
    std::set<std::string> seen;
    bool program = false;
    for (const json& e : files) {
      File f;
      f.path = e.at("path").get<std::string>();
      f.sha = e.at("sha256").get<std::string>();
      f.size = e.at("size"); f.at = e.at("at"); f.packed = e.at("packed");
      f.deflated = e.at("deflated");
      if (!path_allowed(f.path)) return no("a file it may not write: " + f.path);
      if (f.sha.size() != 64 || f.sha.find_first_not_of("0123456789abcdef") != std::string::npos) return no("a broken checksum");
      if (f.size > kLargestFile || f.packed > kLargestFile || (!f.deflated && f.size != f.packed)) return no("a broken size");
      if (!seen.insert(lower(f.path)).second) return no("a file twice: " + f.path);
      program = program || f.path == "melee_port.exe";
      out.files.push_back(std::move(f));
    }
    if (!program) return no("the program is not in it");
  } catch (const std::exception&) { return no("not a list of files"); }
  return true;
}

std::string sha_of(const fs::path& file) {
  std::ifstream f(file, std::ios::binary);
  if (!f) return "";
  Sha256 sum;
  std::vector<char> buf(1 << 18);
  while (f.read(buf.data(), (std::streamsize)buf.size()) || f.gcount()) sum.add(buf.data(), (size_t)f.gcount());
  if (f.bad()) return "";
  std::string hex;
  for (uint8_t b : sum.done()) { char t[3]; std::snprintf(t, sizeof t, "%02x", b); hex += t; }
  return hex;
}

std::vector<File> changed_files(const fs::path& program, const Release& r) {
  std::vector<File> out;
  std::error_code ec;
  for (const File& f : r.files) {
    const fs::path here = at(program, f.path);
    const uint64_t size = fs::file_size(here, ec);
    if (ec || size != f.size || sha_of(here) != f.sha) out.push_back(f);
  }
  return out;
}

bool have_file(const fs::path& program, const File& f) {
  std::error_code ec;
  const fs::path p = home(program) / "files" / f.sha;
  return fs::file_size(p, ec) == f.size && !ec && sha_of(p) == f.sha;
}

bool keep_file(const fs::path& program, const File& f, const std::vector<uint8_t>& packed) {
  if (packed.size() != f.packed) return false;
  std::vector<uint8_t> plain;
  if (!f.deflated) plain = packed;
  else {
    std::vector<uint8_t> z{0x78, 0x01};   // the zlib start the zip's bare deflate lacks, and an end it doesn't look at
    z.insert(z.end(), packed.begin(), packed.end());
    z.resize(z.size() + 4);
    if (!cosmetics::inflate_zlib(z.data(), z.size(), (size_t)f.size, plain)) return false;
  }
  if (plain.size() != f.size) return false;
  std::error_code ec;
  const fs::path to = home(program) / "files" / f.sha;
  fs::create_directories(to.parent_path(), ec);
  {
    std::ofstream o(to, std::ios::binary | std::ios::trunc);
    o.write((const char*)plain.data(), (std::streamsize)plain.size());
    o.flush();
    if (!o) return false;
  }
  if (sha_of(to) == f.sha) return true;
  fs::remove(to, ec);
  return false;
}

bool set_ready(const fs::path& program, const Release& r, const std::string& text) {
  for (const File& f : changed_files(program, r)) if (!have_file(program, f)) return false;
  return write_text(home(program) / "ready.json", text);
}

int skipped_build(const fs::path& program) { return std::atoi(read_text(home(program) / "skip.txt").c_str()); }

int ready_build(const fs::path& program) {
  Release r;
  const std::string text = read_text(home(program) / "ready.json");
  return !text.empty() && parse_release(text, r) ? r.build : 0;
}

Start begin(const fs::path& program, int build, bool alone, const Log& log) {
  std::error_code ec;
  if (build <= 0 || !fs::exists(home(program), ec) || !alone) return Start::GoOn;
  if (fs::exists(undo_file(program), ec)) {
    Undo u;
    if (!load(program, u)) {   // written whole or not at all, so this was not ours
      fs::remove(undo_file(program), ec);
    } else if (!u.done) {
      log("update: the last one was cut short; the old files go back");
      return put_back(program, u) ? Start::Restart : Start::GoOn;
    } else if (build != u.to) {   // not the build it said: never again, or every start would put it in
      write_text(home(program) / "skip.txt", std::to_string(u.to));
      fs::remove(undo_file(program), ec);
    } else if (++u.starts > kTries) {
      log("update: build " + std::to_string(u.to) + " did not get to the launcher; build " + std::to_string(u.from) + " goes back");
      write_text(home(program) / "skip.txt", std::to_string(u.to));
      drop_ready(program);
      return put_back(program, u) ? Start::Restart : Start::GoOn;
    } else {
      save(program, u);
      return Start::GoOn;
    }
  }
  const std::string text = read_text(home(program) / "ready.json");
  if (text.empty()) return Start::GoOn;
  Release r;
  if (!parse_release(text, r) || r.build <= build || r.build == skipped_build(program)) { drop_ready(program); return Start::GoOn; }
  const bool in = put_in(program, build, r, log);
  // Tried once: what is broken is downloaded again, never tried at every start.
  if (in) drop_ready(program);
  else {
    fs::remove(home(program) / "ready.json", ec);
    // A file that can never be replaced (a folder without the rights) must not cost a download at every start.
    const fs::path tries = home(program) / "tries.txt";
    int failed_build = 0, times = 0;
    std::sscanf(read_text(tries).c_str(), "%d %d", &failed_build, &times);
    times = failed_build == r.build ? times + 1 : 1;
    write_text(tries, std::to_string(r.build) + " " + std::to_string(times));
    if (times >= 3) { write_text(home(program) / "skip.txt", std::to_string(r.build)); drop_ready(program); }
  }
  return in ? Start::Restart : Start::GoOn;
}

void confirm(const fs::path& program, int build) {
  std::error_code ec;
  Undo u;
  if (fs::exists(undo_file(program), ec)) {
    if (!load(program, u) || !u.done || u.to != build) return;
    fs::remove(undo_file(program), ec);
  }
  fs::remove_all(home(program) / "old", ec);
}

}  // namespace online::update
