// The replay list over several folders (replay::Library) and where Slippi's folders are. Not part of the CMake build.
// From src/port, with MinGW or Linux's g++:
//   g++ -std=c++17 -O1 -Iruntime/hle -Ithird_party tests/replay_folders_test.cpp runtime/hle/replay_library.cpp -o replay_folders_test
//   ./replay_folders_test <a folder with replays (read only)> <an empty scratch folder>
// SPDX-License-Identifier: GPL-2.0-or-later
#include "replay_library.h"
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <set>
namespace fs = std::filesystem;
static int bad = 0;
#define CHECK(x) do { if (!(x)) { ++bad; std::printf("FAILED line %d: %s\n", __LINE__, #x); } } while (0)
static double ms(std::chrono::steady_clock::time_point a) { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - a).count(); }
static bool finish(replay::Library& l, int limit_s = 100) {
  const auto t = std::chrono::steady_clock::now();
  l.wait_first(limit_s * 1000);
  while (l.reading(nullptr, nullptr)) { std::this_thread::sleep_for(std::chrono::milliseconds(20)); if (ms(t) > limit_s * 1000.0) return false; }
  return true;
}
int main(int argc, char** argv) {
  if (argc < 3) return 2;
  // Slippi's folders from the launcher's settings.
  using V = std::vector<std::string>;
  const std::string docs = (fs::u8path("docs") / "Slippi").u8string();
  CHECK(replay::slippi_folders("", "docs") == V{docs});
  CHECK(replay::slippi_folders("not json", "docs") == V{docs});
  CHECK(replay::slippi_folders("[]", "docs") == V{docs});
  CHECK(replay::slippi_folders(R"({"settings":{"extraSlpPaths":["F:\\slp"]}})", "docs") == (V{docs, "F:\\slp"}));
  CHECK(replay::slippi_folders(R"({"settings":{"rootSlpPath":"E:\\r","extraSlpPaths":[3,"","F:\\s"]}})", "docs") == (V{"E:\\r", "F:\\s"}));
  CHECK(replay::slippi_folders(R"({"settings":{"rootSlpPath":null,"extraSlpPaths":"x"}})", "docs") == V{docs});
  CHECK(replay::slippi_folders("", "").empty());

  const std::string big = argv[1];
  const fs::path tmp = fs::u8path(argv[2]);
  const std::string index = (tmp / "index.json").u8string();
  std::vector<fs::path> some;
  std::set<std::string> before;
  for (auto& e : fs::recursive_directory_iterator(fs::u8path(big))) {
    before.insert(e.path().u8string());
    if (e.path().extension() == ".slp" && some.size() < 4) some.push_back(e.path());
  }
  // Our own folder with a name outside ASCII; three replays, one broken file.
  const fs::path own = tmp / fs::u8path("r\xC3\xA9plays"), inside = own / "2026-12";
  fs::create_directories(inside);
  for (int i = 0; i < 3; ++i) fs::copy_file(some[(size_t)i], (i ? inside : own) / some[(size_t)i].filename(), fs::copy_options::overwrite_existing);
  std::ofstream(own / "broken.slp") << "no";
  size_t count = 0;
  {
    replay::Library l;
    const auto t = std::chrono::steady_clock::now();
    l.refresh({{own.u8string(), ""}, {big, index}});
    std::printf("refresh returned in %.1f ms\n", ms(t));
    l.wait_first(100000);
    size_t d = 0, total = 0;
    l.reading(&d, &total);
    std::printf("listed in %.0f ms, %zu to read\n", ms(t), total);
    CHECK(finish(l));
    count = l.list().size();
    std::printf("all read in %.0f ms: %zu replays\n", ms(t), count);
    const auto v = l.list();
    size_t ok = 0;
    for (auto& s : v) ok += s.ok;
    std::printf("%zu of them good\n", ok);
    for (size_t i = 1; i < v.size(); ++i) if (!v[i - 1].start_at.empty() && !v[i].start_at.empty()) CHECK(v[i - 1].start_at >= v[i].start_at);
    CHECK(fs::exists(own / ".replay-index"));
  }
  {   // again: from the indexes
    replay::Library l;
    const auto t = std::chrono::steady_clock::now();
    l.refresh({{own.u8string(), ""}, {big, index}});
    l.wait_first(100000);
    std::printf("the second time in %.0f ms\n", ms(t));
    CHECK(!l.reading(nullptr, nullptr));
    CHECK(l.list().size() == count);
    // The same folder twice, and a folder inside another: each replay once.
    l.refresh({{own.u8string(), ""}, {inside.u8string(), (tmp / "in.json").u8string()}});
    CHECK(finish(l));
    CHECK(l.list().size() == 4);
    // A new replay, one gone.
    fs::copy_file(some[3], own / some[3].filename(), fs::copy_options::overwrite_existing);
    fs::remove(own / "broken.slp");
    const uint64_t g = l.generation();
    l.refresh({{own.u8string(), ""}});
    CHECK(finish(l));
    CHECK(l.list().size() == 4 && l.generation() != g);
    // A folder that isn't there; its index stays.
    const auto size = fs::file_size(tmp / "index.json");
    l.refresh({{(tmp / "gone").u8string(), index}});
    CHECK(finish(l));
    CHECK(l.list().empty() && fs::file_size(tmp / "index.json") == size);
    CHECK(replay::scan(own.u8string()).size() == 4);   // the plain scan reads the same index
  }
  {   // closed while it reads: quick, and what was read is kept
    const std::string partial = (tmp / "partial.json").u8string();
    double closing = 0;
    { replay::Library l; l.refresh({{big, partial}}); l.wait_first(100000); std::this_thread::sleep_for(std::chrono::milliseconds(300));
      const auto t = std::chrono::steady_clock::now(); l.~Library(); closing = ms(t); new (&l) replay::Library; }
    std::printf("closed in %.0f ms\n", closing);
    replay::Library l; l.refresh({{big, partial}}); l.wait_first(100000);
    size_t left = 0; l.reading(nullptr, &left);
    std::printf("kept: %zu left to read\n", left);
    CHECK(left < before.size());
    for (int i = 0; i < 50; ++i) l.refresh({{i & 1 ? big : own.u8string(), i & 1 ? partial : ""}});   // many changes at once
  }
  std::set<std::string> after;
  for (auto& e : fs::recursive_directory_iterator(fs::u8path(big))) after.insert(e.path().u8string());
  CHECK(before == after);   // nothing was written into Slippi's folder
  std::printf(bad ? "%d FAILED\n" : "all passed\n", bad);
  return bad != 0;
}
