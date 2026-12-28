// Typed keys kept out of the controller, and Caps Lock (runtime/host/typing_keys.h).
// SPDX-License-Identifier: GPL-2.0-or-later
#include <cstdio>
#include "typing_keys.h"

static int g_failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++g_failures; } } while (0)

int main() {
  host::TypingKeys t;
  bool down = true;
  auto any = [&] { return down; };
  CHECK(!t.blocks(1000, any));                      // playing: held keys are buttons
  t.typing(true, 1000);
  down = false;
  CHECK(t.blocks(1016, any) && t.held());           // typing, between two keys
  t.typing(true, 1016);
  down = true;                                      // Return ends the line and is still held
  t.typing(false, 1032);
  CHECK(t.blocks(1032, any) && t.blocks(5000, any));
  down = false;
  CHECK(!t.blocks(5016, any) && !t.held());
  down = true;
  CHECK(!t.blocks(5032, any));                      // the next press is a button again
  t.typing(true, 6000);                             // the menu went away without a word
  down = false;
  CHECK(t.blocks(6200, any) && !t.blocks(6300, any));
  for (int i = 0; i < 100; ++i) t.typing(false, 7000 + i);   // menus that take no text change nothing
  down = true;
  CHECK(!t.blocks(7200, any));
  using host::typed_letter;
  CHECK(typed_letter('Q', false, false) == 'q' && typed_letter('Q', true, false) == 'Q');
  CHECK(typed_letter('Q', false, true) == 'Q' && typed_letter('Q', true, true) == 'q');
  std::printf(g_failures ? "%d failures\n" : "typing_keys_test: ok\n", g_failures);
  return g_failures != 0;
}
