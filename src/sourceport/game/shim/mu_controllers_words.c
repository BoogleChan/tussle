/* Options > Controllers' words on the list's plates and the pages' titles, copied letter by letter out of the disc's own
 * pictures (mu_controllers_words.h, as Video's in mu_video_words.c). SPDX-License-Identifier: GPL-2.0-or-later */
#include <string.h>
#include <dolphin/gx.h>
#include <dolphin/os.h>
#include <sysdolphin/baselib/jobj.h>
#include <sysdolphin/baselib/tobj.h>
#include <mu_native.h>
#include <mu_online_words.h>
#include <mu_controllers_words.h>
#include "mu_controllers.h"
#include "mu_menu_kit.h"

enum { LABEL_W = 176, LABEL_H = 30, TITLE_W = 168, TITLE_H = 28, WORDS = 5, LINE_W = 256, LINE_H = 32 };

static struct {
    _Alignas(32) u8 label[WORDS][LABEL_W * 32];
    _Alignas(32) u8 title[WORDS][TITLE_W * 32 / 2];
    HSD_ImageDesc labels[WORDS], titles[WORDS];
    u8 line[LINE_H][LINE_W];
    int ready;   /* 1 made, -1 this disc's pictures aren't the ones expected */
} W;

MU_EXCLUSIONS(controllers_words, MU_EXCLUDE(W))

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

/* The line just laid, in the middle of a picture w wide; narrowed when it is longer than that. */
static void set(int label, int i, int wide)
{
    const int w = label ? LABEL_W : TITLE_W, h = label ? LABEL_H : TITLE_H, n = wide - 16 > w ? w + 16 : wide;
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
                u8* b = &W.title[i][((y / 8) * (TITLE_W / 8) + x / 8) * 32 + (y % 8) * 4 + (x % 8) / 2];
                *b = x % 2 == 0 ? (u8) ((*b & 0x0F) | v << 4) : (u8) ((*b & 0xF0) | v);
            }
        }
    }
}

int mc_words_ready(void)
{
    static const char* const cursor[4] = MK_MODEL("MenMainCursor_Top");
    static const char* const panel[4] = MK_MODEL("MenMainPanel_Top");
    enum { PICS = sizeof mu_cw_pics / sizeof mu_cw_pics[0] };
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
        const HSD_TObj* t = from[mu_cw_pics[i].list];
        const DISC_PTR(struct HSD_ImageDesc)* at = t != NULL ? (const void*) t->imagetbl : NULL;
        pics[i] = at != NULL ? DP(at[mu_cw_pics[i].at]) : NULL;
        ok = pics[i] != NULL && DP(pics[i]->image_ptr) != NULL && pics[i]->width <= 256 && pics[i]->height <= 64 &&
             pics[i]->format == (mu_cw_pics[i].list == 0 ? GX_TF_IA4 : GX_TF_I4) && digest(pics[i]) == mu_cw_pics[i].hash;
    }
    for (i = 0; i < 2 * WORDS && ok; i++) {
        const int label = i < WORDS, w = i % WORDS;
        const MuWordRun* r = label ? mu_cw_labels[w].at : mu_cw_titles[w].at;
        memset(W.line, 0, sizeof W.line);
        for (k = label ? mu_cw_labels[w].n : mu_cw_titles[w].n; k > 0; k--, r++) {
            for (x = 0; x < r->n; x++) {
                const int v = grey(pics[r->pic], r->sx + x, r->sy);
                if (r->dx + x < LINE_W && r->dy < LINE_H && v > W.line[r->dy][r->dx + x]) {
                    W.line[r->dy][r->dx + x] = (u8) v;
                }
            }
        }
        set(label, w, label ? mu_cw_labels[w].wide : mu_cw_titles[w].wide);
    }
    for (i = 0; i < WORDS && ok; i++) {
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
        OSReport("controllers menu: this disc's words aren't the ones expected\n");
    }
    W.ready = ok ? 1 : -1;
    return ok;
}

HSD_ImageDesc* mc_word_label(int i) { return &W.labels[i]; }
HSD_ImageDesc* mc_word_title(int i) { return &W.titles[i]; }
