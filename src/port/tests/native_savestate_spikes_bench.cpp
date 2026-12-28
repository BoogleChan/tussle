// The rollback snapshot engine as a match uses it: 42 MB write-watched, 1.9 MB not, a capture a frame, a load every third.
#include "native_savestate.h"
#include <windows.h>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
int main(int argc, char** argv) {
  const int frames = argc > 1 ? atoi(argv[1]) : 20000;
  const size_t W = 41943040, U = 1935368;
  uint8_t* w = (uint8_t*)VirtualAlloc(nullptr, W, MEM_RESERVE | MEM_COMMIT | MEM_WRITE_WATCH, PAGE_READWRITE);
  uint8_t* u = (uint8_t*)VirtualAlloc(nullptr, U, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
  memset(w, 1, W); memset(u, 1, U);
  native_savestate::Engine e;
  e.begin({{w, (uint32_t)W}, {u, (uint32_t)U}}, 7);
  srand(3);
  using clk = std::chrono::steady_clock;
  double cmax = 0, lmax = 0, csum = 0, lsum = 0; int cslow = 0, lslow = 0, loads = 0; uint64_t h = 0;
  auto ms = [](clk::time_point a) { return std::chrono::duration<double, std::milli>(clk::now() - a).count(); };
  const auto t0 = clk::now();
  for (int f = 1; f <= frames; ++f) {
    for (int i = 0; i < 150; ++i) w[(size_t)(rand() % 2000) * 4096 + rand() % 4096] = (uint8_t)rand();   // the game's frame
    for (int i = 0; i < 20; ++i) u[(size_t)(rand() % 400) * 4096 + rand() % 4096] = (uint8_t)rand();
    auto a = clk::now(); e.capture(f); double d = ms(a); csum += d; cmax = std::max(cmax, d); cslow += d > 2.0;
    if (f % 3 == 0 && f > 3) {
      a = clk::now(); const bool ok = e.load(f - 2); d = ms(a); if (!ok) { puts("load failed"); return 1; }
      lsum += d; lmax = std::max(lmax, d); lslow += d > 2.0; ++loads;
      e.capture(f - 2);
    }
    if (f % 1000 == 0) h ^= native_savestate::hash_spans(e.spans()) + f;
    // a frame's pace, shortened: the workers sleep between jobs as they do in a match
    if (f % 4 == 0) Sleep(1);
  }
  printf("%d captures: %.3f ms average, %.2f at most, %d over 2 ms; %d loads: %.3f average, %.2f at most, %d over 2 ms; state %016llx; %.1f s\n",
         frames, csum / frames, cmax, cslow, loads, lsum / loads, lmax, lslow, (unsigned long long)h, ms(t0) / 1000);
}
