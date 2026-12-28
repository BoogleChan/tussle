/* Training CE's event menu: Rumble's controller with buttons that light and sticks that move (mu_event_menu.h). It is our own
 * drawing (mu_event_words.h, me_pad_px), kept as three layers, its red, gold and white, and put together again only when what
 * is held changes. Its letters are the disc's. SPDX-License-Identifier: GPL-2.0-or-later */
#include <math.h>
#include <string.h>
#include <dolphin/gx.h>
#include <mu_native.h>
#include <mu_work.h>
#include <mu_event_words.h>
#include "mu_event_menu.h"
#include "mu_menu_kit.h"

enum { W = ME_PAD_W, H = ME_PAD_H, KEPT = 0xFFF, PARTS = 13 };
#define K (W / 1204.0f)              /* the drawing's own units to a pixel */

static struct {
    _Alignas(32) u8 layer[3][W * H / 2];
    u16 base[W * H], now[W * H];
    int made, lit;
    f32 stick[2], c[2];
}* p_at;   /* outside the library: mu_work.h */
#define P (*p_at)

MU_WORK(event_pad, p_at)
MU_EXCLUSIONS(event_pad, MU_EXCLUDE(p_at))

static void part(u16* to, int i)
{
    const int w = me_pad_parts[i].w;
    int n = me_pad_parts[i].n, x = 0, y = 0;
    const u16* run = &me_pad_px[me_pad_parts[i].at];
    for (; n > 0; n--, run++) {
        const int v = *run & 0xFFF;
        int k;
        for (k = *run >> 12; k >= 0; k--) {
            if (v != KEPT) {
                to[(me_pad_parts[i].y + y) * W + me_pad_parts[i].x + x] = (u16) v;
            }
            if (++x == w) {
                x = 0;
                y++;
            }
        }
    }
}

static f32 unit(f32 v) { return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; }

/* A round part: it covers what is behind it (fill below 0: it doesn't), then its line. */
static void disc(f32 cx, f32 cy, f32 r, f32 fill, int lit)
{
    const f32 half = 3.5f * K;
    int x, y;
    cx *= K;
    cy *= K;
    r *= K;
    for (y = (int) (cy - r - 3.0f); y <= (int) (cy + r + 3.0f); y++) {
        for (x = (int) (cx - r - 3.0f); x <= (int) (cx + r + 3.0f); x++) {
            const f32 dx = x + 0.5f - cx, dy = y + 0.5f - cy, d = sqrtf(dx * dx + dy * dy);
            const f32 in = fill < 0.0f ? 0.0f : unit(r - d + 0.5f), edge = unit(half - fabsf(d - r) + 0.5f);
            f32 red, gold, white;
            u16* p;
            if ((in <= 0.0f && edge <= 0.0f) || x < 0 || y < 0 || x >= W || y >= H) {
                continue;
            }
            p = &P.now[y * W + x];
            red = (*p >> 8 & 15) * (1.0f - in);
            gold = (*p >> 4 & 15) * (1.0f - in);
            white = (*p & 15) * (1.0f - in);
            if (lit) {
                gold += 15.0f * fill * in;
                white += (15.0f - white) * edge;
            } else {
                red += 15.0f * fill * in;
                red += (15.0f - red) * edge;
                gold *= 1.0f - edge;
                white *= 1.0f - edge;
            }
            *p = (u16) ((int) (red + 0.5f) << 8 | (int) (gold + 0.5f) << 4 | (int) (white + 0.5f));
        }
    }
}

static void make(int lit, const f32* stick, const f32* c)
{
    int i, x, y;
    if (!P.made) {
        part(P.base, 0);
        P.made = 1;
    }
    memcpy(P.now, P.base, sizeof P.now);
    for (i = 1; i < PARTS; i++) {
        if (lit >> (i - 1) & 1) {
            part(P.now, i);
        }
    }
    i = (lit & ME_LIT_STICK) != 0;
    disc(243.0f + 40.0f * stick[0], 353.0f - 40.0f * stick[1], 75.0f, i ? 0.95f : 0.53f, i);
    disc(243.0f + 40.0f * stick[0], 353.0f - 40.0f * stick[1], 46.0f, -1.0f, 0);
    i = (lit & ME_LIT_C) != 0;
    disc(805.0f + 26.0f * c[0], 625.0f - 26.0f * c[1], 72.0f, i ? 0.95f : 0.45f, i);
    disc(805.0f + 32.0f * c[0], 625.0f - 32.0f * c[1], 40.0f, i ? 0.95f : 0.53f, i);
    for (y = 0; y < H; y++) {
        for (x = 0; x < W; x += 2) {
            const int a = P.now[y * W + x], b = P.now[y * W + x + 1], at = ((y / 8) * (W / 8) + x / 8) * 32 + (y % 8) * 4 + (x % 8) / 2;
            P.layer[0][at] = (u8) ((a >> 8 & 15) << 4 | (b >> 8 & 15));
            P.layer[1][at] = (u8) ((a >> 4 & 15) << 4 | (b >> 4 & 15));
            P.layer[2][at] = (u8) ((a & 15) << 4 | (b & 15));
        }
    }
}

void me_pad(f32 x0, f32 y0, f32 x1, f32 y1, int lit, const f32* stick, const f32* c)
{
    static const struct { const char* s; s16 x, y, h; s8 bit; } word[] = {   /* bit: dark on its lit button */
        { "C", 805, 625, 44, 13 }, { "START", 610, 275, 38, -1 }, { "A", 985, 370, 74, 0 },
        { "B", 847, 407, 44, 1 },  { "Y", 944, 228, 44, 3 },      { "X", 1122, 322, 44, 2 },
    };
    const MeRgb red = { 1.0f, 0.4f, 0.4f }, gold = { 1.0f, 226.0f / 255.0f, 120.0f / 255.0f }, dark = { 32.0f / 255.0f, 20.0f / 255.0f, 0.0f };
    const f32 k = (x1 - x0) / 1204.0f;
    int i;
    if (!P.made || lit != P.lit || memcmp(stick, P.stick, sizeof P.stick) != 0 || memcmp(c, P.c, sizeof P.c) != 0) {
        make(lit, stick, c);
        P.lit = lit;
        memcpy(P.stick, stick, sizeof P.stick);
        memcpy(P.c, c, sizeof P.c);
    }
    mk_flat(MK_LETTERS, 0.0f);
    for (i = 0; i < 3; i++) {
        mk_texture(P.layer[i], W, H, GX_TF_I4);
        me_tint(i == 0 ? red : i == 1 ? gold : me_white, 1.0f);
        me_quad(x0, y0, x1, y1, 0.0f, 0.0f, 1.0f, 1.0f);
    }
    for (i = 0; i < (int) ARRAY_SIZE(word); i++) {
        const f32 h = word[i].h * k * 0.8f * ME_U, wide = mk_block_width(word[i].s) * h / 16.0f;
        const f32 mx = word[i].x + (i == 0 ? 32.0f * c[0] : 0.0f), my = word[i].y - (i == 0 ? 32.0f * c[1] : 0.0f);
        me_tint(word[i].bit >= 0 && (lit >> word[i].bit & 1) ? dark : red, 1.0f);
        mk_block_word(word[i].s, (x0 + mx * k - 320.0f) * ME_U - wide * 0.5f, (240.0f - y0 - my * k) * ME_U, ME_Z, h, 100.0f, 0);
    }
}
