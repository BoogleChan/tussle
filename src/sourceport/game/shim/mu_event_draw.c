/* Training CE's event menu: the page (docs/event-menu-2026-12-24.md). Six tabs, a list or the roster's stock icons, and at
 * the right Screen Display's television over Rumble's controller and table. Its places, colours and timings are the agreed
 * mockup's (tools/melee_mockup/examples/event-menu/mockup.js), in its 640 by 480. SPDX-License-Identifier: GPL-2.0-or-later */
#include <math.h>
#include <string.h>
#include <dolphin/gx.h>
#include <dolphin/os.h>
#include <sysdolphin/baselib/cobj.h>
#include <sysdolphin/baselib/gobj.h>
#include <sysdolphin/baselib/jobj.h>
#include <sysdolphin/baselib/tobj.h>
#include <mu_native.h>
#include <mu_event_demos.h>
#include <mu_event_words.h>
#include <mu_tmce_ess.h>
#include "mu_event_menu.h"
#include "mu_menu_kit.h"

const MeRgb me_white = { 1.0f, 1.0f, 1.0f };
const MeRgb me_line_color = { 130.0f / 255.0f, 168.0f / 255.0f, 214.0f / 255.0f };
static const MeRgb gold = { 128.0f / 255.0f, 84.0f / 255.0f, 0.0f }, cream = { 1.0f, 1.0f, 204.0f / 255.0f }, bezel = { 0.76f, 0.83f, 0.83f };
static const MeRgb deep = { 0.012f, 0.012f, 0.05f }, black = { 0.0f, 0.0f, 0.0f }, ink = { 0.1f, 0.13f, 0.13f }, pale = { 0.8f, 0.8f, 0.8f };

enum { WORD_W = 160, WORD_H = 32 };

static struct {
    _Alignas(32) u8 word[ME_TABS][WORD_W * WORD_H / 2];
    const HSD_ImageDesc *edge, *sample, *arrow[4];
    HSD_Tlut arrow_colors[4];
    int ready;                       /* 1 made, -1 this disc's pictures aren't the ones expected */
    f32 kx, x0, ky, y0, z;           /* the map */
    f32 sx, sy;                      /* the picture's pixels to one of the page's */
} D;

MU_EXCLUSIONS(event_draw, MU_EXCLUDE(D))

/* ---- flat pieces ---- */

void me_map(f32 kx, f32 x0, f32 ky, f32 y0, f32 z)
{
    D.kx = kx;
    D.x0 = x0;
    D.ky = ky;
    D.y0 = y0;
    D.z = z;
}
void me_map_page(void) { me_map(ME_U, -320.0f * ME_U, -ME_U, 240.0f * ME_U, ME_Z); }

void me_screen(f32* x, f32* y)
{
    *x = 320.0f + (*x - 320.0f) * D.sx;
    *y = 240.0f + (*y - 240.0f) * D.sy;
}

MeRgb me_rgb(f32 r, f32 g, f32 b)
{
    MeRgb c;
    c.r = r;
    c.g = g;
    c.b = b;
    return c;
}
MeRgb me_times(MeRgb c, f32 k) { return me_rgb(c.r * k, c.g * k, c.b * k); }

static f32 clamp(f32 v) { return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; }
static u8 byte(f32 v) { return (u8) (255.0f * clamp(v) + 0.5f); }

void me_tint(MeRgb c, f32 a) { mk_color4(byte(c.r), byte(c.g), byte(c.b), byte(a)); }

void me_poly(const f32 (*p)[2], int n, MeRgb c, f32 a)
{
    const u8 r = byte(c.r), g = byte(c.g), b = byte(c.b), q = byte(a);
    int i;
    if (q == 0) {
        return;
    }
    mk_flat(MK_SHAPES, 0.0f);
    GXBegin(GX_TRIANGLEFAN, GX_VTXFMT0, (u16) n);
    for (i = 0; i < n; i++) {
        GXPosition3f32(p[i][0] * D.kx + D.x0, p[i][1] * D.ky + D.y0, D.z);
        GXColor4u8(r, g, b, q);
    }
    GXEnd();
}

void me_box(f32 x0, f32 y0, f32 x1, f32 y1, MeRgb c, f32 a)
{
    const f32 p[4][2] = { { x0, y0 }, { x1, y0 }, { x1, y1 }, { x0, y1 } };
    me_poly(p, 4, c, a);
}

void me_line(const f32 (*p)[2], int n, f32 wide, MeRgb c, f32 a)   /* its ends go on by half its width: corners are whole */
{
    for (; n > 1; n--, p++) {
        const f32 dx = p[1][0] - p[0][0], dy = p[1][1] - p[0][1], d = sqrtf(dx * dx + dy * dy), k = d > 0.0f ? wide * 0.5f / d : 0.0f;
        const f32 ex = dx * k, ey = dy * k;
        const f32 q[4][2] = { { p[0][0] - ey - ex, p[0][1] + ex - ey }, { p[1][0] - ey + ex, p[1][1] + ex + ey },
                              { p[1][0] + ey + ex, p[1][1] - ex + ey }, { p[0][0] + ey - ex, p[0][1] - ex - ey } };
        me_poly(q, 4, c, a);
    }
}

static void across(f32 x0, f32 x1, f32 y, f32 wide, MeRgb c, f32 a)
{
    const f32 p[2][2] = { { x0, y }, { x1, y } };
    me_line(p, 2, wide, c, a);
}

static void ring(f32 x0, f32 y0, f32 x1, f32 y1, f32 wide, MeRgb c, f32 a)
{
    const f32 p[5][2] = { { x0, y0 }, { x1, y0 }, { x1, y1 }, { x0, y1 }, { x0, y0 } };
    me_line(p, 5, wide, c, a);
}

void me_quad(f32 x0, f32 y0, f32 x1, f32 y1, f32 u0, f32 v0, f32 u1, f32 v1)
{
    mk_quad(x0 * D.kx + D.x0, y0 * D.ky + D.y0, x1 * D.kx + D.x0, y1 * D.ky + D.y0, D.z, u0, v0, u1, v1);
}

f32 me_text(const char* s, f32 x, f32 y, f32 k, int al, f32 w, MeRgb c, f32 a)
{
    f32 wide = mk_line_width(s) * k;
    wide = w > 0.0f && wide > w ? w : wide;
    if (a > 0.002f && s[0] != 0) {
        mk_flat(MK_LETTERS, 0.0f);
        me_tint(c, a);
        mk_text(s, (x - (al == 1 ? wide * 0.5f : al == 2 ? wide : 0.0f) - 320.0f) * ME_U, (240.0f - y) * ME_U, ME_Z,
                w > 0.0f ? w * ME_U : 1000.0f, k * ME_U / 0.0521f, 0);
    }
    return wide;
}

static f32 opening(int age, f32 from) { return clamp((age - from) / 5.0f); }

/* ---- the tabs, in the shape of the panel's own title tab ---- */

static const f32 tab_wide[ME_TABS] = { 52.0f, 90.0f, 72.0f, 80.0f, 104.0f, 98.0f };
enum { TY0 = 85, TY1 = 106 };

static f32 tab_x(int i)
{
    f32 x = 92.0f;
    while (i-- > 0) {
        x += tab_wide[i] - 7.0f;
    }
    return x;
}

static void tab(int i, f32 on)
{
    const f32 x0 = tab_x(i), x1 = x0 + tab_wide[i], slant = 11.0f, h = 13.6f;
    const int chosen = i == E.tab;
    const f32 g = chosen ? clamp(E.tab_at / 5.0f) : i == E.old_tab ? clamp(1.0f - E.tab_at / 5.0f) : 0.0f, v = 0.5f + 0.5f * g;
    const f32 p[4][2] = { { x0, TY1 }, { x0 + slant, TY0 }, { x1, TY0 }, { x1 - slant, TY1 } };
    f32 w = me_words[i].wide * h / 28.0f * 1.02f, m = (x0 + x1) * 0.5f - (chosen ? 4.0f : 0.0f);
    int k;
    w = w < tab_wide[i] - 22.0f ? w : tab_wide[i] - 22.0f;
    me_poly(p, 4, me_rgb(0.10f + 0.10f * g, 0.11f + 0.13f * g, 0.36f + 0.30f * g), (0.72f + 0.2f * g) * on);
    for (k = 0; g > 0.0f && k < 3; k++) {   /* the title tab's three strokes */
        const f32 x = x1 - 5.0f - k * 4.2f, q[2][2] = { { x - slant + 1.0f, TY1 - 1.0f }, { x - 1.0f, TY0 + 1.0f } };
        me_line(q, 2, 1.2f, me_rgb(0.36f, 0.42f, 0.95f), 0.8f * g * on);
    }
    me_line(p, 4, 1.3f + 0.5f * g, me_rgb(0.30f + 0.22f * g, 0.36f + 0.28f * g, 0.80f + 0.2f * g), on);
    mk_flat(MK_LETTERS, 0.0f);
    mk_texture(D.word[i], WORD_W, WORD_H, GX_TF_I4);
    me_tint(me_rgb(v, v, v), on);
    me_quad(m - w * 0.5f, 96.6f - h * 0.5f, m + w * 0.5f, 96.6f + h * 0.5f, 0.0f, 0.0f, me_words[i].wide / (f32) WORD_W, 28.0f / WORD_H);
}

static void trigger(int right, f32 x, int since, f32 on)   /* pressed, it lights and goes down */
{
    const f32 g = since < 8 ? 1.0f - since / 8.0f : 0.0f, y = 95.5f + (since < 4 ? 1.5f : 0.0f), s = right ? -1.0f : 1.0f;
    const f32 p[5][2] = { { x - 11.0f * s, y + 8.0f }, { x - 11.0f * s, y - 3.0f }, { x - 6.0f * s, y - 8.0f }, { x + 11.0f * s, y - 8.0f }, { x + 11.0f * s, y + 8.0f } };
    me_poly(p, 5, me_rgb(0.42f + 0.5f * g, 0.42f + 0.5f * g, 0.46f + 0.46f * g), on);
    me_text(right ? "R" : "L", x, y, 0.56f, 1, 0.0f, g > 0.5f ? me_rgb(0.1f, 0.1f, 0.1f) : me_white, on);
}

static void tabs(void)
{
    const f32 on = E.out ? clamp(1.0f - E.out / 10.0f) : clamp(E.at / 10.0f), a = tab_x(E.tab), b = a + tab_wide[E.tab] - 11.0f;
    const MeRgb blue = { 0.42f, 0.5f, 0.96f };
    int i;
    for (i = ME_TABS - 1; i >= 0; i--) {
        if (i != E.tab) {
            tab(i, on);
        }
    }
    across(66.0f, a, TY1, 1.8f, blue, on);
    across(b, 584.0f, TY1, 1.8f, blue, on);
    tab(E.tab, on);
    trigger(0, 77.0f, E.since_l, on);
    trigger(1, 566.0f, E.since_r, on);
}

/* ---- the list: the event table's lines, one row an event ---- */

#define LX0 74.0f
#define LX1 354.0f
#define LY0 116.0f
#define CELL_H 25.0f
#define UNDER (LY0 + 3.0f * CELL_H + 25.0f)
#define ROW_H 28.0f

static void first_line(const char* s, char* to, int max)
{
    int i;
    for (i = 0; s != NULL && s[i] != 0 && s[i] != '\n' && i < max - 1; i++) {
        to[i] = s[i];
    }
    to[i] = 0;
}

static void cell(int i, f32 open, f32* q)
{
    const f32 w = (LX1 - LX0) / 9.0f, m = LY0 + i / 9 * CELL_H + CELL_H * 0.5f;
    q[0] = LX0 + i % 9 * w;
    q[1] = m - CELL_H * 0.5f * open;
    q[2] = q[0] + w;
    q[3] = m + CELL_H * 0.5f * open;
}

/* The Characters tab: the whole roster's stock icons in the select's order, those with nothing of their own grey. The cursor
 * is gold where it is, as in every list. */
static void fighters(int age, int shut)
{
    const f32 o = shut ? clamp(1.0f - age / 5.0f) : opening(age, 5.0f);
    const char* name = me_who[E.fig].name;
    char against[48];
    f32 q[4], y, x;
    int i;
    if (o <= 0.0f) {
        return;
    }
    for (i = 0; i < (int) ARRAY_SIZE(me_who); i++) {
        const int chosen = i == E.fig, on = me_has(i) > 0;
        const f32 k = chosen ? 11.5f : 10.0f;
        f32 mx, my;
        MeRgb c = deep;
        cell(i, o, q);
        mx = (q[0] + q[2]) * 0.5f;
        my = (q[1] + q[3]) * 0.5f;
        if (chosen && E.into) {
            c = me_rgb(0.20f, 0.27f, 0.72f);
        } else if (chosen) {
            const f32 p = 1.25f + 0.15f * cosf(E.fig_at % 100 / 50.0f * 3.1415927f), f = 0.4f * clamp(1.0f - E.fig_at / 10.0f);
            c = me_rgb(gold.r * p + f, gold.g * p + f, gold.b * p + f);
        }
        me_box(q[0], q[1], q[2], q[3], c, chosen ? 1.0f : 0.78f);
        ring(q[0], q[1], q[2], q[3], 1.4f, me_times(me_line_color, 0.55f), 1.0f);
        me_icon(me_who[i].character, !on, mx - k, my - k * o, mx + k, my + k * o, on ? 1.0f : 0.42f);
    }
    if (o < 1.0f) {
        return;
    }
    cell(E.fig, 1.0f, q);
    ring(q[0], q[1], q[2], q[3], E.into ? 1.6f : 2.6f, E.into ? me_line_color : me_white, 1.0f);
    y = LY0 + 3.0f * CELL_H + 13.0f;
    x = LX0 + 4.0f + me_text(name, LX0 + 4.0f, y, 0.6f, 0, 0.0f, me_rgb(0.9f, 0.9f, 0.9f), 1.0f);
    across(x + 12.0f, LX1, y + 1.0f, 1.0f, me_line_color, 0.5f);
    if (me_who[E.fig].all > me_who[E.fig].own) {
        y = UNDER + me_who[E.fig].own * ROW_H + 13.0f;
        strcpy(against, "Against ");
        strcat(against, name);
        x = LX0 + 4.0f + me_text(against, LX0 + 4.0f, y, 0.54f, 0, 0.0f, me_line_color, 1.0f);
        across(x + 10.0f, LX1, y + 1.0f, 1.0f, me_line_color, 0.5f);
    }
}

static void list(int which, int age, int shut)   /* rows open one after another, 5 frames each, along their height */
{
    const int chars = which == TAB_CHARS, n = me_rows(which);
    const f32 top = chars ? UNDER : LY0;
    int i;
    if (chars) {
        fighters(age, shut);
    }
    for (i = 0; i < n; i++) {
        const f32 o = shut ? clamp(1.0f - age / 5.0f) : opening(age, 5.0f + i * 1.5f);
        const MeEvent* e = &me_events[me_event_at(which, i)];
        const int chosen = !shut && i == E.row && !me_icons();
        const f32 m = top + i * ROW_H + ROW_H * 0.5f + (chars && i >= me_who[E.fig].own ? 26.0f : 0.0f), y0 = m - ROW_H * 0.5f * o, y1 = m + ROW_H * 0.5f * o;
        const f32 l[2][2] = { { LX0, y0 }, { LX0, y1 } }, r[2][2] = { { LX1, y0 }, { LX1, y1 } };
        char name[64];
        if (o <= 0.0f) {
            continue;
        }
        me_box(LX0, y0, LX1, y1, deep, 0.78f);
        if (chosen) {
            const f32 f = E.row_at < 10 ? 0.5f * (1.0f - E.row_at / 10.0f) : 0.0f, p = 0.88f + 0.12f * cosf(E.row_at % 100 / 100.0f * 6.2831853f);
            me_box(LX0, y0, LX1, y1, me_rgb(gold.r * p + f, gold.g * p + f, gold.b * p + f), 1.0f);
        }
        across(LX0, LX1, y0, 1.6f, me_line_color, 1.0f);
        across(LX0, LX1, y1, 1.6f, me_line_color, 1.0f);
        me_line(l, 2, 2.6f, me_line_color, 1.0f);
        me_line(r, 2, 2.6f, me_line_color, 1.0f);
        if (o < 1.0f) {
            continue;
        }
        first_line(tmce_eventMenu_GetEventName(e->page, e->event), name, sizeof name);
        me_text(name, LX0 + 12.0f, m, 0.62f, 0, e->many ? 212.0f : 260.0f, chosen ? me_white : me_rgb(0.84f, 0.84f, 0.84f), 1.0f);
        if (e->many) {
            me_text("1-4P", LX1 - 8.0f, m, 0.44f, 2, 0.0f, chosen ? me_white : me_rgb(0.62f, 0.72f, 0.88f), 1.0f);
        }
    }
    if (which == TAB_LAB && !shut && age > 12) {   /* one event, with everything in it: what its own menu offers */
        const f32 y = top + ROW_H + 22.0f, a = clamp((age - 12) / 5.0f);
        me_text("In the Lab", LX0 + 4.0f, y, 0.54f, 0, 0.0f, me_line_color, a);
        across(LX0 + 84.0f, LX1, y + 1.0f, 1.0f, me_line_color, 0.5f * a);
        for (i = 0; i < (int) ARRAY_SIZE(me_in_lab); i++) {
            const f32 on = clamp((age - 13 - i * 1.5f) / 5.0f), at = y + 23.0f + i * 24.0f;
            const f32 p[3][2] = { { LX0 + 8.0f, at - 4.0f }, { LX0 + 14.0f, at }, { LX0 + 8.0f, at + 4.0f } };
            me_poly(p, 3, me_line_color, on);
            me_text(me_in_lab[i], LX0 + 24.0f, at, 0.52f, 0, 276.0f, me_rgb(0.9f, 0.9f, 0.9f), on);
        }
    }
}

/* ---- the right side, as Melee's two pages that show a picture and a controller are made ---- */

#define TV_X0 394.0f
#define TV_X1 586.0f
#define TV_Y0 113.0f
#define TV_Y1 271.0f

static f32 wide_now;   /* the television opens to its width */
static f32 mx(f32 x) { return TV_X1 - (TV_X1 - x) * wide_now; }

static void picture(const HSD_ImageDesc* d, f32 x0, f32 y0, f32 x1, f32 y1, f32 u0, f32 v0, f32 u1, f32 v1, MeRgb c)
{
    mk_flat(MK_PICTURES, 0.0f);
    mk_image(d);
    me_tint(c, 1.0f);
    me_quad(x0, y0, x1, y1, u0, v0, u1, v1);
}

static void strip(f32 x0, f32 y0, f32 x1, f32 y1)   /* the black one under the picture, its ends round */
{
    enum { ARC = 8 };
    const f32 r = 7.5f;
    f32 p[4 * ARC + 1][2];
    int i;
    for (i = 0; i < 4 * ARC; i++) {
        const int c = i / ARC;
        const f32 a = (c + i % ARC / (f32) (ARC - 1)) * 1.5707963f;
        p[i][0] = mx((c == 0 || c == 3 ? x1 - r : x0 + r) + r * cosf(a));
        p[i][1] = (c < 2 ? y0 + r : y1 - r) - r * sinf(a);
    }
    p[4 * ARC][0] = p[0][0];
    p[4 * ARC][1] = p[0][1];
    me_poly(p, 4 * ARC, black, 1.0f);
    me_line(p, 4 * ARC + 1, 1.25f, pale, 1.0f);
}

void me_television_box(f32* box)   /* the picture: a little past the bezel's opening, which goes over it */
{
    box[0] = TV_X0 + 6.0f;
    box[1] = TV_Y0 + 14.0f;
    box[2] = TV_X1 - 6.5f;
    box[3] = TV_Y0 + 121.5f;
    me_screen(&box[0], &box[1]);
    me_screen(&box[2], &box[3]);
}

static void television(void)   /* Screen Display's (MenMainConDf_Top), its right side the left one turned round */
{
    const MeClip* clip = me_clip_of(E.shown);
    const f32 s = 9.6f, x0 = TV_X0 + 4.0f, x1 = TV_X1 - 4.0f, y0 = TV_Y0 + 4.0f, y1 = y0 + 128.0f, m = (x0 + x1) * 0.5f;
    const f32 w = 1.51f * s, h = 3.38f * s, rows[3][4] = { { y0, y0 + h, 1.0f, 0.06f }, { y0 + h, y1 - h, 0.06f, 0.06f }, { y1 - h, y1, 0.06f, 1.0f } };
    int i, k;
    wide_now = E.out ? clamp(1.0f - E.out / 5.0f) : clamp((E.at - 10) / 5.0f);
    if (wide_now <= 0.0f) {
        return;
    }
    me_box(mx(x0 + 3.0f), y0 + 3.0f, mx(x1 - 3.0f), y1 - 3.0f, black, 1.0f);
    if (wide_now >= 1.0f && E.win > 0) {
        me_clip_draw();
    }
    for (i = 0; i < 2; i++) {
        const f32 a = mx(i ? x1 : x0), b = mx(i ? x1 - w : x0 + w), c = mx(m);
        for (k = 0; k < 3; k++) {
            picture(D.edge, a, rows[k][0], b, rows[k][1], 0.0f, rows[k][2], 0.89f, rows[k][3], bezel);
            if (k != 1) {
                picture(D.edge, b, rows[k][0], c, rows[k][1], 0.89f, rows[k][2], 0.89f, rows[k][3], bezel);
            }
        }
    }
    picture(D.sample, mx(x0 + 1.89f * s), y0 + 0.21f * s, mx(x0 + 7.89f * s), y0 + 0.85f * s, 0.0f, 0.0f, 1.0f, 1.0f, ink);
    if (clip->rate < 1.0f) {
        const f32 h_ = 5.4f * 0.8f * ME_U, right = mx(x1 - 1.9f * s), wide = mk_block_width("SLOWED") * h_ / 16.0f * wide_now;
        mk_flat(MK_LETTERS, 0.0f);
        me_tint(ink, 1.0f);
        mk_block_word("SLOWED", (right - 320.0f) * ME_U - wide, (240.0f - y0 - 1.7f - 2.7f) * ME_U, ME_Z, h_, wide, 0);
    }
    strip(x0 + 0.6f, y1 + 4.1f, x1 - 0.6f, y1 + 20.9f);
    ring(mx(TV_X0), TV_Y0, TV_X1, TV_Y1, 1.5f, cream, 1.0f);
    if (wide_now >= 1.0f) {
        const int f = me_clip_frame(E.shown, E.demo);
        for (i = 0; i + 1 < clip->says && clip->say[i + 1].t <= f; i++) {
        }
        me_text(clip->say[i].text, m, y1 + 12.5f, 0.46f, 1, 166.0f, pale, 1.0f);
    }
}

static void icons(const signed char* who, int n, f32 x, f32 y)
{
    int i;
    for (i = 0; i < n; i++) {
        const f32 x0 = x + i % 6 * 14.2f, y0 = y + i / 6 * 14.4f;
        me_icon(who[i], 0, x0, y0, x0 + 13.6f, y0 + 13.6f, 1.0f);
    }
}

static void arrow(int i, f32 x0, f32 y0, f32 x1, f32 y1, f32 u)
{
    const HSD_ImageDesc* d = D.arrow[i];
    const HSD_Tlut* pal = &D.arrow_colors[i];
    GXTlutObj lut;
    GXTexObj t;
    mk_flat(MK_PICTURES, 0.0f);
    GXInitTlutObj(&lut, pal->lut, pal->fmt, pal->n_entries);
    GXLoadTlut(&lut, GX_TLUT0);
    GXInitTexObjCI(&t, DP(d->image_ptr), d->width, d->height, (GXTexFmt) d->format, GX_CLAMP, GX_CLAMP, GX_FALSE, GX_TLUT0);
    GXLoadTexObj(&t, GX_TEXMAP0);
    me_tint(me_white, 1.0f);
    me_quad(x0, y0, x1, y1, u, 0.0f, 1.0f, 1.0f);
}

static void under(void)   /* Rumble's (MenMainConVi_Top): the boxes come up out of the floor in 5 frames */
{
    const MeEvent* e = &me_events[E.shown.event];
    const f32 o = E.out ? clamp(1.0f - E.out / 5.0f) : opening(E.at, 5.0f), l = TV_X0, mid = 487.0f, t = 493.0f, r = TV_X1, y1 = 356.0f, y0 = y1 - 80.0f * o;
    const int own = E.shown.who >= 0 && me_who[E.shown.who].all > 0 && me_event_at(TAB_CHARS, 0) >= 0;
    const signed char* players = e->players;
    int n_players = e->n_players, n = e->many ? 4 : 1, i;
    signed char one;
    f32 x, half = y0 + 47.0f, cx = (l + mid) * 0.5f;
    if (o <= 0.0f) {
        return;
    }
    me_box(l, y0, mid, y1, black, 0.55f);
    me_box(t, y0, r, y1, black, 0.55f);
    ring(l, y0, mid, y1, 1.5f, cream, 1.0f);
    ring(t, y0, r, y1, 1.5f, cream, 1.0f);
    if (o < 1.0f) {
        return;
    }
    me_pad(cx - 43.0f, y0 + 7.0f, cx + 43.0f, y0 + 63.0f, E.played.lit, E.played.stick, E.played.c);
    x = cx - (n == 1 ? 31.0f : 91.0f) * 0.5f;
    for (i = 0; i < n; i++) {   /* its arrow and P1 to P4: who can play at once */
        const f32 w = i ? 20.0f : 31.0f;
        arrow(i, x, y1 - 5.0f, x + w, y1 + 5.0f, i ? 0.36f : 0.0f);
        x += w;
    }
    for (i = 0; own && i < me_who[E.shown.who].own; i++) {   /* a fighter's own: them alone */
        if (me_who[E.shown.who].event[i] == E.shown.event) {
            one = me_who[E.shown.who].character;
            players = &one;
            n_players = 1;
        }
    }
    across(t, r, half, 1.5f, cream, 1.0f);
    me_tag(ME_TAG_HMN, t + 2.0f, y0 + 2.0f, t + 36.0f, y0 + 15.2f);
    if (n_players > 0) {
        icons(players, n_players, t + 4.0f, y0 + 17.0f + (n_players > 6 ? 0.0f : 6.0f));
    } else {
        me_text("Any fighter", (t + r) * 0.5f, y0 + 30.0f, 0.46f, 1, 84.0f, pale, 1.0f);
    }
    me_tag(e->n_cpus > 0 || e->any_cpu ? ME_TAG_CPU : ME_TAG_NA, t + 2.0f, half + 2.0f, t + 36.0f, half + 15.2f);
    if (e->n_cpus > 0) {
        icons(e->cpus, e->n_cpus, t + 4.0f, half + 16.5f);
    } else if (e->any_cpu) {
        me_text("Any fighter", (t + r) * 0.5f, half + 23.0f, 0.46f, 1, 84.0f, pale, 1.0f);
    }
}

/* ---- the bottom: what it is, the best score, Y and X ---- */

static void button(const char* letter, const char* says, f32 y, f32 a)
{
    f32 p[20][2];
    int i;
    for (i = 0; i < 20; i++) {
        p[i][0] = 65.0f + 8.0f * cosf(i * 0.31415927f);
        p[i][1] = y + 8.0f * sinf(i * 0.31415927f);
    }
    me_poly(p, 20, me_rgb(0.55f, 0.55f, 0.6f), a);
    me_text(letter, 65.0f, y, 0.44f, 1, 0.0f, me_rgb(0.9f, 0.9f, 0.9f), a);
    me_text(says, 77.0f, y, 0.42f, 0, 50.0f, me_rgb(0.9f, 0.9f, 0.9f), a);
}

static void bottom(void)
{
    const MeEvent* e = &me_events[me_event_at(E.tab, E.row)];
    const f32 a = E.out ? clamp(1.0f - E.out / 6.0f) : clamp((E.at - 12) / 6.0f);
    const char* s = tmce_eventMenu_GetEventDescription(e->page, e->event);
    char line[96];
    int i;
    if (a <= 0.0f) {
        return;
    }
    if (me_icons()) {
        me_text("Press A to choose one of", 147.0f, 401.0f, 0.58f, 0, 348.0f, pale, a);
        strcpy(line, me_who[E.fig].name);
        strcat(line, "'s events.");
        me_text(line, 147.0f, 420.0f, 0.58f, 0, 348.0f, pale, a);
    } else {
        for (i = 0; i < 2 && s != NULL && *s != 0; i++) {
            first_line(s, line, sizeof line);
            me_text(line, 147.0f, 401.0f + i * 19.0f, 0.58f, 0, 348.0f, pale, a);
            s = strchr(s, '\n');
            s = s != NULL ? s + 1 : NULL;
        }
    }
    me_text(me_icons() ? "-" : E.score, 402.0f, 377.5f, 0.56f, 2, 0.0f, me_rgb(0.06f, 0.06f, 0.06f), a);
    button("Y", "Displays", 397.0f, a);
    button("X", "Help", 417.0f, a);
    first_line(tmce_eventMenu_GetTMVersLong(), line, sizeof line);
    me_text(line, 580.0f, 66.0f, 0.42f, 2, 122.0f, me_rgb(0.55f, 1.0f, 0.45f), a);
}

void me_draw(HSD_GObj* gobj, intptr_t pass)
{
    f32 p[7];
    (void) gobj;
    if (pass != 2 || !E.on) {
        return;
    }
    HSD_CObjEndCurrent();   /* the frame, before what stands in it */
    mk_start();
    GXGetProjectionv(p);
    D.sx = 320.0f * ME_U * p[1] / (51.0f - ME_Z);
    D.sy = 240.0f * ME_U * p[3] / (51.0f - ME_Z);
    me_map_page();
    if (E.at >= 10 && E.out < 5 && E.bar != NULL) {
        mk_show(E.bar, 0.0f, 0.0f);
    }
    tabs();
    if (E.out) {
        list(E.tab, E.out, 1);
    } else if (E.tab_at < 5 && E.old_tab != E.tab) {
        list(E.old_tab, E.tab_at, 1);
    } else {
        list(E.tab, E.at < 60 && E.tab_at > 60 ? E.at - 12 : E.tab_at, 0);
    }
    television();
    under();
    bottom();
    mk_models();
}

/* ---- the pictures ---- */

static int grey(const HSD_ImageDesc* d, int x, int y)
{
    const u8 b = ((const u8*) DP(d->image_ptr))[((y / 8) * ((d->width + 7) / 8) + x / 8) * 32 + (y % 8) * 4 + (x % 8) / 2];
    return x % 2 == 0 ? b >> 4 : b & 15;
}

static u32 digest(const HSD_ImageDesc* d)
{
    u32 h = 2166136261u;
    int x, y;
    for (y = 0; y < d->height; y++) {
        for (x = 0; x < d->width; x++) {
            h = (h ^ (u32) grey(d, x, y)) * 16777619u;
        }
    }
    return h;
}

static int words(HSD_JObj* panel)   /* the tabs', letter by letter out of the panel's titles */
{
    const HSD_ImageDesc* pic[ARRAY_SIZE(me_word_pics)];
    int i, k, x;
    for (i = 0; i < (int) ARRAY_SIZE(me_word_pics); i++) {
        const HSD_TObj* t = mk_tobj_of(panel, me_word_pics[i].joint, 0);
        const DISC_PTR(struct HSD_ImageDesc)* at = t != NULL ? (const void*) t->imagetbl : NULL;
        pic[i] = at != NULL ? DP(at[me_word_pics[i].at]) : NULL;
        if (pic[i] == NULL || DP(pic[i]->image_ptr) == NULL || pic[i]->format != GX_TF_I4 || pic[i]->width > 256 || pic[i]->height > 64 ||
            digest(pic[i]) != me_word_pics[i].hash)
        {
            return 0;
        }
    }
    for (i = 0; i < ME_TABS; i++) {
        for (k = 0; k < me_words[i].runs; k++) {
            const MeRun* r = &me_word_runs[me_words[i].first + k];
            for (x = 0; x < r->n; x++) {
                const int v = r->pic == 255 ? r->sx : (grey(pic[r->pic], r->sx + x, r->sy) * r->k + 7) / 15, dx = r->dx + x, dy = r->dy;
                u8* b = &D.word[i][((dy / 8) * (WORD_W / 8) + dx / 8) * 32 + (dy % 8) * 4 + (dx % 8) / 2];
                if (v > (dx % 2 == 0 ? *b >> 4 : *b & 15)) {
                    *b = dx % 2 == 0 ? (u8) ((*b & 0x0F) | v << 4) : (u8) ((*b & 0xF0) | v);
                }
            }
        }
    }
    return 1;
}

int me_draw_open(void)
{
    static const char* const panel[4] = MK_MODEL("MenMainPanel_Top");
    static const char* const display[4] = MK_MODEL("MenMainConDf_Top");
    static const char* const rumble[4] = MK_MODEL("MenMainConVi_Top");
    HSD_JObj *p, *d, *r;
    int i, ok;
    if (D.ready < 0 || !mk_letters()) {
        return 0;
    }
    p = D.ready == 0 ? mk_load(panel) : NULL;
    d = mk_load(display);   /* these two's pictures stay where the menu's file is: found again each time */
    r = mk_load(rumble);
    ok = d != NULL && r != NULL && (D.ready > 0 || (p != NULL && words(p)));
    if (ok) {
        D.edge = mk_image_of(d, 4, 1);
        D.sample = mk_image_of(d, 4, 3);
        ok = D.edge != NULL && D.sample != NULL;
        for (i = 0; i < 4; i++) {
            const HSD_TObj* t = mk_tobj_of(r, 22 - i, 0);
            ok &= t != NULL && t->imagedesc != NULL && t->tlut != NULL;
            if (ok) {
                D.arrow[i] = t->imagedesc;
                D.arrow_colors[i] = *t->tlut;
            }
        }
    }
    if (p != NULL) {
        HSD_JObjRemoveAll(p);
    }
    if (d != NULL) {
        HSD_JObjRemoveAll(d);
    }
    if (r != NULL) {
        HSD_JObjRemoveAll(r);
    }
    if (!ok) {
        OSReport("event menu: this disc's pictures aren't the ones expected; the list stays Event Match's\n");
    }
    D.ready = ok ? 1 : -1;
    return ok;
}
