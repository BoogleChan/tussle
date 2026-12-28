// Phillip's AI on a port (and on two at once), end to end without the game: the match-start hook makes the CPU a player,
// Slippi's recording events become observations, the worker steps a real ONNX file with onnxruntime,
// and PADRead gets the controller `delay` frames later. Not part of the CMake build (it needs
// onnxruntime's library beside it). On Linux, from port/:
//   python3 tests/phillip_test_model.py /tmp/ai/test_fox_vs_marth_v1.onnx   (and an index-v1.json listing it,
//     see the test's checks; sha256 and size from the file)
//   g++ -std=c++17 -Iruntime/ppc -Iruntime/host -Iruntime/hle -Ithird_party -Ithird_party/onnxruntime/include \
//     tests/phillip_ai_test.cpp runtime/hle/phillip_ai.cpp runtime/hle/phillip_models.cpp -ldl -lpthread -o phillip_ai_test
//   MELEE_PHILLIP_DIR=/tmp/ai ./phillip_ai_test   (libonnxruntime.so 1.31 or newer beside it)
#include "host.h"
#include "phillip_ai.h"
#include "phillip_models.h"
#include "ppc.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <map>
#include <thread>
#include <vector>

static uint8_t g_ram[0x100000];
static constexpr uint32_t kBase = 0x803F0000u;
static uint32_t g_retrace = 0;
static std::map<uint32_t, ppc::Fn> g_hooks;
static int g_entered = 0, g_slot_type_seen = -1;
namespace host {
void log(const char* fmt, ...) { va_list a; va_start(a, fmt); std::printf("  log: "); std::vprintf(fmt, a); std::printf("\n"); va_end(a); }
double now_seconds() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
uint32_t retrace_count() { return g_retrace; }
uint8_t* try_ptr(uint32_t a, uint32_t n) { return a >= kBase && a + n <= kBase + sizeof g_ram ? g_ram + (a - kBase) : nullptr; }
uint8_t rd8(uint32_t a) { return *try_ptr(a); }
uint16_t rd16(uint32_t a) { return (uint16_t)(rd8(a) << 8 | rd8(a + 1)); }
uint32_t rd32(uint32_t a) { return (uint32_t)rd16(a) << 16 | rd16(a + 2); }
void wr8(uint32_t a, uint8_t v) { *try_ptr(a) = v; }
}
namespace preview { bool active() { return false; } }   // no launcher preview in this test
static int g_slider_flag_seen = -1;
namespace ppc { Fn set_hook(uint32_t addr, Fn fn) {
  g_hooks[addr] = fn;
  if (addr == 0x802602A0u) return [](Context&, uint8_t*) { g_slider_flag_seen = host::rd8(0x803F0DFCu + 0x24 + 0x12); };
  return [](Context& c, uint8_t*) { ++g_entered; g_slot_type_seen = host::rd8(c.r[3] + 0x60 + 0x24 * 1 + 1); };
} }
static int g_mode = -1, g_net_delay = 0;
namespace slippi::online { int session_mode() { return g_mode; } int match_delay() { return g_net_delay; } }
namespace slippi::playback { bool enabled() { return false; } }

static void put32(std::vector<uint8_t>& v, size_t at, uint32_t x) { v[at] = x >> 24; v[at + 1] = x >> 16; v[at + 2] = x >> 8; v[at + 3] = x; }
static void putf(std::vector<uint8_t>& v, size_t at, float f) { uint32_t u; std::memcpy(&u, &f, 4); put32(v, at, u); }

// The settings: the ports that are Phillip's (a bit a port), all with one model (empty: the best match).
static void configure(int ports, const std::string& model, const std::string& name) {
  std::string models[4];
  for (int i = 0; i < 4; ++i) if (ports & (1 << i)) models[i] = model.empty() ? "*" : model;
  const std::string names[4] = {name, name, name, name};
  phillip_ai::configure(models, names);
}

int main() {
  int fails = 0;
  auto check = [&](bool ok, const char* what) { std::printf("%s %s\n", ok ? "ok  " : "FAIL", what); if (!ok) ++fails; };
  // The index and model file sit in MELEE_PHILLIP_DIR (set by the runner).
  auto list = phillip_models::models();
  list.erase(std::remove_if(list.begin(), list.end(), [](const phillip_models::Model& m) { return !m.pro.empty(); }), list.end());   // the pros' are built in
  check(list.size() == 2, "index read: two models");
  check(list.size() == 2 && list[0].present != list[1].present, "one model downloaded, one not");
  const phillip_models::Info info = phillip_models::info("test_fox_vs_marth_v1");
  check(info.ok && info.names.size() == 3 && info.names[0] == "Tester" && info.names[1] == "Other", "ONNX metadata: names, trained-as first, one spelling per code");
  check(info.delay == 3, "ONNX metadata: delay");
  check(phillip_models::choose(1, 18, "") == "test_fox_vs_marth_v1", "Fox against Marth: the matchup model");
  check(phillip_models::choose(1, 2, "") == "test_fox_vs_marth_v1", "Fox against Falcon: no AI for it here, so the Fox one there is (Auto)");
  check(phillip_models::choose(18, 1, "").empty(), "Marth: none downloaded");
  check(phillip_models::label(list[0]).size() > 0, "label");

  phillip_ai::install();
  check(g_hooks.count(0x8016E934u) && g_hooks.count(0x8016EBC0u) && g_hooks.count(0x8016EC28u), "three scene hooks");
  configure(1 << 1, "", "Other");   // port 2 (a bit a port)
  // StartMeleeData: P1 a human Marth (external 9), P2 a CPU Fox (external 2), P3/P4 empty.
  const uint32_t data = kBase + 0x100;
  for (int i = 0; i < 4; ++i) { host::wr8(data + 0x60 + 0x24 * i, 0); host::wr8(data + 0x60 + 0x24 * i + 1, 3); }
  host::wr8(data + 0x60, 9); host::wr8(data + 0x61, 0);
  host::wr8(data + 0x60 + 0x24, 2); host::wr8(data + 0x61 + 0x24, 1);
  ppc::Context c{};
  c.r[3] = data;
  g_hooks[0x8016E934u](c, g_ram);
  check(g_entered == 1 && g_slot_type_seen == 0, "the scene saw P2 as a player");
  check(host::rd8(data + 0x61 + 0x24) == 1, "P2 is a CPU again afterwards");
  std::this_thread::sleep_for(std::chrono::milliseconds(500));   // the policy loads during the countdown

  // Game start (stage 31 Battlefield), then frames from -123: P1 Marth (index 0), P2 Fox (index 1).
  std::vector<uint8_t> start(0x1A1, 0);
  start[0] = 0x36; start[0x13] = 0; start[0x14] = 31;
  phillip_ai::on_event(start.data(), (uint32_t)start.size());
  host::PadState pad{};
  check(!phillip_ai::pad(1, pad), "nothing before the first frame");
  int right = 0, checked = 0;
  auto expected_x = [](int frame) {
    const int a = ((frame % 17) + 17) % 17;
    return (int)std::lround(std::clamp(a / 16.0 * 2.0 - 1.0, -1.0, 1.0) * 80.0);
  };
  for (int frame = -123; frame < -23; ++frame) {
    std::vector<uint8_t> fs(9, 0); fs[0] = 0x3A; put32(fs, 1, (uint32_t)frame);
    phillip_ai::on_event(fs.data(), (uint32_t)fs.size());
    for (int idx = 0; idx < 2; ++idx) {
      std::vector<uint8_t> post(0x54, 0);
      post[0] = 0x38; put32(post, 1, (uint32_t)frame); post[5] = (uint8_t)idx; post[6] = 0;
      post[7] = idx == 1 ? 1 : 18;                         // Fox, Marth (internal)
      const int action = idx == 1 ? ((frame % 17) + 17) % 17 : 14;
      post[8] = 0; post[9] = (uint8_t)action;
      putf(post, 0x0A, idx ? -30.f : 30.f); putf(post, 0x12, idx ? 1.f : -1.f); putf(post, 0x1A, 60.f);
      post[0x32] = 2;
      phillip_ai::on_event(post.data(), (uint32_t)post.size());
    }
    std::vector<uint8_t> end(9, 0); end[0] = 0x3C; put32(end, 1, (uint32_t)frame);
    phillip_ai::on_event(end.data(), (uint32_t)end.size());
    ++g_retrace;
    host::PadState p{};
    const bool mine = phillip_ai::pad(1, p);
    host::PadState other{};
    if (phillip_ai::pad(0, other)) { check(false, "P1 left alone"); }
    if (!mine) { check(false, "P2 is Phillip's while frames come"); break; }
    // Stepped from the frame `delay` (3) before the next one; the first frames hold still.
    const int due = frame + 1 - 3;
    if (due >= -123) {
      ++checked;
      // main_stick.y is the character (Fox = 1): 1/16*2-1 -> -0.875 -> -70; c_stick.x the opponent's action (14).
      if (p.stick_x == expected_x(due) && p.stick_y == -70 && p.sub_x == (int)std::lround((14 / 16.0 * 2 - 1) * 80)) ++right;
      else if (checked < 5) std::printf("  frame %d: x %d (want %d) y %d cx %d\n", frame, p.stick_x, expected_x(due), p.stick_y, p.sub_x);
    } else if (p.stick_x != 0 || p.button) check(false, "neutral before the first answer");
  }
  std::printf("  %d of %d frames had the answer from the frame due\n", right, checked);
  check(checked > 90 && right == checked, "every answer came from the observation `delay` frames back");
  // Paused: no frames for a while -> the real controller.
  g_retrace += 20;
  check(!phillip_ai::pad(1, pad), "paused: the real controller");
  // Game end.
  std::vector<uint8_t> gend(3, 0); gend[0] = 0x39;
  std::vector<uint8_t> gend5(6, 0); gend5[0] = 0x39;
  phillip_ai::on_event(gend5.data(), 6);
  --g_retrace;
  check(!phillip_ai::pad(1, pad), "after the game: the real controller");
  // The VS character screen: Phillip's port opens as a CPU with the chosen AI's character (Fox, external 2).
  check(g_hooks.count(0x801B14A0u) != 0, "character screen hook");
  configure(1 << 1, "test_fox_vs_marth_v1", "");
  const uint32_t css = 0x804807B0u, css_p2 = css + 0x10 + 0x60 + 0x24;
  host::wr8(css + 2, 0);
  host::wr8(css_p2, 0x21); host::wr8(css_p2 + 1, 3); host::wr8(css_p2 + 3, 4);
  g_hooks[0x801B14A0u](c, g_ram);   // (the stand-in game function reads r3: it stays the match data)
  check(host::rd8(css_p2 + 1) == 1 && host::rd8(css_p2) == 2 && host::rd8(css_p2 + 3) == 0, "P2 opens as a CPU Fox");
  host::wr8(css_p2 + 1, 0); host::wr8(css_p2, 9);
  g_hooks[0x801B14A0u](c, g_ram);
  check(host::rd8(css_p2 + 1) == 0 && host::rd8(css_p2) == 9, "a player on P2 keeps it");
  // The VS screen's level slider: P2's door counts as held while a cursor thinks, then is let go.
  host::wr8(0x804D6CB0u, 0x80); host::wr8(0x804D6CB1u, 0x48); host::wr8(0x804D6CB2u, 0x07); host::wr8(0x804D6CB3u, 0xB0);   // -> VS CSSData
  host::wr8(0x803F0DFCu + 0x24 + 0x0B, 1);
  g_hooks[0x802602A0u](c, g_ram);
  check(g_slider_flag_seen == 1 && host::rd8(0x803F0DFCu + 0x24 + 0x12) == 0, "P2's level slider cannot be picked up");
  // Training: Phillip plays the CPU (setup player 1) whatever the port, reading the controller its slot says.
  configure(8, "", "");   // (port 4: a bit a port)
  const uint32_t tr = kBase + 0x90000;
  for (int i = 0; i < 4; ++i) { host::wr8(tr + 0x60 + 0x24 * i, 0); host::wr8(tr + 0x60 + 0x24 * i + 1, 3); host::wr8(tr + 0x60 + 0x24 * i + 4, 0); }
  host::wr8(tr + 0x60, 9); host::wr8(tr + 0x61, 0); host::wr8(tr + 0x64, 2);            // the player: Marth on controller 2
  host::wr8(tr + 0x60 + 0x24, 2); host::wr8(tr + 0x61 + 0x24, 1); host::wr8(tr + 0x64 + 0x24, 1);   // the CPU: Fox, controller 1
  c.r[3] = tr;
  g_hooks[0x8016EC28u](c, g_ram);
  check(host::rd8(tr + 0x61 + 0x24) == 1, "Training: the CPU again afterwards");
  {
    std::vector<uint8_t> fs(9, 0); fs[0] = 0x3A; put32(fs, 1, (uint32_t)-123);
    phillip_ai::on_event(fs.data(), 9);
    for (int idx = 0; idx < 2; ++idx) {
      std::vector<uint8_t> post(0x54, 0);
      post[0] = 0x38; put32(post, 1, (uint32_t)-123); post[5] = (uint8_t)idx; post[7] = idx ? 1 : 18;
      phillip_ai::on_event(post.data(), (uint32_t)post.size());
    }
    std::vector<uint8_t> end(9, 0); end[0] = 0x3C; put32(end, 1, (uint32_t)-123);
    phillip_ai::on_event(end.data(), 9);
    ++g_retrace;
    host::PadState a{}, b{};
    check(phillip_ai::pad(0, a) && !phillip_ai::pad(1, b) && !phillip_ai::pad(3, b), "Training: Phillip reads controller 1, the CPU's");
  }
  c.r[3] = data;
  // Two of Phillip's ports play each other: P1 and P2, both CPU Foxes; each has its own policy and
  // its own view (itself against the other), and the answers do not cross.
  configure(3, "test_fox_vs_marth_v1", "");
  host::wr8(data + 0x60, 2); host::wr8(data + 0x61, 1); host::wr8(data + 0x64, 0);
  host::wr8(data + 0x60 + 0x24, 2); host::wr8(data + 0x61 + 0x24, 1); host::wr8(data + 0x64 + 0x24, 0);
  g_entered = 0;
  g_hooks[0x8016E934u](c, g_ram);
  check(g_entered == 1 && g_slot_type_seen == 0, "two ports: the scene saw P2 as a player");
  check(host::rd8(data + 0x61) == 1 && host::rd8(data + 0x61 + 0x24) == 1, "two ports: both CPUs again afterwards");
  check(phillip_ai::live_ports() == 3 && phillip_ai::live_port(nullptr) == 0, "two ports: both are Phillip's");
  std::this_thread::sleep_for(std::chrono::milliseconds(500));
  {
    int both = 0, good = 0, seen = 0;
    auto stick = [](int action) { return (int)std::lround(std::clamp(action / 16.0 * 2.0 - 1.0, -1.0, 1.0) * 80.0); };
    for (int frame = -123; frame < -63; ++frame) {
      std::vector<uint8_t> fs(9, 0); fs[0] = 0x3A; put32(fs, 1, (uint32_t)frame);
      phillip_ai::on_event(fs.data(), 9);
      for (int idx = 0; idx < 2; ++idx) {
        std::vector<uint8_t> post(0x54, 0);
        post[0] = 0x38; put32(post, 1, (uint32_t)frame); post[5] = (uint8_t)idx; post[7] = 1;   // Foxes
        post[9] = (uint8_t)(idx ? 12 : 4);                                                      // P1 in action 4, P2 in 12
        putf(post, 0x0A, idx ? -30.f : 30.f); post[0x32] = 2;
        phillip_ai::on_event(post.data(), (uint32_t)post.size());
      }
      std::vector<uint8_t> end(9, 0); end[0] = 0x3C; put32(end, 1, (uint32_t)frame);
      phillip_ai::on_event(end.data(), 9);
      ++g_retrace;
      host::PadState a{}, b{}, other{};
      if (phillip_ai::pad(0, a) && phillip_ai::pad(1, b) && !phillip_ai::pad(2, other)) ++both;
      if (frame + 1 - 3 >= -123) {
        ++seen;
        // main_stick.x is the policy's own action, c_stick.x its opponent's.
        if (a.stick_x == stick(4) && a.sub_x == stick(12) && b.stick_x == stick(12) && b.sub_x == stick(4)) ++good;
      }
    }
    check(both == 60, "two ports: both controllers are Phillip's every frame");
    std::printf("  %d of %d frames: each port answered from its own side\n", good, seen);
    check(seen > 50 && good == seen, "two ports: each plays from its own view of the match");
    std::vector<uint8_t> over(6, 0); over[0] = 0x39;
    phillip_ai::on_event(over.data(), 6);
    check(!phillip_ai::pad(0, pad) && !phillip_ai::pad(1, pad), "two ports: both let go at the game end");
    check(phillip_ai::live_ports() == 3, "two ports: still known after the game end (the replay's metadata)");
  }
  host::wr8(data + 0x60, 9); host::wr8(data + 0x61, 0);   // P1 a human Marth again
  // A human port is not taken.
  configure(1, "", "");
  g_entered = 0;
  g_hooks[0x8016E934u](c, g_ram);
  check(host::rd8(data + 0x61) == 0 && g_entered == 1, "a human port stays human");
  // A lobby room's match between PCs: the room says he plays P2 (a player already), frames are recorded again after a
  // rollback, and only final ones may reach him: each answer still comes from the right frame, seen as it ended up.
  {
    g_mode = 2;
    g_net_delay = 1;
    phillip_ai::Slot setup[4];
    setup[0] = {9, 0, 0}; setup[1] = {2, 0, 0}; setup[2] = {9, 0, 0};
    phillip_ai::Room room;
    room.online = true;
    room.ai[1] = "*";
    check(phillip_ai::match_start(setup, false) == 0, "online without a room: not his");
    check(phillip_ai::match_start(setup, false, &room) == 2, "a room's online match: P2 is his");
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    auto stick = [](int action) { return (int)std::lround(std::clamp(action / 16.0 * 2.0 - 1.0, -1.0, 1.0) * 80.0); };
    auto record = [&](int frame, int self, bool first, int final) {
      std::vector<uint8_t> fs(9, 0); fs[0] = 0x3A; put32(fs, 1, (uint32_t)frame);
      phillip_ai::on_event(fs.data(), 9);
      for (int idx = first ? 0 : 1; idx < 3; ++idx) {
        std::vector<uint8_t> post(0x54, 0);
        post[0] = 0x38; put32(post, 1, (uint32_t)frame); post[5] = (uint8_t)idx; post[7] = idx == 1 ? 1 : 18;
        post[9] = (uint8_t)(idx == 1 ? self : idx == 0 ? 14 : 9);
        phillip_ai::on_event(post.data(), (uint32_t)post.size());
      }
      std::vector<uint8_t> end(9, 0); end[0] = 0x3C; put32(end, 1, (uint32_t)frame); put32(end, 5, (uint32_t)final);
      phillip_ai::on_event(end.data(), 9);
    };
    int seen = 0, good = 0, other = 0;
    const int gone = -23;   // the first opponent is out from here
    for (int frame = -123; frame < 77; ++frame) {
      const int right = ((frame % 17) + 17) % 17;
      if (frame > -123) record(frame - 1, (((frame - 1) % 17) + 17) % 17, frame - 1 < gone, frame - 2);   // as it was after all
      record(frame, (right + 5) % 17, frame < gone, frame - 1);                                           // a wrong prediction
      ++g_retrace;
      std::this_thread::sleep_for(std::chrono::milliseconds(3));
      host::PadState p{};
      const bool mine = phillip_ai::pad(1, p);
      const int due = frame + 1 + 1 - 3;   // his delay (3) less the netplay's (1)
      if (due < -122 || !mine) continue;
      if (due < gone) { ++seen; good += p.stick_x == expected_x(due) && p.sub_x == stick(14); }
      else if (due > gone + 62 && p.stick_x == expected_x(due) && p.sub_x == stick(9)) ++other;
    }
    std::printf("  %d of %d online frames right; %d against the next fighter\n", good, seen, other);
    check(seen > 90 && good >= seen - 2, "online: answers from the final frames, on time");   // (2: a slow step on a busy PC)
    check(other > 30, "his opponent out of the match: he plays the next one");
    g_mode = -1;
    // One PC's room match: a CPU on the select, whatever this PC's own settings say.
    phillip_ai::Room local;
    configure(15, "", "");
    setup[1].type = 1;
    check(phillip_ai::match_start(setup, false, &local) == 0, "a room without him: this PC's settings don't count");
    local.ai[1] = "test_fox_vs_marth_v1";
    check(phillip_ai::match_start(setup, false, &local) == 2, "a room's match on one PC: its CPU is his");
    setup[0].team = setup[1].team = 0; setup[2].team = 1; setup[0].character = 2;
    check(phillip_ai::match_start(setup, false, &local) == 2, "teams: he plays");
  }
  std::printf("%s\n", fails ? "FAILED" : "all passed");
  return fails ? 1 : 0;
}
