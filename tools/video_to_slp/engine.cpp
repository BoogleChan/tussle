// See engine.h. The answers to the game are source_host.cpp's, cut down to what a match without picture and sound asks.
// SPDX-License-Identifier: GPL-2.0-or-later
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <unordered_map>
#include "engine.h"
namespace mu {
#include "mu_host.h"
}
#include "mu_host_aram.h"

namespace engine {
namespace {
constexpr uintptr_t kMem1 = 0x80000000u, kLocked = 0xE0000000u, kImage = 0x82800000u, kImageEnd = 0x84000000u, kWork = 0x88000000u;
constexpr uint32_t kMem1Size = 40u << 20, kLockedSize = 16u << 10, kWorkSize = 40u << 20;
constexpr uint64_t kFrame = 40500000ull * 1001 / 60000;
constexpr uint32_t kAll = (uint32_t)(kImageEnd - kMem1);   // MEM1 and the image after it, one allocation
struct Hold {
  void* at;
  Hold(uintptr_t a, size_t n) { at = VirtualAlloc((void*)a, n, MEM_RESERVE, PAGE_NOACCESS); }
  void release() { if (at) VirtualFree(at, 0, MEM_RELEASE); at = nullptr; }
} g_h1(kMem1, kAll), g_h2(kLocked, kLockedSize), g_h4(kWork, kWorkSize);

[[noreturn]] void die(const char* f, ...) {
  va_list a; va_start(a, f); std::vfprintf(stderr, f, a); va_end(a); std::fputc('\n', stderr); std::fflush(stderr);
  TerminateProcess(GetCurrentProcess(), 9); std::abort();
}
uint32_t be32(const uint8_t* p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
float bef(const uint8_t* p) { uint32_t u = be32(p); float f; std::memcpy(&f, &u, 4); return f; }

mu::MuGameApi g_game{};
Setup g_setup;
mu::MuReplayStart g_start{};
HANDLE g_iso = INVALID_HANDLE_VALUE;
uint8_t* g_aram = nullptr;
uint64_t g_tb = 0, g_next_retrace = kFrame, g_ai_next = 0, g_ai_len = 0;
uint32_t g_retraces = 0;
bool g_ai_on = false, g_verbose = false;
uint8_t* g_unseen = nullptr;    // the game's own "play this frame undrawn" word
uint32_t** g_seed_ptr = nullptr;

struct File { uint32_t offset, length; bool dir; };
std::vector<File> g_fst;
std::unordered_map<std::string, int32_t> g_paths;

bool iso_read(uint64_t at, void* to, uint32_t n) {
  LARGE_INTEGER p; p.QuadPart = (LONGLONG)at;
  DWORD got = 0;
  return SetFilePointerEx(g_iso, p, nullptr, FILE_BEGIN) && ReadFile(g_iso, to, n, &got, nullptr) && got == n;
}
void read_fst() {
  uint8_t h[0x440];
  if (!iso_read(0, h, sizeof h)) die("the disc image can't be read");
  const uint32_t at = be32(h + 0x424), size = be32(h + 0x428);
  std::vector<uint8_t> t(size);
  if (!iso_read(at, t.data(), size)) die("the disc's file table can't be read");
  const uint32_t n = be32(t.data() + 8);
  const char* names = (const char*)t.data() + n * 12;
  g_fst.assign(n, File{});
  std::vector<std::pair<uint32_t, std::string>> dirs{{n, ""}};
  for (uint32_t i = 1; i < n; ++i) {
    while (dirs.size() > 1 && i >= dirs.back().first) dirs.pop_back();
    const uint8_t* e = t.data() + i * 12;
    std::string name(names + (be32(e) & 0xFFFFFFu));
    for (char& c : name) c = (char)std::tolower((unsigned char)c);
    const std::string full = dirs.back().second + "/" + name;
    g_fst[i] = {be32(e + 4), be32(e + 8), e[0] != 0};
    g_paths[full] = (int32_t)i;
    if (e[0]) dirs.push_back({be32(e + 8), full});
  }
  std::memcpy((void*)kMem1, h, 0x20);
  auto low = [](uint32_t o, uint32_t v) { std::memcpy((void*)(kMem1 + o), &v, 4); };
  low(0x28, 24u << 20); low(0xCC, 0); low(0xF0, 24u << 20); low(0xF8, 162000000u); low(0xFC, 486000000u);
}

// ---- memory: which 4 KB pages a state covers, and what each holds ----
}  // namespace
struct Page { uint8_t b[4096]; };
struct Group { std::shared_ptr<Page> p[64]; };
// Pages come and go by the hundred each frame: kept for reuse.
template <class T> struct Pool {
  using value_type = T;
  static std::vector<void*>& spare() { static std::vector<void*> v; return v; }
  Pool() = default;
  template <class U> Pool(const Pool<U>&) {}
  T* allocate(size_t n) {
    auto& v = spare();
    if (n == 1 && !v.empty()) { void* p = v.back(); v.pop_back(); return (T*)p; }
    return (T*)::operator new(n * sizeof(T));
  }
  void deallocate(T* p, size_t n) { if (n == 1) spare().push_back(p); else ::operator delete(p); }
  template <class U> bool operator==(const Pool<U>&) const { return true; }
};
namespace {
struct Slot { uint8_t* at; uint32_t size; };
std::vector<Slot> g_slots;                       // by address: MEM1's, then the image's
size_t g_covered = 0;
std::vector<int32_t> g_slot_of;                  // page number -> its slots' first index (several spans can share a page)
std::vector<std::shared_ptr<Page>> g_live;       // what each slot holds; null: written since
std::vector<uint32_t> g_written;                 // slots with null
std::vector<std::shared_ptr<Group>> g_groups;    // g_live, 64 at a time; null: one of them written since
std::vector<void*> g_addresses;
std::vector<std::pair<uint32_t, uint32_t>> g_sound;   // the sound driver's statics (melee_game.snapexcl)

std::vector<mu::MuStateRegion> list(uint32_t (*f)(mu::MuStateRegion*, uint32_t)) {
  std::vector<mu::MuStateRegion> v(f(nullptr, 0));
  v.resize(f(v.data(), (uint32_t)v.size()));
  return v;
}
void memory_begin() {
  auto in = list(g_game.snapshot_ranges), out = list(g_game.state_exclusions);
  for (auto& s : g_sound) out.push_back({(void*)(kImage + s.first), s.second});
  std::sort(in.begin(), in.end(), [](auto& a, auto& b) { return a.address < b.address; });
  std::sort(out.begin(), out.end(), [](auto& a, auto& b) { return a.address < b.address; });
  g_slots.clear();
  auto add = [](uintptr_t a, uintptr_t b) {
    while (a < b) {
      const uintptr_t e = std::min(b, (a & ~(uintptr_t)4095) + 4096);
      g_slots.push_back({(uint8_t*)a, (uint32_t)(e - a)});
      g_covered += e - a;
      a = e;
    }
  };
  for (auto& r : in) {
    uintptr_t a = (uintptr_t)r.address, end = a + r.size;
    for (auto& x : out) {
      const uintptr_t xa = (uintptr_t)x.address, xb = xa + x.size;
      if (xb <= a || xa >= end) continue;
      if (xa > a) add(a, xa);
      a = std::max(a, xb);
    }
    if (a < end) add(a, end);
  }
  g_slot_of.assign(kAll / 4096 + 1, -1);
  for (size_t i = 0; i < g_slots.size(); ++i) {
    int32_t& f = g_slot_of[((uintptr_t)g_slots[i].at - kMem1) / 4096];
    if (f < 0) f = (int32_t)i;
  }
  g_live.assign(g_slots.size(), nullptr);
  g_groups.assign((g_slots.size() + 63) / 64, nullptr);
  g_written.clear();
  for (uint32_t i = 0; i < g_slots.size(); ++i) g_written.push_back(i);
  g_addresses.resize(kAll / 4096);
  ResetWriteWatch((void*)kMem1, kAll);
}
void mark(uint32_t i) { if (g_live[i]) { g_live[i] = nullptr; g_groups[i / 64] = nullptr; g_written.push_back(i); } }
void find_written() {
  ULONG_PTR n = g_addresses.size();
  DWORD gran = 0;
  if (GetWriteWatch(WRITE_WATCH_FLAG_RESET, (void*)kMem1, kAll, g_addresses.data(), &n, &gran)) die("write watch failed");
  for (ULONG_PTR k = 0; k < n; ++k) {
    const size_t pg = ((uintptr_t)g_addresses[k] - kMem1) / 4096;
    for (int32_t i = g_slot_of[pg]; i >= 0 && (size_t)i < g_slots.size() && ((uintptr_t)g_slots[i].at - kMem1) / 4096 == pg; ++i) mark((uint32_t)i);
  }
}

// ---- the match and the search take turns: two fibers ----
void* g_game_fiber = nullptr; void* g_body_fiber = nullptr;
void (*g_body)() = nullptr;
Pair g_in, g_before;
Result g_out;
Moving g_moving[2];
int32_t g_next = -123;
StateP g_target;
bool g_done = false, g_started = false;
Times g_times;

void frame_answer(int32_t frame, mu::MuReplayFrame* o) {
  std::memset(o, 0, sizeof *o);
  o->result = g_done ? mu::MU_REPLAY_TERMINATE : mu::MU_REPLAY_CONTINUE;
  const Pair& in = frame < g_next ? g_before : g_in;
  if (in.seed) { o->seed = in.seed; o->seed_exists = 1; }
  for (int k = 0; k < 2; ++k) {
    mu::MuReplayCharacter& c = o->character[g_setup.ports[k]][0];
    float v[5];
    process(in.p[k], v, &c.buttons);
    c.present = 1;
    c.joystick_x = v[0]; c.joystick_y = v[1]; c.cstick_x = v[2]; c.cstick_y = v[3]; c.trigger = v[4];
    c.joystick_x_raw = (uint8_t)in.p[k].x; c.joystick_y_raw = (uint8_t)in.p[k].y;
    c.cstick_x_raw = (uint8_t)in.p[k].cx; c.cstick_y_raw = (uint8_t)in.p[k].cy;
  }
}

uint32_t memory_put(const StateP& s) {
  find_written();
  uint32_t n = 0;
  for (size_t c = 0; c < g_groups.size(); ++c) {
    const auto& want = s->groups[c];
    if (g_groups[c] == want) continue;
    for (size_t i = c * 64; i < std::min(g_slots.size(), c * 64 + 64); ++i) {
      const auto& page = want->p[i % 64];
      if (g_live[i] == page) continue;
      std::memcpy(g_slots[i].at, page->b, g_slots[i].size);
      g_live[i] = page;
      ++n;
    }
    g_groups[c] = want;
  }
  g_written.clear();
  ResetWriteWatch((void*)kMem1, kAll);
  return n;
}

// ---- the game's questions ----
void advance(uint64_t n) { g_tb += n; }
void audio_tick() {
  if (!g_ai_on || !g_ai_len || g_tb < g_ai_next) return;
  g_ai_next = g_tb + g_ai_len * 40500000ull / 128000;
  g_game.ai_dma_done();
}
void retrace() {
  if (g_tb < g_next_retrace) g_tb = g_next_retrace;
  g_next_retrace += kFrame;
  ++g_retraces;
  audio_tick();
  g_game.fire_alarms(g_tb);
  g_game.retrace();
}
void h_log(const char* t) { if (g_verbose) std::fprintf(stderr, "[game] %s\n", t); }
void h_panic(const char* f, int32_t l, const char* m) { die("the game stopped at %s:%d: %s", f, l, m); }
void h_poll() {
  advance(2048);
  audio_tick();
  if (g_tb >= g_next_retrace) retrace(); else g_game.fire_alarms(g_tb);
}
int32_t h_slippi(uint8_t c, const uint8_t* p, uint32_t n, uint8_t* r, uint32_t cap, uint32_t* got) {
  if (c != 0xFA || n != 5 || cap < 1) return -1;
  *got = 1;
  if (p[4] == 1) {   // go to g_target, here, between two frames
    const double t = now();
    g_times.pages_put += memory_put(g_target);
    g_before = g_target->before;
    g_next = g_target->frame;
    *(int*)g_unseen = 1;   // the frame played from here is undrawn too (the write watch sees this)
    g_target.reset();
    g_times.ret += now() - t; ++g_times.returns;
    r[0] = 1;
    return 0;
  }
  g_next = (int32_t)be32(p);
  if (!g_started) { g_started = true; memory_begin(); }
  SwitchToFiber(g_body_fiber);   // the search has the turn until it plays a frame
  r[0] = g_target ? 1 : 2;
  return 0;
}
void h_event(uint8_t c, const uint8_t* p, uint32_t n) {
  if (c == 0x39) g_out.ended = true;
  if (c != 0x38 || n < 0x25 || p[5]) return;
  for (int k = 0; k < 2; ++k) {
    if (p[4] != g_setup.ports[k]) continue;
    Seen& s = g_out.p[k];
    s.there = true;
    s.action = (uint16_t)(p[7] << 8 | p[8]);
    s.x = bef(p + 9); s.y = bef(p + 0xD); s.facing = bef(p + 0x11); s.percent = bef(p + 0x15); s.shield = bef(p + 0x19);
    s.stocks = p[0x20]; s.anim = bef(p + 0x21);
    if (n >= 0x4C) { Moving& m = g_moving[k]; m = {bef(p + 0x34), bef(p + 0x38), bef(p + 0x3C), bef(p + 0x40), bef(p + 0x44), bef(p + 0x48), p[0x31], p[0x2E]}; }
  }
}
int32_t no_card3(int32_t, int32_t*, int32_t*) { return -3; }
int32_t no_card1(int32_t) { return -3; }

mu::MuHostApi host() {
  using namespace mu;
  MuHostApi h{};
  h.version = MU_HOST_API_VERSION;
  h.log = h_log; h.panic = h_panic; h.poll = h_poll;
  h.ticks = [] { return g_tb; };
  h.boot_time = []() -> uint64_t { return 40500000ull * 86400 * 3650; };
  h.gx_fifo = [](const uint8_t*, uint32_t) {};
  h.vi_configure = [](uint32_t, uint32_t, uint32_t) {};
  h.vi_set_next_framebuffer = [](void*) {}; h.vi_flush = [] {};
  h.vi_retrace_count = [] { return g_retraces; }; h.vi_next_field = [] { return g_retraces & 1; };
  h.vi_set_black = [](int32_t) {}; h.vi_wait_retrace = retrace;
  h.pad_read = [](MuPadStatus o[4]) { std::memset(o, 0, 4 * sizeof *o); for (int i = 0; i < 4; ++i) o[i].err = i < 2 ? 0 : -1; };
  h.pad_rumble = [](int32_t, int32_t) {};
  h.disc_entrynum = [](const char* path) -> int32_t {
    std::string s = path && *path == '/' ? path : std::string("/") + (path ? path : "");
    for (char& c : s) c = (char)std::tolower((unsigned char)c);
    auto i = g_paths.find(s);
    return i == g_paths.end() ? -1 : i->second;
  };
  h.disc_file = [](int32_t e, uint32_t* a, uint32_t* n) -> int32_t {
    if (e <= 0 || e >= (int32_t)g_fst.size() || g_fst[e].dir) return 0;
    *a = g_fst[e].offset; *n = g_fst[e].length;
    return 1;
  };
  h.disc_read = [](uint32_t at, void* to, uint32_t n, MuDiscDone done, void* u) { done(iso_read(at, to, n) ? (int32_t)n : -1, u); };
  h.disc_status = []() -> int32_t { return 0; };
  h.disc_id = [](void* o, uint32_t n) { n = std::min<uint32_t>(n, 0x20); std::memcpy(o, (void*)kMem1, n); return n; };
  h.card_probe = no_card3; h.card_mount = no_card1; h.card_unmount = no_card1; h.card_format = no_card1; h.card_free_blocks = no_card3;
  h.card_open = [](int32_t, const char*, int32_t*, uint32_t*) -> int32_t { return -3; };
  h.card_close = [](int32_t, int32_t) -> int32_t { return -3; };
  h.card_create = [](int32_t, const char*, uint32_t, int32_t*) -> int32_t { return -3; };
  h.card_delete = [](int32_t, const char*) -> int32_t { return -3; };
  h.card_rename = [](int32_t, const char*, const char*) -> int32_t { return -3; };
  h.card_read = [](int32_t, int32_t, void*, uint32_t, uint32_t) -> int32_t { return -3; };
  h.card_write = [](int32_t, int32_t, const void*, uint32_t, uint32_t) -> int32_t { return -3; };
  h.card_stat = [](int32_t, int32_t, void*, uint32_t) -> int32_t { return -3; };
  h.card_set_stat = [](int32_t, int32_t, const void*, uint32_t) -> int32_t { return -3; };
  h.ai_init_dma = [](void*, uint32_t n) { g_ai_len = n; };
  h.ai_start_dma = [](int32_t on) { if (on && !g_ai_on) g_ai_next = g_tb + g_ai_len * 40500000ull / 128000; g_ai_on = on != 0; };
  h.ai_set_sample_rate = [](uint32_t) {}; h.ai_set_stream_volume = [](int32_t, int32_t) {};
  h.dsp_mail = [](uint32_t) {}; h.dsp_mail_pending = []() -> uint32_t { return 0; };
  h.aram_base = []() -> void* { return g_aram; }; h.aram_size = []() -> uint32_t { return MU_HOST_ARAM_BYTES; };
  h.aram_dma = [](int32_t to, void* m, uint32_t a, uint32_t n) {
    if ((uint64_t)a + n > MU_HOST_ARAM_BYTES) die("sound memory out of range");
    if (to) std::memcpy(g_aram + a, m, n); else std::memcpy(m, g_aram + a, n);
  };
  h.native_alloc = [](uint32_t n) { return std::malloc(n); }; h.native_free = [](void* p) { std::free(p); };
  h.mem1_size = [] { return kMem1Size; };
  h.sound_mode = []() -> int32_t { return 1; }; h.set_sound_mode = [](int32_t) {};
  h.progressive_mode = []() -> int32_t { return 0; }; h.set_progressive_mode = [](int32_t) {};
  h.reset_code = []() -> int32_t { return 0; }; h.reset_switch = []() -> int32_t { return 0; };
  h.stop = [](int32_t a, int32_t b) { die("the game stopped: %d %d", a, b); };
  h.game_options = []() -> uint32_t { return 0; }; h.display_options = []() -> uint32_t { return 0; };
  h.music_volume = []() -> uint32_t { return 0; };
  h.slippi_command = h_slippi;
  h.replay_start = []() -> const MuReplayStart* { return &g_start; };
  h.replay_frame = frame_answer;
  h.replay_stock_steal = [](int32_t, int32_t) -> int32_t { return 0; };
  h.replay_event = h_event;
  h.replay_finished = [] { g_out.ended = g_done = true; SwitchToFiber(g_body_fiber); };   // the scene is over: nothing to go back to
  h.work_memory = [](uint32_t* n) -> void* { *n = kWorkSize; return (void*)kWork; };
  return h;
}
void CALLBACK body_fiber(void*) {
  g_body();
  std::fflush(stdout); std::fflush(stderr);
  TerminateProcess(GetCurrentProcess(), 0);   // the game's frames can't be unwound
}
LONG CALLBACK crashed(EXCEPTION_POINTERS* e) {
  if (e->ExceptionRecord->ExceptionCode != EXCEPTION_ACCESS_VIOLATION) return EXCEPTION_CONTINUE_SEARCH;
  std::fflush(stdout);
  std::fprintf(stderr, "crash at %p reading %p; the stack's game addresses:", e->ExceptionRecord->ExceptionAddress, (void*)e->ExceptionRecord->ExceptionInformation[1]);
  for (int i = 0, n = 0; i < 400 && n < 12; ++i) { const uint64_t v = ((const uint64_t*)e->ContextRecord->Rsp)[i]; if (v > kImage && v < kImage + 0x500000) { std::fprintf(stderr, " %llx", (unsigned long long)v); ++n; } }
  std::fprintf(stderr, "\n");
  std::fflush(stderr);
  TerminateProcess(GetCurrentProcess(), 8);
  return 0;
}
// unseen and the seed's pointer: statics of the game, found by the names tools/video_to_slp/build.sh puts beside it.
void read_names(const std::string& library) {
  std::ifstream f(library.substr(0, library.rfind('.')) + ".names");
  std::string name; unsigned long long at;
  while (f >> name >> std::hex >> at) {
    if (name == "unseen") g_unseen = (uint8_t*)at;
    if (name == "HSD_RandSeedPtr") g_seed_ptr = (uint32_t**)at;
  }
  if (!g_unseen || !g_seed_ptr) die("the library's names are missing (build.sh)");
  std::ifstream x(library.substr(0, library.rfind('.')) + ".snapexcl");
  std::string line; unsigned long long o, n;
  while (std::getline(x, line)) if (std::sscanf(line.c_str(), "%llx %llx", &o, &n) == 2 && line[0] != '#') g_sound.push_back({(uint32_t)o, (uint32_t)n});
  if (g_sound.empty()) die("the library's .snapexcl is missing");
}
// The library, put at its own address by hand: LoadLibrary's memory can't be write-watched, and its statics are a good part
// of what a frame changes. It was linked for this address, so nothing in it has to be moved.
uint8_t* load_library(const std::string& path) {
  std::ifstream f(path, std::ios::binary);
  std::vector<uint8_t> d((std::istreambuf_iterator<char>(f)), {});
  if (d.size() < 0x1000) die("can't read %s", path.c_str());
  const auto* nt = (const IMAGE_NT_HEADERS*)(d.data() + ((const IMAGE_DOS_HEADER*)d.data())->e_lfanew);
  uint8_t* base = (uint8_t*)kImage;
  if (nt->OptionalHeader.ImageBase != kImage || kImage + nt->OptionalHeader.SizeOfImage > kImageEnd) die("the library is for another address");
  std::memcpy(base, d.data(), nt->OptionalHeader.SizeOfHeaders);
  const IMAGE_SECTION_HEADER* sec = IMAGE_FIRST_SECTION(nt);
  for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i)
    std::memcpy(base + sec[i].VirtualAddress, d.data() + sec[i].PointerToRawData, std::min(sec[i].SizeOfRawData, sec[i].Misc.VirtualSize));
  const auto& dir = nt->OptionalHeader.DataDirectory;
  for (auto* im = (IMAGE_IMPORT_DESCRIPTOR*)(base + dir[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress); im->Name; ++im) {
    HMODULE m = LoadLibraryA((const char*)base + im->Name);
    if (!m) die("%s is missing", (const char*)base + im->Name);
    auto* from = (IMAGE_THUNK_DATA*)(base + (im->OriginalFirstThunk ? im->OriginalFirstThunk : im->FirstThunk));
    auto* to = (IMAGE_THUNK_DATA*)(base + im->FirstThunk);
    for (; from->u1.AddressOfData; ++from, ++to) {
      const char* name = IMAGE_SNAP_BY_ORDINAL(from->u1.Ordinal) ? (const char*)IMAGE_ORDINAL(from->u1.Ordinal) : (const char*)((IMAGE_IMPORT_BY_NAME*)(base + from->u1.AddressOfData))->Name;
      to->u1.Function = (ULONGLONG)(uintptr_t)GetProcAddress(m, name);
      if (!to->u1.Function) die("%s has no %s", (const char*)base + im->Name, name);
    }
  }
  if (dir[IMAGE_DIRECTORY_ENTRY_TLS].Size) {   // the C library's own thread hooks; no thread variables of the game's are supported
    const auto* tls = (const IMAGE_TLS_DIRECTORY*)(base + dir[IMAGE_DIRECTORY_ENTRY_TLS].VirtualAddress);
    if (tls->EndAddressOfRawData - tls->StartAddressOfRawData > 16) die("the library has thread variables (%llu bytes)", tls->EndAddressOfRawData - tls->StartAddressOfRawData);
  }
  const auto& ex = dir[IMAGE_DIRECTORY_ENTRY_EXCEPTION];
  if (ex.Size) RtlAddFunctionTable((RUNTIME_FUNCTION*)(base + ex.VirtualAddress), ex.Size / sizeof(RUNTIME_FUNCTION), kImage);
  DWORD old;
  for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i)
    if (sec[i].Characteristics & IMAGE_SCN_MEM_EXECUTE) VirtualProtect(base + sec[i].VirtualAddress, sec[i].Misc.VirtualSize, PAGE_EXECUTE_READ, &old);
  FlushInstructionCache(GetCurrentProcess(), base, nt->OptionalHeader.SizeOfImage);
  if (!((BOOL(WINAPI*)(HINSTANCE, DWORD, LPVOID))(base + nt->OptionalHeader.AddressOfEntryPoint))((HINSTANCE)base, DLL_PROCESS_ATTACH, nullptr)) die("the library didn't start");
  return base;
}
void* export_of(uint8_t* base, const char* want) {
  const auto* nt = (const IMAGE_NT_HEADERS*)(base + ((const IMAGE_DOS_HEADER*)base)->e_lfanew);
  const auto* e = (const IMAGE_EXPORT_DIRECTORY*)(base + nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT].VirtualAddress);
  const auto* names = (const uint32_t*)(base + e->AddressOfNames);
  for (uint32_t i = 0; i < e->NumberOfNames; ++i)
    if (!std::strcmp((const char*)base + names[i], want)) return base + ((const uint32_t*)(base + e->AddressOfFunctions))[((const uint16_t*)(base + e->AddressOfNameOrdinals))[i]];
  return nullptr;
}
// VSLP_PROFILE: where the time goes, by address, a thousand times a second (names: profile.py).
HANDLE g_main_thread;
DWORD WINAPI sampler(void* path) {
  FILE* f = std::fopen((const char*)path, "w");
  for (int i = 0; i < 20000 && f; ++i) {
    Sleep(1);
    SuspendThread(g_main_thread);
    CONTEXT c{}; c.ContextFlags = CONTEXT_CONTROL;
    const bool ok = GetThreadContext(g_main_thread, &c);
    ResumeThread(g_main_thread);
    if (ok && g_started) { std::fprintf(f, "%llx\n", (unsigned long long)c.Rip); if (i % 500 == 0) std::fflush(f); }
  }
  if (f) std::fclose(f);
  return 0;
}
}  // namespace

double now() {
  using namespace std::chrono;
  return duration<double>(steady_clock::now().time_since_epoch()).count();
}
uint32_t after(uint32_t s, int n) {
  for (; n > 0; --n) s = s * 214013u + 2531011u;
  for (; n < 0; ++n) s = (s - 2531011u) * 3115528533u;
  return s;
}
const Moving& moving(int k) { return g_moving[k]; }
Times& times() { return g_times; }
size_t covered() { return g_covered; }
int32_t next_frame() { return g_target ? g_target->frame : g_next; }
uint32_t seed_now() { return **g_seed_ptr; }

void process(const Input& in, float o[5], uint32_t* buttons) {
  auto stick = [](int rx, int ry, float* x, float* y) {
    double a = rx, b = ry;
    const double m = std::sqrt(a * a + b * b);
    if (m > 80) { a = (int)(a * 80 / m); b = (int)(b * 80 / m); }
    a /= 80; b /= 80;
    *x = std::fabs(a) <= 0.2750001 ? 0.0f : (float)a;
    *y = std::fabs(b) <= 0.2750001 ? 0.0f : (float)b;
  };
  stick(in.x, in.y, &o[0], &o[1]);
  stick(in.cx, in.cy, &o[2], &o[3]);
  float t = in.trigger <= 42 ? 0.0f : in.trigger / 140.0f;
  uint32_t b = in.buttons & 0x1F7Fu;
  if (b & 0x60) t = 1.0f;
  if (b & 0x10) { b |= 0x100; t = 0.35f; }
  o[4] = t;
  if (t > 0) b |= 0x80000000u;
  // HSD_PadADConvertCheck1: a stick's quarter, from 30 out.
  auto quarter = [](int rx, int ry) -> uint32_t {
    double x = rx, y = ry;
    const double m = std::sqrt(x * x + y * y);
    if (m > 80) { x = (int)(x * 80 / m); y = (int)(y * 80 / m); }
    if (std::sqrt(x * x + y * y) < 30) return 0;
    const float a = x == 0 ? (y >= 0 ? 1.5707963267948966f : -1.5707963267948966f) : (float)std::atan2(y, x);
    uint32_t q = 0;
    if (a < -2.356194490192345) q |= 4;
    if (a >= -2.356194490192345 && a <= -0.7853981633974483) q |= 2;
    if (a > -0.7853981633974483 && a < 0.7853981633974483) q |= 8;
    if (a >= 0.7853981633974483 && a <= 2.356194490192345) q |= 1;
    if (a > 2.356194490192345) q |= 4;
    return q;
  };
  b |= quarter(in.x, in.y) << 16 | quarter(in.cx, in.cy) << 20;
  *buttons = b;
}

StateP keep() {
  if (g_target) return g_target;
  const double t = now();
  find_written();
  for (uint32_t i : g_written) {
    if (g_live[i]) continue;
    auto p = std::allocate_shared<Page>(Pool<Page>());
    std::memcpy(p->b, g_slots[i].at, g_slots[i].size);
    g_live[i] = std::move(p);
    ++g_times.pages_kept;
  }
  g_written.clear();
  auto s = std::make_shared<State>();
  s->frame = g_next;
  for (size_t c = 0; c < g_groups.size(); ++c) if (!g_groups[c]) {
    g_groups[c] = std::make_shared<Group>();
    for (size_t i = c * 64; i < std::min(g_slots.size(), c * 64 + 64); ++i) g_groups[c]->p[i % 64] = g_live[i];
  }
  s->groups = g_groups;
  s->before = g_before;
  s->seed = seed_now();
  g_times.keep += now() - t; ++g_times.keeps;
  return s;
}
void go_to(const StateP& s) { g_target = s; }
Result step(const Pair& in) {
  const double t = now();
  g_in = in;
  g_out = Result{};
  SwitchToFiber(g_game_fiber);
  g_before = in;
  g_times.step += now() - t; ++g_times.steps;
  return g_out;
}

void run(const std::string& library, const std::string& iso, const Setup& s, void (*body)()) {
  g_verbose = std::getenv("VSLP_LOG") != nullptr;
  g_setup = s; g_body = body;
  std::memcpy(g_start.game_info, s.info, sizeof g_start.game_info);
  g_start.random_seed = s.seed; g_start.codes = s.codes; g_start.frozen_ps = s.frozen;
  g_start.preload_ps = 1;
  g_iso = CreateFileA(iso.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
  if (g_iso == INVALID_HANDLE_VALUE) die("can't open %s", iso.c_str());
  g_h1.release(); g_h2.release(); g_h4.release();
  if (VirtualAlloc((void*)kMem1, kAll, MEM_RESERVE | MEM_COMMIT | MEM_WRITE_WATCH, PAGE_READWRITE) != (void*)kMem1 ||
      VirtualAlloc((void*)kLocked, kLockedSize, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE) != (void*)kLocked ||
      VirtualAlloc((void*)kWork, kWorkSize, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE) != (void*)kWork)
    die("the game's addresses are taken");
  g_aram = (uint8_t*)std::calloc(MU_HOST_ARAM_BYTES, 1);
  read_fst();
  read_names(library);
  AddVectoredExceptionHandler(1, crashed);
  uint8_t* m = load_library(library);
  const auto entry = (mu::MuGameEntry)export_of(m, "mu_game_entry");
  if (const char* p = std::getenv("VSLP_PROFILE")) {
    DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &g_main_thread, 0, FALSE, DUPLICATE_SAME_ACCESS);
    CreateThread(nullptr, 0, sampler, (void*)p, 0, nullptr);
  }
  static mu::MuHostApi api = host();
  // Fields are only ever added at the end, so a library a version or two older takes the same table.
  bool taken = false;
  for (int back = 0; entry && back < 4 && !(taken = entry(&api, &g_game) == 0); ++back) --api.version;
  if (!taken) die("the library refused the host's version");
  g_game_fiber = ConvertThreadToFiber(nullptr);
  g_body_fiber = CreateFiber(64u << 20, body_fiber, nullptr);
  g_game.run();
}
}  // namespace engine
