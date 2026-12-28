// When another player's early pads stop being used (src/sourceport/game/shim/mu_early_trust.h): an honest player whose
// stick is still moving keeps them, made-up pads lose them.
#include "../../sourceport/game/shim/mu_early_trust.h"
#include <cstdio>
#include <cstdlib>
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #x); return 1; } } while (0)

struct Pad { unsigned char b[12] = {}; };
static Pad pad(unsigned buttons, int x = 0, int y = 0, int cx = 0, int cy = 0, int l = 0, int r = 0) {
  Pad p;
  p.b[0] = (unsigned char)(buttons >> 8); p.b[1] = (unsigned char)buttons;
  p.b[2] = (unsigned char)x; p.b[3] = (unsigned char)y; p.b[4] = (unsigned char)cx; p.b[5] = (unsigned char)cy;
  p.b[6] = (unsigned char)l; p.b[7] = (unsigned char)r;
  return p;
}
static bool worse(Pad early, Pad plain, Pad actual) { return early_worse_than_plain(early.b, plain.b, actual.b) != 0; }

int main() {
  const Pad rest = pad(0);
  CHECK(!worse(pad(0x100), rest, pad(0x100)));                    // exact
  CHECK(!worse(pad(0, 40), rest, pad(0, 80)));                    // the stick on its way: rest was wrong too
  CHECK(!worse(pad(0x400, 30, 10), rest, pad(0x400, 70, 30)));    // the jump right, the stick not there yet
  CHECK(worse(pad(0x100), rest, rest));                           // a press that never came
  CHECK(worse(pad(0, 80), pad(0, 40), pad(0, 40)));
  CHECK(worse(pad(0x100, 80), rest, pad(0, 80)));                 // the stick right, a made-up press
  CHECK(worse(pad(0, 80, 80), rest, pad(0, 80, 0)));              // one axis right, the other made up
  CHECK(worse(pad(0, 80, 0, 0, 0, 200), rest, pad(0, 80)));       // a made-up shield
  CHECK(!worse(pad(0, 0, 0, 0, 0, 42), rest, rest));              // the triggers' dead zone

  std::srand(5);
  // Honest: 2000 changes caught at a random point of the stick's way, the button already down.
  unsigned scored = 0, missed = 0;
  for (int i = 0; i < 2000; ++i) {
    const int x0 = std::rand() % 161 - 80, y0 = std::rand() % 161 - 80, x1 = std::rand() % 161 - 80, y1 = std::rand() % 161 - 80;
    const int part = std::rand() % 101;
    const Pad plain = pad(0, x0, y0), actual = pad(0x200, x1, y1);
    const Pad early = pad(0x200, x0 + (x1 - x0) * part / 100, y0 + (y1 - y0) * part / 100);
    CHECK(!early_score(&scored, &missed, early.b, plain.b, actual.b));
  }
  CHECK(scored == 2000 && missed == 0);
  // Made up, as MELEE_TEST_EARLY_LIE does it (the first button byte inverted), on real changes: stopped at the 24th.
  scored = missed = 0;
  int stopped = 0;
  for (int i = 1; i <= 40 && !stopped; ++i) {
    const Pad plain = pad(0, i), actual = pad(0x200, 40 + i);
    Pad early = actual; early.b[0] ^= 0x1F;
    if (early_score(&scored, &missed, early.b, plain.b, actual.b)) stopped = i;
  }
  CHECK(stopped == 24);
  // Made up while the player holds still: the same.
  scored = missed = 0; stopped = 0;
  for (int i = 1; i <= 40 && !stopped; ++i) if (early_score(&scored, &missed, pad(0, 90).b, rest.b, rest.b)) stopped = i;
  CHECK(stopped == 24);
  std::puts("early trust: honest pads kept, made-up pads stopped");
  return 0;
}
