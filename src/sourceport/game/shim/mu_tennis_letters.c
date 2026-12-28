/* The large letters of Tennis Mode's score board (mu_tennis_board.c). The game's font is 32 pixels to a letter, and the
 * points stand several times that size. So each letter the board uses is made again once, at the match's setup, from the
 * game's own: six times its size, its edge found again and drawn sharp, white with the black line the game's text has.
 * They come in as Tournament mode's "Round One" does (GmTou3p model 3): letter after letter, each with its outline closing
 * on it. SPDX-License-Identifier: GPL-2.0-or-later */
#include <math.h>
#include <string.h>
#include <dolphin/gx.h>
#include <dolphin/os.h>
#include <mu_native.h>
#include <sysdolphin/baselib/memory.h>
#include <sysdolphin/baselib/sislib_font.h>
#include "mu_tennis.h"

#define SS 6                  /* times the font's size */
#define PAD 5                 /* the font's pixels round a letter */
#define GAP (3.0f * SS)       /* between letters */
#define SPACE (10.0f * SS)
#define RADIUS 15             /* the blur's reach: 2.5 times its width, SS */

typedef struct Letter {
    u8* picture;              /* IA4: the white in its color, the black line's outside in its alpha. NULL: a space */
    u16 w, h;
    f32 x0, x1, y0, y1;       /* the letter's own edges in it */
    f32 mid_x, mid_y;         /* the middle of its square in the font: its outline closes on that */
} Letter;
static Letter letter[128];
static const char used[] = "013456789AGadegimnopt";

float floorf(float);

static f32 clamp1(f32 v)
{
    return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v;
}

static int font_index(char c)
{
    const u8 trail = (u8) (c + (c >= 'a' ? 0x20 : 0x1F));   /* full width, as the game's text has them */
    int k;
    for (k = 0; k < 255; k++) {
        if (lbl_8040C8C0[k].lead == 0x82 && lbl_8040C8C0[k].trail == trail) {
            const int code = HSD_SisLib_8040C680[k].hi << 8 | HSD_SisLib_8040C680[k].lo;
            return code >= 0x2000 && code < 0x20FF ? code - 0x2000 : -1;
        }
    }
    return -1;
}

static f32 font_pixel(const u8* data, int x, int y)   /* 32x32, I4 in blocks of 8x8 */
{
    u8 v;
    if (x < 0 || y < 0 || x >= 32 || y >= 32) {
        return 0.0f;
    }
    v = data[((y >> 3) * 4 + (x >> 3)) * 32 + (y & 7) * 4 + ((x & 7) >> 1)];
    return (x & 1 ? v & 15 : v >> 4) / 15.0f;
}

/* The distance of each pixel from the nearest one that is on (Felzenszwalb and Huttenlocher): rows of n, in place. */
static void edge_line(f32* f, int n, int step, f32* q, f32* z, s16* v)
{
    int i, k = 0;
    for (i = 0; i < n; i++) {
        q[i] = f[i * step];
    }
    v[0] = 0;
    z[0] = -1e9f;
    z[1] = 1e9f;
    for (i = 1; i < n; i++) {
        f32 s;
        for (;;) {
            s = ((q[i] + i * i) - (q[v[k]] + v[k] * v[k])) / (2 * (i - v[k]));
            if (s > z[k] || k == 0) {
                break;
            }
            k--;
        }
        k++;
        v[k] = (s16) i;
        z[k] = s;
        z[k + 1] = 1e9f;
    }
    for (i = 0, k = 0; i < n; i++) {
        while (z[k + 1] < i) {
            k++;
        }
        f[i * step] = (f32) ((i - v[k]) * (i - v[k])) + q[v[k]];
    }
}

static void edges(f32* f, int w, int h, f32* q, f32* z, s16* v)
{
    int i;
    for (i = 0; i < w; i++) {
        edge_line(f + i, h, w, q, z, v);
    }
    for (i = 0; i < h; i++) {
        edge_line(f + i * w, w, 1, q, z, v);
    }
}

static void cubic(f32 t, f32* w)
{
    w[0] = ((-t + 2.0f) * t - 1.0f) * t * 0.5f;
    w[1] = ((3.0f * t - 5.0f) * t * t + 2.0f) * 0.5f;
    w[2] = ((-3.0f * t + 4.0f) * t + 1.0f) * t * 0.5f;
    w[3] = (t - 1.0f) * t * t * 0.5f;
}

/* a, b, c: work of the largest letter's size; line: of its longer side's, three times over */
static void letter_make(Letter* to, const u8* data, const int* box, f32* a, f32* b, f32* c, f32* line)
{
    const int w = OSRoundUp32B((box[2] - box[0] + 1 + 2 * PAD) * SS), h = ((box[3] - box[1] + 1 + 2 * PAD) * SS + 3) & ~3;
    f32 kernel[2 * RADIUS + 1], sum = 0.0f;
    int x, y, i, j;
    for (i = -RADIUS; i <= RADIUS; i++) {
        sum += kernel[i + RADIUS] = expf(-(f32) (i * i) / (2.0f * SS * SS));
    }
    for (y = 0; y < h; y++) {
        const f32 sy = (y + 0.5f) / SS - PAD - 0.5f + box[1];
        const int y0 = (int) floorf(sy);
        f32 wy[4];
        cubic(sy - y0, wy);
        for (x = 0; x < w; x++) {
            const f32 sx = (x + 0.5f) / SS - PAD - 0.5f + box[0];
            const int x0 = (int) floorf(sx);
            f32 wx[4], v = 0.0f;
            if (x0 + 2 >= box[0] && x0 - 1 <= box[2] && y0 + 2 >= box[1] && y0 - 1 <= box[3]) {
                cubic(sx - x0, wx);
                for (j = 0; j < 4; j++) {
                    for (i = 0; i < 4; i++) {
                        v += wy[j] * wx[i] * font_pixel(data, x0 + i - 1, y0 + j - 1);
                    }
                }
            }
            a[y * w + x] = v;
        }
    }
    /* The pixels' own steps go in a small blur; the edge is where half is left of it. */
    for (y = 0; y < h; y++) {
        for (x = 0; x < w; x++) {
            f32 v = 0.0f;
            for (i = -RADIUS; i <= RADIUS; i++) {
                if (x + i >= 0 && x + i < w) {
                    v += kernel[i + RADIUS] * a[y * w + x + i];
                }
            }
            b[y * w + x] = v / sum;
        }
    }
    for (y = 0; y < h; y++) {
        for (x = 0; x < w; x++) {
            a[y * w + x] = 0.0f;
        }
        for (i = -RADIUS; i <= RADIUS; i++) {
            if (y + i >= 0 && y + i < h) {
                const f32 k = kernel[i + RADIUS] / sum;
                const f32* from = b + (y + i) * w;
                for (x = 0; x < w; x++) {
                    a[y * w + x] += k * from[x];
                }
            }
        }
    }
    for (i = 0; i < w * h; i++) {
        const int on = a[i] > 0.5f;
        b[i] = on ? 0.0f : 1e9f;
        c[i] = on ? 1e9f : 0.0f;
    }
    edges(b, w, h, line, line + 512, (s16*) (line + 1024));
    edges(c, w, h, line, line + 512, (s16*) (line + 1024));

    to->picture = HSD_MemAlloc(w * h);
    to->w = (u16) w;
    to->h = (u16) h;
    to->x0 = (f32) w;
    to->y0 = (f32) h;
    to->x1 = to->y1 = 0.0f;
    to->mid_x = (16 + PAD - box[0]) * (f32) SS;
    to->mid_y = (16 + PAD - box[1]) * (f32) SS;
    for (y = 0; y < h; y++) {
        for (x = 0; x < w; x++) {
            const f32 in = sqrtf(c[y * w + x]) - sqrtf(b[y * w + x]);   /* inside is more than 0 */
            const u8 white = (u8) (15.0f * clamp1(0.5f + 0.15f * SS + in) + 0.5f);
            const u8 black = (u8) (15.0f * clamp1(0.5f + 2.15f * SS + in) + 0.5f);
            to->picture[((y >> 2) * (w >> 3) + (x >> 3)) * 32 + (y & 3) * 8 + (x & 7)] = (u8) (black << 4 | white);
            if (clamp1(0.5f + 1.1f * SS + in) > 0.5f) {
                to->x0 = x < to->x0 ? x : to->x0;
                to->x1 = x > to->x1 ? x : to->x1;
                to->y0 = y < to->y0 ? y : to->y0;
                to->y1 = y > to->y1 ? y : to->y1;
            }
        }
    }
    DCFlushRange(to->picture, w * h);
}

/* The letters to have ready: those of `used`, and the 0 all are measured by. */
void mu_tennis_letters_of(const char* used)
{
    static const u32 most = (32 + 2 * PAD) * SS + 32;
    f32* work = HSD_MemAlloc(most * most * 3 * sizeof(f32) + 1600 * sizeof(f32));
    int i, x, y;
    memset(letter, 0, sizeof letter);
    if (work == NULL) {
        return;
    }
    for (i = 0; used[i] != 0; i++) {
        const int g = font_index(used[i]);
        int box[4] = { 32, 32, -1, -1 };
        const u8* data;
        if (g < 0 || letter[used[i] & 127].picture != NULL) {
            continue;
        }
        data = (const u8*) HSD_SisLib_FontAtlas[g].data;
        for (y = 0; y < 32; y++) {
            for (x = 0; x < 32; x++) {
                if (font_pixel(data, x, y) > 0.0f) {
                    box[0] = x < box[0] ? x : box[0];
                    box[1] = y < box[1] ? y : box[1];
                    box[2] = x > box[2] ? x : box[2];
                    box[3] = y > box[3] ? y : box[3];
                }
            }
        }
        if (box[2] >= 0) {
            letter_make(&letter[(int) used[i]], data, box, work, work + most * most, work + 2 * most * most,
                        work + 3 * most * most);
        }
    }
    HSD_Free(work);
}

void mu_tennis_letters_make(void)
{
    mu_tennis_letters_of(used);
}

static f32 wide(const char* s)
{
    f32 w = -GAP;
    for (; *s != 0; s++) {
        const Letter* l = &letter[*s & 127];
        w += l->picture != NULL ? l->x1 - l->x0 + GAP : SPACE;
    }
    return w;
}

/* Text centred on x, y (pixels of the board): size is a number's height, w the widest it may be. enter: frames since it
 * came in, or less than 0 when it stands there already. */
void mu_tennis_letters(const char* s, f32 x, f32 y, f32 size, f32 w, const f32* color, f32 alpha, f32 enter)
{
    const Letter* cap = &letter['0'];
    const f32 tall = cap->y1 - cap->y0, all = wide(s);
    f32 k;
    int pass, i;
    if (cap->picture == NULL || alpha <= 0.002f) {
        return;
    }
    k = size / tall;
    if (all * k > w) {
        k = w / all;
    }
    for (pass = 0; pass < 2; pass++) {   /* the letters, then the outlines that close on them, added */
        f32 at = x - all * k * 0.5f;
        for (i = 0; s[i] != 0; i++) {
            const Letter* l = &letter[s[i] & 127];
            const f32 t = enter < 0.0f ? 99.0f : enter - 5.0f * i;
            if (l->picture == NULL) {
                at += SPACE * k;
                continue;
            }
            if (t >= 0.0f && (pass == 0 || t < 10.0f)) {
                /* up and down as the font has them, the numbers' middle on y */
                const f32 row = (cap->y0 + cap->y1) * 0.5f - cap->mid_y + l->mid_y;
                const f32 X = at - l->x0 * k, Y = y - row * k, z = pass == 0 ? 1.0f : 1.856f - 0.0856f * t;
                const f32 mx = X + l->mid_x * k, my = Y + l->mid_y * k;
                GXTexObj tex;
                GXColor c;
                GXInitTexObj(&tex, l->picture, l->w, l->h, GX_TF_IA4, GX_CLAMP, GX_CLAMP, GX_FALSE);
                GXLoadTexObj(&tex, GX_TEXMAP0);
                c.r = (u8) (255.0f * (pass ? 0.8f : color[0]));
                c.g = (u8) (255.0f * (pass ? 0.8f : color[1]));
                c.b = (u8) (255.0f * (pass ? 0.8f : color[2]));
                c.a = (u8) (255.0f * alpha);
                GXSetTevColor(GX_TEVREG0, c);
                if (pass == 0) {
                    GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_C0, GX_CC_TEXC, GX_CC_ZERO);
                } else {
                    GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_C0, GX_CC_ZERO, GX_CC_TEXC, GX_CC_ZERO);
                }
                GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_TEXA, GX_CA_A0, GX_CA_ZERO);
                GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, pass == 0 ? GX_BL_INVSRCALPHA : GX_BL_ONE, GX_LO_CLEAR);
                mu_tennis_quad(mx + (X - mx) * z, my + (Y - my) * z, mx + (X + l->w * k - mx) * z, my + (Y + l->h * k - my) * z);
            }
            at += (l->x1 - l->x0 + GAP) * k;
        }
    }
    GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
}
