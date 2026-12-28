/* Options > Controllers > Phob: the calibration of a real PhobGCC, guided (github.com/PhobGCC/PhobGCC-SW, firmware 0.31). The
 * controller does it and saves it itself. While it calibrates, its other stick points at the notch it asks for; that and the
 * buttons are all the page has to go by, as any game would. SPDX-License-Identifier: GPL-2.0-or-later */
#include <math.h>
#include <string.h>
#include <mu_native.h>
#include "mu_controllers.h"
#include "mu_menu_kit.h"

int snprintf(char* dst, __SIZE_TYPE__ size, const char* format, ...);
float atan2f(float y, float x);

#define TALL (784.0f / 1204.0f)
#define GX (-5.15f)
#define GY 1.35f
#define GR 4.35f
#define YELLOW 0xFFCB4B
#define FAINT 0x4D4D57
#define EDGE 0xCCCCDB
enum { K_A = 1, K_B = 2, K_X = 4, K_Y = 8, K_Z = 16, K_START = 32, K_L = 64, K_R = 128 };
enum { WAKE, SAFE, START, RUN, SAVED, STOPPED };

static struct {
    int st, t, step, jump, held, turned, leave, hit, bad, ok, was, down;
    int unlock, then;   /* only the first two steps, for a setting: then the page listens on that row (-1: on none) */
    f32 a[2], c[2];   /* its sticks, 100 at the gate */
    const char* why;
} H;
MU_EXCLUSIONS(controllers_phob, MU_EXCLUDE(H))

/* The firmware's order: the middle and a notch in turn, a notch being its number's half; then the ones that get turned. */
static const u8 order[32] = { 0, 1, 8, 9, 16, 17, 24, 25, 4, 5, 12, 13, 20, 21, 28, 29, 2, 3, 6, 7, 10, 11, 14, 15, 18, 19, 22, 23, 26, 27, 30, 31 };
static const u8 turned[12] = { 2, 6, 10, 14, 1, 3, 5, 7, 9, 11, 13, 15 };

static f32 least(f32 a, f32 b) { return a < b ? a : b; }
static f32 size(const f32* v) { return sqrtf(v[0] * v[0] + v[1] * v[1]); }
static int whole(f32 v) { return (int) (v < 0 ? v - 0.5f : v + 0.5f); }

static void rim(f32 a, f32* to)   /* where the gate is that way, as the controller counts: 100 straight up */
{
    const f32 g = 0.4886921906f;
    to[0] = 100.0f * atan2f(sinf(g) * cosf(a), cosf(g)) / g;
    to[1] = 100.0f * atan2f(sinf(g) * sinf(a), cosf(g)) / g;
}

static int step_of(int notch)
{
    int i;
    for (i = 1; i < 32; i += 2) {
        if (order[i] >> 1 == notch) {
            return i;
        }
    }
    return 1;
}
static int turn_of(int notch)
{
    int i;
    for (i = 0; i < 12; i++) {
        if (turned[i] == notch) {
            return i;
        }
    }
    return -1;
}
static int notch_of(const f32* v) { return (whole(atan2f(v[1], v[0]) / (VM_PI / 8)) + 16) % 16; }

static int asks(void)
{
    return H.st == WAKE ? K_B : H.st == SAFE ? K_A | K_X | K_Y | K_START : H.st == START ? K_A | K_X | K_Y | (C.cal == 1 ? K_L : K_R) : 0;
}
static void tell(const char* s, int good)
{
    H.why = s;
    H.ok = good ? 0 : 999;
    H.bad = good ? 999 : 0;
}

static void read(void)   /* the buttons by their own names, whatever they are mapped to */
{
    static const char* const is[8] = { "A", "B", "X", "Y", "Z", "START", "L", "R" };
    int a, i;
    H.down = 0;
    for (a = 0; a <= MU_CTL_R; a++) {
        for (i = 0; i < 8 && (C.s.focus.actions >> a & 1); i++) {
            H.down |= (strcmp(C.d.name[a], is[i]) == 0) << i;
        }
    }
    for (i = 0; i < 2; i++) {
        H.a[i] = C.s.raw[i];
        H.c[i] = C.s.raw[2 + i];
    }
}

void mc_phob_start(int stick)
{
    memset(&H, 0, sizeof H);
    H.hit = 99;
    H.bad = H.ok = 999;
    H.why = "";
    C.cal = stick;
    read();
    H.was = H.down;
}

void mc_phob_unlock(int then)
{
    mc_phob_start(1);
    H.unlock = 1;
    H.then = then;
}

void mc_phob_running(int stick)   /* it was told to calibrate from a settings page */
{
    mc_phob_start(stick);
    H.st = RUN;
    tell("Your Phob is calibrating.", 1);
}

static void leave(void)
{
    if (H.unlock) {
        C.row = H.then >= 0 ? H.then : R_PS(PS_SAFE);
    } else {
        C.row = C.cal == 1 ? R_ACAL : R_CCAL;
        C.phob = C.cal == 1 ? PH_STICK : PH_CSTICK;
    }
    C.cal = 0;
    C.at = 20;
    C.cool = 14;
    if (H.st == SAVED) {
        mc_tell(0, "Your Phob is calibrated.", "After plugging it in, press B on it first.");
    }
}

void mc_phob_tick(void)
{
    const f32* shown = C.cal == 1 ? H.c : H.a;
    int now, hit, top;
    read();
    now = H.down;
    hit = now & ~H.was;
    top = H.a[0] > 120 && H.a[1] > 120 && H.c[0] > 120 && H.c[1] > 120;   /* it heard a command */
    H.t++;
    H.hit++;
    H.bad++;
    H.ok++;
    if (top) {   /* off takes 0.8 s of holding and on takes none, so the hold before the jump says which it was; a command given early runs on from the first */
        if (H.jump == 0) {
            H.turned = H.st == SAFE && H.held < 30;
            H.held = 0;
        }
        if (++H.jump == (H.st == SAFE ? 300 : 180)) {
            H.turned = 1;
        }
    } else {
        if (H.jump > 0) {
            if (H.turned) {
                H.st = SAFE;
                mc_ps_open(0);
                tell("Safe mode is on. Hold them once more.", 0);
            } else if (H.st == SAFE && H.jump <= 180) {
                H.st = START;
                tell("Safe mode is off.", 1);
            } else if (H.st <= START) {
                H.st = RUN;
                H.step = 0;
                tell("Your Phob is calibrating.", 1);
            }
            H.jump = 0;
            H.t = H.t < 20 ? H.t : 20;
            H.was = 0;
            hit = now;
        }
        if (H.st == WAKE && H.t > 16 && (H.was & K_B) && !(now & K_B) && H.leave < 30) {
            H.st = SAFE;
            tell("It is awake.", 1);
        } else if (H.st == SAFE || H.st == START) {
            const int all = asks();
            H.held = (now & all) == all ? H.held + 1 : H.held > 0 ? H.held - 1 : 0;
            if (H.st == SAFE && (hit & K_Z)) {
                H.st = START;
                H.ok = H.bad = 999;
            }
            if (H.st == START && H.held > 60) {
                H.st = SAFE;
                H.held = 0;
                tell("Nothing happened: safe mode is still on.", 0);
            }
            if (H.st == SAFE && H.held > 110) {
                H.held = 0;
                tell("No answer. Is this controller a Phob?", 0);
            }
        } else if (H.st == RUN) {   /* where it is, from the stick it points with; the buttons only say which way it went */
            const int mid = size(shown) < 40, n = notch_of(shown), was = H.step, go = (hit & (K_A | K_L | K_R)) != 0, skip = (hit & K_START) && !mid;
            if (go) {
                H.hit = 0;
            }
            if (H.step < 32) {
                if (skip && !(H.step % 2 && order[H.step] >> 1 == n)) {
                    const int k = turn_of(n);
                    H.step = 32 + (k > 0 ? k : 0);
                } else if (hit & K_Z) {
                    H.step -= H.step % 2 ? 3 : 2;
                    H.step = H.step > 0 ? H.step : 0;
                } else if (go) {
                    H.step++;
                }
                if (skip && n == 2 && was != 9) {
                    H.step = 32;
                } else if (H.step < 32 && !mid) {
                    H.step = step_of(n);
                }
            } else if (mid) {
                H.st = SAVED;
                H.t = 10;
            } else if (turn_of(n) >= 0) {
                H.step = 32 + turn_of(n);
            }
        } else if ((H.st == SAVED || H.st == STOPPED) && H.t > 30 && (hit & K_A)) {
            leave();
            return;
        }
        if (H.st == START || H.st == RUN) {
            mc_ps_open(1);
            if (H.unlock) {   /* that was all: on to the setting */
                const int then = H.then;
                C.cal = 0;
                C.at = 20;
                C.cool = 10;
                if (then >= 0 && mc_ps_of(then) != PS_SAFE) {
                    mc_ps_listen(then);
                } else {
                    mc_tell(0, "Safe mode is off.", "Your Phob takes its commands now.");
                }
                return;
            }
        }
        H.was = now;
    }
    H.leave = H.st < SAVED && H.jump == 0 && (now & K_B) && H.t > 20 ? H.leave + 1 : 0;
    if (H.leave > 75) {
        if (H.st == RUN) {
            H.st = STOPPED;
            H.t = H.leave = 0;
        } else {
            leave();
        }
    }
}

/* ---- drawing ---- */

static void gate(f32 x, f32 y, f32 r, f32 half, int rgb)   /* its eight sides, as the controller counts them */
{
    int i;
    for (i = 0; i < 8; i++) {
        f32 a[2], b[2];
        rim(i * VM_PI / 4, a);
        rim((i + 1) * VM_PI / 4, b);
        mc_line(x + a[0] * r / 100, y + a[1] * r / 100, x + b[0] * r / 100, y + b[1] * r / 100, half, rgb, 1.0f, 17.6f);
    }
}
static void axes(f32 x, f32 y, f32 r)
{
    mc_line(x - r, y, x + r, y, 0.02f, FAINT, 1.0f, 17.6f);
    mc_line(x, y - r, x, y + r, 0.02f, FAINT, 1.0f, 17.6f);
}

void mc_phob_gate(f32 x, f32 y, f32 r, f32 half, int rgb) { gate(x, y, r, half, rgb); }

static f32 angle(const f32* v)   /* degrees, or -1 near the middle */
{
    const f32 a = atan2f(v[1], v[0]) * 180.0f / VM_PI;
    return size(v) < 20.0f ? -1.0f : a < 0.0f ? a + 360.0f : a;
}
static void tenths(f32 v, char* to)
{
    const int q = (int) (v * 10.0f + 0.5f);
    snprintf(to, 12, "%d.%d", q / 10, q % 10);
}

/* The numbers, under the gate: what Melee gets (80 to the edge), the analog value itself (about 100 there) and the angle. */
typedef struct { const char* name; f32 v[2]; int rgb; } Row;
static void values(const Row* row, int rows, int first_time)
{
    static const f32 posts[3] = { -9.25f, -4.0f, 0.2f };
    const f32 h = 0.75f, top = -7.2f + 5 * h;
    int i;
#define VALUE_Y(i) (top - h * (i) - h / 2)
    mc_rule(GX - 8.15f, GX + 8.15f, top, 0.04f, MC_RIM);
    mc_words("In Melee", -9.0f, VALUE_Y(0) - 0.1f, 4.6f, MC_GREY, 0.36f, MC_LEFT);
    mc_words("Analog", -3.75f, VALUE_Y(0) - 0.1f, 4.6f, MC_GREY, 0.36f, MC_LEFT);
    mc_words("Angle", 0.45f, VALUE_Y(0) - 0.1f, 4.6f, MC_GREY, 0.36f, MC_LEFT);
    for (i = 0; i < 3; i++) {
        mc_post(posts[i], top - h * (rows + 1), top, 0.025f, 0x666670);
    }
    for (i = 0; i < rows; i++) {
        const f32 q = VALUE_Y(i + 1), n = size(row[i].v), k = n > 80.0f ? 80.0f / n : 1.0f, a = angle(row[i].v);
        char s[12];
        mc_rule(GX - 8.15f, GX + 8.15f, q + h / 2, 0.02f, 0x666670);
        mc_words(row[i].name, -13.05f, q, 3.7f, row[i].rgb, 0.42f, MC_LEFT);
        mc_four((int) (row[i].v[0] * k) / 80.0f, s);
        mc_words(s, -9.0f, q, 2.4f, row[i].rgb, 0.42f, MC_LEFT);
        mc_four((int) (row[i].v[1] * k) / 80.0f, s);
        mc_words(s, -6.45f, q, 2.4f, row[i].rgb, 0.42f, MC_LEFT);
        snprintf(s, sizeof s, "%d", whole(row[i].v[0]));
        mc_words(s, -3.75f, q, 1.8f, row[i].rgb, 0.42f, MC_LEFT);
        snprintf(s, sizeof s, "%d", whole(row[i].v[1]));
        mc_words(s, -1.6f, q, 1.8f, row[i].rgb, 0.42f, MC_LEFT);
        if (a < 0.0f) {
            strcpy(s, "-");
        } else {
            tenths(a, s);
        }
        mc_words(s, 0.45f, q, 2.4f, row[i].rgb, 0.42f, MC_LEFT);
    }
    if (first_time) {
        mc_words("This is still the calibration before this one.", -13.05f, VALUE_Y(rows + 1), 15.8f, MC_GREY, 0.42f, MC_LEFT);
        mc_words("Follow the notch shown, not these numbers.", -13.05f, VALUE_Y(rows + 2), 15.8f, MC_GREY, 0.42f, MC_LEFT);
    }
}

static void keys(const char* const (*l)[2], int n)
{
    const f32 h = n > 4 ? 0.8f : 1.2f;
    int i;
    for (i = 0; i < n; i++) {
        const f32 y = -7.2f + h * (n - i) - h / 2;
        mc_rule(3.6f, 13.3f, y + h / 2, 0.03f, MC_RIM);
        mc_sign(l[i][0], 4.75f, y, 0.95f, least(0.36f, h * 0.4f), 1.0f, 0, 0);
        mc_words(l[i][1], 5.95f, y, 7.2f, 0xD9D9D9, 0.5f, MC_LEFT);
    }
}
static void lines(const char* const* s, int n, f32 y)
{
    int i;
    for (i = 0; i < n; i++) {
        mc_words(s[i], 3.95f, y - 0.82f * i, 9.2f, MC_GREY, 0.5f, MC_LEFT);
    }
}
static void bar(f32 y, f32 k, f32 thin, f32 thick, int rgb)
{
    mc_flat(8.45f, y, 4.4f, thin, 0x4D4D4D, 1.0f, MC_Z);
    if (k > 0.0f) {
        vm_box(4.05f, y - thick, 4.05f + 8.8f * k, y + thick, MC_Z, rgb, 1.0f);
    }
}
static void light(McPad* p, int keys_)
{
    static const u8 act[8] = { MU_CTL_A, MU_CTL_B, MU_CTL_X, MU_CTL_Y, MU_CTL_Z, MU_CTL_START, MU_CTL_L, MU_CTL_R };
    int i;
    for (i = 0; i < 8; i++) {
        if (keys_ >> i & 1) {
            p->press[act[i]] = 1.0f;
            p->lit |= 1u << act[i];
        }
    }
}
static void own_sticks(McPad* p)
{
    int i;
    for (i = 0; i < 2; i++) {
        p->stick[i] = vm_clamp(H.a[i] / 100, -1, 1);
        p->c[i] = vm_clamp(H.c[i] / 100, -1, 1);
    }
}

static void before(void)   /* waking it, safe mode, the start: both sticks as they come in, the corner they jump to, and the steps */
{
    static const char* const stage[7] = { "1.  Wake it", "2.  Safe mode off", "3.  Start calibrating", "4.  Measure, 32 presses", "5.  Turn the notches", "6.  Saved in the Phob", "3.  Change its settings" };
    static const char* const heard[3] = { "Both sticks jumped to the", "corner: the Phob heard you.", "Let go of the buttons." };
    static const char* const wake[2] = { "A Phob keeps its sticks still", "until B is pressed." };
    static const char* const safe[3] = { "Hold all four until both sticks", "jump to the corner, then let go.", "Off already? Press Z." };
    static const char* const start[2][3] = { { "Hold all four, L all the way", "down, until both sticks jump", "to the corner, then let go." },
                                             { "Hold all four, R all the way", "down, until both sticks jump", "to the corner, then let go." } };
    static const char* const name[8] = { "A", "B", "X", "Y", "Z", "START", "L", "R" };
    const int jumped = H.jump > 0, need = asks(), at = H.st, green = 0x4DE659;
    McPad p;
    int i, n = 0, j = 0;
    char s[48];
    for (i = 0; i < 2; i++) {
        const f32 x = i ? -1.0f : -9.3f, y = 3.05f, r = 2.55f, *v = i ? H.c : H.a;
        gate(x, y, r, 0.05f, EDGE);
        if ((at != WAKE && C.t % 40 < 26) || jumped) {
            mc_line(x, y, x + r, y + r, 0.04f, jumped ? green : MC_ORANGE, 1.0f, 17.6f);
            mc_dot(x + r, y + r, 0.34f, jumped ? 0x50E65A : MC_ORANGE, 0.25f, 17.74f);
        }
        mc_stick_cap(i, x + v[0] / 127 * r, y + v[1] / 127 * r, 0.62f, i ? 0xFFD140 : mc_port_rgb[C.port], 1.0f);
        mc_small_heading(i ? "C STICK" : "LEFT STICK", x, -0.1f, 1.9f, 0.34f);
    }
    for (i = 0; i < (H.unlock ? 3 : 6); i++) {
        const f32 h = 0.98f, y = -7.2f + h * (6 - i) - h / 2, v = i == at ? 1.0f : i < at ? 0.55f : 0.4f;
        mc_rule(GX - 8.15f, GX + 8.15f, y + h / 2, 0.035f, MC_RIM);
        if (i == at) {
            mc_cursor(-13.25f, 2.95f, y - h / 2 + 0.04f, y + h / 2 - 0.04f);
        }
        mc_words(stage[H.unlock && i == 2 ? 6 : i], -12.9f, y, 10.5f, mc_rgb(0.9f * v, 0.9f * v, 0.9f * v), 0.52f, MC_LEFT);
        mc_sign(i < at ? "DONE" : i > at ? "LATER" : jumped ? "HEARD" : "NOW", 1.0f, y, 1.5f, 0.33f, 1.0f, i > at, 0);
    }
    memset(&p, 0, sizeof p);
    own_sticks(&p);
    light(&p, H.down | (!jumped && C.t % 80 < 60 ? need : 0));
    mc_live_pad(8.45f, 3.15f, 4.45f, mc_port_rgb[C.port], &p);
    for (i = 0; i < 8; i++) {
        n += need >> i & 1;
    }
    for (i = 0; i < 8; i++) {
        static const u8 in[8] = { 0, 2, 3, 5, 6, 7, 1, 4 };   /* A X Y START, A X Y L */
        const int k = in[i];
        if (need >> k & 1) {
            mc_sign(name[k], 8.45f + (j++ - (n - 1) * 0.5f) * 2.3f, -0.75f, 1.02f, 0.52f, 1.0f, !((H.down >> k & 1) || jumped), 0);
        }
    }
    if (at != WAKE) {
        bar(-1.75f, jumped ? 1.0f : least(1.0f, H.held / (at == SAFE ? 48.0f : 6.0f)), 0.06f, 0.13f, jumped ? green : 0xFFCC4D);
    }
    if (jumped) {
        lines(heard, 3, -2.75f);
    } else if (at == WAKE) {
        lines(wake, 2, -2.75f);
    } else {
        lines(at == SAFE ? safe : start[C.cal - 1], 3, -2.75f);
    }
    mc_rule(3.6f, 13.3f, -6.24f, 0.03f, MC_RIM);
    mc_sign("B", 4.75f, -6.72f, 0.95f, 0.36f, 1.0f, 0, 0);
    mc_words("Hold: Leave", 5.95f, -6.72f, 7.2f, 0xD9D9D9, 0.5f, MC_LEFT);
    snprintf(s, sizeof s, "Hold A, X, Y and %s.", at == SAFE ? "START" : C.cal == 1 ? "L" : "R");
    mc_two(jumped ? H.turned ? "It was off: that turned safe mode on." : "It heard you. Let go now!" : H.bad < 170 || H.ok < 90 ? H.why : at == WAKE ? "Tap B on your Phob." : s,
           jumped ? H.turned ? "Let go, wait, then hold them once more." : "Held longer, it counts as a new press." :
           at == WAKE ? H.unlock ? "Step 1 of 3: this starts its sticks." : "Step 1 of 6: this starts its sticks." :
           at == SAFE ? H.unlock ? "Step 2 of 3: it takes no commands before this." : "Step 2 of 6: it takes no commands before this." : "Step 3 of 6: this starts the calibration.");
}

static void spot(int notch, f32 r, f32* to)
{
    rim(notch * VM_PI / 8, to);
    to[0] = GX + to[0] * r / 100;
    to[1] = GY + to[1] * r / 100;
}

static void during(void)   /* its other stick says where to go */
{
    static const char* const way[16] = { "right", "", "up and right", "", "up", "", "up and left", "", "left", "", "down and left", "", "down", "", "down and right", "" };
    static const char* const lamp[3] = { "1 MEASURE", "2 TURN", "3 SAVED" };
    static const char* const ended[2][3] = { { "Calibrating turned its auto", "start off: after plugging it", "in, press B on it first." },
                                             { "Unplug it to stop: nothing is", "saved, the old one stays.", "Or finish: press A to the end." } };
    static const char* const over[2][1][2] = { { { "A", "Done" } }, { { "A", "Leave this page" } } };
    static const char* const turning[5][2] = { { "X", "Turn it right" }, { "Y", "Turn it left" }, { "B", "As measured" }, { "A", "Next notch" }, { "Z", "The one before" } };
    static const char* const taking[3][2] = { { "A", "Take this. L and R too" }, { "Z", "Go back one" }, { "B", "Hold: Leave" } };
    const int run = H.st == RUN, meas = run && H.step < 32, adj = run && !meas;
    const f32 *shown = C.cal == 1 ? H.c : H.a, *live = C.cal == 1 ? H.a : H.c;
    const int mid = size(shown) < 40, n = notch_of(shown), blink = C.t % 40 < 26, at = H.st == SAVED ? 2 : adj ? 1 : run ? 0 : -1;
    const char* go = C.cal == 1 ? "stick" : "C-stick";
    f32 q[2], e[2];
    McPad p;
    char s[72];
    int i;
    gate(GX, GY, GR, 0.07f, EDGE);
    gate(GX, GY, GR * 1.07f, 0.04f, 0x6B6B7A);
    axes(GX, GY, GR);
    for (i = 0; i < 3; i++) {
        mc_sign(lamp[i], -11.3f, 5.65f - 0.98f * i, 2.5f, 0.42f, i < at ? 0.55f : 1.0f, i > at, 0);
    }
    for (i = 0; i < 16; i++) {
        const int done = !meas || step_of(i) < H.step;
        if (run && !mid && n == i) {
            continue;
        }
        spot(i, GR, q);
        mc_dot(q[0], q[1], i % 2 ? 0.17f : 0.24f, done ? YELLOW : 0x787882, done ? 1.0f : 0.2f, 17.72f);
    }
    if (run && mid && blink) {
        mc_dot(GX, GY, 0.62f, 0xFFFFFF, 0.2f, 17.8f);
    } else if (run && !mid) {
        q[0] = GX + shown[0] * GR / 100;
        q[1] = GY + shown[1] * GR / 100;
        mc_line(GX, GY, q[0], q[1], adj ? 0.04f : 0.09f, adj ? 0x9999A8 : MC_LIT, 1.0f, 17.68f);
        mc_dot(q[0], q[1], 0.36f, 0xFFFFFF, blink ? 0.5f : 0.1f, 17.74f);
        mc_dot(q[0], q[1], 0.2f, YELLOW, 1.0f, 17.75f);
    }
    if (!meas) {
        q[0] = GX + live[0] * GR / 100;
        q[1] = GY + live[1] * GR / 100;
        mc_stick_cap(C.cal == 2, q[0], q[1], 1.05f, C.cal == 2 ? 0xFFD140 : mc_port_rgb[C.port], 0.8f);
        mc_flat(q[0], q[1], 0.09f, 0.09f, 0xFFFFFF, 1.0f, 17.78f);
    }
    memset(&p, 0, sizeof p);
    if (meas) {
        if (!mid) {
            f32* to = C.cal == 1 ? p.stick : p.c;
            to[0] = vm_clamp(shown[0] / 100, -1, 1);
            to[1] = vm_clamp(shown[1] / 100, -1, 1);
        }
        *(C.cal == 1 ? &p.stick_lit : &p.c_lit) = 1;
        if (C.t % 80 > 46 && C.t % 80 < 62) {
            light(&p, K_A);
        }
    } else {
        own_sticks(&p);
    }
    light(&p, H.down);
    mc_live_pad(8.45f, 3.15f, 4.45f, mc_port_rgb[C.port], &p);
    if (run) {
        snprintf(s, sizeof s, "STEP %d / 44", H.step + 1);
        mc_sign(s, 8.45f, -0.5f, 3.4f, 0.44f, 1.0f, 0, 0);
        bar(-1.2f, H.step / 44.0f, 0.05f, 0.1f, 0xFFCC4D);
    }
    if (adj) {
        Row r[3] = { { "Stick now", { 0, 0 }, MC_WHITE }, { "Measured", { 0, 0 }, MC_GREY }, { "Exact", { 0, 0 }, MC_BLUE } };
        f32 off = 99.0f;
        rim(n * VM_PI / 8, r[2].v);
        for (i = 0; i < 2; i++) {
            r[0].v[i] = live[i];
            r[1].v[i] = shown[i];
        }
        spot(n, GR * 0.86f, q);
        spot(n, GR * 1.16f, e);
        mc_line(q[0], q[1], e[0], e[1], 0.06f, MC_BLUE, 1.0f, 17.69f);
        if (size(live) >= 70.0f) {   /* it tells its notch only through the stick held in it */
            off = angle(live) - angle(r[2].v);
            off += off < -180.0f ? 360.0f : off > 180.0f ? -360.0f : 0.0f;
        }
        if (off > -25.0f && off < 25.0f) {
            const f32 by = off < 0 ? -off : off;
            tenths(by, s + 40);
            snprintf(s, 40, "To exact: hold %s, %s deg", off > 0 ? "X" : "Y", s + 40);
            mc_words(by < 0.5f ? "Exact." : s, 3.95f, -2.15f, 9.2f, by < 0.5f ? 0x66F273 : MC_BLUE, 0.5f, MC_LEFT);
        } else {
            mc_words("Hold the stick in this notch.", 3.95f, -2.15f, 9.2f, MC_GREY, 0.5f, MC_LEFT);
        }
        values(r, 3, 0);
        keys(turning, 5);
    } else {
        Row r = { "Stick now", { 0, 0 }, MC_WHITE };
        r.v[0] = live[0];
        r.v[1] = live[1];
        values(&r, 1, meas);
        if (run) {
            keys(taking, 3);
        } else {
            lines(ended[H.st == STOPPED], 3, -1.2f);
            keys(over[H.st == STOPPED], 1);
        }
    }
    if (H.hit < 24 && run) {
        mc_sign("TAKEN", 1.0f, 5.65f, 1.6f, 0.42f, 1.0f, 0, 0);
    }
    if (H.ok < 80 && H.step == 0 && run) {
        strcpy(s, H.why);
    } else if (H.st == SAVED) {
        snprintf(s, sizeof s, "Saved in your Phob. Try it: move the %s.", go);
    } else if (H.st == STOPPED) {
        strcpy(s, "Your Phob is still calibrating.");
    } else if (adj) {
        strcpy(s, "Hold this notch, turn it with X and Y.");
    } else if (mid) {
        snprintf(s, sizeof s, "Let go of the %s, then press A.", go);
    } else if (n % 2) {
        snprintf(s, sizeof s, "Push between %s and %s, press A.", way[(n + 15) % 16], way[(n + 1) % 16]);
    } else {
        snprintf(s, sizeof s, "Push the %s %s, then press A.", go, way[n]);
    }
    mc_two(s, H.st == SAVED ? "A: Done" : H.st == STOPPED ? "A: Leave this page" : adj ? "Go on to the last one: only then it saves." :
              !mid && n % 2 ? "No notch cut there? Let go, press A." : "It takes any press. A wrong one? Z goes back.");
}

void mc_phob_page(void)
{
    static const char* const head[6] = { "WAKE", "SAFE MODE", "START", "MEASURE", "DONE", "STOP" };
    mc_heading("YOUR PHOB", GX, 7.25f, 3.0f);
    mc_heading(H.st == RUN && H.step >= 32 ? "NOTCHES" : head[H.st], 8.45f, 7.25f, 3.2f);
    mc_frame(-13.3f, 3.0f, -7.2f, 6.45f, 20, MC_RIM);
    mc_frame(3.6f, 13.3f, -7.2f, 6.45f, 20, MC_RIM);
    if (H.st <= START) {
        before();
    } else {
        during();
    }
    if (H.leave > 15) {
        mc_wait((75 - H.leave) / 60.0f);
    }
}
