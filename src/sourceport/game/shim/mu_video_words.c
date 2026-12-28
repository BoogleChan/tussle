/* Options > Video's words on the lists' plates and the pages' titles, copied letter by letter out of the disc's own pictures
 * (mu_video_words.h, as Online Play's in mu_letters.c), and the pictures in its list's window: the disc's frame with our line
 * drawing in it (mu_video_drawings.h). SPDX-License-Identifier: GPL-2.0-or-later */
#include <string.h>
#include <dolphin/gx.h>
#include <dolphin/os.h>
#include <sysdolphin/baselib/jobj.h>
#include <sysdolphin/baselib/tobj.h>
#include <mu_native.h>
#include <mu_online_words.h>
#include <mu_video_drawings.h>
#include <mu_video_words.h>
#include "mu_menu_kit.h"
#include "mu_video.h"

enum { LABEL_W = 176, LABEL_H = 30, TITLE_W = 168, TITLE_H = 28, WORDS = SECTIONS + 1, NEXT_W = 128, NEXT_H = 104 };

static struct {
    _Alignas(32) u8 label[WORDS][LABEL_W * 32];
    _Alignas(32) u8 title[WORDS][TITLE_W * 32 / 2];
    _Alignas(32) u8 next[SECTIONS][NEXT_W * NEXT_H / 2];
    HSD_ImageDesc labels[WORDS], titles[WORDS], nexts[SECTIONS];
    int ready;        /* 1 made, -1 this disc's pictures aren't the ones expected */
    int nexts_ready;
} W;

MU_EXCLUSIONS(video_words, MU_EXCLUDE(W))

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

static void put4(u8* px, int w, int x, int y, int v)
{
    u8* b = &px[((y / 8) * (w / 8) + x / 8) * 32 + (y % 8) * 4 + (x % 8) / 2];
    *b = x % 2 == 0 ? (u8) ((*b & 0x0F) | v << 4) : (u8) ((*b & 0xF0) | v);
}

static void picture(HSD_ImageDesc* d, const void* px, int w, int h, int format)
{
    memset(d, 0, sizeof *d);
    DISC_SET(d->image_ptr, px);
    d->width = (u16) w;
    d->height = (u16) h;
    d->format = format;
}

int vm_words(void)
{
    static const char* const cursor[4] = MK_MODEL("MenMainCursor_Top");
    static const char* const panel[4] = MK_MODEL("MenMainPanel_Top");
    enum { PICS = sizeof mu_vw_pics / sizeof mu_vw_pics[0] };
    const HSD_ImageDesc* pics[PICS];
    HSD_JObj *c, *p;
    HSD_TObj* from[3];
    int i, k, x, ok;
    if (W.ready != 0) {
        return W.ready > 0;
    }
    c = mk_load(cursor);
    p = mk_load(panel);
    from[0] = c != NULL ? mk_tobj_of(c, 3, 0) : NULL;
    from[1] = p != NULL ? mk_tobj_of(p, 85, 0) : NULL;
    from[2] = p != NULL ? mk_tobj_of(p, 84, 0) : NULL;
    ok = 1;
    for (i = 0; i < PICS && ok; i++) {
        const HSD_TObj* t = from[mu_vw_pics[i].list];
        const DISC_PTR(struct HSD_ImageDesc)* at = t != NULL ? (const void*) t->imagetbl : NULL;
        pics[i] = at != NULL ? DP(at[mu_vw_pics[i].at]) : NULL;
        ok = pics[i] != NULL && DP(pics[i]->image_ptr) != NULL && pics[i]->width <= 256 && pics[i]->height <= 64 &&
             pics[i]->format == (mu_vw_pics[i].list == 0 ? GX_TF_IA4 : GX_TF_I4) && digest(pics[i]) == mu_vw_pics[i].hash;
    }
    for (i = 0; i < 2 * WORDS && ok; i++) {
        const int label = i < WORDS, w = i % WORDS;
        const MuWordRun* r = label ? mu_vw_labels[w].at : mu_vw_titles[w].at;
        for (k = label ? mu_vw_labels[w].n : mu_vw_titles[w].n; k > 0; k--, r++) {
            for (x = 0; x < r->n; x++) {
                const int v = grey(pics[r->pic], r->sx + x, r->sy), dx = r->dx + x, dy = r->dy;
                if (label) {
                    u8* b = &W.label[w][((dy / 4) * (LABEL_W / 8) + dx / 8) * 32 + (dy % 4) * 8 + dx % 8];
                    *b = (*b & 15) > v ? *b : (u8) (v << 4 | v);
                } else {
                    const u8 b = W.title[w][((dy / 8) * (TITLE_W / 8) + dx / 8) * 32 + (dy % 8) * 4 + (dx % 8) / 2];
                    if (v > (dx % 2 == 0 ? b >> 4 : b & 15)) {
                        put4(W.title[w], TITLE_W, dx, dy, v);
                    }
                }
            }
        }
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
        OSReport("video menu: this disc's words aren't the ones expected\n");
    }
    W.ready = ok ? 1 : -1;
    return ok;
}

HSD_ImageDesc* vm_word_label(int i) { return &W.labels[i]; }
HSD_ImageDesc* vm_word_title(int i) { return &W.titles[i]; }

/* The letters on a plate, rubbed out of it. */
static void on_plate(int sec, const char* word, int x, int y, int w)
{
    mk_block_into(W.next[sec], NEXT_W, word, x + w / 2, y + 4, w - 6, 5);
}

HSD_ImageDesc* vm_next_picture(int sec, const HSD_ImageDesc* own)
{
    if (!W.nexts_ready) {
        int i, x, y;
        if (own == NULL || own->format != GX_TF_I4 || own->width != NEXT_W || own->height != NEXT_H) {
            return NULL;
        }
        for (i = 0; i < SECTIONS; i++) {
            const u8* run = mu_vd_all[i];
            int left = 0, v = 0;
            memcpy(W.next[i], DP(own->image_ptr), sizeof W.next[i]);
            for (y = 0; y < MU_VD_H; y++) {
                for (x = 0; x < MU_VD_W; x++) {
                    if (left-- == 0) {
                        v = *run >> 4;
                        left = *run++ & 15;
                    }
                    put4(W.next[i], NEXT_W, MU_VD_X + x, MU_VD_Y + y, v);
                }
            }
            picture(&W.nexts[i], W.next[i], NEXT_W, NEXT_H, GX_TF_I4);
        }
        on_plate(SCREEN, "PC", 20, 78, 26);
        on_plate(SCREEN, "CRT", 81, 78, 28);
        on_plate(MOTION, "ON", 34, 80, 20);
        W.nexts_ready = 1;
    }
    return &W.nexts[sec];
}
