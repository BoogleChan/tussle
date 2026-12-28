/* The online settings' words on the lists' plates and the pages' titles, copied letter by letter out of the disc's own pictures
 * (mu_online_settings_words.h, as Controllers' in mu_controllers_words.c), and the pictures of the window beside a list.
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include <math.h>
#include <string.h>
#include <dolphin/gx.h>
#include <dolphin/os.h>
#include <sysdolphin/baselib/jobj.h>
#include <sysdolphin/baselib/tobj.h>
#include <mu_native.h>
#include <mu_work.h>
#include <mu_online_words.h>
#include <mu_online_settings_words.h>
#include "mu_menu_kit.h"
#include "mu_online_settings.h"

enum { LABEL_W = 176, LABEL_H = 30, TITLE_W = 168, TITLE_H = 28, LINE_W = 256, LINE_H = 32, NAME_W = 152, NAME_H = 16, NW = 128, NH = 104, NEXTS = 4 };

static struct {
    _Alignas(32) u8 label[OW_COUNT][LABEL_W * 32];
    _Alignas(32) u8 title[OW_COUNT][TITLE_W * 32 / 2];
    _Alignas(32) u8 name[4][NAME_W * NAME_H / 2];
    _Alignas(32) u8 next[NEXTS][NW * NH / 2];
    f32 n[NH][NW];
    u8 line[LINE_H][LINE_W];
    HSD_ImageDesc labels[OW_COUNT], titles[OW_COUNT], names[4], nexts[NEXTS];
    s8 named[4], nexted[NEXTS];
    int ready;   /* 1 made, -1 this disc's pictures aren't the ones expected */
}* w_at;   /* outside the library: mu_work.h */
#define W (*w_at)
#define N W.n
MU_WORK(online_words, w_at)
MU_EXCLUSIONS(online_words, MU_EXCLUDE(w_at))

static int grey(const HSD_ImageDesc* d, int x, int y)   /* I4, and IA4's colour */
{
    const u8* px = DP(d->image_ptr);
    if (d->format == GX_TF_IA4) {
        return px[((y / 4) * ((d->width + 7) / 8) + x / 8) * 32 + (y % 4) * 8 + x % 8] & 15;
    } else {
        const u8 b = px[((y / 8) * ((d->width + 7) / 8) + x / 8) * 32 + (y % 8) * 4 + (x % 8) / 2];
        return x % 2 == 0 ? b >> 4 : b & 15;
    }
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

static void picture(HSD_ImageDesc* d, const void* px, int w, int h, int format)
{
    memset(d, 0, sizeof *d);
    DISC_SET(d->image_ptr, px);
    d->width = (u16) w;
    d->height = (u16) h;
    d->format = format;
}

static void put4(u8* px, int w, int x, int y, int v)
{
    u8* b = &px[((y / 8) * (w / 8) + x / 8) * 32 + (y % 8) * 4 + (x % 8) / 2];
    *b = x % 2 == 0 ? (u8) ((*b & 0x0F) | v << 4) : (u8) ((*b & 0xF0) | v);
}

/* The line just laid, in the middle of a picture w wide, n long. */
static void set(int label, int i, int wide, int n)
{
    const int w = label ? LABEL_W : TITLE_W, h = label ? LABEL_H : TITLE_H;
    const int s = w - n >= 0 ? (w - n) / 2 : -((n - w + 1) / 2);
    int x, y;
    for (y = 0; y < h; y++) {
        for (x = 0; x < w; x++) {
            const int c = x - s;
            int v = 0;
            if (c >= 0 && c < n) {
                const f32 at = n == wide ? (f32) c : c * (wide - 1) / (f32) (n - 1);
                const int a = (int) at, b = a + 1 < wide ? a + 1 : a;
                v = (int) (W.line[y][a] + (W.line[y][b] - W.line[y][a]) * (at - a) + 0.5f);
            }
            if (label) {
                W.label[i][((y / 4) * (LABEL_W / 8) + x / 8) * 32 + (y % 4) * 8 + x % 8] = (u8) (v << 4 | v);
            } else {
                put4(W.title[i], TITLE_W, x, y, v);
            }
        }
    }
}

int os_words(void)
{
    static const char* const cursor[4] = MK_MODEL("MenMainCursor_Top");
    static const char* const panel[4] = MK_MODEL("MenMainPanel_Top");
    enum { PICS = sizeof mu_osw_pics / sizeof mu_osw_pics[0] };
    const HSD_ImageDesc* pics[PICS];
    HSD_JObj *c, *p;
    HSD_TObj* from[3];
    int i, k, x, ok = 1;
    if (W.ready != 0) {
        return W.ready > 0;
    }
    c = mk_load(cursor);
    p = mk_load(panel);
    from[0] = c != NULL ? mk_tobj_of(c, 3, 0) : NULL;
    from[1] = p != NULL ? mk_tobj_of(p, 85, 0) : NULL;
    from[2] = p != NULL ? mk_tobj_of(p, 84, 0) : NULL;
    for (i = 0; i < PICS && ok; i++) {
        const HSD_TObj* t = from[mu_osw_pics[i].list];
        const DISC_PTR(struct HSD_ImageDesc)* at = t != NULL ? (const void*) t->imagetbl : NULL;
        pics[i] = at != NULL ? DP(at[mu_osw_pics[i].at]) : NULL;
        ok = pics[i] != NULL && DP(pics[i]->image_ptr) != NULL && pics[i]->width <= 256 && pics[i]->height <= 64 &&
             pics[i]->format == (mu_osw_pics[i].list == 0 ? GX_TF_IA4 : GX_TF_I4) && digest(pics[i]) == mu_osw_pics[i].hash;
    }
    for (i = 0; i < 2 * OW_COUNT && ok; i++) {
        const MuWordRun* r = mu_osw_words[i].at;
        memset(W.line, 0, sizeof W.line);
        for (k = mu_osw_words[i].n; k > 0; k--, r++) {
            for (x = 0; x < r->n; x++) {
                const int v = grey(pics[r->pic], r->sx + x, r->sy);
                if (r->dx + x < LINE_W && r->dy < LINE_H && v > W.line[r->dy][r->dx + x]) {
                    W.line[r->dy][r->dx + x] = (u8) v;
                }
            }
        }
        for (k = 0; k < mu_osw_words[i].n_own; k++) {
            const u8* o = mu_osw_words[i].own[k];
            if (o[1] < LINE_H && o[2] > W.line[o[1]][o[0]]) {
                W.line[o[1]][o[0]] = o[2];
            }
        }
        set(i < OW_COUNT, i % OW_COUNT, mu_osw_words[i].wide, mu_osw_words[i].fit);
    }
    for (i = 0; i < OW_COUNT && ok; i++) {
        picture(&W.labels[i], W.label[i], LABEL_W, LABEL_H, GX_TF_IA4);
        picture(&W.titles[i], W.title[i], TITLE_W, TITLE_H, GX_TF_I4);
    }
    if (c != NULL) {
        HSD_JObjRemoveAll(c);
    }
    if (p != NULL) {
        HSD_JObjRemoveAll(p);
    }
    if (!ok) {
        OSReport("online settings: this disc's words aren't the ones expected\n");
    }
    W.ready = ok ? 1 : -1;
    return ok;
}

HSD_ImageDesc* os_label(int i) { return &W.labels[i]; }
HSD_ImageDesc* os_title(int i) { return &W.titles[i]; }

HSD_ImageDesc* os_rule_name(int row)
{
    if (W.named[row] == 0) {
        const HSD_TObj* t = mk_tobj_of(O.rule, 7, 0);
        W.named[row] = t != NULL && t->imagetbl != NULL && mu_rules_label(os_name(row), t->imagetbl, W.name[row]) ? 1 : -1;
        picture(&W.names[row], W.name[row], NAME_W, NAME_H, GX_TF_I4);
    }
    return W.named[row] > 0 ? &W.names[row] : NULL;
}

/* ---- the window's pictures: 128 by 104, a pixel a line, in the frame of Screen Display's own ---- */

#define DIM 0.42f

static void dot(int x, int y, f32 v, f32 a) { if (x >= 0 && y >= 0 && x < NW && y < NH && a > 0.0f) N[y][x] += (v - N[y][x]) * (a < 1.0f ? a : 1.0f); }
static void fill(int x, int y, int w, int h, f32 v)
{
    int i, k;
    for (k = y; k < y + h; k++) {
        for (i = x; i < x + w; i++) {
            dot(i, k, v, 1.0f);
        }
    }
}
static void box(int x, int y, int w, int h, f32 v)
{
    fill(x, y, w, 1, v);
    fill(x, y + h - 1, w, 1, v);
    fill(x, y + 1, 1, h - 2, v);
    fill(x + w - 1, y + 1, 1, h - 2, v);
}
static void disc(f32 x, f32 y, f32 r, f32 v, int ring)
{
    int i, k;
    for (k = (int) (y - r) - 1; k <= y + r + 1; k++) {
        for (i = (int) (x - r) - 1; i <= x + r + 1; i++) {
            const f32 d = sqrtf((i + 0.5f - x) * (i + 0.5f - x) + (k + 0.5f - y) * (k + 0.5f - y));
            dot(i, k, v, ring ? 1.0f - fabsf(d - r) : r + 0.5f - d);
        }
    }
}
static void plate(int x, int y, int w, int h, f32 r, f32 v)
{
    int i, k;
    for (k = 0; k < h; k++) {
        for (i = 0; i < w; i++) {
            const f32 a = i + 0.5f < r ? r - i - 0.5f : i + 0.5f > w - r ? i + 0.5f - w + r : 0.0f;
            const f32 b = k + 0.5f < r ? r - k - 0.5f : k + 0.5f > h - r ? k + 0.5f - h + r : 0.0f;
            dot(x + i, y + k, v, r + 0.5f - sqrtf(a * a + b * b));
        }
    }
}
static void word(const char* s, int x, int y, int w, int h)   /* cut out of what is there */
{
    const f32 wide = mk_block_width(s);
    int i, k, q;
    for (k = 0; k < h; k++) {
        for (i = 0; i < w; i++) {
            f32 a = 0.0f;
            for (q = 0; q < 9; q++) {
                a += mk_block_at(s, (i + (q % 3 + 0.5f) / 3.0f) * wide / w, (k + (q / 3 + 0.5f) / 3.0f) * 20.0f / h - 2.0f);
            }
            dot(x + i, y + k, 0.0f, a / 9.0f);
        }
    }
}

static void next_delay(void)
{
    int i;
    for (i = 0; i < 4; i++) {
        const int y = 22 + i * 11;
        const f32 v = i ? DIM : 1.0f;
        fill(12, y, 58, 8, v);
        box(74, y, 42, 8, v);
        fill(92, y + 2, 6, 4, v);
    }
    box(8, 70, 112, 28, DIM);
    for (i = 0; i < 9; i++) {
        fill(32 + i * 9, 74, 2, 3, DIM);
    }
    disc(20, 87, 4, 1.0f, 1);
    fill(26, 85, 18, 4, 1.0f);
    fill(44, 81, 11, 12, 1.0f);
}

static void next_slippi(void)
{
    int i;
    plate(18, 23, 92, 17, 5, 1.0f);
    for (i = 0; i < 3; i++) {
        box(9 + i * 38, 48, 34, 27, 1.0f);
        fill(15 + i * 38, 79, 22, 4, DIM);
        fill(20 + i * 38, 87, 12, 6, 1.0f);
    }
    fill(14, 66, 24, 1, 1.0f);
    disc(20, 58, 3, 1.0f, 0);
    disc(32, 58, 3, 1.0f, 0);
    fill(53, 54, 22, 6, 1.0f);
    fill(53, 64, 22, 6, DIM);
    box(90, 54, 12, 9, 1.0f);
    box(106, 52, 7, 5, DIM);
    box(106, 61, 7, 5, DIM);
}

static void next_recomp(void)
{
    int i;
    box(9, 24, 66, 50, 1.0f);
    fill(14, 63, 56, 1, 1.0f);
    for (i = 0; i < 2; i++) {
        disc(30 + 24 * i, 48, 5, 1.0f, 0);
        fill(28 + 24 * i, 53, 4, 10, 1.0f);
    }
    fill(14, 29, 24, 4, DIM);
    for (i = 0; i < 4; i++) {
        const f32 v = i ? DIM : 1.0f;
        box(81, 24 + i * 13, 38, 10, v);
        fill(84, 28 + i * 13, 16, 3, v);
        fill(106, 27 + i * 13, 9, 5, v);
    }
}

static void next_settings(void)
{
    static const struct { const char* s; u8 w; } on[3] = { { "DELAY", 38 }, { "SLIPPI", 44 }, { "CRT RECOMP", 57 } };
    int i;
    for (i = 0; i < 3; i++) {
        plate(14 + i * 6, 25 + i * 24, 88, 17, 4, i ? DIM : 1.0f);
        disc(24.0f + i * 6, 33.5f + i * 24, 5, 0.0f, 0);
        word(on[i].s, 34 + i * 6, 30 + i * 24, on[i].w, 8);
    }
}

HSD_ImageDesc* os_next(int i, const HSD_ImageDesc* frame)
{
    static void (*const draw[NEXTS])(void) = { next_delay, next_slippi, next_recomp, next_settings };
    int x, y;
    if (frame == NULL || frame->format != GX_TF_I4 || frame->width != NW || frame->height != NH) {
        return NULL;
    }
    if (!W.nexted[i]) {
        W.nexted[i] = 1;
        memset(N, 0, sizeof N);
        draw[i]();
        memcpy(W.next[i], DP(frame->image_ptr), sizeof W.next[i]);
        for (y = 18; y < 98; y++) {
            for (x = 6; x < 122; x++) {
                put4(W.next[i], NW, x, y, (int) (vm_clamp(N[y][x], 0.0f, 1.0f) * 15.0f + 0.5f));
            }
        }
        picture(&W.nexts[i], W.next[i], NW, NH, GX_TF_I4);
    }
    return &W.nexts[i];
}
