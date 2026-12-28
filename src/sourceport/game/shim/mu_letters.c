/* Our words in Melee's own letters (the user, 2026-12-20: "it needs to be completely native"; "add the letters by
 * finding the proper fonts and extend melee's list of letters").
 *
 * A line of a picture's letters is cut at run time from the disc's own pictures: a letter is a run of lit columns (a
 * texel of 8 or more) in the line's rows; an italic line is straightened first (row y moves left by its lean), so
 * its letters stand apart, and leaned back when written. Where each letter is, and the letters no picture has
 * (drawn from fonts fitted to the disc's letters), come from tools/stage_name_glyphs.py (mu_stage_glyphs.h). Each
 * place carries how many runs its picture has, so another disc whose pictures differ falls back to the drawn letters
 * instead of cutting the wrong ones. The rules screens' labels use the same method on 16-row pictures
 * (mn/mnmainrule.c, mu_font_line). */
#include <mu_letters.h>
#include <mu_online_words.h>
#include <mu_stage_glyphs.h>
#include <string.h>
#include <dolphin/gx.h>
#include <sysdolphin/baselib/tobj.h>
#include <mu_native.h>

typedef struct {
    const MuStageLetterAt* at;
    int n_at;
    const MuStageGlyph* glyphs;
    int n_glyphs;
    const unsigned char* glyph_px;
    int y0, h, base, sn, sd;
    int space;   /* a space's columns */
} MuLetterLine;

static const MuLetterLine mu_line_small = {
    mu_stage_small_at, (int) (sizeof mu_stage_small_at / sizeof mu_stage_small_at[0]), mu_stage_small_glyphs,
    (int) (sizeof mu_stage_small_glyphs / sizeof mu_stage_small_glyphs[0]), mu_stage_small_glyphs_px,
    MU_STAGE_SMALL_Y0, MU_STAGE_SMALL_H, MU_STAGE_SMALL_BASE, MU_STAGE_SMALL_SN, MU_STAGE_SMALL_SD, 4,
};
static const MuLetterLine mu_line_big = {
    mu_stage_big_at, (int) (sizeof mu_stage_big_at / sizeof mu_stage_big_at[0]), mu_stage_big_glyphs,
    (int) (sizeof mu_stage_big_glyphs / sizeof mu_stage_big_glyphs[0]), mu_stage_big_glyphs_px, MU_STAGE_BIG_Y0,
    MU_STAGE_BIG_H, MU_STAGE_BIG_BASE, MU_STAGE_BIG_SN, MU_STAGE_BIG_SD, 8,
};

enum { MU_LT_H = 40, MU_LT_W = 48, MU_LT_WIDE = 480, MU_LT_RUNS = 48, MU_LT_PAD = 32 };

static int mu_lt_texel(const u8* px, int w, int x, int y)   /* I4: 8x8 tiles, two texels a byte, the first high */
{
    const u8 b = px[((y / 8) * (w / 8) + x / 8) * 32 + (y % 8) * 4 + (x % 8) / 2];
    return x % 2 == 0 ? b >> 4 : b & 15;
}

static void mu_lt_put(u8* px, int w, int x, int y, int v)
{
    u8* b = &px[((y / 8) * (w / 8) + x / 8) * 32 + (y % 8) * 4 + (x % 8) / 2];
    *b = x % 2 == 0 ? (u8) ((*b & 0x0F) | v << 4) : (u8) ((*b & 0xF0) | v);
}

/* Columns row y of the line moves left when straightened (tools/stage_name_glyphs.py shift(): the same rounding). */
static int mu_lt_shift(const MuLetterLine* l, int y)
{
    const int t = l->sn * (l->base - y);
    return t >= 0 ? (t + l->sd / 2) / l->sd : -((-t + l->sd / 2) / l->sd);
}

static int mu_lt_usable(const MuLetterLine* l, const struct HSD_ImageDesc* d)
{
    return d != NULL && d->format == GX_TF_I4 && d->height >= l->y0 + l->h && d->width % 8 == 0 &&
           d->height % 8 == 0 && d->width + 2 * MU_LT_PAD <= 512 && DP(d->image_ptr) != NULL;
}

/* The straightened line's runs of lit columns, in straightened columns (+MU_LT_PAD). */
static int mu_lt_runs(const MuLetterLine* l, const struct HSD_ImageDesc* d, u16 (*runs)[2])
{
    static u8 lit[512];
    const u8* px = DP(d->image_ptr);
    const int w = d->width + 2 * MU_LT_PAD;
    int x, y, n = 0;
    memset(lit, 0, sizeof lit);
    for (y = 0; y < l->h; y++) {
        const int sh = mu_lt_shift(l, y);
        for (x = 0; x < d->width; x++) {
            if (mu_lt_texel(px, d->width, x, l->y0 + y) >= 8) {
                const int xx = x - sh + MU_LT_PAD;
                if (xx >= 0 && xx < w) {
                    lit[xx] = 1;
                }
            }
        }
    }
    x = 0;
    while (x < w && n < MU_LT_RUNS) {
        int s;
        if (!lit[x]) {
            x++;
            continue;
        }
        s = x;
        while (x < w && lit[x]) {
            x++;
        }
        runs[n][0] = (u16) s;
        runs[n][1] = (u16) x;
        n++;
    }
    return n;
}

/* A letter, upright: its columns (a soft column each side) and width, or -1. */
static int mu_lt_letter(const MuLetterLine* l, struct HSD_ImageDesc* const* pics, int n_pics, char c,
                        u8 px[MU_LT_H][MU_LT_W])
{
    int i, x, y;
    memset(px, 0, MU_LT_H * MU_LT_W);
    for (i = 0; i < l->n_at; i++) {
        const struct HSD_ImageDesc* d;
        u16 runs[MU_LT_RUNS][2];
        int s, e, w;
        const u8* src;
        if (l->at[i].ch != c) {
            continue;
        }
        if (l->at[i].image >= n_pics) {
            break;
        }
        d = pics[l->at[i].image];
        if (!mu_lt_usable(l, d) || mu_lt_runs(l, d, runs) != l->at[i].count) {
            break;   /* another disc's pictures: the drawn letters below */
        }
        s = runs[l->at[i].which][0];
        e = runs[l->at[i].which][1];
        w = e - s + 2;
        if (w > MU_LT_W || w < 3) {
            break;
        }
        src = DP(d->image_ptr);
        for (y = 0; y < l->h; y++) {
            const int sh = mu_lt_shift(l, y);
            for (x = 0; x < d->width; x++) {
                const int xx = x - sh + MU_LT_PAD - (s - 1);
                if (xx >= 0 && xx < w) {
                    const int v = mu_lt_texel(src, d->width, x, l->y0 + y);
                    if (v > px[y][xx]) {
                        px[y][xx] = (u8) v;
                    }
                }
            }
        }
        return w;
    }
    for (i = 0; i < l->n_glyphs; i++) {
        const MuStageGlyph* g = &l->glyphs[i];
        const int bytes = (g->w + 1) / 2;
        if (g->ch != c || g->w > MU_LT_W) {
            continue;
        }
        for (y = 0; y < l->h; y++) {
            for (x = 0; x < g->w; x++) {
                const u8 b = l->glyph_px[g->at + y * bytes + x / 2];
                px[y][x] = (u8) (x % 2 == 0 ? b >> 4 : b & 15);
            }
        }
        return g->w;
    }
    return -1;
}

/* One line onto its rows of out (out_w wide), centred and leaned as the disc's; narrowed when too wide. */
static u8 mu_lt_wide[MU_LT_H][MU_LT_WIDE];
static int mu_lt_line(const MuLetterLine* l, struct HSD_ImageDesc* const* pics, int n_pics, const char* text,
                      u8* out, int out_w)
{
    int cur = 1, w, x, y, room, lean_l, lean_r, at;
    memset(mu_lt_wide, 0, sizeof mu_lt_wide);
    for (; *text != 0; text++) {
        u8 px[MU_LT_H][MU_LT_W];
        int lw;
        if (*text == ' ') {
            cur += l->space;
            continue;
        }
        lw = mu_lt_letter(l, pics, n_pics, *text, px);
        if (lw < 2) {
            lw = mu_lt_letter(l, pics, n_pics, '?', px);   /* a letter none has (a name's) */
            if (lw < 2) {
                continue;
            }
        }
        for (x = 0; x < lw; x++) {
            const int dx = cur - 1 + x;
            if (dx < 0 || dx >= MU_LT_WIDE) {
                break;
            }
            for (y = 0; y < l->h; y++) {
                if (px[y][x] > mu_lt_wide[y][dx]) {
                    mu_lt_wide[y][dx] = px[y][x];
                }
            }
        }
        cur += (lw - 2) + 1;
        if (cur >= MU_LT_WIDE) {
            cur = MU_LT_WIDE;
            break;
        }
    }
    w = cur;
    if (w <= 1) {
        return 1;
    }
    /* The lean takes columns: the top row goes furthest right, the lowest furthest left. */
    lean_r = mu_lt_shift(l, 0) > 0 ? mu_lt_shift(l, 0) : 0;
    lean_l = mu_lt_shift(l, l->h - 1) < 0 ? -mu_lt_shift(l, l->h - 1) : 0;
    room = out_w - 4 - lean_l - lean_r;
    if (w > room) {
        /* Narrowed: each column the mean of the line's columns under it. */
        int nx;
        static u8 narrow[MU_LT_H][MU_LT_WIDE];
        for (nx = 0; nx < room; nx++) {
            const int a = nx * w / room;
            int b = (nx + 1) * w / room;
            if (b <= a) {
                b = a + 1;
            }
            for (y = 0; y < l->h; y++) {
                int sum = 0, k;
                for (k = a; k < b; k++) {
                    sum += mu_lt_wide[y][k];
                }
                narrow[y][nx] = (u8) ((sum + (b - a) / 2) / (b - a));
            }
        }
        memcpy(mu_lt_wide, narrow, sizeof narrow);
        w = room;
    }
    at = 2 + lean_l + (room - w) / 2;
    for (y = 0; y < l->h; y++) {
        const int sh = mu_lt_shift(l, y);
        for (x = 0; x < w; x++) {
            const int ox = at + x + sh;
            const int v = mu_lt_wide[y][x];
            if (v != 0 && ox >= 0 && ox < out_w) {
                mu_lt_put(out, out_w, ox, l->y0 + y, v);
            }
        }
    }
    return 1;
}

int mu_stage_plate_write(struct HSD_ImageDesc* const* pics, int n, const char* small, const char* big,
                         unsigned char* out)
{
    memset(out, 0, MU_PLATE_BYTES);
    if (pics == NULL || n < 1 || !mu_lt_usable(&mu_line_big, pics[0]) || pics[0]->width != MU_PLATE_W ||
        pics[0]->height != MU_PLATE_H)
    {
        return 0;
    }
    if (small != NULL) {
        mu_lt_line(&mu_line_small, pics, n, small, out, MU_PLATE_W);
    }
    if (big != NULL) {
        mu_lt_line(&mu_line_big, pics, n, big, out, MU_PLATE_W);
    }
    return 1;
}

/* ---- Online Play's words (mu_letters.h): letters copied whole, where the mockup the user agreed has them. */
static unsigned int mu_ow_hash(const struct HSD_ImageDesc* d)
{
    const u8* px = DP(d->image_ptr);
    unsigned int h = 2166136261u;
    int x, y;
    for (y = 0; y < d->height; y++) {
        for (x = 0; x < d->width; x++) {
            h = (h ^ (unsigned int) mu_lt_texel(px, d->width, x, y)) * 16777619u;
        }
    }
    return h;
}

/* Where letters touch, the brighter pixel. to: one byte a pixel, w wide. */
static void mu_ow_copy(const struct HSD_ImageDesc* const* pics, const MuWordRun* r, int n, u8* to, int w)
{
    for (; n > 0; n--, r++) {
        const struct HSD_ImageDesc* d = pics[r->pic];
        const u8* px = DP(d->image_ptr);
        int x;
        for (x = 0; x < r->n; x++) {
            const u8 v = (u8) mu_lt_texel(px, d->width, r->sx + x, r->sy);
            u8* o = &to[r->dy * w + r->dx + x];
            if (v > *o) {
                *o = v;
            }
        }
    }
}

/* One pixel of a smaller copy: the mean of what it covers (letters.py area()). */
static int mu_ow_area(const u8* from, int w, int h, int dw, int dh, int dx, int dy)
{
    int x, y, sum = 0;
    for (y = dy * h / dh; y < h && y * dh < (dy + 1) * h; y++) {
        const int y0 = y * dh > dy * h ? y * dh : dy * h, y1 = (y + 1) * dh < (dy + 1) * h ? (y + 1) * dh : (dy + 1) * h;
        for (x = dx * w / dw; x < w && x * dw < (dx + 1) * w; x++) {
            const int x0 = x * dw > dx * w ? x * dw : dx * w, x1 = (x + 1) * dw < (dx + 1) * w ? (x + 1) * dw : (dx + 1) * w;
            sum += from[y * w + x] * (x1 - x0) * (y1 - y0);
        }
    }
    return (sum + w * h / 2) / (w * h);
}

int mu_online_words(const void* const lists[4], struct HSD_ImageDesc** list, struct HSD_ImageDesc** title)
{
    enum { PICS = sizeof mu_ow_pics / sizeof mu_ow_pics[0] };
    static _Alignas(32) u8 list_px[MU_ONLINE_LIST_W * MU_ONLINE_LIST_H / 2];
    static _Alignas(32) u8 title_px[MU_ONLINE_TITLE_W * ((MU_ONLINE_TITLE_H + 7) / 8 * 8) / 2];
    static u8 flat[MU_ONLINE_LIST_W * MU_ONLINE_LIST_H], wide[MU_OW_TITLE_W * MU_ONLINE_TITLE_H], k[MU_OW_K_W * MU_OW_K_H];
    static struct HSD_ImageDesc desc[2];
    const struct HSD_ImageDesc* pics[PICS];
    int i, x, y;
    for (i = 0; i < PICS; i++) {
        const DISC_PTR(struct HSD_ImageDesc)* const at = lists[mu_ow_pics[i].list];
        pics[i] = at != NULL ? DP(at[mu_ow_pics[i].at]) : NULL;
        if (pics[i] == NULL || pics[i]->format != GX_TF_I4 || pics[i]->width % 8 != 0 || pics[i]->width > 256 ||
            pics[i]->height > 256 || DP(pics[i]->image_ptr) == NULL || mu_ow_hash(pics[i]) != mu_ow_pics[i].hash)
        {
            return 0;
        }
    }
    memset(flat, 0, sizeof flat);
    memset(wide, 0, sizeof wide);
    memset(k, 0, sizeof k);
    mu_ow_copy(pics, mu_ow_list, (int) (sizeof mu_ow_list / sizeof mu_ow_list[0]), flat, MU_ONLINE_LIST_W);
    mu_ow_copy(pics, mu_ow_k, (int) (sizeof mu_ow_k / sizeof mu_ow_k[0]), k, MU_OW_K_W);
    mu_ow_copy(pics, mu_ow_title, (int) (sizeof mu_ow_title / sizeof mu_ow_title[0]), wide, MU_OW_TITLE_W);
    for (y = 0; y < MU_OW_K_DH; y++) {
        for (x = 0; x < MU_OW_K_DW; x++) {
            const int v = mu_ow_area(k, MU_OW_K_W, MU_OW_K_H, MU_OW_K_DW, MU_OW_K_DH, x, y);
            u8* o = &flat[(MU_OW_K_Y + y) * MU_ONLINE_LIST_W + MU_OW_K_X + x];
            if (v > *o) {
                *o = (u8) v;
            }
        }
    }
    for (y = 0; y < MU_OW_U_H; y++) {
        for (x = 0; x < MU_OW_U_W; x++) {
            const char c = mu_ow_u[y * MU_OW_U_W + x];
            const int v = c <= '9' ? c - '0' : c - 'A' + 10;
            u8* o = &flat[(MU_OW_U_Y + y) * MU_ONLINE_LIST_W + MU_OW_U_X + x];
            if (v > *o) {
                *o = (u8) v;
            }
        }
    }
    for (y = 0; y < MU_ONLINE_LIST_H; y++) {
        for (x = 0; x < MU_ONLINE_LIST_W; x++) {
            mu_lt_put(list_px, MU_ONLINE_LIST_W, x, y, flat[y * MU_ONLINE_LIST_W + x]);
        }
    }
    for (y = 0; y < MU_ONLINE_TITLE_H; y++) {
        for (x = 0; x < MU_OW_TITLE_DW; x++) {
            mu_lt_put(title_px, MU_ONLINE_TITLE_W, MU_OW_TITLE_X + x, y,
                      mu_ow_area(wide, MU_OW_TITLE_W, MU_ONLINE_TITLE_H, MU_OW_TITLE_DW, MU_ONLINE_TITLE_H, x, y));
        }
    }
    memset(desc, 0, sizeof desc);
    for (i = 0; i < 2; i++) {
        desc[i].image_ptr.raw = (mu_u32) (mu_uptr) (i == 0 ? list_px : title_px);
        desc[i].width = i == 0 ? MU_ONLINE_LIST_W : MU_ONLINE_TITLE_W;
        desc[i].height = i == 0 ? MU_ONLINE_LIST_H : MU_ONLINE_TITLE_H;
        desc[i].format = GX_TF_I4;
    }
    *list = &desc[0];
    *title = &desc[1];
    return 1;
}
