/* Options > Controllers' pictures (mu_controllers.h): the controllers, drawn as Melee's is on its Rumble page (MenMainCtlVi), even
 * lines and a body one can see through, from their outlines, the first time each is shown. A shape clears what is behind it, so
 * nothing shows twice: in a picture as it is made, and in the moving controller by depth, its nearest part drawn first. The
 * letters on them are the disc's. SPDX-License-Identifier: GPL-2.0-or-later */
#include <math.h>
#include <string.h>
#include <dolphin/gx.h>
#include <dolphin/os.h>
#include <sysdolphin/baselib/cobj.h>
#include <sysdolphin/baselib/state.h>
#include <sysdolphin/baselib/tobj.h>
#include <mu_native.h>
#include <mu_work.h>
#include "mu_controllers.h"
#include "mu_menu_kit.h"

float floorf(float);
float ceilf(float);

#define EYE 51.0f
enum { AW = 1204, AH = 784, MOST = 512, POOL = 5 * 1024 * 1024, POINTS = 720, SUBS = 12 };
enum { TINTED = GX_TF_I8, INKED = GX_TF_IA8 };   /* INKED: its lines in a colour of their own */

enum {
    PIC_DEV, PIC_CONSOLE = PIC_DEV + MU_CTL_KINDS, PIC_MENU, PIC_CLIP = PIC_MENU + 6, PIC_CAP = PIC_CLIP + 5, PIC_THUMB = PIC_CAP + CAPS,
    PIC_BOX = PIC_THUMB + 2, PIC_KEY, PIC_DISC = PIC_KEY + 4, PIC_RING, PIC_TRIG,
    PIC_HANDLES = PIC_TRIG + 2, PIC_BODY, PIC_CROSS, PIC_PARTS   /* each part unlit, then lit */
};
enum { PART_L, PART_R, PART_Z, PART_STICK, PART_CBASE, PART_CTOP, PART_START, PART_A, PART_B, PART_Y, PART_X, PART_UP, PART_SIDE, PARTS };
enum { MADE = PIC_PARTS + 2 * PARTS };

typedef struct { u8* px; u16 w, h; u8 format, levels; } Pic;

static struct {
    _Alignas(32) u8 pool[POOL];
    int used;
    Pic pic[MADE];
    u8 a[MOST * MOST], ink[MOST * MOST], cov[MOST * MOST];   /* the one being made */
    int w, h, bx0, by0, bx1, by1;
    f32 kx, ky, ox, oy;
    f32 p[POINTS][2];
    int n, sub[SUBS + 1], subs;
    _Alignas(32) u8 glow[32 * 32 / 2];
    _Alignas(32) u8 next[S_COUNT][128 * 104 / 2];
    HSD_ImageDesc nexts[S_COUNT];
    int nexts_ready, glow_ready, warm, full;
}* d_at;   /* outside the library: mu_work.h */
#define D (*d_at)

MU_EXCLUSIONS(controllers_draw, MU_EXCLUDE(d_at))
MU_WORK(controllers_draw, d_at)

/* ---- outlines ---- */

static f32 least(f32 a, f32 b) { return a < b ? a : b; }
static f32 most(f32 a, f32 b) { return a > b ? a : b; }

static void none(void) { D.n = D.subs = 0; }
static void begin(void)
{
    if (D.subs < SUBS) {
        D.sub[D.subs++] = D.n;
        D.sub[D.subs] = D.n;
    }
}
static void to(f32 x, f32 y)
{
    if (D.n < POINTS) {
        D.p[D.n][0] = x;
        D.p[D.n][1] = y;
        D.sub[D.subs] = ++D.n;
    }
}
static void curve(f32 x1, f32 y1, f32 x2, f32 y2, f32 x3, f32 y3)
{
    const f32 x0 = D.p[D.n - 1][0], y0 = D.p[D.n - 1][1];
    int i;
    for (i = 1; i <= 14; i++) {
        const f32 t = i / 14.0f, u = 1.0f - t;
        const f32 a = u * u * u, b = 3 * u * u * t, c = 3 * u * t * t, d = t * t * t;
        to(a * x0 + b * x1 + c * x2 + d * x3, a * y0 + b * y1 + c * y2 + d * y3);
    }
}

static f32 number(const char** s)
{
    f32 v = 0.0f, k = 1.0f;
    int neg = 0;
    while (**s == ' ' || **s == ',') {
        ++*s;
    }
    if (**s == '-') {
        neg = 1;
        ++*s;
    }
    for (; **s >= '0' && **s <= '9'; ++*s) {
        v = v * 10.0f + (**s - '0');
    }
    if (**s == '.') {
        for (++*s; **s >= '0' && **s <= '9'; ++*s) {
            k *= 0.1f;
            v += k * (**s - '0');
        }
    }
    return neg ? -v : v;
}

static int digit_next(const char* s)
{
    while (*s == ' ' || *s == ',') {
        s++;
    }
    return (*s >= '0' && *s <= '9') || *s == '-' || *s == '.';
}

static void outline(const char* s)   /* a drawing's path: M, L, H, V, C, Z */
{
    int how = 'M';
    none();
    while (*s != 0) {
        f32 q[6];
        int i;
        if (*s == ' ' || *s == ',') {
            s++;
            continue;
        }
        if (!digit_next(s)) {
            how = *s++;
            if (how == 'Z' && D.n > 0) {
                to(D.p[D.sub[D.subs - 1]][0], D.p[D.sub[D.subs - 1]][1]);
            }
            continue;
        }
        for (i = 0; i < (how == 'C' ? 6 : how == 'H' || how == 'V' ? 1 : 2); i++) {
            q[i] = number(&s);
        }
        if (how == 'M') {
            begin();
            to(q[0], q[1]);
            how = 'L';
        } else if (how == 'C') {
            curve(q[0], q[1], q[2], q[3], q[4], q[5]);
        } else {
            to(how == 'V' ? D.p[D.n - 1][0] : q[0], how == 'H' ? D.p[D.n - 1][1] : how == 'V' ? q[0] : q[1]);
        }
    }
}

static void round_box(f32 x, f32 y, f32 w, f32 h, f32 r)
{
    int i, k;
    r = least(r, least(w, h) * 0.5f);
    none();
    begin();
    for (i = 0; i < 4; i++) {
        const f32 cx = i == 0 || i == 3 ? x + w - r : x + r, cy = i < 2 ? y + r : y + h - r;
        for (k = 0; k < 10; k++) {
            const f32 a = (i + k / 9.0f) * VM_PI * 0.5f;
            to(cx + r * cosf(a), cy - r * sinf(a));
        }
    }
    to(D.p[0][0], D.p[0][1]);
}

static void circle(f32 x, f32 y, f32 r, int n, f32 turn)
{
    int i;
    begin();
    for (i = 0; i <= n; i++) {
        const f32 a = (i % n) * 2.0f * VM_PI / n + turn;
        to(x + r * sinf(a), y - r * cosf(a));
    }
}

/* ---- into a picture ---- */

static void sheet(int w, int h, f32 x0, f32 y0, f32 x1, f32 y1)   /* a picture w by h of the drawing's x0..x1, y0..y1 */
{
    D.w = w;
    D.h = h;
    D.kx = w / (x1 - x0);
    D.ky = h / (y1 - y0);
    D.ox = x0;
    D.oy = y0;
    memset(D.a, 0, (size_t) (w * h));
    memset(D.ink, 0, (size_t) (w * h));
}

static void around(f32 more)   /* the pixels the outline takes, `more` further out */
{
    f32 x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    int i, y;
    for (i = 0; i < D.n; i++) {
        x0 = least(x0, D.p[i][0]);
        x1 = most(x1, D.p[i][0]);
        y0 = least(y0, D.p[i][1]);
        y1 = most(y1, D.p[i][1]);
    }
    D.bx0 = (int) most(0.0f, floorf((x0 - more - D.ox) * D.kx) - 1.0f);
    D.by0 = (int) most(0.0f, floorf((y0 - more - D.oy) * D.ky) - 1.0f);
    D.bx1 = (int) least((f32) D.w, ceilf((x1 + more - D.ox) * D.kx) + 1.0f);
    D.by1 = (int) least((f32) D.h, ceilf((y1 + more - D.oy) * D.ky) + 1.0f);
    for (y = D.by0; y < D.by1; y++) {
        if (D.bx1 > D.bx0) {
            memset(&D.cov[y * D.w + D.bx0], 0, (size_t) (D.bx1 - D.bx0));
        }
    }
}

static void inside(void)   /* how much of each pixel the outline holds: four lines a pixel, each to its exact ends */
{
    int y, q, s, i, k;
    for (y = D.by0; y < D.by1; y++) {
        for (q = 0; q < 4; q++) {
            const f32 at = D.oy + (y + (q + 0.5f) * 0.25f) / D.ky;
            f32 x[32];
            int n = 0;
            for (s = 0; s < D.subs; s++) {
                const int a = D.sub[s], b = D.sub[s + 1];
                for (i = a; i < b; i++) {
                    const f32 *u = D.p[i], *v = D.p[i + 1 < b ? i + 1 : a];
                    if ((u[1] > at) != (v[1] > at) && n < 32) {
                        const f32 c = (u[0] + (at - u[1]) * (v[0] - u[0]) / (v[1] - u[1]) - D.ox) * D.kx;
                        for (k = n++; k > 0 && x[k - 1] > c; k--) {
                            x[k] = x[k - 1];
                        }
                        x[k] = c;
                    }
                }
            }
            for (i = 0; i + 1 < n; i += 2) {
                const f32 l = most(x[i], (f32) D.bx0), r = least(x[i + 1], (f32) D.bx1);
                for (k = (int) l; k < r; k++) {
                    const f32 w = least(r, k + 1.0f) - most(l, (f32) k);
                    u8* c = &D.cov[y * D.w + k];
                    *c = (u8) least(255.0f, *c + w * 63.75f + 0.5f);
                }
            }
        }
    }
}

static void along(f32 wide)   /* the outline itself, with round corners */
{
    const f32 half = wide * 0.5f, k = sqrtf(D.kx * D.ky), far = half + 1.0f / k;
    int s, i, x, y;
    for (s = 0; s < D.subs; s++) {
        for (i = D.sub[s]; i + 1 < D.sub[s + 1]; i++) {
            const f32 *u = D.p[i], *v = D.p[i + 1];
            const f32 dx = v[0] - u[0], dy = v[1] - u[1], l = dx * dx + dy * dy;
            const int x0 = (int) most((f32) D.bx0, (least(u[0], v[0]) - far - D.ox) * D.kx);
            const int x1 = (int) least((f32) D.bx1, (most(u[0], v[0]) + far - D.ox) * D.kx + 1.0f);
            const int y0 = (int) most((f32) D.by0, (least(u[1], v[1]) - far - D.oy) * D.ky);
            const int y1 = (int) least((f32) D.by1, (most(u[1], v[1]) + far - D.oy) * D.ky + 1.0f);
            for (y = y0; y < y1; y++) {
                for (x = x0; x < x1; x++) {
                    const f32 px = D.ox + (x + 0.5f) / D.kx - u[0], py = D.oy + (y + 0.5f) / D.ky - u[1];
                    const f32 t = l > 0.0f ? vm_clamp((px * dx + py * dy) / l, 0.0f, 1.0f) : 0.0f;
                    const f32 ex = px - t * dx, ey = py - t * dy, d = ex * ex + ey * ey;
                    u8* c = &D.cov[y * D.w + x];
                    if (d < far * far) {
                        const f32 on = vm_clamp((half - sqrtf(d)) * k + 0.5f, 0.0f, 1.0f) * 255.0f;
                        *c = on > *c ? (u8) on : *c;
                    }
                }
            }
        }
    }
}

static void over(int a, int ink, int clears)   /* what was covered: a the new solidity, 0 to 255 */
{
    int x, y;
    for (y = D.by0; y < D.by1; y++) {
        for (x = D.bx0; x < D.bx1; x++) {
            const int i = y * D.w + x, c = D.cov[i];
            if (c != 0) {
                D.a[i] = (u8) (clears ? (D.a[i] * (255 - c) + a * c) / 255 : D.a[i] + (a - D.a[i]) * c / 255);
                D.ink[i] = (u8) ((D.ink[i] * (255 - c) + ink * c) / 255);
            }
        }
    }
}

#define OPEN (-1.0f)   /* no inside: the line alone */
static void shape(f32 fill, f32 line)
{
    if (fill >= 0.0f) {
        around(0.0f);
        inside();
        over((int) (fill * 255.0f), 0, 1);
    }
    if (line > 0.0f) {
        around(line);
        along(line);
        over(255, 255, 0);
    }
}
static void path(const char* s, f32 fill, f32 line) { outline(s); shape(fill, line); }
static void disc(f32 x, f32 y, f32 r, f32 fill, f32 line) { none(); circle(x, y, r, 40, 0.0f); shape(fill, line); }
static void box(f32 x, f32 y, f32 w, f32 h, f32 r, f32 fill, f32 line) { round_box(x, y, w, h, r); shape(fill, line); }
static void gate(f32 x, f32 y, f32 r, f32 line) { none(); circle(x, y, r, 8, 0.0f); shape(0.2f, line); }
static void cross(f32 x, f32 y, f32 r, f32 w, f32 line)
{
    const f32 p[12][2] = { { -w, -r }, { w, -r }, { w, -w }, { r, -w }, { r, w }, { w, w }, { w, r }, { -w, r }, { -w, w }, { -r, w }, { -r, -w }, { -w, -w } };
    int i;
    none();
    begin();
    for (i = 0; i <= 12; i++) {
        to(x + p[i % 12][0], y + p[i % 12][1]);
    }
    shape(0.5f, line);
}
static void word(const char* s, f32 x, f32 y, f32 h)   /* the disc's letters, their middle at x, y; h with a margin, as 20 to 16 */
{
    const f32 k = h / 20.0f, w = mk_block_width(s) * k;
    int px, py, i;
    none();
    begin();
    to(x - w * 0.5f, y - h * 0.5f);
    to(x + w * 0.5f, y + h * 0.5f);
    around(0.0f);
    for (py = D.by0; py < D.by1; py++) {
        for (px = D.bx0; px < D.bx1; px++) {
            f32 on = 0.0f;
            for (i = 0; i < 9; i++) {
                const f32 u = (D.ox + (px + (i % 3 + 0.5f) / 3.0f) / D.kx - x + w * 0.5f) / k;
                on += mk_block_at(s, u, (D.oy + (py + (i / 3 + 0.5f) / 3.0f) / D.ky - y) / k + 8.0f);
            }
            D.cov[py * D.w + px] = (u8) (on / 9.0f * 255.0f);
        }
    }
    over(255, 255, 0);
}

static void store(u8* px, int w, int h, int format)   /* in the tiles the graphics chip reads */
{
    const int tw = format == INKED ? 4 : 8;
    int x, y;
    for (y = 0; y < h; y++) {
        for (x = 0; x < w; x++) {
            const int t = (y / 4) * ((w + tw - 1) / tw) + x / tw, i = y * w + x;
            if (format == INKED) {
                u8* q = &px[t * 32 + (y % 4) * 8 + (x % 4) * 2];
                q[0] = D.a[i];
                q[1] = D.ink[i];
            } else {
                px[t * 32 + (y % 4) * 8 + x % 8] = D.a[i];
            }
        }
    }
}

static void keep(int id, int format)   /* the picture just made, with its smaller sizes */
{
    Pic* p = &D.pic[id];
    int w = D.w, h = D.h, x, y, k, need = 0, levels = 0;
    const int each = format == INKED ? 2 : 1;
    while (levels < 5 && (w >> levels) >= 8 && (h >> levels) >= 8) {
        need += (w >> levels) * (h >> levels) * each;
        levels++;
    }
    if (D.used + need > POOL) {
        if (!D.full) {
            OSReport("controllers menu: no room for picture %d\n", id);
        }
        D.full = 1;
        return;
    }
    p->px = &D.pool[D.used];
    p->w = (u16) w;
    p->h = (u16) h;
    p->format = (u8) format;
    p->levels = (u8) levels;
    for (k = 0; k < levels; k++) {
        store(&D.pool[D.used], w, h, format);
        D.used += w * h * each;
        for (y = 0; y < h / 2; y++) {
            for (x = 0; x < w / 2; x++) {
                const int i = 2 * y * w + 2 * x, o = y * (w / 2) + x;
                const int a = D.a[i] + D.a[i + 1] + D.a[i + w] + D.a[i + w + 1];
                const int v = D.ink[i] * D.a[i] + D.ink[i + 1] * D.a[i + 1] + D.ink[i + w] * D.a[i + w] + D.ink[i + w + 1] * D.a[i + w + 1];
                D.ink[o] = (u8) (a > 0 ? v / a : (D.ink[i] + D.ink[i + 1] + D.ink[i + w] + D.ink[i + w + 1]) / 4);
                D.a[o] = (u8) ((a + 2) / 4);
            }
        }
        w /= 2;
        h /= 2;
    }
    D.used = (D.used + 31) & ~31;
}

/* ---- the drawings ---- */

static const char body[] = "M130 150C250 50 430 5 610 5C790 5 970 50 1088 150C1160 200 1188 280 1188 352C1188 460 1120 550 1005 572C965 580 950 610 945 650C935 730 870 772 805 772C715 772 652 705 652 625C652 560 690 515 735 490C752 478 760 462 758 448C710 425 660 418 610 418C560 418 510 425 462 448C460 462 468 478 485 490C530 515 566 560 566 625C566 705 500 772 415 772C340 772 280 725 270 650C265 605 250 580 205 570C100 550 30 460 30 352C30 280 60 200 130 150Z";
#define L7 7.0f

static void handles(void)
{
    path("M30 410C5 560 5 650 35 710C65 770 140 780 180 725C215 675 225 640 245 600L205 570C110 545 45 480 30 410Z", 0.27f, L7);
    path("M1188 410C1213 560 1213 650 1183 710C1153 770 1078 780 1038 725C1003 675 993 640 973 600L1013 570C1108 545 1173 480 1188 410Z", 0.27f, L7);
}
static void face_of_body(void)
{
    path(body, 0.27f, L7);
    path("M100 185C240 85 430 45 610 45C790 45 980 85 1118 185", OPEN, L7);
    path("M165 158C330 90 468 200 468 352C468 385 462 420 462 448", OPEN, L7);
    path("M1053 158C890 90 750 200 750 352C750 385 758 420 758 448", OPEN, L7);
    disc(243, 353, 155, 0.2f, L7);
    gate(243, 353, 102, L7);
    gate(805, 625, 100, L7);
}

static const struct { s16 x0, y0, x1, y1, w, h; s16 cx, cy; f32 z; } part_at[PARTS] = {   /* where each part is, and its picture's size */
    { 116, 10, 346, 176, 128, 64, 0, 0, 0.02f }, { 872, 10, 1102, 176, 128, 64, 0, 0, 0.03f }, { 870, 30, 1182, 276, 128, 128, 0, 0, 0.04f },
    { 162, 272, 324, 434, 128, 128, 243, 353, 0.06f }, { 727, 547, 883, 703, 128, 128, 805, 625, 0.07f }, { 759, 579, 851, 671, 64, 64, 805, 625, 0.08f },
    { 562, 304, 658, 400, 64, 64, 610, 352, 0.06f }, { 901, 286, 1069, 454, 128, 128, 985, 370, 0.06f }, { 799, 359, 895, 455, 64, 64, 847, 407, 0.07f },
    { 860, 184, 1028, 304, 128, 64, 944, 240, 0.07f }, { 1050, 240, 1172, 410, 64, 128, 1112, 325, 0.08f },
    { 386, 538, 470, 602, 64, 64, 0, 0, 0.08f }, { 334, 590, 398, 674, 64, 64, 0, 0, 0.08f },   /* one arm of the cross; the others are it, turned */
};
enum { CROSS_X0 = 334, CROSS_Y0 = 538, CROSS_X1 = 522, CROSS_Y1 = 726 };

static void part_shape(int part, f32 dim, f32 lit, int on)
{
    const f32 a = on ? lit : dim;
    switch (part) {
    case PART_L: path("M125 165C130 60 190 20 240 20C285 20 310 38 335 60C250 85 180 115 125 165Z", a, L7); break;
    case PART_R: path("M1093 165C1088 60 1028 20 978 20C933 20 908 38 883 60C968 85 1038 115 1093 165Z", a, L7); break;
    case PART_Z: path("M880 40C1000 40 1110 95 1150 185L1172 265C1130 165 1010 85 880 62Z", a, L7); break;
    case PART_STICK:
        disc(243, 353, 75, a, L7);
        disc(243, 353, 46, OPEN, L7);
        break;
    case PART_CBASE: disc(805, 625, 72, a, L7); break;
    case PART_CTOP: disc(805, 625, 40, a, L7); break;
    case PART_START: disc(610, 352, 42, a, L7); break;
    case PART_A: disc(985, 370, 78, a, L7); break;
    case PART_B: disc(847, 407, 42, a, L7); break;
    case PART_Y: path("M870 265C880 215 925 192 970 192C1010 192 1022 215 1018 238C1012 262 985 262 955 262C925 262 920 285 905 293C885 302 865 292 870 265Z", a, L7); break;
    case PART_X: path("M1070 250C1110 240 1155 275 1160 325C1163 365 1152 402 1122 402C1092 402 1096 375 1092 345C1088 315 1062 305 1060 280C1059 264 1062 254 1070 250Z", a, L7); break;
    case PART_UP: box(392, 544, 72, 52, 0, a, L7); break;
    default: box(340, 596, 52, 72, 0, a, L7); break;
    }
}
static const f32 part_dim[PARTS] = { 0.53f, 0.53f, 0.4f, 0.53f, 0.45f, 0.53f, 0.53f, 0.53f, 0.53f, 0.53f, 0.53f, 0.5f, 0.5f };

static void whole_gamecube(void)   /* at rest, with its letters */
{
    int i;
    handles();
    for (i = PART_L; i <= PART_Z; i++) {
        part_shape(i, part_dim[i], 0, 0);
    }
    face_of_body();
    for (i = PART_STICK; i <= PART_X; i++) {
        part_shape(i, part_dim[i], 0, 0);
    }
    cross(428, 632, 88, 36, L7);
    word("C", 805, 625, 44);
    word("START", 610, 275, 38);
    word("A", 985, 370, 74);
    word("B", 847, 407, 44);
    word("Y", 944, 228, 44);
    word("X", 1122, 322, 44);
}

static void modern(int kind)   /* 0 Xbox, 1 PlayStation, 2 Switch */
{
    static const s8 way[4][2] = { { 0, 1 }, { 1, 0 }, { -1, 0 }, { 0, -1 } };
    static const char* const letters[2][4] = { { "A", "B", "X", "Y" }, { "B", "A", "Y", "X" } };
    int i;
    if (kind == 1) {
        path("M250 170C260 95 330 78 420 90L450 170Z", 0.53f, L7);
        path("M954 170C944 95 874 78 784 90L754 170Z", 0.53f, L7);
    } else {
        path("M250 150C260 95 330 78 420 90L450 150Z", 0.53f, L7);
        path("M954 150C944 95 874 78 784 90L754 150Z", 0.53f, L7);
    }
    path("M330 135C430 118 774 118 874 135C1000 145 1060 240 1108 420C1152 590 1165 715 1072 738C990 756 940 640 862 588C820 562 384 562 342 588C264 640 214 756 132 738C39 715 52 590 96 420C144 240 204 145 330 135Z", 0.27f, L7);
    for (i = 0; i < 4; i++) {
        const f32 x = 905 + way[i][0] * 76, y = 300 + way[i][1] * 76;
        disc(x, y, 40, 0.53f, L7);
        if (kind != 1) {
            word(letters[kind / 2][i], x, y, 44);
            continue;
        }
        none();
        if (i == 0) {
            begin(); to(x - 14, y - 14); to(x + 14, y + 14);
            begin(); to(x + 14, y - 14); to(x - 14, y + 14);
        } else if (i == 1) {
            circle(x, y, 18, 32, 0.0f);
        } else if (i == 2) {
            begin(); to(x - 15, y - 15); to(x + 15, y - 15); to(x + 15, y + 15); to(x - 15, y + 15); to(x - 15, y - 15);
        } else {
            begin(); to(x, y - 19); to(x + 18, y + 13); to(x - 18, y + 13); to(x, y - 19);
        }
        shape(OPEN, 6);
    }
    for (i = 0; i < 2; i++) {
        const f32 x = kind == 1 ? (i ? 754 : 450) : i ? 756 : 300, y = kind == 1 || i ? 455 : 300;
        disc(x, y, 78, 0.2f, L7);
        disc(x, y, 54, 0.53f, L7);
        disc(x, y, 34, OPEN, L7);
    }
    if (kind == 1) {
        cross(300, 300, 74, 26, L7);
        box(452, 165, 300, 150, 20, 0.4f, L7);
        disc(602, 400, 22, 0.53f, L7);
        box(405, 185, 18, 50, 9, 0.53f, L7);
        box(781, 185, 18, 50, 9, 0.53f, L7);
        return;
    }
    cross(448, 455, 74, 26, L7);
    disc(602, 215, 40, 0.53f, L7);
    if (kind == 2) {
        box(478, 275, 46, 14, 7, 0.9f, L7);
        box(680, 275, 46, 14, 7, 0.9f, L7);
        box(696, 259, 14, 46, 7, 0.9f, L7);
        box(505, 360, 36, 36, 6, 0.4f, L7);
        disc(680, 378, 20, 0.4f, L7);
    } else {
        disc(520, 300, 22, 0.53f, L7);
        disc(684, 300, 22, 0.53f, L7);
    }
}

static void keyboard(void)
{
    static const s16 low[5][2] = { { 72, 130 }, { 214, 90 }, { 316, 460 }, { 788, 90 }, { 890, 238 } };
    static const u8 in[4] = { 0, 22, 40, 62 }, many[4] = { 14, 13, 13, 12 };
    int r, i;
    box(40, 180, 1124, 440, 36, 0.27f, L7);
    for (r = 0; r < 4; r++) {
        for (i = 0; i < many[r] && 72 + in[r] + i * 76 + 62 < 1140; i++) {
            box((f32) (72 + in[r] + i * 76), (f32) (208 + r * 80), 60, 62, 8, 0.5f, L7);
        }
    }
    for (i = 0; i < 5; i++) {
        box(low[i][0], 528, low[i][1], 62, 8, 0.5f, L7);
    }
}

static void button_box(void)
{
    static const s16 at[19][2] = { { 120, 355 }, { 220, 290 }, { 325, 270 }, { 430, 310 }, { 770, 310 }, { 875, 270 }, { 980, 290 }, { 1085, 355 },
                                   { 785, 210 }, { 890, 175 }, { 995, 190 }, { 1095, 250 }, { 395, 510 }, { 480, 560 }, { 725, 560 }, { 810, 500 },
                                   { 725, 460 }, { 640, 500 }, { 895, 560 } };
    int i;
    box(30, 130, 1144, 530, 40, 0.27f, L7);
    for (i = 0; i < 19; i++) {
        disc(at[i][0], at[i][1], 42, 0.53f, L7);
    }
    disc(602, 260, 28, 0.53f, L7);
}

static void console(void)   /* its front, four sockets */
{
    int i, k;
    path("M40 140L70 164H2010L2040 140", 0.1f, 5);
    box(6, 6, 2068, 136, 34, 0.16f, 5);
    for (i = 0; i < 4; i++) {
        const f32 x = (-9.98f + 6.65f * i + 13.1f) / 26.2f * 2080, y = 74;
        disc(x, y, 56, 0.22f, 5);
        disc(x, y, 41, OPEN, 5);
        for (k = 0; k < 6; k++) {
            none();
            circle(x + (k % 3 - 1) * 16, y + (k < 3 ? -13 : 9), 5, 16, 0.0f);
            shape(OPEN, 4);
        }
    }
}

static void menu_screen(int n)   /* 0 off, 1 a match, 2 to 5 the menu over it, a row more each */
{
    const int bars = n - 1;
    int i;
    box(10, 10, 600, 400, 30, 0.2f, 6);
    box(44, 44, 532, 300, 12, 0.12f, 6);
    disc(560, 378, 11, n > 0 ? 0.9f : 0.2f, 6);
    path("M230 410L210 450H410L390 410", 0.2f, 6);
    if (bars > 0) {
        box(150, 64 + (4 - bars) * 50, 320, 40 + bars * 50, 10, 0.3f, 6);
        for (i = 0; i < bars; i++) {
            box(172, 84 + (4 - bars) * 50 + i * 50, 276, 32, 5, i ? 0.3f : 0.0f, i ? 6 : 0);   /* the first is lit: drawn over it */
        }
    } else if (n > 0) {
        path("M130 270H490L430 312H190Z", 0.5f, 6);
        box(170, 205, 84, 9, 4, 0.5f, 6);
        box(366, 205, 84, 9, 4, 0.5f, 6);
        box(268, 145, 84, 9, 4, 0.5f, 6);
    }
}

static void clip_screen(int lit)   /* a strip of film */
{
    int i;
    box(10, 150, 600, 220, 12, 0.2f, 6);
    for (i = 0; i < 10; i++) {
        box(28 + i * 59, 164, 30, 22, 4, 0.5f, 6);
        box(28 + i * 59, 334, 30, 22, 4, 0.5f, 6);
    }
    for (i = 0; i < 4; i++) {
        box(24 + i * 146, 200, 134, 120, 6, lit && i == 2 ? 0.5f : 0.16f, 6);
    }
}

static const s8 cap_way[10][2] = { { 0, 100 }, { 0, -100 }, { -100, 0 }, { 100, 0 }, { 74, 31 }, { 31, 74 }, { 0, 100 }, { 0, -100 }, { -100, 0 }, { 100, 0 } };
static void cap(int c)
{
    static const char* const letters[8] = { "A", "B", "X", "Y", "Z", "START", "L", "R" };
    if (c >= CAP_STICK) {
        const f32 x = 160 + 0.46f * cap_way[c - CAP_STICK][0], y = 160 - 0.46f * cap_way[c - CAP_STICK][1];
        gate(160, 160, 140, 9);
        disc(x, y, 84, 0.5f, 9);
        if (c >= CAP_C) {
            word("C", x, y, 74);
        } else {
            disc(x, y, 52, OPEN, 9);
        }
    } else if (c >= CAP_DU) {
        cross(160, 160, 128, 48, 9);
    } else if (c == CAP_L) {
        path("M60 250C60 120 110 55 190 55C250 55 280 110 280 160C200 175 120 205 60 250Z", 0.5f, 9);
        word("L", 178, 132, 78);
    } else if (c == CAP_R) {
        path("M260 250C260 120 210 55 130 55C70 55 40 110 40 160C120 175 200 205 260 250Z", 0.5f, 9);
        word("R", 142, 132, 78);
    } else if (c == CAP_Z) {
        box(36, 100, 248, 110, 40, 0.5f, 9);
        word("Z", 160, 155, 78);
    } else if (c == CAP_X || c == CAP_Y) {
        box(84, 40, 152, 240, 74, 0.5f, 9);
        word(letters[c], 160, 160, 92);
    } else {
        disc(160, 160, c == CAP_A ? 126 : c == CAP_START ? 92 : 100, 0.5f, 9);
        word(letters[c], 160, 160, c == CAP_START ? 34 : 104);
    }
}

/* The box controller's buttons, HayBox's places (docs/images/default-button-mapping.png); the D-pad's four are ours. */
const s16 mc_key_at[MU_CTL_ACTIONS][2] = {
    [MU_CTL_L] = { 139, 288 }, [MU_CTL_SL] = { 266, 235 }, [MU_CTL_SD] = { 396, 245 }, [MU_CTL_SR] = { 507, 320 }, [MU_CTL_START] = { 745, 330 },
    [MU_CTL_R] = { 958, 206 }, [MU_CTL_Y] = { 1069, 132 }, [MU_CTL_LIGHT] = { 1199, 123 }, [MU_CTL_MID] = { 1330, 174 }, [MU_CTL_B] = { 980, 332 },
    [MU_CTL_X] = { 1090, 257 }, [MU_CTL_Z] = { 1221, 248 }, [MU_CTL_SU] = { 1352, 299 }, [MU_CTL_CU] = { 935, 484 }, [MU_CTL_CR] = { 1062, 522 },
    [MU_CTL_CL] = { 845, 573 }, [MU_CTL_A] = { 971, 609 }, [MU_CTL_CD] = { 882, 699 }, [MU_CTL_MODX] = { 488, 612 }, [MU_CTL_MODY] = { 577, 702 },
    [MU_CTL_DU] = { 745, 88 }, [MU_CTL_DD] = { 745, 212 }, [MU_CTL_DL] = { 683, 150 }, [MU_CTL_DR] = { 807, 150 },
};
static int small_key(int a) { return a >= MU_CTL_DU && a <= MU_CTL_DR; }

static void make(int id)
{
    int i;
    if (id < PIC_CONSOLE) {
        sheet(512, 256, 0, 0, AW, AH);
        switch (id - PIC_DEV) {
        case MU_CTL_KEYBOARD: keyboard(); break;
        case MU_CTL_XBOX: modern(0); break;
        case MU_CTL_PS: modern(1); break;
        case MU_CTL_SWITCH: modern(2); break;
        case MU_CTL_BOX: button_box(); break;
        default: whole_gamecube(); break;
        }
        keep(id, TINTED);
    } else if (id == PIC_CONSOLE) {   /* half of it: the two sides are the same but for where the sockets are, so all of it, long */
        sheet(512, 64, 0, 0, 1040, 170);
        console();
        keep(id, TINTED);
    } else if (id < PIC_CLIP) {
        sheet(256, 256, 0, 0, 620, 460);
        menu_screen(id - PIC_MENU);
        keep(id, TINTED);
    } else if (id < PIC_CAP) {
        sheet(256, 256, 0, 0, 620, 460);
        clip_screen(id > PIC_CLIP);
        keep(id, TINTED);
    } else if (id < PIC_THUMB) {
        sheet(128, 128, 0, 0, 320, 320);
        cap(id - PIC_CAP);
        keep(id, TINTED);
    } else if (id < PIC_BOX) {
        sheet(128, 128, 0, 0, 256, 256);
        disc(128, 128, 112, 0.4f, 7);
        disc(128, 128, 74, OPEN, 7);
        if (id > PIC_THUMB) {
            word("C", 128, 128, 70);
        }
        keep(id, TINTED);
    } else if (id == PIC_BOX) {
        sheet(512, 256, 0, 0, 1532, 790);
        box(6, 6, 1520, 778, 46, 0.16f, 6);
        for (i = 0; i < MU_CTL_ACTIONS; i++) {
            if (mc_key_at[i][0] != 0) {
                disc(mc_key_at[i][0] + 20, mc_key_at[i][1] - 17, small_key(i) ? 35 : 52, 0.0f, 0);
            }
        }
        keep(id, TINTED);
    } else if (id < PIC_DISC) {   /* a key: its inside, its line; big and small */
        const f32 r = id - PIC_KEY >= 2 ? 35.0f : 52.0f, e = r + 6;
        sheet(128, 128, -e, -e, e, e);
        disc(0, 0, r, (id - PIC_KEY) & 1 ? OPEN : 1.0f, (id - PIC_KEY) & 1 ? 6 : 0);
        keep(id, TINTED);
    } else if (id == PIC_DISC || id == PIC_RING) {
        sheet(64, 64, 0, 0, 128, 128);
        disc(64, 64, 50, id == PIC_DISC ? 1.0f : OPEN, id == PIC_DISC ? 0 : 12);
        keep(id, TINTED);
    } else if (id == PIC_TRIG || id == PIC_TRIG + 1) {   /* a trigger from the side, L and its mirror R */
        sheet(128, 128, 0, 0, 360, 300);
        if (id == PIC_TRIG) {
            path("M30 280C34 120 110 24 210 20C285 18 330 60 336 120C338 150 330 176 310 190C210 205 110 235 30 280Z", 0.5f, 7);
            path("M78 214C100 120 150 66 215 60", OPEN, 5);
            word("L", 200, 122, 72);
        } else {
            path("M330 280C326 120 250 24 150 20C75 18 30 60 24 120C22 150 30 176 50 190C150 205 250 235 330 280Z", 0.5f, 7);
            path("M282 214C260 120 210 66 145 60", OPEN, 5);
            word("R", 160, 122, 72);
        }
        keep(id, TINTED);
    } else if (id == PIC_HANDLES) {
        sheet(512, 256, 0, 0, AW, AH);
        handles();
        keep(id, TINTED);
    } else if (id == PIC_BODY) {
        sheet(512, 512, 0, 0, AW, AH);
        face_of_body();
        keep(id, TINTED);
    } else if (id == PIC_CROSS) {
        sheet(128, 128, CROSS_X0, CROSS_Y0, CROSS_X1, CROSS_Y1);
        cross(428, 632, 88, 36, L7);
        keep(id, TINTED);
    } else {
        const int p = (id - PIC_PARTS) / 2, lit = (id - PIC_PARTS) & 1;
        sheet(part_at[p].w, part_at[p].h, part_at[p].x0, part_at[p].y0, part_at[p].x1, part_at[p].y1);
        part_shape(p, part_dim[p], p <= PART_R ? 0.9f : 0.95f, lit);
        keep(id, lit ? INKED : TINTED);
    }
}

static const Pic* get(int id)
{
    if (D.pic[id].px == NULL && !D.full) {
        make(id);
    }
    return &D.pic[id];
}

void mc_warm(void)   /* while the list is up, so no page waits for them */
{
    static const u8 first[] = { PIC_DEV + MU_CTL_GC, PIC_CONSOLE, PIC_BODY, PIC_HANDLES, PIC_CROSS, PIC_DISC, PIC_RING, PIC_THUMB, PIC_THUMB + 1,
                                PIC_DEV + MU_CTL_KEYBOARD, PIC_DEV + MU_CTL_XBOX, PIC_DEV + MU_CTL_PS, PIC_DEV + MU_CTL_SWITCH, PIC_DEV + MU_CTL_BOX };
    while (D.warm < (int) sizeof first + MADE) {
        const int id = D.warm < (int) sizeof first ? first[D.warm] : D.warm - (int) sizeof first;
        D.warm++;
        if (D.pic[id].px == NULL && id != PIC_DEV && id != PIC_MENU + 0) {
            get(id);
            return;
        }
    }
}

/* ---- on the screen ---- */

static u8 part_of(int c, f32 k) { return (u8) vm_clamp(c * k + 0.5f, 0.0f, 255.0f); }

static void load(const Pic* p)
{
    GXTexObj t;
    GXInitTexObj(&t, p->px, p->w, p->h, (GXTexFmt) p->format, GX_CLAMP, GX_CLAMP, p->levels > 1);
    GXInitTexObjLOD(&t, p->levels > 1 ? GX_LIN_MIP_LIN : GX_LINEAR, GX_LINEAR, 0.0f, p->levels - 1.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GXLoadTexObj(&t, GX_TEXMAP0);
}

static void show_uv(int id, f32 x, f32 y, f32 hw, f32 hh, int rgb, f32 a, f32 z, f32 u0, f32 v0, f32 u1, f32 v1)
{
    const Pic* p = get(id);
    if (p->px == NULL) {
        return;
    }
    mk_flat(MK_LETTERS, 0.0f);
    load(p);
    mk_color4(rgb >> 16 & 255, rgb >> 8 & 255, rgb & 255, part_of(255, a));
    mk_quad(x - hw, y + hh, x + hw, y - hh, z, u0, v0, u1, v1);
}
static void show(int id, f32 x, f32 y, f32 hw, f32 hh, int rgb, f32 a, f32 z) { show_uv(id, x, y, hw, hh, rgb, a, z, 0, 0, 1, 1); }

void mc_device(int kind, f32 x, f32 y, f32 w, int rgb) { show(PIC_DEV + kind, x, y, w, w * AH / AW, rgb, 1.0f, 17.7f); }
void mc_console(f32 y, f32 h)
{
    static const f32 x0 = -13.1f;
    int i;
    /* the picture is its left half; the sockets of the right half stand as far from the other end, so it is that, turned over */
    for (i = 0; i < 2; i++) {
        const f32 x = i ? -x0 * 0.5f : x0 * 0.5f;
        show_uv(PIC_CONSOLE, x, y, 6.55f, h, 0xCCCCDB, 1.0f, MC_Z, i ? 1.0f : 0.0f, 0.0f, i ? 0.0f : 1.0f, 1.0f);
    }
}
void mc_dot(f32 x, f32 y, f32 r, int rgb, f32 fill, f32 z)
{
    if (fill > 0.0f) {
        show(PIC_DISC, x, y, r * 1.14f, r * 1.14f, rgb, fill, z);
    }
    show(PIC_RING, x, y, r * 1.14f, r * 1.14f, rgb, 1.0f, z);
}
void mc_stick_cap(int c, f32 x, f32 y, f32 half, int rgb, f32 a) { show(PIC_THUMB + (c != 0), x, y, half, half, rgb, a, 17.7f); }
void mc_trigger(int right, f32 x, f32 y, f32 hw, f32 hh, int rgb) { show(PIC_TRIG + (right != 0), x, y, hw, hh, rgb, 1.0f, 17.7f); }
void mc_box_back(f32 x, f32 y, f32 hw, f32 hh, int rgb) { show(PIC_BOX, x, y, hw, hh, rgb, 1.0f, 17.7f); }

void mc_key(f32 x, f32 y, f32 r, int small, int rgb, f32 fill, int lit)
{
    const f32 half = r * (small ? 41.0f / 35.0f : 58.0f / 52.0f);
    show(PIC_KEY + (small ? 2 : 0), x, y, half, half, lit ? 0xFFE278 : rgb, fill, 17.7f);
    show(PIC_KEY + (small ? 3 : 1), x, y, half, half, lit ? 0xFFFFFF : rgb, 1.0f, 17.7f);
}

void mc_cap(int c, f32 x, f32 y, f32 half, int lit)
{
    show(PIC_CAP + (c >= CAP_DU && c <= CAP_DR ? CAP_DU : c), x, y, half, half, lit ? 0xFFDB6B : 0xD1D1E0, 1.0f, MC_Z);
    if (c >= CAP_DU && c <= CAP_DR) {   /* the arm it is about */
        static const s8 way[4][2] = { { 0, 1 }, { 0, -1 }, { -1, 0 }, { 1, 0 } };
        const int dx = way[c - CAP_DU][0], dy = way[c - CAP_DU][1];
        const f32 k = half / 160.0f, cx = x + dx * 88 * k, cy = y + dy * 88 * k, hw = (dx ? 40 : 48) * k, hh = (dy ? 40 : 48) * k;
        vm_box(cx - hw, cy - hh, cx + hw, cy + hh, MC_Z, 0xFFE278, 0.95f);
        mc_edge(cx - hw, cx + hw, cy - hh, cy + hh, 0xFFFFFF, 4.5f * k);
    }
}

void mc_screen(int clip, int n, f32 x, f32 y)   /* n: -1 off, 0 to 4 */
{
    const f32 hw = 3.05f, hh = 2.27f, kx = 2 * hw / 620, ky = 2 * hh / 460;
    const int rgb = n >= 0 ? 0xDBDBEB : 0x6B6B75;
#define SCX(v) (x - hw + (v) * kx)
#define SCY(v) (y + hh - (v) * ky)
    show(clip ? PIC_CLIP + (n > 0 ? 1 : 0) : PIC_MENU + n + 1, x, y, hw, hh, rgb, 1.0f, MC_Z);
    if (n <= 0) {
        return;
    }
    if (!clip) {   /* the menu's first row */
        const f32 y0 = 84 + (4 - n) * 50;
        vm_box(SCX(172), SCY(y0 + 32), SCX(448), SCY(y0), MC_Z, 0xFFE278, 0.95f);
        mc_edge(SCX(172), SCX(448), SCY(y0 + 32), SCY(y0), 0xFFFFFF, 3 * kx);
    } else {       /* a flag */
        static const s16 lift[5] = { 0, 0, 40, 80, 120 };
        const f32 t = 140.0f - lift[n];
        const f32 p[3][2] = { { SCX(382), SCY(t) }, { SCX(490), SCY(t + 35) }, { SCX(382), SCY(t + 70) } };
        int i;
        mc_line(SCX(382), SCY(260), SCX(382), SCY(t), 4.5f * kx, 0xFFFFFF, 1.0f, MC_Z);
        mk_flat(MK_SHAPES, 0.0f);
        GXBegin(GX_TRIANGLES, GX_VTXFMT0, 3);
        for (i = 0; i < 3; i++) {
            GXPosition3f32(p[i][0], p[i][1], MC_Z);
            GXColor4u8(255, 226, 120, 242);
        }
        GXEnd();
        for (i = 0; i < 3; i++) {
            mc_line(p[i][0], p[i][1], p[(i + 1) % 3][0], p[(i + 1) % 3][1], 3 * kx, 0xFFFFFF, 1.0f, MC_Z);
        }
    }
}

void mc_glow(f32 x0, f32 y0, f32 x1, f32 y1, f32 sx, f32 sy, int rgb)   /* the light around a lit plate */
{
    const f32 xs[4] = { x0 - sx, x0 + sx, x1 - sx, x1 + sx }, ys[4] = { y1 + sy, y1 - sy, y0 + sy, y0 - sy };
    static const f32 u[4] = { 0.0f, 0.98f, 0.98f, 0.0f };
    int i, k;
    if (!D.glow_ready) {
        for (k = 0; k < 32; k++) {   /* half at the plate's edge, gone 16 pixels out, twice over */
            for (i = 0; i < 32; i++) {
                const f32 p = (i + 0.5f) / 32.0f, q = (k + 0.5f) / 32.0f, a = p * p * (3 - 2 * p) * q * q * (3 - 2 * q), b = 1 - (1 - a) * (1 - a);
                u8* t = &D.glow[((k / 8) * 4 + i / 8) * 32 + (k % 8) * 4 + (i % 8) / 2];
                const int v = (int) (b * 15.0f + 0.5f);
                *t = i % 2 == 0 ? (u8) ((*t & 15) | v << 4) : (u8) ((*t & 0xF0) | v);
            }
        }
        D.glow_ready = 1;
    }
    mk_flat(MK_LETTERS, 0.0f);
    mk_texture(D.glow, 32, 32, GX_TF_I4);
    mk_color(rgb >> 16 & 255, rgb >> 8 & 255, rgb & 255);
    for (i = 0; i < 3; i++) {
        for (k = 0; k < 3; k++) {
            mk_quad(xs[i], ys[k], xs[i + 1], ys[k + 1], MC_Z, u[i], u[k], u[i + 1], u[k + 1]);
        }
    }
}

/* ---- the controller that moves ---- */

static struct { f32 x, y, k; int rgb; } Q;   /* where it is, a drawing's pixel in the scene, its colour */
MU_EXCLUSIONS(controllers_pad, MU_EXCLUDE(Q))

/* One piece at its depth, seen where the picture's plane has it. x0..y1: the drawing's pixels. */
static void piece(int id, f32 x0, f32 y0, f32 x1, f32 y1, f32 depth, int lit, int turned)
{
    const Pic* p = get(id);
    const f32 z = 17.7f + depth, s = (EYE - z) / (EYE - 17.7f);
    const f32 l = (Q.x + (x0 - AW / 2) * Q.k) * s, r = (Q.x + (x1 - AW / 2) * Q.k) * s;
    const f32 t = (Q.y - (y0 - AH / 2) * Q.k) * s, b = (Q.y - (y1 - AH / 2) * Q.k) * s;
    GXColor in, line;
    if (p->px == NULL) {
        return;
    }
    load(p);
    in.r = lit ? 255 : (u8) (Q.rgb >> 16);
    in.g = lit ? 226 : (u8) (Q.rgb >> 8);
    in.b = lit ? 120 : (u8) Q.rgb;
    line.r = lit ? 255 : in.r;
    line.g = lit ? 255 : in.g;
    line.b = lit ? 255 : in.b;
    in.a = line.a = 255;
    GXSetTevColor(GX_TEVREG0, in);
    GXSetTevColor(GX_TEVREG1, line);
    mk_quad(l, t, r, b, z, turned & 1 ? 1.0f : 0.0f, turned & 2 ? 1.0f : 0.0f, turned & 1 ? 0.0f : 1.0f, turned & 2 ? 0.0f : 1.0f);
}

static void part(int p, f32 dx, f32 dy, f32 size, int lit)
{
    const f32 cx = part_at[p].cx, cy = part_at[p].cy;
    piece(PIC_PARTS + 2 * p + (lit != 0), cx + (part_at[p].x0 - cx) * size + dx, cy + (part_at[p].y0 - cy) * size + dy,
          cx + (part_at[p].x1 - cx) * size + dx, cy + (part_at[p].y1 - cy) * size + dy, part_at[p].z, lit, 0);
}

static void letter(const char* s, f32 x, f32 y, f32 h, int lit)
{
    const f32 k = h / 20.0f, w = mk_block_width(s) * k;
    const int rgb = lit ? 0x201400 : Q.rgb;
    mk_color(rgb >> 16 & 255, rgb >> 8 & 255, rgb & 255);
    mk_block_word(s, Q.x + (x - w * 0.5f - AW / 2) * Q.k, Q.y - (y - AH / 2) * Q.k, 17.7f, h * 0.8f * Q.k, 99.0f, 0);
}

static void behind(f32 w, f32 h)   /* the depth under it set, so only its own parts hide each other */
{
    const f32 z = 17.69f, s = (EYE - z) / (EYE - 17.7f);
    mk_flat(MK_SHAPES, 0.0f);
    GXSetColorUpdate(GX_DISABLE);
    GXSetZMode(GX_TRUE, GX_ALWAYS, GX_TRUE);
    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    GXPosition3f32((Q.x - w) * s, (Q.y + h) * s, z); GXColor4u8(0, 0, 0, 255);
    GXPosition3f32((Q.x + w) * s, (Q.y + h) * s, z); GXColor4u8(0, 0, 0, 255);
    GXPosition3f32((Q.x + w) * s, (Q.y - h) * s, z); GXColor4u8(0, 0, 0, 255);
    GXPosition3f32((Q.x - w) * s, (Q.y - h) * s, z); GXColor4u8(0, 0, 0, 255);
    GXEnd();
    GXSetColorUpdate(GX_ENABLE);
    mk_models();
}

void mc_live_pad(f32 x, f32 y, f32 w, int rgb, const McPad* p)
{
#define SINK(a) (1.0f - 0.12f * p->press[a])
#define LIT(a) ((p->lit >> (a) & 1) != 0)
    const f32 sx = 40 * p->stick[0], sy = -40 * p->stick[1], cx = p->c[0], cy = -p->c[1];
    const f32 l = 34 * most(p->press[MU_CTL_LA] * 0.5f, p->press[MU_CTL_L]), r = 34 * most(p->press[MU_CTL_RA] * 0.5f, p->press[MU_CTL_R]);
    Q.x = x;
    Q.y = y;
    Q.k = 2.0f * w / AW;
    Q.rgb = rgb;
    behind(w * 1.02f, w * 1.02f * AH / AW);
    mk_flat(MK_LETTERS, 0.0f);
    GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_C0, GX_CC_C1, GX_CC_TEXC, GX_CC_ZERO);
    GXSetZMode(GX_TRUE, GX_GREATER, GX_TRUE);
    GXSetZMode(GX_TRUE, GX_LESS, GX_TRUE);
    GXSetZCompLoc(GX_FALSE);
    GXSetAlphaCompare(GX_GREATER, 24, GX_AOP_AND, GX_ALWAYS, 0);
    /* nearest first */
    part(PART_X, 0, 0, SINK(MU_CTL_X), LIT(MU_CTL_X));
    part(PART_CTOP, 32 * cx, 32 * cy, 1.0f, p->c_lit);
    if (LIT(MU_CTL_DU)) piece(PIC_PARTS + 2 * PART_UP + 1, 386, 538, 470, 602, 0.08f, 1, 0);
    if (LIT(MU_CTL_DD)) piece(PIC_PARTS + 2 * PART_UP + 1, 386, 662, 470, 726, 0.08f, 1, 2);
    if (LIT(MU_CTL_DL)) piece(PIC_PARTS + 2 * PART_SIDE + 1, 334, 590, 398, 674, 0.08f, 1, 0);
    if (LIT(MU_CTL_DR)) piece(PIC_PARTS + 2 * PART_SIDE + 1, 458, 590, 522, 674, 0.08f, 1, 1);
    part(PART_CBASE, 26 * cx, 26 * cy, 1.0f, p->c_lit);
    part(PART_Y, 0, 0, SINK(MU_CTL_Y), LIT(MU_CTL_Y));
    part(PART_B, 0, 0, SINK(MU_CTL_B), LIT(MU_CTL_B));
    part(PART_A, 0, 0, SINK(MU_CTL_A), LIT(MU_CTL_A));
    part(PART_START, 0, 0, SINK(MU_CTL_START), LIT(MU_CTL_START));
    part(PART_STICK, sx, sy, 1.0f, p->stick_lit);
    piece(PIC_CROSS, CROSS_X0, CROSS_Y0, CROSS_X1, CROSS_Y1, 0.06f, 0, 0);
    piece(PIC_BODY, 0, 0, AW, AH, 0.05f, 0, 0);
    part(PART_Z, -6 * p->press[MU_CTL_Z], 14 * p->press[MU_CTL_Z], 1.0f, LIT(MU_CTL_Z));
    part(PART_R, 0, r, 1.0f, LIT(MU_CTL_R) || LIT(MU_CTL_RA));
    part(PART_L, 0, l, 1.0f, LIT(MU_CTL_L) || LIT(MU_CTL_LA));
    piece(PIC_HANDLES, 0, 0, AW, AH, 0.01f, 0, 0);
    GXSetZCompLoc(GX_TRUE);
    mk_models();
    mk_flat(MK_LETTERS, 0.0f);
    letter("C", 805 + 32 * cx, 625 + 32 * cy, 44, p->c_lit);
    letter("START", 610, 275, 38, 0);
    letter("A", 985, 370, 74, LIT(MU_CTL_A));
    letter("B", 847, 407, 44, LIT(MU_CTL_B));
    letter("Y", 944, 240 - 12 * SINK(MU_CTL_Y), 44 * SINK(MU_CTL_Y), LIT(MU_CTL_Y));
    letter("X", 1112 + 10 * SINK(MU_CTL_X), 325 - 3 * SINK(MU_CTL_X), 44 * SINK(MU_CTL_X), LIT(MU_CTL_X));
}

/* ---- the pictures in the list's window: a drawing of the page to come, white lines on the disc's frame ---- */

enum { NW = 128, NH = 104 };
static f32 N[NH][NW];
MU_EXCLUSIONS(controllers_next, MU_EXCLUDE(N))
#define DIM 0.42f

static void n_put(int x, int y, f32 v) { if (x >= 0 && y >= 0 && x < NW && y < NH) N[y][x] += (v - N[y][x]) * 1.0f; }
static void n_mix(int x, int y, f32 v, f32 a) { if (x >= 0 && y >= 0 && x < NW && y < NH) N[y][x] += (v - N[y][x]) * a; }
static void n_fill(int x, int y, int w, int h, f32 v)
{
    int i, k;
    for (k = y; k < y + h; k++) {
        for (i = x; i < x + w; i++) {
            n_put(i, k, most(v, 0.0f));
        }
    }
}
static void n_box(int x, int y, int w, int h, f32 v, int t)
{
    n_fill(x, y, w, t, v);
    n_fill(x, y + h - t, w, t, v);
    n_fill(x, y + t, t, h - 2 * t, v);
    n_fill(x + w - t, y + t, t, h - 2 * t, v);
}
static void n_seg(f32 x0, f32 y0, f32 x1, f32 y1, f32 wide, f32 v)
{
    const f32 dx = x1 - x0, dy = y1 - y0, l = dx * dx + dy * dy;
    int x, y;
    for (y = (int) least(y0, y1) - 2; y <= (int) most(y0, y1) + 2; y++) {
        for (x = (int) least(x0, x1) - 2; x <= (int) most(x0, x1) + 2; x++) {
            const f32 px = x + 0.5f - x0, py = y + 0.5f - y0, t = l > 0.0f ? vm_clamp((px * dx + py * dy) / l, 0.0f, 1.0f) : 0.0f;
            const f32 ex = px - t * dx, ey = py - t * dy, a = vm_clamp(wide * 0.5f + 0.5f - sqrtf(ex * ex + ey * ey), 0.0f, 1.0f);
            if (x >= 0 && y >= 0 && x < NW && y < NH) {
                N[y][x] = most(N[y][x], v * a);
            }
        }
    }
}
static void n_round(f32 x, f32 y, f32 r, f32 v, f32 wide, int n)
{
    int i;
    for (i = 0; i < n; i++) {
        const f32 a = i * 2.0f * VM_PI / n, b = (i + 1) * 2.0f * VM_PI / n;
        n_seg(x + r * cosf(a), y + r * sinf(a), x + r * cosf(b), y + r * sinf(b), wide, v);
    }
}
static void n_pad(int x, int y, int w, f32 v)   /* the controller, small, from its big picture */
{
    const Pic* p = get(PIC_DEV + MU_CTL_GC);
    const f32 h = w * AH / (f32) AW;
    int i, k, s, q;
    if (p->px == NULL) {
        return;
    }
    for (k = 0; k < h; k++) {
        for (i = 0; i < w; i++) {
            const int u0 = i * p->w / w, u1 = (i + 1) * p->w / w, v0 = (int) (k * p->h / h), v1 = (int) least((k + 1) * p->h / h, p->h);
            int sum = 0, n = 0;
            for (q = v0; q < v1; q += 2) {
                for (s = u0; s < u1; s += 2) {
                    sum += p->px[((q / 4) * (p->w / 8) + s / 8) * 32 + (q % 4) * 8 + s % 8];
                    n++;
                }
            }
            n_mix(x + i, y + k, 1.0f, n > 0 ? sum / (255.0f * n) * v : 0.0f);
        }
    }
}
static void n_word(const char* s, f32 x, f32 y, f32 w, f32 h, f32 v)   /* filling x, y, w, h, its margins too */
{
    const f32 wide = mk_block_width(s);
    int i, k, q;
    for (k = (int) y; k < y + h; k++) {
        for (i = (int) x; i < x + w; i++) {
            f32 on = 0.0f;
            for (q = 0; q < 16; q++) {
                on += mk_block_at(s, (i + (q % 4 + 0.5f) / 4 - x) / w * wide, (k + (q / 4 + 0.5f) / 4 - y) / h * 20.0f - 2.0f) / 16.0f;
            }
            n_mix(i, k, v, on);
        }
    }
}
static void n_plate(const char* s, int x, int y, int w)
{
    n_fill(x, y, w, 9, 1.0f);
    N[y][x] = N[y][x + w - 1] = N[y + 8][x] = N[y + 8][x + w - 1] = 0.35f;
    n_word(s, (f32) (x + 3), (f32) (y + 2), (f32) (w - 6), 5, 0.0f);
}
static void n_numeral(int i, int x, int y, f32 v)   /* Rumble's own number, 24 by 26, at 7 by 9 */
{
    const HSD_TObj* t = mk_tobj_of(C.pad, 3, 0);
    const DISC_PTR(struct HSD_ImageDesc)* at = t != NULL ? (const void*) t->imagetbl : NULL;
    const HSD_ImageDesc* d = at != NULL ? DP(at[i]) : NULL;
    int a, b, q, s;
    if (d == NULL || d->format != GX_TF_IA4 || d->width < 8 || d->height < 9) {
        return;
    }
    for (b = 0; b < 9; b++) {
        for (a = 0; a < 7; a++) {
            const u8* px = DP(d->image_ptr);
            int sum = 0, n = 0;
            for (q = b * d->height / 9; q < (b + 1) * d->height / 9; q++) {
                for (s = a * d->width / 7; s < (a + 1) * d->width / 7; s++) {
                    sum += px[((q / 4) * ((d->width + 7) / 8) + s / 8) * 32 + (q % 4) * 8 + s % 8] >> 4;
                    n++;
                }
            }
            n_mix(x + a, y + b, v, n > 0 ? sum / (15.0f * n) : 0.0f);
        }
    }
}

static void next_ports(void)
{
    int i;
    n_box(8, 22, 112, 11, 1, 1);
    for (i = 0; i < 4; i++) {
        const int x = 8 + i * 57 / 2, on = i < 2;
        const f32 v = on ? 1.0f : DIM;
        n_round(x + 13, 27.5f, 3.5f, v, 1, 16);
        if (on) {
            n_fill(x + 13, 30, 1, 16, 1);
        }
        n_box(x, 36, 27, 30, v, 1);
        if (on) {
            n_pad(x + 1, 43, 25, 1);
        }
        n_numeral(i, x + 18, 23, on ? 1.0f : 0.48f);
    }
    n_box(8, 69, 112, 18, DIM, 1);
    for (i = 0; i < 3; i++) {
        n_pad(14 + i * 25, 71, 20, 0.6f);
    }
    n_box(8, 89, 112, 8, DIM, 1);
    n_fill(98, 91, 18, 4, DIM);
}
static void next_mapping(void)
{
    int s, i;
    n_box(41, 21, 46, 76, 1, 2);
    n_pad(43, 30, 42, 1);
    n_fill(63, 22, 1, 9, 1);
    n_round(53, 76, 7, 1, 1, 24);
    n_word("A", 50, 73, 6, 6, 1);
    n_round(76, 76, 7, 1, 1, 24);
    n_word("B", 73, 73, 6, 6, 1);
    n_fill(62, 76, 5, 1, 1);
    for (s = 0; s < 2; s++) {
        const int x = s ? 89 : 7;
        n_box(x, 26, 32, 71, 1, 1);
        for (i = 1; i < 7; i++) {
            n_fill(x + 1, 26 + i * 10, 30, 1, DIM);
        }
        n_fill(x + (s ? 20 : 11), 27, 1, 69, DIM);
        for (i = 0; i < 7; i++) {
            n_fill(s ? x + 22 : x + 2, 29 + i * 10, 8, 4, i == 1 ? 1.0f : DIM);
        }
    }
}
static void next_phob(void)
{
    int s, i;
    for (s = 0; s < 2; s++) {
        const int x = s ? 98 : 22, on = !s;
        const f32 v = on ? 1.0f : DIM;
        n_box(x - 17, 24, 34, 72, DIM, 1);
        n_round((f32) x, 48, 14, v, 1.5f, 8);
        for (i = 0; i < 16; i++) {
            const f32 a = i * VM_PI / 8;
            n_seg(x + 14 * cosf(a), 48 - 14 * sinf(a), x + 14 * cosf(a), 48 - 14 * sinf(a), i % 2 ? 1.2f : 2.4f, v);
        }
        n_round((f32) (x + (on ? 7 : 0)), on ? 41 : 48, 4, v, 1.5f, 20);
        n_box(x - 17, 74, 34, 11, v, 1);
        n_box(x - 17, 85, 34, 11, DIM, 1);
    }
    n_pad(43, 34, 34, 1);
    n_box(43, 74, 34, 22, DIM, 1);
}
static void next_shortcuts(void)
{
    int s, i, y;
    for (s = 0; s < 2; s++) {
        const int x = s ? 66 : 8;
        n_box(x, 23, 54, 73, 1, 1);
        n_pad(x + 2, 40, 24, 1);
        n_fill(x + 14, 29, 1, 12, 1);
        n_fill(x + 14, 29, 26, 1, 1);
        n_fill(x + 40, 29, 1, s ? 12 : 10, 1);
        n_fill(x + 1, 74, 52, 1, DIM);
        n_fill(x + 1, 85, 52, 1, DIM);
        n_fill(x + 38, 85, 1, 10, DIM);
        n_plate("ON", x + 40, 86, 13);
        n_fill(x + 4, 78, 40, 3, DIM);
    }
    n_box(35, 39, 24, 18, 1, 1);
    n_fill(39, 43, 16, 4, 1);
    n_fill(39, 49, 16, 4, DIM);
    n_box(93, 45, 25, 12, 1, 1);
    n_fill(108, 34, 1, 18, 1);
    for (y = 0; y < 7; y++) {
        for (i = 0; i < 8 - (y < 3 ? (3 - y) * 8 / 3 : (y - 3) * 2); i++) {
            n_put(109 + i, 34 + y, 1);
        }
    }
}

HSD_ImageDesc* mc_next_picture(int sec, const HSD_ImageDesc* own)   /* own: Screen Display's, for its frame and icons */
{
    static void (*const page[S_COUNT])(void) = { next_ports, next_mapping, next_phob, NULL, next_shortcuts };
    HSD_ImageDesc* d = &D.nexts[sec];
    const u8* from;
    int x, y;
    if (page[sec] == NULL || own == NULL || own->format != GX_TF_I4 || own->width != NW || own->height != NH) {
        return NULL;
    }
    if (D.nexts_ready >> sec & 1) {
        return d;
    }
    D.nexts_ready |= 1 << sec;
    from = DP(own->image_ptr);
    memset(N, 0, sizeof N);
    page[sec]();
    memcpy(D.next[sec], from, sizeof D.next[sec]);
    for (y = 18; y < 98; y++) {
        for (x = 6; x < 122; x++) {
            u8* b = &D.next[sec][((y / 8) * (NW / 8) + x / 8) * 32 + (y % 8) * 4 + (x % 8) / 2];
            const int v = (int) (vm_clamp(N[y][x], 0.0f, 1.0f) * 15.0f + 0.5f);
            *b = x % 2 == 0 ? (u8) ((*b & 15) | v << 4) : (u8) ((*b & 0xF0) | v);
        }
    }
    memset(d, 0, sizeof *d);
    DISC_SET(d->image_ptr, D.next[sec]);
    d->width = NW;
    d->height = NH;
    d->format = GX_TF_I4;
    return d;
}
