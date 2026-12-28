// FullscreenKeep's timing: g++ -std=c++17 -Iruntime/host tests/fullscreen_keep_test.cpp
#include "fullscreen_keep.h"
#include <cstdio>
static int bad = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAILED line %d: %s\n", __LINE__, #x); ++bad; } } while (0)
int main() {
  { host::FullscreenKeep k; CHECK(!k.due(100000)); CHECK(!k.settled(100000)); CHECK(!k.display_changing(10)); }
  { // the player moves the window: one check, after it settles, and it is theirs
    host::FullscreenKeep k; k.window_moved(1000); k.window_moved(1400);
    CHECK(!k.due(1499)); CHECK(k.due(1500)); CHECK(!k.display_changing(1500)); CHECK(!k.due(9000));
  }
  { // the screen goes, comes back 3 s later: checked at both, watched 5 s after the last, told once each
    host::FullscreenKeep k; k.display_changed(1000);
    CHECK(k.due(1000)); CHECK(!k.due(1100)); CHECK(k.due(1250)); CHECK(!k.settled(1999)); CHECK(k.settled(2000)); CHECK(!k.settled(2001));
    k.display_changed(4000);
    CHECK(k.due(4000)); CHECK(k.display_changing(8999)); CHECK(k.settled(5000));
    int checks = 0; for (uint64_t t = 4001; t < 20000; t += 16) checks += k.due(t);
    CHECK(checks >= 19 && checks <= 21); CHECK(!k.display_changing(9000));
  }
  { // Windows moves the window after the watch ended: still checked
    host::FullscreenKeep k; k.display_changed(0); for (uint64_t t = 0; t < 7000; t += 16) k.due(t);
    k.window_moved(8000); CHECK(k.due(8500));
  }
  std::printf(bad ? "%d failed\n" : "fullscreen_keep: all passed\n", bad);
  return bad != 0;
}
