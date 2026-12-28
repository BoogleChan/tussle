/* Early inputs, the receiving side: how two pads compare, and when another player's early pads stop being used.
 * Plain C with no game types: mu_online_prediction.inc and src/port/tests/early_trust_test.cpp include it. Pads are in
 * wire form (buttons, main stick, C-stick, triggers).
 *
 * Trust. An early pad is sent the moment the controller crosses a line the game acts on, often with the stick still on
 * its way, so its stick bytes are rarely the ones the real pad ends up with: 72-85% of an honest player's early guesses
 * at 86 ms ping (real replays' sticks, docs/codebase-notes.md "Early inputs: trust"). Melee Unlocked 1.0.95 counted every
 * such guess as wrong and stopped using the player's early pads after 24. Repeating the last pad would have been wrong
 * on those frames too, so they cost nothing. What counts here is a guess that is worse than repeating: something the
 * early pad got wrong that the repeated pad had right. Made-up pads do that every time. */
#ifndef MU_EARLY_TRUST_H
#define MU_EARLY_TRUST_H
#include <string.h>

/* Whether two pads differ the way the game would act on (the comparison Slippi's prediction check
 * makes: the buttons it reads, both sticks, the triggers outside their dead zone). */
static int pads_differ(const unsigned char* a, const unsigned char* b)
{
    int t;
    if ((a[0] & 0x1F) != (b[0] & 0x1F) || (a[1] & 0x7F) != (b[1] & 0x7F) || memcmp(a + 2, b + 2, 4) != 0) {
        return 1;
    }
    for (t = 6; t < 8; t++) {
        if (a[t] <= 42 && b[t] <= 42) {
            continue;
        }
        if (a[t] != b[t]) {
            return 1;
        }
    }
    return 0;
}

/* The lines the game acts on, for bytes 2-5: main stick X and Y, C-stick X and Y (early_input_rules.h). */
static int early_axis_crossed(const unsigned char* a, const unsigned char* b, int byte)
{
    static const signed char lines[4][4] = {
        {-64, -23, 23, 64}, {-56, -23, 23, 53}, {-64, -23, 23, 64}, {-53, -23, 23, 53}};
    const int va = (signed char) a[byte], vb = (signed char) b[byte];
    int i;
    for (i = 0; i < 4; i++) {
        const int line = lines[byte - 2][i];
        if ((line < 0 ? va <= line : va >= line) != (line < 0 ? vb <= line : vb >= line)) {
            return 1;
        }
    }
    return 0;
}

/* `early` got something wrong that `plain` (the pad predicted without it) had right, against the pad that came. */
static int early_worse_than_plain(const unsigned char* early, const unsigned char* plain, const unsigned char* actual)
{
    int i;
    if (!pads_differ(early, actual)) {
        return 0;
    }
    if (!pads_differ(plain, actual)) {
        return 1;
    }
    /* Both are wrong somewhere: button by button, then line by line. */
    if (((early[0] ^ actual[0]) & ~(plain[0] ^ actual[0]) & 0x1F) || ((early[1] ^ actual[1]) & ~(plain[1] ^ actual[1]) & 0x70)) {
        return 1;
    }
    for (i = 2; i < 6; i++) {
        if (early_axis_crossed(early, actual, i) && !early_axis_crossed(plain, actual, i)) {
            return 1;
        }
    }
    for (i = 6; i < 8; i++) {
        if ((early[i] >= 43) != (actual[i] >= 43) && (plain[i] >= 43) == (actual[i] >= 43)) {
            return 1;
        }
    }
    return 0;
}

/* One early guess whose real pad has come. Returns 1 when this player's early pads should no longer be used: 24 or more
 * guesses, over half of them worse than repeating the last pad. */
static int early_score(unsigned int* scored, unsigned int* worse, const unsigned char* early, const unsigned char* plain,
                       const unsigned char* actual)
{
    ++*scored;
    if (early_worse_than_plain(early, plain, actual)) {
        ++*worse;
    }
    return *scored >= 24 && *worse * 2 > *scored;
}
#endif
