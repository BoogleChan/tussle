// The updater's file work: what a release may write, swapping, undoing, power cuts at every step. Run by run.py.
#include <cstdio>
#include <fstream>
#include <iterator>
#include "../../runtime/online/update_files.h"
#include "../../third_party/nlohmann/json.hpp"
using namespace online::update;
namespace fs = std::filesystem;
static int bad = 0, count = 0;
#define CHECK(x) do { ++count; if (!(x)) { ++bad; std::printf("line %d: %s\n", __LINE__, #x); } } while (0)
static const fs::path P = "files_test_tmp";
static void put(const std::string& p, const std::string& t) { fs::create_directories((P / p).parent_path()); std::ofstream(P / p, std::ios::binary) << t; }
static std::string get(const std::string& p) { std::ifstream f(P / p, std::ios::binary); return std::string((std::istreambuf_iterator<char>(f)), {}); }
static void say(const std::string&) {}
static std::string sha(const std::string& t) { fs::create_directories(P); std::ofstream(P / "x.tmp", std::ios::binary) << t; auto s = sha_of(P / "x.tmp"); fs::remove(P / "x.tmp"); return s; }

static std::string list(int build, std::vector<std::pair<std::string, std::string>> files) {
  nlohmann::json j{{"format", 1}, {"version", "0.9.201"}, {"build", build}, {"zip", "a.zip"}, {"files", nlohmann::json::array()}};
  for (auto& f : files) j["files"].push_back({{"path", f.first}, {"sha256", sha(f.second)}, {"size", f.second.size()}, {"at", 0}, {"packed", f.second.size()}, {"deflated", false}});
  return j.dump();
}
static const std::vector<std::pair<std::string, std::string>> kNew = {
  {"melee_port.exe", "program 38"}, {"melee_game.dll", "library 38"}, {"Sys/a.txt", "same"}, {"Sys/b.txt", "same"}, {"Sys/new/c.txt", ""},
  {"files.json", R"({"files":["melee_port.exe","melee_game.dll","Sys/a.txt","Sys/b.txt","Sys/new/c.txt","files.json"]})"}};
static void old_install() {
  fs::remove_all(P);
  put("melee_port.exe", "program 37"); put("melee_game.dll", "library 37"); put("Sys/a.txt", "old"); put("Sys/gone.txt", "gone");
  put("Sys/mine.txt", "the player's"); put("settings.ini", "mine"); put("User/user.json", "mine");
  put("files.json", R"({"files":["melee_port.exe","melee_game.dll","Sys/a.txt","Sys/gone.txt","files.json","settings.ini","../x.dll"]})");
}
static bool is_old() { return get("melee_port.exe") == "program 37" && get("melee_game.dll") == "library 37" && get("Sys/a.txt") == "old" && get("Sys/gone.txt") == "gone" && !fs::exists(P / "Sys/b.txt"); }
static bool is_new() { return get("melee_port.exe") == "program 38" && get("melee_game.dll") == "library 38" && get("Sys/a.txt") == "same" && get("Sys/b.txt") == "same" && fs::exists(P / "Sys/new/c.txt") && !fs::exists(P / "Sys/gone.txt"); }
static bool mine() { return get("settings.ini") == "mine" && get("User/user.json") == "mine" && get("Sys/mine.txt") == "the player's"; }
static void stage(int build = 38) {
  Release r; const std::string text = list(build, kNew);
  CHECK(parse_release(text, r));
  for (const File& f : changed_files(P, r))
    for (auto& n : kNew) if (n.first == f.path) CHECK(keep_file(P, f, std::vector<uint8_t>(n.second.begin(), n.second.end())));
  CHECK(set_ready(P, r, text));
}

int main() {
  for (const char* p : {"melee_port.exe", "melee_game.dll", "dxil.dll", "LICENSE", "Sys/GameFiles/GALE01/MxDb.dat", "deltas/a.vcdiff", "Phillip/falco_d18_mang0_v1.onnx", "shadercache/shipped/recipes.bin"}) CHECK(path_allowed(p));
  for (const char* p : {"", "/a.dll", "../a.dll", "Sys/../settings.ini", "Sys//a", "C:/a.dll", "Sys\\a", "settings.ini", "SETTINGS.INI", "yougame_signin.dat", "User/user.json", "replays/a.slp", "cosmetics/a", "update/ready.json", "Sys/GameFiles/GALE01/slpCSS.dat", "shadercache/a.bin", "Phillip/mine.onnx", "a.dll ", "a.dll.", ".dll", "Sys/a/", "a.dll:x"}) { if (path_allowed(p)) std::printf("allowed: '%s'\n", p); CHECK(!path_allowed(p)); }
  Release r;
  CHECK(!parse_release("", r)); CHECK(!parse_release("[]", r)); CHECK(!parse_release("{\"format\":1}", r)); CHECK(!parse_release("<html>", r));
  CHECK(!parse_release(list(38, {{"melee_game.dll", "x"}}), r));                                        // no program in it
  CHECK(!parse_release(list(38, {{"melee_port.exe", "x"}, {"settings.ini", "x"}}), r));
  CHECK(!parse_release(list(38, {{"melee_port.exe", "x"}, {"MELEE_PORT.EXE", "x"}}), r));
  CHECK(!parse_release(list(0, {{"melee_port.exe", "x"}}), r));

  old_install(); stage(); CHECK(is_old());
  CHECK(begin(P, 37, false, say) == Start::GoOn); CHECK(is_old());                                      // another copy runs
  CHECK(begin(P, 37, true, say) == Start::Restart); CHECK(is_new()); CHECK(mine());
  CHECK(begin(P, 38, true, say) == Start::GoOn); confirm(P, 38);
  CHECK(!fs::exists(P / "update/undo.json")); CHECK(!fs::exists(P / "update/old")); CHECK(is_new());
  CHECK(begin(P, 38, true, say) == Start::GoOn);

  old_install(); stage(); begin(P, 37, true, say);                                                      // a version that never opens the launcher
  CHECK(begin(P, 38, true, say) == Start::GoOn); CHECK(begin(P, 38, true, say) == Start::GoOn);
  CHECK(begin(P, 38, true, say) == Start::Restart); CHECK(is_old()); CHECK(mine()); CHECK(skipped_build(P) == 38);
  stage(); CHECK(begin(P, 37, true, say) == Start::GoOn); CHECK(is_old());                              // not again
  stage(39); CHECK(begin(P, 37, true, say) == Start::Restart); CHECK(is_new());                         // the next one is taken

  old_install(); stage(); begin(P, 37, true, say);                                                      // the program isn't the build it said
  CHECK(begin(P, 37, true, say) == Start::GoOn); CHECK(skipped_build(P) == 38);

  old_install(); stage();                                                                               // a download changed on the disc
  { Release n; parse_release(list(38, kNew), n); std::ofstream(P / "update/files" / n.files[1].sha, std::ios::binary) << "other bytes"; }
  CHECK(begin(P, 37, true, say) == Start::GoOn); CHECK(is_old()); CHECK(ready_build(P) == 0);
  { Release n; parse_release(list(38, kNew), n); File f = n.files[0]; CHECK(!keep_file(P, f, {1, 2, 3})); std::vector<uint8_t> w(f.packed, 'x'); CHECK(!keep_file(P, f, w)); }

  // A power cut after every step: the swap done by hand up to there, with the list that was written before it.
  const char* replaced[] = {"Sys/gone.txt", "melee_game.dll", "Sys/a.txt", "files.json", "melee_port.exe"};
  for (int step = 0; step <= 11; ++step) {
    old_install(); fs::create_directories(P / "update/old");
    put("update/undo.json", R"({"from":37,"to":38,"starts":0,"done":false,"replaced":["Sys/gone.txt","melee_game.dll","Sys/a.txt","files.json","melee_port.exe"],"added":["Sys/b.txt"]})");
    int s = 0;
    for (const char* p : replaced) {
      if (s++ >= step) break;
      fs::create_directories((P / "update/old" / p).parent_path()); fs::rename(P / p, P / "update/old" / p);
      if (s++ >= step) break;
      if (std::string(p) != "Sys/gone.txt") put(p, "new");
    }
    if (step == 11) put("Sys/b.txt", "new");
    CHECK(begin(P, 37, true, say) == Start::Restart); CHECK(is_old()); CHECK(mine()); CHECK(!fs::exists(P / "update/undo.json"));
  }
#ifdef _WIN32
  old_install(); stage();                                                                               // a file nothing may move: held open
  { std::ifstream hold(P / "melee_game.dll", std::ios::binary); CHECK(begin(P, 37, true, say) == Start::GoOn); }
  CHECK(is_old()); CHECK(mine());
#endif
  fs::remove_all(P);
  std::printf("%d checks, %d failed\n", count, bad);
  return bad != 0;
}
