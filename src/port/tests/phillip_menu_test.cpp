// The list of Phillip's AIs for the game (runtime/hle/phillip_menu.cpp) follows a download whoever asks: Stadium's page
// asks for the AI it wants (MU_PHILLIP_WANT, _AI, _DOWNLOAD) and not for the select's state, and it once waited for ever
// for a file that was here (2026-12-24). No network: the AIs are made up below, a download reports every 100 ms.
//   g++ -std=c++17 -Iruntime/abi -Iruntime/hle tests/phillip_menu_test.cpp -o phillip_menu_test && ./phillip_menu_test
// SPDX-License-Identifier: GPL-2.0-or-later
#include "../runtime/hle/phillip_menu.cpp"
#include <cstdio>
#include <atomic>

namespace {
std::mutex g_m;
std::atomic<uint64_t> g_gen{1};
phillip_models::Model g_model;
void sleep_ms(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
}  // namespace
namespace phillip_models {
std::vector<Model> models() { std::lock_guard<std::mutex> lk(g_m); return {g_model}; }
uint64_t generation() { return g_gen.load(); }
void refresh() {}
int refresh_state() { return 0; }
std::string index_date() { return "2026-12-24"; }
void download(const std::string&, bool) {
  std::thread([] {
    for (int i = 0; i <= 10; ++i) {
      sleep_ms(100);
      { std::lock_guard<std::mutex> lk(g_m); g_model.download = i < 10 ? 2 : 0; g_model.progress = i / 10.0; g_model.present = i == 10; }
      g_gen.fetch_add(1);
    }
  }).detach();
}
Info info(const std::string&) { return {true, {"Master Player"}, "Master Player", 18}; }
const std::vector<Preset>& presets() { static const std::vector<Preset> all = {{Preset::Auto, "*", "Auto"}}; return all; }
const Preset* preset(const std::string& choice) { return choice == "*" ? &presets()[0] : nullptr; }
std::string wants(int, int, const std::string&) { return g_model.name; }
std::string choose(int, int, const std::string&, bool) { std::lock_guard<std::mutex> lk(g_m); return g_model.present ? g_model.name : ""; }
std::string character_name(int) { return "Yoshi"; }
std::string label(const Model&) { return "Yoshi vs Fox"; }
}  // namespace phillip_models
namespace phillip_ai {
void port_setting(int, std::string* model, std::string* name) { if (model) model->clear(); if (name) name->clear(); }
uint32_t settings_serial() { return 0; }
bool runtime_available() { return true; }
}  // namespace phillip_ai

int main() {
  g_model.name = "yoshi_d18_vs_fox_v3";
  g_model.characters = {17};
  g_model.opponents = {1};
  g_model.agent_type = "rl";
  const int match = 17 | (2 + 1) << 8;
  // As the page does: the state until the list is ready, then only the AI, once a frame.
  mu::MuPhillipState st{};
  for (int i = 0; i < 200 && !st.ready; ++i) { phillip_menu::call(mu::MU_PHILLIP_STATE, 0, 0, &st); sleep_ms(16); }
  sleep_ms(200);
  bool asked = false, here = false;
  int moved = 0, last = -1;
  for (int frame = 0; frame < 250 && !here; ++frame) {
    mu::MuPhillipAi a{};
    const int want = phillip_menu::call(mu::MU_PHILLIP_WANT, 1, match, nullptr);
    if (want && phillip_menu::call(mu::MU_PHILLIP_AI, want, 0, &a)) {
      here = a.here != 0;
      if (a.percent != last) { last = a.percent; ++moved; }
      if (!asked && !here) { asked = true; phillip_menu::call(mu::MU_PHILLIP_DOWNLOAD, want, 1, nullptr); }
    }
    sleep_ms(16);
  }
  const bool ok = st.ready && asked && here && moved >= 5;
  std::printf("%s: a download seen by asking for the AI only (ready %d, here %d, %d steps of its percent)\n", ok ? "PASS" : "FAIL", st.ready, here, moved);
  std::fflush(stdout);
  std::_Exit(ok ? 0 : 1);
}
