// Preview scenes (runtime/hle/preview_scene.cpp) against a fake scene manager in fake guest memory:
// the override is installed and answered, the debug match gets the scene's stage and fighters, the
// picture waits for the match, end() sends the game to the main menu, and the boot is left alone.
// Not part of the CMake build. On Linux, from port/:
//   g++ -std=c++17 -Iruntime/ppc -Iruntime/host -Iruntime/hle tests/preview_scene_test.cpp runtime/hle/preview_scene.cpp -o preview_scene_test
#include "preview_scene.h"
#include "host.h"
#include "ppc.h"
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <map>

static uint8_t g_ram[0x01000000];   // 0x80000000..0x81000000
static uint32_t g_retrace = 0;
static std::map<uint32_t, ppc::Fn> g_hooks;
static int g_original_enters = 0;
namespace host {
void log(const char* fmt, ...) { va_list a; va_start(a, fmt); std::printf("  log: "); std::vprintf(fmt, a); std::printf("\n"); va_end(a); }
uint32_t retrace_count() { return g_retrace; }
uint8_t* try_ptr(uint32_t a, uint32_t n) { return a >= 0x80000000u && a - 0x80000000u + n <= sizeof g_ram ? g_ram + (a - 0x80000000u) : nullptr; }
uint8_t rd8(uint32_t a) { return *try_ptr(a, 1); }
uint16_t rd16(uint32_t a) { return (uint16_t)(rd8(a) << 8 | rd8(a + 1)); }
uint32_t rd32(uint32_t a) { return (uint32_t)rd16(a) << 16 | rd16(a + 2); }
void wr8(uint32_t a, uint8_t v) { *try_ptr(a, 1) = v; }
void wr16(uint32_t a, uint16_t v) { wr8(a, (uint8_t)(v >> 8)); wr8(a + 1, (uint8_t)v); }
void wr32(uint32_t a, uint32_t v) { wr16(a, (uint16_t)(v >> 16)); wr16(a + 2, (uint16_t)v); }
}
namespace ppc {
Fn set_hook(uint32_t addr, Fn fn) {
  Fn previous = g_hooks.count(addr) ? g_hooks[addr] : nullptr;
  g_hooks[addr] = fn;
  if (addr == 0x801B13B8u && !previous) return [](Context&, uint8_t*) { ++g_original_enters; };   // the game's onEnterDebugVs
  return previous;
}
void call(Context& c, uint8_t* m, uint32_t addr) { if (g_hooks.count(addr) && g_hooks[addr]) g_hooks[addr](c, m); }
}

static int g_failed = 0;
static void check(bool ok, const char* what) { std::printf("%s %s\n", ok ? "ok  " : "FAIL", what); if (!ok) ++g_failed; }

int main() {
  constexpr uint32_t sm = 0x80479D30u, exit_flag = 0x80479D64u, info_now = 0x804D6720u, frame = 0x8046B6C4u, start = 0x80480530u;
  constexpr uint32_t state = 0x803E0000u;   // the debug VS mode's match state (its info at +0xC)
  preview::install();
  check(g_hooks.count(0x82FF0000u) && g_hooks[0x82FF0000u], "an override function in the dispatch table");

  // During the boot nothing happens yet.
  host::wr8(sm, 0x28);
  preview::request("fod|reflections");
  check(host::rd32(sm + 0x10) == 0 && host::rd32(exit_flag) == 0, "the boot is left alone");
  check(preview::active(), "but the scene is wanted");
  // The title screen: the scene running is asked to end and the override is ours.
  host::wr8(sm, 0x00);
  host::wr32(sm + 0x10, 0x801A1111u);   // the game's own override (the memory card's)
  preview::tick();
  check(host::rd32(sm + 0x10) == 0x82FF0000u && host::rd32(exit_flag) == 1, "at the title: override installed, scene asked to end");
  check(!preview::picture_ready(), "no picture while the preview loads");
  // A scene loop that starts clears the flag: it is asked again.
  host::wr32(exit_flag, 0);
  preview::tick();
  check(host::rd32(exit_flag) == 1, "asked again until the preview starts");
  // runGameMode asks the override.
  ppc::Context c{};
  g_hooks[0x82FF0000u](c, nullptr);
  check(c.r[3] == 0x0E, "the override names GM_DEBUG_VS");
  // The debug match's state starts.
  host::wr32(frame, 5000);
  c.r[3] = state;
  g_hooks[0x801B13B8u](c, nullptr);
  check(g_original_enters == 1, "the game's own setup runs first");
  check(host::rd16(start + 0xE) == 0x02, "the stage is Fountain of Dreams");
  check(host::rd8(start + 0x60) == 0x02 && host::rd8(start + 0x60 + 0x24) == 0x09, "Fox and Marth");
  host::wr32(exit_flag, 0);
  host::wr32(info_now, state + 0xC);
  preview::tick();
  check(host::rd32(exit_flag) == 0, "the preview match is not asked to end");
  check(!preview::picture_ready(), "the match has not counted a frame");
  host::wr32(frame, 0);
  g_retrace += 25;
  check(preview::picture_ready(), "a moment into the match the picture shows");
  // The same scene again (Lagless FoD changed): the match starts over.
  preview::request("fod|lagless");
  check(host::rd32(exit_flag) == 1 && !preview::picture_ready(), "a changed setting restarts it");
  c.r[3] = state;
  g_hooks[0x801B13B8u](c, nullptr);
  host::wr32(exit_flag, 0);
  host::wr32(frame, 3);
  g_retrace += 25;
  check(preview::picture_ready(), "and shows it again");
  // A fight that is not the preview: the main menu's scene is not one.
  check(!preview::game_in_fight(), "the preview match is not a fight the menu would pause");
  // The launcher closes: back to the main menu.
  preview::end();
  check(host::rd32(sm + 0x10) == 0x801A1111u, "the game's override is back");
  check(host::rd8(sm + 1) == 0x01 && host::rd8(sm + 7) == 0x01 && host::rd8(sm + 0xC) == 1, "the main menu is next (routing and its backup)");
  check(host::rd32(exit_flag) == 1, "the preview match is asked to end");
  host::wr32(exit_flag, 0);
  preview::tick();
  check(host::rd32(exit_flag) == 1, "until it has");
  c.r[3] = 0;
  g_hooks[0x82FF0000u](c, nullptr);   // anyone still holding our override gets the game's answer
  host::wr32(info_now, 0x803F0000u);   // the main menu's scene
  host::wr32(exit_flag, 0);
  preview::tick();
  check(host::rd32(exit_flag) == 0 && !preview::active(), "then nothing more");
  // A real VS match is a fight.
  host::wr8(0x803F0000u, 2);
  check(preview::game_in_fight(), "a VS scene is a fight");
  // Unknown scenes do nothing.
  preview::request("nowhere");
  check(!preview::active(), "an unknown scene is ignored");
  std::printf(g_failed ? "%d FAILED\n" : "all passed\n", g_failed);
  return g_failed ? 1 : 0;
}
