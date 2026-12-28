// X + Y + START held: a GameCube controller's neutral taken again (runtime/host/recentre_hold.h).
// SPDX-License-Identifier: GPL-2.0-or-later
#include <cstdio>
#include "../runtime/host/recentre_hold.h"

static int g_failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++g_failures; } } while (0)

// Read every 1/60 s from `from` for `seconds`: how often it fired.
static int hold(host::RecentreHold& h, uint8_t a, uint8_t b, double from, double seconds) {
  int n = 0;
  for (int i = 0; i < (int)(seconds * 60); ++i) n += h.step(a, b, from + i / 60.0);
  return n;
}
int main() {
  host::RecentreHold h;
  CHECK(hold(h, 0x0C, 0x01, 0, 2.9) == 0);
  CHECK(hold(h, 0, 0, 2.9, 0.1) == 0);
  CHECK(hold(h, 0x0C, 0x01, 3, 2.9) == 0);     // let go before: afresh
  CHECK(hold(h, 0x0C, 0x01, 5.9, 10) == 1);    // once a hold, however long
  CHECK(hold(h, 0, 0, 16, 0.1) == 0);
  CHECK(hold(h, 0x0C, 0x01, 17, 3.1) == 1);    // and again after letting go
  h = {};
  CHECK(hold(h, 0x0D, 0x01, 0, 5) == 0);       // A with them (a Phob's safe mode)
  CHECK(hold(h, 0x0C, 0x09, 6, 5) == 0);       // L with them
  CHECK(hold(h, 0x0C, 0x00, 12, 5) == 0);      // X and Y alone
  CHECK(hold(h, 0x0C, 0x01, 20, 1) == 0);
  CHECK(hold(h, 0x0C, 0x01, 30, 2.9) == 0);    // unread in between
  if (!g_failures) std::printf("recentre_hold_test: passed\n");
  return g_failures != 0;
}
