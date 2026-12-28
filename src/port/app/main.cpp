// Melee NTSC 1.02, statically recompiled: the program entry point. It reads the settings and the
// command line, opens the disc, the window and the renderer, and runs the game's own __start.
// SPDX-License-Identifier: GPL-2.0-or-later
#define NOMINMAX
#include <windows.h>
#include <dbghelp.h>
#include <intrin.h>
#include <algorithm>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <filesystem>
#include <functional>
#include <memory>
#include <sstream>
#include <string>
#include <thread>
#include "test_env.h"
#include "host.h"
#include "window.h"
#include "audio.h"
#include "sysgen_boot.h"
#include "gecko_data.h"
#include "guest_registry.h"
#include "exi_slippi.h"
#include "slippi_online.h"
#include "lobby_service.h"
#include "lobby_watch.h"
#include "late_read.h"
#include "early_input.h"
#include "offline_input_delay.h"
#include "slippi_net.h"
#include "vsync_pacer.h"
#include "beam_sim.h"
#include "slippi_playback.h"
#include "state_log.h"
#include "jukebox.h"
#include "phillip_ai.h"
#include "updater.h"
#include "phillip_menu.h"
#include "sound_menu.h"
#include "video_menu_link.h"
#include "controllers_menu.h"
#include "online_menu.h"
#include "preview_scene.h"
#include "cosmetics_host.h"
#include "launcher/portrait_studio.h"
#include "match.h"
#include "options_entry.h"
#include "gx_core.h"
#include "gx_osd.h"
#include "gx_backend.h"
#include "gx_vulkan.h"
#include "render_options.h"
#include "settings.h"
#include "controls.h"
#include "crt_mode.h"
#include "screenshot.h"
#include "launcher/launcher_host.h"
#include "source/source_host.h"

#include "melee_version.h"   // MELEE_PORT_VERSION: "0.9.201 (build 37)" (made by CMake)

namespace ppc { void init_dispatch(); }

static void usage() {
  std::printf(
      "melee_port [--iso <path>] [--settings-path file] [--play | --launcher-page name]\n"
      "           [--backend vulkan|d3d12|d3d11] [--window WxH] [--fullscreen]\n"
      "           [--vsync|--no-vsync] [--scale N|auto] [--msaa N] [--ssaa N] [--aspect auto|73:60|4:3|16:9|stretch]\n"
      "           [--shaders original|uber|hybrid]\n"
      "           [--widescreen] [--volume 0-100] [--music 0-100] [--online-delay N] [--chat on|direct|off]\n"
      "           [--user-dir folder] [--replay-dir folder] [--card-dir folder] [--sys-dir folder]\n"
      "           [--replay file.slp [--state-log file]]   (the playback build; --state-log writes the game's\n"
      "           state every frame, see runtime/hle/state_log.h)\n"
      "Tests:     [--hidden|--headless] [--fast] [--frames N] [--script file] [--time-base N] [--rng-seed N]\n"
      "           [--state-digest file] [--state-trace file] [--log-file file] [--shader-cache folder]\n"
      "           [--allow-matchmaking] [--local-peer idx:port:ip:port[,...]] [--netplay-port N] [--test-stage N]\n"
      "           [--input-log file] [--audio-dump file.wav] [--hang-watch seconds] [--trace-func addr[:N]] [--trace-calls]\n"
      "           [--engine native|recomp]   (overrides Settings > Game > Engine for this run; with --replay, Native\n"
      "           plays the replay and checks every frame against the recording: exit 0 same game, 3 different)\n"
      "           [--lag-test]   (Native engine: the Lossless adapter's Melee lag test, shim/mu_lagtest.c)\n"
      "           [--screenshot folder [--screenshot-every N] [--screenshot-at N,N,...]]   (saves the game's picture\n"
      "           as PNG, numbered by presented picture; every 60th unless told; app/screenshot.h)\n");
}

// ---- the processor ----
// The runtime and the translated game are built for AVX2, and their static initialisers run before
// main: a CPU without it would stop during start-up with nothing on screen. This runs from the
// compiler's initialiser slot, ahead of every library constructor, after the C runtime is ready.
static bool cpu_has_avx2() {
  int r[4];
  __cpuid(r, 0); if (r[0] < 7) return false;
  __cpuid(r, 1); const bool osxsave = (r[2] >> 27) & 1, avx = (r[2] >> 28) & 1;
  if (!osxsave || !avx || (_xgetbv(0) & 6) != 6) return false;
  __cpuidex(r, 7, 0); return (r[1] >> 5) & 1;
}
static int __cdecl check_avx2_before_anything_else() {
#ifdef MELEE_NEEDS_AVX2
  if (!cpu_has_avx2()) {
    MessageBoxA(nullptr, "This build needs a processor with AVX2 (Intel Haswell 2013 or newer, AMD Ryzen or newer).",
                "Melee", MB_ICONERROR | MB_OK);
    ExitProcess(3);
  }
#endif
  return 0;
}
#pragma section(".CRT$XCC", long, read)
__declspec(allocate(".CRT$XCC")) static int (__cdecl* g_avx2_guard)() = check_avx2_before_anything_else;

// ---- crash reports ----
// Any unhandled exception leaves melee_port_crash.txt (the exception, the host stack as
// module+offset, the last guest functions), a minidump, and the same lines in the log.
static bool g_crash_dialog = true;

static void crash_stack(const CONTEXT* at, FILE* f) {
  CONTEXT c = *at;
  for (int frame = 0; frame < 32 && c.Rip; ++frame) {
    HMODULE module = nullptr; char name[MAX_PATH] = "?";
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)c.Rip, &module))
      GetModuleFileNameA(module, name, MAX_PATH);
    const char* leaf = std::strrchr(name, '\\') ? std::strrchr(name, '\\') + 1 : name;
    char line[400];
    std::snprintf(line, sizeof line, "stack %2d: %s+0x%llX", frame, leaf, (unsigned long long)(c.Rip - (DWORD64)module));
    host::log("%s", line);
    if (f) std::fprintf(f, "%s\n", line);
    DWORD64 image = 0;
    PRUNTIME_FUNCTION function = RtlLookupFunctionEntry(c.Rip, &image, nullptr);
    if (!function) {   // a leaf function: the return address is at the top of the stack
      __try { c.Rip = *(const DWORD64*)c.Rsp; c.Rsp += 8; } __except (EXCEPTION_EXECUTE_HANDLER) { return; }
      continue;
    }
    void* handler_data = nullptr; DWORD64 establisher = 0;
    __try { RtlVirtualUnwind(UNW_FLAG_NHANDLER, image, c.Rip, function, &c, &handler_data, &establisher, nullptr); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return; }
  }
}
static void guest_trace(FILE* f) {
  if (!host::cpu) return;
  std::fprintf(f, "last guest function %08X %s, lr %08X\nrecent guest functions (oldest first):\n",
               host::cpu->last_pc, host::symbol_name(host::cpu->last_pc), host::cpu->lr);
  for (uint32_t i = 0; i < 64; ++i) {
    const uint32_t pc = host::cpu->trace[(host::cpu->trace_pos + i) & 63];
    if (pc) std::fprintf(f, "  %08X %s\n", pc, host::symbol_name(pc));
  }
}
static void write_minidump(EXCEPTION_POINTERS* info) {
  HANDLE dump = CreateFileA("melee_port_crash.dmp", GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (dump == INVALID_HANDLE_VALUE) return;
  MINIDUMP_EXCEPTION_INFORMATION mei{GetCurrentThreadId(), info, FALSE};
  MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), dump, MiniDumpNormal, info ? &mei : nullptr, nullptr, nullptr);
  CloseHandle(dump);
}
static void crash_dialog(const char* head) {
  if (!g_crash_dialog) return;
  const std::string text = std::string(head) + "\n\nThe game closes when you press OK. melee_port.log, melee_port_crash.txt and "
                           "melee_port_crash.dmp in the game folder describe what happened.";
  MessageBoxA(nullptr, text.c_str(), "Melee", MB_ICONERROR | MB_OK);
}

static LONG WINAPI crash_filter(EXCEPTION_POINTERS* info) {
  static volatile LONG entered = 0;
  if (InterlockedExchange(&entered, 1)) return EXCEPTION_CONTINUE_SEARCH;
  app::crt_emergency_restore();   // the desktop mode back before anything else, and before the dialog
  const EXCEPTION_RECORD* er = info->ExceptionRecord;
  HMODULE module = nullptr; char module_name[MAX_PATH] = "?";
  if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)er->ExceptionAddress, &module))
    GetModuleFileNameA(module, module_name, MAX_PATH);
  const char* leaf = std::strrchr(module_name, '\\') ? std::strrchr(module_name, '\\') + 1 : module_name;
  // Quitting already and a driver faults while it tears down: everything is saved, end quietly.
  if (host::process_ending()) {
    host::log("exit: %s faulted while the game was closing (exception %08lX); ended quietly", leaf, er->ExceptionCode);
    host::log_flush();
    TerminateProcess(GetCurrentProcess(), 0);
  }
  char head[512];
  std::snprintf(head, sizeof head, "CRASH: exception %08lX at %p (%s+0x%llX), version %s", er->ExceptionCode, er->ExceptionAddress,
                leaf, (unsigned long long)((uintptr_t)er->ExceptionAddress - (uintptr_t)module), MELEE_PORT_VERSION);
  host::log("%s", head);
  if (FILE* f = std::fopen("melee_port_crash.txt", "w")) {
    std::fprintf(f, "%s\n", head);
    crash_stack(info->ContextRecord, f);
    host::log_flush();
    guest_trace(f);
    std::fclose(f);
  }
  write_minidump(info);
  crash_dialog(head);
  return EXCEPTION_EXECUTE_HANDLER;
}

// host::die (a guest fault, or any other fatal error) exits without an exception: the same report.
static void die_report(const char* message) {
  app::crt_emergency_restore();
  char head[640];
  std::snprintf(head, sizeof head, "FATAL: %s, version %s", message, MELEE_PORT_VERSION);
  if (FILE* f = std::fopen("melee_port_crash.txt", "w")) {
    std::fprintf(f, "%s\n", head);
    CONTEXT here{}; here.ContextFlags = CONTEXT_FULL;
    RtlCaptureContext(&here);
    crash_stack(&here, f);
    guest_trace(f);
    std::fclose(f);
  }
  write_minidump(nullptr);
  crash_dialog(head);
}

[[noreturn]] static void report_unhandled() {
  if (host::process_ending()) TerminateProcess(GetCurrentProcess(), 0);
  try {
    if (std::exception_ptr error = std::current_exception()) std::rethrow_exception(error);
  } catch (const std::exception& error) {
    host::die("the game stopped on an internal error: %s", error.what());
  } catch (...) {
    host::die("the game stopped on an internal error of an unknown kind");
  }
  host::die("the game stopped itself (abort)");
}

// MELEE_TEST_CRASH=<frame> (hidden and headless runs only): an access violation during that frame,
// for the crash report checks.
static void arm_test_crash(bool automated) {
  const char* text = host::test_env::getenv("MELEE_TEST_CRASH");
  if (!text || !*text || !automated) return;
  const unsigned long frame = std::strtoul(text, nullptr, 10);
  if (!frame) return;
  std::thread([frame] {
    while (host::retrace_count() < frame) Sleep(1);
    host::log("test: forced crash at frame %u", host::retrace_count());
    volatile int* volatile target = nullptr;
    *target = 1;
  }).detach();
}

// ---- process ----
// Windows hands out ~15.6 ms timer granularity by default; every pacing sleep would overshoot.
struct TimerResolution {
  bool raised = timeBeginPeriod(1) == TIMERR_NOERROR;
  ~TimerResolution() { if (raised) timeEndPeriod(1); }
};

// The game thread runs above normal priority, and Windows' power throttling (EcoQoS) is off for the
// process: a throttled process can be moved to efficiency cores, and a late 60 Hz tick is a late frame.
static void raise_process() {
  SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
  PROCESS_POWER_THROTTLING_STATE throttling{};
  throttling.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
  throttling.ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED | 0x4 /* IGNORE_TIMER_RESOLUTION */;
  throttling.StateMask = 0;
  if (!SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &throttling, sizeof throttling)) {
    throttling.ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED;   // Windows 10 refuses the timer bit
    SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &throttling, sizeof throttling);
  }
}

// Built for the Windows subsystem; a command line still gets its output.
static void attach_parent_console() {
  const HANDLE existing = GetStdHandle(STD_OUTPUT_HANDLE);
  if (existing && existing != INVALID_HANDLE_VALUE && GetFileType(existing) != FILE_TYPE_UNKNOWN) return;
  if (!AttachConsole(ATTACH_PARENT_PROCESS)) return;
  FILE* f = nullptr;
  freopen_s(&f, "CONOUT$", "w", stdout);
  freopen_s(&f, "CONOUT$", "w", stderr);
  freopen_s(&f, "CONIN$", "r", stdin);
}

// --rng-seed: HSD_RandSeedPtr's seed word is set at the first VS item setup, before the ambient item
// timer is drawn, so a scripted match starts from a known seed. The scripted-input origin is the
// first VS frame.
static void install_rng_seed_hook() {
  if (!host::options.rng_seed_set) return;
  ppc::add_entry_hook(0x8026D018u, [](ppc::Context&) {
    const uint32_t seed_addr = host::rd32(0x804D5F94u);
    if (seed_addr && host::try_ptr(seed_addr, 4)) host::wr32(seed_addr, host::options.rng_seed);
    host::log("rng-seed: forced %08X at retrace %u", host::options.rng_seed, host::retrace_count());
  });
  ppc::add_entry_hook(0x8016D800u, [](ppc::Context&) {
    static bool marked = false;
    if (marked) return;
    marked = true;
    host::input_mark_match_start();
  });
}

// --local-peer idx:local_port:ip:port[,ip:port[,ip:port]]: 2 to 4 instances peer directly, without
// Slippi's matchmaking server (the determinism checks). The remotes are the other players in order.
static bool parse_local_peer(const std::string& v) {
  auto& lp = slippi::Matchmaking::local_peer;
  const size_t a1 = v.find(':'), a2 = a1 == std::string::npos ? a1 : v.find(':', a1 + 1);
  if (a1 == std::string::npos || a2 == std::string::npos) return false;
  lp.remotes.clear();
  lp.local_index = std::atoi(v.substr(0, a1).c_str());
  lp.local_port = (uint16_t)std::atoi(v.substr(a1 + 1, a2 - a1 - 1).c_str());
  for (size_t at = a2 + 1; at <= v.size();) {
    const size_t comma = v.find(',', at);
    const std::string r = v.substr(at, comma == std::string::npos ? std::string::npos : comma - at);
    const size_t c = r.find(':');
    if (c == std::string::npos || c == 0 || std::atoi(r.substr(c + 1).c_str()) <= 0) return false;
    lp.remotes.push_back(r);
    if (comma == std::string::npos) break;
    at = comma + 1;
  }
  if (!lp.local_port || lp.remotes.empty() || lp.remotes.size() > 3 || lp.local_index < 0 || lp.local_index > (int)lp.remotes.size())
    return false;
  lp.enabled = true;
  return true;
}

// The Source Port ends from inside the game library's frames (an exit cannot unwind through them):
// this program's exit sequence, set up once the renderer exists.
static std::function<void(int)> g_source_shutdown;
static void source_shutdown(int code) { if (g_source_shutdown) g_source_shutdown(code); }

static int melee_main(int argc, char** argv) {
  for (int i = 1; i < argc; ++i)
    if (std::strcmp(argv[i], "--version") == 0) { std::printf("%s\n", MELEE_PORT_VERSION); return 0; }
  // The engine (Settings > Game > Engine, or --engine): the Recomp (the translated game) or Native
  // (the Source Port: melee_game.dll, the decomp built natively). Both are in this program; the choice
  // is made after the settings and the launcher, so the console's addresses the Source Port needs are
  // held from before main until then (source_host.cpp).
  bool native_engine = false;
  std::string engine_arg;
  TimerResolution timer_resolution;
  raise_process();

  host::Options& o = host::options;
  app::Settings settings;
  std::string settings_path = "settings.ini";
  bool automated = false, load_settings_anyway = false;
  for (int i = 1; i < argc; ++i) {   // what decides how the rest is read
    const std::string a = argv[i];
    if (a == "--hidden" || a == "--headless") automated = true;
    else if (a == "--load-settings") load_settings_anyway = true;
    else if (a == "--settings-path" && i + 1 < argc) settings_path = argv[++i];
    else if (a == "--log-file" && i + 1 < argc) o.log_file = argv[++i];
  }
  settings.video.settings_path = settings_path;
  // A first start opens fullscreen on the main display; settings.ini keeps whatever is picked after.
  if (!automated) settings.video.fullscreen = true;
  // Automated runs (the determinism checks) start from the defaults: a player's settings must not
  // change what they measure. Their volume is 0 unless asked for.
  if (!automated || load_settings_anyway) app::load_settings(settings_path, settings);
  else settings.volume = 0;
  gx::RenderOptions& gfx = settings.video;

  std::string lab_part;
  bool headless = false, hidden = false, scripted = false, allow_matchmaking = false, sys_dir_given = false, replay_given = false;
  bool skip_launcher = false;
  std::string state_log_path, replay_path;
  // The launcher runs before boot with every page, and the disc chosen once is remembered. The launcher
  // over the running game (the game in its preview window, a disc prompt every start) is kept for
  // later behind --live-launcher or kLiveLauncher.
  constexpr bool kLiveLauncher = false;
  bool full_launcher = !kLiveLauncher;
  std::string launcher_page;
  std::string sysgen_user_dir, sysgen_data_dir;
  app::ScreenshotOptions shots;   // --screenshot (test runs: the game's picture as PNG files)
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    auto next = [&]() -> const char* { if (i + 1 >= argc) { usage(); std::exit(2); } return argv[++i]; };
    if (a == "--iso") settings.iso = next();
    else if (a == "--settings-path" || a == "--log-file") next();   // read above
    else if (a == "--load-settings") {}
    else if (a == "--play") skip_launcher = true;
    else if (a == "--launcher-page") launcher_page = next();
    else if (a == "--live-launcher") full_launcher = false;
    else if (a == "--hidden") hidden = true;
    else if (a == "--headless") headless = true;
    else if (a == "--fast") o.fast = true;
    else if (a == "--frames") o.frames = (uint32_t)std::strtoul(next(), nullptr, 0);
    else if (a == "--screenshot") shots.folder = next();
    else if (a == "--screenshot-every") shots.every = (uint32_t)std::strtoul(next(), nullptr, 0);
    else if (a == "--screenshot-at") {
      for (const char* p = next(); *p;) {
        char* end = nullptr;
        const unsigned long n = std::strtoul(p, &end, 0);
        if (end == p) break;
        shots.at.push_back((uint32_t)n);
        p = *end == ',' ? end + 1 : end;
      }
    }
    else if (a == "--state-trace") o.state_trace = next();
    else if (a == "--state-digest") o.state_digest = next();
    else if (a == "--time-base") o.time_base = std::strtoull(next(), nullptr, 0);
    else if (a == "--rng-seed") { o.rng_seed = (uint32_t)std::strtoul(next(), nullptr, 0); o.rng_seed_set = true; }
    else if (a == "--script") {
      if (!host::input_load_script(next())) { std::fprintf(stderr, "cannot load input script\n"); return 1; }
      scripted = true;
    }
    else if (a == "--input-log") o.input_log = next();
    else if (a == "--audio-dump") o.audio_dump = next();
    else if (a == "--hang-watch") o.hang_watch = std::atof(next());
    else if (a == "--trace-calls") o.trace_calls = true;
    else if (a == "--quiet") o.quiet = true;
    else if (a == "--trace-func") {
      const char* spec = next();
      const char* colon = std::strchr(spec, ':');
      uint32_t addr = (uint32_t)std::strtoul(spec, nullptr, 16);
      const uint32_t limit = colon ? (uint32_t)std::strtoul(colon + 1, nullptr, 10) : 40u;
      if (!addr) {
        const std::string name(spec, colon ? (size_t)(colon - spec) : std::strlen(spec));
        for (size_t k = 0; k < guest::name_table_count; ++k)
          if (name == guest::name_table[k].name) { addr = guest::name_table[k].addr; break; }
      }
      if (!addr) { std::fprintf(stderr, "unknown function %s\n", spec); return 2; }
      ppc::add_trace_func(addr, limit);
    }
    else if (a == "--sys-dir") { o.sys_dir = next(); sys_dir_given = true; }
    else if (a == "--sysgen-data-dir") sysgen_data_dir = next();
    else if (a == "--user-dir") settings.user_dir = next();
    else if (a == "--replay-dir") settings.replay_dir = next();
    else if (a == "--card-dir") settings.card_dir = next();
    else if (a == "--lab-part") lab_part = next();   // tests: replay|first frame|last frame|port 1-4|0 or 1 (the opponent stands still): straight into the Lab
    else if (a == "--replay") { replay_path = next(); slippi::playback::set_replay(replay_path); replay_given = true; }   // the playback build plays this .slp
    else if (a == "--state-log") state_log_path = next();
    else if (a == "--shader-cache") gfx.shader_cache = next();
    else if (a == "--backend") {
      const std::string v = next();
      if (v == "d3d11" || v == "dx11") gfx.api = gx::RenderApi::D3D11;
      else if (v == "d3d12" || v == "dx12") gfx.api = gx::RenderApi::D3D12;
      else if (v == "vulkan" || v == "vk") gfx.api = gx::RenderApi::Vulkan;
      else { std::fprintf(stderr, "--backend vulkan|d3d12|d3d11\n"); return 2; }
    }
    else if (a == "--window") {
      if (std::sscanf(next(), "%dx%d", &gfx.window_w, &gfx.window_h) != 2 || gfx.window_w < 320 || gfx.window_h < 240) { usage(); return 2; }
      gfx.window_pinned = true;
    }
    else if (a == "--fullscreen") gfx.fullscreen = true;
    else if (a == "--vsync") gfx.vsync = true;
    else if (a == "--no-vsync") gfx.vsync = false;
    else if (a == "--scale") { const std::string v = next(); gfx.efb_scale = v == "auto" ? 0 : std::clamp(std::atoi(v.c_str()), 1, 8); }
    else if (a == "--msaa") { const int n = std::atoi(next()); gfx.msaa = n >= 8 ? 8 : n >= 4 ? 4 : n >= 2 ? 2 : 1; }
    else if (a == "--ssaa") gfx.ssaa = std::clamp(std::atoi(next()), 1, 4);
    else if (a == "--anisotropy") gfx.anisotropy = std::clamp(std::atoi(next()), 1, 16);
    else if (a == "--shaders") { const std::string v = next(); gfx.shader_mode = v == "original" ? 0 : v == "uber" ? 1 : 2; }
    else if (a == "--aspect") {
      const std::string v = next();
      gfx.aspect = v == "auto" ? gx::AspectMode::Auto : v == "73:60" || v == "native" ? gx::AspectMode::Native
                 : v == "4:3" ? gx::AspectMode::Force4_3 : v == "16:9" ? gx::AspectMode::Force16_9
                 : v == "stretch" ? gx::AspectMode::Stretch : (gx::AspectMode)-1;
      if ((int)gfx.aspect < 0) { std::fprintf(stderr, "--aspect auto|73:60|4:3|16:9|stretch\n"); return 2; }
    }
    else if (a == "--widescreen") gfx.widescreen = true;
    else if (a == "--pal-stock-icons") settings.pal_stock_icons = true;
    else if (a == "--no-screen-shake") settings.no_screen_shake = true;
    else if (a == "--lagless-fod") settings.lagless_fod = true;
    // The Lossless adapter's lag test (Source Port): develop mode, boot to the character select, rumble
    // when it loads, X white / A black background (shim/mu_lagtest.c), and no memory card in slot A, so
    // the test's own rules apply and the player's saves are never touched (source_host.cpp). The game
    // reads MELEE_LAG_TEST; MELEE_LAG_TEST_KEEP_CARD=1 keeps the card for test runs.
    else if (a == "--lag-test") _putenv_s("MELEE_LAG_TEST", "1");
    else if (a == "--engine") {
      engine_arg = next();
      if (engine_arg != "native" && engine_arg != "recomp") { std::fprintf(stderr, "--engine native|recomp\n"); return 2; }
    }
    else if (a == "--volume") settings.volume = std::clamp(std::atoi(next()), 0, 100);
    else if (a == "--music") settings.music = std::clamp(std::atoi(next()), 0, 100);
    else if (a == "--online-delay") settings.delay = std::clamp(std::atoi(next()), 1, 9);
    else if (a == "--chat") { const std::string v = next(); settings.chat = v == "off" ? 2 : v == "direct" ? 1 : 0; }
    else if (a == "--allow-matchmaking") allow_matchmaking = true;
    else if (a == "--netplay-port") slippi::Matchmaking::forced_port = (uint16_t)std::atoi(next());
    else if (a == "--local-peer") {
      if (!parse_local_peer(next())) { std::fprintf(stderr, "--local-peer idx:port:ip:port[,ip:port[,ip:port]] (2-4 players, idx < players)\n"); return 2; }
    }
    else if (a == "--test-stage") {
      const int stage = std::atoi(next());
      // The tournament stages only: Pokemon Stadium, Yoshi's Story, Fountain of Dreams, Final
      // Destination, Battlefield, Dream Land.
      if (stage != 0x2 && stage != 0x3 && stage != 0x8 && stage != 0x1C && stage != 0x1F && stage != 0x20) {
        std::fprintf(stderr, "--test-stage takes a tournament stage id (2, 3, 8, 28, 31 or 32)\n");
        return 2;
      }
      slippi::Matchmaking::local_peer.test_stage = stage;
    }
    else { usage(); return 2; }
  }
  if (slippi::Matchmaking::local_peer.test_stage >= 0 && !slippi::Matchmaking::local_peer.enabled) {
    std::fprintf(stderr, "--test-stage requires --local-peer\n");
    return 2;
  }
  // Automated runs stay off Slippi's servers unless a test asks for them.
  if ((hidden || headless || scripted) && !allow_matchmaking) slippi::Matchmaking::server_allowed = false;

  // Slippi's Sys folder: the build puts it beside the program (Sys, or SysPlayback for replays).
  // SysPlayback comes only with the playback build (melee_port_playback); without it a replay uses Sys,
  // which has Slippi's injection lists for the Native engine's replays (CMakeLists.txt). Before, a
  // --replay with no SysPlayback beside the program fell back to a folder that doesn't exist and
  // stopped at start ("missing delta manifest entry").
  if (!sys_dir_given) {
    wchar_t module[MAX_PATH]{};
    if (GetModuleFileNameW(nullptr, module, MAX_PATH)) {
      const std::filesystem::path dir = std::filesystem::path(module).parent_path();
      std::error_code ec;
      std::filesystem::path beside = dir / (replay_given ? L"SysPlayback" : L"Sys");
      if (replay_given && !std::filesystem::is_directory(beside, ec)) beside = dir / L"Sys";
      if (std::filesystem::is_directory(beside, ec)) o.sys_dir = beside.u8string();
    }
  }
  o.iso = settings.iso;
  if (!settings.replay_dir.empty()) o.replay_dir = settings.replay_dir;
  if (!settings.card_dir.empty()) o.card_dir = settings.card_dir;
  o.volume = settings.volume;
  // A hidden test run must not take the GameCube adapter from a game the player has open (WinUSB is exclusive).
  o.no_gc_adapter = automated || std::getenv("MELEE_NO_GC_ADAPTER") != nullptr;
  g_crash_dialog = !automated;
  SetUnhandledExceptionFilter(crash_filter);
  host::set_die_hook(die_report);

  // What the settings decide outside the renderer. Applied again after the launcher, which may have
  // changed them.
  auto apply_settings = [&] {
    // Slippi's optional codes, before the game loads its code table.
    gecko::option_widescreen = gfx.widescreen;
    gecko::option_lagless_fod = settings.lagless_fod;
    gecko::option_pal_stock_icons = settings.pal_stock_icons;
    gecko::option_no_screen_shake = settings.no_screen_shake;
    gecko::option_freeze_fd = settings.freeze_fd;
    gecko::option_center_2p_hud = settings.center_2p_hud;
    gecko::option_flash_red_lcancel = settings.flash_red_lcancel;
    gecko::option_friendly_indicators = settings.friendly_indicators;
    slippi::jukebox::set_user_volume(settings.music);
    host::g_rumble_enabled.store(settings.rumble);
    cosmetics_host::set_show_others(settings.other_skins != 0);
    source_port::set_css_style(settings.css_style == 1, settings.css_pose);
    host::g_background_input = settings.background_input;
    auto& online = slippi::online::config();
    online.delay = settings.delay;
    online.auto_delay = settings.auto_delay;
    online.chat = settings.chat;
    online.spectator = settings.spectator;
    online.spectator_port = settings.spectator_port;
    online.input_suggestions = settings.input_suggestions;
    online.ping_display = settings.ping_display;
    host::late_read::set_enabled(settings.variable_delay);
    host::early_input::set_enabled(settings.early_inputs);
    host::offline_delay::set_frames(settings.offline_delay);
    gx::reflex_set_mode(settings.reflex);
    phillip_ai::configure(settings.ai_models, settings.ai_names);
    if (!settings.user_dir.empty()) { online.user_dir = settings.user_dir; sysgen_user_dir = settings.user_dir; }
    o.volume = settings.volume;
  };
  apply_settings();
  // The character select's window sets who plays a CPU (Native): into the settings, the file written off the game's thread.
  phillip_menu::set_save([&settings, settings_path](int port, const std::string& model, const std::string& name) {
    settings.ai_models[port] = model;
    settings.ai_names[port] = name;
    phillip_ai::configure(settings.ai_models, settings.ai_names);
    phillip_menu::post([copy = settings, settings_path] { app::save_settings(settings_path, copy); });
  });
  app::apply_controls(settings);   // ports and bindings, before any controller is read

  // The launcher runs for a player: not for tests, replays, or a restart that goes straight to play.
  const bool interactive = !automated && !headless && !hidden && !scripted;
  const bool show_launcher = interactive && !replay_given && !skip_launcher;
  // A downloaded release goes in here, before the window, the disc or the game library: then this program starts again.
  if (show_launcher && online::update::at_start(MELEE_BUILD)) return 0;
  // A start without a disc image asks for one; after that it is remembered (the Disc page changes it).
  // The live launcher asks every start (the last one already in the box), not on a restart it made.
  auto file_exists = [](const std::string& p) { std::error_code ec; return !p.empty() && std::filesystem::is_regular_file(std::filesystem::u8path(p), ec); };
  const bool live_launcher = show_launcher && !full_launcher;
  const bool ask_disc = live_launcher && launcher_page.empty();
  if (ask_disc || (interactive && !file_exists(o.iso))) {
    const std::string picked = launcher::pick_disc(nullptr, file_exists(o.iso) ? o.iso : std::string());
    if (picked.empty()) return 0;
    if (picked != settings.iso || picked != o.iso) {
      o.iso = settings.iso = picked;
      app::save_settings(settings_path, settings);
    }
  }
  if (o.iso.empty()) { usage(); return 2; }
  if (!host::disc_open(o.iso)) {
    std::fprintf(stderr, "cannot open ISO %s\n", o.iso.c_str());
    if (interactive) {
      const std::string text = "The disc image could not be opened:\n" + o.iso + "\n\nChoose your Melee NTSC 1.02 disc image next time the game starts.";
      MessageBoxA(nullptr, text.c_str(), "Melee", MB_OK | MB_ICONERROR);
      settings.iso.clear();
      app::save_settings(settings_path, settings);
    }
    return 1;
  }
  host::prepare_sys_assets(sysgen_user_dir, sysgen_data_dir);
  cosmetics_host::start(std::filesystem::path(settings_path).parent_path().string());   // the player's skins, beside settings.ini
  // A skin's portrait is its own model in its vanilla portrait's pose, drawn by the launcher's fighter model off the screen.
  cosmetics::match::set_portrait_maker([](const std::function<bool(const char*, std::vector<uint8_t>&)>& disc_file, int subject, int costume) {
    launcher::FighterFiles files;
    files.disc_file = disc_file;
    files.dol_read = [](uint32_t address, void* dst, uint32_t size) { return host::dol_data_read(address, dst, size); };
    return launcher::studio_portrait(files, subject, costume);
  });
  // A session played only on a controller must not let the display sleep.
  if (!hidden) SetThreadExecutionState(ES_CONTINUOUS | ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED);

  {
    std::wstring title = L"Melee  |  ";
    for (const char* c = MELEE_PORT_VERSION; *c; ++c) title += (wchar_t)(unsigned char)*c;
    host::window_title_base() = title;
  }
  // CRT mode: the CRT is switched (and frame delay calibrated) before the window opens; the renderer
  // then goes on the CRT's GPU and covers its mode. The player's own video settings stay as saved.
  app::CrtStart crt, flat;
  if (interactive && !replay_given && !headless) crt = app::crt_start(settings.crt, "");
  // The renderer's options: the player's video settings, with what CRT mode decides itself. Also used
  // when the renderer is made again while the game runs (reconfigure, below).
  auto render_for = [&gfx, &settings](const app::CrtStart& crt) {
    gx::RenderOptions render = gfx;
    gx::osd::set_output(crt.active, crt.active && !settings.crt.interlaced);   // the ping display's font and place
    if (crt.active && crt.mister) {
      // Groovy MiSTer output: the game's own 640x480 is read back and streamed; the window stays as the
      // player set it (any GPU, any size) and never waits for this PC's display.
      render.efb_scale = 1;
      render.msaa = 1; render.ssaa = 1;
      render.vsync = false;                         // frame delay places every send, on the MiSTer's beam
    } else if (crt.active) {
      // The saved renderer: Vulkan (render passes on CRT Emudriver's Vulkan 1.1) or Direct3D 11.
      render.crt = true;
      render.adapter_luid_set = true;
      render.adapter_luid_low = crt.luid_low;
      render.adapter_luid_high = crt.luid_high;
      render.efb_scale = 1;                         // the game's own 640x480
      render.msaa = 1; render.ssaa = 1;
      render.aspect = gx::AspectMode::Stretch;      // 640 stretched over the mode's 2560, 480 lines on 480
      render.vsync = false;                         // frame delay places every flip
      render.fullscreen = true; render.exclusive_fullscreen = false;
      render.window_w = crt.width; render.window_h = crt.height;
    }
    // The CRT beam simulator is for flat panels: on a real CRT, or the MiSTer's, the tube scans itself.
    if (crt.active) render.beam_sim = false;
    render.beam_frame_delay = settings.display_pacing == 2 || (settings.display_pacing == 1 && settings.vrr_frame_delay);
    render.beam_console_rate = settings.display_pacing == 1 && settings.vrr_frame_delay;
    return render;
  };
  // Off on a display it cannot run on, so the Sync row works as without it. Asked once the window is on its display.
  auto beam_fits = [](gx::RenderOptions& render) {
    const double hz = host::window_refresh_rate();
    if (!render.beam_sim || gx::beam_frames_per_hz(hz) > 0) return;
    render.beam_sim = false;
    host::log("display: CRT beam simulator off: %.3f Hz is not a whole multiple (2 to 16 times) of 60 Hz", hz);
  };
  gx::RenderOptions render = render_for(crt);
  std::unique_ptr<gx::Backend> backend;
  void* hwnd = nullptr;
  if (!headless) {
    gx::vulkan_set_shader_cache(render.shader_cache);
    if (render.api == gx::RenderApi::Vulkan && !gx::vulkan_available()) {
      host::log("vulkan: not usable on this system; starting on Direct3D 11");
      gfx.api = render.api = gx::RenderApi::D3D11;
    }
    hwnd = host::window_create(render.window_w, render.window_h, host::window_title_base().c_str(), !hidden);
    if (crt.active) app::crt_place_window(hwnd);
    // Flat panels: VRR presents every frame at once (the display follows them); frame delay is the CRT
    // path's beam-timed frame delay on the window's own 60 Hz display (crt_mode.h flat_pacing_start).
    // The beam simulator times the frames itself, on the game's own clock (beam_pacer.h, beam_presenter.h).
    beam_fits(render);
    if (!crt.active && !render.beam_sim && interactive && !replay_given) {
      if (settings.display_pacing == 1 && settings.vrr_frame_delay) {
        flat = app::vrr_pacing_start(hwnd, false, render.beam_flip_us);
        render.vsync = false;   // the VRR screen waits for each flip
      } else if (settings.display_pacing == 1) {
        render.vsync = false;
        host::log("display: VRR pacing: every frame is presented the moment it is finished (G-Sync or FreeSync shows it without tearing)");
      } else if (settings.display_pacing == 2) {
        flat = app::flat_pacing_start(hwnd, false, render.beam_flip_us);
        if (flat.active) render.vsync = false;   // frame delay places every flip
      } else if (render.vsync) {
        app::vsync_pacing_start(hwnd);   // each frame starts on the display's blank, before its input is read
      }
    }
    if (render.fullscreen && !render.exclusive_fullscreen) host::window_set_fullscreen(true);
    backend.reset(gx::create_render_backend(hwnd, render.window_w, render.window_h, render));
    host::window_set_resize_callback([renderer = backend.get()](int w, int h) { gx::render_resize(renderer, w, h); });
    host::g_has_window = true;
  }
  host::disc_prefetch_wait();
  gx::osd::load_font();
  gx::init(backend.get());
  // NVIDIA Reflex runs on the renderer unless something else times each frame (CRT mode, flat-panel
  // frame delay, the beam simulator); off or on is the setting (applied live above).
  gx::reflex_allow(backend && !crt.active && !flat.active && !render.beam_sim ? backend.get() : nullptr);
  if (backend) launcher::load_sounds();   // before the output opens; the in-game menu's and the clip notice's too
  host::audio_set_buffering(gfx.audio_mode, gfx.audio_buffer_ms);
  host::audio_set_device(gfx.audio_device.c_str());
  host::audio_set_remember(!hidden);   // test runs use the remembered Auto buffer but never save to it
  host::audio_open(o.volume, o.audio_dump.empty() ? nullptr : o.audio_dump.c_str(), !headless);
  if (crt.active || flat.active) app::crt_begin_pacing();   // the launcher's frames follow the beam too
  if (backend) app::screenshot_start(shots);   // after CRT pacing: off when that owns the frame tap
  launcher::set_lab_part(source_port::lab_part);   // the replay timeline: into Training CE's Lab
  if (show_launcher && full_launcher && backend) {
    online::update::launcher_opened(settings.auto_update);   // looks for a release while the launcher is open, never in a game
    const launcher::Result chosen = launcher::run(settings, settings_path, hwnd, launcher_page, MELEE_PORT_VERSION, crt.status);
    online::update::launcher_closed();
    if (chosen.outcome == launcher::Outcome::Quit) {
      app::save_settings(settings_path, settings);
      app::crt_stop();
      host::audio_close();
      host::set_process_ending();
      backend.reset();
      host::window_destroy();
      host::end_process(0);
    }
    if (chosen.outcome == launcher::Outcome::Restart) {
      app::save_settings(settings_path, settings);
      app::crt_stop();
      host::audio_close();   // an exclusive device must be free for the new process
      host::set_process_ending();
      backend.reset();
      launcher::relaunch(chosen.page);
    }
    app::save_settings(settings_path, settings);
    apply_settings();
    host::audio_set_volume(o.volume);
    // The game starts from a clean command processor; the launcher's guest memory is already freed.
    gx::init(backend.get());
  }
  // Settings > Video and CRT changed in a menu while the game runs (the in-game menu, the launcher
  // over the game): the renderer and CRT mode are made again with them (the sound output by itself, host::audio_poll),
  // between two frames, with the game's drawing state kept (the game draws everything again each
  // frame; only EFB copies the renderer held are made anew). False: the GX state is mid-command, so
  // the next frame tries again. Only the disc and the engine still need the program started again.
  auto video_key = [](const app::Settings& s) {
    const gx::RenderOptions& v = s.video;
    std::ostringstream k;
    k << (int)v.api << ' ' << v.fullscreen << ' ' << v.exclusive_fullscreen << ' ' << v.window_w << 'x' << v.window_h << ' '
      << v.vsync << ' ' << v.efb_scale << ' ' << (int)v.aspect << ' ' << v.widescreen << ' ' << v.msaa << ' ' << v.anisotropy << ' '
      << v.shader_mode << ' ' << s.display_pacing << ' ' << s.vrr_frame_delay << " beam " << v.beam_sim << ' ' << v.beam_gain_pct << ' ' << v.beam_gamma << ' ' << v.beam_scan << ' '
      << v.beam_pos_pct << ' ' << v.beam_timing << ' ' << v.beam_lcd << ' ' << v.deflicker;
    return k.str();
  };
  auto crt_key = [](const app::Settings& s) {   // what crt_start reads; the hidden lines, flip wait and budget apply live (crt_tune)
    const app::CrtSettings& c = s.crt;
    std::ostringstream k;
    k << c.enabled << ' ' << c.interlaced << ' ' << c.display << ' ' << c.monitor << ' ' << c.super_width << ' ' << c.h_size << ' '
      << c.h_shift << ' ' << c.v_shift << ' ' << c.output << ' ' << c.mister_host << ' ' << c.mister_lz4;
    return k.str();
  };
  std::string applied_video = video_key(settings), applied_crt = crt_key(settings);
  bool reconfigure_due = false;   // the last try found the GX state mid-command
  auto reconfigure = [&]() -> bool {
    const bool crt_changed = crt_key(settings) != applied_crt;
    const bool video_changed = crt_changed || video_key(settings) != applied_video;
    // Flip timing (Motion clarity) applies while frame delay runs: no new renderer.
    static int applied_flip_us = settings.video.beam_flip_us;
    if (settings.video.beam_flip_us != applied_flip_us) {
      applied_flip_us = settings.video.beam_flip_us;
      if (flat.active) app::flat_pacing_tune(applied_flip_us);
    }
    if (!video_changed) return true;
    if (!backend) {   // no window (a headless run): nothing to make again
      applied_video = video_key(settings); applied_crt = crt_key(settings);
      return true;
    }
    const std::shared_ptr<gx::SavedState> state = gx::save_state();
    if (!state) return false;
    const bool threaded = gx::threaded();
    gx::set_threaded(false);   // the GX thread done with the renderer
    if (video_changed) {
      host::log("settings: %s changed in the game: making the renderer%s again", crt_changed ? "CRT mode" : "video",
                crt_changed ? " and CRT mode" : "");
      gx::reflex_allow(nullptr);
      host::window_set_resize_callback([](int, int) {});
      backend.reset();   // leaves exclusive fullscreen and lets go of the window
      const bool was_crt = crt.active && !crt.mister;
      if (crt_changed || flat.active) { app::crt_stop(); flat = app::CrtStart{}; }
      app::vsync_pacing_stop();
      if (crt_changed) crt = app::crt_start(settings.crt, "");
      gx::RenderOptions next = render_for(crt);
      if (next.api == gx::RenderApi::Vulkan && !gx::vulkan_available()) {
        host::log("vulkan: not usable on this system; Direct3D 11 instead");
        gfx.api = next.api = gx::RenderApi::D3D11;
      }
      // The window: covering the CRT's mode on the CRT, else as the player set it. Coming off the CRT it
      // goes back to the main display.
      if (crt.active && !crt.mister) {
        host::window_set_fullscreen(false);
        app::crt_place_window(hwnd);
      } else {
        if (was_crt || !next.fullscreen || next.exclusive_fullscreen) host::window_set_fullscreen(false);
        if (was_crt) SetWindowPos((HWND)hwnd, nullptr, 64, 64, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        if (!next.fullscreen || next.exclusive_fullscreen) host::window_set_client_size(next.window_w, next.window_h);
      }
      beam_fits(next);
      if (!crt.active && !next.beam_sim) {   // flat-panel pacing, as at start
        if (settings.display_pacing == 1 && settings.vrr_frame_delay) {
          flat = app::vrr_pacing_start(hwnd, false, next.beam_flip_us);
          next.vsync = false;
        } else if (settings.display_pacing == 1) {
          next.vsync = false;
          host::log("display: VRR pacing: every frame is presented the moment it is finished (G-Sync or FreeSync shows it without tearing)");
        } else if (settings.display_pacing == 2) {
          flat = app::flat_pacing_start(hwnd, false, next.beam_flip_us);
          if (flat.active) next.vsync = false;   // frame delay places every flip
        } else if (next.vsync) {
          app::vsync_pacing_start(hwnd);
        }
      }
      if (next.fullscreen && !next.exclusive_fullscreen) host::window_set_fullscreen(true);
      backend.reset(gx::create_render_backend(hwnd, next.window_w, next.window_h, next));
      host::window_set_resize_callback([renderer = backend.get()](int w, int h) { gx::render_resize(renderer, w, h); });
      gx::init(backend.get());
      gx::restore_state(*state);
      gx::reflex_allow(!crt.active && !flat.active && !next.beam_sim ? backend.get() : nullptr);
      if (crt.active || flat.active) app::crt_begin_pacing();
      render = next;
    }
    if (threaded) gx::set_threaded(true);
    applied_video = video_key(settings); applied_crt = crt_key(settings);
    return true;
  };
  arm_test_crash(automated);
  host::log("settings: %s, internal resolution %s, vsync %s, %s, online delay %d",
            gfx.api == gx::RenderApi::D3D11 ? "D3D11" : gfx.api == gx::RenderApi::D3D12 ? "D3D12" : "Vulkan",
            gfx.efb_scale ? ("x" + std::to_string(gfx.efb_scale)).c_str() : "auto", gfx.vsync ? "on" : "off",
            gfx.exclusive_fullscreen ? "exclusive fullscreen" : gfx.fullscreen ? "borderless fullscreen" : "windowed", settings.delay);

  // The engine. Native takes the console's addresses now; the Recomp gives them back. A replay given to
  // Native is played and checked frame by frame against what the original game recorded (source_host.cpp).
  {
    const std::string engine = !engine_arg.empty() ? engine_arg : settings.engine;
    native_engine = engine == "native";
    if (native_engine && replay_given) {
      source_port::set_replay(replay_path);
      if (!state_log_path.empty())
        host::log("state log: --state-log is the Recomp's; on Native the replay check (\"replay check:\" lines) compares every frame");
    }
    if (native_engine) {
      if (!source_port::reserve_memory()) {   // it has told the player why
        app::crt_stop();
        host::audio_close();
        host::set_process_ending();
        host::end_process(1);
      }
    } else {
      if (std::getenv("MELEE_LAG_TEST")) host::log("lag test: --lag-test runs on the Native engine only; ignored on the Recomp");
      source_port::release_reservations();
    }
    host::log("engine: %s", native_engine ? "Native (the Source Port, melee_game.dll)" : "Recomp (the translated game)");
  }
  if (!native_engine) {   // the recomp's translated game: its dispatch, hooks, and the console's boot
    ppc::init_dispatch();
    install_rng_seed_hook();
    host::install_audio_pacing();
    phillip_ai::install();   // Phillip's AI on a port: the match-start hooks (it plays only when the AI page sets a port)
    cosmetics_host::install();   // the players' own skins, as a match's files are loaded
    host::install_console_clock();
    host::boot_setup();
  }
  // The GX FIFO is always decoded and drawn on a thread of its own, beside the game (gx_core.h), in every
  // output mode: on the game's thread, heavy scenes (the 4-player results screen: ~17 ms of game code
  // plus ~16 ms of decode and submit) ran past 16.7 ms and the game fell to 30 fps.
  {
    if (backend && !automated) {
      gx::set_wait_hook(host::window_answer_sent);
      gx::set_threaded(true);
    }
  }
  // The launcher over the game, and the menu in a fight: the menu buttons on any controller open them
  // between two frames. Outside a fight the launcher runs over the game, which goes on behind it (in
  // its preview window); in a fight the game waits under the in-game menu instead. Never during an
  // online match (the others cannot wait); in the online lobby it closes on its own once everyone has
  // locked in. The launcher opens by itself at the first frame after boot.
  // On Native (the Source Port): the in-game menu, from the menu buttons, everywhere. The launcher over
  // the game hooks the recomp's game code, so it is Recomp-only for now: on Native the menu buttons open
  // the in-game menu in the menus too. The rows in Melee's own Options and Data menus are on both: the
  // Recomp's are hooked here (options_entry.h); Native's are in the game library (mn/mnmain.c), shown
  // when this session has the in-game menu (source_port::set_menu_rows).
  if (interactive && !replay_given && backend) {
    if (!native_engine) {
      preview::install();
      options_entry::install();   // Options > Port Settings opens this menu
    } else {
      source_port::set_menu_rows(true);
    }
    host::input_take_menu_request();   // a press during the launcher does not count
    host::input_set_menu_buttons(settings.menu_mask());
    online::lobby::service::set_phillip_host(phillip_menu::room_ai);   // his AIs, for the rooms' matches he plays on this PC
    online::lobby::service::set_idle_clock(host::input_idle_seconds);   // the lobby's idle mark (Away)
    host::input_set_clip_buttons(settings.clip_mask());
    // Settings changed in a menu: into effect now.
    auto apply_now = [&] {
      apply_settings();
      host::audio_set_volume(o.volume);
      host::input_set_menu_buttons(settings.menu_mask());
      host::input_set_clip_buttons(settings.clip_mask());
      slippi::request_fod_reflections(!settings.lagless_fod);
    };
    // A setting that needs the renderer or the CRT mode again: this program starts again with it.
    auto restart = [&](const std::string& page) {
      app::save_settings(settings_path, settings);
      app::crt_stop();
      host::audio_close();   // an exclusive device must be free for the new process
      host::set_process_ending();
      gx::set_threaded(false);
      backend.reset();
      launcher::relaunch(page);
    };
    static launcher::LiveOptions live;
    live.settings = &settings;
    live.settings_path = settings_path;
    live.hwnd = hwnd;
    live.version = MELEE_PORT_VERSION;
    live.crt_status = crt.status;
    live.apply = apply_now;
    // Native's Options > Sound has the audio settings too (the volume at once, the output a moment after its last change).
    if (native_engine) {
      sound_menu::Link sound;
      sound.get = [&settings](int k) {
        return k == sound_menu::Volume ? settings.volume : k == sound_menu::Output ? std::clamp(settings.video.audio_mode, 0, 2)
             : k == sound_menu::Buffer ? settings.video.audio_buffer_ms
             : k == sound_menu::Voices ? settings.voices : settings.replay_audio;
      };
      sound.set = [&settings, apply_now](int k, int value) {
        if (k == sound_menu::Volume) { settings.volume = value; apply_now(); }
        else if (k == sound_menu::Output) settings.video.audio_mode = value;
        else if (k == sound_menu::Buffer) settings.video.audio_buffer_ms = value;
        else if (k == sound_menu::Voices) settings.voices = std::clamp(value, 0, 2);
        else settings.replay_audio = value;
      };
      sound.device = [&settings] { return settings.video.audio_device; };
      sound.set_device = [&settings](const std::string& id) { settings.video.audio_device = id; };
      sound.post = phillip_menu::post;   // the menus' thread for files and lists
      sound.save = [&settings, settings_path] {
        phillip_menu::post([copy = settings, settings_path] { app::save_settings(settings_path, copy); });
      };
      sound_menu::link(std::move(sound));
      // And its Options > Video, the video and CRT settings: tried in place (reconfigure), kept or undone.
      video_menu::Link video;
      video.window = hwnd;
      video.crt_available = app::crt_available();
      video.get = [&settings](int k) { return app::video_value(settings, k); };
      video.set = [&settings](int k, int value) { app::set_video_value(settings, k, value); };
      video.sizes = [&gfx] { return app::window_sizes(gfx); };
      video.remember = [&settings] { return app::remember_video(settings); };
      video.live = [&settings, &crt, &flat, apply_now] {
        apply_now();
        if (crt.active) app::crt_tune(settings.crt);
        if (flat.active) app::flat_pacing_tune(settings.video.beam_flip_us);
      };
      video.save = [&settings, settings_path] {
        phillip_menu::post([copy = settings, settings_path] { app::save_settings(settings_path, copy); });
      };
      video.timing = [&settings, &crt, &flat, &render] {
        video_menu::Timing t;
        t.timed = crt.active || flat.active;
        t.crt = !crt.active ? 0 : crt.mister ? 2 : 1;
        t.beam = render.beam_sim ? gx::beam_frames_per_hz(host::window_refresh_rate()) : 0;
        app::CrtLive l;
        if (t.timed && app::crt_live(&l)) {
          t.late = l.late; t.torn = l.visible_tears; t.tear_line = l.last_tear_line; t.tear_lines = l.active_lines;
        }
        t.crt_mode = settings.crt.enabled ? crt.status : flat.status;
        return t;
      };
      video.reset = [&crt, &flat] { if (crt.active || flat.active) app::crt_reset_stats(); };
      video.find_misters = app::crt_find_misters;
      video.mister = [&settings] { return settings.crt.mister_host; };
      video.set_mister = [&settings](const std::string& host) { settings.crt.mister_host = host; };
      video.post = phillip_menu::post;
      video_menu::link(std::move(video));
      // And its Options > Controllers, Melee's Rumble with the controllers' settings beside it.
      app::controllers_menu::Link pads;
      pads.settings = &settings;
      pads.apply = apply_now;
      pads.save = [&settings, settings_path] {
        phillip_menu::post([copy = settings, settings_path] { app::save_settings(settings_path, copy); });
      };
      app::controllers_menu::link(std::move(pads));
      // And the online settings, on its Online Play > Settings and Options > Online.
      app::online_menu::Link online;
      online.settings = &settings;
      online.apply = apply_now;
      online.save = [&settings, settings_path] {
        phillip_menu::post([copy = settings, settings_path] { app::save_settings(settings_path, copy); });
      };
      online.post = phillip_menu::post;
      online.yougame = [settings_path] { launcher::yougame_ready(settings_path); };
      online.show_code = [hwnd] { launcher::yougame_show_code(hwnd); };
      app::online_menu::link(std::move(online));
    }
    launcher::corner_options(live);   // Training + live view (the lobby)
    static bool open_at_boot = false;
    static std::string boot_page;
    open_at_boot = live_launcher;
    boot_page = launcher_page;
    const bool live_over_game = live_launcher && !native_engine;
    if (native_engine) open_at_boot = false;   // its launcher ran before the game
    host::set_pause_hook([&, apply_now, restart, live_over_game] {
      if (!native_engine) preview::tick();
      // The sound output: the settings' (any menu's change), or Windows' own when it moved. A moment after the last change.
      host::audio_want(gfx.audio_mode, gfx.audio_buffer_ms, gfx.audio_device.c_str());
      host::audio_poll();
      if (video_menu::restart_due()) reconfigure_due = true;
      if (reconfigure_due) { reconfigure_due = !reconfigure(); live.crt_status = crt.status; }
      if (!reconfigure_due) video_menu::restarted();
      if (video_menu::asking()) { host::input_take_menu_request(); return; }   // "Keep this change?" first
      if (live_over_game && launcher::live_is_open()) {
        std::string page;
        const launcher::Outcome out = launcher::live_frame(&page);
        if (out == launcher::Outcome::None) return;
        app::save_settings(settings_path, settings);
        apply_now();
        // Only a new disc needs the program again; video, audio and CRT mode are made again here.
        if (out == launcher::Outcome::Restart && settings.iso != o.iso) restart(page);
        if (out == launcher::Outcome::Quit) { host::request_exit(0); return; }
        reconfigure_due = !reconfigure();
        live.crt_status = crt.status;
        return;
      }
      static bool pending = false;
      static std::string asked;   // the page a row of Melee's own menus asked for (Options, Data: options_entry.h)
      pending |= host::input_take_menu_request();
      if (std::string page = options_entry::take_page(); !page.empty()) asked = page;
      if (!pending && !open_at_boot) return;
      pending = false;
      if (!slippi::online::menu_allowed() || slippi::online::lobby_match_starting()) {
        host::log("menu: not during an online match");
        return;
      }
      if (native_engine && !source_port::menu_memory()) return;   // no room for it (logged at load)
      if (live_over_game && (open_at_boot || !preview::game_in_fight())) {
        const std::string page = open_at_boot && !boot_page.empty() ? boot_page : !asked.empty() ? asked : "main";
        open_at_boot = false;
        asked.clear();
        if (launcher::live_open(live, page)) return;
      }
      // In a lobby room the others' doors show where this player is (the select's status window).
      online::lobby::service::status(asked == "ai" ? online::lobby::Status::Phillip : online::lobby::Status::PortSettings);
      const launcher::Outcome menu = launcher::run_in_game(settings, settings_path, hwnd, MELEE_PORT_VERSION, crt.status,
                                                        [] { return slippi::online::lobby_match_starting(); }, asked);
      if (menu == launcher::Outcome::None) { pending = true; return; }   // mid-command: the next frame
      online::lobby::service::restore_status();   // back to the game's own (the rules screen's, the select's)
      asked.clear();
      app::save_settings(settings_path, settings);
      apply_now();
      if (menu != launcher::Outcome::Quit) {   // Video and CRT changes: the renderer or CRT mode made again
        reconfigure_due = !reconfigure();
        live.crt_status = crt.status;
      }
      host::input_take_menu_request();   // the menu's own presses do not reopen it
      host::input_hold_until_release();  // nor does the A or Start that closed it reach the game
      if (menu == launcher::Outcome::Quit) host::request_exit(0);
    });
  }
  // The logging player: the game's state every frame of the replay (runtime/hle/state_log.h).
  if (!state_log_path.empty() && !native_engine) {
    if (replay_given) slippi::state_log::open(state_log_path, replay_path);
    else host::log("state log: --state-log needs --replay; not written");
  }
  int code = 0;
  if (native_engine) {
    g_source_shutdown = [&](int exit_code) {
      host::set_process_ending();
      gx::set_threaded(false);
      backend.reset();
      host::audio_close();
      host::gcadapter_shutdown();
      host::switchpro_shutdown();
      app::crt_stop();
      host::end_process(exit_code);
    };
    host::log("boot: the Source Port's game library");
    if (!lab_part.empty()) {
      const std::vector<std::string> v = [&] { std::vector<std::string> out(1); for (char c : lab_part) if (c == '|') out.emplace_back(); else out.back() += c; return out; }();
      const std::string why = v.size() == 5 ? source_port::lab_part(v[0], std::atoi(v[1].c_str()), std::atoi(v[2].c_str()), std::atoi(v[3].c_str()) - 1, v[4] == "1", true)
                                            : std::string("five parts are needed");
      if (!why.empty()) host::log("lab part: %s: %s", lab_part.c_str(), why.c_str());
    }
    code = source_port::run(source_shutdown);
  } else {
    host::log("boot: entering __start at %08X", 0x8000522Cu);
    try {
      ppc::call(*host::cpu, host::ram, 0x8000522Cu);
      host::log("guest returned from __start after %u retraces", host::retrace_count());
    } catch (const ExitRequested& stop) {
      host::set_process_ending();   // tearing the renderer down can make a driver thread throw
      gx::set_threaded(false);      // the GX thread done with the renderer first
      backend.reset();
      code = stop.code;
    } catch (const LoadContextUnwind&) {
      host::log("OSLoadContext reached top level");
    }
  }
  host::report_sim_work();
  {
    uint64_t silent_ms = 0;
    const uint64_t underruns = host::audio_underruns(&silent_ms);
    double rate_low = 1.0, rate_high = 1.0;
    host::audio_rate_range(&rate_low, &rate_high);
    host::log("audio: %llu frames played, %llu blocks dropped, %llu gaps (%llu ms held), clock tracking %+.3f%% to %+.3f%%",
              (unsigned long long)host::audio_pushed_frames(), (unsigned long long)host::audio_dropped_blocks(),
              (unsigned long long)underruns, (unsigned long long)silent_ms, (rate_low - 1.0) * 100.0, (rate_high - 1.0) * 100.0);
  }
  host::audio_close();
  host::gcadapter_shutdown();
  host::switchpro_shutdown();
  slippi::shutdown();
  slippi::state_log::close();
  host::log("slippi: %llu EXI commands, %llu replays written, GCT at %08X", (unsigned long long)slippi::commands_seen(),
            (unsigned long long)slippi::replays_written(), slippi::gct_load_address());
  gx::set_threaded(false);   // before the pacers go
  app::crt_stop();
  app::vsync_pacing_stop();
  host::end_process(code);   // everything is saved: do not run the libraries' unload code (host.cpp)
}

static int guarded_main(int argc, char** argv) {
  // An exception that escapes any thread ends the program through terminate or abort: report it.
  std::set_terminate([] { report_unhandled(); });
  std::signal(SIGABRT, [](int) { report_unhandled(); });
  try {
    return melee_main(argc, argv);
  } catch (const std::exception& error) {
    host::die("the game stopped on an internal error: %s", error.what());
  }
}
int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) {
  attach_parent_console();
  return guarded_main(__argc, __argv);
}
int main(int argc, char** argv) { return guarded_main(argc, argv); }
