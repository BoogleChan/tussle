/* The online settings' pictures of a match: each shows its setting as it is now, drawn 640 by 480 wherever it stands, and Delay's
 * Try it, the same over the whole screen (docs/online-settings-mockup-2026-12-24.md). SPDX-License-Identifier: GPL-2.0-or-later */
#include <math.h>
#include <string.h>
#include <mu_native.h>
#include "mu_menu_kit.h"
#include "mu_online_settings.h"

int snprintf(char* dst, __SIZE_TYPE__ size, const char* format, ...);

enum { WHITE = 0xFFFFFF, FLOOR = 0x8C9EFF, UNDER = 0x131740, NET = 0x334299, BACK = 0x040513, CARD = 0x08091C, GOLD_ = 0xFFD159, GREEN = 0x73FFB8, OTHER = 0x99ADFF };
#define FRAME_MS 16.683f

/* Where the picture is: its left and top edge, a pixel of it in the scene, and the part of it that shows. */
static struct { f32 x0, y1, k, z, cut; } A;
MU_EXCLUSIONS(online_photos, MU_EXCLUDE(A))
#define PX(v) (A.x0 + (v) * A.k)
#define PY(v) (A.y1 - (v) * A.k)

static void at(f32 x, f32 y, f32 hw, f32 cut, f32 z)
{
    A.k = hw / 320.0f;
    A.x0 = x - hw;
    A.y1 = y + hw * 0.75f;
    A.z = z;
    A.cut = cut;
}
static void box(f32 x0, f32 y0, f32 x1, f32 y1, int rgb, f32 a)
{
    const f32 up = 240.0f - 240.0f * A.cut, down = 480.0f - up;
    y0 = y0 < up ? up : y0;
    y1 = y1 > down ? down : y1;
    x0 = x0 < 0.0f ? 0.0f : x0;
    x1 = x1 > 640.0f ? 640.0f : x1;
    if (x1 > x0 && y1 > y0 && a > 0.002f) {
        vm_box(PX(x0), PY(y1), PX(x1), PY(y0), A.z, rgb, a);
    }
}
enum { LEFT, MID, RIGHT };
static void text(const char* s, f32 x, f32 y, f32 k, int rgb, int how, f32 most)   /* k: 1 is the font's own 32 pixels high */
{
    const f32 size = k * A.k / 0.0521f, w = mk_line_width(s) * 0.0521f * size;
    most = most > 0.0f ? most * A.k : 1000.0f;
    mk_flat(MK_LETTERS, 0.0f);
    mk_color(rgb >> 16 & 255, rgb >> 8 & 255, rgb & 255);
    mk_text(s, PX(x) - (how == RIGHT ? (w < most ? w : most) : 0.0f), PY(y), A.z, most, size, how == MID);
}

static int camera(void)
{
    const f32 ex = vm_edge_x(A.z), ey = vm_edge_y(A.z), up = 240.0f - 240.0f * A.cut;
    f32 whole[4], seen[4];
    int i;
    whole[0] = 320.0f + 320.0f * A.x0 / ex;
    whole[1] = 240.0f - 240.0f * A.y1 / ey;
    whole[2] = 320.0f + 320.0f * PX(640.0f) / ex;
    whole[3] = 240.0f - 240.0f * PY(480.0f) / ey;
    memcpy(seen, whole, sizeof seen);
    seen[1] = 240.0f - 240.0f * PY(up) / ey;
    seen[3] = 240.0f - 240.0f * PY(480.0f - up) / ey;
    for (i = 0; i < 4; i++) {
        const f32 end = i & 1 ? 480.0f : 640.0f;
        seen[i] = seen[i] < 0.0f ? 0.0f : seen[i] > end ? end : seen[i];
    }
    return os_stage_begin(whole, seen);
}

static f32 waiting(int who)
{
    const f32 n = os_length(who, OF_WAIT);
    return n > 0.0f ? fmodf((f32) O.t * 0.999f, n) : 0.0f;
}

static void floor_and_net(f32 y)
{
    int i;
    for (i = 0; i < 640; i += 64) {
        box((f32) i, 0, i + 2.0f, 480, NET, 0.3f);
    }
    for (i = 40; i < 480; i += 64) {
        box(0, (f32) i, 640, i + 2.0f, NET, 0.3f);
    }
    box(40, y, 600, 480, UNDER, 1.0f);
    box(40, y - 3, 600, y + 3, FLOOR, 1.0f);
}

static void two(int skin, f32 px, f32 y, f32 dx, f32 dy, f32 k)   /* on a stage; the rest: that picture's place in this one */
{
    const int fox = skin ? OF_SKIN : OF_FOX;
    os_stand(OF_MARTH, OF_WAIT, waiting(OF_MARTH), dx + 190 * k, dy + y * k, px * k, 1);
    os_stand(fox, OF_WAIT, waiting(fox), dx + 450 * k, dy + y * k, px * k, -1);
}

static void sooner(int on, const char* who)   /* you jab, and the other player's screen shows it: a moment later, or longer. Slowed down */
{
    static const f32 side[2] = { 0.0f, 326.0f }, stands[2] = { 140.0f, 466.0f };
    const int c = O.t % 190;
    int i;
    for (i = 0; i < 2; i++) {
        box(side[i], 0, side[i] + 314, 480, 0x0D1133, 1.0f);
        box(side[i], 354, side[i] + 314, 480, UNDER, 1.0f);
        box(side[i], 350, side[i] + 314, 354, FLOOR, 1.0f);
    }
    box(314, 0, 326, 480, 0x6B7394, 1.0f);
    if (camera()) {
        for (i = 0; i < 2; i++) {
            const f32 u = (c - (i == 0 ? 40 : on ? 50 : 72)) * 0.45f;
            const int hit = u >= 0.0f && u < os_length(OF_FOX, OF_JAB) - 1.0f;
            os_stand(OF_FOX, hit ? OF_JAB : OF_WAIT, hit ? u : 0.0f, stands[i], 352, 12.5f, 1);
        }
        os_stage_end();
    }
    text("You", 157, 66, 1.25f, WHITE, MID, 0);
    text(who, 483, 66, 1.25f, WHITE, MID, 0);
}

static void ping(int on)
{
    static const u8 is[8] = { 48, 49, 48, 51, 50, 48, 47, 49 };
    char s[24];
    floor_and_net(345);
    if (camera()) {
        two(0, 11, 345, 0, 0, 1);
        os_stage_end();
    }
    if (on) {
        snprintf(s, sizeof s, "PLUM %d ms", is[O.t / 40 % 8]);
        text(s, 26, 62, 1.15f, OTHER, LEFT, 0);
    }
}

static void skins(int all)
{
    floor_and_net(318);
    if (camera()) {
        two(all, 12, 318, 0, 0, 1);
        os_stage_end();
    }
    text("You", 190, 345, 0.85f, 0xFF8C8C, MID, 0);
    text("PLUM", 450, 345, 0.85f, OTHER, MID, 0);
}

static void chat(int v)
{
    static const char* const name[2] = { "Unranked", "Direct" };
    int i;
    for (i = 0; i < 2; i++) {
        const f32 y = 30.0f + i * 212;
        const int ok = v == 0 || (v == 1 && i == 1), t = (O.t + i * 70) % 260;
        const f32 x = ok && t < 9 ? vm_mix(640, 250, vm_slide(t)) : 250.0f;
        box(10, y, 630, y + 204, 0x141A3D, 1.0f);
        box(10, y, 630, y + 3, 0x5966BF, 1.0f);
        text(name[i], 26, y + 102, 1.1f, ok ? WHITE : 0x80808C, LEFT, 0);
        if (!ok) {
            box(420, y + 100, 460, y + 106, 0x80808C, 1.0f);
        } else if (t < 200) {
            box(x, y + 52, x + 372, y + 152, 0xEDF2FF, 1.0f);
            box(x, y + 52, x + 12, y + 152, 0x5C73FF, 1.0f);
            if (x < 270.0f) {
                text("Good game", x + 40, y + 102, 1.3f, 0x141433, LEFT, 330);
            }
        }
    }
}

static void television(f32 x, f32 y, f32 w, int lit)
{
    const f32 h = w * 0.75f, k = w / 640.0f;
    box(x - 8, y - 8, x + w + 8, y + h + 8, 0x99A3A8, 1.0f);
    box(x - 4, y - 4, x + w + 4, y + h + 4, 0x1A1C21, 1.0f);
    box(x, y, x + w, y + h, lit ? BACK : 0x08080A, 1.0f);
    if (lit) {
        box(x + 40 * k, y + 345 * k, x + 600 * k, y + h, UNDER, 1.0f);
        box(x + 40 * k, y + 341 * k, x + 600 * k, y + 348 * k, FLOOR, 1.0f);
    }
    box(x + w * 0.3f, y + h + 8, x + w * 0.7f, y + h + 18, 0x737A80, 1.0f);
}

static void spectator(int on)
{
    static const s16 way[3] = { 93, 196, 297 }, small[3] = { 54, 156, 258 };
    const int rgb = on ? 0xFFCC4D : 0x4D4F66;
    int i;
    box(286, 196, 420, 201, rgb, 1.0f);
    for (i = 0; i < 3; i++) {
        box(420, way[i], 468, way[i] + 5.0f, rgb, 1.0f);
    }
    box(418, 93, 423, 302, rgb, 1.0f);
    for (i = 0; i < 3 && on; i++) {
        const f32 f = (O.t + i * 40) % 120 / 120.0f;
        box(284 + 176 * f, 190, 296 + 176 * f, 207, 0xFFFFD9, f < 0.72f ? 1.0f : 0.0f);
    }
    television(34, 112, 240, 1);
    for (i = 0; i < 3; i++) {
        television(474, small[i], 104, on);
    }
    if (camera()) {
        two(0, 11, 345, 34, 112, 240 / 640.0f);
        for (i = 0; i < 3 && on; i++) {
            two(0, 11, 345, 474, small[i], 104 / 640.0f);
        }
        os_stage_end();
    }
}

static void yougame(void)
{
    const int in = O.s.yougame == MU_YOUGAME_IN;
    box(60, 150, 580, 270, 0xB8BDFF, 1.0f);
    text(in ? O.s.name : "Not signed in", 320, 210, in ? 2.2f : 1.5f, 0x1A1A4D, MID, 500);
    text("YouGame", 320, 90, 1.3f, WHITE, MID, 0);
    text(in ? O.s.code : "Sign in to make lobbies", 320, 330, in ? 1.5f : 1.1f, 0xCCD1F2, MID, 600);
    if (!in) {
        text("and join your friends.", 320, 376, 1.1f, 0xCCD1F2, MID, 600);
    }
}

void os_photo(int row, f32 x, f32 y, f32 hw, f32 cut)
{
    const int v = O.v[row];
    at(x, y, hw, cut, 18.1f);
    box(0, 0, 640, 480, row == MU_ONLINE_CHAT || row == MU_ONLINE_SPECTATORS || row == OR_YOUGAME ? CARD : BACK, 1.0f);
    switch (row) {
    case MU_ONLINE_SUGGEST: sooner(v, "Slippi"); break;
    case MU_ONLINE_EARLY: sooner(v, "PLUM"); break;
    case MU_ONLINE_CHAT: chat(v); break;
    case MU_ONLINE_SPECTATORS: spectator(v); break;
    case MU_ONLINE_PING: ping(v); break;
    case MU_ONLINE_SKINS: skins(v); break;
    case OR_YOUGAME: yougame(); break;
    }
}

/* ---- Y on Delay: the whole screen. What you press, with your own delays (real), and a connection you choose (made up, and marked so) ---- */

static void frames(char* to, int size, int n) { snprintf(to, (__SIZE_TYPE__) size, "%d frame%s", n, n == 1 ? "" : "s"); }

void os_try_it(void)
{
    static const char* const name[2] = { "Online delay", "Offline delay" };
    static const f32 stands[2] = { 175, 465 };
    const int delay[2] = { os_used(), O.v[MU_ONLINE_OFFLINE] }, n = os_used();
    const f32 way = O.ping * 0.5f / FRAME_MS, c = O.t % 150 / 12.0f, knob = 230 + 350 * O.ping / 300.0f;
    const int need = (int) (way + 0.999f), late = need > n ? need - n : 0;   /* the first frame it is there for */
    char s[64], f[24];
    int i;
#define SX(i) (60.0f + (i) * 52.0f)
    vm_box(-20.0f, -14.0f, 20.0f, 14.0f, 17.0f, 0x03040D, 1.0f);
    at(0.0f, 0.0f, 13.6f, 1.0f, 17.2f);
    for (i = 0; i < 2; i++) {
        box(stands[i] - 140, 256, stands[i] + 140, 268, 0x1A1F52, 1.0f);
        box(stands[i] - 140, 252, stands[i] + 140, 256, FLOOR, 1.0f);
    }
    if (camera()) {
        for (i = 0; i < 2; i++) {
            const f32 u = (f32) (O.pressed - delay[i]);
            const int hit = u >= 0.0f && u < os_length(OF_FOX, OF_JAB) - 1.0f;
            os_stand(OF_FOX, hit ? OF_JAB : OF_WAIT, hit ? u : waiting(OF_FOX), stands[i], 252, 9.2f, 1);
        }
        os_stage_end();
    }
    for (i = 0; i < 2; i++) {
        text(name[i], stands[i], 52, 0.8f, WHITE, MID, 0);
        frames(f, sizeof f, delay[i]);
        snprintf(s, sizeof s, "%s, %d ms", f, (int) (delay[i] * FRAME_MS + 0.5f));
        text(delay[i] ? s : "None", stands[i], 80, 0.62f, GOLD_, MID, 0);
    }
    text("REAL: press A and watch both", 320, 24, 0.5f, GREEN, MID, 0);
    box(30, 290, 610, 292, 0x666B8C, 1.0f);
    text("SIMULATED: another player's press, at a ping you choose", 320, 312, 0.5f, 0xFF9980, MID, 0);
    snprintf(s, sizeof s, "Ping %d ms", O.ping);
    text(s, 60, 344, 0.72f, WHITE, LEFT, 0);
    box(230, 342, 580, 348, 0x404566, 1.0f);
    box(230, 342, knob, 348, 0xFFCC4D, 1.0f);
    box(knob - 6, 333, knob + 6, 357, 0xFFE68C, 1.0f);
    for (i = 0; i <= 10; i++) {
        box(SX(i), 378, SX(i) + 2, 418, 0x4D5480, 1.0f);
    }
    box(SX(0), 397, SX(10), 399, 0x4D5480, 1.0f);
    box(SX(0), 390, SX(c < way ? (c < 10 ? c : 10) : way < 10 ? way : 10), 406, 0x5C80FF, 1.0f);
    if (late) {
        box(SX(n), 383, SX(n + late < 10 ? n + late : 10), 413, 0xFF6659, 0.75f);
    }
    box(SX(n) - 4, 372, SX(n) + 6, 424, GOLD_, 1.0f);
    frames(f, sizeof f, late);
    snprintf(s, sizeof s, "%s late: rollback", f);
    text(late ? s : "In time: no rollback", 60, 442, 0.6f, late ? 0xFF998C : GREEN, LEFT, 0);
    if (O.v[MU_ONLINE_AUTO]) {
        snprintf(s, sizeof s, "Auto: %d   On Slippi: %d", os_auto(), O.v[MU_ONLINE_DELAY]);
        text(s, 580, 442, 0.55f, GREEN, RIGHT, 0);
    }
    os_mc("A: Press   Left, Right: Ping   Hold B: Leave", -13.0f, -9.9f, 26.0f, MC_GOLD, 0.5f, MC_MID, 17.5f);
    if (O.leave > 0) {
        mc_flat(0.0f, -10.6f, 13.0f * O.leave / 60.0f, 0.08f, 0xFFCC4D, 1.0f, 17.6f);
    }
}
