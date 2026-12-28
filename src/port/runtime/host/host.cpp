// Host services: memory, disc, boot, event delivery, time, MMIO, logging.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "test_env.h"
#include "host.h"
#include "input_devices.h"
#include "input_timing.h"
#include "melee_version.h"   // MELEE_PORT_VERSION (made by CMake)
#include "sim_work.h"
#include "audio.h"
#include "memory_range.h"
#include "guest_heap_trace.h"
#include <windows.h>
#include <psapi.h>
#include <bcrypt.h>
#include "guest_registry.h"
#include "guest_symbols.h"
#include "gx_core.h"
#include "gx_shader.h"
#include "window.h"
#include "ax_ucode.h"
#include "exi_slippi.h"
#include "slippi_playback.h"
#include "jukebox.h"
#include "slippi_online.h"
#include "gecko_data.h"
#include "render_options.h"
#include "disc_files.h"
#include "sysgen.h"              // sha1
#include "training_ce_files.h"   // Training CE's art files, built once into DiscFiles
#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <mutex>
#include <condition_variable>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>
#include <deque>
#include <thread>
#include <memory>
#include <filesystem>
#include <fstream>
#include <fstream>

namespace hle { void audio_tick(bool force); uint64_t audio_next_due(); }

namespace hle { void dvd_poll(); void dvd_settle(); }
namespace host {

Options options;
uint8_t* ram = nullptr;
uint32_t ram_size = ppc::LAUNCHER_RAM_END;
uint8_t* aram = nullptr;
uint8_t* game_image = nullptr;
uint32_t game_image_size = 0;
void (*native_retrace)() = nullptr;
void (*native_scene)(uint32_t*, uint32_t*, uint32_t*) = nullptr;
ppc::Context* cpu = nullptr;

static FILE* g_disc = nullptr;
static FILE* g_state_trace = nullptr;
static FILE* g_state_digest = nullptr;
static uint32_t g_fst_offset, g_fst_size, g_fst_max;
static std::deque<Completion> g_completions;
static bool g_pe_finish_pending = false;
// Where boot put the disc's file table. The game's own lookups use its cached copy; the host's
// used to read the pointer back from low memory (80000038), which a stray guest store through a
// near-null pointer can overwrite (addresses are masked into RAM, so it lands there instead of
// faulting as on a console). The walk then ran off into garbage: "host access outside RAM".
static uint32_t g_fst_addr = 0;
static bool g_pe_token_pending = false;
static uint16_t g_pe_token = 0;
static uint32_t g_retraces = 0;
static std::atomic<uint32_t> g_profiler_frame{0};
static std::vector<uint32_t> g_slow_sim_frames;
static std::atomic<bool> g_exit{false};
static std::atomic<int> g_exit_code{0};
static std::chrono::steady_clock::time_point g_next_frame;
static uint8_t g_mmio[0x10000];      // 0xCC000000 - 0xCC00FFFF register file (big-endian bytes)
static bool g_in_interrupt = false;
static std::atomic<bool> g_frame_submitted{false};   // set on the GX thread when it has one (gx::set_threaded)   // the game's display copy is done for this frame (audio pacing)

static bool trace_ax_voice_window() {
  const char* range = std::getenv("MELEE_TRACE_AX_SFX");
  unsigned first = 0, last = 0;
  const uint32_t retrace = retrace_count();
  return range && std::sscanf(range, "%u:%u", &first, &last) == 2 &&
         first <= last && retrace >= first && retrace <= last;
}

static void trace_ax_voice(const ax::VoiceTrace& trace) {
  if (!trace_ax_voice_window()) return;
  log("[ax-voice-legacy] retrace=%u block=%llu ms=%u pb=%08X cur=%08X>%08X end=%08X ratio=%08X frac=%04X>%04X env=%04X/%04X input=%d/%d peak=%d output=%d/%d peak=%d",
      retrace_count(), (unsigned long long) trace.frame, trace.millisecond,
      trace.pb_addr, trace.cur_before, trace.cur_after, trace.end_addr,
      trace.ratio, trace.frac_before, trace.frac_after, trace.volume_before,
      trace.volume_delta, trace.input_first, trace.input_last,
      trace.input_peak, trace.output_first, trace.output_last,
      trace.output_peak);
}

// MELEE_TRACE_AX_VOICES (M4 diagnostic, off by default): every AX frame and every voice block the
// ucode renders, with hashes of the voice's own samples before the final mix (ax_ucode.h).
static void trace_ax_frame(const char* line) {
  log("[ax-vtrace] retrace=%u tb=%llu vi=%llu %s", retrace_count(), (unsigned long long)(cpu ? cpu->tb : 0),
      (unsigned long long)(next_retrace_tb() - TB_PER_FRAME), line);
}

// ---------------- logging ----------------
// Every line also goes to melee_port.log in the working directory (truncated at start), so a play
// session can be inspected afterwards without the console window.
static FILE* g_log_file = nullptr;

// Every session's log is also kept in a logs folder, named by when it was last written (the end of
// that session), the 30 newest: a report about an earlier session no longer depends on the game not
// having been started since. Only for the default log (tests name their own).
static void keep_session_log(const std::string& path) {
  WIN32_FILE_ATTRIBUTE_DATA data{};
  if (!GetFileAttributesExA(path.c_str(), GetFileExInfoStandard, &data)) return;
  FILETIME local{}; SYSTEMTIME t{};
  if (!FileTimeToLocalFileTime(&data.ftLastWriteTime, &local) || !FileTimeToSystemTime(&local, &t)) return;
  CreateDirectoryA("logs", nullptr);
  char name[96];
  std::snprintf(name, sizeof name, "logs\\melee_port_%04u-%02u-%02u_%02u-%02u-%02u.log", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
  CopyFileA(path.c_str(), name, FALSE);
  std::vector<std::string> kept;
  WIN32_FIND_DATAA found{};
  HANDLE h = FindFirstFileA("logs\\melee_port_*.log", &found);
  if (h == INVALID_HANDLE_VALUE) return;
  do kept.push_back(found.cFileName); while (FindNextFileA(h, &found));
  FindClose(h);
  std::sort(kept.begin(), kept.end());   // the names sort by time
  for (size_t i = 0; i + 30 < kept.size(); ++i) DeleteFileA(("logs\\" + kept[i]).c_str());
}

static void open_log_file() {
  static bool tried = false;
  if (tried) return;
  tried = true;
  // Keep the previous session's log (a desync or crash report is often noticed only after relaunching).
  const std::string path = options.log_file.empty() ? "melee_port.log" : options.log_file;
  const std::string previous = path.size() > 4 && path.compare(path.size() - 4, 4, ".log") == 0
      ? path.substr(0, path.size() - 4) + ".prev.log" : path + ".prev";
  if (options.log_file.empty()) keep_session_log(path);
  std::remove(previous.c_str());
  std::rename(path.c_str(), previous.c_str());
  g_log_file = std::fopen(path.c_str(), "w");
  // Which build wrote the log comes first, so a report always says it.
  if (g_log_file) {
    char exe[MAX_PATH] = "";
    GetModuleFileNameA(nullptr, exe, MAX_PATH);
    const char* name = std::strrchr(exe, '\\');
    std::fprintf(g_log_file, "slippi-crt-recomp %s, %s\n", MELEE_PORT_VERSION, name ? name + 1 : exe);
    MEMORYSTATUSEX memory{};
    memory.dwLength = sizeof memory;
    if (GlobalMemoryStatusEx(&memory))
      std::fprintf(g_log_file, "memory: %.1f GB installed, %.1f GB free, %.1f GB more Windows can hand out\n",
                   memory.ullTotalPhys / 1073741824.0, memory.ullAvailPhys / 1073741824.0, memory.ullAvailPageFile / 1073741824.0);
    std::fprintf(g_log_file, "%s\n", cpu_power_line("at start").c_str());
  }
}

// "cpu: Intel(R) Core(TM) i5-9300H, rated 2400 MHz, now 1190 MHz, limit 2400 MHz, on battery (64%), power plan
// Balanced": a laptop on battery or a power saving plan runs the game step at a fraction of its speed, which
// a report could not tell from a slow processor (a GTX 1650 laptop, 11-10: three times this PC's step time).
std::string cpu_power_line(const char* when) {
  char name[128] = "?";
  DWORD rated = 0;
  HKEY key = nullptr;
  if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", 0, KEY_READ, &key) == ERROR_SUCCESS) {
    DWORD size = sizeof name - 1, type = 0;
    if (RegQueryValueExA(key, "ProcessorNameString", nullptr, &type, (LPBYTE)name, &size) != ERROR_SUCCESS || type != REG_SZ) std::strcpy(name, "?");
    name[sizeof name - 1] = 0;
    size = sizeof rated;
    RegQueryValueExA(key, "~MHz", nullptr, &type, (LPBYTE)&rated, &size);
    RegCloseKey(key);
  }
  const char* trimmed = name;
  while (*trimmed == ' ') ++trimmed;
  std::string out = std::string("cpu (") + when + "): " + trimmed;
  if (rated) out += ", rated " + std::to_string(rated) + " MHz";
  // powrprof.dll at run time: the game links nothing more for one log line.
  struct ProcessorPower { ULONG number, max_mhz, current_mhz, mhz_limit, max_idle, current_idle; };
  using CallNtPower = LONG(WINAPI*)(int, void*, ULONG, void*, ULONG);
  using ActiveScheme = DWORD(WINAPI*)(HKEY, GUID**);
  using FriendlyName = DWORD(WINAPI*)(HKEY, const GUID*, const GUID*, const GUID*, UCHAR*, DWORD*);
  if (HMODULE power = LoadLibraryW(L"powrprof.dll")) {
    SYSTEM_INFO si{};
    GetSystemInfo(&si);
    std::vector<ProcessorPower> cores(si.dwNumberOfProcessors ? si.dwNumberOfProcessors : 1);
    auto call = (CallNtPower)GetProcAddress(power, "CallNtPowerInformation");
    if (call && call(11 /* ProcessorInformation */, nullptr, 0, cores.data(), (ULONG)(cores.size() * sizeof(ProcessorPower))) == 0) {
      ULONG now = 0, limit = 0;
      for (const ProcessorPower& c : cores) { now = std::max(now, c.current_mhz); limit = std::max(limit, c.mhz_limit); }
      out += ", now " + std::to_string(now) + " MHz, limit " + std::to_string(limit) + " MHz";
    }
    auto active = (ActiveScheme)GetProcAddress(power, "PowerGetActiveScheme");
    auto friendly = (FriendlyName)GetProcAddress(power, "PowerReadFriendlyName");
    GUID* scheme = nullptr;
    if (active && friendly && active(nullptr, &scheme) == ERROR_SUCCESS && scheme) {
      wchar_t plan[128] = {};
      DWORD bytes = sizeof plan - sizeof(wchar_t);
      if (friendly(nullptr, scheme, nullptr, nullptr, (UCHAR*)plan, &bytes) == ERROR_SUCCESS) {
        char narrow[256] = {};
        WideCharToMultiByte(CP_UTF8, 0, plan, -1, narrow, sizeof narrow - 1, nullptr, nullptr);
        out += std::string(", power plan ") + narrow;
      }
      LocalFree(scheme);
    }
    FreeLibrary(power);
  }
  SYSTEM_POWER_STATUS status{};
  if (GetSystemPowerStatus(&status)) {
    if (status.ACLineStatus == 0) {
      out += ", on battery";
      if (status.BatteryLifePercent <= 100) out += " (" + std::to_string(status.BatteryLifePercent) + "%)";
    } else if (status.ACLineStatus == 1) {
      out += status.BatteryFlag == 128 ? ", mains power (no battery)" : ", plugged in";
    }
    if (status.SystemStatusFlag & 1) out += ", Windows battery saver on";
  }
  return out;
}

// Reports that end in "bad allocation" or 8007000E said nothing about memory: the size of this
// process and what Windows still had, logged now and then, tell a leak from a full machine.
void log_memory() {
  PROCESS_MEMORY_COUNTERS_EX process{};
  MEMORYSTATUSEX memory{};
  memory.dwLength = sizeof memory;
  if (!K32GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS*)&process, sizeof process) ||
      !GlobalMemoryStatusEx(&memory)) return;
  log("memory: game %.2f GB, Windows %.1f GB free of %.1f, %.1f GB more it can hand out",
      process.PrivateUsage / 1073741824.0, memory.ullAvailPhys / 1073741824.0, memory.ullTotalPhys / 1073741824.0,
      memory.ullAvailPageFile / 1073741824.0);
}
// Lines are formatted by the caller and written (and flushed) by a background thread. Flushing on
// the caller made the simulation thread wait for the disk: with a busy disk (a build, a download)
// the once-a-second frame line alone stalled 60 Hz ticks by 20-200 ms. Order is kept: the writer
// takes g_log_io before it takes the pending text, and so does log_flush().
static std::mutex g_log_mutex;             // guards g_log_pending
static std::condition_variable g_log_cv;
static std::string g_log_pending;
static std::timed_mutex g_log_io;          // held while text goes to stdout and the file
static void log_drain(bool wait_for_io) {
  std::unique_lock<std::timed_mutex> io(g_log_io, std::defer_lock);
  // A crash on the writer thread itself must not wait on the lock it holds: give up after a while
  // and write anyway (a garbled line beats a hung crash report).
  if (wait_for_io) io.lock(); else if (!io.try_lock_for(std::chrono::milliseconds(500))) {}
  std::string batch;
  { std::lock_guard<std::mutex> lock(g_log_mutex); batch.swap(g_log_pending); }
  if (batch.empty()) return;
  FILE* out = stdout;
  std::fwrite(batch.data(), 1, batch.size(), out);
  std::fflush(out);
  if (g_log_file) { std::fwrite(batch.data(), 1, batch.size(), g_log_file); std::fflush(g_log_file); }
}
static void log_enqueue(const char* data, size_t len) {
  static std::once_flag started;
  std::call_once(started, [] {
    std::thread([] {
      for (;;) {
        { std::unique_lock<std::mutex> lock(g_log_mutex); g_log_cv.wait(lock, [] { return !g_log_pending.empty(); }); }
        log_drain(true);
      }
    }).detach();
    std::atexit([] { log_flush(); });
  });
  { std::lock_guard<std::mutex> lock(g_log_mutex); g_log_pending.append(data, len); }
  g_log_cv.notify_one();
}
void log_flush() { log_drain(false); }

void log(const char* fmt, ...) {
  if (options.quiet) return;
  open_log_file();
  char stack[1024];
  va_list ap; va_start(ap, fmt);
  const int n = std::vsnprintf(stack, sizeof stack - 1, fmt, ap);
  va_end(ap);
  if (n < 0) return;
  if ((size_t)n < sizeof stack - 1) {
    stack[n] = '\n';
    log_enqueue(stack, (size_t)n + 1);
  } else {
    std::string line((size_t)n + 1, '\0');
    va_list ap2; va_start(ap2, fmt);
    std::vsnprintf(line.data(), line.size(), fmt, ap2);
    va_end(ap2);
    line.back() = '\n';
    log_enqueue(line.data(), line.size());
  }
}

void log_guest_text(const char* data, size_t len) { log_enqueue(data, len); }

// Ends the process without running any DLL's unload code. The game has saved everything by the
// time this is called (replays, settings, shader cache, the log). The NVIDIA upscaler libraries
// release their D3D12 objects when their DLLs unload, which is after the device is gone, and on
// some machines that crashed: inside nvngx_dlss.dll, or in the graphics driver from
// nvngx_dlssd.dll. The player had only closed the game and was shown a crash report. Streamline's
// own shutdown is not an option either (it blocked inside the same unload, see
// streamline::shutdown_for_process_exit), so the unload is skipped: Windows reclaims the rest.
static std::atomic<bool> g_process_ending{false};
void set_process_ending() { g_process_ending.store(true); }
bool process_ending() { return g_process_ending.load(); }

static std::mutex g_file_writes_mutex;
static std::condition_variable g_file_writes_done;
static int g_file_writes = 0;
void file_write_begin() { std::lock_guard<std::mutex> lock(g_file_writes_mutex); ++g_file_writes; }
void file_write_end() {
  { std::lock_guard<std::mutex> lock(g_file_writes_mutex); --g_file_writes; }
  g_file_writes_done.notify_all();
}
void wait_file_writes(unsigned max_ms) {
  std::unique_lock<std::mutex> lock(g_file_writes_mutex);
  g_file_writes_done.wait_for(lock, std::chrono::milliseconds(max_ms), [] { return g_file_writes <= 0; });
}

static void (*g_exit_hook)() = nullptr;
void set_exit_hook(void (*hook)()) { g_exit_hook = hook; }

[[noreturn]] void end_process(int code) {
  if (g_exit_hook) g_exit_hook();
  wait_file_writes();
  set_process_ending();
  log_flush();
  std::fflush(nullptr);
  TerminateProcess(GetCurrentProcess(), (UINT)code);
  std::abort();   // not reached
}

static void (*g_die_hook)(const char*) = nullptr;
void set_die_hook(void (*hook)(const char*)) { g_die_hook = hook; }

[[noreturn]] void die(const char* fmt, ...) {
  log_flush();
  va_list ap; va_start(ap, fmt);
  std::fprintf(stderr, "\nFATAL: ");
  std::vfprintf(stderr, fmt, ap);
  std::fprintf(stderr, "\n");
  va_end(ap);
  if (g_log_file) {
    va_list ap2; va_start(ap2, fmt);
    std::fprintf(g_log_file, "\nFATAL: ");
    std::vfprintf(g_log_file, fmt, ap2);
    std::fprintf(g_log_file, "\n");
    va_end(ap2);
    std::fflush(g_log_file);
  }
  std::fflush(stderr);
  std::fflush(stdout);
  // MELEE_TEST_RAM_DUMP=<file> (tests): the guest memory as it was when the game stopped, so a stop
  // inside a mod's own code can be read afterwards (the code a mod writes at run time is in no file).
  if (const char* path = host::test_env::getenv("MELEE_TEST_RAM_DUMP"); path && *path && ram && ram_size) {
    if (FILE* f = std::fopen(path, "wb")) { std::fwrite(ram, 1, ram_size, f); std::fclose(f); }
  }
  if (void (*hook)(const char*) = g_die_hook) {
    g_die_hook = nullptr;   // once, even if the hook itself fails
    char message[512];
    va_list ap3; va_start(ap3, fmt);
    std::vsnprintf(message, sizeof message, fmt, ap3);
    va_end(ap3);
    hook(message);
  }
  // Not std::exit: a crash in a library's unload code would replace the report just written.
  end_process(3);
}

const char* symbol_name(uint32_t addr) {
  // Binary search the sorted function name table for the containing function.
  size_t lo = 0, hi = guest::name_table_count;
  while (lo < hi) {
    size_t mid = (lo + hi) / 2;
    if (guest::name_table[mid].addr <= addr) lo = mid + 1; else hi = mid;
  }
  if (lo == 0) return "?";
  return guest::name_table[lo - 1].name;
}

// ---------------- memory ----------------
uint8_t* try_ptr(uint32_t addr, uint32_t bytes) {
  uint32_t off = addr & 0x3FFFFFFFu;
  if (valid_range(off, bytes, ram_size)) return ram + off;
  return nullptr;
}
uint8_t* ptr(uint32_t addr, uint32_t bytes) {
  uint8_t* p = try_ptr(addr, bytes);
  if (!p) die("host access outside RAM: %08X+%X", addr, bytes);
  return p;
}
uint32_t rd32(uint32_t a) { uint32_t v; std::memcpy(&v, ptr(a, 4), 4); return _byteswap_ulong(v); }
uint16_t rd16(uint32_t a) { uint16_t v; std::memcpy(&v, ptr(a, 2), 2); return _byteswap_ushort(v); }
uint8_t rd8(uint32_t a) { return *ptr(a); }
void mark_ram_write(uint32_t a, uint32_t bytes) { ppc::mark_ram_write(a, bytes); }
void wr32(uint32_t a, uint32_t v) { v = _byteswap_ulong(v); std::memcpy(ptr(a, 4), &v, 4); mark_ram_write(a, 4); }
void wr16(uint32_t a, uint16_t v) { v = _byteswap_ushort(v); std::memcpy(ptr(a, 2), &v, 2); mark_ram_write(a, 2); }
void wr8(uint32_t a, uint8_t v) { *ptr(a) = v; mark_ram_write(a, 1); }
// A guest string for a report. A pointer outside RAM (a panic raised with a bad argument) names
// itself instead of stopping the report that was about to say what went wrong.
std::string cstr(uint32_t addr, size_t max) {
  std::string s;
  for (size_t i = 0; i < max; ++i) {
    const uint8_t* p = try_ptr(addr + (uint32_t)i, 1);
    if (!p) { char bad[40]; std::snprintf(bad, sizeof bad, "<bad pointer %08X>", addr); return s + bad; }
    if (!*p) break;
    s += (char)*p;
  }
  return s;
}

// ---------------- disc ----------------
// Reads the disc's files once, in the background at the lowest I/O priority, so the file cache
// holds them. Every game read is synchronous on the simulation thread (as the console's drive
// interrupt only ever arrives between frames), so a read that has to seek a hard drive or wait for
// a busy disk stalled a frame: files loaded during a match (items, Pokemon, stage changes) showed up
// as stutter. Load timing never reaches the game state: replays and online are unaffected.
// The movies (817 of the image's 1,392 MB) are left out: they play only from the menus. Once the
// boot waits on it (disc_prefetch_wait) it reads at normal priority: nothing else needs the disk then.
// The first boot with a disc image also extracts every file into DiscFiles beside the program
// (disc_files.h); later boots read the game's files from there as the game asks, with no read-ahead (only the image
// is read ahead, when there are no extracted files). MELEE_DISC_FILES=0: the image only.
static std::atomic<bool> g_disc_prefetch_done{true};
static std::atomic<bool> g_disc_prefetch_hurry{false};
static std::atomic<uint64_t> g_disc_prefetch_bytes{0}, g_disc_prefetch_total{0};
static std::atomic<const wchar_t*> g_disc_prefetch_what{L"Reading game assets into the file cache (MB)"};
static std::mutex g_disc_mutex;   // the DVD worker and the simulation thread share the file
static std::unique_ptr<disc_files::Copy> g_disc_copy;   // the extracted files, once ready (under g_disc_mutex)
static std::filesystem::path g_training_ce_dir;          // DiscFiles\training_ce once its files are there

// Training CE's art files (training_ce_files.h), built once from the extracted files into
// DiscFiles\training_ce: on the extraction, or on the first start of a build whose files differ. Later
// starts only check the stamp and the sizes.
static void ensure_training_ce_files(const std::filesystem::path& folder) {
  const auto begin = std::chrono::steady_clock::now();
  auto read = [&folder](const std::string& name, uint32_t offset, uint32_t size, std::vector<uint8_t>& out) {
    std::ifstream f(folder / "files" / name, std::ios::binary);
    if (!f) return false;
    out.resize(size);
    return bool(f.seekg(offset).read((char*)out.data(), size));
  };
  bool built = false;
  std::string why;
  const std::filesystem::path dir = folder / "training_ce";
  if (!host_training_ce::ensure(dir, read, sysgen::sha1, &built, &why)) {
    log("training ce: its files cannot be built from this disc (%s); Training CE goes without them", why.c_str());
    return;
  }
  if (built) log("training ce: built its files into %s in %.1f ms", dir.string().c_str(),
                 std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count());
  g_training_ce_dir = dir;
}
std::filesystem::path training_ce_folder() { return g_training_ce_dir; }

static std::filesystem::path program_folder() {
  wchar_t exe[MAX_PATH] = L"";
  const DWORD n = GetModuleFileNameW(nullptr, exe, MAX_PATH);
  if (!n || n >= MAX_PATH) return {};
  return std::filesystem::path(exe).parent_path();
}

static void prefetch_disc_image(const std::string& path) {
  static std::atomic<bool> started{false};
  if (started.exchange(true)) return;
  g_disc_prefetch_done = false;
  std::thread([path] { optional_work("disc", [&] {
    struct Completion { ~Completion() { g_disc_prefetch_done.store(true, std::memory_order_release); } } completion;
    SetThreadPriority(GetCurrentThread(), THREAD_MODE_BACKGROUND_BEGIN);   // low CPU and I/O priority
    bool background = true;
    auto progress = [&](uint64_t done, uint64_t total) {
      g_disc_prefetch_bytes.store(done, std::memory_order_relaxed);
      g_disc_prefetch_total.store(total, std::memory_order_relaxed);
      if (background && g_disc_prefetch_hurry.load(std::memory_order_relaxed)) {
        SetThreadPriority(GetCurrentThread(), THREAD_MODE_BACKGROUND_END);   // the boot is waiting on it
        background = false;
      }
    };
    const auto begin = std::chrono::steady_clock::now();
    auto seconds = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count(); };
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return;
    struct Closer { FILE* f; ~Closer() { std::fclose(f); } } closer{f};
    const disc_files::Read image = [f](uint64_t offset, void* dst, uint32_t size) {
      return _fseeki64(f, (long long)offset, SEEK_SET) == 0 && std::fread(dst, 1, size, f) == size;
    };
    WIN32_FILE_ATTRIBUTE_DATA attributes{};
    const bool stat_ok = GetFileAttributesExA(path.c_str(), GetFileExInfoStandard, &attributes) != 0;
    const uint64_t image_size = (uint64_t)attributes.nFileSizeHigh << 32 | attributes.nFileSizeLow;
    const uint64_t image_time = (uint64_t)attributes.ftLastWriteTime.dwHighDateTime << 32 | attributes.ftLastWriteTime.dwLowDateTime;
    std::vector<disc_files::Entry> entries;
    std::string why;
    if (!stat_ok || !disc_files::layout(image, image_size, entries, &why)) {
      log("disc files: %s; the whole image is read instead", stat_ok ? why.c_str() : "cannot read the image's size");
      entries.clear();
    }

    // The extracted files: used when they are there, made when they are not.
    const char* env = std::getenv("MELEE_DISC_FILES");
    const std::filesystem::path folder = program_folder() / "DiscFiles";
    if (!entries.empty() && !(env && env[0] == '0') && !folder.parent_path().empty()) {
      auto copy = std::make_unique<disc_files::Copy>();
      bool ready = copy->open(folder, image_size, image_time, entries, &why), extracted = false;
      if (!ready) {
        log("disc files: %s; extracting every file of the disc into %s (once per disc image)", why.c_str(), folder.u8string().c_str());
        g_disc_prefetch_what = L"Copying the game's files from your disc, first start only (MB)";
        ready = extracted = copy->extract(folder, image_size, image_time, entries, image, progress, &why);
        if (extracted) log("disc files: extracted %zu files (%llu MB) in %.1f s", entries.size(),
                           (unsigned long long)(g_disc_prefetch_total.load() >> 20), seconds());
        else log("disc files: extraction stopped (%s); reading the image instead", why.c_str());
      }
      if (ready) {
        { std::lock_guard<std::mutex> lk(g_disc_mutex); g_disc_copy = std::move(copy); }
        ensure_training_ce_files(folder);
        if (!extracted) log("disc files: the game's files are read from %s", folder.u8string().c_str());
        // Read each file when the game asks for it: no read-ahead of the extracted files (the user, 2026-12-20: the
        // boot read all 546 MB into the file cache every time and waited on it). disc_files::Copy::warm is kept unused.
        return;
      }
    }

    // The image itself: its files but the movies, or all of it when it could not be laid out.
    std::vector<uint8_t> chunk(4u << 20);
    uint64_t total = 0, done = 0;
    if (entries.empty()) entries.push_back({0, (uint32_t)std::min<uint64_t>(image_size, UINT32_MAX), L"", false});
    for (const auto& e : entries) if (!e.movie) total += e.size;
    for (const auto& e : entries) {
      if (e.movie) continue;
      for (uint32_t at = 0; at < e.size;) {
        const uint32_t n = std::min<uint32_t>((uint32_t)chunk.size(), e.size - at);
        if (!image((uint64_t)e.start + at, chunk.data(), n)) break;
        at += n; done += n;
        progress(done, total);
      }
    }
    log("disc: image prefetched into the file cache (%llu MB, movies left out, in %.1f s)", (unsigned long long)(done >> 20), seconds());
  }); }).detach();
}

void disc_prefetch_wait() {
  // Overlap file-cache warming with graphics initialization, but finish it before simulation.
  // In particular, a slow disk must not be competing with the first stage's synchronous reads.
  g_disc_prefetch_hurry.store(true, std::memory_order_relaxed);
  while (!g_disc_prefetch_done.load(std::memory_order_acquire)) {
    const size_t mb = (size_t)(g_disc_prefetch_bytes.load(std::memory_order_relaxed) >> 20);
    const size_t total = (size_t)(g_disc_prefetch_total.load(std::memory_order_relaxed) >> 20);
    loading_show(g_disc_prefetch_what.load(std::memory_order_relaxed), mb, std::max(total, mb + 1));
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
  }
  loading_close();
}

static std::atomic<bool> g_disc_ready{false};   // disc_open is through
static uint64_t g_disc_image_size = 0, g_disc_image_time = 0;
bool disc_settled() { return g_disc_ready.load(std::memory_order_acquire) && g_disc_prefetch_done.load(std::memory_order_acquire); }
void disc_image(uint64_t* size, uint64_t* time) { *size = g_disc_image_size; *time = g_disc_image_time; }
std::filesystem::path beside_program(const char* name) { return program_folder() / name; }

bool disc_open(const std::string& path) {
  g_disc = std::fopen(path.c_str(), "rb");
  if (!g_disc) return false;
  prefetch_disc_image(path);
  uint8_t hdr[0x440];
  if (!disc_read(0, hdr, sizeof hdr)) return false;
  auto be = [&](int o) { return ((uint32_t)hdr[o] << 24) | ((uint32_t)hdr[o + 1] << 16) | ((uint32_t)hdr[o + 2] << 8) | hdr[o + 3]; };
  g_fst_offset = be(0x424);
  g_fst_size = be(0x428);
  g_fst_max = be(0x42C);
  if (std::memcmp(hdr, "GALE01", 6) != 0) log("warning: disc id is not GALE01");
  WIN32_FILE_ATTRIBUTE_DATA image{};
  if (GetFileAttributesExA(path.c_str(), GetFileExInfoStandard, &image)) {
    g_disc_image_size = (uint64_t)image.nFileSizeHigh << 32 | image.nFileSizeLow;
    g_disc_image_time = (uint64_t)image.ftLastWriteTime.dwHighDateTime << 32 | image.ftLastWriteTime.dwLowDateTime;
  }
  g_disc_ready.store(true, std::memory_order_release);
  return true;
}
uint64_t g_disc_reads = 0, g_disc_bytes = 0;
static std::mutex g_kept_mutex;   // for these two, never held while a file is read
static std::shared_ptr<const std::vector<DiscPatch>> g_disc_overlay, g_kept;
void set_disc_overlay(std::vector<DiscPatch> patches) {
  std::sort(patches.begin(), patches.end(), [](const DiscPatch& a, const DiscPatch& b) { return a.at < b.at; });
  auto made = patches.empty() ? nullptr : std::make_shared<const std::vector<DiscPatch>>(std::move(patches));
  std::lock_guard<std::mutex> lk(g_kept_mutex);
  g_disc_overlay = std::move(made);
}
// The player's own sounds over this part of the disc: the patches that reach into [offset, offset + size).
static void disc_lay_over(uint32_t offset, uint8_t* output, uint32_t size) {
  std::shared_ptr<const std::vector<DiscPatch>> patches;
  { std::lock_guard<std::mutex> lk(g_kept_mutex); patches = g_disc_overlay; }
  if (!patches) return;
  const uint64_t end = (uint64_t)offset + size;
  for (const DiscPatch& p : *patches) {
    if (p.at >= end) break;
    const uint64_t p_end = (uint64_t)p.at + p.bytes.size();
    if (p_end <= offset) continue;
    const uint64_t from = std::max<uint64_t>(p.at, offset), to = std::min(p_end, end);
    std::memcpy(output + (from - offset), p.bytes.data() + (from - p.at), (size_t)(to - from));
  }
}
// The parts kept in memory: looked at before the disc's own lock, so that a slow read elsewhere holds nobody up.
void set_disc_kept(std::shared_ptr<const std::vector<DiscPatch>> parts) {
  std::lock_guard<std::mutex> lk(g_kept_mutex);
  g_kept.swap(parts);
}
static std::shared_ptr<const std::vector<DiscPatch>> kept_part(uint32_t offset, uint32_t size, const DiscPatch** part) {
  std::shared_ptr<const std::vector<DiscPatch>> kept;
  { std::lock_guard<std::mutex> lk(g_kept_mutex); kept = g_kept; }
  if (!kept) return nullptr;
  auto it = std::upper_bound(kept->begin(), kept->end(), offset, [](uint32_t at, const DiscPatch& p) { return at < p.at; });
  if (it == kept->begin()) return nullptr;
  --it;
  if ((uint64_t)offset + size > (uint64_t)it->at + it->bytes.size()) return nullptr;
  *part = &*it;
  return kept;
}
bool disc_kept(uint32_t offset, uint32_t size) { const DiscPatch* part = nullptr; return kept_part(offset, size, &part) != nullptr; }
static bool disc_read_kept(uint32_t offset, void* dst, uint32_t size) {
  const DiscPatch* part = nullptr;
  const auto kept = kept_part(offset, size, &part);
  if (!kept) return false;
  auto* output = (uint8_t*)dst;
  std::memcpy(output, part->bytes.data() + (offset - part->at), size);
  disc_lay_over(offset, output, size);
  if (ram && output >= ram && output <= ram + ppc::RAM_SIZE && size <= (uint32_t)(ram + ppc::RAM_SIZE - output))
    ppc::mark_ram_write(ppc::RAM_BASE + (uint32_t)(output - ram), size);
  return true;
}

static bool disc_read_locked(uint32_t offset, void* dst, uint32_t size, bool plain);
bool disc_read(uint32_t offset, void* dst, uint32_t size) {
  if (disc_read_kept(offset, dst, size)) return true;
  std::lock_guard<std::mutex> lk(g_disc_mutex);
  return disc_read_locked(offset, dst, size, false);
}
bool disc_read_plain(uint32_t offset, void* dst, uint32_t size) {
  std::lock_guard<std::mutex> lk(g_disc_mutex);
  return disc_read_locked(offset, dst, size, true);
}
static bool disc_read_locked(uint32_t offset, void* dst, uint32_t size, bool plain) {
  if (!g_disc) return false;
  ++g_disc_reads;
  g_disc_bytes += size;
  auto from_image = [](uint64_t at, void* out, uint32_t n) {
    return _fseeki64(g_disc, (long long)at, SEEK_SET) == 0 && std::fread(out, 1, n, g_disc) == n;
  };
  // The extracted files (disc_files.h) when they are ready, the image for the rest.
  bool ok = g_disc_copy ? g_disc_copy->read(offset, dst, size, from_image) : from_image(offset, dst, size);
  auto* output = (uint8_t*)dst;
  if (ok && !plain) disc_lay_over(offset, output, size);
  if (ok && ram && output >= ram && output <= ram + ppc::RAM_SIZE &&
      size <= (uint32_t)(ram + ppc::RAM_SIZE - output))
    ppc::mark_ram_write(ppc::RAM_BASE + (uint32_t)(output - ram), size);
  return ok;
}
bool disc_read_file(uint32_t vanilla_file_start, uint32_t file_offset, void* dst, uint32_t size) {
  uint64_t absolute = (uint64_t)vanilla_file_start + file_offset;
  if (absolute > UINT32_MAX) return false;
  return disc_read((uint32_t)absolute, dst, size);
}
uint32_t disc_fst_offset() { return g_fst_offset; }
uint32_t disc_fst_size() { return g_fst_size; }

// Looks a file up by name in the disc's FST (root and nested directories; exact match first,
// then case-insensitive). Used to serve ISO files to host-side loaders (Slippi game files).
bool disc_find_file(const std::string& name, uint32_t* offset, uint32_t* size) {
  static std::mutex mutex;   // the first look reads the list, and any thread may look (runtime/cosmetics/match.cpp)
  std::lock_guard<std::mutex> lock(mutex);
  static std::vector<uint8_t> fst;
  if (fst.empty()) {
    if (!g_fst_size) return false;
    fst.resize(g_fst_size);
    if (!disc_read(g_fst_offset, fst.data(), g_fst_size)) { fst.clear(); return false; }
  }
  auto be32 = [&](size_t o) { return o + 4 <= fst.size() ? ((uint32_t)fst[o] << 24) | ((uint32_t)fst[o + 1] << 16) | ((uint32_t)fst[o + 2] << 8) | fst[o + 3] : 0u; };
  uint32_t entries = be32(8);
  size_t strings = (size_t)entries * 12;
  if (strings > fst.size()) return false;
  if (name.find('/') != std::string::npos) {   // folder by folder: a folder's entry has where it ends
    uint32_t i = 1, end = entries;
    for (size_t at = 0;;) {
      const size_t slash = name.find('/', at);
      const std::string part = name.substr(at, slash == std::string::npos ? slash : slash - at);
      uint32_t next = 0;
      for (; i < end && !next; i = (be32((size_t)i * 12) >> 24) ? std::max(i + 1, be32((size_t)i * 12 + 8)) : i + 1) {
        const uint32_t a = be32((size_t)i * 12);
        const size_t so = strings + (a & 0xFFFFFF);
        if (((a >> 24) != 0) != (slash != std::string::npos) || so + part.size() >= fst.size()) continue;
        if (fst[so + part.size()] != 0 || _strnicmp((const char*)&fst[so], part.c_str(), part.size()) != 0) continue;
        next = i;
        break;
      }
      if (!next) return false;
      if (slash == std::string::npos) {
        if (offset) *offset = be32((size_t)next * 12 + 4);
        if (size) *size = be32((size_t)next * 12 + 8);
        return true;
      }
      i = next + 1;
      end = std::min(entries, be32((size_t)next * 12 + 8));
      at = slash + 1;
    }
  }
  for (int pass = 0; pass < 2; ++pass) {
    for (uint32_t i = 1; i < entries; ++i) {
      uint32_t a = be32(i * 12);
      if (a >> 24) continue;   // directory
      size_t so = strings + (a & 0xFFFFFF);
      if (so >= fst.size()) continue;
      const char* n = (const char*)&fst[so];
      size_t maxlen = fst.size() - so;
      const char* end = static_cast<const char*>(std::memchr(n, 0, maxlen));
      if (!end || size_t(end - n) != name.size()) continue;
      bool match = pass == 0 ? (std::strncmp(n, name.c_str(), name.size()) == 0) : (_strnicmp(n, name.c_str(), name.size()) == 0);
      if (match) {
        if (offset) *offset = be32(i * 12 + 4);
        if (size) *size = be32(i * 12 + 8);
        return true;
      }
    }
  }
  return false;
}


uint32_t disc_fst_max_size() { return g_fst_max; }
bool dol_data_read(uint32_t address, void* dst, uint32_t size) {
  const auto be = [](const uint8_t* p) { return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; };
  uint8_t at[4], header[0xD8];
  if (!disc_read(0x420, at, 4)) return false;
  const uint32_t dol = be(at);
  if (!disc_read(dol, header, sizeof header)) return false;
  for (int i = 0; i < 18; ++i) {
    const uint32_t offset = be(header + i * 4), start = be(header + 0x48 + i * 4), length = be(header + 0x90 + i * 4);
    if (length && address >= start && (uint64_t)address + size <= (uint64_t)start + length)
      return disc_read(dol + offset + (address - start), dst, size);
  }
  return false;
}

// ---------------- boot ----------------
static uint32_t disc_dol_offset() {
  uint8_t hdr[4];
  if (!disc_read(0x420, hdr, 4)) die("cannot read disc DOL offset");
  return ((uint32_t)hdr[0] << 24) | ((uint32_t)hdr[1] << 16) | ((uint32_t)hdr[2] << 8) | hdr[3];
}
// Both engines are built for the retail main.dol: the recompiled one runs its code, the native one
// reads its data. A modded disc (a patched DOL, m-ex and friends) fails the SHA-1 of NTSC 1.02.
constexpr uint32_t kVanillaDolSize = 0x4385E0u;
// True for the retail NTSC 1.02 main.dol (kVanillaDolSize bytes).
static bool vanilla_dol_image(const std::vector<uint8_t>& image) {
  BCRYPT_ALG_HANDLE algorithm = nullptr;
  uint8_t digest[20];
  const uint8_t expected[20] = {0x08,0xe0,0xbf,0x20,0x13,0x4d,0xfc,0xb2,0x60,0x69,0x96,0x71,0x00,0x45,0x27,0xb2,0xd6,0xbb,0x1a,0x45};
  if (image.size() != kVanillaDolSize) return false;
  if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA1_ALGORITHM, nullptr, 0) < 0)
    die("cannot initialize game-image verification");
  NTSTATUS hash_status = BCryptHash(algorithm, nullptr, 0, (PUCHAR)image.data(), kVanillaDolSize, digest, sizeof digest);
  BCryptCloseAlgorithmProvider(algorithm, 0);
  return hash_status >= 0 && std::memcmp(digest, expected, sizeof digest) == 0;
}
bool disc_has_vanilla_dol() {
  std::vector<uint8_t> image(kVanillaDolSize);
  if (!disc_read(disc_dol_offset(), image.data(), kVanillaDolSize))
    die("this file is not a full Melee disc image. Use a clean, uncompressed Melee NTSC 1.02 ISO (a trimmed or compressed image will not work)");
  return vanilla_dol_image(image);
}
static void load_dol_from_disc() {
  const uint32_t dol_offset = disc_dol_offset();
  if (!disc_has_vanilla_dol())
    die("this disc is not an unmodified Melee NTSC 1.02 (its main.dol does not match); use a clean NTSC 1.02 ISO");
  uint8_t dh[0x100];
  if (!disc_read(dol_offset, dh, sizeof dh)) die("cannot read DOL header");
  auto be = [&](int o) { return ((uint32_t)dh[o] << 24) | ((uint32_t)dh[o + 1] << 16) | ((uint32_t)dh[o + 2] << 8) | dh[o + 3]; };
  for (int i = 0; i < 18; ++i) {
    uint32_t off = be(i * 4), addr = be(0x48 + i * 4), size = be(0x90 + i * 4);
    if (!size) continue;
    if (!disc_read(dol_offset + off, ptr(addr, size), size)) die("cannot read DOL section %d", i);
  }
  // The DOL header's bss range overlaps the loaded .sdata section; the guest's own
  // __init_data zeroes .bss/.sbss precisely and RAM starts zeroed, so do not memset here.
  log("boot: DOL loaded from disc offset %08X, bss %08X+%X, entry %08X", dol_offset, be(0xD8), be(0xDC), be(0xE0));
}

// Reproduces Slippi Dolphin's boot-time Gecko installation in guest RAM: codehandler.bin at
// 0x80001800, bootloader.gct at 0x800028B8, then the effect of running the handler once (its
// 32-bit writes and the C2 hook branches into the caves inside the table). The recompiled code
// already contains these patches; this keeps RAM identical to what the game expects to read.
static void apply_gecko_boot_ram() {
  std::memcpy(ptr(0x80001800u, (uint32_t)gecko::codehandler_bin_size), gecko::codehandler_bin, gecko::codehandler_bin_size);
  mark_ram_write(0x80001800u, (uint32_t)gecko::codehandler_bin_size);
  wr32(0x80001D6Cu, 0x4E800020u);   // USB Gecko I/O replaced by blr, as Slippi does
  wr32(0x80001800u, 0xD01F1BADu);   // handler magic
  std::memcpy(ptr(0x800028B8u, (uint32_t)gecko::bootloader_gct_size), gecko::bootloader_gct, gecko::bootloader_gct_size);
  mark_ram_write(0x800028B8u, (uint32_t)gecko::bootloader_gct_size);
  wr8(0x80001807u, 1);              // codes on
  for (size_t i = 0; i < gecko::boot_writes_count; ++i) {
    const gecko::Write& w = gecko::boot_writes[i];
    std::memcpy(ptr(w.addr, w.size), w.data, w.size);
    mark_ram_write(w.addr, w.size);
  }
  for (size_t i = 0; i < gecko::boot_hooks_count; ++i) {
    const gecko::HookInstall& h = gecko::boot_hooks[i];
    wr32(h.hook, 0x48000000u | ((h.cave_addr - h.hook) & 0x03FFFFFCu));
    uint32_t last = h.cave_addr + (h.words - 1) * 4;
    wr32(last, 0x48000000u | (((h.hook + 4) - last) & 0x03FFFFFCu));
  }
}
static void install_gecko_boot() {
#define BOOT_TABLES_NAME "Slippi code tables"
  if (!gecko::codehandler_bin_size) { log("boot: translated without " BOOT_TABLES_NAME); return; }
  apply_gecko_boot_ram();
  slippi::init();
  log("boot: " BOOT_TABLES_NAME " installed (%zu boot writes, %zu boot hooks, main GCT %zu bytes served over EXI)",
      gecko::boot_writes_count, gecko::boot_hooks_count, gecko::slippi_gct_size);
#undef BOOT_TABLES_NAME
}


// Test runs (MELEE_DIGEST_RAM=N): every N retraces the state digest also carries a hash of all of main
// RAM, so two runs that must behave the same (a function compiled or run from RAM) are compared on every
// byte the game keeps, not only on the fighters. MELEE_DIGEST_RAM_DUMP=<retrace>:<file> writes RAM at
// that retrace, to find what differs when two hashes do not match.
static uint32_t digest_ram_interval() {
  static const uint32_t n = [] { const char* v = std::getenv("MELEE_DIGEST_RAM"); return v ? (uint32_t)std::strtoul(v, nullptr, 0) : 0u; }();
  return n;
}
// MELEE_DIGEST_RAM_SKIP=<addr>+<bytes>[,...] leaves words out of the hash: the few that hold host time
// (two identical runs differ only there, e.g. 800030D8+8 and the OS time words in .sbss).
static uint64_t ram_hash() {
  static const std::vector<std::pair<uint32_t, uint32_t>> skip = [] {
    std::vector<std::pair<uint32_t, uint32_t>> out;
    if (const char* v = std::getenv("MELEE_DIGEST_RAM_SKIP"))
      for (const char* p = v; *p;) {
        char* end = nullptr;
        const uint32_t a = (uint32_t)std::strtoul(p, &end, 16);
        if (end == p || *end != '+') break;
        const uint32_t n = (uint32_t)std::strtoul(end + 1, &end, 0);
        out.push_back({(a & 0x3FFFFFFFu) & ~7u, ((a & 7u) + n + 7) / 8});   // whole 8-byte words
        p = (*end == ',') ? end + 1 : end;
      }
    return out;
  }();
  const uint64_t* p = reinterpret_cast<const uint64_t*>(ram);
  uint64_t h = 0x9E3779B97F4A7C15ull;
  for (size_t i = 0; i < ppc::CONSOLE_RAM_SIZE / 8; ++i) {   // the console's memory, as before the extra heap space
    uint64_t w = p[i];
    for (const auto& s : skip) if (i >= s.first / 8 && i < s.first / 8 + s.second) { w = 0; break; }
    h = (h ^ w) * 0x100000001B3ull; h ^= h >> 29;
  }
  return h;
}
// MELEE_TEST_PEEK=<addr>[,<addr>...]@<retrace>: logs those RAM words at that retrace (test runs).
static void test_peek_and_dump() {
  static const auto peek = [] {
    std::pair<std::vector<uint32_t>, uint32_t> out{{}, 0};
    const char* v = host::test_env::getenv("MELEE_TEST_PEEK");
    if (!v) return out;
    const char* at = std::strchr(v, '@');
    if (!at) return out;
    out.second = (uint32_t)std::strtoul(at + 1, nullptr, 0);
    for (const char* p = v; p < at;) {
      char* end = nullptr;
      const uint32_t a = (uint32_t)std::strtoul(p, &end, 16);
      if (end == p) break;
      out.first.push_back(a);
      p = (*end == ',') ? end + 1 : end;
    }
    return out;
  }();
  if (!peek.first.empty() && g_retraces == peek.second)
    for (uint32_t a : peek.first) log("peek %08X = %08X", a, try_ptr(a, 4) ? rd32(a) : 0u);
  static const auto dump = [] {
    std::pair<uint32_t, std::string> out{0, {}};
    const char* v = std::getenv("MELEE_DIGEST_RAM_DUMP");
    if (!v) return out;
    const char* colon = std::strchr(v, ':');
    if (!colon) return out;
    out.first = (uint32_t)std::strtoul(v, nullptr, 0);
    out.second = colon + 1;
    return out;
  }();
  // MELEE_TEST_WIDESCREEN_TOGGLES=<retrace>[,<retrace>...]: flips Slippi widescreen at those retraces,
  // as the settings panel would (a switch during a session, in hidden test runs).
  static const std::vector<uint32_t> toggles = [] {
    std::vector<uint32_t> out;
    if (const char* v = host::test_env::getenv("MELEE_TEST_WIDESCREEN_TOGGLES"))
      for (const char* p = v; *p;) { char* end = nullptr; out.push_back((uint32_t)std::strtoul(p, &end, 0)); if (end == p) break; p = (*end == ',') ? end + 1 : end; }
    return out;
  }();
  if (std::find(toggles.begin(), toggles.end(), g_retraces) != toggles.end()) {
    slippi::request_widescreen(!slippi::widescreen());
    log("test: widescreen switched %s at retrace %u", slippi::widescreen() ? "off" : "on", g_retraces);
  }
  if (!dump.second.empty() && g_retraces == dump.first) {
    if (FILE* f = std::fopen(dump.second.c_str(), "wb")) {
      std::fwrite(ram, 1, ppc::RAM_SIZE, f);
      std::fclose(f);
      log("ram: written to %s at retrace %u", dump.second.c_str(), g_retraces);
    }
  }
}

void init_state_digest() {
  if (!options.state_digest.empty()) {
    g_state_digest = std::fopen(options.state_digest.c_str(), "w");
    if (!g_state_digest) die("cannot open state digest");
    std::fprintf(g_state_digest, "frame,rng,scene");
    for (unsigned slot = 0; slot < 6; ++slot)
      for (const char* field : {"present", "stocks", "action", "anim_frame", "pos_x", "pos_y", "pos_z",
                                "vel_x", "vel_y", "vel_z", "percent", "facing"})
        std::fprintf(g_state_digest, ",p%u_%s", slot, field);
    std::fprintf(g_state_digest, ",scene_major,match_frame");
    if (digest_ram_interval()) std::fprintf(g_state_digest, ",ram");
    std::fputc('\n', g_state_digest);
  }
}

namespace {
struct GuestHeapCall { uint32_t handle = 0, requested = 0, caller = 0, stack = 0; bool available = false; };
thread_local GuestHeapCall g_guest_heap_call;
void record_guest_heap_call(ppc::Context& c) {
  g_guest_heap_call = {c.r[3], c.r[4], c.lr, c.r[1], true};
}
bool heap_trace_read32(uint32_t address, uint32_t& value) {
  if (!try_ptr(address, 4)) return false;
  value = rd32(address);
  return true;
}
bool heap_trace_literal(uint32_t address, const char* literal) {
  const size_t bytes = std::strlen(literal) + 1;
  const uint8_t* data = try_ptr(address, static_cast<uint32_t>(bytes));
  return data && std::memcmp(data, literal, bytes) == 0;
}
void trace_guest_heap_assert(ppc::Context& c) {
  // guest_002.cpp: before its __assert call, r24=Handle*, r30=32-byte-rounded request,
  // and the allocator's caller LR is at r1+60. The __assert entry hook runs BEFORE its
  // prologue overwrites r30 (guest_130.cpp:6532-6538), including direct C++ callers.
  if (c.lr != 0x80015098u || c.r[4] != 233u || !heap_trace_literal(c.r[3], "lbmemory.c")) return;
  const uint32_t handle = c.r[24], rounded = c.r[30];
  uint32_t saved_caller = 0;
  const bool have_saved_caller = c.r[1] <= 0xFFFFFFC3u && heap_trace_read32(c.r[1]+60u, saved_caller);
  const bool have_original = g_guest_heap_call.available && g_guest_heap_call.handle == handle &&
    ((g_guest_heap_call.requested + 31u) & ~31u) == rounded && g_guest_heap_call.stack >= 56u &&
    g_guest_heap_call.stack - 56u == c.r[1];
  log("[guest-heap] failure retrace=%u assert=lbmemory.c:233 assert_lr=%08X heap=%08X rounded=%08X "
      "caller=%08X caller_available=%u original_requested=%08X original_available=%u", retrace_count(),
      c.lr, handle, rounded, have_saved_caller ? saved_caller : have_original ? g_guest_heap_call.caller : 0u,
      (unsigned)(have_saved_caller || have_original), have_original ? g_guest_heap_call.requested : 0u,
      (unsigned)have_original);
  log("[guest-heap] registers sp=%08X r24=%08X r25=%08X r26=%08X r27=%08X r29=%08X r30=%08X r31=%08X cr=%08X",
      c.r[1], c.r[24], c.r[25], c.r[26], c.r[27], c.r[29], c.r[30], c.r[31], ppc::mfcr(c));
  const auto snapshot = guest_heap_trace::inspect(handle, heap_trace_read32);
  log("[guest-heap] bounds=%08X..%08X first=%08X blocks=%u free=%08X largest_gap=%08X "
      "complete=%u error=%s", snapshot.lo, snapshot.hi, snapshot.first, (unsigned)snapshot.count,
      snapshot.free, snapshot.largest_gap, (unsigned)snapshot.complete, snapshot.error ? snapshot.error : "none");
  for (size_t i = 0; i < snapshot.count; ++i) {
    const auto& block = snapshot.blocks[i];
    log("[guest-heap] block=%u descriptor=%08X next=%08X address=%08X size=%08X",
        (unsigned)i, block.descriptor, block.next, block.address, block.size);
  }
  // Exact retail Allocator offsets from guest_002.cpp, not a host-native struct cast.
  for (uint32_t offset : {0u, 4u, 0x62Cu, 0x630u, 0x634u, 0x698u, 0x69Cu}) {
    uint32_t value = 0;
    const uint32_t address = 0x804318B0u + offset;
    if (heap_trace_read32(address, value)) log("[guest-heap] allocator+%03X=%08X", offset, value);
    else log("[guest-heap] allocator+%03X unreadable", offset);
  }
  log_flush();
}
} // namespace
void install_guest_heap_trace() {
  static bool installed = false;
  const char* requested = std::getenv("MELEE_TRACE_GUEST_HEAP");
  if (installed || !requested || std::strcmp(requested, "1") || !options.no_gc_adapter) return;
  installed = true;
  // enter() is present in compiled functions and interpret() entries, so this catches direct
  // compiled __assert calls. Entirely RAM-local branches can bypass entry hooks; the assert-site
  // register capture remains available if __assert itself reaches its known compiled entry.
  ppc::add_entry_hook(0x80014FC8u, record_guest_heap_call);
  ppc::add_entry_hook(0x80388220u, trace_guest_heap_assert);
  log("[guest-heap] opt-in retail allocator failure hooks installed; no allocation behavior changes");
}

void boot_setup() {
  // The launcher's frames went through the same display copy; the game starts as if it were first.
  g_frame_submitted = false;
  install_guest_heap_trace();
  init_state_digest();
  if (!options.state_trace.empty()) {
    g_state_trace = std::fopen(options.state_trace.c_str(), "w");
    if (!g_state_trace) die("cannot open state trace");
    std::fprintf(g_state_trace, "retrace,cpu,ram,aram,events\n");
  }
  ram = (uint8_t*)std::calloc(ppc::LAUNCHER_RAM_END + 64, 1);
  aram = (uint8_t*)std::calloc(0x01000000, 1);
  ax::set_memory({rd16, rd32, wr16, wr32, aram, 0x01000000});
  ax::set_voice_trace(std::getenv("MELEE_TRACE_AX_SFX") ? trace_ax_voice
                                                        : nullptr);
  ax::set_frame_trace(std::getenv("MELEE_TRACE_AX_VOICES") ? trace_ax_frame : nullptr);
  ax::reset();
  cpu = new ppc::Context();
  std::memset(cpu, 0, sizeof *cpu);
  if (!ram || !aram) die("out of memory");
  std::memset(g_mmio, 0, sizeof g_mmio);

  load_dol_from_disc();

  // Low memory, mirroring Dolphin's Boot_BS2Emu.cpp (GC path) plus what the apploader leaves.
  disc_read(0, ptr(0x80000000, 0x20), 0x20);              // disc id
  wr32(0x80000020, 0x0D15EA5E);                      // booted from bootrom
  // Physical memory size: the console's.
  const uint32_t ram_size = ppc::CONSOLE_RAM_SIZE;
  wr32(0x80000028, ram_size);
  wr32(0x8000002C, 0x10000006);                      // console type (Dolphin reports devkit)
  wr32(0x80000030, 0);                               // arena lo (0 = use linker default)
  wr32(0x800000CC, 0);                               // NTSC
  wr32(0x800000D0, 0x01000000);                      // ARAM size
  wr32(0x800000F0, ram_size);                        // simulated memory size
  wr32(0x800000F8, 0x09A7EC80);                      // bus clock
  wr32(0x800000FC, 0x1CF7C580);                      // cpu clock
  wr32(0x80000300, 0x4C000064);                      // rfi stubs
  wr32(0x80000800, 0x4C000064);
  wr32(0x80000C00, 0x4C000064);
  const uint64_t tb = console_epoch_ticks();
  // Like Dolphin: the timebase register starts near zero; 0x800030D8 holds the epoch adjust
  // that __OSGetSystemTime adds to mftb.
  wr32(0x800030D8, (uint32_t)(tb >> 32));
  wr32(0x800030DC, (uint32_t)tb);
  cpu->tb = 0;

  // Apploader: FST at the top of RAM, arena hi below it.
  if (!valid_range(0, g_fst_max, ppc::RAM_SIZE) || g_fst_size > g_fst_max) die("invalid FST size");
  uint32_t fst_addr = (ppc::RAM_BASE + ram_size - g_fst_max) & ~31u;
  if (!disc_read(g_fst_offset, ptr(fst_addr, g_fst_size), g_fst_size)) die("cannot read FST");
  wr32(0x80000038, fst_addr);
  g_fst_addr = fst_addr;
  wr32(0x8000003C, g_fst_max);
  wr32(0x80000034, fst_addr); // arena hi
  log("boot: FST %u bytes at %08X (max %X), arena hi %08X", g_fst_size, fst_addr, g_fst_max, fst_addr);
  install_gecko_boot();
  // MELEE_TEST_INTERPRET=<addr>[,<addr>...]: run those functions in the interpreter on any disc, so
  // interpreted and compiled behaviour can be compared on the vanilla game. Test runs only (hidden
  // and headless runs never open the GameCube adapter, which is what marks them here).
  if (const char* v = host::test_env::getenv("MELEE_TEST_INTERPRET"); v && options.no_gc_adapter) {
    for (const char* p = v; *p;) {
      char* end = nullptr;
      const uint32_t a = (uint32_t)std::strtoul(p, &end, 16);
      if (end == p) break;
      log("test: %08X %s %s", a, symbol_name(a), ppc::redirect_to_interpreter(a) ? "runs in the interpreter" : "could not be redirected");
      p = (*end == ',') ? end + 1 : end;
    }
  }

  cpu->msr = 0x00002030u | 0x8000u;                  // FP | DR | IR | EE
  cpu->fpscr = 0;
  ppc::update_mxcsr(*cpu);
  g_next_frame = std::chrono::steady_clock::now();
}

// ---------------- guest calls from host ----------------
static void (*g_after_guest_call)(uint32_t) = nullptr;
void call_guest(uint32_t addr, uint32_t r3, uint32_t r4, uint32_t r5, uint32_t r6) {
  ppc::Context& c = *cpu;
  uint32_t saved_lr = c.lr;
  // A callback delivered at a poll (an interrupt on the console) may find the interrupted function
  // between saving its LR into its caller's frame (stw r0,4(r1)) and making its own frame (stwu).
  // The callback's prologue writes 4(r1) as well, so on the same r1 it overwrote that saved LR with 0
  // and the interrupted function returned to address 0 (the ACE sound crash). The console's interrupt
  // path gives handlers a frame of their own; so does this: r1 moves below a back-chained frame.
  const uint32_t saved_r1 = c.r[1];
  if (saved_r1 >= 0x80000100u && saved_r1 < 0x81800000u) {
    c.r[1] = (saved_r1 - 0x40u) & ~7u;
    wr32(c.r[1], saved_r1);
  }
  c.r[3] = r3; c.r[4] = r4; c.r[5] = r5; c.r[6] = r6;
  c.lr = 0;
  ppc::call(c, ram, addr);
  c.lr = saved_lr;
  c.r[1] = saved_r1;
  if (g_after_guest_call) g_after_guest_call(addr);
}
void set_after_guest_call(void (*hook)(uint32_t addr)) { g_after_guest_call = hook; }

// ---------------- events ----------------
void post_completion(Completion fn) { g_completions.push_back(std::move(fn)); }
void set_pe_finish_pending() { g_pe_finish_pending = true; }
// The file table's address for the host's own lookups. Says so once, and puts the pointer back,
// when low memory no longer holds it.
uint32_t disc_fst_addr() {
  if (!g_fst_addr) return rd32(0x80000038u);
  const uint32_t now = rd32(0x80000038u);
  if (now != g_fst_addr) {
    static bool told = false;
    if (!told) {
      told = true;
      log("low memory: the file table pointer at 80000038 was overwritten (now %08X, was %08X); put back", now, g_fst_addr);
    }
    wr32(0x80000038u, g_fst_addr);
  }
  return g_fst_addr;
}
void set_pe_token_pending(uint16_t token) { g_pe_token = token; g_pe_token_pending = true; }
bool exit_requested() { return g_exit; }
void request_exit(int code) { g_exit_code.store(code); g_exit.store(true); }
static std::atomic<bool> g_replay_viewing{false};
void set_replay_viewing(bool on) { g_replay_viewing.store(on); }
void request_user_exit() { request_exit(g_replay_viewing.load() ? kViewerClosedExit : 0); }
void request_restart() {
  // Start the replacement first and only then ask for a clean shutdown: if the launch fails there
  // is nothing to recover to, so the running game is left alone rather than closed into nothing.
  wchar_t exe[MAX_PATH];
  if (!GetModuleFileNameW(nullptr, exe, MAX_PATH)) { log("restart: cannot find this executable"); return; }
  std::wstring cmd = GetCommandLineW();
  STARTUPINFOW si{}; si.cb = sizeof si; PROCESS_INFORMATION pi{};
  // The new process must not inherit the window or the adapter, so it waits for this one to go.
  if (!CreateProcessW(exe, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
    log("restart: CreateProcess failed, error %lu", (unsigned long)GetLastError());
    return;
  }
  CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
  log("restart: relaunched, shutting down this instance");
  request_exit(0);
}

int exit_code() { return g_exit_code.load(); }
uint32_t retrace_count() { return g_retraces; }
uint32_t profiler_frame_id() { return g_profiler_frame.load(std::memory_order_relaxed); }
const std::vector<uint32_t>& slow_sim_frames() { return g_slow_sim_frames; }
// The VI retrace is periodic in virtual time, like the hardware interrupt: `g_next_retrace_tb`
// is the timebase value of the next retrace. A sleeping guest (wait_event) jumps time straight
// to that boundary; a guest that busy-waits with interrupts enabled advances time in small steps
// at HLE entry points and loop polls and takes the retrace when it crosses the boundary (Slippi's
// lag-reduction code waits for pad data that the retrace path produces).
static uint64_t g_next_retrace_tb = TB_PER_FRAME;
static bool g_in_retrace = false;
bool retrace_due() { return cpu->tb >= g_next_retrace_tb && !g_in_retrace; }
uint64_t next_retrace_tb() { return g_next_retrace_tb; }
void advance_time(uint64_t ticks) { cpu->tb += ticks; }
static void advance_frame() {
  if (cpu->tb < g_next_retrace_tb) cpu->tb = g_next_retrace_tb;   // idle: jump to the boundary
  g_next_retrace_tb += TB_PER_FRAME;
}

void deliver_interrupt(uint32_t number) {
  // __OSInterruptHandlerTable lives at 0x80003040 (OS_INTERRUPTTABLE_ADDR).
  uint32_t handler = rd32(0x80003040u + number * 4);
  if (!handler) return;
  uint32_t context = rd32(0x800000D4u);  // OS current context (virtual address)
  ppc::Context& c = *cpu;
  ppc::Context saved = c;                // handlers clobber registers; restore like an rfi would
  bool was = g_in_interrupt;
  g_in_interrupt = true;
  try {
    call_guest(handler, number, context);
  } catch (const LoadContextUnwind&) {
  }
  g_in_interrupt = was;
  uint64_t tb = c.tb;
  c = saved;
  c.tb = tb;
  ppc::update_mxcsr(c);
}

static void fire_due_alarms(bool force);
static bool deliver_completions(bool force);

static void validate_alarm_queue(const char* where);
// Set when the game hands over the frame's picture (the display copy): from then until the retrace it
// is only waiting, so its polls may wait for real time without delaying any game work.
void note_frame_submitted() { g_frame_submitted = true; }

// The game's own stack (64 KB on the console) running past its end. Calls that deep also run this
// program's stack out, so the reports of it are all the same exception C00000FD with thirty-two host
// frames and no word on what called itself: by then the game has written over its own data below
// the stack, and the last thing seen is a stray write. This notes the game's call chain the first
// time the stack pointer is found past the end (and again 128 KB further), which is what a later
// crash line needs above it. It changes nothing: the console overruns the same memory the same way.
static void note_guest_stack_overrun() {
  constexpr uint32_t kCurrentThread = 0x800000E4u, kStackBase = 0x304u, kStackEnd = 0x308u;
  static uint32_t noted_below = 0;   // how far past the end the last note was, +1
  if (!ram || !cpu) return;
  const uint32_t thread = rd32(kCurrentThread);
  if (thread - ppc::RAM_BASE >= ram_size - 0x310u) return;
  // MELEE_TEST_GUEST_STACK_KB=<n> (tests): the stack counts as n KB, so ordinary calls run past it.
  static const uint32_t test_kb = [] { const char* v = host::test_env::getenv("MELEE_TEST_GUEST_STACK_KB"); return v ? (uint32_t)std::atoi(v) : 0u; }();
  const uint32_t base = rd32(thread + kStackBase), sp = cpu->r[1];
  const uint32_t end = test_kb ? base - test_kb * 1024u : rd32(thread + kStackEnd);
  if (end - ppc::RAM_BASE >= ram_size || base <= end || sp >= end || sp - ppc::RAM_BASE >= ram_size) return;
  const uint32_t past = end - sp;
  if (noted_below && past < noted_below - 1 + 128u * 1024u) return;
  noted_below = past + 1;
  // Walk the back chain: each frame holds the caller's frame address, and the caller's return address beside it.
  struct Count { uint32_t function; uint32_t calls; };
  std::vector<Count> counts;
  std::string inner, outer;
  std::vector<uint32_t> chain;
  for (uint32_t at = sp; chain.size() < 100000;) {
    const uint32_t up = rd32(at);
    if (up <= at || up - ppc::RAM_BASE >= ram_size - 8u) break;
    chain.push_back(rd32(up + 4));
    at = up;
  }
  auto function_of = [](uint32_t lr) {
    size_t lo = 0, hi = guest::name_table_count;
    while (lo < hi) { const size_t mid = (lo + hi) / 2; if (guest::name_table[mid].addr <= lr) lo = mid + 1; else hi = mid; }
    return lo ? guest::name_table[lo - 1].addr : 0u;
  };
  for (uint32_t lr : chain) {
    const uint32_t f = function_of(lr);
    auto it = std::find_if(counts.begin(), counts.end(), [&](const Count& c) { return c.function == f; });
    if (it == counts.end()) counts.push_back({f, 1}); else ++it->calls;
  }
  std::sort(counts.begin(), counts.end(), [](const Count& a, const Count& b) { return a.calls > b.calls; });
  std::string most;
  for (size_t i = 0; i < counts.size() && i < 6; ++i) { char t[96]; std::snprintf(t, sizeof t, "%s%s x%u", i ? ", " : "", symbol_name(counts[i].function), counts[i].calls); most += t; }
  for (size_t i = 0; i < chain.size() && i < 10; ++i) { inner += i ? " < " : ""; inner += symbol_name(chain[i]); }
  for (size_t i = chain.size() > 6 ? chain.size() - 6 : 0; i < chain.size(); ++i) { outer += outer.empty() ? "" : " < "; outer += symbol_name(chain[i]); }
  uint32_t major = 0, minor = 0, match_frame = 0;
  current_scene(&major, &minor, &match_frame);
  log("stack: the game's own stack is %u KB past its end (%u KB of stack, %zu calls deep, scene %02X:%02X, retrace %u). Most repeated: %s",
      past / 1024, (base - end) / 1024, chain.size(), major, minor, g_retraces, most.c_str());
  log("stack: innermost calls: %s | outermost: %s", inner.c_str(), outer.c_str());
  log_flush();
}

void pump_completions() {
  // Called from HLE entry points the guest polls. Virtual time flows a little so periodic
  // alarms (pad sampling) fire even in loops that never sleep. Nothing is delivered while the
  // guest has interrupts disabled; ppc::mtmsr flushes when they come back on.
  note_guest_stack_overrun();
  advance_time(2048);
  hle::dvd_poll();
  validate_alarm_queue("hle entry");
  if (!ppc::interrupts_on(*cpu)) return;
  fire_due_alarms(false);
  // Slippi's lag reduction busy-waits for the retrace with interrupts on, and each poll moves
  // console time on: without this, time raced ahead of the clock and a frame's audio blocks went out
  // together. Once the frame is submitted, a block that is due waits for its real time (the AI
  // interrupt's 5 ms rhythm on the console). Game work before the display copy is never delayed.
  if (g_frame_submitted && !options.fast) {
    static const bool pace = [] { const char* v = std::getenv("MELEE_AUDIO_PACING"); return !(v && *v == '0'); }();
    const uint64_t due = hle::audio_next_due();
    if (pace && due && cpu->tb >= due && due < g_next_retrace_tb) wait_until_console_time(due);
  }
  hle::audio_tick(false);
  deliver_completions(false);
  if (cpu->tb >= g_next_retrace_tb && !g_in_retrace) retrace();   // periodic VI interrupt during busy waits
}

// ---- audio blocks at their 5 ms times during the frame wait (Static Recomp) ----
// The scene loop waits for the next frame by asking lb_80019894 how many pad samples are queued and
// polling until there is one. On the console the audio interface interrupt fires every 5 ms during
// that wait and the DSP renders one block each time; here console time used to run straight to the
// retrace in small poll steps, so a frame's three or four blocks went out together (a ~17 ms burst
// the output buffer had to absorb, the main cost in sound latency). While the answer is "none yet",
// wait for the next block's real time and play it; the retrace, the pad sample and frame timing are
// unchanged.
}  // namespace host
namespace hle { uint64_t audio_next_due(); }
namespace host {
namespace {
ppc::Fn g_pad_queue_count = nullptr;
void pad_queue_count_paced(ppc::Context& c, uint8_t* m) {
  g_pad_queue_count(c, m);
  static const bool enabled = [] { const char* v = std::getenv("MELEE_AUDIO_PACING"); return !(v && *v == '0'); }();
  static const bool trace = [] { const char* v = std::getenv("MELEE_AUDIO_PACING_TRACE"); return v && *v == '1'; }();
  static uint64_t calls, has_pad, irq_off, no_due, past, steps;
  if (trace && ++calls % 600 == 0)
    log("audio pacing (recomp): %llu calls, %llu steps; pad queued %llu, interrupts off %llu, not due/none %llu, past retrace %llu",
        (unsigned long long)calls, (unsigned long long)steps, (unsigned long long)has_pad, (unsigned long long)irq_off,
        (unsigned long long)no_due, (unsigned long long)past);
  if (c.r[3] != 0) { ++has_pad; return; }
  if (!enabled || options.fast) return;
  if (!ppc::interrupts_on(c)) { ++irq_off; return; }
  const uint64_t due = hle::audio_next_due();
  if (!due || c.tb >= due) { ++no_due; return; }
  if (!wait_until_console_time(due)) { ++past; return; }   // due after the retrace: the retrace wait covers it
  hle::audio_tick(false);
  ++steps;
}
}  // namespace
ppc::Fn g_idle_poll = nullptr;
// lb_800195D0: the scene loop's idle poll. With Slippi's codes the wait loop around it is theirs, so
// pace here: when no pad sample is queued yet (the game is waiting), play the next block at its time.
void idle_poll_paced(ppc::Context& c, uint8_t* m) {
  static const bool trace = [] { const char* v = std::getenv("MELEE_AUDIO_PACING_TRACE"); return v && *v == '1'; }();
  static uint64_t calls;
  if (trace && ++calls % 600 == 0) log("audio pacing (recomp): idle poll %llu calls", (unsigned long long)calls);
  if (g_pad_queue_count) {
    const ppc::Context saved = c;
    g_pad_queue_count(c, m);          // how many pad samples are queued (reads only)
    const uint32_t queued = c.r[3];
    const uint64_t tb = c.tb;
    c = saved; c.tb = tb;
    if (queued == 0) {
      static const bool enabled = [] { const char* v = std::getenv("MELEE_AUDIO_PACING"); return !(v && *v == '0'); }();
      const uint64_t due = hle::audio_next_due();
      if (enabled && !options.fast && ppc::interrupts_on(c) && due && c.tb < due && wait_until_console_time(due))
        hle::audio_tick(false);
    }
  }
  g_idle_poll(c, m);
}
// OSGetTime is the console's time since 2000-01-01: the boot ROM loads the timebase register from
// the clock before a game starts. Here the timebase starts at zero and the date sits in the OS
// adjust at 0x800030D8, which only __OSGetSystemTime adds. So everything that turned OSGetTime
// into a date read January 1, 2000 at every start: the date in the save file's comment, and a mod
// stage that shows a clock or changes with the season.
// Every caller gets the dated time now, except __OSGetSystemTime (8034C410..8034C474), which adds
// the adjust itself. The same three timebase reads as the game's function, so emulated time
// advances exactly as it did; differences between two readings are unchanged.
static void os_get_time_dated(ppc::Context& c, uint8_t*) {
  ppc::enter(c, 0x8034C3F0u);
  uint32_t hi, lo, again;
  do {
    hi = (uint32_t)(ppc::read_tb(c) >> 32);
    lo = (uint32_t)ppc::read_tb(c);
    again = (uint32_t)(ppc::read_tb(c) >> 32);
  } while (hi != again);
  ppc::cr_set_s(c, 0, (int32_t)hi, (int32_t)again);
  uint64_t time = ((uint64_t)hi << 32) | lo;
  if (c.lr < 0x8034C410u || c.lr >= 0x8034C474u)
    time += ((uint64_t)rd32(0x800030D8u) << 32) | rd32(0x800030DCu);
  c.r[3] = (uint32_t)(time >> 32); c.r[4] = (uint32_t)time; c.r[5] = again;
}
// The console clock when the game starts, in timebase ticks since 2000-01-01 (--time-base presets
// it, which is what keeps a test run repeatable). Dolphin presets the timebase from the RTC the
// same way. The console's clock holds local time, so this is the local wall-clock reading taken as
// if it were UTC: a stage that shows the time of day, or a save's date, reads it from here.
uint64_t console_epoch_ticks() {
  static const uint64_t value = [] {
    if (options.time_base) return options.time_base;
    const std::time_t now = std::time(nullptr);
    std::tm local{};
    localtime_s(&local, &now);
    const long long local_secs = _mkgmtime64(&local);
    const long long GC_EPOCH = 946684800ll;
    return (uint64_t)(local_secs > GC_EPOCH ? local_secs - GC_EPOCH : 0) * TB_HZ;
  }();
  return value;
}
void install_console_clock() {
  if (!ppc::redirect_to_host(0x8034C3F0u, os_get_time_dated)) log("clock: OSGetTime keeps the time since start (not replaced)");
}

// Two switches over lines of Slippi's code set that the game was translated both ways for
// (recomp/gecko.py: TWO_WAY_TEXT and the "Results Screen Offline" port codes), kept as Slippi Dolphin
// plays: everything unlocked always, and the results screen after an offline VS match only (a network
// session, from matchmaking to the end of the match, has none). Once per controller read (hle_pad.cpp).
void apply_code_switches() {
  gecko::option_unlock_all = true;
  gecko::option_offline_results = slippi::online::session_mode() < 0;
}
// The heap stop (lbmemory.c:233, `memp_kouho`): one line with the heap that had no room and the title
// demo's draw, so a report names the cause.
static void report_heap_stop_lines(uint32_t handle, uint32_t rounded, uint32_t caller) {
  static bool told = false;   // the entry hook and the panic itself can both come here for one stop
  if (told) return;
  told = true;
  const auto heap = guest_heap_trace::inspect(handle, heap_trace_read32);
  log("heap: no room in a fixed heap: handle %08X, %08X..%08X (%u bytes), asked %u, free %u, largest gap %u, %u blocks%s, asked by %08X",
      handle, heap.lo, heap.hi, heap.hi - heap.lo, rounded, heap.free, heap.largest_gap, (unsigned)heap.count,
      heap.complete ? "" : " (list not read to its end)", caller);
  constexpr uint32_t kPicks = 0x8049E548u;
  if (try_ptr(kPicks, 0x10))
    log("heap: title demo draw: fighters %02X %02X %02X %02X, costumes %02X %02X %02X %02X, stage %04X", rd8(kPicks), rd8(kPicks + 1),
        rd8(kPicks + 2), rd8(kPicks + 3), rd8(kPicks + 4), rd8(kPicks + 5), rd8(kPicks + 6), rd8(kPicks + 7), rd16(kPicks + 0xC));
  log_flush();
}
// From the panic itself. At the entry of OSPanic the stack holds the frame of the panic helper (80388278), then
// __assert's, where the size asked was saved (+0x18), then the allocator's, which holds __assert's
// return address (+4) and, above its 0x38 bytes, its own caller's. r24 is still the heap's handle:
// neither function in between uses it. Anything that does not match this exactly prints nothing.
void report_heap_panic(ppc::Context& c) {
  uint32_t helper = c.r[1], assert_frame = 0, allocator = 0, back = 0, rounded = 0, caller = 0;
  if (c.lr != 0x80388300u || !heap_trace_read32(helper, assert_frame) || !heap_trace_read32(assert_frame, allocator) ||
      allocator > 0xFFFFFFC3u || !heap_trace_read32(allocator + 4u, back) || back != 0x80015098u ||
      assert_frame > 0xFFFFFFE7u || !heap_trace_read32(assert_frame + 0x18u, rounded)) return;
  if (!heap_trace_read32(allocator + 60u, caller)) caller = 0;
  report_heap_stop_lines(c.r[24], rounded, caller);
}
// The object heaps when HSD_MemAlloc stops (memory.c:52), one line each, as the SDK keeps them:
// HeapArray (804D7360) points at NumHeaps (804D7364) entries of {size, free list, used list}, and
// each cell of a list is {previous, next, size}. Anything unreadable prints nothing.
void report_object_memory() {
  static bool told = false;
  if (told) return;
  told = true;
  uint32_t heaps = 0, count = 0, current = 0;
  if (!heap_trace_read32(0x804D7360u, heaps) || !heap_trace_read32(0x804D7364u, count) || !heap_trace_read32(0x804D5C08u, current)) return;
  if (heaps < 0x80003000u || heaps >= ppc::RAM_BASE + ppc::RAM_SIZE || !count || count > 64u) return;
  const auto walk = [](uint32_t cell, uint32_t& total, uint32_t& largest, uint32_t& cells) {
    for (uint32_t guard = 0; cell && guard < 100000u; ++guard) {
      uint32_t next = 0, size = 0;
      if (cell < 0x80003000u || cell >= ppc::RAM_BASE + ppc::RAM_SIZE || !heap_trace_read32(cell + 4u, next) || !heap_trace_read32(cell + 8u, size)) return false;
      total += size; largest = std::max(largest, size); ++cells;
      cell = next;
    }
    return cell == 0;
  };
  for (uint32_t i = 0; i < count; ++i) {
    uint32_t size = 0, free_list = 0, used_list = 0;
    if (!heap_trace_read32(heaps + i * 12u, size) || !heap_trace_read32(heaps + i * 12u + 4u, free_list) ||
        !heap_trace_read32(heaps + i * 12u + 8u, used_list)) return;
    if ((int32_t)size <= 0) continue;   // a slot no heap uses
    uint32_t free_bytes = 0, largest = 0, free_cells = 0, used_bytes = 0, largest_used = 0, used_cells = 0;
    const bool whole = walk(free_list, free_bytes, largest, free_cells) & walk(used_list, used_bytes, largest_used, used_cells);
    log("heap: object memory %u%s: %u bytes, free %u in %u pieces (largest %u), used %u in %u blocks%s", i,
        i == current ? " (current)" : "", size, free_bytes, free_cells, largest, used_bytes, used_cells,
        whole ? "" : " (lists not read to their end)");
    // The largest blocks of the heap that ran out: a scene file loads as one block of its own size,
    // so these figures name what filled it when set beside the files asked for (next line).
    if (i == current) {
      std::vector<uint32_t> sizes;
      uint32_t cell = used_list;
      for (uint32_t guard = 0; cell && guard < 100000u; ++guard) {
        uint32_t next = 0, bytes = 0;
        if (cell < 0x80003000u || cell >= ppc::RAM_BASE + ppc::RAM_SIZE || !heap_trace_read32(cell + 4u, next) || !heap_trace_read32(cell + 8u, bytes)) break;
        sizes.push_back(bytes);
        cell = next;
      }
      std::sort(sizes.begin(), sizes.end(), [](uint32_t x, uint32_t y) { return x > y; });
      std::string text;
      for (size_t k = 0; k < sizes.size() && k < 10; ++k) text += (k ? ", " : "") + std::to_string(sizes[k]);
      if (!text.empty()) log("heap: its largest blocks: %s", text.c_str());
    }
  }
  log_flush();
}
void install_audio_pacing() {
  if (ppc::Fn previous = ppc::set_hook(0x80019894u, pad_queue_count_paced)) g_pad_queue_count = previous;
  else log("audio: frame-wait pacing not installed (lb_80019894 not found)");
  if (ppc::Fn previous = ppc::set_hook(0x800195D0u, idle_poll_paced)) g_idle_poll = previous;
  else log("audio: frame-wait pacing not installed (lb_800195D0 not found)");
}

// Diagnostic: the OSAlarm queue must only ever link alarms whose handlers are code. A corrupt
// link is reported at the first HLE entry after it appears so the call trace points at the writer.
static void validate_alarm_queue(const char* where) {
  static bool reported = false;
  if (reported) return;
  const uint32_t ram_end = 0x81800000u;
  uint32_t a = rd32(gs::AlarmQueue), prev = 0;
  for (int guard = 0; a && guard < 64; ++guard) {
    bool bad = a < 0x80003000u || a >= ram_end - 24u;
    uint32_t handler = bad ? 0 : rd32(a);
    // Handlers live in the DOL's text or in the Slippi code table caves; nothing else is code.
    bool code = (handler >= 0x80003100u && handler < 0x803B7240u) || (handler >= 0x8065C000u && handler < 0x8071B000u);
    if (!bad) bad = !code || (handler & 3) || rd32(a + 16) != prev;
    if (bad) {
      reported = true;
      log("ALARM QUEUE CORRUPT (%s): entry %08X handler %08X prev %08X (expected %08X) next %08X head %08X tail %08X retrace %u",
          where, a, handler, bad && a >= 0x80003000u && a < ram_end - 24u ? rd32(a + 16) : 0, prev, a >= 0x80003000u && a < ram_end - 24u ? rd32(a + 20) : 0,
          rd32(gs::AlarmQueue), rd32(gs::AlarmQueue + 4), g_retraces);
      ppc::fatal(*cpu, "alarm queue corrupt", a);
      return;
    }
    prev = a; a = rd32(a + 20);
  }
}

static void fire_due_alarms(bool force) {
  // OSAlarm queue head lives in the SDK's static AlarmQueue; fire through the installed
  // decrementer exception handler (OSExceptionTable[8] at 0x80003000 + 8*4) so the guest's
  // own callback logic runs. The handler expects an exception frame; the asm wrapper just
  // saves GPRs into the context and tail-calls DecrementerExceptionCallback, which processes
  // one alarm and re-arms periodic ones, so loop while the head is due.
  static bool firing = false;
  if (firing) return;
  if (!force && !ppc::interrupts_on(*cpu)) return;
  firing = true;
  for (int guard = 0; guard < 16; ++guard) {
    validate_alarm_queue(guard ? "after previous alarm handler" : "entry");
    uint32_t head = rd32(gs::AlarmQueue);
    if (!head) break;
    uint64_t fire = ((uint64_t)rd32(head + 8) << 32) | rd32(head + 12);
    // Alarm times are OS system time: timebase + the adjust at 0x800030D8.
    uint64_t adjust = ((uint64_t)rd32(0x800030D8u) << 32) | rd32(0x800030DCu);
    if ((int64_t)fire > (int64_t)(cpu->tb + adjust)) break;
    uint32_t handler = rd32(0x80003000u + 8 * 4);
    if (!handler) break;
    uint32_t context = rd32(0x800000D4u);
    static int reported = 0;
    if (options.trace_calls && reported++ < 40)
      log("[alarm] head=%08X fire=%llu tb=%llu handler=%08X cb=%08X period=%llu", head, fire, cpu->tb,
          handler, rd32(head), ((uint64_t)rd32(head + 24) << 32) | rd32(head + 28));
    ppc::Context& c = *cpu;
    ppc::Context saved = c;
    try {
      call_guest(handler, 8, context);
    } catch (const LoadContextUnwind&) {
    }
    uint64_t tb = c.tb;
    c = saved;
    c.tb = tb;
    ppc::update_mxcsr(c);
    static char where[64];
    std::snprintf(where, sizeof where, "after alarm %08X handler %08X", head, rd32(head));
    validate_alarm_queue(where);
  }
  firing = false;
}

bool g_has_window = false;

// Field-wise CPU hash excludes C++ padding and diagnostic counters/trace history.
static void trace_state() {
  if (!g_state_trace) return;
  hle::dvd_settle();   // a disc read still being copied in would make the RAM hash depend on the machine's load
  uint64_t h = 0;
  auto add = [&](const auto& v) { h = (h ^ gx::hash_bytes(&v, sizeof v)) * 0x100000001b3ull; };
  const auto& c = *cpu;
  add(c.r); add(c.f); add(c.cr); add(c.lr); add(c.ctr);
  add(c.ca); add(c.so); add(c.ov); add(c.fpscr); add(c.gqr);
  add(c.msr); add(c.hid0); add(c.hid2); add(c.dec); add(c.tb); add(c.spr);
  uint64_t events = (uint64_t)g_completions.size() << 32 |
      (uint64_t)g_pe_token << 8 | (g_pe_finish_pending ? 1 : 0) | (g_pe_token_pending ? 2 : 0);
  std::fprintf(g_state_trace, "%u,%016llX,%016llX,%016llX,%016llX\n", g_retraces,
      h, gx::hash_bytes(ram, ppc::CONSOLE_RAM_SIZE), gx::hash_bytes(aram, 0x01000000), events);
  std::fflush(g_state_trace);
}

// Just the scene fields, cheap enough to call every retrace when an @scene script needs to know
// when the game reaches a particular mode/state (window.cpp). Shares the same addresses
// digest_state() uses for the full snapshot so the two never disagree about what "scene" means.
void current_scene(uint32_t* major, uint32_t* minor, uint32_t* match_frame) {
  // The Source Port: these console addresses hold nothing of the game's (it read 00:60 for a whole
  // session, so the renderer took every Native match for a menu and built its pipelines in the frame).
  if (native_scene) { native_scene(major, minor, match_frame); return; }
  *major = rd8(0x80479D30u);   // GameRouting::curr_mode (state_machine + 0)
  *minor = rd8(0x80479D33u);   // GameRouting::curr_state_id (state_machine + 3)
  *match_frame = rd32(0x8046B6C4u); // VsSceneController state frame count
}

static void read_digest_state(MuStatePod& state) {
  {
    const uint32_t seed = rd32(0x804D5F94u);
    if (seed && try_ptr(seed, 4)) state.rng = rd32(seed);
    state.scene = rd8(0x80479D33u);         // GameRouting::curr_state_id (state_machine + 3)
    state.scene_major = rd8(0x80479D30u);   // GameRouting::curr_mode (state_machine + 0)
    state.match_frame = rd32(0x8046B6C4u);  // VsSceneController(0x8046B6A0)->state.frame_count (+0x24)
    for (uint32_t slot = 0; slot < 6; ++slot) {
      const uint32_t player = 0x80453080u + slot * 0xE90u;
      if (rd32(player) != 2) continue;
      const uint32_t active = rd8(player + 0xCu);
      const uint32_t gobj = rd32(player + 0xB0u + (active & 1u) * 4u);
      if (!gobj || !try_ptr(gobj, 0x30)) continue;
      const uint32_t fp = rd32(gobj + 0x2Cu);
      if (!fp || !try_ptr(fp, 0x1834)) continue;
      if (rd32(fp) != gobj) continue;
      MuFighterState& f = state.player[slot];
      f.present = 1;
      f.stocks = static_cast<int8_t>(rd8(player + 0x8Eu));
      f.action = rd32(fp + 0x10u);
      f.anim_frame = rd32(fp + 0x894u);
      f.pos_x = rd32(fp + 0xB0u); f.pos_y = rd32(fp + 0xB4u); f.pos_z = rd32(fp + 0xB8u);
      f.vel_x = rd32(fp + 0x80u); f.vel_y = rd32(fp + 0x84u); f.vel_z = rd32(fp + 0x88u);
      f.percent = rd32(fp + 0x1830u);
      f.facing = rd32(fp + 0x2Cu);
    }
  }
}


static void digest_state() {
  if (!g_state_digest) return;
  MuStatePod state{};
  read_digest_state(state);
  std::fprintf(g_state_digest, "%u,%08X,%08X", g_retraces, state.rng, state.scene);
  for (const auto& f : state.player) {
    const uint32_t* words = &f.present;
    for (unsigned index = 0; index < 12; ++index) std::fprintf(g_state_digest, ",%08X", words[index]);
  }
  std::fprintf(g_state_digest, ",%08X,%08X", state.scene_major, state.match_frame);
  if (const uint32_t every = digest_ram_interval()) {
    if (g_retraces % every == 0) {
      hle::dvd_settle();   // as the state trace does: a read still being copied in is not the game's state yet
      std::fprintf(g_state_digest, ",%016llX", (unsigned long long)ram_hash());
    }
    else std::fprintf(g_state_digest, ",-");
  }
  std::fputc('\n', g_state_digest);
  std::fflush(g_state_digest);
}



static double g_frame_time = 0.0;
static double g_emulation_speed = 1.0;
static FramePacer* g_pacer = nullptr;
// The real length of a game frame: the host's 60 Hz tick at the requested speed, or the CRT's own
// refresh period under a pacer.
static double frame_period_us() { return g_pacer ? g_pacer->period_s() * 1e6 : 16667.0 / g_emulation_speed; }
void set_emulation_speed(double speed) {
  g_emulation_speed = speed < 0.5 ? 0.5 : speed > 2.0 ? 2.0 : speed;
  // The game makes its sound at this speed too (Slippi's time sync nudges it by up to 1% online):
  // the output follows it directly, since its own drift correction is capped far below that.
  // Under the CRT's pacer the speed is the display's, whatever was asked.
  audio_set_speed(g_pacer ? 16667.0 / frame_period_us() : g_emulation_speed);
}
double emulation_speed() { return g_emulation_speed; }
void set_frame_pacer(FramePacer* pacer) {
  g_pacer = pacer;
  audio_set_speed(g_pacer ? 16667.0 / frame_period_us() : g_emulation_speed);
}
FramePacer* frame_pacer() { return g_pacer; }
double now_seconds() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
double frame_time() { return g_frame_time; }
bool latency_trace_enabled() {
  static const bool enabled = [] { const char* v = std::getenv("MELEE_TRACE_LATENCY"); return v && *v && *v != '0'; }();
  return enabled;
}
static TickTiming g_tick_timing;
TickTiming& tick_timing() { return g_tick_timing; }

// Simulation-thread cost accounting: HLE entry points add their time to a slot; at the next
// retrace the frame's wall time (including in-frame waits) is logged when it exceeds 20 ms, with the
// slots that explain it, so a hitch is attributed instead of guessed.
// Seconds per time stamp counter tick, measured against the performance counter over 20 ms at startup.
const double tsc_seconds = [] {
  LARGE_INTEGER freq, q0, q1; QueryPerformanceFrequency(&freq);
  QueryPerformanceCounter(&q0); const uint64_t t0 = __rdtsc();
  Sleep(20);
  QueryPerformanceCounter(&q1); const uint64_t t1 = __rdtsc();
  return t1 > t0 ? (double)(q1.QuadPart - q0.QuadPart) / (double)freq.QuadPart / (double)(t1 - t0) : 0.0;
}();
static double g_sim_costs[SIM_COST_COUNT];
static double g_sim_costs_window[SIM_COST_COUNT];   // accumulated over the 60-frame log interval
static double g_sim_ms_window = 0, g_sim_ms_worst = 0;
static ULONG64 g_slow_frame_cycles = 0;   // this thread's cycle count at the start of the frame, for the slow-frame line
static const char* const g_sim_cost_names[SIM_COST_COUNT] = {"disc", "ax", "jukebox", "exi", "texsnap", "queue", "observe", "record", "gxdecode", "input", "wait", "late"};   // record includes texsnap and observe; gxdecode includes record and queue
static double g_sim_frame_start = 0.0, g_last_sim_ms = 0.0, g_last_sim_work_ms = 0.0;
static FILE* g_sim_times = nullptr;
static bool g_last_sim_late = false;   // the most recent frame missed its place on the 60 Hz schedule
static ULONG64 g_sim_frame_start_cycles = 0;   // this thread's cycle count at g_sim_frame_start (MELEE_SIM_TIMES)
void sim_cost_add(int slot, double seconds) { if (!perf::active) return;   // the game's thread only (not the GX thread)
  if (slot >= 0 && slot < SIM_COST_COUNT) { g_sim_costs[slot] += seconds; g_sim_costs_window[slot] += seconds; } }
// "sim: 3.1 ms/frame (worst 12.4) | observe 0.9 texsnap 0.4" for the periodic frame log.
static std::string sim_cost_line(uint32_t frames) {
  char buf[320];
  static uint64_t last_enters = 0;
  const uint64_t enters = ppc::g_enter_count - last_enters; last_enters = ppc::g_enter_count;
  size_t n = (size_t)std::snprintf(buf, sizeof buf, "sim: %.1f ms/frame (worst %.1f), %llu guest calls/frame", g_sim_ms_window / std::max(1u, frames), g_sim_ms_worst,
                                   (unsigned long long)(enters / std::max(1u, frames)));
  // Code run from RAM (mod discs, RAM-resident routines): the interpreter's share of the window.
  static uint64_t last_insns = 0;
  uint64_t calls = 0, insns = 0;
  ppc::interpreter_counts(&calls, &insns);
  if (insns != last_insns)
    n += (size_t)std::snprintf(buf + n, sizeof buf - n, ", %llu interpreted insns/frame", (unsigned long long)((insns - last_insns) / std::max(1u, frames)));
  last_insns = insns;
  bool first = true;
  for (int i = 0; i < SIM_COST_COUNT; ++i) {
    double ms = g_sim_costs_window[i] * 1000.0 / std::max(1u, frames);
    if (ms < 0.05) continue;
    n += (size_t)std::snprintf(buf + n, sizeof buf - n, "%s %s %.2f", first ? " |" : "", g_sim_cost_names[i], ms);
    first = false;
  }
  std::memset(g_sim_costs_window, 0, sizeof g_sim_costs_window);
  g_sim_ms_window = 0; g_sim_ms_worst = 0;
  return buf;
}
double last_sim_frame_ms() { return g_last_sim_ms; }
void report_sim_work() {
  static std::atomic<bool> reported{false};
  if (reported.exchange(true)) return;
  if (g_sim_times) std::fflush(g_sim_times);
  const auto& t = perf::sim_timer;
  log("perf: sim work mean %.2f ms p99 %.2f ms max %.2f ms over %llu frames (excluding pacing waits); game step mean %.2f p99 %.2f, gxdecode mean %.2f, submit mean %.2f, input mean %.2f; waits mean %.2f ms; resim frames %llu",
      t.work.mean(), t.work.p99(), t.work.maximum, (unsigned long long)t.work.count,
      t.step.mean(), t.step.p99(), t.mean(perf::Stage::Decode), t.mean(perf::Stage::Submit),
      t.mean(perf::Stage::Input), t.mean(perf::Stage::Wait), (unsigned long long)t.resim_frames);
  log("%s", cpu_power_line("at the end").c_str());
  if (const std::string line = input_timing::finish(); !line.empty()) log("%s", line.c_str());   // a match still running
}
double last_sim_frame_work_ms() { return g_last_sim_work_ms; }
// The game thread's work and lateness over the last two seconds, menus included, for the online late
// read's offer (host/late_read.h): a computer whose frames leave no room for its wait must not start a
// match that way. From MU 1.0.95's host.cpp.
static std::array<std::atomic<float>, 120> g_recent_work{};
static std::atomic<unsigned> g_recent_work_count{0};
static void note_recent_work(double ms) {
  const unsigned n = g_recent_work_count.load(std::memory_order_relaxed);
  g_recent_work[n % g_recent_work.size()].store((float)ms, std::memory_order_relaxed);
  g_recent_work_count.store(n + 1, std::memory_order_relaxed);
}
static std::array<std::atomic<bool>, 120> g_recent_late{};
static std::atomic<unsigned> g_recent_late_count{0};
static void note_recent_late(bool late) {
  const unsigned n = g_recent_late_count.load(std::memory_order_relaxed);
  g_recent_late[n % g_recent_late.size()].store(late, std::memory_order_relaxed);
  g_recent_late_count.store(n + 1, std::memory_order_relaxed);
}
bool recent_sim_frames_steady() {
  const unsigned have = std::min<unsigned>(g_recent_late_count.load(std::memory_order_relaxed), (unsigned)g_recent_late.size());
  if (have < 60) return false;   // too little seen yet to say
  unsigned late = 0;
  for (unsigned i = 0; i < have; ++i) late += g_recent_late[i].load(std::memory_order_relaxed) ? 1u : 0u;
  return late * 20 <= have;      // at most 1 frame in 20 late
}
double recent_sim_frame_work_ms() {
  const unsigned have = std::min<unsigned>(g_recent_work_count.load(std::memory_order_relaxed), (unsigned)g_recent_work.size());
  if (!have) return 0.0;
  std::array<float, 120> sorted{};
  for (unsigned i = 0; i < have; ++i) sorted[i] = g_recent_work[i].load(std::memory_order_relaxed);
  std::sort(sorted.begin(), sorted.begin() + have);
  return sorted[std::min(have - 1, have * 19 / 20)];   // what 19 of 20 frames needed
}
bool last_sim_frame_late() { return g_last_sim_late; }

// MELEE_TEST_EARLY_RNG_SEED="<seed>@<retrace>" (M4 diagnostic, off by default): the recompiled
// game's seed is written through HSD_RandSeedPtr at the start of that retrace, before the VI
// interrupt, so both engines reach the pre-match scenes with the same RNG. The native game writes
// the same seed at the same point (mu_entry.c mu_early_rng_seed).
static void apply_early_rng_seed() {
  static bool parsed = false, enabled = false;
  static uint32_t seed = 0, at = 0;
  if (!parsed) {
    parsed = true;
    if (const char* text = host::test_env::getenv("MELEE_TEST_EARLY_RNG_SEED")) {
      char* end = nullptr;
      seed = (uint32_t)std::strtoul(text, &end, 0);
      if (end && *end == '@') {
        at = (uint32_t)std::strtoul(end + 1, &end, 0);
        enabled = end && *end == '\0' && at != 0;
      }
    }
  }
  if (!enabled || g_retraces != at) return;
  const uint32_t seed_addr = rd32(0x804D5F94u);   // HSD_RandSeedPtr, as install_rng_seed_hook writes it
  if (seed_addr && try_ptr(seed_addr, 4)) wr32(seed_addr, seed);
  log("rng-seed: early %08X at retrace %u", seed, at);
}

// ---- sleeps that can be trusted ----
// A report: the game ran at a steady 48 Hz, every frame 20 to 23 ms long, with almost none of that
// time spent on game work. 48 Hz is three frames per four ticks of Windows' default 15.6 ms timer:
// on that system the frame wait's short sleeps were ending on the coarse tick instead of on time
// (a power saving state can do this to a process whatever resolution it asked for). The frame wait
// has a short sleep before each 5 ms audio step, and one that overshoots past the frame's end makes
// the whole frame late.
// So sleeping is trusted only as far as it is measured: a helper thread times a 1 ms sleep four
// times a second, with the same call the frame wait uses, and publishes how late it wakes. The
// frame wait sleeps only when there is room for that lateness and spins the rest. On a healthy
// system the lateness is a few hundred microseconds and nothing changes.
// MELEE_TEST_COARSE_SLEEP=1 makes every such sleep end on the next 15.625 ms boundary, to stand in
// for such a system; =2 does the same with the measurement ignored, which is the old behaviour.
static std::atomic<double> g_sleep_slack{0.0};   // seconds a timed sleep wakes late by, as last measured
static int coarse_sleep_test() {
  static const int mode = [] { const char* v = host::test_env::getenv("MELEE_TEST_COARSE_SLEEP"); return v ? std::atoi(v) : 0; }();
  return mode;
}
// One timed sleep of about `seconds`: the high resolution timer, or a millisecond sleep before
// Windows 1803. False when there is no timer and the time is too short to hand to Sleep.
static bool timed_sleep(HANDLE timer, double seconds) {
  if (coarse_sleep_test()) {
    const double tick = 0.015625;
    const double until = std::ceil((now_seconds() + seconds) / tick) * tick;
    for (double left = until - now_seconds(); left > 0.0; left = until - now_seconds()) {
      LARGE_INTEGER due; due.QuadPart = -(LONGLONG)(std::max(left - 0.0004, 0.0001) * 1e7);
      if (left > 0.0008 && timer && SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE)) WaitForSingleObject(timer, INFINITE);
      else YieldProcessor();
    }
    return true;
  }
  LARGE_INTEGER due; due.QuadPart = -(LONGLONG)(seconds * 1e7);
  if (timer && SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE)) { WaitForSingleObject(timer, INFINITE); return true; }
  if (seconds > 0.0016) { Sleep(1); return true; }
  return false;
}
static void sleep_probe_start() {
  static std::once_flag once;
  std::call_once(once, [] {
    std::thread([] {
      SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);   // measured as the simulation thread sleeps
      const HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, 0x2 /* CREATE_WAITABLE_TIMER_HIGH_RESOLUTION */, TIMER_ALL_ACCESS);
      double late[8] = {};
      bool coarse = false;
      for (unsigned n = 0;; ++n) {
        const double before = now_seconds();
        timed_sleep(timer, 0.001);
        late[n % 8] = std::max(0.0, now_seconds() - before - 0.001);
        // The median of the last eight: one sleep cut into by another program is not the system's timer.
        double sorted[8]; std::copy(std::begin(late), std::end(late), sorted); std::sort(std::begin(sorted), std::end(sorted));
        const double typical = n < 7 ? sorted[7] : sorted[4];
        g_sleep_slack.store(typical > 0.0007 ? typical : 0.0, std::memory_order_relaxed);
        const bool now_coarse = typical > 0.002;
        if (now_coarse != coarse && n >= 7) {
          coarse = now_coarse;
          if (coarse) log("timing: sleeps on this system wake %.1f ms late (a power saving state does this); the frame wait spins instead of sleeping so the game keeps 60 Hz", typical * 1000.0);
          else log("timing: sleeps wake on time again; the frame wait sleeps as usual");
        }
        Sleep(250);
      }
    }).detach();
  });
}
static std::atomic<double> g_game_rate{0.0};
void set_game_rate(double hz) { g_game_rate.store(hz, std::memory_order_relaxed); }
double game_rate() { return g_game_rate.load(std::memory_order_relaxed); }
double sleep_slack() {
  sleep_probe_start();
  return coarse_sleep_test() == 2 ? 0.0 : g_sleep_slack.load(std::memory_order_relaxed);
}

// Every input waits for the next tick, so the tick wakes on time rather than on the millisecond
// sleep granularity (0.7 ms late on average, 1.2 ms at p95): a high resolution timer to just
// before the deadline, then a short spin. Without the high resolution timer (Windows before 1803)
// a millisecond sleep stands in for it. The sleep is as long as the measured lateness leaves room
// for (sleep_slack): on a system whose sleeps overshoot, the wait spins instead.
static void wait_for_tick(std::chrono::steady_clock::time_point deadline) {
  static const HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, 0x2 /* CREATE_WAITABLE_TIMER_HIGH_RESOLUTION */, TIMER_ALL_ACCESS);
  for (;;) {
    const double remaining = std::chrono::duration<double>(deadline - std::chrono::steady_clock::now()).count();
    if (remaining <= 0.0) return;
    const double slack = sleep_slack();
    if (remaining > 0.0006 + slack) {
      if (!timed_sleep(timer, remaining - 0.0004 - slack)) YieldProcessor();
    } else {
      YieldProcessor();
    }
  }
}

// How deep the game thread's stack has been: the lowest page Windows has had to commit for it. The
// game's model loaders call themselves once per joint and per drawn part, each such call is a host
// call here, and a retrace interrupt that arrives mid-load runs on top of them. With the default
// 1 MB that depth ran out after an online match (exception C00000FD while the next screen loaded),
// though ordinary play uses about a tenth of it. This line says how much a session really used.
static void log_stack_peak(bool at_exit) {
  static size_t logged = 0;
  const NT_TIB* tib = reinterpret_cast<const NT_TIB*>(NtCurrentTeb());
  const size_t used = (size_t)((uintptr_t)tib->StackBase - (uintptr_t)tib->StackLimit);
  if (!at_exit && used < logged + 128 * 1024) return;   // a new high by 128 KB, so a session logs a handful
  ULONG_PTR low = 0, high = 0;
  GetCurrentThreadStackLimits(&low, &high);
  uint32_t major = 0, minor = 0, match_frame = 0;
  current_scene(&major, &minor, &match_frame);
  logged = std::max(logged, used);
  log("stack: the game thread has used %zu KB of %zu KB at most (scene %02X:%02X)", logged / 1024, (size_t)(high - low) / 1024, major, minor);
  // Interpreters inside each other are what a climbing number has been made of so far: name them.
  uint32_t nest[8][2];
  const int nested = ppc::interpreter_nesting(nest, 8);
  if (nested > 4) {
    std::string line;
    for (int i = 0; i < std::min(nested, 8); ++i) {
      char one[96];
      std::snprintf(one, sizeof one, "%s%08X (%s)", i ? ", " : "", nest[i][0], symbol_name(nest[i][0]));
      line += one;
    }
    log("stack: %d interpreters are running inside each other, outermost first: %s", nested, line.c_str());
  }
}

// MELEE_TEST_STACK_DEPTH=1 (tests): the shallowest point of the game thread's stack seen at a retrace
// during each scene, logged when the scene changes. That is the depth the scene loop itself runs at,
// so a number that climbs from scene to scene is host frames that never returned. Each new high by
// 4 KB is followed by the host return addresses at that point (offsets into this program, for the map).
static void test_stack_depth(bool at_exit) {
  static const bool on = [] { const char* v = host::test_env::getenv("MELEE_TEST_STACK_DEPTH"); return v && *v == '1'; }();
  if (!on) return;
  static uint32_t scene = ~0u;
  static size_t least = SIZE_MAX, high = 0;
  static void* frames[4096];
  static USHORT count = 0;
  const NT_TIB* tib = reinterpret_cast<const NT_TIB*>(NtCurrentTeb());
  volatile char here = 0;
  const size_t depth = (size_t)((uintptr_t)tib->StackBase - (uintptr_t)&here);
  if (depth < least) { least = depth; count = RtlCaptureStackBackTrace(0, 4096, frames, nullptr); }
  uint32_t major = 0, minor = 0, match_frame = 0;
  current_scene(&major, &minor, &match_frame);
  const uint32_t now = major << 8 | minor;
  if (now == scene && !at_exit) return;
  if (scene != ~0u && least != SIZE_MAX) {
    log("stack: scene %02X:%02X ran no shallower than %zu bytes, %u host frames", scene >> 8, scene & 0xFF, least, (unsigned)count);
    if (least >= high + 4096) {
      high = least;
      uint32_t nest[64][2];
      const int nested = ppc::interpreter_nesting(nest, 64);
      for (int i = 0; i < std::min(nested, 64); ++i)
        log("stack: interpreter %d of %d started at %08X (%s), returns to %08X (%s)", i + 1, nested, nest[i][0], symbol_name(nest[i][0]), nest[i][1], symbol_name(nest[i][1]));
      const uintptr_t module = (uintptr_t)GetModuleHandleW(nullptr);
      std::string line;
      for (USHORT i = 0; i < count; ++i) {
        char one[24];
        std::snprintf(one, sizeof one, " %zX", (size_t)((uintptr_t)frames[i] - module));
        line += one;
        if (i % 16 == 15 || i + 1 == count) { log("stack frames:%s", line.c_str()); line.clear(); }
      }
    }
  }
  scene = now; least = SIZE_MAX;
}

double tick_hold(double seconds) {
  if (options.fast || seconds <= 0.0) return 0.0;
  const auto deadline = g_next_frame + std::chrono::microseconds((long long)(seconds * 1e6));
  const auto before = std::chrono::steady_clock::now();
  if (deadline <= before) return 0.0;
  perf::Scope wait_cost(perf::Stage::Wait);
  wait_for_tick(deadline);
  const double waited = std::chrono::duration<double>(std::chrono::steady_clock::now() - before).count();
  sim_cost_add(SIM_WAIT, waited);
  return waited;
}

bool wait_until_console_time(uint64_t tb) {
  if (options.fast || tb >= g_next_retrace_tb || g_next_retrace_tb - tb > TB_PER_FRAME) return false;
  perf::Scope wait_cost(perf::Stage::Wait);
  // Position of `tb` inside the frame, as a fraction, mapped onto the frame's real-time period.
  const double into_frame = 1.0 - (double)(g_next_retrace_tb - tb) / (double)TB_PER_FRAME;
  auto deadline = g_next_frame + std::chrono::microseconds((long long)(into_frame * frame_period_us()));
  // CRT mode: a frame that started late must not let these steps run into the next frame's start.
  if (g_pacer) deadline = std::min(deadline, g_next_frame + std::chrono::microseconds((long long)(frame_period_us() - 1500.0)));
  const auto before = std::chrono::steady_clock::now();
  if (deadline > before) {
    wait_for_tick(deadline);
    const auto after = std::chrono::steady_clock::now();
    sim_cost_add(SIM_WAIT, std::chrono::duration<double>(after - before).count());
    sim_cost_add(SIM_LATE, std::chrono::duration<double>(after - deadline).count());
  }
  if (cpu->tb < tb) cpu->tb = tb;
  return true;
}

std::function<void()> g_pause_hook;
void set_pause_hook(std::function<void()> hook) { g_pause_hook = std::move(hook); }
std::function<void(PadState[4])> g_game_pad_filter;
void set_game_pad_filter(std::function<void(PadState pads[4])> filter) { g_game_pad_filter = std::move(filter); }
void apply_game_pad_filter(PadState pads[4]) { if (g_game_pad_filter) g_game_pad_filter(pads); }

void retrace() {
  if (!perf::active) perf::active = &perf::sim_timer;
  gx::sync();   // the frame the GX thread is finishing is presented before the next one starts
  struct Guard { Guard() { g_in_retrace = true; } ~Guard() { g_in_retrace = false; } } guard;
  // Tests: MELEE_TEST_GAME_LOAD_MS=<ms> adds that much work to every game frame, offline too: a PC whose
  // CPU cannot step the game at 60 Hz (the pacing hold in threaded_backend.cpp).
  static const double test_load_ms = [] { const char* v = host::test_env::getenv("MELEE_TEST_GAME_LOAD_MS"); return v ? std::atof(v) : 0.0; }();
  if (test_load_ms > 0.0)
    for (const double until = now_seconds() + test_load_ms / 1000.0; now_seconds() < until;) {}
  g_frame_submitted = false;
  ++g_retraces;
  if (!native_retrace) apply_early_rng_seed();   // the Source Port's game seeds itself
  // Work sampled since the prior retrace belongs to the prior frame id. Publish
  // the new id only after that interval is complete so a slow-frame report can
  // select the samples that actually occurred inside it.
  const uint32_t completed_frame = g_retraces - 1;
  g_profiler_frame.store(g_retraces, std::memory_order_relaxed);
  {
    double now = now_seconds();
    const auto work_frame = perf::active->finish();
    if (g_sim_frame_start > 0.0) {
      g_last_sim_ms = (now - g_sim_frame_start) * 1000.0;
      g_last_sim_work_ms = g_last_sim_ms - g_sim_costs[SIM_WAIT] * 1000.0;
      note_recent_work(g_last_sim_work_ms);
      g_sim_ms_window += g_last_sim_ms;
      if (g_last_sim_ms > g_sim_ms_worst) g_sim_ms_worst = g_last_sim_ms;
      if (g_last_sim_ms > 20.0) {
        g_slow_sim_frames.push_back(completed_frame);
        char detail[256] = ""; size_t n = 0;
        for (int i = 0; i < SIM_COST_COUNT; ++i) if (g_sim_costs[i] * 1000.0 >= 0.5) n += (size_t)std::snprintf(detail + n, sizeof detail - n, " %s %.1f", g_sim_cost_names[i], g_sim_costs[i] * 1000.0);
        // How long this thread actually ran during the frame: far below the frame's length means it
        // was waiting or pushed aside, close to it means the work itself was slow.
        ULONG64 cycles = 0; QueryThreadCycleTime(GetCurrentThread(), &cycles);
        const double ran_ms = g_slow_frame_cycles ? (double)(cycles - g_slow_frame_cycles) * tsc_seconds * 1000.0 : 0.0;
        log("sim frame %u took %.1f ms, thread ran %.1f ms (ms:%s%s); exclusive decode %.3f submit %.3f step %.3f wait %.3f",
            g_retraces, g_last_sim_ms, ran_ms, detail, n ? "" : " guest code",
            work_frame.get(perf::Stage::Decode), work_frame.get(perf::Stage::Submit),
            work_frame.get(perf::Stage::Step), work_frame.get(perf::Stage::Wait));
        // This is end-of-frame context rather than attribution. With --profile, the sampling
        // report below also names routines sampled during this exact slow frame.
        if (cpu) {
          constexpr uint32_t kRecentFunctions = 16;
          const uint32_t count = std::min<uint32_t>(cpu->trace_pos, kRecentFunctions);
          for (uint32_t i = 0; i < count; ++i) {
            const uint32_t pc = cpu->trace[(cpu->trace_pos - count + i) & 63u];
            if (pc) log("  end-of-frame guest %08X %s", pc, symbol_name(pc));
          }
        }
      }
      // MELEE_SIM_TIMES=<csv>: every simulation interval's wall time and its cost slots, for
      // percentile comparisons between the engines (the log above only names frames over 20 ms).
      static FILE* sim_times = [] {
        const char* path = std::getenv("MELEE_SIM_TIMES");
          FILE* f = path && *path ? std::fopen(path, "w") : nullptr;
        if (f) {
          std::setvbuf(f, nullptr, _IOFBF, 1 << 20);
          std::fputs("retrace,scene_major,scene_minor,match_frame,sim_ms,cpu_ms", f);
          for (int i = 0; i < SIM_COST_COUNT; ++i) std::fprintf(f, ",%s", g_sim_cost_names[i]);
          std::fputs(",work_ms,step_ms,decode_excl_ms,submit_ms,wait_excl_ms\n", f);
        }
        g_sim_times = f;
        return f;
      }();
      if (sim_times) {
        uint32_t major = 0, minor = 0, match_frame = 0;
        current_scene(&major, &minor, &match_frame);
        // Cycles this thread actually ran during the frame (waits and preemption by other processes
        // excluded): separates the frame's own cost from contention.
        ULONG64 cycles = 0; QueryThreadCycleTime(GetCurrentThread(), &cycles);
        const double cpu_ms = g_sim_frame_start_cycles ? (double)(cycles - g_sim_frame_start_cycles) * tsc_seconds * 1000.0 : 0.0;
        std::fprintf(sim_times, "%u,%u,%u,%u,%.3f,%.3f", completed_frame, major, minor, match_frame, g_last_sim_ms, cpu_ms);
        for (int i = 0; i < SIM_COST_COUNT; ++i) std::fprintf(sim_times, ",%.3f", g_sim_costs[i] * 1000.0);
        std::fprintf(sim_times, ",%.3f,%.3f,%.3f,%.3f,%.3f\n", work_frame.work_ms(), work_frame.get(perf::Stage::Step),
                     work_frame.get(perf::Stage::Decode), work_frame.get(perf::Stage::Submit), work_frame.get(perf::Stage::Wait));
        if (g_retraces % 600 == 0) std::fflush(sim_times);
      }
    }
    std::memset(g_sim_costs, 0, sizeof g_sim_costs);
  }
  slippi::poll_options();
  {
    // Gameplay for the audio output's Auto mode: a match whose frame counter moves, past its first
    // second (the match start itself can hitch).
    static uint32_t last_match_frame = 0;
    uint32_t major = 0, minor = 0, match_frame = 0;
    current_scene(&major, &minor, &match_frame);
    audio_set_gameplay(match_frame != last_match_frame && match_frame > 60);
    // A match for the ports (port_seats.h), paused or not: the counter stands still in a pause and keeps its last value
    // afterwards, so it is on from the first count until the scene changes.
    static uint32_t match_scene = ~0u;
    const uint32_t scene = major << 8 | minor;
    if (match_frame != last_match_frame && match_frame) match_scene = scene;
    else if (scene != match_scene) match_scene = ~0u;
    input_set_match(match_scene != ~0u);
    last_match_frame = match_frame;
  }
  // Static Recomp: the guest sleeps until the retrace, and time used to jump straight to it, so the
  // blocks that fell due during the sleep went out together once the frame's real-time wait ended.
  // Deliver each at its own real time first (as the console's AI interrupt does every 5 ms); the
  // frame boundary does not move. The Source Port paces its sound in its own idle loop instead.
  if (!native_retrace && !options.fast) {
    static const bool pace = [] { const char* v = std::getenv("MELEE_AUDIO_PACING"); return !(v && *v == '0'); }();
    for (int guard = 0; pace && guard < 8; ++guard) {
      const uint64_t due = hle::audio_next_due();
      if (!due || due >= g_next_retrace_tb) break;
      if (cpu->tb < due && !wait_until_console_time(due)) break;
      if (cpu->tb < due) cpu->tb = due;
      hle::audio_tick(true);
    }
  }
  advance_frame();
  if (g_has_window) window_pump();
  // Between two frames: the in-game menu, if asked for, runs here. The next frame is then timed from
  // when it closes (the paced wait below resumes at 60 Hz instead of catching up).
  if (g_pause_hook) g_pause_hook();
  if (!options.fast && g_pacer) {
    // CRT mode: the frame starts at the point on the beam frame delay chose (and the input is read
    // right after); the in-frame audio steps above are placed on the same frame.
    g_pacer->begin_frame();
    g_next_frame = std::chrono::steady_clock::now();
    g_last_sim_late = false;
    g_frame_time = std::chrono::duration<double>(g_next_frame.time_since_epoch()).count();
  } else if (!options.fast) {
    g_next_frame += std::chrono::microseconds((long long)(16667.0 / g_emulation_speed));
    auto now = std::chrono::steady_clock::now();
    g_last_sim_late = !(g_next_frame > now);   // no time left to wait: the frame finished after its deadline
    if (g_next_frame > now) wait_for_tick(g_next_frame);
    else if (now - g_next_frame > std::chrono::milliseconds(34)) g_next_frame = now;   // after a stall, resume at 60 Hz instead of sprinting to catch up (audio would crackle)
    g_frame_time = std::chrono::duration<double>(g_next_frame.time_since_epoch()).count();
    // NVIDIA Reflex: the driver's sleep, then the simulation-start marker, before the input read.
    // The 60 Hz clock above still sets the game's speed (and Slippi Online's nudges to it).
    gx::reflex_frame_start();
  } else {
    g_frame_time = now_seconds();
  }
  if (!options.fast) note_recent_late(g_last_sim_late);
  perf::active->begin();
  g_sim_frame_start = now_seconds();
  QueryThreadCycleTime(GetCurrentThread(), &g_slow_frame_cycles);
  static const bool sim_times_wanted = [] { const char* v = std::getenv("MELEE_SIM_TIMES"); return v && *v; }();
  if (sim_times_wanted) QueryThreadCycleTime(GetCurrentThread(), &g_sim_frame_start_cycles);
  g_tick_timing = {g_frame_time, g_sim_frame_start, 0, -1};
  if (native_retrace) {
    native_retrace();   // the Source Port: the game's alarms and its own retrace callback
  } else {
    fire_due_alarms(true);
    hle::audio_tick(true);
    // VI: mark display-interrupt 0 as pending (bit 15 of DI0 status, VI reg index 0x18).
    uint16_t di0 = ((uint16_t)g_mmio[0x2030] << 8) | g_mmio[0x2031];
    di0 |= 0x8000;
    g_mmio[0x2030] = (uint8_t)(di0 >> 8); g_mmio[0x2031] = (uint8_t)di0;
    deliver_interrupt(24);  // __OS_INTERRUPT_PI_VI
    trace_state();
  }
  digest_state();
  test_peek_and_dump();
  if (g_retraces % 60 == 0 || (options.frames && g_retraces >= options.frames)) {
    uint64_t commands, draws, vertices; uint32_t copies;
    gx_stats(&commands, &draws, &vertices, &copies);
    log("[frame %u] gx: %llu cmds %llu draws %llu verts %u efb-copies | disc: %llu reads %.1f MB | %s",
        g_retraces, commands, draws, vertices, copies, g_disc_reads, g_disc_bytes / 1048576.0, sim_cost_line(60).c_str());
    if (draws) {
      uint64_t dl_draws = 0, dl_vertices = 0;
      gx::display_list_stats(&dl_draws, &dl_vertices);
      log("[frame %u] gx sources: display lists %llu draws %llu verts, immediate %llu draws %llu verts",
          g_retraces, dl_draws, dl_vertices, draws - dl_draws, vertices - dl_vertices);
    }
  }
  // MELEE_TEST_RESIZE_AT=<retrace>:<w>x<h> (tests): the window changes size at that retrace, the
  // way a maximized or fullscreen window does shortly after start.
  static const struct ResizeAt {
    uint32_t at = 0; int w = 0, h = 0;
    ResizeAt() { if (const char* v = host::test_env::getenv("MELEE_TEST_RESIZE_AT")) std::sscanf(v, "%u:%dx%d", &at, &w, &h); }
  } resize_at;
  if (resize_at.at && g_retraces == resize_at.at) window_set_client_size(resize_at.w, resize_at.h);
  // MELEE_TEST_RESIZE_EVERY=<retraces>:<w1>x<h1>,<w2>x<h2> (tests): the window switches between the
  // two sizes over and over, a stress run for what a resize does to the renderer and its upscalers.
  static const struct ResizeEvery {
    uint32_t every = 0; int w1 = 0, h1 = 0, w2 = 0, h2 = 0;
    ResizeEvery() { if (const char* v = host::test_env::getenv("MELEE_TEST_RESIZE_EVERY")) std::sscanf(v, "%u:%dx%d,%dx%d", &every, &w1, &h1, &w2, &h2); }
  } resize_every;
  if (resize_every.every && g_retraces > 0 && g_retraces % resize_every.every == 0) {
    const bool second = (g_retraces / resize_every.every) % 2 == 1;
    window_set_client_size(second ? resize_every.w2 : resize_every.w1, second ? resize_every.h2 : resize_every.h1);
  }
  if (options.frames && g_retraces >= options.frames) request_exit(0);
  log_stack_peak(false);
  test_stack_depth(false);
  if (g_exit) {
    test_stack_depth(true);
    log_stack_peak(true);
    log("exit requested after %u retraces", g_retraces);
    std::fflush(stdout);
    throw ExitRequested{g_exit_code.load()};
  }
}

// Nesting: a callback that sleeps (OSSleepThread inside a DVD/ARQ chain) is a wait point where
// hardware would run further completions, so forced delivery may nest; polled entry points
// (force = false) never nest so callback order stays as posted.
static int g_pump_depth = 0;
static bool deliver_completions(bool force) {
  if (g_completions.empty()) return false;
  if (!force && (g_pump_depth > 0 || !ppc::interrupts_on(*cpu))) return false;
  if (g_pump_depth >= 16) return false;
  ++g_pump_depth;
  size_t n = g_completions.size();
  ppc::Context saved = *cpu;
  for (size_t i = 0; i < n && !g_completions.empty(); ++i) {
    Completion fn = std::move(g_completions.front());
    g_completions.pop_front();
    fn();
  }
  uint64_t tb = cpu->tb;
  *cpu = saved;
  cpu->tb = tb;
  ppc::update_mxcsr(*cpu);
  --g_pump_depth;
  return true;
}

void wait_event() {
  gx::sync();   // the draw-done and token interrupts of what the game has drawn so far
  if (g_pe_finish_pending) {
    g_pe_finish_pending = false;
    // PE_ISR (0xCC00100A): finish interrupt status bit 3.
    g_mmio[0x100B] |= 0x08;
    // The game's draw-done callback (HSD_VIDrawDoneXFB, 803762C4) stops with video.c:722 when the
    // frame buffer it is told about is not waiting for it. A console delivers this interrupt right
    // after the frame; here it waits for the next sleep, and with Slippi's lag reduction lines (in
    // the replay viewer they ride with the widescreen code) the buffer index is -1 and two frames'
    // signals can meet the same slot: the viewer stopped at the end of every replay. Then the
    // callback is skipped for this one delivery: the wait flag still clears and GX still sees its
    // frame done, only the status change and the assert are left out, as Slippi's own
    // ForceNoVideoAssert does online. Display state only (outside the rollback snapshot).
    constexpr uint32_t kCallbackSlot = 0x804C1F68u, kArgSlot = 0x804C1F64u, kStatus0 = 0x804C1DDCu;
    constexpr uint32_t kDrawDoneXfb = 0x803762C4u, kWaitDone = 4u;
    uint32_t callback = 0;
    bool skip = false;
    if (ram && rd32(kCallbackSlot) == kDrawDoneXfb) {
      const int32_t arg = (int32_t)rd32(kArgSlot);
      if (arg >= -1 && arg <= 2 && rd32(kStatus0 + (uint32_t)(arg * 0x60)) != kWaitDone) {
        skip = true;
        callback = rd32(kCallbackSlot);
        static bool told = false;
        if (!told) { told = true; log("video: a draw-done signal arrived for frame buffer %d, which was not waiting for it; skipped", arg); }
        wr32(kCallbackSlot, 0);
      }
    }
    deliver_interrupt(19);  // __OS_INTERRUPT_PI_PE_FINISH
    if (skip) wr32(kCallbackSlot, callback);
    return;
  }
  if (g_pe_token_pending) {
    g_pe_token_pending = false;
    g_mmio[0x100B] |= 0x04;
    g_mmio[0x100E] = (uint8_t)(g_pe_token >> 8); g_mmio[0x100F] = (uint8_t)g_pe_token;
    deliver_interrupt(18);  // __OS_INTERRUPT_PI_PE_TOKEN
    return;
  }
  // The sleeping thread yields: interrupts are effectively enabled during the switch, so pending
  // completions run now (nested if this sleep happens inside another callback). Otherwise time moves on.
  hle::dvd_poll();
  if (deliver_completions(true)) return;
  retrace();
}

}  // namespace host

namespace ppc {
void loop_poll(Context& c) {
  (void)c;
  host::pump_completions();   // advances time; fires alarms / audio frames / completions when EE is set
}
void interrupts_enabled(Context& c) {
  // Called from mtmsr when EE goes 0 -> 1: flush events that arrived while masked.
  if (host::g_pump_depth == 0) host::deliver_completions(true);   // never nest from inside a callback here
}
}  // namespace ppc

namespace host {

// ---------------- MMIO ----------------
static uint32_t mmio_get(uint32_t off, int bytes) {
  uint32_t v = 0;
  for (int i = 0; i < bytes; ++i) v = (v << 8) | g_mmio[(off + i) & 0xFFFF];
  return v;
}
static void mmio_put(uint32_t off, uint32_t value, int bytes) {
  for (int i = bytes - 1; i >= 0; --i) { g_mmio[(off + i) & 0xFFFF] = (uint8_t)value; value >>= 8; }
}

uint32_t mmio_read(uint32_t addr, int bytes) {
  if ((addr & 0xFFFF0000u) == 0xCC000000u) {
    uint32_t off = addr & 0xFFFF;
    switch (off & 0xFFFE) {
      case 0x2002: return 0;                 // VI: vertical position (VIGetCurrentLine)
      case 0x2000: return 0;
      case 0x0000: return 0;                 // CP status: fifo idle, not overflowed
      case 0x0004: return 0;                 // CP control
      case 0x0034: case 0x0036: return mmio_get(off, bytes);   // CP fifo rw distance (we keep 0)
      case 0x3000: return 0;                 // PI INTSR
      case 0x5004: return 0;                 // DSP mailbox from DSP: nothing pending
      case 0x5000: return 0;                 // DSP mailbox to DSP: not busy
      case 0x500A: return mmio_get(off, bytes) & ~0x0001u;  // DSP CSR: DSP not "reset in progress"
      default: return mmio_get(off, bytes);
    }
  }
  if ((addr & 0xF8000000u) == 0xC8000000u) return 0;  // EFB peek
  static int reported = 0;
  if (reported++ < 20) {
    log("mmio read %08X (%d) from %s lr=%08X", addr, bytes, symbol_name(cpu->last_pc), cpu->lr);
    if (reported <= 2) {
      log("  recent entries:");
      for (uint32_t i = 48; i < 64; ++i) { uint32_t pc = cpu->trace[(cpu->trace_pos + i) & 63]; if (pc) log("    %08X %s", pc, symbol_name(pc)); }
    }
  }
  return 0;
}

void mmio_write(uint32_t addr, uint32_t value, int bytes) {
  if ((addr & 0xFFFFC000u) == 0xCC008000u) { gx_write(value, bytes); return; }
  if ((addr & 0xFFFF0000u) == 0xCC000000u) {
    uint32_t off = addr & 0xFFFF;
    mmio_put(off, value, bytes);
    if (off == 0x3000 || off == 0x3004) return;
    return;
  }
  if ((addr & 0xF8000000u) == 0xC8000000u) return;  // EFB poke
  static int reported = 0;
  if (reported++ < 20) log("mmio write %08X = %08X (%d) from %s", addr, value, bytes, symbol_name(cpu->last_pc));
}

// ---------------- GX glue ----------------
void gx_write(uint32_t value, int bytes) { gx::write_fifo(value, bytes); }
void gx_frame_present(uint32_t) {}
void gx_stats(uint64_t* commands, uint64_t* draws, uint64_t* vertices, uint32_t* efb_copies) {
  gx::stats(commands, draws, vertices, efb_copies);
}

}  // namespace host
