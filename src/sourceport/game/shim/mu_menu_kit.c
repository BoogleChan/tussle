/* The drawing kit of the port's pages in Melee's own menus (mu_menu_kit.h). SPDX-License-Identifier: GPL-2.0-or-later */
#include <string.h>
#include <dolphin/gx.h>
#include <dolphin/os.h>
#include <melee/lb/lbarchive.h>
#include <melee/lb/lbspdisplay.h>
#include <melee/mn/mnmain.h>
#include <melee/sc/types.h>
#include <sysdolphin/baselib/cobj.h>
#include <sysdolphin/baselib/dobj.h>
#include <sysdolphin/baselib/jobj.h>
#include <sysdolphin/baselib/mobj.h>
#include <sysdolphin/baselib/sislib_font.h>
#include <sysdolphin/baselib/state.h>
#include <sysdolphin/baselib/tev.h>
#include <sysdolphin/baselib/tobj.h>
#include <mu_native.h>
#include <mu_work.h>
#include <mu_sound_glyphs.h>
#include "mu_menu_kit.h"

#define EVERY_PASS (HSD_TRSP_OPA | HSD_TRSP_XLU | HSD_TRSP_TEXEDGE)

/* The block letters at twice their size, one a cell; the side words at twice theirs. */
enum { CELL_W = 64, CELL_H = 40, CELLS = 56, ATLAS_W = 512, ATLAS_H = 280, EDGE = 4 };
enum { SIDE_W = 136, SIDE_H = 32, SIDES = 128 };

static struct {
    _Alignas(32) u8 atlas[ATLAS_W * ATLAS_H / 2];
    _Alignas(32) u8 side[SIDES][SIDE_W * SIDE_H];
    HSD_ImageDesc side_desc[SIDES];
    const char* side_word[SIDES];
    int sides;
    u8 wide[128];            /* a letter's width in the atlas, 0: not there */
    u8 cell[128];
    int cells;
    u8 glow_w[128];
    u8 glow[128][16][40];    /* the side words' letters */
    u16 glyph[128];          /* the text font's */
    int ready;               /* 1 made, -1 this disc's pictures aren't the ones expected */
    int flat;
    f32 dy;                  /* the flat drawing's shift */
}* k_at;   /* outside the library: mu_work.h */
#define K (*k_at)

/* All of it belongs to a menu; a match never touches it. */
MU_WORK(menu_kit, k_at)
MU_EXCLUSIONS(menu_kit, MU_EXCLUDE(k_at))

/* ---- pictures ---- */

HSD_JObj* mk_joint(HSD_JObj* root, int i)
{
    HSD_JObj* j = NULL;
    lb_80011E24(root, &j, i, -1);
    return j;
}

HSD_TObj* mk_tobj_of(HSD_JObj* root, int i, int mesh)
{
    HSD_JObj* j = mk_joint(root, i);
    HSD_DObj* d = j != NULL ? HSD_JObjGetDObj(j) : NULL;
    while (d != NULL && mesh-- > 0) {
        d = d->next;
    }
    return d != NULL && d->mobj != NULL ? d->mobj->tobj : NULL;
}

const HSD_ImageDesc* mk_image_of(HSD_JObj* root, int i, int mesh)
{
    const HSD_TObj* t = mk_tobj_of(root, i, mesh);
    return t != NULL ? t->imagedesc : NULL;
}

static int texel(const HSD_ImageDesc* d, int x, int y)   /* I4 */
{
    const u8* px = DP(d->image_ptr);
    const int across = (d->width + 7) / 8;
    u8 b;
    if (x < 0 || y < 0 || x >= d->width || y >= d->height) {
        return 0;
    }
    b = px[((y / 8) * across + x / 8) * 32 + (y % 8) * 4 + (x % 8) / 2];
    return x % 2 == 0 ? b >> 4 : b & 15;
}

static void put(u8* px, int w, int x, int y, int v)
{
    u8* b = &px[((y / 8) * (w / 8) + x / 8) * 32 + (y % 8) * 4 + (x % 8) / 2];
    *b = x % 2 == 0 ? (u8) ((*b & 0x0F) | v << 4) : (u8) ((*b & 0xF0) | v);
}

/* Between texels, no further than the box x0..x1, y0..y1. */
static f32 sample(const HSD_ImageDesc* d, f32 x, f32 y, int x0, int y0, int x1, int y1)
{
    f32 s = 0.0f;
    int ix, iy, i, k;
    x = x < x0 ? x0 : x > x1 ? x1 : x;
    y = y < y0 ? y0 : y > y1 ? y1 : y;
    ix = (int) x;
    iy = (int) y;
    for (i = 0; i < 2; i++) {
        for (k = 0; k < 2; k++) {
            const f32 w = (i ? x - ix : 1.0f - (x - ix)) * (k ? y - iy : 1.0f - (y - iy));
            if (w > 0.0f) {
                s += w * texel(d, ix + i, iy + k);
            }
        }
    }
    return s;
}

/* The nth letter of a word's picture: a run of columns with a texel of `lit` or more. 0: not `count` letters there. */
static int letter(const HSD_ImageDesc* d, int count, int nth, int lit, int* x0, int* x1)
{
    int x, y, n = 0, inside = 0;
    if (d == NULL || d->format != GX_TF_I4) {
        return 0;
    }
    for (x = 0; x <= d->width; x++) {
        int here = 0;
        for (y = 0; x < d->width && y < d->height && !here; y++) {
            here = texel(d, x, y) >= lit;
        }
        if (here && !inside && n == nth) {
            *x0 = x;
        }
        if (!here && inside) {
            if (n == nth) {
                *x1 = x - 1;
            }
            n++;
        }
        inside = here;
    }
    return n == count;
}

static int new_cell(int c, int w)
{
    if (K.cells >= CELLS || w > CELL_W - 2 * EDGE) {
        return -1;
    }
    K.cell[c] = (u8) K.cells;
    K.wide[c] = (u8) w;
    return K.cells++;
}

/* A word's letters into the atlas, those not there yet. */
static int cut_word(const HSD_ImageDesc* d, const char* word, int lit)
{
    const int n = (int) strlen(word);
    int i, x, y, x0 = 0, x1 = 0, y0 = -1, y1 = -1;
    if (!letter(d, n, 0, lit, &x0, &x1)) {
        return 0;
    }
    for (y = 0; y < d->height; y++) {
        for (x = 0; x < d->width; x++) {
            if (texel(d, x, y) >= lit) {
                y0 = y0 < 0 ? y : y0;
                y1 = y;
            }
        }
    }
    for (i = 0; i < n; i++) {
        const int c = word[i];
        const f32 k = (y1 - y0 + 1) / 32.0f;
        int w, cell;
        if (K.wide[c] != 0) {
            continue;
        }
        letter(d, n, i, lit, &x0, &x1);
        w = (int) ((x1 - x0 + 1) / k + 0.5f);
        cell = new_cell(c, w);
        if (cell < 0) {
            return 0;
        }
        for (y = 0; y < 32; y++) {
            for (x = 0; x < w; x++) {
                const f32 v = sample(d, x0 + (x + 0.5f) * (x1 - x0 + 1) / w - 0.5f, y0 + (y + 0.5f) * k - 0.5f, x0, y0, x1, y1);
                put(K.atlas, ATLAS_W, cell % 8 * CELL_W + EDGE + x, cell / 8 * CELL_H + EDGE + y, (int) (v + 0.5f));
            }
        }
    }
    return 1;
}

static int own_letters(void)
{
    int i, x, y;
    for (i = 0; i < (int) ARRAY_SIZE(mu_sound_glyphs); i++) {
        const MuSoundGlyph* g = &mu_sound_glyphs[i];
        const u8* px = &mu_sound_glyph_px[g->at];
        const int cell = new_cell((u8) g->c, g->w);
        if (cell < 0) {
            return 0;
        }
        for (y = 0; y < 32; y++) {
            for (x = 0; x < g->w; x++) {
                const u8 b = px[y * ((g->w + 1) / 2) + x / 2];
                put(K.atlas, ATLAS_W, cell % 8 * CELL_W + EDGE + x, cell / 8 * CELL_H + EDGE + y, x % 2 == 0 ? b >> 4 : b & 15);
            }
        }
    }
    return 1;
}

/* The side words' glowing letters (CHANNEL, NAME, NEXT SCREEN), from the frame's own words, with their glow. */
enum { GLOW_W = 40, GLOW_H = 16 };
static const struct { int joint; const char* word; } glow_words[] = {
    { 73, "NAME" }, { 74, "NEXTSCREEN" }, { 72, "DEFLICKER" }, { 76, "VOLUME" }, { 75, "SUBJECTTABLE" }, { 71, "CHANNEL" },
};

static f32 glow(int c, f32 x, f32 y)   /* between texels; y down, 0 to 16 */
{
    const int w = K.glow_w[c];
    f32 s = 0.0f;
    int ix, iy, i, k;
    if (x < 0.0f || x >= w || y < 0.0f || y >= GLOW_H) {
        return 0.0f;
    }
    x = x < 0.5f ? 0.0f : x > w - 0.5f ? w - 1.0f : x - 0.5f;
    y = y < 0.5f ? 0.0f : y > GLOW_H - 0.5f ? GLOW_H - 1.0f : y - 0.5f;
    ix = (int) x;
    iy = (int) y;
    for (i = 0; i < 2; i++) {
        for (k = 0; k < 2; k++) {
            const f32 q = (i ? x - ix : 1.0f - (x - ix)) * (k ? y - iy : 1.0f - (y - iy));
            if (q > 0.0f) {
                s += q * K.glow[c][iy + k][ix + i];
            }
        }
    }
    return s;
}

static f32 most(f32 a, f32 b) { return a > b ? a : b; }

/* Five letters no word has: P is R without its leg, Y is V on T's stem, W is M turned over, G is C with E's bar, Z is N on
 * its side. */
static void made_letter(int c)
{
    const int from = c == 'P' ? 'R' : c == 'Y' ? 'V' : c == 'W' ? 'M' : c == 'Z' ? 'N' : 'C', w = K.glow_w[from];
    u8 made[GLOW_H][GLOW_W];
    int x, y;
    memset(made, 0, sizeof made);
    for (y = 0; y < GLOW_H; y++) {
        for (x = 0; x < w; x++) {
            const f32 u = x + 0.5f, v = y + 0.5f;
            f32 a = glow(from, u, v);
            if (c == 'P' && v >= 9.0f) {
                const f32 q = (u / w - 0.42f) / 0.18f;
                a *= q <= 0.0f ? 1.0f : q >= 1.0f ? 0.0f : 1.0f - q;
            } else if (c == 'Y') {
                a = v < 8.6f ? glow('V', u, v * 16.0f / 13.0f) : 0.0f;
                a = most(a, v >= 8.0f ? glow('T', u + (K.glow_w['T'] - w) * 0.5f, v) : 0.0f);
            } else if (c == 'W') {
                a = glow('M', u, 16.0f - v);
            } else if (c == 'Z') {
                a = glow('N', (v - 8.0f) * w / 16.0f + w * 0.5f, 8.0f - (u - w * 0.5f) * 16.0f / w);
            } else if (c == 'G') {
                const f32 x0 = w * 0.5f, bar = w * 0.5f - 3.0f, ix = w - K.glow_w['I'] * 0.5f - 6.0f;
                if (u >= x0 && u < x0 + bar && v >= 7.0f && v < 11.0f) {
                    a = most(a, glow('E', 4.0f + (u - x0) / bar * (K.glow_w['E'] - 8), 6.0f + (v - 7.0f)));
                }
                if (v >= 6.6f && v < 14.6f) {
                    a = most(a, glow('I', u - ix, 7.0f + (v - 6.6f) * 9.0f / 8.0f));
                }
            }
            made[y][x] = (u8) (a + 0.5f);
        }
    }
    K.glow_w[c] = (u8) w;
    memcpy(K.glow[c], made, sizeof made);
}

static int glow_letters(HSD_JObj* panel)
{
    int i, k, x, y, x0 = 0, x1 = 0;
    for (i = 0; i < (int) ARRAY_SIZE(glow_words); i++) {
        const HSD_ImageDesc* d = mk_image_of(panel, glow_words[i].joint, 0);
        const char* word = glow_words[i].word;
        for (k = 0; word[k] != 0; k++) {
            const int c = word[k];
            if (K.glow_w[c] != 0) {
                continue;
            }
            if (!letter(d, (int) strlen(word), k, 9, &x0, &x1)) {
                return 0;
            }
            x0 = x0 < 4 ? 0 : x0 - 4;
            x1 = x1 + 4 >= d->width ? d->width - 1 : x1 + 4;
            if (x1 - x0 + 1 > GLOW_W) {
                return 0;
            }
            for (y = 0; y < GLOW_H; y++) {
                for (x = x0; x <= x1; x++) {
                    K.glow[c][y][x - x0] = (u8) texel(d, x, y);
                }
            }
            K.glow_w[c] = (u8) (x1 - x0 + 1);
        }
    }
    made_letter('P');
    made_letter('Y');
    made_letter('W');
    made_letter('G');
    made_letter('Z');
    return 1;
}

/* A side word on a picture `w` by 16, at twice that, its letters 15.2 apart as in CHANNEL; a longer one's closer and
 * narrower. Made the first time it is asked for, and kept. */
const HSD_ImageDesc* mk_side(const char* word, int w)
{
    const int n = (int) strlen(word), wide = w * 2;
    const f32 step = (w - 3.0f) / n < 15.2f ? (w - 3.0f) / n : 15.2f, narrow = step < 12.5f ? step / 12.5f : 1.0f;
    HSD_ImageDesc* to;
    int i, x, y;
    for (i = 0; i < K.sides; i++) {
        if (K.side_word[i] == word) {
            return &K.side_desc[i];
        }
    }
    if (K.sides >= SIDES || w > SIDE_W) {
        return &K.side_desc[0];
    }
    K.side_word[K.sides] = word;
    to = &K.side_desc[K.sides];
    memset(K.side[K.sides], 0, sizeof K.side[0]);
    for (i = 0; i < n; i++) {
        const int c = word[i];
        const f32 lw = K.glow_w[c] * narrow, left = w * 0.5f - (n - 1) * step * 0.5f + i * step - lw * 0.5f;
        if (c == ' ') {
            continue;
        }
        for (x = (int) (left * 2.0f) < 0 ? 0 : (int) (left * 2.0f); x < wide && x < (left + lw) * 2.0f; x++) {
            for (y = 0; y < SIDE_H; y++) {
                const int v = (int) (glow(c, ((x + 0.5f) * 0.5f - left) / narrow, (y + 0.5f) * 0.5f) + 0.5f);
                const u8 b = K.side[K.sides][((y / 8) * (wide / 8) + x / 8) * 32 + (y % 8) * 4 + (x % 8) / 2];
                if (v > (x % 2 == 0 ? b >> 4 : b & 15)) {
                    put(K.side[K.sides], wide, x, y, v);
                }
            }
        }
    }
    DISC_SET(to->image_ptr, K.side[K.sides]);
    to->width = (u16) wide;
    to->height = SIDE_H;
    to->format = GX_TF_I4;
    K.sides++;
    return to;
}

/* The text font's letters by their ASCII, as shim/mu_contest_kit.c finds them. */
static void font(void)
{
    static const struct { char c; u8 trail; } sign[] = {
        { ':', 0x46 }, { '.', 0x44 }, { '/', 0x5E }, { '%', 0x93 }, { '-', 0x7C }, { ',', 0x43 }, { '\'', 0x66 }, { '&', 0x95 },
        { '+', 0x7B }, { '!', 0x49 }, { '?', 0x48 }, { '(', 0x69 }, { ')', 0x6A }, { '#', 0x94 }, { '_', 0x51 },
        { '=', 0x81 },
    };
    int i, k, c;
    memset(K.glyph, 0xFF, sizeof K.glyph);
    for (c = '!'; c <= 'z'; c++) {
        u8 lead = 0x82, trail = (u8) (c + (c >= 'a' ? 0x20 : 0x1F));
        for (i = 0; i < (int) ARRAY_SIZE(sign) && sign[i].c != c; i++) {
        }
        if (i < (int) ARRAY_SIZE(sign)) {
            lead = 0x81;
            trail = sign[i].trail;
        } else if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || c >= 'a')) {
            continue;
        }
        for (k = 0; k < 288; k++) {
            if (lbl_8040C8C0[k].lead == lead && lbl_8040C8C0[k].trail == trail) {
                const int code = HSD_SisLib_8040C680[k].hi << 8 | HSD_SisLib_8040C680[k].lo;
                if (code >= 0x2000 && code < 0x2000 + 287) {
                    K.glyph[c] = (u16) (code - 0x2000);
                }
                break;
            }
        }
    }
}

/* ---- flat drawing: pictures and shapes in one colour or a colour a corner ---- */

void mk_models(void)   /* back to the game's own */
{
    if (K.flat != MK_MODELS) {
        K.flat = MK_MODELS;
        HSD_StateInvalidate(-1);
    }
}

void mk_shifted(Mtx m, f32 dx, f32 dy)
{
    int i;
    HSD_CObjGetViewingMtx(HSD_CObjGetCurrent(), m);
    for (i = 0; i < 3; i++) {
        m[i][3] += m[i][0] * dx + m[i][1] * dy;
    }
}

void mk_flat(int how, f32 dy)
{
    Mtx m;
    if (K.flat != how) {
        mk_models();
        K.flat = how;
        HSD_StateSetZMode(GX_FALSE, GX_NEVER, GX_FALSE);
        GXClearVtxDesc();
        GXSetCullMode(GX_CULL_NONE);
        GXSetNumTevStages(1);
        GXSetNumIndStages(0);
        GXSetTevDirect(GX_TEVSTAGE0);
        GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
        GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
        if (how != MK_SHAPES) {
            GXSetTexCoordGen2(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY, GX_DISABLE, GX_PTIDENTITY);
            HSD_StateSetNumChans(0);
            GXSetNumTexGens(1);
            GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_TEX_ST, GX_F32, 0);
            GXSetVtxDesc(GX_VA_TEX0, GX_DIRECT);
            GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
            GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, how == MK_LETTERS ? GX_CC_ZERO : GX_CC_C0,
                            how == MK_LETTERS ? GX_CC_ZERO : GX_CC_TEXC, how == MK_LETTERS ? GX_CC_C0 : GX_CC_ZERO);
            GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_TEXA, GX_CA_A0, GX_CA_ZERO);
        } else {
            HSD_StateSetNumChans(1);
            GXSetChanCtrl(GX_COLOR0A0, GX_DISABLE, GX_SRC_REG, GX_SRC_VTX, 0, GX_DF_NONE, GX_AF_NONE);
            GXSetNumTexGens(0);
            GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
            GXSetVtxDesc(GX_VA_CLR0, GX_DIRECT);
            GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR0A0);
            GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_RASC);
            GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_RASA);
        }
        GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
        GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
        GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
        GXSetAlphaCompare(GX_GREATER, 0, GX_AOP_OR, GX_GREATER, 0);
        GXSetColorUpdate(GX_ENABLE);
        GXSetAlphaUpdate(GX_DISABLE);
        K.dy = dy + 1.0f;
    }
    if (K.dy != dy) {
        K.dy = dy;
        mk_shifted(m, 0.0f, dy);
        GXSetCurrentMtx(0);
        GXLoadPosMtxImm(m, 0);
    }
}

void mk_color(int r, int g, int b) { mk_color4(r, g, b, 255); }

void mk_color4(int r, int g, int b, int a)
{
    GXColor c;
    c.r = (u8) r;
    c.g = (u8) g;
    c.b = (u8) b;
    c.a = (u8) a;
    GXSetTevColor(GX_TEVREG0, c);
}

void mk_texture(const void* px, int w, int h, int format)
{
    GXTexObj t;
    GXInitTexObj(&t, (void*) px, (u16) w, (u16) h, (GXTexFmt) format, GX_CLAMP, GX_CLAMP, GX_FALSE);
    GXLoadTexObj(&t, GX_TEXMAP0);
}

void mk_image(const HSD_ImageDesc* d) { mk_texture(DP(d->image_ptr), d->width, d->height, d->format); }

/* y0 is the top. */
void mk_quad(f32 x0, f32 y0, f32 x1, f32 y1, f32 z, f32 u0, f32 v0, f32 u1, f32 v1)
{
    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    GXPosition3f32(x0, y0, z);
    GXTexCoord2f32(u0, v0);
    GXPosition3f32(x1, y0, z);
    GXTexCoord2f32(u1, v0);
    GXPosition3f32(x1, y1, z);
    GXTexCoord2f32(u1, v1);
    GXPosition3f32(x0, y1, z);
    GXTexCoord2f32(u0, v1);
    GXEnd();
}

f32 mk_block_width(const char* s)
{
    f32 wide = 4.0f - 2.6f;
    for (; *s != 0; s++) {
        wide += 2.6f + (*s == ' ' ? 7.0f : K.wide[*s & 127] * 0.5f);
    }
    return wide;
}

f32 mk_line_width(const char* s)
{
    f32 wide = 0.0f;
    for (; *s != 0; s++) {
        const u16 g = K.glyph[*s & 127];
        wide += g == 0xFFFF ? 16.0f : 34 - HSD_SisLib_8040CB00[g].left - HSD_SisLib_8040CB00[g].right;
    }
    return wide;
}

/* A word in the screen's block letters `h` high, its middle at y, from x or (right) ending there; narrowed to `max`. */
void mk_block_word(const char* s, f32 x, f32 y, f32 z, f32 h, f32 max, int right)
{
    const f32 gap = 2.6f, space = 7.0f;   /* on a letter 16 high; 2 more at both ends */
    f32 wide = 4.0f - gap, k = h / 16.0f, sx;
    const char* p;
    for (p = s; *p != 0; p++) {
        wide += gap + (*p == ' ' ? space : K.wide[*p & 127] * 0.5f);
    }
    sx = wide * k > max ? max / wide : k;
    x += (right ? -wide : 0.0f) * sx + 2.0f * sx;
    mk_texture(K.atlas, ATLAS_W, ATLAS_H, GX_TF_I4);
    for (p = s; *p != 0; p++) {
        const int c = *p & 127;
        const f32 w = K.wide[c] * 0.5f;
        const f32 u = (f32) (K.cell[c] % 8 * CELL_W + EDGE), v = (f32) (K.cell[c] / 8 * CELL_H + EDGE);
        if (*p == ' ') {
            x += (space + gap) * sx;
            continue;
        }
        mk_quad(x - sx, y + 9.0f * k, x + (w + 1.0f) * sx, y - 9.0f * k, z, (u - 2.0f) / ATLAS_W, (v - 2.0f) / ATLAS_H,
             (u + K.wide[c] + 2.0f) / ATLAS_W, (v + 34.0f) / ATLAS_H);
        x += (w + gap) * sx;
    }
}

/* A line in the game's text font, centred on x, narrowed to `max`. */
void mk_line(const char* s, f32 x, f32 y, f32 z, f32 max) { mk_text(s, x, y, z, max, 1.0f, 1); }

/* The same at a size; how: 0 from x on, 1 centred on it. */
void mk_text(const char* s, f32 x, f32 y, f32 z, f32 max, f32 size, int how)
{
    const f32 unit = 0.0521f * size, wide = mk_line_width(s);
    f32 sx = unit;
    const char* p;
    if (wide * sx > max) {
        sx = max / wide;
    }
    x -= how == 1 ? wide * sx * 0.5f : 0.0f;
    for (p = s; *p != 0; p++) {
        const u16 g = K.glyph[*p & 127];
        f32 at;
        if (g == 0xFFFF) {
            x += 16.0f * sx;
            continue;
        }
        at = x - sx * (HSD_SisLib_8040CB00[g].left - 1);
        mk_texture(HSD_SisLib_FontAtlas[g].data, 32, 32, GX_TF_I4);
        mk_quad(at, y + 16.0f * unit, at + 32.0f * sx, y - 16.0f * unit, z, 0.0f, 0.0f, 1.0f, 1.0f);
        x += sx * (34 - HSD_SisLib_8040CB00[g].left - HSD_SisLib_8040CB00[g].right);
    }
}

/* The game's model from joint j down, as it stands, moved. */
void mk_show(HSD_JObj* j, f32 dx, f32 dy)
{
    Mtx m;
    mk_models();
    mk_shifted(m, dx, dy);
    HSD_JObjDispAll(j, m, EVERY_PASS, 0);
    HSD_CObjEndCurrent();   /* see-through parts wait in a list: out now, in this order */
}

HSD_JObj* mk_load(const char* const names[4])
{
    StaticModelSyms m;
    HSD_JObj* j;
    memset(&m, 0, sizeof m);
    lbArchive_LoadSections(mn_804D6BB8, (void**) &m.joint, names[0], &m.animjoint, names[1], &m.matanim_joint, names[2],
                           &m.shapeanim_joint, names[3], NULL);
    if (m.joint == NULL || (j = HSD_JObjLoadJoint(m.joint)) == NULL) {
        return NULL;
    }
    HSD_JObjAddAnimAll(j, m.animjoint, m.matanim_joint, m.shapeanim_joint);
    return j;
}

void mk_pose(HSD_JObj* j, f32 frame)
{
    HSD_JObjReqAnimAll(j, frame);
    HSD_JObjAnimAll(j);
}

void mk_start(void) { K.flat = MK_MODELS; }

/* Everything above, from the disc's models: once, they don't change. */
int mk_letters(void)
{
    static const char* const sound[4] = MK_MODEL("MenMainConSo_Top");
    static const char* const frame[4] = MK_MODEL("MenMainPanel_Top");
    static const char* const tests[4] = MK_MODEL("MenMainConTs_Top");
    HSD_JObj *so, *test, *panel;
    int ok;
    if (K.ready != 0) {
        return K.ready > 0;
    }
    so = mk_load(sound);
    test = mk_load(tests);
    panel = mk_load(frame);
    ok = so != NULL && test != NULL && panel != NULL && cut_word(mk_image_of(so, 8, 3), "STEREO", 6) &&
         cut_word(mk_image_of(so, 8, 2), "MONO", 6) && cut_word(mk_image_of(test, 9, 0), "MUSIC", 6) &&
         cut_word(mk_image_of(test, 1, 8), "A", 6) && cut_word(mk_image_of(test, 1, 6), "B", 6) &&
         cut_word(mk_image_of(test, 1, 2), "PLAY", 7) && cut_word(mk_image_of(test, 1, 1), "FADEOUT", 7) && own_letters() &&
         glow_letters(panel);
    if (so != NULL) {
        HSD_JObjRemoveAll(so);
    }
    if (test != NULL) {
        HSD_JObjRemoveAll(test);
    }
    if (panel != NULL) {
        HSD_JObjRemoveAll(panel);
    }
    if (ok) {
        font();
    } else {
        OSReport("menu kit: this disc's letters aren't the ones expected\n");
    }
    K.ready = ok ? 1 : -1;
    return ok;
}

/* A word filling x0 to x1, its letters h high, their middle at y. */
void mk_block_wide(const char* s, f32 x0, f32 x1, f32 y, f32 z, f32 h)
{
    const f32 k = h / 16.0f, sx = (x1 - x0) / mk_block_width(s);
    f32 x = x0 + 2.0f * sx;
    mk_texture(K.atlas, ATLAS_W, ATLAS_H, GX_TF_I4);
    for (; *s != 0; s++) {
        const int c = *s & 127;
        const f32 w = K.wide[c] * 0.5f, u = (f32) (K.cell[c] % 8 * CELL_W + EDGE), v = (f32) (K.cell[c] / 8 * CELL_H + EDGE);
        if (*s == ' ') {
            x += 9.6f * sx;
            continue;
        }
        mk_quad(x - sx, y + 9.0f * k, x + (w + 1.0f) * sx, y - 9.0f * k, z, (u - 2.0f) / ATLAS_W, (v - 2.0f) / ATLAS_H,
                (u + K.wide[c] + 2.0f) / ATLAS_W, (v + 34.0f) / ATLAS_H);
        x += (w + 2.6f) * sx;
    }
}

/* A word in black, or rubbed out, on a picture (I4) w wide: its middle at cx, cy, no wider than max, on lines h high. */
void mk_block_into(unsigned char* px, int w, const char* s, int cx, int cy, int max, int h)
{
    const f32 wide = mk_block_width(s), sy = h / 20.0f, sx = wide * sy > max ? max / wide : sy;
    f32 at = cx - wide * sx * 0.5f + 2.0f * sx;
    HSD_ImageDesc atlas;
    int x, y;
    memset(&atlas, 0, sizeof atlas);
    DISC_SET(atlas.image_ptr, K.atlas);
    atlas.width = ATLAS_W;
    atlas.height = ATLAS_H;
    for (; *s != 0; s++) {
        const int c = *s & 127, u = K.cell[c] % 8 * CELL_W + EDGE, v = K.cell[c] / 8 * CELL_H + EDGE;
        const f32 lw = K.wide[c] * 0.5f * sx, top = cy - 8.0f * sy;
        if (*s == ' ') {
            at += 9.6f * sx;
            continue;
        }
        for (y = (int) top; y <= (int) (top + 16.0f * sy); y++) {
            for (x = (int) at; x <= (int) (at + lw); x++) {
                f32 on = 0.0f;
                int k, was;
                u8 b;
                for (k = 0; k < 16; k++) {
                    const f32 tx = (x + (k % 4 + 0.5f) / 4.0f - at) / sx * 2.0f, ty = (y + (k / 4 + 0.5f) / 4.0f - top) / sy * 2.0f;
                    if (tx >= 0.0f && tx < K.wide[c] && ty >= 0.0f && ty < 32.0f) {
                        on += texel(&atlas, u + (int) tx, v + (int) ty) / 240.0f;
                    }
                }
                b = px[((y / 8) * (w / 8) + x / 8) * 32 + (y % 8) * 4 + (x % 8) / 2];
                was = x % 2 == 0 ? b >> 4 : b & 15;
                put(px, w, x, y, (int) (was * (1.0f - on) + 0.5f));
            }
        }
        at += lw + 2.6f * sx;
    }
}

/* How solid a word's letters are at u, v: v down a line 16 high, u from its margin on (mk_block_width's units). 0 to 1. */
f32 mk_block_at(const char* s, f32 u, f32 v)
{
    HSD_ImageDesc atlas;
    f32 x = 2.0f;
    if (v < 0.0f || v >= 16.0f) {
        return 0.0f;
    }
    memset(&atlas, 0, sizeof atlas);
    DISC_SET(atlas.image_ptr, K.atlas);
    atlas.width = ATLAS_W;
    atlas.height = ATLAS_H;
    for (; *s != 0 && x <= u; s++) {
        const int c = *s & 127;
        const f32 w = *s == ' ' ? 7.0f : K.wide[c] * 0.5f;
        if (*s != ' ' && u < x + w) {
            return texel(&atlas, K.cell[c] % 8 * CELL_W + EDGE + (int) ((u - x) * 2.0f), K.cell[c] / 8 * CELL_H + EDGE + (int) (v * 2.0f)) / 15.0f;
        }
        x += w + 2.6f;
    }
    return 0.0f;
}
