/* Options > Controllers > Phob: everything a PhobGCC's buttons can change once its safe mode is off (github.com/PhobGCC/PhobGCC-SW,
 * firmware 0.31, processButtons), each as an entry of its own (docs/controllers-menu-mockup-2026-12-24.md). The Phob keeps them:
 * the game changes nothing. A on an entry and the page listens: it shows the buttons to hold, and reads the value from what the
 * Phob answers with, its sticks and triggers held at the value for a moment. SPDX-License-Identifier: GPL-2.0-or-later */
#include <math.h>
#include <string.h>
#include <melee/lb/lbaudio_ax.h>
#include <melee/mn/inlines.h>
#include <mu_native.h>
#include "mu_controllers.h"
#include "mu_menu_kit.h"

int snprintf(char* dst, __SIZE_TYPE__ size, const char* format, ...);
float atanf(float);
float expf(float);

#define TALL (784.0f / 1204.0f)
#define YELLOW 0xFFCB4B
#define FAINT 0x4D4D57
#define EDGE 0xCCCCDB
#define DARK 0x6B6B75
enum { K_A = 1, K_B = 2, K_X = 4, K_Y = 8, K_Z = 16, K_START = 32, K_L = 64, K_R = 128, K_DU = 256, K_DD = 512, K_UD = K_DU | K_DD, K_BUTTONS = 255 };

/* hold: the buttons held first; last: the one pressed then (K_UD: the D-pad, up for more). act: it does something, and has no value. */
typedef struct { const char* name; u16 hold, last; s16 lo, hi, def; const char* act; u8 red; const char* say; } Ps;
static const Ps ps[PS_COUNT] = {
    [PS_SX] = { "Snapback X", K_A | K_X, K_UD, -10, 10, 4, NULL, 0, "Stops the stick's bounce when you let go." },
    [PS_SY] = { "Snapback Y", K_A | K_Y, K_UD, -10, 10, 4, NULL, 0, "Stops the stick's bounce when you let go." },
    [PS_WX] = { "Waveshaping X", K_L | K_X, K_UD, -24, 24, 0, NULL, 0, "Makes fast moves read as on a worn stick." },
    [PS_WY] = { "Waveshaping Y", K_L | K_Y, K_UD, -24, 24, 0, NULL, 0, "Makes fast moves read as on a worn stick." },
    [PS_MX] = { "Smoothing X", K_R | K_X, K_UD, 0, 18, 0, NULL, 0, "Smooths what the stick sends." },
    [PS_MY] = { "Smoothing Y", K_R | K_Y, K_UD, 0, 18, 0, NULL, 0, "Smooths what the stick sends." },
    [PS_CARD] = { "Cardinals", K_R | K_A, K_UD, -2, 6, 6, NULL, 0, "Pulls the stick onto straight up, down, left, right." },
    [PS_SCALE] = { "Reach", K_L | K_A, K_UD, 90, 110, 100, NULL, 0, "How far the stick goes to reach the edge." },
    [PS_SHOWA] = { "Read them", K_L, K_START, 0, 0, 0, "READ", 0, "Your Phob shows its stick filters. Nothing changes." },
    [PS_CMX] = { "Snapback X", K_A | K_X | K_Z, K_UD, 0, 18, 5, NULL, 0, "Smooths the C-stick, so its bounce does nothing." },
    [PS_CMY] = { "Snapback Y", K_A | K_Y | K_Z, K_UD, 0, 18, 5, NULL, 0, "Smooths the C-stick, so its bounce does nothing." },
    [PS_CWX] = { "Waveshaping X", K_L | K_X | K_Z, K_UD, -24, 24, 0, NULL, 0, "Makes fast moves read as on a worn stick." },
    [PS_CWY] = { "Waveshaping Y", K_L | K_Y | K_Z, K_UD, -24, 24, 0, NULL, 0, "Makes fast moves read as on a worn stick." },
    [PS_CCARD] = { "Cardinals", K_R | K_A | K_Z, K_UD, -2, 6, 6, NULL, 0, "Pulls the C-stick onto straight up, down, left, right." },
    [PS_CSCALE] = { "Reach", K_L | K_A | K_Z, K_UD, 90, 110, 100, NULL, 0, "How far the C-stick goes to reach the edge." },
    [PS_SHOWC] = { "Read them", K_R, K_START, 0, 0, 0, "READ", 0, "Your Phob shows its C-stick filters. Nothing changes." },
    [PS_LM] = { "L mode", K_A | K_B, K_L, 1, 9, 1, NULL, 0, "What the L trigger sends. Each press: the next of 9." },
    [PS_RM] = { "R mode", K_A | K_B, K_R, 1, 9, 1, NULL, 0, "What the R trigger sends. Each press: the next of 9." },
    [PS_LO] = { "L value", K_L | K_B, K_UD, 49, 227, 49, NULL, 0, "The number modes 4 to 9 use. Hold the D-pad to run." },
    [PS_RO] = { "R value", K_R | K_B, K_UD, 49, 227, 49, NULL, 0, "The number modes 4 to 9 use. Hold the D-pad to run." },
    [PS_SHOWT] = { "Read them", K_L | K_R, K_Z, 0, 0, 0, "READ", 0, "Your Phob shows both triggers' settings." },
    [PS_RUMBLE] = { "Rumble", K_A | K_B, K_UD, 0, 11, 9, NULL, 0, "How hard your Phob rumbles." },
    [PS_AUTO] = { "Auto start", K_A | K_X | K_Y, K_Z, 0, 1, 0, NULL, 0, "Whether the sticks work at once when plugged in." },
    [PS_TOURN] = { "Lockouts", K_Z | K_START, K_DU, 1, 6, 1, NULL, 0, "Keeps START and D-pad up from pausing by mistake." },
    [PS_RAW] = { "Raw sticks", K_L | K_R, K_UD, 0, 1, 0, NULL, 0, "Sends the sensors as they are, to test a stick." },
    [PS_REMAP] = { "Buttons", K_B | K_X, K_Y, 0, 1, 0, NULL, 0, "Which button does what, inside your Phob." },
    [PS_UNMAP] = { "Buttons back", K_B | K_X, K_R, 0, 0, 0, "RESET", 0, "Every button as printed on it again." },
    [PS_VERSION] = { "Firmware", K_A | K_Z, K_DU, 0, 999, 31, NULL, 0, "Which firmware your Phob has." },
    [PS_SAFE] = { "Safe mode", K_A | K_X | K_Y, K_START, 0, 0, 0, "LOCK", 0, "Locks these commands again. Plugging in locks them too." },
    [PS_SOFT] = { "Settings back", K_A | K_B | K_Z, K_START, 0, 0, 0, "RESET", 1, "Every setting here back to how a new Phob has it." },
    [PS_HARD] = { "Erase all", K_A | K_B | K_Z, K_DD, 0, 0, 0, "ERASE", 1, "Settings and both calibrations, erased." },
};
static const char* const button[10] = { "A", "B", "X", "Y", "Z", "START", "L", "R", "D-UP", "D-DOWN" };
static const char* const spoken[10] = { "A", "B", "X", "Y", "Z", "START", "L", "R", "D-pad up", "D-pad down" };
static const u8 order8[8] = { 0, 1, 8, 6, 7, 2, 3, 4 };   /* a remap asks for A, B, D-pad up, L, R, X, Y, Z */

static struct {
    int val[PS_COUNT];
    u32 known;
    int open;                 /* safe mode was seen to go off */
    /* while it listens */
    int t, bad, ok, cur, flash, flash_t;
    int down, a[2], c[2], la, ra;          /* the Phob now: its buttons by their own names, its sticks from the middle, its triggers */
    int P, last_p, digital, was_la, was_ra;   /* what was held a frame ago (a trigger pulled counts), and before the last jump */
    int jump, j_p, j_dp;
    int armed, solo, solo_t, rmp, seen;
    struct { int on, P, dp, t, have, got, a[2], c[2], la, ra; } ans;
    char why[72];
    struct { int key; int n; f32 src[90], out[90]; } curve[6];
} L;
MU_EXCLUSIONS(controllers_phobset, MU_EXCLUDE(L))

static f32 least(f32 a, f32 b) { return a < b ? a : b; }
static f32 most(f32 a, f32 b) { return a > b ? a : b; }
static int bits(int m) { int n = 0; for (; m != 0; m &= m - 1) { n++; } return n; }
static int knows(int id) { return (int) (L.known >> id & 1); }
static int value(int id) { return knows(id) ? L.val[id] : ps[id].def; }
static int fits(int id, int v) { return v >= ps[id].lo && v <= ps[id].hi; }
static int dec(int v) { return v <= 24 ? v : 100 - v; }   /* waveshaping on a trigger: under 0 as 100 and up */

int mc_ps_of(int row) { return row >= R_PS0 && row < R_PS0 + PS_COUNT ? row - R_PS0 : -1; }
int mc_ps_is_open(void) { return L.open; }
void mc_ps_open(int open) { L.open = open; }
void mc_ps_new(void) { memset(&L, 0, sizeof L); }
const char* mc_ps_name(int row) { return mc_ps_of(row) >= 0 ? ps[mc_ps_of(row)].name : ""; }

static void word(int id, int v, char* to)
{
    if (id == PS_AUTO || id == PS_RAW) {
        strcpy(to, v ? "ON" : "OFF");
    } else if (id == PS_VERSION) {
        snprintf(to, 12, "%d.%02d", v / 100, v % 100);
    } else if (id == PS_REMAP) {
        strcpy(to, v ? "CHANGED" : "PRINTED");
    } else if (v > 0 && (id == PS_SX || id == PS_SY || id == PS_WX || id == PS_WY || id == PS_CWX || id == PS_CWY || id == PS_CARD || id == PS_CCARD)) {
        snprintf(to, 12, "+%d", v);
    } else {
        snprintf(to, 12, "%d", v);
    }
}

const char* mc_ps_lamp(int row, int* dead)
{
    static char room[8][12];
    static int at;
    const int id = mc_ps_of(row);
    char* to = room[at = (at + 1) % 8];
    *dead = 0;
    if (row == R_GOL || row == R_GOR) {
        const int m = row == R_GOL ? PS_LM : PS_RM;
        *dead = !knows(m);
        snprintf(to, 12, knows(m) ? "MODE %d" : "--", L.val[m]);
        return to;
    }
    if (id < 0) {
        return "OPEN";
    }
    if (id == PS_SAFE) {
        *dead = L.open;
        return L.open ? "OFF" : "ON";
    }
    if (ps[id].act != NULL) {
        return ps[id].act;
    }
    if (!knows(id)) {
        *dead = 1;
        return "--";
    }
    word(id, L.val[id], to);
    *dead = strcmp(to, "OFF") == 0;
    return to;
}

static void means(int id, char* to)   /* what its value means */
{
    static const char* const mode[10] = { "", "1: as an original. Analog, then the click.", "2: the click only. No analog.", "3: analog only. No click.",
        "4: analog up to VALUE, then the click gives all of it.", "5: the click gives VALUE as analog. No click sent.",
        "6: the click gives VALUE as analog, and the click.", "7: analog times VALUE (1x to 3x), then the click.", "8: analog up to VALUE. No click sent.",
        "9: as 4, but 2.5 times as sensitive." };
    static const char* const tour[7] = { "", "1: D-pad up and START answer at once.", "2: D-pad up must be held 1.5 seconds.", "3: D-pad up is off.",
        "4: START must be held 1.5 seconds.", "5: D-pad up and START must be held 1.5 seconds.", "6: D-pad up is off, START held 1.5 seconds." };
    const int v = L.val[id];
    char w[12];
    if (ps[id].act == NULL && id != PS_REMAP && id != PS_VERSION && !knows(id)) {
        char lo[12], hi[12];
        word(id, ps[id].lo, lo);
        word(id, ps[id].hi, hi);
        snprintf(to, 72, "Not shown yet. From %s to %s.", lo, hi);
        return;
    }
    word(id, v, w);
    switch (id) {
    case PS_SX: case PS_SY:
        snprintf(to, 72, v == 0 ? "0: off. The bounce gets through." : v > 0 ? "%s: the quick filter. Higher is stronger." : "%s: the gentle filter. Lower is stronger.", w);
        break;
    case PS_WX: case PS_WY: case PS_CWX: case PS_CWY:
        snprintf(to, 72, v == 0 ? "0: off." : v > 0 ? "%s: mild. A little like an old stick's." : "%s: strong. Much like an old stick's.", w);
        break;
    case PS_MX: case PS_MY: case PS_CMX: case PS_CMY: snprintf(to, 72, v == 0 ? "0: off." : "%d of 18. Higher is smoother, a little slower.", v); break;
    case PS_CARD: case PS_CCARD:
        snprintf(to, 72, v > 1 ? "%d: straight from %d units away. 6 is the widest." : v == 1 ? "1: straight from 1 unit away." : v == 0 ? "0: no pull, as an original controller." :
                 v == -1 ? "-1: never exactly straight, 1 unit off (UCF 0.84)." : "-2: never straight at all, 7 units off.", v, v);
        break;
    case PS_SCALE: case PS_CSCALE: snprintf(to, 72, "%d. 100 is the usual. From 90 to 110.", v); break;
    case PS_LM: case PS_RM: strcpy(to, mode[v]); break;
    case PS_LO: case PS_RO: {
        const int m = id == PS_LO ? PS_LM : PS_RM, k = knows(m) ? L.val[m] : 0;
        if (k == 7) {
            const int x = (int) ((0.0112f * v + 0.4494f) * 100 + 0.5f);
            snprintf(to, 72, "%d of 49 to 227. In mode 7: %d.%02d times.", v, x / 100, x % 100);
        } else {
            snprintf(to, 72, k > 3 ? "%d of 49 to 227. The most analog it sends." : k > 0 ? "%d of 49 to 227. Not used in modes 1 to 3." : "%d of 49 to 227.", v);
        }
        break;
    }
    case PS_RUMBLE: snprintf(to, 72, v == 0 ? "0: off. A, B then START shows it." : "%d of 11. 9 is as an original.", v); break;
    case PS_AUTO: strcpy(to, v ? "On: no B needed first." : "Off: after plugging in, press B on it first."); break;
    case PS_TOURN: strcpy(to, tour[v]); break;
    case PS_RAW: strcpy(to, v ? "On, until safe mode. D-pad down: off." : "Off. D-pad up: on."); break;
    case PS_REMAP: strcpy(to, "Then press the buttons to be A, B, D-pad up, L, R, X, Y, Z."); break;
    case PS_UNMAP: strcpy(to, "Only the buttons. No other setting changes."); break;
    case PS_VERSION: strcpy(to, !knows(id) ? "This page follows 0.31." : v == 31 ? "0.31: the one this page follows." : "This page follows 0.31. Buttons may differ on yours."); break;
    case PS_SAFE: strcpy(to, "Then A on a setting opens it once more."); break;
    case PS_SOFT: strcpy(to, "The calibration stays."); break;
    case PS_HARD: strcpy(to, "Hold for a second. It can't be taken back."); break;
    case PS_SHOWA: case PS_SHOWC: strcpy(to, "Cardinals and reach show only when they are changed."); break;
    default: strcpy(to, "Nothing changes."); break;
    }
}

void mc_ps_say(int row, char* to)
{
    const int id = mc_ps_of(row);
    strcpy(to, id >= 0 ? ps[id].say : row == R_GOL ? "The L trigger: what it sends, in nine modes." : row == R_GOR ? "The R trigger: what it sends, in nine modes." :
               row == R_GOA ? "The left stick: its filters, and calibrating it." : row == R_GOC ? "The C-stick: its filters, and calibrating it." :
               "Raw sticks, the firmware, and putting things back.");
}

const char* mc_ps_does(int row)
{
    const char *a, *b;
    const int id = mc_ps_of(row);
    return mc_needs(&a, &b) ? NULL : id < 0 ? "A: Open" : ps[id].act != NULL ? "A: Show the buttons" : "A: Change it on the Phob";
}

static void holds(int id, char* to)   /* "A, X, then D-pad up or down" */
{
    int i, n = 0;
    to[0] = 0;
    for (i = 0; i < 8; i++) {
        if (ps[id].hold >> i & 1) {
            strcat(to, n++ ? ", " : "");
            strcat(to, spoken[i]);
        }
    }
    strcat(to, ", then ");
    strcat(to, ps[id].last == K_UD ? "D-pad up or down" : ps[id].last == K_DU ? spoken[8] : ps[id].last == K_DD ? spoken[9] : "");
    for (i = 0; i < 8 && ps[id].last < K_DU; i++) {
        if (ps[id].last >> i & 1) {
            strcat(to, spoken[i]);
        }
    }
}

void mc_ps_about(int row, McAbout* a)
{
    static char each[2][160];
    const int id = mc_ps_of(row);
    char h[64], lo[12], hi[12], def[12];
    memset(a, 0, sizeof *a);
    if (id < 0) {
        a->what = "Opens a page of its own. Every setting there is kept in the Phob itself.";
        return;
    }
    holds(id, h);
    snprintf(each[0], sizeof each[0], "The game changes nothing in your Phob. Press A, then hold %s on the Phob itself.", h);
    a->what = ps[id].say;
    a->each[0] = each[0];
    a->each[1] = "The Phob answers by holding its sticks and triggers at the value for a moment. The page reads it there: a value shows -- until the Phob has shown it.";
    a->each[2] = "Safe mode must be off. A Phob turns it on each time it is plugged in.";
    if (ps[id].act == NULL) {
        word(id, ps[id].lo, lo);
        word(id, ps[id].hi, hi);
        word(id, ps[id].def, def);
        snprintf(each[1], sizeof each[1], "From %s to %s. A new Phob has %s.", lo, hi, def);
        a->each[3] = each[1];
    }
}

/* ---- listening ---- */

static void told(const char* s, int good)
{
    snprintf(L.why, sizeof L.why, "%s", s);
    L.ok = good ? 0 : 999;
    L.bad = good ? 999 : 0;
}

static void read(void)   /* the buttons by their own names, whatever they are mapped to; the sticks and triggers as it sends them */
{
    int a, i;
    L.down = 0;
    for (a = 0; a <= MU_CTL_DR; a++) {
        for (i = 0; i < 10 && (C.s.focus.actions >> a & 1); i++) {
            L.down |= (strcmp(C.d.name[a], button[i]) == 0) << i;
        }
    }
    if (C.s.sent_ok) {   /* 127 is its middle: a value shows as that many more or less */
        for (i = 0; i < 2; i++) {
            L.a[i] = C.s.sent[i] - 127;
            L.c[i] = C.s.sent[2 + i] - 127;
        }
        L.la = C.s.sent[4];
        L.ra = C.s.sent[5];
    } else {
        for (i = 0; i < 2; i++) {
            L.a[i] = C.s.raw[i];
            L.c[i] = C.s.raw[2 + i];
        }
        L.la = C.s.focus.l;
        L.ra = C.s.focus.r;
    }
}

static void stop(void)
{
    C.hear = 0;
    C.cool = 8;
    mu_controllers_host(MU_CTL_OP_QUIET, 0, 0, NULL);
}

void mc_ps_listen(int row)
{
    const int id = mc_ps_of(row);
    L.t = L.jump = L.P = L.last_p = L.digital = L.armed = L.solo = L.solo_t = L.seen = 0;
    L.bad = L.ok = 999;
    L.rmp = L.flash = -1;
    L.ans.on = 0;
    L.why[0] = 0;
    L.cur = id;
    C.hear = row + 1;
    C.told_at = 999;
    mu_controllers_host(MU_CTL_OP_QUIET, 1, 0, NULL);
    read();
    L.was_la = L.la;
    L.was_ra = L.ra;
}

static void take(int id, int v)
{
    L.val[id] = v;
    L.known |= 1u << id;
}
static int pair(int x, int y, int vx, int vy)
{
    if (!fits(x, vx) || !fits(y, vy)) {
        return 0;
    }
    take(x, vx);
    take(y, vy);
    return 1;
}

static int answer(int len)   /* the Phob held its sticks still with no button down: what it showed. len: how long, once it is over; -1 before */
{
    const int P = L.ans.P, dp = L.ans.dp, z = (P & K_Z) != 0, base = P & ~K_Z, *a = L.ans.a, *c = L.ans.c, la = L.ans.la, ra = L.ans.ra;
    int at = -1, ok = 0;
#define NEAR(n) (len > (n) - 7 && len < (n) + 7)
    if (dp) {
        if (base == (K_A | K_X) || base == (K_A | K_Y)) {
            ok = z ? pair(PS_CMX, PS_CMY, c[0], c[1]) : pair(PS_SX, PS_SY, c[0], c[1]);
            at = (z ? PS_CMX : PS_SX) + (base & K_Y ? 1 : 0);
        } else if (base == (K_L | K_X) || base == (K_L | K_Y)) {
            ok = z ? pair(PS_CWX, PS_CWY, c[0], c[1]) : pair(PS_WX, PS_WY, c[0], c[1]);
            at = (z ? PS_CWX : PS_WX) + (base & K_Y ? 1 : 0);
        } else if (!z && (base == (K_R | K_X) || base == (K_R | K_Y))) {
            ok = pair(PS_MX, PS_MY, c[0], c[1]);
            at = PS_MX + (base & K_Y ? 1 : 0);
        } else if (base == (K_A | K_R)) {
            ok = pair(PS_CARD, PS_CCARD, a[0], c[0]);
            at = z ? PS_CCARD : PS_CARD;
        } else if (base == (K_A | K_L)) {
            ok = pair(PS_SCALE, PS_CSCALE, a[0], c[0]);
            at = z ? PS_CSCALE : PS_SCALE;
        } else if (P == (K_B | K_L) || P == (K_B | K_R)) {
            ok = pair(PS_LO, PS_RO, la, ra);
            at = P & K_L ? PS_LO : PS_RO;
        } else if (P == (K_A | K_B) && fits(PS_RUMBLE, c[1])) {
            take(at = PS_RUMBLE, c[1]);
            ok = 1;
        } else if (P == (K_START | K_Z) && dp > 0 && fits(PS_TOURN, c[1])) {
            take(at = PS_TOURN, c[1]);
            ok = 1;
        } else if (P == (K_A | K_Z) && dp > 0 && fits(PS_VERSION, c[0] * 100 + c[1])) {
            take(at = PS_VERSION, c[0] * 100 + c[1]);
            ok = 1;
        }
    } else if (len >= 0) {
        int i, fifty = 1;
        for (i = 0; i < 2; i++) {
            fifty = fifty && (a[i] < 0 ? -a[i] : a[i]) > 47 && (a[i] < 0 ? -a[i] : a[i]) < 53 && (c[i] < 0 ? -c[i] : c[i]) > 47 && (c[i] < 0 ? -c[i] : c[i]) < 53;
        }
        if (NEAR(60) && fits(PS_LM, a[0]) && fits(PS_RM, c[0])) {
            at = knows(PS_RM) && c[0] != L.val[PS_RM] ? PS_RM : knows(PS_LM) && a[0] != L.val[PS_LM] ? PS_LM : P & K_R ? PS_RM : P & K_L ? PS_LM : L.cur == PS_RM ? PS_RM : PS_LM;
            ok = pair(PS_LM, PS_RM, a[0], c[0]);
        } else if (NEAR(120) && fifty) {
            take(at = PS_AUTO, a[0] > 0);
            ok = 1;
        } else if (NEAR(120) && P == K_L) {
            ok = pair(PS_SX, PS_SY, a[0], a[1]) | pair(PS_MX, PS_MY, c[0], c[1]) | pair(PS_WX, PS_WY, dec(la), dec(ra));
            at = PS_SHOWA;
        } else if (NEAR(120) && P == K_R) {
            ok = pair(PS_CMX, PS_CMY, a[0], a[1]) | pair(PS_CWX, PS_CWY, dec(la), dec(ra));
            at = PS_SHOWC;
        } else if (NEAR(120) && bits(P) == 2 && !(P & ~(K_L | K_R | K_Z))) {
            ok = pair(PS_LM, PS_RM, a[0], c[0]) | pair(PS_LO, PS_RO, la, ra);
            at = PS_SHOWT;
        } else if (NEAR(120) && bits(P) == 2 && !(P & ~(K_A | K_B | K_START)) && fits(PS_RUMBLE, c[1])) {
            take(at = PS_RUMBLE, c[1]);
            ok = 1;
        }
    }
#undef NEAR
    if (!ok) {
        return 0;
    }
    L.cur = L.flash = at;
    L.flash_t = 0;
    if (ps[at].act != NULL) {
        told("Read from your Phob.", 1);
    } else {
        char w[12], s[72];
        word(at, L.val[at], w);
        snprintf(s, sizeof s, "%s: %s.", ps[at].name, w);
        told(s, 1);
        if (at == PS_VERSION && L.val[at] != 31) {
            snprintf(s, sizeof s, "Firmware %s: this page follows 0.31.", w);
            told(s, 0);
        }
    }
    return 1;
}

static void defaults(void)
{
    int id;
    const int raw = L.val[PS_RAW], had = knows(PS_RAW);
    for (id = 0; id < PS_COUNT; id++) {
        if (ps[id].act == NULL) {
            take(id, ps[id].def);
        }
    }
    L.val[PS_RAW] = raw;
    L.known &= ~(1u << PS_VERSION);
    if (!had) {
        L.known &= ~(1u << PS_RAW);
    }
}

/* Both sticks sat in the corner: which command that was, by how long and by the buttons seen just before. 1: the page goes on listening. */
static int jumped(int len)
{
    const int P = L.j_p, now = L.down;
    if (len > 180) {
        L.open = 0;
        stop();
        mc_tell(1, "Safe mode is on: your Phob is locked again.", "A on a setting opens it once more.");
        return 0;
    }
    if (L.rmp >= 0) {
        L.rmp = -1;
        take(PS_REMAP, 1);
        L.flash = PS_REMAP;
        L.flash_t = 0;
        told("Its buttons are saved as you pressed them.", 1);
        return 1;
    }
    if (len < 60) {
        take(PS_RAW, L.j_dp > 0);
        L.cur = L.flash = PS_RAW;
        L.flash_t = 0;
        told(L.val[PS_RAW] ? "Raw sticks: on." : "Raw sticks: off.", 1);
        return 1;
    }
    if (bits(P & (K_A | K_X | K_Y)) >= 2 && !(P & K_B)) {   /* it began calibrating */
        const int c = (P & K_R) && !(P & K_L) ? 1 : (P & K_L) ? 0 : (now & K_R) && !(now & K_L) ? 1 : (now & K_L) ? 0 : C.phob == PH_CSTICK;
        stop();
        mu_controllers_host(MU_CTL_OP_QUIET, 1, 0, NULL);
        mc_phob_running(c ? 2 : 1);
        return 0;
    }
    if (bits(P & (K_A | K_B | K_Z)) >= 2 && !(P & K_X)) {
        const int hard = L.j_dp < 0;
        defaults();
        take(PS_REMAP, 0);
        L.cur = hard ? PS_HARD : PS_SOFT;
        told(hard ? "Erased: settings and both calibrations." : "Every setting is back to a new Phob's.", 1);
        return 1;
    }
    if ((P & K_R) || (now & (K_B | K_X | K_Y | K_R))) {
        take(PS_REMAP, 0);
        L.cur = PS_UNMAP;
        L.flash = PS_REMAP;
        L.flash_t = 0;
        told("Every button is as printed again.", 1);
        return 1;
    }
    L.rmp = L.seen = 0;
    L.cur = PS_REMAP;
    told("Now press the button that will be A.", 1);
    return 1;
}

static void follow(void)
{
    const int btn = L.down & K_BUTTONS, dp = L.down & K_DU ? 1 : L.down & K_DD ? -1 : 0;
    if (L.flash >= 0) {
        L.flash_t++;
    }
    if (L.rmp >= 0 && bits(L.seen) < 2 && bits(btn) > 1 + bits(L.seen)) {   /* a wrong guess: in the middle of choosing buttons no two are down */
        L.rmp = -1;
        take(PS_REMAP, 0);
        told("Every button is as printed again.", 1);
    }
    if (L.rmp >= 0) {
        const int fresh = L.down & ((K_BUTTONS & ~K_START) | K_DU) & ~L.seen;
        if (fresh) {
            char s[72];
            L.seen |= fresh;
            L.rmp = bits(L.seen);
            if (L.rmp < 8) {
                snprintf(s, sizeof s, "Now the button that will be %s.", spoken[order8[L.rmp]]);
                told(s, 1);
            }
        }
        L.P = btn;
        L.digital = 0;
        return;
    }
    if (L.ans.on) {
        const int moved = L.ans.have && (L.c[0] != L.ans.c[0] || L.c[1] != L.ans.c[1] || L.a[0] != L.ans.a[0] || L.a[1] != L.ans.a[1] || L.la != L.ans.la || L.ra != L.ans.ra);
        if (++L.ans.t == 3) {
            L.ans.have = 1;
            L.ans.a[0] = L.a[0];
            L.ans.a[1] = L.a[1];
            L.ans.c[0] = L.c[0];
            L.ans.c[1] = L.c[1];
            L.ans.la = L.la;
            L.ans.ra = L.ra;
            if (L.ans.dp) {
                L.ans.got = answer(-1);
            }
        }
        if (btn || (L.ans.t > 3 && moved) || L.ans.t > 130) {
            int got = L.ans.got;
            if (!L.ans.dp && L.ans.t <= 130 && L.ans.have) {
                got = answer(L.ans.t - 1);
            }
            if (!got && (L.ans.P & K_BUTTONS & ~(K_L | K_R)) == (ps[L.cur].hold & ~(K_L | K_R)) && L.ans.t > 20) {   /* its buttons, and nothing came of it */
                told("No answer. Is safe mode on? See Safe mode.", 0);
            }
            L.ans.on = 0;
        }
    } else if (!btn && L.P != 0 && (bits(L.P) > 1 || (L.P & (K_L | K_R))) && L.t > 20 && (L.digital || L.la != L.was_la || L.ra != L.was_ra)) {
        L.ans.on = 1;
        L.ans.P = L.P;
        L.ans.dp = dp;
        L.ans.t = L.ans.have = L.ans.got = 0;
    }
    /* a trigger in a mode without its click still shows as pulled: that counts as held, to tell the commands apart */
    L.digital = btn != 0;
    L.was_la = L.la;
    L.was_ra = L.ra;
    L.P = btn;
    if (!L.ans.on) {
        L.P |= (L.la >= 45 ? K_L : 0) | (L.ra >= 45 ? K_R : 0);
    }
    if (L.P != 0) {
        L.last_p = L.P;
    }
}

void mc_ps_tick(void)
{
    int top, n;
    read();
    top = L.a[0] > 120 && L.a[1] > 120 && L.c[0] > 120 && L.c[1] > 120;   /* it heard a command */
    L.t++;
    L.bad++;
    L.ok++;
    if (top) {
        if (L.jump == 0) {
            L.j_p = L.last_p;
            L.j_dp = L.down & K_DU ? 1 : L.down & K_DD ? -1 : 0;
            L.ans.on = 0;
        }
        L.jump++;
        return;
    }
    if (L.jump > 0) {
        const int len = L.jump;
        L.jump = L.P = L.armed = 0;
        if (!jumped(len)) {
            return;
        }
    }
    follow();
    if (L.rmp < 0 && L.cur >= 0 && C.hear != R_PS(L.cur) + 1) {   /* it changed another setting than the one asked for: the page goes there */
        u8 l[R_COUNT];
        int i;
        C.hear = R_PS(L.cur) + 1;
        for (i = mc_live(S_PHOB, l) - 1; i >= 0; i--) {
            if (l[i] == R_PS(L.cur)) {
                C.row = l[i];
                C.on_at = 0;
            }
        }
    }
    n = bits(L.down);   /* done: A or B alone, pressed and let go */
    if (!L.armed) {
        L.armed = n == 0;
        return;
    }
    if (n == 1 && (L.down & (K_A | K_B)) && L.solo >= 0) {
        L.solo = 1;
        L.solo_t++;
    } else if (n) {
        L.solo = -1;
    } else {
        if (L.solo == 1 && L.solo_t < 30 && !L.ans.on && L.rmp < 0) {
            sfxForward();
            stop();
            C.r[C.row].k = 0;
            return;
        }
        L.solo = L.solo_t = 0;
    }
}

void mc_ps_two(char* a, char* b)
{
    const int id = L.cur;
    char h[64];
    if (L.bad < 200 || L.ok < 110) {
        strcpy(a, L.why);
    } else if (L.rmp >= 0) {
        snprintf(a, 72, "Press the button that will be %s.", spoken[order8[L.rmp]]);
    } else {
        means(id, a);
    }
    if (L.rmp >= 0) {
        snprintf(b, 72, "Button %d of 8. To stop, unplug the Phob.", L.rmp + 1);
    } else {
        holds(id, h);
        snprintf(b, 96, "Hold %s.   A or B alone: Done", h);
    }
}

/* ---- drawing ---- */

static int hears(int row) { return C.hear == row + 1; }
static int hears_ps(int id) { return C.hear == R_PS(id) + 1; }

static void listen_pad(McPad* p)   /* the buttons to hold lit, then the last one; whatever is really down, pressed in */
{
    const int id = L.cur, beat = C.t % 80;
    int lit = 0, i;
    memset(p, 0, sizeof *p);
    for (i = 0; i < 2; i++) {
        p->stick[i] = vm_clamp(L.a[i] / 100.0f, -1, 1);
        p->c[i] = vm_clamp(L.c[i] / 100.0f, -1, 1);
    }
    if (!L.ans.on && L.jump == 0 && L.rmp < 0) {
        lit = (beat < 56 ? ps[id].hold : 0) | (beat >= 40 && beat < 72 ? ps[id].last : 0);
    }
    for (i = 0; i < 10; i++) {
        if ((lit | L.down) >> i & 1) {
            p->lit |= 1u << i;   /* the actions A to D-pad down are in the buttons' order */
        }
        if (L.down >> i & 1) {
            p->press[i] = 1.0f;
        }
    }
}

static void listen_signs(f32 x, f32 y, f32 h)   /* one row: the buttons to hold, a gap, the one pressed last */
{
    const int id = L.cur, busy = L.jump > 0 || L.ok < 45;   /* only what was really read */
    const f32 k = h / 0.34f;
    f32 total = 0.0f, at;
    int i, pass;
    if (L.rmp >= 0) {
        for (i = 0; i < 8; i++) {
            mc_sign(button[order8[i]], x + (i - 3.5f) * 1.3f * k, y, 0.6f * k, h, i == L.rmp ? 1.0f : 0.55f, i > L.rmp, 0);
        }
        return;
    }
#define WIDE(i) ((strlen(button[i]) > 5 ? 1.8f : strlen(button[i]) > 2 ? 1.45f : 1.02f) * k)
    for (pass = 0; pass < 2; pass++) {
        at = x - total * 0.5f;
        for (i = 0; i < 20; i++) {
            const int b = i % 10, mask = i < 10 ? ps[id].hold : ps[id].last;
            if (i == 10) {
                at += 0.5f * k;
                total += pass ? 0.0f : 0.5f * k;
            }
            if (!(mask >> b & 1)) {
                continue;
            }
            if (pass) {
                mc_sign(button[b], at + WIDE(b) * 0.5f, y, WIDE(b) * 0.5f - 0.08f, h, 1.0f, !((L.down >> b & 1) || busy), ps[id].red && i >= 10);
            } else {
                total += WIDE(b);
            }
            at += WIDE(b);
        }
    }
#undef WIDE
    if (busy) {
        mc_sign("HEARD", x, y + h * 2.3f, 1.1f * k, h, 1.0f, 0, 0);
    }
}

static void bumped(int id)   /* its lamp jumps when the Phob has just shown it */
{
    if (hears_ps(id) && L.flash == id && L.flash_t < 30) {
        C.r[R_PS(id)].k = L.flash_t;
    }
}

static void ps_entry(int id, f32 x0, f32 x1, f32 y, f32 h, const char* name, f32 cell, f32 on)
{
    McEntry o = { cell, on, NULL, 0, 0, 0 };
    int dead;
    o.lamp = mc_ps_lamp(R_PS(id), &dead);
    o.red = ps[id].red;
    bumped(id);
    mc_entry(R_PS(id), x0, x1, y, h, name, o);
}
static void go_entry(int row, f32 x0, f32 x1, f32 y, f32 h, const char* name, f32 cell, f32 on, const char* lamp)
{
    const McEntry o = { cell, on, lamp, 0, 0, 0 };
    mc_entry(row, x0, x1, y, h, name, o);
}

static int pad_rgb(void) { return mc_kind(mc_dev()) != MU_CTL_GC ? 0x808080 : mc_port_rgb[C.port]; }

/* Phob: the controller with its parts named round it; a part opens its own page. */
static void main_page(int t)
{
    static const struct { u8 row; s16 px, py; s8 side, n; const char* name; s8 act; } part[6] = {
        { R_GOL, 230, 90, -1, 0, "L trigger", MU_CTL_L }, { R_GOA, 243, 353, -1, 1, "Left stick", -1 }, { R_PS(PS_TOURN), 428, 575, -1, 2, "Lockouts", MU_CTL_DU },
        { R_GOR, 978, 60, 1, 0, "R trigger", MU_CTL_R }, { R_PS(PS_REMAP), 985, 370, 1, 1, "Buttons", MU_CTL_A }, { R_GOC, 805, 625, 1, 2, "C-stick", -1 } };
    const f32 w = 5.5f, y = 2.05f, h = 0.78f;
    const int none = mc_kind(mc_dev()) != MU_CTL_GC, rgb = pad_rgb();
    const f32 on = none ? 0.4f : 1.0f;
    McPad p;
    int i;
    memset(&p, 0, sizeof p);
    if (C.hear) {
        listen_pad(&p);
    }
    if (t >= 10) {
        mc_cord_up(0.0f, y + w * TALL - 0.1f, 7.4f);
        for (i = 0; i < 6; i++) {
            const f32 X = (part[i].px / 1204.0f * 2 - 1) * w, Y = y - (part[i].py / 784.0f * 2 - 1) * w * TALL, by = 5.6f - 3.7f * part[i].n, s = part[i].side;
            const int sel = C.row == part[i].row, col = sel ? MC_ORANGE : DARK;
            mc_line(X, Y, s * 6.3f, by, 0.045f, col, 1.0f, 17.63f);
            mc_line(s * 6.3f, by, s * 7.1f, by, 0.045f, col, 1.0f, 17.63f);
            if (sel && !C.hear) {
                if (part[i].act >= 0) {
                    mc_pressing(&p, part[i].act, C.on_at < 6 ? vm_push(C.on_at) * 0.5f + 0.5f : 1.0f);
                } else {
                    *(part[i].row == R_GOA ? &p.stick_lit : &p.c_lit) = 1;
                }
            }
        }
        mc_live_pad(0.0f, y, w, rgb, &p);
        for (i = 0; i < 6; i++) {
            if (C.row == part[i].row) {
                mc_flat((part[i].px / 1204.0f * 2 - 1) * w, y - (part[i].py / 784.0f * 2 - 1) * w * TALL, 0.1f, 0.1f, MC_ORANGE, 1.0f, 17.8f);
            }
        }
        if (C.hear) {
            listen_signs(0.0f, -2.95f, 0.36f);
        } else if (none) {
            mc_words("Press a button", -4.4f, -2.35f, 8.8f, MC_GREY, 0.52f, MC_MID);
            mc_words("on your Phob", -4.4f, -3.25f, 8.8f, MC_GREY, 0.52f, MC_MID);
        } else {
            mc_sign(mc_lamp(mc_dev()), 0.0f, -2.8f, 2.4f, 0.42f * least(1.15f, vm_bump(C.port_k)), 1.0f, 0, 0);
        }
    }
    for (i = 0; i < 6; i++) {
        const int row = part[i].row, sel = C.row == row, id = mc_ps_of(row), hot = hears(row);
        const f32 x0 = part[i].side < 0 ? -13.3f : 7.1f, x1 = x0 + 6.2f, by = 5.6f - 3.7f * part[i].n;
        const char* lamp;
        int dead;
        mc_frame(x0, x1, by - 1.45f, by + 1.45f, t, hot ? MC_ORANGE : MC_RIM);
        mc_place(row, x0, x1, by - 1.45f, by + 1.45f);
        if (t < 11 + i) {
            continue;
        }
        if (sel) {
            mc_cursor(x0 + 0.05f, x1 - 0.05f, by + 0.1f, by + 1.4f);
        }
        mc_words(part[i].name, x0 + 0.3f + (sel ? mc_nudge() : 0.0f), by + 0.75f, 5.6f, mc_rgb(0.85f * on, 0.85f * on, 0.85f * on), 0.576f, MC_LEFT);
        lamp = mc_ps_lamp(row, &dead);
        if (id >= 0) {
            bumped(id);
        }
        mc_sign(lamp, (x0 + x1) * 0.5f, by - 0.72f, 2.6f, 0.52f * (sel || hot ? least(1.15f, vm_bump(C.r[row].k)) : 1.0f), on, dead, 0);
    }
    if (t < 14) {
        return;
    }
    mc_flat(0.0f, -5.64f, 13.3f, 1.56f, 0x000000, 0.28f, MC_Z);
    mc_edge(-13.3f, 13.3f, -7.2f, -4.08f, MC_RIM, 0.05f);
    mc_post(0.0f, -7.2f, -4.08f, 0.04f, MC_RIM);
    ps_entry(PS_SAFE, -13.3f, 0.0f, -4.86f, h, "Safe mode", 4.0f, on);
    ps_entry(PS_RUMBLE, 0.0f, 13.3f, -4.86f, h, "Rumble", 4.0f, on);
    ps_entry(PS_AUTO, -13.3f, 0.0f, -6.42f, h, "Auto start", 4.0f, on);
    go_entry(R_GOM, 0.0f, 13.3f, -6.42f, h, "More", 4.0f, on, "OPEN");
}

/* A stick's page: each setting beside what it does to a stick let go (snapback) or pushed fast (waveshaping, smoothing), worked out
 * by the Phob's own filter: grey the stick, gold what the game gets. An example, not this controller's own stick. */
static f32 swing(int t) { return t < 14 ? 100.0f : 100.0f * expf(-0.06f * (t - 14)) * cosf(2 * VM_PI * 0.035f * (t - 14)); }
static f32 dash(int t) { return t < 10 ? 0.0f : t > 26 ? 100.0f : 50.0f - 50.0f * cosf(VM_PI * (t - 10) / 16.0f); }

static void curve(int slot, int kind, int c, int axis, int v, f32 cx, f32 gy, f32 d)   /* kind: 0 snapback, 1 waveshaping, 2 smoothing */
{
    const int let_go = kind == 0 || (kind == 2 && c), n = let_go ? 90 : 60, key = 1 + kind + 4 * c + 8 * axis + 16 * (v + 64);
    const f32 hw = 1.98f, hh = 2.25f, lo = let_go ? -62.0f : -8.0f;
    int i;
    if (L.curve[slot].key != key) {
        McFilter st;
        McFilterSet s;
        f32 z[2] = { 0, 0 }, out[2];
        memset(&s, 0, sizeof s);
        (kind == 0 ? s.snap : kind == 1 ? s.wave : s.smooth)[axis] = v;
        mc_phob_rest(&st);
        z[axis] = let_go ? swing(0) : dash(0);
        for (i = 0; let_go && i < 400; i++) {
            mc_phob_filter(&st, z, &s, c, out);
        }
        for (i = 0; i < n; i++) {
            z[axis] = L.curve[slot].src[i] = let_go ? swing(i) : dash(i);
            mc_phob_filter(&st, z, &s, c, out);
            L.curve[slot].out[i] = out[axis];
        }
        L.curve[slot].key = key;
        L.curve[slot].n = n;
    }
#define X(i) (cx - hw + (10 + (i) * 400.0f / (n - 1)) / 420 * 2 * hw)
#define Y(q) (gy + hh - (288 - ((q) - lo) / (108 - lo) * 276) / 300 * 2 * hh)
    mc_flat(cx, Y(0.0f), hw * 400 / 420, 0.011f, 0xFFFFFF, 0.22f * d, MC_Z);
    for (i = 0; let_go && i < 19; i++) {
        mc_flat(cx - hw + (10 + i * 22 + 6.5f) / 420 * 2 * hw, Y(-23.0f), 6.5f / 420 * 2 * hw, 0.011f, 0xC83C32, 0.55f * d, MC_Z);
    }
    for (i = 1; i < n; i++) {
        mc_line(X(i - 1), Y(L.curve[slot].src[i - 1]), X(i), Y(L.curve[slot].src[i]), 0.024f, mc_dim(0x9696A0, d), 0.9f, 17.66f);
    }
    for (i = 1; i < n; i++) {
        mc_line(X(i - 1), Y(L.curve[slot].out[i - 1]), X(i), Y(L.curve[slot].out[i]), 0.033f, mc_dim(YELLOW, d), 1.0f, 17.68f);
    }
    i = C.t / 3 % (n + 12);
    if (i < n && d == 1.0f) {
        mc_flat(X(i), Y(L.curve[slot].out[i]), 0.1f, 0.1f, 0xFFFFFF, 1.0f, 17.7f);
    }
#undef X
#undef Y
}

static void cardinals(int v, f32 x, f32 gy, f32 d)   /* the stick's places near the right edge; gold: where a place ends up when it is moved */
{
    int q, y;
    f32 a;
#define X(q) (x - 4.1f + (30 + ((q) - 72) * 25.0f) / 840 * 8.2f)
#define Y(y) (gy + 2.3f - (240 - (y) * 20.0f) / 480 * 4.6f)
    mc_flat(x, gy, 4.1f, 0.012f, 0xFFFFFF, 0.22f * d, MC_Z);
    for (a = -0.16f; a < 0.145f; a += 0.02f) {
        mc_line(X(80 * cosf(a)), Y(80 * sinf(a)), X(80 * cosf(a + 0.02f)), Y(80 * sinf(a + 0.02f)), 0.015f, 0xFFFFFF, 0.35f * d, 17.66f);
    }
    for (q = 74; q <= 102; q += 4) {
        for (y = -10; y <= 10; y++) {
            const int ay = y < 0 ? -y : y;
            int to = y;
            if (q >= 80) {
                if (v > 0 && ay <= v) {
                    to = 0;
                }
                if (v < 0 && ay <= (v == -2 ? 6 : 0)) {
                    to = (y >= 0 ? 1 : -1) * (v == -2 ? 7 : 1);
                }
            }
            if (to != y || (q >= 80 && y == 0 && v > 0)) {
                mc_line(X(q), Y(y), X(q), Y(to), 0.015f, YELLOW, 0.55f * d, 17.66f);
                mc_dot(X(q), Y(y), 0.034f, mc_dim(0x9696A0, d), 0.55f, 17.67f);
                mc_dot(X(q), Y(to), 0.078f, mc_dim(YELLOW, d), 1.0f, 17.69f);
            } else {
                mc_dot(X(q), Y(y), 0.049f, mc_dim(0xC8C8D2, d), 0.9f, 17.67f);
            }
        }
    }
#undef X
#undef Y
}

static void small_pad(f32 x, f32 y, f32 w, f32 sy, f32 sh)
{
    McPad p;
    listen_pad(&p);
    mc_live_pad(x, y, w, pad_rgb(), &p);
    listen_signs(x, sy, sh);
}

static void stick_page(int c, int t)
{
    static const u8 kinds[2][6] = { { 0, 1, 2, 3, 4, 5 }, { 2, 1, 3, 4, 5, 5 } };   /* snapback, waveshaping, smoothing, cardinals, reach, calibration */
    static const char* const head[2][5] = { { "SNAPBACK", "WAVESHAPING", "SMOOTHING", "CARDINALS", "REACH" }, { "SNAPBACK", "WAVESHAPING", "CARDINALS", "REACH", "" } };
    static const u8 first[2][5] = { { PS_SX, PS_WX, PS_MX, PS_CARD, PS_SCALE }, { PS_CMX, PS_CWX, PS_CCARD, PS_CSCALE, 0 } };
    const int cells = c ? 5 : 6, cal = c ? R_CCAL : R_ACAL, show = c ? PS_SHOWC : PS_SHOWA, heard = C.hear ? C.hear - 1 : -1;
    int n, slot = 0;
    for (n = 0; n < cells; n++) {
        const int kind = kinds[c][n], wide = c && n == 4, two = kind < 3, id = kind < 5 ? first[c][n] : -1;
        const f32 x0 = -13.3f + 8.97f * (n % 3), x1 = x0 + (wide ? 2 : 1) * 8.97f - 0.27f, top = n < 3 ? 6.4f : -1.08f, y0 = top - 6.1f, x = (x0 + x1) * 0.5f, h = 0.66f;
        const f32 gy = y0 + 2 * h + 2.36f;
        const int hot = kind == 5 ? heard == cal || heard == R_PS(show) : id >= 0 && (heard == R_PS(id) || (two && heard == R_PS(id + 1)));
        mc_heading(kind == 5 ? "CALIBRATION" : head[c][n], x, top + 0.55f, 3.6f);
        mc_frame(x0, x1, y0, top, t, hot ? MC_ORANGE : MC_RIM);
        if (t < 10 + n) {
            slot += two ? 2 : 0;
            continue;
        }
        if (hot && kind != 5) {
            small_pad(x, gy + 0.65f, 2.6f, gy - 1.82f, 0.36f);
        }
        if (two) {
            int k;
            for (k = 0; k < 2; k++, slot++) {
                const f32 cx = k ? (x + x1) * 0.5f : (x0 + x) * 0.5f;
                if (!hot) {
                    curve(slot, kind, c, k, value(id + k), cx, gy, knows(id + k) ? 1.0f : 0.45f);
                }
                ps_entry(id + k, k ? x : x0, k ? x1 : x, y0 + h, h, k ? "Y" : "X", 2.7f, 1.0f);
            }
        } else if (kind == 3) {
            if (!hot) {
                cardinals(value(id), x, gy, knows(id) ? 1.0f : 0.45f);
            }
            ps_entry(id, x0, x1, y0 + h, h, "Snap", 3.4f, 1.0f);
        } else if (kind == 4) {
            const f32 k = 2.05f, d = knows(id) ? 1.0f : 0.45f;
            if (!hot) {
                mc_phob_gate(x, gy, k, 0.035f, 0x5C5C66);
                mc_phob_gate(x, gy, k * value(id) / 100.0f, 0.06f, mc_dim(0xFFCC4D, d));
                mc_ring(x, gy, k * 0.8f, 0.04f, mc_dim(MC_BLUE, d), 17.66f);
                mc_words("80", x - 1.0f, gy + 0.05f, 2.0f, MC_BLUE, 0.46f, MC_MID);
            }
            ps_entry(id, x0, x1, y0 + h, h, "Reach", 3.4f, 1.0f);
        } else {
            const int none = mc_kind(mc_dev()) != MU_CTL_GC;
            const f32 gx = wide ? x0 + 3.6f : x, gY = wide ? (y0 + top) * 0.5f : gy + 0.72f, gr = wide ? 2.75f : 1.68f;
            const f32 vx = none ? 0.0f : C.s.raw[2 * c], vy = none ? 0.0f : C.s.raw[2 * c + 1];
            const McEntry o = { wide ? 4.2f : 3.4f, 1.0f, "START", 0, 0, 0 };
            if (hot && !wide) {
                small_pad(x, gy + 1.05f, 2.3f, gy - 0.95f, 0.28f);
            } else if (hot) {
                small_pad(gx, gY + 0.5f, 3.2f, gY - 2.2f, 0.32f);
            } else {
                mc_phob_gate(gx, gY, gr, 0.05f, EDGE);
                mc_line(gx - gr, gY, gx + gr, gY, 0.02f, FAINT, 1.0f, 17.6f);
                mc_line(gx, gY - gr, gx, gY + gr, 0.02f, FAINT, 1.0f, 17.6f);
                mc_stick_cap(c, gx + vx * gr / 100, gY + vy * gr / 100, gr * 0.22f, c ? 0xFFD140 : pad_rgb(), 1.0f);
            }
            if (wide) {
                mc_post(x0 + 7.2f, y0, top, 0.04f, MC_RIM);
                mc_entry(cal, x0 + 7.2f, x1, top - 0.9f, 0.9f, "Calibrate", o);
                ps_entry(show, x0 + 7.2f, x1, top - 2.7f, 0.9f, "Read them", 4.2f, 1.0f);
                mc_words("Kept in the Phob itself.", x0 + 7.6f, top - 4.6f, 9.6f, MC_GREY, 0.54f, MC_LEFT);
            } else {
                mc_rule(x0, x1, y0 + 4 * h, 0.04f, MC_RIM);
                mc_entry(cal, x0, x1, y0 + 3 * h, h, "Calibrate", o);
                ps_entry(show, x0, x1, y0 + h, h, "Read them", 3.4f, 1.0f);
            }
        }
    }
}

/* Triggers: each on its spring, what it sends over its travel beside it (the firmware's nine modes; travel 0 to 255). */
static void sends(int mode, int travel, int click, int level, int* v, int* dig)
{
    const int r = travel < 3 ? 0 : travel;
    switch (mode) {
    case 2: *v = 0; *dig = click; break;
    case 3: *v = r; *dig = 0; break;
    case 4: *v = click ? 255 : r < level ? r : level; *dig = click; break;
    case 5: *v = click ? level : 0; *dig = 0; break;
    case 6: *v = click ? level : 0; *dig = click; break;
    case 7: *v = (int) least(255.0f, r * (0.0112f * level + 0.4494f)); *dig = click; break;
    case 8: *v = r < level ? r : level; *dig = 0; break;
    case 9: *v = click ? 255 : (int) least((f32) level, 2.5f * r); *dig = click; break;
    default: *v = r; *dig = click; break;
    }
}

static void triggers_page(int t)
{
    const f32 base = -5.75f, h = 0.8f;
    const int rgb = pad_rgb();
    int k;
    for (k = 0; k < 2; k++) {
        const int m = k ? PS_RM : PS_LM, l = k ? PS_RO : PS_LO, hot = hears_ps(m) || hears_ps(l), mode = value(m), level = value(l);
        const f32 x = k ? 6.75f : -6.75f, x0 = x - 6.5f, x1 = x + 6.5f, d = knows(m) ? 1.0f : 0.45f, tx = x0 + 2.75f, gx = x0 + 9.25f, gy = 2.95f;
        const int cyc = C.t % 200, sent = k ? C.s.sent[5] : C.s.sent[4], real = C.s.sent_ok && mc_kind(mc_dev()) == MU_CTL_GC && (sent > 8 || (C.s.focus.actions >> (k ? MU_CTL_R : MU_CTL_L) & 1));
        const f32 p = cyc < 80 ? cyc / 80.0f : cyc < 130 ? 1.0f : most(0.0f, 1.0f - (cyc - 130) / 30.0f);
        int trav = (int) (p * 255 + 0.5f), click = cyc >= 86 && cyc < 130, v, dig, i;
        f32 sink, ty;
        char s[16];
        sends(mode, trav, click, level, &v, &dig);
        if (real) {   /* its own trigger, as it arrives */
            v = sent;
            dig = (int) (C.s.focus.actions >> (k ? MU_CTL_R : MU_CTL_L) & 1);
            trav = sent;
            click = dig;
        }
        sink = 1.25f * trav / 255.0f + (click ? 0.22f : 0.0f);
        ty = 3.5f - sink;
        mc_heading(k ? "R TRIGGER" : "L TRIGGER", x, 7.25f, 3.4f);
        mc_frame(x0, x1, base, 6.45f, t, hot ? MC_ORANGE : MC_RIM);
        if (t < 10 + k) {
            continue;
        }
        mc_edge(tx - 2.2f, tx + 2.2f, -0.85f, -0.4f, 0x80808F, 0.05f);
        for (i = 0; i < 6; i++) {
            const f32 a = -0.4f, b = ty - 1.6f;
            mc_line(tx + (i % 2 ? 0.5f : -0.5f), a + (b - a) * i / 6, tx + (i % 2 ? -0.5f : 0.5f), a + (b - a) * (i + 1) / 6, 0.05f, 0x9999A8, 1.0f, 17.6f);
        }
        mc_trigger(k, tx, ty, 2.2f, 1.84f, click ? MC_LIT : rgb);
        if (hot) {
            small_pad(gx, gy + 0.25f, 3.2f, 0.2f, 0.4f);
        } else {
            int q, e, ed;
#define X(px) (gx - 3.45f + (px) / 560.0f * 6.9f)
#define Y(py) (gy + 2.59f - (py) / 420.0f * 5.18f)
#define VX(v) (20 + (v) / 255.0f * 440)
#define VY(v) (400 - (v) / 255.0f * 380)
            mc_flat(X(280), Y(400), 262 / 560.0f * 3.45f, 0.012f, 0xFFFFFF, 0.22f * d, MC_Z);
            mc_flat(X(20), Y(210), 0.012f, 192 / 420.0f * 2.59f, 0xFFFFFF, 0.22f * d, MC_Z);
            mc_flat(X(469.5f), Y(209), 0.009f, 191 / 420.0f * 2.59f, 0xFFFFFF, 0.22f * d, MC_Z);
            for (q = 20; q < 540; q += 24) {
                mc_flat(X(q + 7), Y(VY(43)), 7 / 560.0f * 3.45f, 0.011f, MC_BLUE, 0.7f * d, MC_Z);
            }
            for (q = 3; q <= 255; q += 3) {
                int a, b, x_;
                sends(mode, q - 3, 0, level, &a, &x_);
                sends(mode, q, 0, level, &b, &x_);
                mc_line(X(VX(q - 3)), Y(VY(a)), X(VX(q)), Y(VY(b)), 0.055f, mc_dim(YELLOW, d), 1.0f, 17.68f);
            }
            sends(mode, 255, 0, level, &q, &ed);
            sends(mode, 255, 1, level, &e, &ed);
            mc_line(X(VX(255)), Y(VY(q)), X(476), Y(VY(e)), 0.055f, mc_dim(YELLOW, d), 1.0f, 17.68f);
            mc_line(X(476), Y(VY(e)), X(538), Y(VY(e)), 0.055f, mc_dim(YELLOW, d), 1.0f, 17.68f);
            if (!real) {
                mc_flat(X(click ? 507 : VX(trav)), Y(VY(v)), 0.13f, 0.13f, 0xFFFFFF, 1.0f, 17.75f);
            }
            mc_words("Press", gx - 3.2f, 0.22f, 3.0f, MC_GREY, 0.44f, MC_LEFT);
            mc_words("Click", gx + 1.62f, 0.22f, 1.7f, MC_GREY, 0.44f, MC_LEFT);
            mc_words("Light shield", gx - 3.0f, 2.02f, 4.0f, MC_BLUE, 0.4f, MC_LEFT);
#undef X
#undef Y
#undef VX
#undef VY
        }
        mc_small_heading("GAME", tx, -1.65f, 1.3f, 0.36f);
        snprintf(s, sizeof s, "LIGHT %d", v);
        mc_sign(s, gx - 1.2f, -1.65f, 2.0f, 0.46f, 1.0f, v == 0, 0);
        mc_sign("CLICK", gx + 2.1f, -1.65f, 1.2f, 0.46f, 1.0f, !dig, 0);
        if (t < 14) {
            continue;
        }
        mc_rule(x0, x1, base + 4 * h, 0.04f, MC_RIM);
        ps_entry(m, x0, x1, base + 3 * h, h, "Mode", 5.2f, 1.0f);
        ps_entry(l, x0, x1, base + h, h, mode == 7 ? "Times" : "Value", 5.2f, mode > 3 ? 1.0f : 0.5f);
    }
    if (t < 14) {
        return;
    }
    mc_flat(0.0f, -6.55f, 13.25f, 0.6f, 0x000000, 0.28f, MC_Z);
    mc_edge(-13.25f, 13.25f, -7.15f, -5.95f, hears_ps(PS_SHOWT) ? MC_ORANGE : MC_RIM, 0.05f);
    ps_entry(PS_SHOWT, -13.25f, 13.25f, -6.55f, 0.6f, "Read both triggers from the Phob", 4.0f, 1.0f);
}

/* More: what is left, as a list beside the controller. */
static void more_page(int t)
{
    static const u8 list[5] = { PS_RAW, PS_UNMAP, PS_VERSION, PS_SOFT, PS_HARD };
    McPad p;
    int i;
    mc_heading("YOUR PHOB", -6.9f, 7.25f, 3.0f);
    mc_heading("MORE", 6.9f, 7.25f, 2.2f);
    mc_frame(-13.3f, -0.4f, -7.2f, 6.45f, t, MC_RIM);
    mc_frame(0.4f, 13.3f, -7.2f, 6.45f, t, C.hear ? MC_ORANGE : MC_RIM);
    if (t < 10) {
        return;
    }
    memset(&p, 0, sizeof p);
    if (C.hear) {
        listen_pad(&p);
    }
    mc_live_pad(-6.85f, 2.2f, 5.2f, pad_rgb(), &p);
    if (C.hear) {
        listen_signs(-6.85f, -2.6f, 0.4f);
    } else {
        char s[72];
        means(mc_ps_of(C.row) >= 0 ? mc_ps_of(C.row) : PS_RAW, s);
        mc_paragraph(s, -12.9f, -2.2f, 12.0f, MC_GREY);
    }
    if (knows(PS_VERSION) && L.val[PS_VERSION] != 31) {
        mc_words("This page follows firmware 0.31: buttons may differ.", -12.9f, -6.4f, 12.0f, 0xFF9980, 0.46f, MC_LEFT);
    }
    if (t < 12) {
        return;
    }
    for (i = 0; i < 5; i++) {
        ps_entry(list[i], 0.4f, 13.3f, 6.45f - 1.05f - 2.1f * i, 1.05f, ps[list[i]].name, 4.4f, 1.0f);
    }
    mc_words("Raw sticks and buttons back keep", 0.8f, -4.75f, 12.2f, 0x8C8C94, 0.46f, MC_LEFT);
    mc_words("everything else as it is.", 0.8f, -5.6f, 12.2f, 0x8C8C94, 0.46f, MC_LEFT);
}

void mc_phob(int t)
{
    switch (C.phob) {
    case PH_STICK: stick_page(0, t); break;
    case PH_CSTICK: stick_page(1, t); break;
    case PH_TRIGGERS: triggers_page(t); break;
    case PH_MORE: more_page(t); break;
    default: main_page(t); break;
    }
}
