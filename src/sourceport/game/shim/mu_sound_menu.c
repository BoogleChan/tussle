/* Options > Sound with the port's audio settings (slippi-crt-recomp, docs/sound-menu-mockup-2026-12-23.md).
 *
 * Melee's own screen (mn/mnsound.c) keeps its two rows, its models and what they do. Below them come MASTER, VOICES (the
 * Language screen's speech bubbles), OUTPUT, BUFFER, DEVICE and REPLAY, made of the same screen's parts: its row boxes, side words, plates, dials, dark and gold
 * outline, its letters; two rows show, and the page slides by one. Drawn in the menu's own camera and lights by the
 * screen's own GObj (mu_sound_draw in place of HSD_GObj_JObjCallback). Without the host's settings, or with a disc whose
 * pictures aren't the ones expected, the screen is the game's alone.
 *
 * Places are the scene's units, for a row in the upper place; a row in place s is PITCH * s lower.
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include <string.h>
#include <dolphin/gx.h>
#include <dolphin/os.h>
#include <melee/gm/gm_1601.h>
#include <melee/lb/lbarchive.h>
#include <melee/lb/lbaudio_ax.h>
#include <melee/lb/lblanguage.h>
#include <melee/lb/lbspdisplay.h>
#include <melee/mn/inlines.h>
#include <melee/mn/mnmain.h>
#include <melee/mn/types.h>
#include <melee/sc/types.h>
#include <sysdolphin/baselib/cobj.h>
#include <sysdolphin/baselib/dobj.h>
#include <sysdolphin/baselib/gobj.h>
#include <sysdolphin/baselib/jobj.h>
#include <sysdolphin/baselib/mobj.h>
#include <sysdolphin/baselib/sislib.h>
#include <sysdolphin/baselib/sislib_font.h>
#include <sysdolphin/baselib/state.h>
#include <sysdolphin/baselib/tev.h>
#include <sysdolphin/baselib/tobj.h>
#include <mu_native.h>
#include "mu_menu_kit.h"
#include "mu_sound_menu.h"

float cosf(float);
float sinf(float);
float sqrtf(float);

#define PITCH 8.1f

enum { CHANNEL, BALANCE, MASTER, VOICES, OUTPUT, BUFFER, DEVICE, REPLAY, ROWS };
enum { VANILLA, METER, PLATES, PICK, BUBBLES };

typedef struct Row {
    int kind, setting;
    const char* side;
    const char* word;      /* a meter's */
    const char* unit;
    int lo, hi;
    u8 fill[3];
    const char* on[3][2];  /* the plates' words */
    const char* says[3];
} Row;

static const Row rows[ROWS] = {
    { VANILLA, 0, NULL, NULL, NULL, 0, 1, { 0 }, { { 0 } }, { 0 } },
    { VANILLA, 0, NULL, NULL, NULL, 0, 1, { 0 }, { { 0 } }, { 0 } },
    { METER, MU_SOUND_MASTER, "MASTER", "VOLUME", "%", 0, 100, { 204, 78, 78 }, { { 0 } }, { "Set the game's volume." } },
    { BUBBLES, MU_SOUND_VOICES, "VOICES", NULL, NULL, LANG_JP, LANG_US, { 0 }, { { 0 } },
      { "Fighters and announcer speak Japanese.", "Fighters and announcer speak English." } },
    { PLATES, MU_SOUND_OUTPUT, "OUTPUT", NULL, NULL, 0, 2, { 0 },
      { { "AUTO", NULL }, { "LOW", "LATENCY" }, { "EXCLUSIVE", NULL } },
      { "The buffer adapts to this PC.", "The buffer stays at the size you set.", "Only this game can use the sound device." } },
    { METER, MU_SOUND_BUFFER, "BUFFER", "TIME", " MS", 10, 100, { 204, 160, 58 }, { { 0 } },
      { "For Low Latency. Too small, and sound crackles." } },
    { PICK, MU_SOUND_DEVICE, "DEVICE", NULL, NULL, 0, 0, { 0 }, { { 0 } }, { "Choose where the sound plays." } },
    { PLATES, MU_SOUND_REPLAY, "REPLAY", NULL, NULL, 0, 2, { 0 },
      { { "EVERYTHING", NULL }, { "SOUND", "ONLY" }, { "MUTED", NULL } },
      { "Replays play their music and sounds.", "Replays play their sounds, not the music.", "Replays play no sound." } },
};

enum { DESC_BYTES = 160, OPENS = 9 };

static struct {
    u8 desc[ROWS][3][DESC_BYTES];

    int on, at;              /* frames since the screen opened */
    HSD_GObj* gobj;
    HSD_JObj *root, *chosen, *other, *panel;    /* the game's own model; copies: a chosen plate's dial, one that isn't */
    HSD_JObj* bubbles;       /* the Language screen's: both languages', one lit */
    f32 opens[OPENS];        /* how wide a bubble is, frame by frame, as that screen opens */
    const HSD_ImageDesc *outline[2], *name[2];
    HSD_JObj* box[4];        /* of the menu's own frame: the two rows' boxes and side words */
    int boxes_hidden;
    const HSD_ImageDesc *plate, *pill, *arrow, *speaker, *channel_word;

    int row, new_row, top, slide;
    f32 from;
    int value[ROWS], spin[ROWS], flash[ROWS], way[ROWS];
    int devices;
    char device[MU_SOUND_NAME];
} S;

/* All of it belongs to a menu; a match never touches it. */
MU_EXCLUSIONS(sound_menu, MU_EXCLUDE(S))

/* The balance's red arrow; white as it is pressed, back to red in 3 frames; grey where it can't go. */
static void arrow(f32 x, f32 y, f32 z, int way, int row, int stop)
{
    const f32 r = 0.638f;
    const int age = S.way[row] == way ? S.flash[row] : 3;
    const int lit = age < 3 ? 102 + 153 * (3 - age) / 3 : 102;
    mk_image(S.arrow);
    if (stop) {
        mk_color(77, 77, 77);
    } else {
        mk_color(255, lit, lit);
    }
    mk_quad(x - r, y + r, x + r, y - r, z, way < 0 ? 0.0f : 1.0f, 0.0f, way < 0 ? 1.0f : 0.0f, 1.0f);
}

/* ---- the one-way meter ----
 * Its shapes are drawn on the balance's own pixels: a picture of the row 1860 wide, y down. Closed lines whose top and
 * bottom are one height each at any x, so they fill in upright strips; edges fade over half a pixel of 640. */

#define MX(p) (-11.0f + (p) * 0.01343f)
#define MY(p) (7.83f - (p) * 0.01343f)
#define METER_Z 17.0f

typedef struct Corner { f32 x, y, r; } Corner;
typedef struct Dot { f32 x, y; } Dot;
typedef struct Shade { f32 at; f32 r, g, b; } Shade;   /* a colour at an x; between them it changes evenly */

enum { DOTS = 80, ARC = 7 };

static int outline(const Corner* c, int n, Dot* out)
{
    int i, k, m = 0;
    for (i = 0; i < n; i++) {
        const Corner *a = &c[(i + n - 1) % n], *b = &c[i], *d = &c[(i + 1) % n];
        f32 ax = a->x - b->x, ay = a->y - b->y, dx = d->x - b->x, dy = d->y - b->y;
        const f32 al = sqrtf(ax * ax + ay * ay), dl = sqrtf(dx * dx + dy * dy);
        f32 cs, t, most;
        if (b->r <= 0.0f || al < 1.0f || dl < 1.0f) {
            out[m].x = b->x;
            out[m++].y = b->y;
            continue;
        }
        ax /= al;
        ay /= al;
        dx /= dl;
        dy /= dl;
        cs = ax * dx + ay * dy;
        most = (al < dl ? al : dl) * 0.5f;
        t = b->r * sqrtf((1.0f + cs) / (1.0001f - cs));   /* from the corner to where the curve begins */
        t = t > most ? most : t;
        for (k = 0; k < ARC; k++) {
            /* a circle's arc nearly, for these corners: a weighted curve through the two ends and the corner */
            const f32 q = (f32) k / (ARC - 1), p = 1.0f - q, w = sqrtf((1.0f - cs) * 0.5f);
            const f32 s = p * p + 2.0f * p * q * w + q * q;
            out[m].x = b->x + t * (ax * p * p + dx * q * q) / s;
            out[m++].y = b->y + t * (ay * p * p + dy * q * q) / s;
        }
    }
    return m;
}

static void vertex(f32 x, f32 y, f32 r, f32 g, f32 b, f32 a)
{
    GXPosition3f32(MX(x), MY(y), METER_Z);
    GXColor4u8((u8) (r + 0.5f), (u8) (g + 0.5f), (u8) (b + 0.5f), (u8) (a * 255.0f + 0.5f));
}

static void shade(const Shade* s, int n, f32 x, f32 to[3])
{
    int i = 0;
    f32 k;
    while (i < n - 2 && x > s[i + 1].at) {
        i++;
    }
    k = s[i + 1].at > s[i].at ? (x - s[i].at) / (s[i + 1].at - s[i].at) : 1.0f;
    k = k < 0.0f ? 0.0f : k > 1.0f ? 1.0f : k;
    to[0] = s[i].r + (s[i + 1].r - s[i].r) * k;
    to[1] = s[i].g + (s[i + 1].g - s[i].g) * k;
    to[2] = s[i].b + (s[i + 1].b - s[i].b) * k;
}

static void fill(const Dot* p, int n, const Shade* s, int shades, f32 alpha)
{
    f32 xs[DOTS + 4];
    int i, k, m = 0;
    for (i = 0; i < n + shades; i++) {
        const f32 x = i < n ? p[i].x : s[i - n].at;
        f32 lo = p[0].x, hi = p[0].x;
        for (k = 1; k < n; k++) {
            lo = p[k].x < lo ? p[k].x : lo;
            hi = p[k].x > hi ? p[k].x : hi;
        }
        if (x < lo || x > hi) {
            continue;
        }
        for (k = m; k > 0 && xs[k - 1] > x; k--) {
            xs[k] = xs[k - 1];
        }
        xs[k] = x;
        m++;
    }
    for (i = 0, k = 0; i < m; i++) {
        if (k == 0 || xs[i] - xs[k - 1] > 0.05f) {
            xs[k++] = xs[i];
        }
    }
    m = k;
    if (m < 2) {
        return;
    }
    GXBegin(GX_TRIANGLESTRIP, GX_VTXFMT0, (u16) (m * 2));
    for (i = 0; i < m; i++) {
        /* a hair inside at both ends, where a side may stand upright */
        const f32 x = i == 0 ? xs[0] + 0.02f : i == m - 1 ? xs[m - 1] - 0.02f : xs[i];
        f32 y0 = 1e9f, y1 = -1e9f, c[3];
        for (k = 0; k < n; k++) {
            const Dot *a = &p[k], *b = &p[(k + 1) % n];
            if ((a->x <= x) != (b->x <= x)) {
                const f32 y = a->y + (b->y - a->y) * (x - a->x) / (b->x - a->x);
                y0 = y < y0 ? y : y0;
                y1 = y > y1 ? y : y1;
            }
        }
        shade(s, shades, x, c);
        vertex(x, y0, c[0], c[1], c[2], alpha);
        vertex(x, y1, c[0], c[1], c[2], alpha);
    }
    GXEnd();
}

/* A band along a closed line from `in` to `out` pixels off it, its strength from a0 to a1. */
static void band(const Dot* p, int n, f32 in, f32 out, f32 r, f32 g, f32 b, f32 a0, f32 a1)
{
    int i;
    GXBegin(GX_TRIANGLESTRIP, GX_VTXFMT0, (u16) (n * 2 + 2));
    for (i = 0; i <= n; i++) {
        const Dot *a = &p[(i + n - 1) % n], *c = &p[i % n], *d = &p[(i + 1) % n];
        f32 ax = c->x - a->x, ay = c->y - a->y, dx = d->x - c->x, dy = d->y - c->y, nx, ny, l;
        l = sqrtf(ax * ax + ay * ay);
        ax /= l > 0.001f ? l : 1.0f;
        ay /= l > 0.001f ? l : 1.0f;
        l = sqrtf(dx * dx + dy * dy);
        dx /= l > 0.001f ? l : 1.0f;
        dy /= l > 0.001f ? l : 1.0f;
        nx = ay + dy;   /* outward, for a line that runs clockwise on the screen */
        ny = -ax - dx;
        l = 1.0f + ax * dx + ay * dy;   /* longer where the line turns */
        l = l < 0.3f ? 0.3f : l;
        nx /= l;
        ny /= l;
        vertex(c->x + nx * in, c->y + ny * in, r, g, b, a0);
        vertex(c->x + nx * out, c->y + ny * out, r, g, b, a1);
    }
    GXEnd();
}

static void plate_shape(const Corner* c, int n, const Shade* s, int shades)
{
    Dot p[DOTS];
    const int m = outline(c, n, p);
    fill(p, m, s, shades, 1.0f);
    band(p, m, -4.5f, -2.5f, 152, 152, 158, 0.0f, 1.0f);
    band(p, m, -2.5f, 2.5f, 152, 152, 158, 1.0f, 1.0f);
    band(p, m, 2.5f, 4.5f, 152, 152, 158, 1.0f, 0.0f);
}

static void plain_shape(const Corner* c, int n, f32 v, f32 b, f32 alpha)
{
    Dot p[DOTS];
    const int m = outline(c, n, p);
    Shade s[2];
    s[0].at = 0.0f;
    s[1].at = 1860.0f;
    s[0].r = s[0].g = s[1].r = s[1].g = v;
    s[0].b = s[1].b = b;
    fill(p, m, s, 2, alpha);
    band(p, m, 0.0f, 2.0f, v, v, b, alpha, 0.0f);
}

static f32 ruler_top(f32 x) { return 142.0f - 70.0f * (x - 60.0f) / 1300.0f; }
static f32 left_side(f32 y) { return 62.0f + 12.0f * (y - 272.0f) / 238.0f; }   /* it leans as the balance's does */

static Corner at(f32 x, f32 y, f32 r)
{
    Corner c;
    c.x = x;
    c.y = y;
    c.r = r;
    return c;
}

static void meter(int row, f32 dy)
{
    const Row* d = &rows[row];
    const f32 full = (f32) (S.value[row] - d->lo) / (d->hi - d->lo), x = 72.0f + 1263.0f * full;
    const f32 cx = MX(1636.0f), cy = MY(190.0f);
    const int marks = (d->hi - d->lo) / 10;
    Corner c[10];
    Shade s[3];
    char value[16];
    int i, n = 0;
    mk_flat(MK_SHAPES, dy);
    /* the ruler, higher towards full, a mark every ten */
    c[0] = at(60.0f, 203.0f, 0.0f);
    c[1] = at(48.0f, ruler_top(60.0f) + 14.0f, 0.0f);
    c[2] = at(62.0f, ruler_top(62.0f), 0.0f);
    c[3] = at(1364.0f, ruler_top(1364.0f), 0.0f);
    c[4] = at(1376.0f, ruler_top(1364.0f) + 26.0f, 0.0f);
    c[5] = at(1340.0f, 203.0f, 0.0f);
    plain_shape(c, 6, 104.0f, 108.0f, 0.72f);
    for (i = 0; i <= marks; i++) {
        const f32 q = 78.0f + 1251.0f * i / marks;
        const f32 h = (203.0f - ruler_top(q)) * (i == 0 || i == marks ? 0.74f : 0.5f);
        c[0] = at(q - 6.0f, 203.0f, 0.0f);
        c[1] = at(q - 6.0f, 203.0f - h, 6.0f);
        c[2] = at(q + 6.0f, 203.0f - h, 6.0f);
        c[3] = at(q + 6.0f, 203.0f, 0.0f);
        plain_shape(c, 4, 128.0f, 130.0f, 1.0f);
    }
    /* what is left, with the horn that holds the value */
    if (full > 0.0f) {
        c[n++] = at(x + 8.0f, 508.0f, 0.0f);
        c[n++] = at(x + 8.0f, 275.0f, 0.0f);
    } else {
        c[n++] = at(left_side(508.0f), 508.0f, 34.0f);
        c[n++] = at(left_side(275.0f), 275.0f, 34.0f);
    }
    c[n++] = at(1356.0f, 275.0f, 46.0f);
    c[n++] = at(1456.0f, 55.0f, 44.0f);
    c[n++] = at(1822.0f, 55.0f, 44.0f);
    c[n++] = at(1800.0f, 535.0f, 46.0f);
    c[n++] = at(1668.0f, 535.0f, 8.0f);
    c[n++] = at(1612.0f, 508.0f, 8.0f);
    s[0].at = 62.0f;
    s[0].r = s[0].g = 44.0f;
    s[0].b = 50.0f;
    s[1].at = 1329.0f;
    s[1].r = s[1].g = 26.0f;
    s[1].b = 30.0f;
    s[2].at = 1822.0f;
    s[2].r = s[2].g = 2.0f;
    s[2].b = 4.0f;
    plate_shape(c, n, s, 3);
    /* the filled part, brightest at its edge as the balance's sides are */
    if (full > 0.0f) {
        const f32 r = (x - 62.0f) / 3.0f < 34.0f ? (x - 62.0f) / 3.0f : 34.0f;
        static const f32 bright[3] = { 0.1f, 0.5f, 1.0f }, where[3] = { 0.0f, 0.45f, 1.0f };
        c[0] = at(x - 8.0f, 508.0f, 0.0f);
        c[1] = at(left_side(508.0f), 508.0f, r);
        c[2] = at(left_side(275.0f), 275.0f, r);
        c[3] = at(x - 8.0f, 275.0f, 0.0f);
        for (i = 0; i < 3; i++) {
            s[i].at = 62.0f + (x - 62.0f) * where[i];
            s[i].r = d->fill[0] * bright[i];
            s[i].g = d->fill[1] * bright[i];
            s[i].b = d->fill[2] * bright[i];
        }
        plate_shape(c, 4, s, 3);
    }
    mk_flat(MK_PICTURES, dy);
    mk_color(179, 179, 179);
    mk_block_word(d->word, -9.69f, 2.1f, 17.3f, 1.067f, 6.0f, 0);
    sprintf(value, "%d%s", S.value[row], d->unit);
    mk_block_word(value, 12.85f, 2.1f, 17.3f, 1.067f, 4.15f, 1);
    arrow(cx - 1.15f, cy, 17.3f, -1, row, S.value[row] <= d->lo);
    arrow(cx + 1.15f, cy, 17.3f, 1, row, S.value[row] >= d->hi);
}

/* ---- the other rows ---- */

/* STEREO's plate, its arm shortened, for each of three choices; its dial turns on the chosen one. */
static void plates(int row, f32 dy)
{
    const f32 px = 182.0f / 10.2f, wide = 7.7f, end = 10.0f / px, cut = 134.0f / 182.0f;
    int k, i;
    for (k = 0; k < 3; k++) {
        const f32 x = -10.5f + 8.2f * k;
        const int on = k == S.value[row];
        const int two = rows[row].on[k][1] != NULL;
        HSD_JObj* dial = mk_joint(on ? S.chosen : S.other, 10);
        mk_flat(MK_PICTURES, dy);
        mk_image(S.plate);
        mk_color(on ? 255 : 102, 102, 102);
        mk_quad(x, 7.3f, x + wide - end, 0.7f, 17.2f, 0.0f, 0.0f, cut, 1.0f);
        mk_quad(x + wide - end, 7.3f, x + wide, 0.7f, 17.2f, 172.0f / 182.0f, 0.0f, 1.0f, 1.0f);
        mk_color(0, 0, 0);
        for (i = 0; i <= two; i++) {
            mk_block_word(rows[row].on[k][i], x + 0.95f, two ? 6.5f - i : 5.8f, 17.2f, two ? 0.66f : 0.92f, wide - 1.75f, 0);
        }
        HSD_JObjSetRotationZ(dial, on ? -(f32) S.spin[row] / 200.0f * 6.2831853f : 0.0f);
        mk_show(dial, x + 2.6f * (wide - end) / (134.0f / px) + 7.9f, dy);
    }
}

/* The switch's pill, made wide, and Sound Test's speaker. */
static void pick(int row, f32 dy)
{
    static const f32 xs[4] = { -9.1f, -7.791f, 7.791f, 9.1f }, us[4] = { 0.0f, 0.491f, 0.509f, 1.0f };
    const f32 cx = 4.35f;
    int i;
    mk_flat(MK_PICTURES, dy);
    mk_image(S.speaker);
    mk_color(203, 203, 212);
    mk_quad(-9.8f, 5.9f, -6.0f, 2.1f, 17.2f, 0.0f, 0.0f, 1.0f, 1.0f);
    mk_image(S.pill);
    mk_color(128, 128, 128);
    for (i = 0; i < 3; i++) {
        mk_quad(cx + xs[i], 5.543f, cx + xs[i + 1], 2.457f, 17.5f, us[i], 0.0f, us[i + 1], 1.0f);
    }
    arrow(cx - 7.6f, 4.0f, 17.5f, -1, row, 0);
    arrow(cx + 7.6f, 4.0f, 17.5f, 1, row, 0);
    mk_color(255, 255, 255);
    mk_line(S.device, cx, 4.0f, 17.5f, 12.8f);
}

/* ---- the bubbles ----
 * MenMainConLa_Top joint 1 has, for each side, a picture of two outlines stretched in nine parts (the bubble, and under it the
 * box of the language's name), its flag and its name. A row is too low for one over the other, so the two outlines are drawn
 * apart: the picture cut along the gap between them, which runs level and then down with the bubble's point. Places are that
 * model's for Japanese's side turned over; English's is its mirror. */

#define BUBBLE 0.57f    /* their sizes here */
#define NAME 0.62f

typedef struct Cut { f32 x, y; } Cut;

static f32 between(const f32* at, const f32* to, int n, f32 v)
{
    int i = 0;
    while (i < n - 2 && v < at[i + 1]) {
        i++;
    }
    return to[i] + (to[i + 1] - to[i]) * (v - at[i]) / (at[i + 1] - at[i]);
}

static f32 across(f32 x, int name)
{
    static const f32 bx[4] = { 11.89f, 8.87f, 3.08f, 2.2f }, nx[4] = { 11.89f, 8.87f, 3.55f, 2.68f };
    static const f32 u[4] = { 0.0f, 0.762f, 0.778f, 1.0f };
    return between(name ? nx : bx, u, 4, x);
}

static f32 down(f32 y)
{
    static const f32 at[7] = { 5.56f, 4.85f, -1.15f, -1.93f, -4.7f, -4.98f, -5.83f };
    static const f32 v[7] = { 0.0f, 0.134f, 0.15f, 0.297f, 0.822f, 0.839f, 1.0f };
    return between(at, v, 7, y);
}

typedef struct Side { f32 x, y, sx, sy; } Side;   /* where the model's middle is put, and its size (sx below 0: Japanese's) */

static void piece(const Cut* c, const Side* s, int name)   /* four corners */
{
    int i;
    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    for (i = 0; i < 4; i++) {
        GXPosition3f32(s->x + c[i].x * s->sx, s->y + c[i].y * s->sy, 17.2f);
        GXTexCoord2f32(across(c[i].x, name), down(c[i].y));
    }
    GXEnd();
}

static void grid(const f32* x, int nx, const f32* y, int ny, const Side* s, int name)
{
    int i, k;
    for (i = 0; i < nx - 1; i++) {
        for (k = 0; k < ny - 1; k++) {
            Cut c[4];
            c[0].x = c[3].x = x[i];
            c[1].x = c[2].x = x[i + 1];
            c[0].y = c[1].y = y[k];
            c[2].y = c[3].y = y[k + 1];
            piece(c, s, name);
        }
    }
}

static void bubble_outline(const Side* s)
{
    static const f32 x[4] = { 11.89f, 8.87f, 3.08f, 2.2f }, y[5] = { 5.56f, 4.85f, -1.15f, -1.93f, -2.0f };
    static const Cut point[4] = { { 11.89f, -2.0f }, { 9.01f, -2.0f }, { 11.83f, -4.7f }, { 11.89f, -4.7f } };
    grid(x, 4, y, 5, s, 0);
    piece(point, s, 0);
}

static void name_outline(const Side* s)
{
    static const f32 x[3] = { 8.87f, 3.55f, 2.68f }, y[4] = { -2.0f, -4.7f, -4.98f, -5.83f }, left[2] = { 11.89f, 8.87f };
    static const Cut corner[4] = { { 9.01f, -2.0f }, { 8.87f, -2.0f }, { 8.87f, -4.7f }, { 11.83f, -4.7f } };
    grid(x, 3, y, 4, s, 1);
    grid(left, 2, y + 1, 3, s, 1);
    piece(corner, s, 1);
}

static void flag(int us, const Side* s, f32 dy)   /* the model itself, all but this flag hidden */
{
    HSD_JObj* j = mk_joint(S.bubbles, 1);
    HSD_DObj* d = HSD_JObjGetDObj(j);
    int i;
    for (i = 0; d != NULL; d = d->next, i++) {
        if (us ? i >= 6 : i == 2 || i == 3) {
            HSD_DObjClearFlags(d, DOBJ_HIDDEN);
        } else {
            HSD_DObjSetFlags(d, DOBJ_HIDDEN);
        }
    }
    HSD_JObjSetScaleX(j, s->sx < 0.0f ? -s->sx : s->sx);
    HSD_JObjSetScaleY(j, s->sy);
    HSD_JObjSetTranslateX(j, s->x);
    HSD_JObjSetTranslateY(j, s->y);
    HSD_JObjSetTranslateZ(j, 17.2f);
    mk_show(j, 0.0f, dy);
}

static void bubbles(int row, f32 dy)
{
    static const f32 bubble_x[2] = { -7.45f, 10.55f }, name_x[2] = { -1.5f, 4.6f };
    static const f32 word[2][4] = { { -8.9f, -3.38f, -4.1f, -4.82f }, { 3.68f, -3.32f, 9.92f, -4.88f } };
    int k;
    for (k = 0; k < 2; k++) {
        const int on = k == S.value[row], way = k == LANG_US ? 1 : -1;
        const f32 wide = on && S.flash[row] < OPENS ? S.opens[S.flash[row]] : 1.0f;   /* it opens as that screen does */
        Side b, n;
        b.sx = way * BUBBLE * wide;
        b.sy = BUBBLE;
        b.x = bubble_x[k] - 6.9f * b.sx;
        b.y = 4.0f - 0.71f * BUBBLE;
        n.sx = way * NAME;
        n.sy = NAME;
        n.x = name_x[k] - 7.0f * n.sx;
        n.y = 4.0f + 4.07f * NAME;
        mk_flat(MK_LETTERS, dy);
        mk_image(S.outline[k]);
        if (on) {
            mk_color(255, 179, 25);
        } else {
            mk_color(102, 102, 102);
        }
        name_outline(&n);
        if (wide > 0.001f) {
            bubble_outline(&b);
        }
        mk_image(S.name[k]);
        if (on) {
            mk_color(255, 255, 255);
        } else {
            mk_color(76, 76, 76);
        }
        mk_quad(n.x + word[k][0] * NAME, n.y + word[k][1] * NAME, n.x + word[k][2] * NAME, n.y + word[k][3] * NAME, 17.2f,
                0.0f, 0.0f, 1.0f, 1.0f);
        if (wide > 0.001f) {
            flag(k == LANG_US, &b, dy);
        }
    }
}

static void row_box(int row, f32 dy)
{
    HSD_TObj* t = mk_tobj_of(S.panel, 71, 0);
    mk_show(mk_joint(S.panel, 60), 0.0f, dy);
    if (row == BALANCE) {
        mk_show(mk_joint(S.panel, 76), 0.0f, dy + 8.1f);
        return;
    }
    t->imagedesc = (HSD_ImageDesc*) (row == CHANNEL ? S.channel_word : mk_side(rows[row].side, 104));
    mk_show(mk_joint(S.panel, 71), 0.0f, dy);
}

static void row_body(int row, f32 dy)
{
    if (row == CHANNEL) {
        mk_show(mk_joint(S.root, 8), 0.0f, dy);
        mk_show(mk_joint(S.root, 11), 0.0f, dy);
    } else if (row == BALANCE) {
        mk_show(mk_joint(S.root, 1), 0.0f, dy + PITCH);
    } else if (rows[row].kind == METER) {
        meter(row, dy);
    } else if (rows[row].kind == BUBBLES) {
        bubbles(row, dy);
    } else if (rows[row].kind == PLATES) {
        plates(row, dy);
    } else {
        pick(row, dy);
    }
}

/* The gold line round the chosen row; the dark over another. */
static void row_mark(int row, f32 dy)
{
    if (row == S.row) {
        mk_show(mk_joint(S.chosen, 16), 0.0f, dy);
    } else {
        mk_show(mk_joint(S.chosen, 15), 0.0f, dy + PITCH);
    }
}

/* There are more rows that way. */
static void more(int up)
{
    const f32 b = 0.05f * sinf((S.at % 30) / 30.0f * 6.2831853f), w = 0.47f, h = 0.2285f;
    const f32 y = up ? 8.12f + b : -8.2f - b, tip = up ? y + h : y - h, base = up ? y - h : y + h;
    mk_flat(MK_PICTURES, 0.0f);
    mk_image(S.arrow);
    mk_color(255, 194, 71);
    GXBegin(GX_QUADS, GX_VTXFMT0, 4);   /* the arrow's point is its picture's left side */
    GXPosition3f32(1.55f - w, tip, 17.4f);
    GXTexCoord2f32(0.0f, 0.0f);
    GXPosition3f32(1.55f + w, tip, 17.4f);
    GXTexCoord2f32(0.0f, 1.0f);
    GXPosition3f32(1.55f + w, base, 17.4f);
    GXTexCoord2f32(1.0f, 1.0f);
    GXPosition3f32(1.55f - w, base, 17.4f);
    GXTexCoord2f32(1.0f, 0.0f);
    GXEnd();
}

/* The place of the list's top now: it slides for 8 frames, slowing. */
static f32 list_top(void)
{
    const f32 left = S.slide < 8 ? 1.0f - S.slide / 8.0f : 0.0f;
    return S.from + (S.top - S.from) * (1.0f - left * left);
}

static int own_boxes(void)   /* the opening frame's own boxes stay until it is open, or the list moves */
{
    return S.on && S.at >= 20 && (S.at >= 50 || S.top != 0 || S.slide < 8);
}

void mu_sound_draw(HSD_GObj* gobj, intptr_t pass)
{
    const f32 top = list_top();
    const int moving = S.slide < 8;
    int i, k;
    if (pass != 2 || !S.on || S.at < 20) {
        return;
    }
    HSD_CObjEndCurrent();   /* the frame, before the rows on it */
    mk_start();
    if (moving) {
        GXSetScissor(0, 89, 640, 303);
    }
    for (k = 0; k < 4; k++) {
        for (i = 0; i < ROWS; i++) {
            const f32 place = i - top;
            if (place <= -1.0f || place >= 2.0f) {
                continue;
            }
            if (k == 0 && own_boxes()) {
                row_box(i, -PITCH * place);
            } else if (k == 1) {
                row_body(i, -PITCH * place);
            } else if (k == 2 + (i == S.row)) {
                row_mark(i, -PITCH * place);
            }
        }
    }
    if (moving) {
        mk_models();
        GXSetScissor(0, 0, 640, 480);
    }
    if (S.top > 0) {
        more(1);
    }
    if (S.top < ROWS - 2) {
        more(0);
    }
    mk_models();
}

/* ---- what the screen does ---- */

static void boxes(void)   /* the frame's own two boxes stand aside for the list's */
{
    const int hide = own_boxes();
    int i;
    if (hide == S.boxes_hidden && !hide) {
        return;
    }
    for (i = 0; i < 4; i++) {
        if (S.box[i] == NULL) {
            continue;
        }
        if (hide) {
            HSD_JObjSetFlags(S.box[i], JOBJ_HIDDEN);
        } else {
            HSD_JObjClearFlags(S.box[i], JOBJ_HIDDEN);
        }
    }
    S.boxes_hidden = hide;
}

void mu_sound_panel(HSD_JObj* panel)
{
    static const int which[4] = { 60, 65, 71, 76 };
    int i;
    if (!S.on) {
        return;
    }
    for (i = 0; i < 4; i++) {
        S.box[i] = mk_joint(panel, which[i]);
    }
    boxes();
}

static void load_device(void)
{
    S.devices = mu_sound_host(MU_SOUND_DEVICES, 0, 0, NULL);
    S.value[DEVICE] = mu_sound_host(MU_SOUND_GET, MU_SOUND_DEVICE, 0, NULL);
    mu_sound_host(MU_SOUND_DEVICE_NAME, S.value[DEVICE], 0, S.device);
}

/* The row's line in the box at the bottom, in the look of the game's own for this screen. */
static void say(void)
{
    Menu* menu = GET_MENU(S.gobj);
    const Row* r = &rows[S.row];
    const int k = r->kind == PLATES || r->kind == BUBBLES ? S.value[S.row] : 0;
    if (menu->text != NULL) {
        HSD_SisLib_803A5CC4(menu->text);
    }
    Menu_InitCenterText(menu, S.row == BALANCE ? 0xBC : 0xBB);
    if (r->kind == VANILLA) {
        return;
    }
    if (S.desc[S.row][k][0] == 0) {
        HSD_SisSlot* table = HSD_SisLib_804D1124[menu->text->font_idx];
        const u8* bytes = table != NULL ? DP(table[0xBB]) : NULL;
        if (!mu_port_rows_description(r->says[k], bytes, DESC_BYTES, S.desc[S.row][k], DESC_BYTES)) {
            OSReport("sound menu: the line \"%s\" could not be made\n", r->says[k]);
            S.desc[S.row][k][0] = 0;
            menu->text->hidden = 1;
            return;
        }
    }
    menu->text->sis_buffer = S.desc[S.row][k];
}

/* The game's sounds are loaded again in that language, as the Language screen does it, and the announcer says a fighter's name
 * in it: his names are always loaded in the menus. Ones that differ between the two. */
static void speak(int lang)
{
    static const u8 who[3] = { CKind_Purin, CKind_Koopa, CKind_PopoNana };
    static u8 said;
    mk_pose(mk_joint(S.bubbles, 1), lang == LANG_US ? 0.0f : 1.0f);
    lbAudioAx_80027AB0(0x83D61);   /* no sound of its own */
    sfxMove();
    gm_80168C5C(who[said++ / 2 % 3]);
}

static void change(int way)
{
    const Row* r = &rows[S.row];
    int v = S.value[S.row];
    if (r->kind == PICK) {
        if (S.devices < 2) {
            return;
        }
        v = (v + way + S.devices) % S.devices;
    } else {
        v += r->kind == METER ? 5 * way : way;
        v = v < r->lo ? r->lo : v > r->hi ? r->hi : v;
    }
    if (v == S.value[S.row]) {
        return;
    }
    if (r->kind != BUBBLES) {
        sfxMove();
    }
    S.value[S.row] = v;
    S.way[S.row] = way;
    S.flash[S.row] = 0;
    S.spin[S.row] = 0;
    mu_sound_host(MU_SOUND_SET, r->setting, r->kind == BUBBLES ? v == LANG_US ? 2 : 1 : v, NULL);
    if (r->kind == BUBBLES) {
        speak(v);
    }
    if (r->kind == PICK) {
        mu_sound_host(MU_SOUND_DEVICE_NAME, v, 0, S.device);
    }
    if (r->kind == PLATES || r->kind == BUBBLES) {
        say();
    }
}

int mu_sound_input(unsigned int events)
{
    Menu* menu;
    if (!S.on) {
        return 0;
    }
    menu = GET_MENU(S.gobj);
    if (events & (MenuInput_Up | MenuInput_Down)) {
        const f32 now = list_top();
        int top = S.top;
        sfxMove();
        S.row = (S.row + (events & MenuInput_Up ? ROWS - 1 : 1)) % ROWS;
        S.new_row = 1;
        menu->unk2 = (u8) (S.row < 2 ? S.row : 2);   /* 0 and 1: the game's own two */
        top = top > S.row ? S.row : top;
        top = top < S.row - 1 ? S.row - 1 : top;
        if (top != S.top) {
            S.from = now;
            S.top = top;
            S.slide = 0;
        }
        say();
        return 1;
    }
    if (S.row < 2) {
        return 0;
    }
    if (events & (MenuInput_Left | MenuInput_Right)) {
        change(events & MenuInput_Left ? -1 : 1);
    }
    return 1;
}

static AnimLoopSettings glow_loop = { 0.0f, 29.0f, 0.0f };   /* mn/mnsound.c's for its first row */

int mu_sound_frame(void)
{
    int i;
    if (!S.on) {
        return 0;
    }
    if (S.devices == 0) {   /* the host is still looking them up */
        load_device();
    }
    S.at++;
    S.slide++;
    for (i = 0; i < ROWS; i++) {
        S.flash[i]++;
    }
    S.spin[S.row] = (S.spin[S.row] + 1) % 200;
    if (GET_MENU(S.gobj)->cursor == 0) {   /* the frame has opened */
        HSD_JObj* marks = mk_joint(S.chosen, 14);
        if (S.new_row) {   /* its glow begins again, as the game's does */
            HSD_JObjReqAnimAll(marks, glow_loop.start_frame);
            S.new_row = 0;
        }
        mn_8022ED6C(marks, &glow_loop);
    }
    boxes();
    return 1;
}

void mu_sound_leave(void)
{
    if (S.on) {
        mu_sound_host(MU_SOUND_CLOSE, 0, 0, NULL);
    }
}

void mu_sound_close(void)
{
    if (!S.on) {
        return;
    }
    S.on = 0;
    boxes();
    HSD_JObjRemoveAll(S.chosen);
    HSD_JObjRemoveAll(S.other);
    HSD_JObjRemoveAll(S.panel);
    HSD_JObjRemoveAll(S.bubbles);
    S.bubbles = S.chosen = S.other = S.panel = S.root = NULL;
    S.gobj = NULL;
}

static int parts(HSD_JObj* test)
{
    HSD_JObj* tongue = mk_joint(S.bubbles, 1);
    int i;
    S.plate = mk_image_of(S.root, 8, 1);
    S.pill = mk_image_of(S.root, 11, 0);
    S.arrow = mk_image_of(S.root, 13, 0);
    S.speaker = mk_image_of(test, 13, 0);
    S.channel_word = mk_image_of(S.panel, 71, 0);
    for (i = 0; i < 2; i++) {
        S.outline[i] = mk_image_of(S.bubbles, 1, i);
        S.name[i] = mk_image_of(S.bubbles, 1, 4 + i);
        if (S.outline[i] == NULL || S.name[i] == NULL || mk_tobj_of(S.bubbles, 1, 6 + i) == NULL) {
            return 0;
        }
    }
    for (i = 0; i < OPENS; i++) {
        mk_pose(tongue, 10.0f + i);
        S.opens[i] = HSD_JObjGetScaleX(tongue);
    }
    if (S.plate == NULL || S.pill == NULL || S.arrow == NULL || S.speaker == NULL || S.channel_word == NULL ||
        mk_joint(S.panel, 60) == NULL || mk_joint(S.panel, 76) == NULL || mk_joint(S.chosen, 16) == NULL)
    {
        return 0;
    }
    return 1;
}

void mu_sound_open(HSD_GObj* gobj)
{
    static const char* const sound[4] = { "MenMainConSo_Top_joint", "MenMainConSo_Top_animjoint",
                                          "MenMainConSo_Top_matanim_joint", "MenMainConSo_Top_shapeanim_joint" };
    static const char* const frame[4] = { "MenMainPanel_Top_joint", "MenMainPanel_Top_animjoint",
                                          "MenMainPanel_Top_matanim_joint", "MenMainPanel_Top_shapeanim_joint" };
    static const char* const tests[4] = { "MenMainConTs_Top_joint", "MenMainConTs_Top_animjoint",
                                          "MenMainConTs_Top_matanim_joint", "MenMainConTs_Top_shapeanim_joint" };
    static const char* const languages[4] = MK_MODEL("MenMainConLa_Top");
    static int failed;
    HSD_JObj* test;
    int i, ok;
    S.on = 0;
    S.boxes_hidden = 0;
    memset(S.box, 0, sizeof S.box);
    if (failed || !mu_sound_host(MU_SOUND_OPEN, 0, 0, NULL)) {
        return;
    }
    S.gobj = gobj;
    S.root = GET_JOBJ(gobj);
    S.chosen = mk_load(sound);
    S.other = mk_load(sound);
    S.panel = mk_load(frame);
    S.bubbles = mk_load(languages);
    test = mk_load(tests);
    ok = mk_letters() && S.chosen != NULL && S.other != NULL && S.panel != NULL && S.bubbles != NULL &&
         test != NULL && parts(test);
    if (test != NULL) {
        HSD_JObjRemoveAll(test);
    }
    if (!ok) {
        failed = 1;
        OSReport("sound menu: this disc's pictures aren't the ones expected; the screen keeps the game's two rows\n");
        if (S.chosen != NULL) {
            HSD_JObjRemoveAll(S.chosen);
        }
        if (S.other != NULL) {
            HSD_JObjRemoveAll(S.other);
        }
        if (S.panel != NULL) {
            HSD_JObjRemoveAll(S.panel);
        }
        if (S.bubbles != NULL) {
            HSD_JObjRemoveAll(S.bubbles);
        }
        mu_sound_host(MU_SOUND_CLOSE, 0, 0, NULL);
        return;
    }
    mk_pose(S.chosen, 0.0f);
    mk_pose(mk_joint(S.chosen, 10), 0.0f);   /* its material: red at 0, grey from 1 on */
    mk_pose(S.other, 0.0f);
    mk_pose(mk_joint(S.other, 10), 1.0f);
    mk_pose(mk_joint(S.panel, 41), 3500.0f);   /* the frame open on Sound */
    mn_8022ED6C(mk_joint(S.chosen, 14), &glow_loop);
    S.at = S.row = S.top = S.new_row = 0;
    S.from = 0.0f;
    S.slide = 99;
    S.devices = 0;
    S.device[0] = 0;
    for (i = 0; i < ROWS; i++) {
        S.flash[i] = 99;
        S.spin[i] = S.way[i] = 0;
        if (i == VOICES) {
            const int own = mu_voices();
            S.value[i] = own >= 0 ? own : lbLang_IsSavedLanguageUS() ? LANG_US : LANG_JP;
            mk_pose(mk_joint(S.bubbles, 1), S.value[i] == LANG_US ? 0.0f : 1.0f);
        } else if (i >= MASTER && i != DEVICE) {
            S.value[i] = mu_sound_host(MU_SOUND_GET, rows[i].setting, 0, NULL);
            S.value[i] = S.value[i] < rows[i].lo ? rows[i].lo : S.value[i] > rows[i].hi ? rows[i].hi : S.value[i];
        }
    }
    S.on = 1;
    gobj->render_cb = mu_sound_draw;
}
