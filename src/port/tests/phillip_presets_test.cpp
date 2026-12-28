// Phillip's presets (runtime/hle/phillip_models.h): which AI each wants for a match, and which plays from the ones
// here. Not part of the CMake build. From src/port:
//   g++ -std=c++17 -Iruntime/ppc -Iruntime/host -Iruntime/hle -Ithird_party tests/phillip_presets_test.cpp \
//     runtime/hle/phillip_models.cpp -lwinhttp -lbcrypt -o phillip_presets_test && ./phillip_presets_test <new folder>
// With --list <folder with an index-v1.json>: what Auto and the pros want for every matchup, from the real list.
#include "host.h"
#include "phillip_models.h"
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

namespace host {
void log(const char* fmt, ...) { va_list a; va_start(a, fmt); std::printf("  log: "); std::vprintf(fmt, a); std::printf("\n"); va_end(a); }
double now_seconds() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
}
static void folder(const std::string& f) {
#ifdef _WIN32
  _putenv_s("MELEE_PHILLIP_DIR", f.c_str());
#else
  setenv("MELEE_PHILLIP_DIR", f.c_str(), 1);
#endif
}
enum { Falcon = 2, Fox = 1, Sheik = 7, Peach = 9, Puff = 15, Marth = 18, Falco = 22, Bowser = 5, Yoshi = 14 };

int main(int argc, char** argv) {
  using namespace phillip_models;
  if (argc < 2) return 2;
  if (argc > 2) {
    folder(argv[2]);
    for (const char* c : {"*", "@mang0", "@zain", "@cody", "@amsa", "@wizzrobe", "@rapmonster", "@jmook"})
      for (int self = 0; self < 27; ++self) {
        if (wants(self, self, c).empty()) continue;
        std::printf("%s %s:", c, character_name(self).c_str());
        for (int foe : {(int)Fox, (int)Falco, (int)Marth, (int)Sheik, (int)Falcon, (int)Puff, (int)Peach, (int)Bowser}) std::printf("  %s=%s", character_name(foe).c_str(), wants(self, foe, c).c_str());
        std::printf("\n");
      }
    return 0;
  }
  const std::string dir = argv[1];
  std::filesystem::create_directories(dir);
  folder(dir);
  std::string index = "{\"models\": [";
  bool first = true;
  auto model = [&](const char* name, const char* type, const char* plays, const char* against, int delay) {
    index += std::string(first ? "" : ",") + "{\"name\":\"" + name + "\",\"agent_type\":\"" + type + "\",\"sha256\":\"" + std::string(64, '0') +
             "\",\"url\":\"https://huggingface.co/vladfi/phillip-models/x\",\"size\":1,\"delay\":" + std::to_string(delay) + ",\"characters\":[" + plays +
             "],\"opponents\":[" + against + "]}";
    first = false;
  };
  model("fox_d18_vs_marth_v1", "RL", "\"FOX\"", "\"MARTH\"", 18);
  model("fox_d18_vs_marth_v2", "RL", "\"FOX\"", "\"MARTH\"", 18);
  model("fox_d21_vs_marth_v6.5", "RL", "\"FOX\"", "\"MARTH\"", 21);
  model("fox_d18_ditto_v1", "RL", "\"FOX\"", "\"FOX\"", 18);
  model("fox_d18_imitation_v3", "IMITATION", "\"FOX\"", "", 18);
  model("peach_d18_vs_fox_v1", "RL", "\"PEACH\"", "\"FOX\"", 18);
  model("falcon_d21_vs_fox_v6.1", "RL", "\"CPTFALCON\"", "\"FOX\"", 21);
  model("falcon_d21_v6.2", "RL", "\"CPTFALCON\"", "\"FOX\",\"MARTH\"", 21);
  model("marth_d18_vs_sheik_v3", "RL", "\"MARTH\"", "\"SHEIK\"", 18);
  model("marth_d18_ditto_v3", "RL", "\"MARTH\"", "\"MARTH\"", 18);
  model("marth_d18_imitation_v3", "IMITATION", "\"MARTH\"", "", 18);
  model("bronze", "RL", "\"FOX\",\"MARTH\"", "\"FOX\",\"MARTH\"", 21);
  model("master", "RL", "\"FOX\",\"MARTH\"", "\"FOX\",\"MARTH\"", 21);
  std::ofstream(dir + "/index-v1.json") << index << "]}";
  for (const char* n : {"fox_d18_ditto_v1", "fox_d21_vs_marth_v6.5", "bronze", "falco_d18_mang0_v1"}) std::ofstream(dir + "/" + n + ".onnx") << "x";

  int fails = 0;
  auto is = [&](const std::string& got, const char* want, const char* what) {
    std::printf("%s %s: %s\n", got == want ? "ok  " : "FAIL", what, got.empty() ? "none" : got.c_str());
    fails += got != want;
  };
  is(wants(Fox, Marth, "*"), "fox_d18_vs_marth_v2", "Auto, the matchup: the newest of 18 frames");
  is(wants(Fox, Marth, ""), "fox_d18_vs_marth_v2", "an empty choice is Auto");
  is(wants(Fox, Puff, "*"), "fox_d18_ditto_v1", "no matchup: the ditto one");
  is(wants(Peach, Puff, "*"), "peach_d18_vs_fox_v1", "no ditto: any that played itself");
  is(wants(Falcon, Fox, "*"), "falcon_d21_vs_fox_v6.1", "21 frames for a fighter without 18; the one for that opponent alone first");
  is(wants(Falcon, Marth, "*"), "falcon_d21_v6.2", "one for several opponents");
  is(wants(Bowser, Fox, "*"), "", "a fighter with no AI");
  is(choose(Fox, Marth, "*"), "fox_d18_ditto_v1", "what plays while the matchup's isn't here");
  is(wants(Fox, Marth, "@basic"), "fox_d18_imitation_v3", "Basic");
  is(choose(Fox, Marth, "@basic"), "fox_d18_ditto_v1", "Basic, not here");
  is(wants(Falcon, Marth, "@basic"), "", "Basic, a fighter without one");
  is(wants(Fox, Marth, "@master"), "master", "a level");
  is(choose(Fox, Marth, "@master"), "", "a level that isn't here: Melee's CPU, never Bronze");
  is(choose(Fox, Marth, "@bronze"), "bronze", "a level that is");
  is(wants(Peach, Marth, "@master"), "", "a level that doesn't play the fighter");
  is(wants(Falco, Fox, "@mang0"), "falco_d18_mang0_vsfox_b70", "Mang0 against Fox");
  is(choose(Falco, Fox, "@mang0"), "falco_d18_mang0_v1", "Mang0 against Fox, not here: his for anyone");
  is(wants(Falco, Peach, "@mang0"), "falco_d18_mang0_v1", "Mang0 against Peach: the one that comes with the game");
  is(wants(Fox, Marth, "@mang0"), "", "Mang0 plays Falco only");
  is(wants(Marth, Fox, "@zain"), "marth_d18_zain_vsfox_b70", "Zain against Fox");
  is(wants(Marth, Sheik, "@zain"), "marth_d18_vs_sheik_v3", "Zain, another matchup: Phillip's");
  is(wants(Marth, Puff, "@zain"), "marth_d18_imitation_v3", "Zain, no such matchup: the basic one");
  is(wants(Sheik, Puff, "@jmook"), "sheik_d18_jmook_v1_b50", "Jmook, no such matchup: his for anyone");
  is(choose(Fox, Marth, "fox_d21_vs_marth_v6.5"), "fox_d21_vs_marth_v6.5", "one AI");
  is(choose(Peach, Marth, "fox_d21_vs_marth_v6.5"), "", "one AI, another fighter, none of theirs here");
  std::filesystem::remove(dir + "/fox_d18_ditto_v1.onnx");
  is(choose(Fox, Puff, "*", false), "fox_d18_ditto_v1", "a file deleted by hand, not looked for");
  is(choose(Fox, Puff, "*"), "fox_d21_vs_marth_v6.5", "and looked for: the next best");
  std::filesystem::remove(dir + "/falco_d18_mang0_v1.onnx");
  is(choose(Falco, Peach, "@mang0"), "", "Mang0's file deleted, no Falco here");
  is(wants(Falco, Peach, "@mang0"), "", "and it can't be downloaded: Auto's");
  is(std::to_string(character_of("@zain")), "18", "a pro's fighter");
  is(std::to_string(character_of("@master")), "-1", "a level's: any");
  std::printf(fails ? "%d FAILED\n" : "all right\n", fails);
  return fails != 0;
}
