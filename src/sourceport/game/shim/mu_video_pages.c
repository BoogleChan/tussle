/* Options > Video's pages: the list of sections, each section, and each section's test over the whole screen
 * (docs/video-menu-mockup-2026-12-23.md). SPDX-License-Identifier: GPL-2.0-or-later */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <melee/lb/lbspdisplay.h>
#include <sysdolphin/baselib/cobj.h>
#include <sysdolphin/baselib/displayfunc.h>
#include <sysdolphin/baselib/gobj.h>
#include <sysdolphin/baselib/jobj.h>
#include <sysdolphin/baselib/tobj.h>
#include <mu_native.h>
#include "mu_menu_kit.h"
#include "mu_video.h"

int snprintf(char* dst, __SIZE_TYPE__ size, const char* format, ...);   /* the decomp's headers haven't these */
char* strstr(const char* text, const char* part);

enum { SW = 578, SH = 286, FW = 670 };   /* the sample picture: SW of its FW show on the page */
enum { WHITE = 0xF2F2F2, LIGHT = 0xCCCCCC, HINT = 0xDBAD4D, CREAM = 0xEDEDB8, REALLY = 0x99D9F2, WARN = 0xFF8C66, SAY = 0xBFBFBF,
       HOT = 0xFFCC4D, RULE = 0x9E9EAD };
#define SLIDE_Z 18.3f
#define SAY_Z 17.8f

typedef struct { f32 a, b, v; int at, on; } Move;   /* a value on its way */
typedef struct { f32 x, y, s, lx, ly, ls, nx, ny, gx, gy, gw, nw, box[4]; } Place;
typedef struct { f32 x, y, s, mx, my, ls, bump; } Fit;

static struct {
    VmObj o;
    f32 want[4];
    int wanted;
    Move roll, wa, shut, ring;
} P;

MU_EXCLUSIONS(video_pages, MU_EXCLUDE(P))

static f32 least(f32 a, f32 b) { return a < b ? a : b; }
static f32 most(f32 a, f32 b) { return a > b ? a : b; }
static f32 straight(f32 f) { return vm_clamp(f / 10.0f, 0.0f, 1.0f); }

/* The value now, on its way to `to`: at once on a page just opened. */
static f32 move(Move* m, f32 to, int frames, f32 (*how)(f32))
{
    if (m->on != V.visit) {
        m->on = V.visit;
        m->a = m->b = m->v = to;
        m->at = V.t - 99;
    } else if (fabsf(m->b - to) > 1e-5f) {
        m->a = m->v;
        m->b = to;
        m->at = V.t;
    }
    m->v = V.t - m->at >= frames ? m->b : vm_mix(m->a, m->b, how((f32) (V.t - m->at)));
    return m->v;
}

static int dimmed(int rgb, f32 on)
{
    return (int) ((rgb >> 16 & 255) * on) << 16 | (int) ((rgb >> 8 & 255) * on) << 8 | (int) ((rgb & 255) * on);
}
static int grey(f32 v) { return dimmed(0xFFFFFF, v); }

static void block(f32 x, f32 y, f32 hw, f32 hh, int rgb, f32 a) { vm_box(x - hw, y - hh, x + hw, y + hh, VM_FRONT, rgb, a); }

/* A dark plate with a pale edge, behind words; hw, hh: half its size, 50 pixels a unit. */
static void slab(f32 x, f32 y, f32 hw, f32 hh, f32 open)
{
    const f32 w = hw * 100.0f, h = hh * 100.0f;
    vm_sheet(x, y, hw, hh * open, w, h, VM_FRONT, 1.0f);
    vm_rounded(5, 5, w - 10, h - 10, 34, 0, 0.95f);
    vm_rounded_line(5, 5, w - 10, h - 10, 34, 8, 0x9696A0, 1.0f);
    vm_sheet_end();
}

static void small_text(const char* s, f32 x, f32 y, f32 w, int rgb, f32 size, int centred) { vm_text(s, x, y, w, size, rgb, SAY_Z, centred); }

/* ---- a setting: its object, name, lamp and choices ---- */

static f32 word_width(int row) { return vm_clamp(mk_block_width(vm_value(row)) * 6.4f + 40.0f, 130.0f, 480.0f); }

static void lamp(int row, f32 x, f32 y, f32 s, f32 on, f32 wide, f32 cap)   /* green while it does something, dark when off */
{
    const char* v = vm_value(row);
    const int dead = vm_locked(row) || strcmp(v, "OFF") == 0 || strcmp(v, "NONE") == 0;
    const f32 b = row == V.row ? least(cap, vm_bump(V.r[row].k)) : 1.0f;   /* a new value jumps out, as a press does */
    const f32 px = word_width(row), k = 3.72f * s * b * wide / 512.0f, hy = 0.6115f * s * b, hx = px * k, hw = (px - 34.0f) * k;
    if (wide <= 0.0f) {
        return;
    }
    if (!dead) {
        vm_glow(x - hx, y - hy, x + hx, y + hy, least(0.2325f * s, hy * 0.9f), dimmed(0x008C00, on));
        vm_box(x - hx, y - hy, x + hx, y + hy, VM_FRONT, dimmed(0x008C00, on), 1.0f);
    }
    vm_sheet(x, y, hw, 0.4659f * s * b, 100.0f, 80.0f, VM_FRONT, 1.0f);
    vm_word(v, 0, 0, 100, 80, dead ? grey(0.47f * on) : 0);
    vm_sheet_end();
}

static void gauge(int row, f32 x, f32 y, f32 w, f32 on)   /* a mark for each choice, or a rule with its mark */
{
    const VmRow* r = &vm_row[row];
    const VmState* q = &V.r[row];
    const int dark = grey(0.3f * on), gold = dimmed(0xFFCC4D, on);
    int i, n = row == MU_VIDEO_WINDOW ? V.sizes : r->n;
    if (vm_locked(row) || n == 1) {
        return;
    }
    if (n == 0) {
        const f32 k = 2.0f * w / (r->hi - r->lo);
        block(x, y, w, 0.04f, dark, 1.0f);
        block(x - w, y, 0.045f, 0.14f, dark, 1.0f);
        block(x + w, y, 0.045f, 0.14f, dark, 1.0f);
        if (r->zero) {
            block(x - w - r->lo * k, y, 0.045f, 0.14f, dark, 1.0f);
        }
        block(x - w + (q->e - r->lo) * k, y, 0.1f, 0.2f, gold, 1.0f);
    } else {
        const f32 step = least(0.9f, 2.0f * w / n);
        for (i = 0; i < n; i++) {
            block(x + (i - (n - 1) * 0.5f) * step, y, step * 0.32f, 0.1f, i == q->v ? gold : dark, 1.0f);
        }
    }
}

static int choices(int row) { return row == MU_VIDEO_WINDOW ? V.sizes : vm_row[row].n == 0 ? 99 : vm_row[row].n; }

#define CHOSEN 1.06f   /* how much an object grows when chosen and when held, and the held box with it */
#define HELD 1.16f
#define HOLDS 0.22f

static Fit within(int row, f32 x0, f32 x1, f32 y0, f32 y1, f32 s)
{
    const VmRow* t = &vm_row[row];
    const f32 q = (51.0f - 18.4f) / (51.0f - VM_FRONT), w = x1 - x0, h = y1 - y0, near = 1.08f;
    Fit f;
    s = least(s, least(w / (t->tw * CHOSEN * near), h / (t->th * CHOSEN * near)));
    s = least(s, least((w + 2.0f * HOLDS) / (t->tw * HELD * near), (h + 2.0f * HOLDS) / (t->th * HELD * near)));
    f.s = s;
    f.x = (x0 + x1) * 0.5f * q;
    f.y = (y0 + y1) * 0.5f * q;
    f.mx = t->tx;
    f.my = t->ty;
    f.ls = f.bump = 1.0f;
    return f;
}

static Fit fit(int row, const Place* p)   /* its object and lamp inside its box */
{
    const int under = fabsf(p->lx - p->x) < 0.1f;
    const f32 arrows = choices(row) < 3 || vm_locked(row) ? 0.12f : 0.95f;
    const f32 room = least(p->lx - (under ? p->box[0] : p->box[0] + 3.2f), p->box[1] - p->lx) - arrows;
    const f32 ls = least(p->ls, room / vm_row[row].half), half = vm_row[row].half * ls;
    Fit f = under ? within(row, p->box[0] + 0.2f, p->box[1] - 0.2f, p->ly + 0.61f * p->ls + 0.12f, p->ny - 0.42f, p->s)
                  : within(row, p->box[0] + 0.2f, p->lx - half - arrows - 0.1f, p->box[2] + 0.15f, p->box[3] - 0.15f, p->s);
    f.ls = ls;
    f.bump = (room + arrows - 0.1f) / half;
    return f;
}

static void aim(f32 x0, f32 x1, f32 y0, f32 y1)
{
    P.want[0] = x0; P.want[1] = x1; P.want[2] = y0; P.want[3] = y1;
    P.wanted = 1;
}

static void hands(f32 x, f32 y, f32 s)   /* held: arrows on both sides of the lamp, the one just used further out */
{
    const VmState* r = &V.r[V.row];
    const f32 half = 3.72f * s * word_width(V.row) / 512.0f + 0.5f;
    int d;
    for (d = 0; d < 2; d++) {
        const f32 out = r->way == (d ? 1 : -1) ? 0.4f * vm_push(r->k) : 0.0f;
        vm_arrow(x + (d ? 1.0f : -1.0f) * (half + out), y, SAY_Z, d, vm_pulse(V.t));
    }
}

static f32 nudge(void) { return 2.4f * vm_shiver(V.no); }

static void object(int row, const Fit* f, f32 size, f32 dx, f32 on)
{
    vm_object(row, &P.o);
    vm_put(&P.o, f->x - size * f->mx + dx, f->y - size * f->my, size, on, row);
}

static void part(int row, int since, const Place* p)   /* since: frames since it began to come out */
{
    const int sel = row == V.row, held = sel && V.grab;
    const f32 k = vm_grow(since), wide = vm_rise((f32) (since - 3));
    const Fit f = fit(row, p);
    const f32 size = f.s * (held ? HELD : sel ? CHOSEN : 1.0f) * most(k, 0.01f);
    memcpy(V.box[row], p->box, sizeof V.box[row]);
    V.has[row] = 1;
    if (since <= 0) {
        return;
    }
    vm_object(row, &P.o);
    if (k < 1.0f) {   /* as Deflicker's cube comes out of its stand: straight, then turned */
        P.o.r[0] *= k; P.o.r[1] *= k; P.o.r[2] *= k;
        P.o.turn[1] -= P.o.yaw * (1.0f - k);
    }
    vm_put(&P.o, f.x - size * f.mx + (sel ? nudge() : 0.0f), f.y - size * f.my, size,
           (sel ? 1.0f : V.grab ? 0.34f : 0.58f) * (vm_locked(row) ? 0.55f : 1.0f), row);
    if (wide <= 0.0f) {
        return;
    }
    vm_side(vm_row[row].side, p->nx, p->ny,
            least(p->nw > 0.0f ? p->nw : 2.85f, least(p->box[1] - p->nx, p->nx - p->box[0]) - 0.22f) * wide, 0.36f, grey(sel ? 0.85f : 0.55f));
    lamp(row, p->lx, p->ly, f.ls, sel ? 1.0f : V.grab ? 0.36f : 0.6f, wide, f.bump);
    if (wide >= 1.0f) {
        gauge(row, p->gx, p->gy, p->gw > 0.0f ? p->gw : 1.9f, sel ? 1.0f : V.grab ? 0.4f : 0.6f);
        if (sel) {
            aim(p->box[0], p->box[1], p->box[2], p->box[3]);
            if (held) {
                hands(p->lx, p->ly, f.ls);
            }
        }
    }
}

static Place tall(f32 x, f32 y, f32 s)   /* the object above its lamp */
{
    const Place p = { x, y + 0.9f * s, s, x, y - 2.35f * s - 0.35f, 0.62f, x, y + 3.5f * s + 0.35f, x, y - 2.35f * s - 1.1f, 0, 0,
                      { x - 2.75f, x + 2.75f, y - 2.35f * s - 1.4f, y + 3.5f * s + 0.85f } };
    return p;
}

static Place flat(f32 x, f32 y, f32 s, f32 w, f32 h)   /* and beside it */
{
    const f32 m = x + 4.2f + (w - 4.3f) * 0.5f;
    const Place p = { x + 2.15f, y, s, m, y - 0.1f, least(0.8f, (w - 4.5f) / 7.44f), m, y + 1.05f, m, y - 1.0f, 0, 0,
                      { x, x + w, y - h, y + h } };
    return p;
}

static void cursor(void)   /* Melee's cream box: on the next part at once, the chosen row's flash closing over it */
{
    const f32 g = V.grab ? HOLDS + 5.0f * (vm_pulse(V.t) - 1.0f) : 0.0f, t = V.grab ? 0.11f : 0.055f;
    const f32 x0 = P.want[0], x1 = P.want[1], y0 = P.want[2], y1 = P.want[3];
    const f32 h = (y1 - y0) * 0.5f * vm_flash(V.on_at < V.tap ? V.on_at : V.tap);
    const int rgb = V.grab ? 0xFFB829 : CREAM;
    if (!P.wanted) {
        return;
    }
    P.wanted = 0;
    if (h > 0.01f) {
        block((x0 + x1) * 0.5f, (y0 + y1) * 0.5f, (x1 - x0) * 0.5f, h, CREAM, 0.3f);
    }
    block((x0 + x1) * 0.5f, y1 + g, (x1 - x0) * 0.5f + g + t, t, rgb, 1.0f);
    block((x0 + x1) * 0.5f, y0 - g, (x1 - x0) * 0.5f + g + t, t, rgb, 1.0f);
    block(x0 - g, (y0 + y1) * 0.5f, t, (y1 - y0) * 0.5f + g, rgb, 1.0f);
    block(x1 + g, (y0 + y1) * 0.5f, t, (y1 - y0) * 0.5f + g, rgb, 1.0f);
}

/* ---- the sample pictures: drawings of what a setting does, SW by SH ---- */

static void whole(int look) { vm_art(0, 0, FW, SH, 0, FW, 1.0f, look); }
static void pan(void) { vm_art(-36 + 36 * vm_cross(V.t), 0, FW + 40, SH, 0, FW, 1.0f, ART_PLAIN); }

static void window_at(f32 x, f32 y, f32 w, f32 h, f32 bar)
{
    if (bar > 1.0f) {
        vm_rect(x - 3, y - bar, w + 6, bar, 0x96A2A4, 1.0f);
        vm_rect(x + w - bar, y - bar + 4, bar - 5, bar - 8, 0xBE2822, 1.0f);
        vm_rounded_line(x, y, w, h, 0.5f, 6, 0x96A2A4, 1.0f);
    }
    vm_art(x, y, w, h, 0, SW, 1.0f, ART_PLAIN);
}

static void desk(void)
{
    int i;
    vm_rect(0, 0, SW, SH, 0x161C2E, 1.0f);
    for (i = 20; i < SW; i += 34) {
        vm_rect(i - 0.75f, 0, 1.5f, SH, 0x2C3858, 1.0f);
    }
    for (i = 14; i < SH; i += 34) {
        vm_rect(0, i - 0.75f, SW, 1.5f, 0x2C3858, 1.0f);
    }
}

static f32 size_place(void) { return V.sizes > 1 ? V.r[MU_VIDEO_WINDOW].e / (V.sizes - 1) : 1.0f; }

static void pc_picture(void)
{
    const VmState* d = &V.r[MU_VIDEO_DISPLAY];
    static const f32 grips[6][2] = { { 0, 0 }, { 1, 0 }, { 0, 1 }, { 1, 1 }, { 0.5f, 1 }, { 1, 0.5f } };
    const f32 k = least(1.0f, d->e);
    int i;
    desk();
    if (k < 0.98f) {
        const int at = V.r[MU_VIDEO_WINDOW].v < V.sizes ? V.r[MU_VIDEO_WINDOW].v : V.sizes - 1;
        const f32 a = V.sizes > 0 ? V.size[at][0] / (f32) V.size[at][1] : 1.2167f;
        const f32 h = least(238, 520 / a) * vm_mix(0.36f, 0.9f, size_place()), w = h * a;
        window_at(26, 40, w, h, 20);
        for (i = 0; i < 6; i++) {
            vm_rect(26 + grips[i][0] * w - 6, 40 + grips[i][1] * h - 6, 12, 12, 0xFFFFFF, 1.0f);
        }
        return;
    }
    window_at(0, 0, SW, SH, 0);
    if (d->v == 2 && d->k < 20) {
        vm_rect(0, 0, SW, SH, 0, d->k < 9 ? 1.0f : 1.0f - (d->k - 9) / 11.0f);
    }
}

static void scanlines(void)
{
    int y;
    if (V.r[MU_VIDEO_LINES].v) {
        for (y = 0; y < SH; y += 12) {
            vm_rect(0, y, SW, 6, 0, 0.55f);
        }
    } else {
        for (y = V.t / 6 % 2 * 5; y < SH; y += 10) {
            vm_rect(0, y, SW, 5, 0, 0.16f);
        }
    }
}

static void rays(int v)   /* a hit, sooner or later after the press */
{
    const f32 q = (V.t % 80 - (v == 0 ? 30 : 6)) / 26.0f;
    const int n = v == 2 ? 12 : 8;
    int i;
    whole(ART_PLAIN);
    if (q <= 0.0f || q >= 1.0f) {
        return;
    }
    for (i = 0; i < n; i++) {
        const f32 a = i / (f32) n * 2.0f * VM_PI, c = cosf(a), s = sinf(a), r0 = 20 + 60 * q, r1 = 34 + 110 * q;
        vm_line(300 + r0 * c, 128 + r0 * s, 300 + r1 * c, 128 + r1 * s, 9 * (1 - q) + 1, 0xFFFFFF, 1 - q);
    }
}

static void small_bars(void)   /* bars that move 8 pixels a frame: a flip inside the picture breaks them */
{
    const int sync = vm_tv() ? 3 : V.r[MU_VIDEO_SYNC].v;
    const f32 k = SW / 640.0f, f = vm_shown(MU_VIDEO_FLIP, 0) ? V.r[MU_VIDEO_FLIP].e : 0.0f, wait = V.r[MU_VIDEO_WAIT].e;
    f32 cut[4];
    int n = 1, i, x;
    cut[0] = 0.0f;
    if (sync == 0) {
        cut[n++] = (fmodf(V.t * 1.7f, 520.0f) - 20.0f) / 480.0f * SH;
    } else if (f > 0.3f) {
        cut[n++] = f / 10.0f * SH * 0.5f;
    } else if (vm_tv() && wait < 2.5f) {
        cut[n++] = SH - (3.0f - wait) * 9.0f * SH / 480.0f;
    }
    if (f < -0.3f) {
        cut[n++] = SH + f / 20.0f * SH * 0.6f;
    }
    for (i = 0; i < n; i++) {
        const f32 y = most(cut[i], 0.0f);
        vm_rect(0, y, SW, SH - y, 0x07070D, 1.0f);
        for (x = (V.t * 8 + (i ? 56 : 0)) % 80 - 80; x < 640; x += 80) {
            vm_rect(x * k, y, 16 * k, SH - y, 0xE8E8E8, 1.0f);
        }
    }
}

static void sync_picture(void)
{
    const f32 at = -36 + 36 * vm_cross(V.t), f = V.r[MU_VIDEO_FLIP].e;
    if (V.row == MU_VIDEO_TEAR) {
        small_bars();
    } else if (V.row == MU_VIDEO_REFLEX) {
        rays(V.r[MU_VIDEO_REFLEX].v);
    } else if (!vm_tv() && V.r[MU_VIDEO_SYNC].v == 0) {
        const f32 y = fmodf(V.t * 1.7f, SH + 60) - 30;
        pan();
        vm_sheet_clip(0, y, SW, SH);
        vm_art(at + 30, 0, FW + 40, SH, 0, FW, 1.0f, ART_PLAIN);
        vm_unclip();
    } else if (vm_shown(MU_VIDEO_FLIP, 0)) {
        whole(ART_PLAIN);
        if (fabsf(f) > 0.3f) {
            vm_sheet_clip(0, f > 0 ? f / 10 * SH * 0.5f : SH + f / 20 * SH * 0.6f, SW, SH);
            vm_art(-30, 0, FW, SH, 0, FW, 1.0f, ART_PLAIN);
            vm_unclip();
        }
    } else {
        pan();
    }
    if (vm_tv() && (V.row == MU_VIDEO_TEAR || V.row == MU_VIDEO_TOP || V.row == MU_VIDEO_BOTTOM)) {
        const f32 a = V.r[MU_VIDEO_TOP].e * 2.4f, b = V.r[MU_VIDEO_BOTTOM].e * 2.4f;
        vm_rect(0, 0, SW, a, 0xC82822, 0.72f);
        vm_rect(0, SH - b, SW, b, 0xC82822, 0.72f);
    }
}

static void hole(f32 x, f32 y, f32 w, f32 h, f32 wide, f32 dash, f32 gap)   /* something not drawn yet */
{
    f32 i;
    vm_rect(x, y, w, h, 0x101018, 1.0f);
    for (i = 0; i < w; i += dash + gap) {
        vm_rect(x + i, y - wide / 2, least(dash, w - i), wide, 0x6E6E7C, 1.0f);
        vm_rect(x + i, y + h - wide / 2, least(dash, w - i), wide, 0x6E6E7C, 1.0f);
    }
    for (i = 0; i < h; i += dash + gap) {
        vm_rect(x - wide / 2, y + i, wide, least(dash, h - i), 0x6E6E7C, 1.0f);
        vm_rect(x + w - wide / 2, y + i, wide, least(dash, h - i), 0x6E6E7C, 1.0f);
    }
}

static void picture_picture(int row)
{
    const VmState* r = &V.r[row];
    int i;
    if (vm_locked(row) && row != MU_VIDEO_AA && row != MU_VIDEO_RESOLUTION) {
        whole(ART_PLAIN);
        return;
    }
    switch (row) {
    case MU_VIDEO_RESOLUTION: {
        const int v = vm_locked(row) ? 1 : r->v;
        if (v == 0) {
            whole(ART_PLAIN);
        } else {
            vm_art_blocks(0, 0, SW, SH, 34 * v);
        }
        break;
    }
    case MU_VIDEO_AA:
        whole(ART_PLAIN);
        vm_rect(0, 0, SW, SH, 0, 0.45f);
        vm_edges(SW / 2, SH / 2, 118, 1 << (vm_locked(row) ? 0 : r->v));
        break;
    case MU_VIDEO_TEXTURES:
        whole(ART_PLAIN);
        vm_floor(0, SH - 176, SW, 176, r->v);
        break;
    case MU_VIDEO_SHADERS:
        whole(ART_PLAIN);
        if (r->v == 0 && V.t % 75 < 38) {
            hole(232, 44, 116, 170, 3, 12, 9);
        }
        break;
    case MU_VIDEO_RENDERER:
        whole(ART_PLAIN);
        for (i = r->k * 60 / 24; i < 60; i++) {
            vm_rect(i % 10 * SW / 10.0f, i / 10 * SH / 6.0f, SW / 10.0f + 1, SH / 6.0f + 1, 0x0A0A10, 1.0f);
        }
        break;
    default:   /* Deflicker */
        whole(ART_PLAIN);
        if (r->v) {
            vm_art(0, -1.6f, FW, SH, 0, FW, 0.5f, ART_PLAIN);
            vm_art(0, 1.6f, FW, SH, 0, FW, 0.5f, ART_PLAIN);
        }
        break;
    }
}

static void beam_picture(void)   /* a bright line, and behind it a light that fades sooner the clearer the motion */
{
    enum { N = 48 };
    const int d = V.r[MU_VIDEO_SCAN].v, down = d < 3, back = d == 2 || d == 4;
    const f32 k = fmodf(V.t % 90 / 90.0f + V.r[MU_VIDEO_START].v / 100.0f, 1.0f);
    const f32 tail = vm_mix(0.12f, 0.95f, (V.r[MU_VIDEO_BRIGHT].v - 10) / 90.0f), l = down ? SH : SW;
    f32 c;
    int i;
    whole(ART_GAMMA);
    if (d == 0) {
        vm_rect(0, 0, SW, SH, 0, 0.85f * (1.0f - most(0.0f, 1.0f - V.t % 30 / 30.0f / tail)));
        return;
    }
    for (i = 0; i < N; i++) {
        const f32 p = i / (f32) N, b = fmodf(k - p + 1.0f, 1.0f), a = 0.88f * (1.0f - most(0.0f, 1.0f - b / tail));
        c = (back ? 1.0f - p - 1.0f / N : p) * l;
        if (down) {
            vm_rect(0, c, SW, l / N, 0, a);
        } else {
            vm_rect(c, 0, l / N, SH, 0, a);
        }
    }
    c = (back ? 1.0f - k : k) * l;
    if (down) {
        vm_rect(0, c - 2, SW, 4, 0xFFFFFF, 0.8f);
    } else {
        vm_rect(c - 2, 0, 4, SH, 0xFFFFFF, 0.8f);
    }
}

/* The sample screen's grey edge and its word, as Melee's, 700 by 362, and in it the picture: draw it, then framed_end(). */
static void framed(f32 x, f32 y, f32 hw, f32 hh)
{
    vm_sheet(x, y, hw, hh, 700, 362, VM_FRONT, 0.9f);
    vm_rounded(3, 3, 694, 356, 26, 0x697577, 1.0f);
    vm_rounded(20, 42, 660, 294, 16, 0x242A2C, 1.0f);
    vm_word("SAMPLE", 64, 13, 178, 24, 0x3E4648);
    vm_sheet_end();
    vm_sheet(x, y + hh - 189.0f * hh / 181.0f, hw * 650.0f / 700.0f, hh * 286.0f / 362.0f, SW, SH, VM_FRONT, 0.9f);
}

static void framed_end(void)   /* its corners, round */
{
    const f32 rx = 13.0f * SW / 650.0f, ry = 13.0f;
    int c, i;
    for (c = 0; c < 4; c++) {
        const f32 x = c & 1 ? SW : 0, y = c & 2 ? SH : 0, dx = c & 1 ? -1 : 1, dy = c & 2 ? -1 : 1;
        f32 p[9][2];
        p[0][0] = x;
        p[0][1] = y;
        for (i = 0; i < 8; i++) {
            const f32 a = i / 7.0f * VM_PI * 0.5f;
            p[i + 1][0] = x + dx * rx * (1.0f - cosf(a));
            p[i + 1][1] = y + dy * ry * (1.0f - sinf(a));
        }
        vm_poly(p, 9, 0x242A2C, 1.0f);
    }
    vm_sheet_end();
}

/* Time running left: the screen's flips above, the game's frames below, and what is left between them is the latency. */
static void filmstrip(f32 x, f32 y, f32 hw, f32 hh, f32 on)
{
    static const u8 loads[6] = { 0, 2, 4, 6, 8, 12 }, rooms[4] = { 0, 1, 2, 4 };
    const int tv = vm_tv(), v = tv ? 3 : V.r[MU_VIDEO_SYNC].v, step = 230, around = V.t * 2 / (step * 4) * 4;
    const f32 o = (f32) -(V.t * 2 % (step * 4)), late = v == 3 ? 1.0f : v == 2 ? V.r[MU_VIDEO_VRRDELAY].e : 0.0f;
    const int extra = tv ? rooms[V.r[MU_VIDEO_ROOM].v & 3] : 0;
    const f32 slack = tv ? 8 + V.r[MU_VIDEO_BUDGET].v * 12 + V.r[MU_VIDEO_WAIT].e * 1.5f : 14;
    int i, q;
    vm_sheet(x, y, hw, hh, 1040, 260, VM_FRONT, on);
    vm_rounded(3, 3, 1034, 254, 46, 0, 1.0f);
    vm_word("SCREEN", 34, 24, 130, 26, 0x777777);
    vm_word("GAME", 34, 210, 92, 26, 0x777777);
    if (V.full) {
        vm_word("DRAWING", 860, 24, 146, 26, 0x777777);
    }
    for (i = 0; i < 9; i++) {
        const f32 drift = v == 0 ? i * 53 % 190 : v == 2 ? 26 * sinf(i * 1.57f) : 0.0f, fx = o + i * step + (v == 2 ? drift : 0.0f);
        const f32 w = 96 + ((around + i) % 4 == 1 ? loads[V.r[MU_VIDEO_LOAD].v % 6] * 8 : 0);
        const f32 b = v == 0 ? o + i * step + drift : fx + vm_mix(16, step - w - slack - extra * 14, late);
        const f32 next = fx + step + (v == 2 ? 26 * sinf((i + 1) * 1.57f) - drift : 0.0f), idle = next - (b + w + extra * 14);
        const f32 mark[3][2] = { { fx - 20, 62 }, { fx + 20, 62 }, { fx, 88 } };
        vm_rect(fx - 4, 62, 8, 78, 0xE9E9E9, 1.0f);
        vm_poly(mark, 3, 0xE9E9E9, 1.0f);
        if (v != 0 && idle > 1.0f) {
            vm_rect(b + w + extra * 14, 172, idle, 8, 0xBE2822, 0.8f);
        }
        for (q = 0; q < extra; q++) {
            vm_rounded(b + q * 14, 148, 11, 54, 4, 0x6E5422, 1.0f);
        }
        vm_rounded(b + extra * 14, 148, w, 54, 10, 0xD6A83E, 1.0f);
    }
    vm_rounded_line(5, 5, 1030, 250, 44, 8, 0xFFFFFF, 1.0f);
    vm_sheet_end();
}

/* ---- the sections ---- */

#define BAR(w, h, d, col, x, y, z) vm_add(o, vm_bar(w, h, d), col, x, y, z)
#define DISC(r, d, col, x, y, z) vm_add(o, vm_disc(r, 0, d), col, x, y, z)

static void display_solid(int kind, VmObj* o)   /* a monitor, a television, a television with a MiSTer on it */
{
    int i;
    vm_new(o);
    if (kind == 0) {
        BAR(5.5f, 0.3f, 0.6f, GOLD, 0, 1.8f, 0);
        BAR(5.5f, 0.3f, 0.6f, GOLD, 0, -1.3f, 0);
        BAR(0.3f, 3.4f, 0.6f, GOLD, -2.6f, 0.25f, 0);
        BAR(0.3f, 3.4f, 0.6f, GOLD, 2.6f, 0.25f, 0);
        BAR(4.95f, 2.85f, 0.1f, DARK, 0, 0.25f, -0.1f);
        BAR(0.8f, 0.5f, 0.5f, GOLD, 0, -1.65f, -0.1f);
        BAR(2.6f, 0.22f, 1.1f, GOLD, 0, -1.95f, 0);
        return;
    }
    BAR(5.3f, 0.55f, 1.6f, GOLD, 0, 1.95f, 0);
    BAR(5.3f, 0.55f, 1.6f, GOLD, 0, -1.4f, 0);
    BAR(0.55f, 3.4f, 1.6f, GOLD, -2.4f, 0.28f, 0);
    BAR(1.2f, 3.4f, 1.6f, GOLD, 2.1f, 0.28f, 0);
    BAR(3.8f, 2.9f, 0.1f, DARK, -0.35f, 0.28f, 0.5f);
    DISC(0.36f, 0.4f, DARK, 2.1f, 1.25f, 0.8f);
    BAR(0.1f, 0.5f, 0.3f, RED, 2.1f, 1.25f, 1.02f)->r[2] = V.r[MU_VIDEO_TVTYPE].e * -0.8f;
    DISC(0.3f, 0.4f, DARK, 2.1f, 0.35f, 0.8f);
    for (i = 0; i < 4; i++) {
        BAR(0.8f, 0.1f, 0.1f, DARK, 2.1f, -0.35f - i * 0.22f, 0.82f);
    }
    if (kind == 1) {
        BAR(0.1f, 1.3f, 0.1f, GOLD, -0.6f, 2.7f, -0.4f)->r[2] = 0.6f;
        BAR(0.1f, 1.3f, 0.1f, GOLD, 0.4f, 2.7f, -0.4f)->r[2] = -0.6f;
    } else {
        BAR(2.6f, 0.55f, 1.3f, GOLD, -1, 2.55f, 0);
        DISC(0.13f, 0.2f, V.t % 20 < 10 ? RED : DARK, -0.1f, 2.55f, 0.66f);
        BAR(1.5f, 0.1f, 0.1f, DARK, 1, 2.45f, 0.2f);
        BAR(0.24f, 0.2f, 0.2f, RED, 0.4f + V.t % 40 / 40.0f * 1.3f, 2.45f, 0.3f);
    }
}

static int since(int i) { return V.at - 7 - 2 * i; }   /* two after the one before, as Erase Data's rows */

static int find(const u8* list, int n, int row)
{
    int i;
    for (i = 0; i < n && list[i] != row; i++) {
    }
    return i < n ? i : 0;
}

/* The display on the right, its settings down the left; Output turns the display round and another comes. */
static void screen_page(const u8* l, int n, f32 k, int gone)
{
    enum { SEEN = 4 };
    const int turning = V.set_at < 15, i = find(l, n, V.row);
    const f32 q = vm_over(V.set_at), a = !turning ? 0.0f : (q < 0.5f ? q : q - 1.0f) * VM_PI;
    const int kind = turning && q < 0.5f ? V.set_was : V.r[MU_VIDEO_OUTPUT].v;
    const f32 x = 5.6f + 22.0f * (1.0f - k), y = kind ? 0.1f : 1.0f, s = kind ? 1.95f : 2.15f, u = 1.17f * s;
    f32 roll;
    int j;
    V.top = V.top < i - SEEN + 1 ? i - SEEN + 1 : V.top;
    V.top = V.top > i ? i : V.top;
    V.top = V.top > n - SEEN ? n - SEEN : V.top;
    V.top = V.top < 0 ? 0 : V.top;
    roll = move(&P.roll, (f32) V.top, 5, vm_rise);
    display_solid(kind, &P.o);
    P.o.r[1] = a;
    vm_put(&P.o, x, y, s, 1.0f, -1);
    if (fabsf(a) < 0.12f) {
        if (kind == 0) {
            vm_sheet(x, y + 0.25f * u, 2.46f * u, 1.4f * u, SW, SH, 18.4f - 0.04f * u, 0.92f);
            pc_picture();
        } else {
            vm_sheet(x - 0.35f * u, y + 0.28f * u, 1.84f * u, 1.38f * u, 384, SH, 18.4f + 0.56f * u, 0.92f);
            vm_sheet_move(-96, 0);
            whole(ART_PLAIN);
            scanlines();
        }
        vm_sheet_end();
    }
    if (n > SEEN) {
        vm_clip(-40, -7.22f, 40, 8.17f, VM_FRONT);
    }
    for (j = 0; j < n; j++) {
        const f32 at = n < 4 ? 5.1f - j * 4.9f : 5.9f - (j - roll) * 3.62f;
        if (at < 9.5f && at > -8.5f) {
            const Place p = flat(-13.7f, at, n < 4 ? 0.66f : 0.5f, 9.6f, n < 4 ? 2.1f : 1.65f);
            part(l[j], gone ? 99 : since(j), &p);
        }
    }
    if (n > SEEN) {
        vm_unclip();
        if (V.top > 0) {
            vm_arrow(-14.2f, 8, 17.4f, 2, vm_pulse(V.t));
        }
        if (V.top < n - SEEN) {
            vm_arrow(-14.2f, -6.6f, 17.4f, 3, vm_pulse(V.t));
        }
    }
}

/* The picture, the film of flips under it, the clockwork below; what tunes them on the right. */
static void sync_page(const u8* l, int n, f32 k, int gone)
{
    static const f32 rows[4][4] = { { 1.2f }, { 3.6f, -2 }, { 5, 0.6f, -3.8f }, { 5.65f, 2.1f, -1.45f, -5 } };
    static const Place clock = { -10.6f, -4.55f, 0.58f, -4.4f, -4.7f, 0.85f, -4.4f, -3.4f, -4.4f, -6, 2.4f, 0, { -13.7f, -0.7f, -6.75f, -2.75f } };
    const f32 x = -7.2f - 20.0f * (1.0f - k);
    int j, m = n - 1 < 4 ? n - 2 : 3;
    framed(x, 4.55f, 6.5f, 3.36f);
    sync_picture();
    framed_end();
    filmstrip(x, -0.75f, 6.5f, 1.62f, 0.85f);
    part(MU_VIDEO_SYNC, gone ? 99 : since(0), &clock);
    for (j = 0; j < n - 1; j++) {   /* the first is Sync itself */
        const Place p = vm_tv() ? tall(j % 2 ? 10.6f : 4.0f, 5.55f - j / 2 * 4.95f, 0.42f)
                                : flat(1, rows[m][j & 3], n - 1 > 3 ? 0.56f : 0.68f, 12.8f, 1.6f);
        part(l[j + 1], gone ? 99 : since(j + 1), &p);
    }
}

/* The picture in its own frame; its controls stand where they pull. */
static void shape_page(const u8* l, int n, f32 k, int gone)
{
    static const f32 grip[3][2] = { { 0, -0.45f }, { 0.62f, 0 }, { 0, 0.45f } };
    const f32 as[5] = { V.r[MU_VIDEO_WIDE].v ? 16.0f / 9.0f : 73.0f / 60.0f, 73.0f / 60.0f, 4.0f / 3.0f, 16.0f / 9.0f, 2.02f };
    const int tv = vm_tv(), mister = V.r[MU_VIDEO_OUTPUT].v == 2, crt = tv && !mister;
    const f32 to = move(&P.wa, as[V.r[MU_VIDEO_ASPECT].v], 5, vm_rise), h = 6.5f * k, w = h * (crt ? 4.0f / 3.0f : to), y = tv ? 2.7f : 1.1f;
    const f32 see = SH * vm_mix(73.0f / 60.0f, 16.0f / 9.0f, V.r[MU_VIDEO_WIDE].e), from = SW / 2 - see / 2, u = 1.0f / 1.17f;
    const int pulled = V.row == MU_VIDEO_ASPECT || V.row == MU_VIDEO_WIDTH;
    const f32 out = pulled ? 0.35f * vm_push(V.r[V.row].k) : 0.0f;
    VmObj* o = &P.o;
    int d, j;
    vm_new(o);
    vm_add(o, vm_cut(w * u + 0.3f, 0.5f, 0.9f), GOLD, 0, (h / 2 + 0.25f) * u, 0);
    vm_add(o, vm_cut(w * u + 0.3f, 0.5f, 0.9f), GOLD, 0, -(h / 2 + 0.25f) * u, 0);
    {
        VmPart* p = BAR(1, 1, 0.1f, DARK, 0, 0, -0.3f);
        p->s[0] = w * u;
        p->s[1] = h * u;
    }
    for (d = -1; d <= 1; d += 2) {
        VmPart* p;
        vm_add(o, vm_cut(0.5f, h * u + 1, 1.1f), GOLD, d * (w / 2 + 0.25f) * u, 0, 0);
        p = vm_add(o, vm_solid(5, grip, 3, 0.5f, 0.08f), RED, d * ((w / 2 + 0.55f) * u + out), 0, 0.3f);
        p->r[2] = d < 0 ? VM_PI : 0;
        p->s[0] = pulled ? 0.8f : 0.4f;
        p->s[1] = pulled ? 1.7f : 1.1f;
    }
    vm_put(o, 0, y, 1, 1, -1);
    if (h > 0.1f) {
        vm_sheet(0, y, w / 2, h / 2, SW, SH, SLIDE_Z, 0.92f);
        vm_rect(0, 0, SW, SH, 0, 1.0f);
        if (tv) {
            const f32 ww = SW * V.r[MU_VIDEO_WIDTH].e / 100;
            vm_art((SW - ww) / 2 + V.r[MU_VIDEO_HPOS].e * 1.6f, V.r[MU_VIDEO_VPOS].e * 1.9f, ww, SH, from, from + see, 1.0f, ART_PLAIN);
        } else {
            vm_art(0, 0, SW, SH, from, from + see, 1.0f, ART_PLAIN);
        }
        vm_sheet_end();
    }
    for (j = 0; j < n; j++) {
        const int r = l[j];
        const Place p = r == MU_VIDEO_ASPECT ? (mister ? tall(-11.2f, 5.2f, 0.45f) : tall(-11, tv ? 2.6f : 0.8f, 0.7f))
                      : r == MU_VIDEO_WIDTH ? (mister ? tall(-11.2f, -0.2f, 0.45f) : tall(-11, 2.6f, 0.7f))
                      : r == MU_VIDEO_WIDE ? tall(11, tv ? 2.6f : 0.8f, 0.7f)
                      : flat(r == MU_VIDEO_HPOS ? -13.7f : 0.7f, -4.95f, 0.55f, 13, 1.6f);
        part(r, gone ? 99 : since(j), &p);
    }
}

/* A ring of objects: up and down turn it, the one in front is set. */
static void ring_one(int row, f32 a, f32 k)
{
    const f32 c = cosf(a), near = (1.0f + c) / 2.0f, s = vm_mix(0.3f, 0.74f, near) * k, x = 11.2f * sinf(a), y = vm_mix(1.9f, -1.67f, near);
    const Fit f = within(row, -3.25f, 3.25f, -4.2f, 0.9f, 0.74f);
    const int sel = row == V.row;
    Fit at = f;
    at.x = x;
    at.y = y;
    object(row, &at, f.s * s / 0.74f, sel ? nudge() : 0.0f,
           (sel ? 1.0f : vm_mix(0.16f, 0.62f, near)) * (vm_locked(row) ? 0.55f : 1.0f) * (V.grab && !sel ? 0.5f : 1.0f));
    if (c > 0.2f && !sel) {
        vm_side(vm_row[row].side, x, y - 2.5f * s - 0.55f, 2.4f, 0.31f, grey(0.45f));
        lamp(row, x, y - 2.5f * s - 1.25f, 0.5f, 0.5f, 1.0f, 9.0f);
    }
}

static void picture_page(const u8* l, int n, f32 k, int gone)
{
    f32 a[MU_VIDEO_SETTINGS];
    u8 order[MU_VIDEO_SETTINGS];
    const int i = find(l, n, V.row), row = vm_row[V.row].sec == PICTURE ? V.row : l[0];
    int j, m, by;
    f32 now;
    if (P.ring.on != V.visit) {
        V.ring_i = V.ring_n = i;
    }
    by = ((i - V.ring_i) % n + n) % n;   /* the short way round */
    V.ring_n += by > n / 2 ? by - n : by;
    V.ring_i = i;
    now = move(&P.ring, (f32) V.ring_n, 10, vm_turn);
    for (j = 0; j < n; j++) {   /* the furthest first */
        a[j] = (j - now) / n * 2.0f * VM_PI;
        for (m = j; m > 0 && cosf(a[order[m - 1]]) > cosf(a[j]); m--) {
            order[m] = order[m - 1];
        }
        order[m] = (u8) j;
    }
    for (j = 0; j < n && cosf(a[order[j]]) < -0.2f; j++) {
        ring_one(l[order[j]], a[order[j]], k);
    }
    framed(24.0f * (1.0f - k), 4.85f, 6.7f, 3.46f);
    picture_picture(row);
    framed_end();
    for (; j < n; j++) {
        ring_one(l[order[j]], a[order[j]], k);
    }
    if (!gone && row == V.row) {
        const f32 half = vm_row[row].half, ls = least(0.84f, (3.4f - (choices(row) == 2 ? 0.12f : 0.95f)) / half);
        vm_side(vm_row[row].side, 0, -6.6f, 3.2f, 0.38f, grey(0.85f));
        lamp(row, 0, -4.85f, ls, 1.0f, 1.0f, 3.4f / half / ls);
        gauge(row, 0, -5.85f, 2.8f, 1.0f);
        aim(-3.5f, 3.5f, -7.1f, 1.05f);
        if (V.grab) {
            hands(0, -4.85f, ls);
        } else {
            vm_arrow(-4.1f, -2.5f, SAY_Z, 0, vm_pulse(V.t));
            vm_arrow(4.1f, -2.5f, SAY_Z, 1, vm_pulse(V.t));
        }
    }
}

/* A television: its picture, its power switch, and a shutter that rolls up off the knobs. */
static void motion_page(const u8* l, int n, f32 k, int gone)
{
    static const f32 bars[9][6] = {   /* w, h, d, x, y, z */
        { 27, 0.45f, 1, 0, 7.45f, 0 }, { 27, 0.45f, 1, 0, -6.7f, 0 }, { 0.45f, 14.2f, 1, -13.3f, 0.37f, 0 }, { 0.45f, 14.2f, 1, 13.3f, 0.37f, 0 },
        { 0.4f, 13.8f, 0.9f, 1.9f, 0.37f, 0 }, { 14.8f, 0.35f, 0.9f, -5.7f, -1.95f, 0 }, { 14.8f, 9, 0.1f, -5.7f, 2.7f, -0.3f },
        { 11, 13.8f, 0.1f, 7.6f, 0.37f, -0.3f }, { 14.8f, 4.4f, 0.1f, -5.7f, -4.3f, -0.3f },
    };
    static const Place power = { -10.9f, -4.4f, 0.58f, -4, -4.6f, 0.85f, -4, -3.1f, -4, -5.9f, 0, 0, { -12.8f, 1.35f, -6.3f, -2.4f } };
    const f32 up = move(&P.shut, vm_pc() && V.r[MU_VIDEO_BEAM].v ? 1.0f : 0.0f, 10, straight), away = 32.0f * (1.0f - k), u = 1.0f / 1.17f;
    VmObj* o = &P.o;
    int i;
    vm_new(o);
    for (i = 0; i < 9; i++) {
        const f32* b = bars[i];
        vm_add(o, vm_cut(b[0] * u, b[1] * u, b[2]), i < 6 ? GOLD : i == 6 ? DARK : 0x09090C, b[3] * u, b[4] * u, b[5]);
    }
    vm_put(o, away, 0, 1, 1, -1);
    block(7.6f + away, 0.37f, 5.35f, 6.7f, 0x08080D, 1.0f);
    block(-5.7f + away, -4.3f, 7.15f, 2.05f, 0x08080D, 1.0f);
    vm_sheet(-5.7f + away, 2.72f, 7.1f, 4.3f, SW, SH, VM_FRONT, 0.92f);
    if (V.row == MU_VIDEO_LCD && vm_shown(MU_VIDEO_LCD, 0)) {
        const f32 e = V.r[MU_VIDEO_LCD].e;
        whole(ART_PLAIN);
        if (e < 0.98f) {
            vm_art(40, -14, FW, SH, 0, FW, 0.34f * (1 - e), ART_PLAIN);
            vm_art(-34, 10, FW, SH, 0, FW, 0.34f * (1 - e), ART_PLAIN);
        }
    } else if (vm_pc() && V.r[MU_VIDEO_BEAM].v) {
        beam_picture();
    } else {
        whole(ART_PLAIN);
    }
    vm_sheet_end();
    part(MU_VIDEO_BEAM, gone ? 99 : since(0), &power);
    vm_clip(2.15f, -6.35f, 13, 7.15f, VM_FRONT);
    if (up > 0.05f) {
        for (i = 0; i < n - 1; i++) {
            const f32 y = i / 2 * 4.5f;
            Place p = tall(i % 2 ? 10.3f : 4.85f, 4.85f - y, 0.36f);
            p.nw = 2.45f;
            p.box[0] = i % 2 ? 7.75f : 2.3f;
            p.box[1] = i % 2 ? 12.85f : 7.4f;
            p.box[2] = 2.72f - y;
            p.box[3] = 6.98f - y;
            part(l[i + 1], gone ? 99 : since(i + 1), &p);
        }
    }
    if (up < 0.99f) {
        vm_new(o);
        for (i = 0; i < 13; i++) {
            vm_add(o, vm_cut(11 * u, 1.02f * u, 0.4f), 0x806834, 7.6f * u, (6.9f - i * 1.08f + up * 15) * u, 0.4f);
        }
        vm_add(o, vm_cut(3 * u, 0.5f * u, 0.8f), RED, 7.6f * u, (6.9f - 12.1f * 1.08f + up * 15) * u, 0.6f);
        vm_put(o, away, 0, 1, 0.85f, -1);
    }
    vm_unclip();
}

static void section(int sec, f32 k, int gone)
{
    static void (*const pages[SECTIONS])(const u8*, int, f32, int) = { screen_page, sync_page, shape_page, picture_page, motion_page };
    u8 l[MU_VIDEO_SETTINGS];
    const int n = vm_live(sec, 0, l);
    memset(V.has, 0, sizeof V.has);
    pages[sec](l, n, k, gone);
}

/* What the buttons do here. */
static char* doing(char* to)
{
    const int row = V.row, n = choices(row);
    to[0] = 0;
    if (vm_locked(row)) {
        return to;
    }
    if (V.grab) {
        strcpy(to, "Stick: Move   A: Done   B: Undo");
    } else if (row == MU_VIDEO_MISTER) {
        strcpy(to, V.looking ? "" : V.r[row].v ? "A: Automatic" : "A: Look");
    } else if (n == 2) {
        const char* const* name = vm_about[row].name;
        const int off = strcmp(name[0], "Off") == 0;
        sprintf(to, "A: %s / %s", name[off], name[!off]);
    } else if (n != 1) {
        strcpy(to, "A: Change");
    }
    return to;
}

static void section_page(void)
{
    char a[96], b[64];
    section(V.sec, vm_slide(V.at - 2), 0);
    cursor();
    doing(b);
    if (V.grab) {
        strcpy(a, b);
    } else if (V.row == MU_VIDEO_TEAR) {
        strcpy(a, "A: Start   X: Details");
    } else {
        sprintf(a, "%s%sY: Full screen   X: Details", b, b[0] ? "   " : "");
    }
    vm_text(vm_say(V.row), -9.45f, -7.92f, 18.9f, 0.7f, SAY, 17.0f, 1);
    vm_text(a, -9.45f, -9.03f, 18.9f, 0.7f, HINT, 17.0f, 1);
}

/* ---- the list: Melee's own plates (MenMainConTop_Top's, a MenMainCursor_Top on each) and its window ---- */

static f32 loop(int t, int a, int b, int l) { return (f32) (t <= b - a ? a + t : l + (t - (b - a)) % (b - l)); }

static void hide(HSD_JObj* j, int on)
{
    if (j != NULL) {
        if (on) {
            HSD_JObjSetFlags(j, JOBJ_HIDDEN);
        } else {
            HSD_JObjClearFlags(j, JOBJ_HIDDEN);
        }
    }
}

static void plates(int t, int start, int hover)   /* start: 320 and 360 coming, 340 and 380 going */
{
    static const u8 places[5] = { 0, 1, 2, 4, 5 };
    const int gone = start == 340 || start == 380, n = V.since[hover];
    HSD_TObj* window;
    int k;
    mk_pose(V.plates, 0.0f);
    mk_pose(mk_joint(V.plates, 3), (f32) (start + (t < 19 ? t : 19)));
    for (k = 4; k < 14; k++) {
        mk_pose(mk_joint(V.plates, k), 5.0f);
    }
    mk_pose(mk_joint(V.plates, 14), loop(gone ? 60 : t < n ? t : n, 1400, 1449, 1420));
    hide(mk_joint(V.plates, 14), gone);
    window = mk_tobj_of(V.plates, 40, 0);
    if (window != NULL && window->imagetbl != NULL) {
        const DISC_PTR(struct HSD_ImageDesc)* at = (const void*) window->imagetbl;
        HSD_ImageDesc* d = vm_next_picture(hover, DP(at[6]));   /* Screen Display's own: its frame and icons */
        if (d != NULL) {
            window->imagedesc = d;
        }
    }
    mk_show(V.plates, 0.0f, 0.0f);
    for (k = 0; k < 5; k++) {
        const int on = k == hover, m = gone ? 999 : V.since[k];
        HSD_JObj* place = mk_joint(V.plates, 4 + k);
        HSD_TObj* label;
        Mtx view, at;
        mk_pose(V.cursor, (f32) (80 + 2 * places[k]));
        mk_pose(mk_joint(V.cursor, 2), (f32) ((on ? 50 : 0) + V.t % 50));
        mk_pose(mk_joint(V.cursor, 3), on ? 1.0f : 0.0f);
        mk_pose(mk_joint(V.cursor, 4), on ? loop(m, 50, 250, 50) : (f32) (m < 49 ? m : 49));
        mk_pose(mk_joint(V.cursor, 9), (f32) (m < 10 ? m : 10));
        hide(mk_joint(V.cursor, 11), 1);
        hide(mk_joint(V.cursor, 9), !on || m > 10);
        label = mk_tobj_of(V.cursor, 3, 0);
        if (label != NULL) {
            label->imagedesc = vm_word_label(1 + k);
        }
        HSD_CObjGetViewingMtx(HSD_CObjGetCurrent(), view);
        HSD_JObjSetupMatrix(place);
        MTXConcat(view, place->mtx, at);
        HSD_JObjDispAll(V.cursor, at, HSD_TRSP_OPA | HSD_TRSP_XLU | HSD_TRSP_TEXEDGE, 0);
        HSD_CObjEndCurrent();
    }
}

static void list_page(void)
{
    plates(V.at, V.back ? 360 : 320, V.sec);
    mk_start();
    vm_text(vm_section_says[V.sec], -9.5f, -9.1f, 19, 0.7f, SAY, 17.0f, 1);
}

static void leaving(void)   /* the page just left, for the frames its going takes */
{
    if (V.out == PAGE_LIST && V.out_at < 20) {
        plates(V.out_at, V.page == PAGE_OPTIONS ? 380 : 340, V.sec);
        mk_start();
    } else if (V.out >= 0 && V.out_at < 6) {
        section(V.out, 1.0f - vm_leave(V.out_at), 1);
        P.wanted = 0;
    }
}

/* ---- the whole screen: the pattern is the game's own drawing, so what the settings do to it is real ---- */

static void full_scene(f32 w, f32 h)
{
    vm_art(0, 0, w, h, 47, 531, 1.0f, ART_PLAIN);
}

static void full_sync(f32 w, f32 h)
{
    const VmState *top = &V.r[MU_VIDEO_TOP], *bottom = &V.r[MU_VIDEO_BOTTOM];
    const f32 l = h / 240.0f;
    int x;
    vm_rect(0, 0, w, h, 0x07070D, 1.0f);
    for (x = V.t * 8 % 80 - 80; x * 2 < w; x += 80) {
        vm_rect(x * 2, 0, 32, h, 0xE8E8E8, 1.0f);
    }
    if (vm_tv()) {   /* red: the lines the TV should hide; green: the first that must show */
        vm_rect(0, 0, w, top->e * l, 0xE61E1E, 1.0f);
        vm_rect(0, h - bottom->e * l, w, bottom->e * l, 0xE61E1E, 1.0f);
        vm_rect(0, top->e * l, w, l, 0x3CF05A, 1.0f);
        vm_rect(0, h - (bottom->e + 1) * l, w, l, 0x3CF05A, 1.0f);
    }
    if (V.s.tear_line >= 0 && V.s.tear_lines > 0) {
        const f32 y = V.s.tear_line / (f32) V.s.tear_lines * h;
        vm_rect(0, y - 6, 96, 12, 0xFFDC00, 1.0f);
        vm_rect(w - 96, y - 6, 96, 12, 0xFFDC00, 1.0f);
    }
}

static void full_shape(f32 w, f32 h)   /* squares and a circle, right when the picture has the shape the game is made for */
{
    static const int colors[8] = { 0xFFFFFF, 0xE0C020, 0x20B8C0, 0x20B040, 0xB030A8, 0xC02C24, 0x2838C0, 0 };
    const f32 shape = V.r[MU_VIDEO_WIDE].v ? 16.0f / 9.0f : 73.0f / 60.0f, cy = h / 12, cx = w / (12 * shape);
    int i;
    vm_rect(0, 0, w, h, 0x101626, 1.0f);
    for (i = 1; i * cx < w / 2; i++) {
        vm_rect(w / 2 + i * cx - 1, 0, 2, h, 0x5C6A8C, 1.0f);
        vm_rect(w / 2 - i * cx - 1, 0, 2, h, 0x5C6A8C, 1.0f);
    }
    for (i = 1; i < 12; i++) {
        vm_rect(0, i * cy - 1, w, 2, 0x5C6A8C, 1.0f);
    }
    vm_rect(w / 2 - 2, 0, 4, h, 0xE8E8E8, 1.0f);
    vm_rect(0, h / 2 - 2, w, 4, 0xE8E8E8, 1.0f);
    vm_ring(w / 2, h / 2, 5 * cx, 5 * cy, 4, 0xE8E8E8, 1.0f);
    for (i = 0; i < 8; i++) {
        vm_rect(w / 2 + (i - 4) * cx, 3 * cy, cx, cy, colors[i], 1.0f);
        vm_rect(w / 2 + (i - 4) * cx, 4 * cy, cx, cy, grey(i / 7.0f), 1.0f);
    }
    vm_rounded_line(4, 4, w - 8, h - 8, 0.5f, 8, 0x3CF05A, 1.0f);
}

static void full_picture(f32 w, f32 h)
{
    int i;
    vm_real_floor();
    vm_rect(0, 0, w, h * 0.5f, 0x101626, 1.0f);
    vm_art(w * 0.5f, 0, w * 0.5f, h * 0.45f, 0, SW, 1.0f, ART_PLAIN);
    for (i = 0; i <= 12; i++) {
        const f32 a = i / 24.0f * VM_PI;
        vm_line(0, 0, w * 0.48f * cosf(a), h * 0.36f * sinf(a), w / 320, 0xFFD660, 1.0f);
    }
    if (V.row == MU_VIDEO_SHADERS && V.r[MU_VIDEO_SHADERS].v == 0 && V.t % 75 < 38) {   /* a drawing: Details says so */
        hole(w * 0.72f, h * 0.07f, w * 0.2f, h * 0.3f, 5, 24, 18);
    }
}

static void full_motion(f32 w, f32 h)   /* the picture passes at 4 pixels a frame */
{
    const f32 x = -(f32) (V.t * 8 % (int) w);
    vm_art(x, 0, w, h, 0, SW, 1.0f, ART_PLAIN);
    vm_art(x + w, 0, w, h, 0, SW, 1.0f, ART_PLAIN);
    if (vm_shown(MU_VIDEO_GAMMA, 1)) {   /* the middle melts into its lines when the gamma is right */
        const f32 s = 160, X = w - s * 1.5f, Y = s * 0.4f;
        int i;
        vm_rect(X, Y, s, s, 0, 1.0f);
        for (i = 0; i < s; i += 4) {
            vm_rect(X, Y + i, s, 2, 0xFFFFFF, 1.0f);
        }
        vm_rect(X + s / 4, Y + s / 4, s / 2, s / 2, grey(powf(0.5f, 10.0f / V.r[MU_VIDEO_GAMMA].v)), 1.0f);
    }
}

static const char* here(char* to)
{
    if (V.r[MU_VIDEO_DISPLAY].v) {
        strcpy(to, V.r[MU_VIDEO_DISPLAY].v == 1 ? "the whole screen, as a window" : "the whole screen, alone");
    } else {
        sprintf(to, "%d x %d, in a window", V.s.window_w, V.s.window_h);
    }
    return to;
}

/* What the program finds out, not what was asked for: up to three lines. */
static void lines(char to[3][96])
{
    const MuVideoStatus* s = &V.s;
    const int sync = vm_tv() ? 3 : V.r[MU_VIDEO_SYNC].v, no_vrr = sync == 2 && V.r[MU_VIDEO_DISPLAY].v == 0;
    char t[64];
    to[0][0] = to[1][0] = to[2][0] = 0;
    switch (V.sec) {
    case SCREEN:
        if (vm_pc()) {
            sprintf(to[0], "The display: %d x %d, %d.%02d Hz", s->display_w, s->display_h, s->display_hz / 100, s->display_hz % 100);
            sprintf(to[1], "The game: %s", here(t));
            if (sync == 2) {
                strcpy(to[2], no_vrr ? "VRR: not working in a window" : "VRR: on, if the display has it on");
            }
        } else {
            snprintf(to[0], 96, s->crt ? "The TV: %s" : "Not working: %s", s->mode[0] ? s->mode : "no picture on the TV");
            if (V.row == MU_VIDEO_DISPLAY || V.row == MU_VIDEO_WINDOW) {
                sprintf(to[1], "On this PC: %s", here(t));
            }
            if (V.r[MU_VIDEO_OUTPUT].v == 2) {
                snprintf(to[2], 96, "MiSTer: %s", s->mister[0] ? s->mister : "the first one found");
            }
        }
        break;
    case SYNC: {
        int n = sprintf(to[0], "%d frames   %d late", s->frames, s->late);
        if (s->torn >= 0) {
            sprintf(to[0] + n, "   %d torn", s->torn);
        }
        if (sync == 2) {
            strcpy(to[1], no_vrr ? "VRR: not working in a window" : "VRR: on, if the display has it on");
        } else if (sync == 0) {
            strcpy(to[1], "Tears are not counted here.");
        } else if (V.row == MU_VIDEO_REFLEX && s->timed) {
            strcpy(to[1], "Reflex: not working with this Sync");
        } else if ((vm_shown(MU_VIDEO_FLIP, 1) && V.r[MU_VIDEO_FLIP].v < 0) || (vm_tv() && V.r[MU_VIDEO_WAIT].v < 3)) {
            strcpy(to[1], "Look at the very bottom.");
        } else if (s->tear_line >= 0) {
            sprintf(to[1], "Last tear: line %d of %d", s->tear_line, s->tear_lines);
        } else {
            strcpy(to[1], vm_tv() ? "Hide red, show green." : "No tear seen.");
        }
        if (s->input_us > 0) {
            sprintf(to[2], "Input to flip: %d.%d ms", (s->input_us + 50) / 1000, (s->input_us + 50) / 100 % 10);
        }
        break;
    }
    case SHAPE:
        strcpy(to[0], "The circle must be round, and the");
        strcpy(to[1], "green line must show on all sides.");
        if (V.r[MU_VIDEO_OUTPUT].v != 1) {
            const int v = V.r[MU_VIDEO_ASPECT].v;
            sprintf(to[2], "The shape now: %s", v == 0 ? (V.r[MU_VIDEO_WIDE].v ? "16:9, from Widescreen" : "73:60, from Widescreen")
                                              : v == 4 ? "the whole window" : vm_about[MU_VIDEO_ASPECT].name[v]);
        }
        break;
    case PICTURE:
        strcpy(to[0], V.row == MU_VIDEO_SHADERS ? "Watch for a hole in the picture."
                    : V.row == MU_VIDEO_RENDERER ? "The picture must look the same." : "Look at the slanted lines and the floor.");
        if (s->drawn_scale > 0) {
            sprintf(to[1], "Drawn at %d x %d", 640 * s->drawn_scale, 528 * s->drawn_scale);
        }
        if (s->drawing_us > 0) {
            sprintf(to[2], "in %d.%d ms of the 16.7 a frame has", (s->drawing_us + 50) / 1000, (s->drawing_us + 50) / 100 % 10);
        }
        break;
    default:
        if (vm_pc() && V.row == MU_VIDEO_GAMMA) {
            strcpy(to[0], "The grey square melts into its");
            strcpy(to[1], "lines when the gamma is right.");
        } else {
            strcpy(to[0], "Follow a fighter with your eyes.");
            if (vm_pc() && V.r[MU_VIDEO_BEAM].v) {
                if (s->beam > 0) {
                    sprintf(to[1], "Each frame has %d refreshes.", s->beam);
                } else {
                    strcpy(to[1], "Not working on this display.");
                }
            }
        }
        break;
    }
}

static void keep_page(void)   /* a change tried, and shown: it stays only on a yes */
{
    const int left = V.keep_left > 0 ? V.keep_left : 0, tick = 60 - left % 1000 * 60 / 1000;
    const f32 b = tick < 10 ? 1.0f + 0.12f * (1.0f - tick / 10.0f) : 1.0f, part_ = left / 15000.0f;
    char n[8];
    sprintf(n, "%d", (left + 999) / 1000);
    slab(0, -5.6f, 9.6f, 3.6f, 1.0f);
    small_text("Keep this change?", -9, -2.75f, 18, WHITE, 0.7f, 1);
    vm_sheet(0, -5.35f, mk_block_width(n) * 0.062f * b, 0.85f * b, 100, 80, VM_FRONT, 1.0f);
    vm_word(n, 0, 0, 100, 80, 0xFFCB4B);
    vm_sheet_end();
    block(0, -6.75f, 6, 0.06f, 0x4D4D4D, 1.0f);
    block(-6 + 6 * part_, -6.75f, 6 * part_, 0.12f, HOT, 1.0f);
    if (vm_tv() && V.s.crt == 0) {
        small_text(V.s.mode[0] ? V.s.mode : "There is no picture on the TV.", -9, -7.0f, 18, 0xFF8C66, 0.46f, 1);
    }
    small_text("A: Keep   B: Undo", -9, -7.85f, 18, HINT, 0.6f, 1);
}

/* ---- Details ---- */

static f32 paragraph(const char* s, f32 x, f32 y, f32 w, int rgb)   /* wrapped to w; where the next line goes */
{
    char line[128];
    int n = 0;
    while (*s != 0) {
        const char* e = s;
        int m;
        while (*e != 0 && *e != ' ') {
            e++;
        }
        m = (int) (e - s);
        if (n + m + 2 > (int) sizeof line) {
            break;
        }
        if (n > 0) {
            line[n] = ' ';
            memcpy(line + n + 1, s, (size_t) m);
            line[n + 1 + m] = 0;
            if (mk_line_width(line) * 0.0521f * 0.5f > w) {
                line[n] = 0;
                small_text(line, x, y, w + 1, rgb, 0.5f, 0);
                y -= 0.9f;
                n = 0;
            } else {
                n += 1 + m;
            }
        }
        if (n == 0) {
            memcpy(line, s, (size_t) m);
            line[m] = 0;
            n = m;
        }
        s = *e != 0 ? e + 1 : e;
    }
    if (n > 0) {
        small_text(line, x, y, w + 1, rgb, 0.5f, 0);
        y -= 0.9f;
    }
    return y;
}

static f32 rule(f32 y, int whole_)
{
    const f32 gap = whole_ ? 0.62f : 0.26f;
    block(0, y - gap / 2 - 0.02f, 13, whole_ ? 0.035f : 0.02f, whole_ ? RULE : 0x45454F, 1.0f);
    return y - gap;
}

static void about_page(void)
{
    const int row = V.row, test = row == MU_VIDEO_LOAD || row == MU_VIDEO_TEAR;
    const int live = row == MU_VIDEO_FLIP || row == MU_VIDEO_REFLEX || (row >= MU_VIDEO_TOP && row <= MU_VIDEO_ROOM);
    const VmAbout* a = &vm_about[row];
    const Fit f = within(row, -13.2f, -9.2f, 5.8f, 9.4f, 0.8f);
    char t[128];
    f32 y = 5.1f;
    int i;
    slab(0, -0.4f, 14.2f, 10.6f, 1.0f);
    object(row, &f, f.s, 0.0f, 1.0f);
    vm_side(vm_row[row].side, -4.6f, 8.6f, 3.9f, 0.46f, 0xFFFFFF);
    small_text(row == MU_VIDEO_LOAD ? "Test only: never saved." : row == MU_VIDEO_TEAR ? "Opens a test. Nothing is changed."
               : live ? "Setting: changes at once, and is saved." : "Setting: restarts the picture, then asks.",
               -8.4f, 7.4f, 21.4f, test ? REALLY : HINT, 0.5f, 0);
    block(0, 5.42f, 13, 0.035f, RULE, 1.0f);
    y = rule(paragraph(a->what, -13, y, 26, WHITE), 1);
    for (i = 0; i < 7 && a->each[i] != NULL; i++) {
        const char* name = a->name[0] == NULL ? NULL : a->name[i];
        if (i > 0) {
            y = rule(y, 0);
        }
        if (a->name[0] == NULL) {
            y = paragraph(a->each[i], -13, y, 26, LIGHT);
            continue;
        }
        if (name == NULL) {
            name = V.s.mister[0] ? V.s.mister : "One you found";
        }
        small_text(name, -13, y, 6.2f, i == V.r[row].v ? HOT : HINT, 0.5f, 0);
        y = paragraph(a->each[i], -6.6f, y, 19.4f, LIGHT);
    }
    if (a->each[0] != NULL) {
        y = rule(y, 1);
    }
    snprintf(t, sizeof t, "%s on full screen: %s", a->kind != NULL ? a->kind : "Real", a->shows);
    paragraph(t, -13, y, 26, a->kind != NULL ? 0xFF9973 : REALLY);
    block(0, -7.72f, 13, 0.035f, RULE, 1.0f);
    small_text("The small pictures on the menus are drawings.", -13, -7.95f, 26, 0x999999, 0.46f, 1);
    small_text("Stick: Next setting   B: Back", -13, -9.05f, 26, HINT, 0.54f, 1);
}

static void full_page(void)
{
    static void (*const patterns[SECTIONS])(f32, f32) = { full_scene, full_sync, full_shape, full_picture, full_motion };
    const f32 hh = vm_edge_y(VM_FRONT) * 1.002f, hw = vm_edge_x(VM_FRONT) * 1.002f, W = 960.0f * hw / hh;
    const f32 open = vm_rise((f32) (V.at - 6)), o = vm_rise((f32) (V.at - 12)), X = -9.6f;
    const int film = V.sec == SYNC, row = V.row;
    char told[3][96], hint[128], what[64];
    f32 ls;
    u8 l[MU_VIDEO_SETTINGS];
    int n, i, k, m;
    if (V.at < 6) {
        return;
    }
    vm_sheet(0, 0, hw, hh * open, W, 960, VM_FRONT, 1.0f);
    patterns[V.sec](W, 960);
    vm_sheet_end();
    if (V.dark < 40 || V.at < 12 || V.about) {
        return;
    }
    if (V.keep) {
        keep_page();
        return;
    }
    if (V.hide) {
        return;
    }
    slab(0, -6, 14.2f, 5, o);
    if (o < 1.0f) {
        return;
    }
    {
        static const char* const names[SECTIONS] = { "SCREEN", "SYNC", "SHAPE", "PICTURE", "MOTION" };
        vm_side(names[V.sec], 0, -1.75f, 3.1f, 0.37f, 0xFFD15C);
        vm_arrow(-3.9f, -1.75f, SAY_Z, 0, vm_pulse(V.t));
        vm_arrow(3.9f, -1.75f, SAY_Z, 1, vm_pulse(V.t));
    }
    n = vm_live(V.sec, 1, l);
    m = film ? n - 1 : n;   /* Sync's last is Load, apart behind a line */
    for (i = 0; i < n; i++) {   /* every setting's object, side by side */
        const f32 w = i < m ? least(3.7f, (film ? 22.2f : 25.4f) / m) : 3.7f, mid = film ? least(0.0f, 8.9f - m * w / 2) : 0.0f;
        const f32 x = i < m ? mid + (i - (m - 1) * 0.5f) * w : 11.3f;
        const Fit f = within(l[i], x - w / 2 + 0.15f, x + w / 2 - 0.15f, -5.02f, -2.72f, 0.6f);
        const int sel = l[i] == row;
        object(l[i], &f, f.s * (sel ? V.grab ? HELD : CHOSEN : 1.0f), sel ? nudge() : 0.0f,
               (sel ? 1.0f : V.grab ? 0.3f : 0.55f) * (vm_locked(l[i]) ? 0.55f : 1.0f));
        if (sel) {
            aim(x - w / 2 + 0.06f, x + w / 2 - 0.06f, -5.2f, -2.55f);
        }
        if (i >= m) {
            block(x - w / 2 - 0.3f, -3.85f, 0.04f, 1.2f, 0x666666, 1.0f);
            small_text("Test only", x - 2.5f, -1.35f, 5, REALLY, 0.42f, 1);
        }
    }
    cursor();
    ls = least(0.72f, (V.grab ? 2.75f : 3.6f) / vm_row[row].half);
    vm_side(vm_row[row].side, X, -6.15f, 3.3f, 0.39f, grey(0.9f));
    lamp(row, X, -7.25f, ls, 1.0f, 1.0f, 3.7f / vm_row[row].half / ls);
    gauge(row, X, -8.2f, 2.6f, 1.0f);
    if (V.grab) {
        hands(X, -7.25f, ls);
    }
    if (film) {
        filmstrip(-0.9f, -7.1f, 4.4f, 1.12f, 0.9f);
    }
    lines(told);
    for (i = 0, k = 0; i < 3; i++) {
        if (told[i][0] != 0) {
            const int bad = strstr(told[i], "not work") != NULL || strstr(told[i], "Not work") != NULL;
            small_text(told[i], film ? 4.0f : -4.6f, -5.7f - k++ * 0.88f, film ? 9.7f : 18.0f, bad ? WARN : LIGHT, 0.46f, 0);
        }
    }
    small_text(vm_say(row), -13.4f, -8.55f, 26.8f, LIGHT, 0.56f, 1);
    doing(what);
    sprintf(hint, "%s%s%s", what, what[0] ? "   " : "", V.grab ? "START: Hide" : "X: Details   Y: Menu   L, R: Section   START: Hide");
    small_text(hint, -13.4f, -9.65f, 26.8f, HINT, 0.54f, 1);
}

static void over(void)   /* what lies on a section: the dark of a new mode, its question, the details */
{
    if (V.dark < 40) {
        vm_box(-40, -30, 40, 30, VM_FRONT, 0, 1.0f);
    } else if (V.keep) {
        if (!V.full) {
            keep_page();
        }
    } else if (V.about) {
        about_page();
    }
}

void vm_draw(HSD_GObj* gobj, intptr_t pass)
{
    if (pass != 2 || !V.on) {
        return;
    }
    HSD_CObjEndCurrent();   /* the frame, before what stands in it */
    mk_start();
    vm_view();
    P.wanted = 0;
    if (V.page == PAGE_LIST) {
        list_page();
    } else if (V.page >= 0) {
        if (V.full) {
            full_page();
        } else {
            section_page();
        }
    }
    if (V.out_at < 20) {
        leaving();
    }
    if (V.page >= 0) {
        over();
    }
    mk_models();
}

/* ---- the menu's frame round it (MenMainPanel_Top), after its own animation ---- */

void vm_panel(HSD_JObj* panel)
{
    static const u8 all[] = { 60, 74, 65, 70, 71, 72, 73, 75, 76 };
    const int left = V.page == PAGE_OPTIONS, t = V.at, in_section = V.page >= 0;
    const int shut = in_section ? V.full || t >= 10 : V.page == PAGE_LIST && V.back && t < 10;   /* no window: shut in 10 frames, open in 10 */
    const f32 bay = t < 50 ? (f32) (850 + t) : loop(t - 50, 900, 999, 920);
    HSD_TObj *upper, *title;
    int i;
    if (!left) {
        const int at = V.page == PAGE_LIST && V.back ? 90 + t : V.full && in_section ? 99 : t;
        mk_pose(mk_joint(panel, 41), at < 50 ? (f32) (3600 + at) : loop(at - 50, 3700, 3799, 3720));
    }
    mk_pose(mk_joint(panel, 60), bay);
    mk_pose(mk_joint(panel, 74), bay);
    for (i = 0; i < (int) sizeof all; i++) {
        hide(mk_joint(panel, all[i]), i >= 2 || shut);
    }
    upper = mk_tobj_of(panel, 84, 0);
    title = mk_tobj_of(panel, 85, 0);
    if (title != NULL) {
        title->imagedesc = vm_word_title(in_section ? 1 + V.sec : 0);
    }
    if (upper != NULL && in_section) {
        upper->imagedesc = vm_word_title(0);
    }
}

void vm_panel_back(HSD_JObj* panel)   /* the frame as the game has it: what its animation doesn't set again */
{
    static const u8 all[] = { 60, 74, 65, 70, 71, 72, 73, 75, 76 };
    int i;
    for (i = 0; i < (int) sizeof all; i++) {
        hide(mk_joint(panel, all[i]), 0);
    }
}
