/* Hazard Mode between two points: the eight cards, the hand that points at them, the grid round a piece as it is placed,
 * and what is written (mu_hazard.c has the rules). The look is the mockup's (tools/melee_mockup/examples/hazard-mode).
 *
 * - A card is one of the character select's icons: its stripes, its rim (what all the icons share) and the game's font. The
 *   hand is the select's too, the digits the match timer's, a card's back the wire frames' own board with their emblem.
 *   They are taken from the disc when the first match of the mode starts, and only the pictures are kept.
 * - Everything flat is drawn on a page of 640x480 seen by a camera of its own; a piece on a card has a camera in the card.
 *   The grid and the piece that is being placed are drawn in the stage's picture, by the match's camera.
 * - Drawing changes nothing the match reads. What glides (the fingertip, the piece on its way) moves once a frame.
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include <math.h>
#include <string.h>
#include <dolphin/gx.h>
#include <dolphin/mtx.h>
#include <dolphin/os.h>
#include <melee/cm/camera.h>
#include <melee/if/ifall.h>
#include <melee/lb/lbarchive.h>
#include <melee/lb/lbfile.h>
#include <melee/lb/lbspdisplay.h>
#include <melee/sc/types.h>
#include <mu_native.h>
#include <mu_work.h>
#include <sysdolphin/baselib/archive.h>
#include <sysdolphin/baselib/cobj.h>
#include <sysdolphin/baselib/dobj.h>
#include <sysdolphin/baselib/fog.h>
#include <sysdolphin/baselib/gobj.h>
#include <sysdolphin/baselib/gobjgxlink.h>
#include <sysdolphin/baselib/gobjobject.h>
#include <sysdolphin/baselib/gobjplink.h>
#include <sysdolphin/baselib/jobj.h>
#include <sysdolphin/baselib/lobj.h>
#include <sysdolphin/baselib/mobj.h>
#include <sysdolphin/baselib/sislib_font.h>
#include <sysdolphin/baselib/state.h>
#include <sysdolphin/baselib/tev.h>
#include <sysdolphin/baselib/tobj.h>
#include "mu_hazard.h"

extern float ceilf(float);
int sprintf(char*, const char*, ...);

#define PX 0.0979151F   /* a pixel of the page, where it stands */
#define EYE 106.0F
#define PI 3.14159265F
enum { ICON_W = 64, ICON_H = 56, ICONS = 25, HAND_W = 72, HAND_H = 96, LABEL_W = 32, LABEL_H = 24, PORTS = 4 };

static struct {
    _Alignas(32) u8 stripes[ICON_W * ICON_H / 2];
    _Alignas(32) u8 rim[ICON_W * ICON_H * 4];
    _Alignas(32) u8 hand[HAND_W * HAND_H * 2];
    _Alignas(32) u8 label[PORTS][LABEL_W * LABEL_H];
    u8 icon[ICONS][ICON_H][ICON_W][4];   /* while the rim is made */
    int there;
}* c_at;
#define C (*c_at)
MU_WORK(hazard_cards, c_at)

static HSD_CObj *page, *lens;                 /* the page's camera; a card's own */
static const HSD_ImageDesc* digit[2][10];     /* the match timer's: large, small */
static u16 glyph[128];
static f32 aspect;

static const f32 port[HZ_PLAYERS][3] = { { 0.93F, 0.24F, 0.24F }, { 0.3F, 0.4F, 1.0F }, { 1.0F, 0.72F, 0.1F }, { 0.15F, 0.72F, 0.3F },
                                         { 0.75F, 0.35F, 0.9F }, { 0.2F, 0.8F, 0.85F } };
/* By how many place at once: a card's width, from one to the next, how many in a row, where the first row is; the middles;
 * how wide what is written under them is. */
static const struct Lay { f32 w, gap, y, mid[4], bar; u8 cols; } lays[HZ_PICKERS + 1] = {
    { 0 },
    { 68.0F, 75.0F, 353.0F, { 320.0F }, 524.0F, 8 },
    { 58.0F, 63.0F, 309.0F, { 172.0F, 468.0F }, 286.0F, 4 },
    { 45.0F, 48.5F, 338.0F, { 118.0F, 320.0F, 522.0F }, 176.0F, 4 },
    { 34.0F, 37.0F, 356.0F, { 82.0F, 241.0F, 399.0F, 558.0F }, 148.0F, 4 },
};
#define LAY (&lays[hz_pickers])

static f32 ease(f32 v)
{
    v = v < 0.0F ? 0.0F : v > 1.0F ? 1.0F : v;
    return v * v * (3.0F - 2.0F * v);
}

static f32 out(f32 v)
{
    v = v < 0.0F ? 0.0F : v > 1.0F ? 1.0F : v;
    return 1.0F - (1.0F - v) * (1.0F - v) * (1.0F - v);
}

/* ---- from the disc ---- */

static const HSD_Joint* nth(const HSD_Joint* j, int* n)
{
    for (; j != NULL; j = DP(j->next)) {
        const HSD_Joint* in;
        if ((*n)-- == 0) {
            return j;
        }
        if ((in = nth(DP(j->child), n)) != NULL) {
            return in;
        }
    }
    return NULL;
}

static const HSD_MatAnimJoint* nth_mat(const HSD_Joint* j, const HSD_MatAnimJoint* m, int* n)   /* what goes with it */
{
    for (; j != NULL && m != NULL; j = DP(j->next), m = DP(m->next)) {
        const HSD_MatAnimJoint* in;
        if ((*n)-- == 0) {
            return m;
        }
        if ((in = nth_mat(DP(j->child), DP(m->child), n)) != NULL || *n < 0) {
            return in;
        }
    }
    return NULL;
}

static const HSD_TObjDesc* texture_of(const HSD_Joint* j, int mesh)
{
    const HSD_DObjDesc* d = j == NULL || j->flags & (JOBJ_SPLINE | JOBJ_PTCL) ? NULL : DP(j->u.dobjdesc);
    for (; d != NULL && mesh > 0; mesh--) {
        d = DP(d->next);
    }
    return d == NULL || DISC_NULL(d->mobjdesc) ? NULL : DP(DP(d->mobjdesc)->texdesc);
}

static int is(const HSD_ImageDesc* p, int w, int h, int format)
{
    return p != NULL && p->width == w && p->height == h && (int) p->format == format;
}

static const HSD_TexAnim* pictures_of(const HSD_Joint* root, const HSD_MatAnimJoint* mats, int n)
{
    const HSD_MatAnimJoint* m = nth_mat(root, mats, &n);
    return m == NULL || DISC_NULL(m->matanim) ? NULL : DP(DP(m->matanim)->texanim);
}

static void icon_read(const HSD_TObjDesc* t, u8 (*to)[ICON_W][4])   /* a CI8 picture's pixels */
{
    const u8* p = DP(DP(t->imagedesc)->image_ptr);
    const HSD_TlutDesc* l = DP(t->tlutdesc);
    const u8* lut = DP(l->lut);
    int x, y;
    for (y = 0; y < ICON_H; y++) {
        for (x = 0; x < ICON_W; x++) {
            const u8* e = lut + 2 * p[(y / 4 * (ICON_W / 8) + x / 8) * 32 + y % 4 * 8 + x % 8];
            const int v = e[0] << 8 | e[1];
            u8* o = to[y][x];
            if (l->fmt == GX_TL_IA8) {
                o[0] = o[1] = o[2] = (u8) v;
                o[3] = (u8) (v >> 8);
            } else if (l->fmt == GX_TL_RGB565) {
                o[0] = (u8) ((v >> 11) * 255 / 31);
                o[1] = (u8) ((v >> 5 & 63) * 255 / 63);
                o[2] = (u8) ((v & 31) * 255 / 31);
                o[3] = 255;
            } else if (v & 0x8000) {
                o[0] = (u8) ((v >> 10 & 31) * 255 / 31);
                o[1] = (u8) ((v >> 5 & 31) * 255 / 31);
                o[2] = (u8) ((v & 31) * 255 / 31);
                o[3] = 255;
            } else {
                o[0] = (u8) ((v >> 8 & 15) * 17);
                o[1] = (u8) ((v >> 4 & 15) * 17);
                o[2] = (u8) ((v & 15) * 17);
                o[3] = (u8) ((v >> 12 & 7) * 255 / 7);
            }
        }
    }
}

/* An icon with nobody on it: what they all share, its name's strip empty, its middle seen through. */
static void rim_make(int icons)
{
    int x, y, c, i, k;
    for (y = 0; y < ICON_H; y++) {
        for (x = 0; x < ICON_W; x++) {
            for (c = 0; c < 4; c++) {
                u8 v[ICONS];
                for (i = 0; i < icons; i++) {
                    const u8 a = C.icon[i][y][x][c];
                    for (k = i; k > 0 && v[k - 1] > a; k--) {
                        v[k] = v[k - 1];
                    }
                    v[k] = a;
                }
                C.icon[0][y][x][c] = v[icons / 2];   /* read by no other pixel after this */
            }
        }
    }
    for (y = 41; y < 54; y++) {   /* the strip: its row's twelve darkest */
        int sum[4] = { 0 };
        u8 used[ICON_W] = { 0 };
        for (k = 0; k < 12; k++) {
            int best = -1;
            for (x = 3; x < 61; x++) {
                const u8* p = C.icon[0][y][x];
                if (!used[x] && (best < 0 || p[0] + p[1] + p[2] <
                                                 C.icon[0][y][best][0] + C.icon[0][y][best][1] + C.icon[0][y][best][2]))
                {
                    best = x;
                }
            }
            used[best] = 1;
            for (c = 0; c < 4; c++) {
                sum[c] += C.icon[0][y][best][c];
            }
        }
        for (x = 3; x < 61; x++) {
            for (c = 0; c < 4; c++) {
                C.icon[0][y][x][c] = (u8) (sum[c] / 12);
            }
        }
    }
    for (y = 0; y < ICON_H; y++) {
        for (x = 0; x < ICON_W; x++) {
            u8* to = C.rim + (y / 4 * (ICON_W / 4) + x / 4) * 64 + (y % 4 * 4 + x % 4) * 2;
            const u8* p = C.icon[0][y][x];
            to[0] = y >= 2 && y < 41 && x >= 2 && x < 62 ? 0 : p[3];
            to[1] = p[0];
            to[32] = p[1];
            to[33] = p[2];
        }
    }
}

/* Once: the select's file is read into `room`, which is free again after. 0: something isn't as expected. */
int hz_cards_read(u8* room, u32 most)
{
    HSD_Archive file;
    const u8* table;
    const StaticModelDesc *menu, *hand;
    const HSD_TexAnim* t;
    const int entry = DVDConvertPathToEntrynum(lbFileGetFullName("MnSlChr"));
    const u32 size = entry == -1 ? 0 : (u32) lbFile_8001634C(entry);
    int i, icons = 0;
    if (size == 0 || size > most || !lbFile_ReadRange("MnSlChr", 0, room, size) || HSD_ArchiveParse(&file, room, size) == -1 ||
        (table = HSD_ArchiveGetPublicAddress(&file, "MnSelectChrDataTable")) == NULL)
    {
        OSReport("hazard: the character select's file could not be read (%d)\n", (int) size);
        return 0;
    }
    hand = (const StaticModelDesc*) (table + 0x20);
    menu = (const StaticModelDesc*) (table + 0x40);
    for (i = 0; i < 36 && icons < ICONS; i++) {
        int n = i;
        const HSD_Joint* j = nth(DP(menu->joint), &n);
        const HSD_TObjDesc *back = texture_of(j, 0), *front = texture_of(j, 1);
        if (front == NULL || back == NULL || texture_of(j, 2) != NULL || !is(DP(back->imagedesc), ICON_W, ICON_H, GX_TF_I4) ||
            !is(DP(front->imagedesc), ICON_W, ICON_H, GX_TF_C8) || DISC_NULL(front->tlutdesc))
        {
            continue;
        }
        if (icons == 0) {
            memcpy(C.stripes, DP(DP(back->imagedesc)->image_ptr), sizeof C.stripes);
        }
        icon_read(front, C.icon[icons++]);
    }
    t = pictures_of(DP(hand->joint), DP(hand->matanim_joint), 2);
    if (icons < 3 || t == NULL || t->n_imagetbl < 1 || !is(DP(DP(t->imagetbl)[0]), HAND_W, HAND_H, GX_TF_IA8)) {
        OSReport("hazard: the character select isn't as it should be (%d icons)\n", icons);
        return 0;
    }
    rim_make(icons);
    memcpy(C.hand, DP(DP(DP(t->imagetbl)[0])->image_ptr), sizeof C.hand);
    t = pictures_of(DP(hand->joint), DP(hand->matanim_joint), 3);
    for (i = 0; t != NULL && i < PORTS && i < t->n_imagetbl; i++) {
        const HSD_ImageDesc* p = DP(DP(t->imagetbl)[i]);
        if (is(p, LABEL_W, LABEL_H, GX_TF_IA4)) {
            memcpy(C.label[i], DP(p->image_ptr), sizeof C.label[i]);
        }
    }
    C.there = 1;
    return 1;
}

static void glyphs(void)   /* full width, as the game's text has its letters */
{
    static const struct { char c; u8 lead, trail; } sign[] = {
        { ':', 0x81, 0x46 }, { '.', 0x81, 0x44 }, { '-', 0x81, 0x7C }, { ',', 0x81, 0x43 }, { '\'', 0x81, 0x66 },
    };
    int i, k, c;
    memset(glyph, 0xFF, sizeof glyph);
    for (c = '\''; c <= 'z'; c++) {
        u8 lead = 0x82, trail = (u8) (c + (c >= 'a' ? 0x20 : 0x1F));
        for (i = 0; i < 5 && sign[i].c != c; i++) {
        }
        if (i < 5) {
            lead = sign[i].lead;
            trail = sign[i].trail;
        } else if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || c >= 'a')) {
            continue;
        }
        for (k = 0; k < 288; k++) {
            if (lbl_8040C8C0[k].lead == lead && lbl_8040C8C0[k].trail == trail) {
                const int code = HSD_SisLib_8040C680[k].hi << 8 | HSD_SisLib_8040C680[k].lo;
                if (code >= 0x2000 && code < 0x2000 + 287) {
                    glyph[c] = (u16) (code - 0x2000);
                }
                break;
            }
        }
    }
}

static void digits(void)   /* when they are first wanted: IfAll comes after the fighters */
{
    DISC_PTR(DynamicModelDesc)* models = NULL;
    const DynamicModelDesc* m;
    int k, i;
    if (*ifAll_GetArchive() == NULL) {
        return;
    }
    lbArchive_LoadSections(*ifAll_GetArchive(), (void*) &models, "ScInfTim_scene_models", NULL);
    if (models == NULL || (m = DP(models[0])) == NULL || DISC_NULL(m->matanims)) {
        return;
    }
    for (k = 0; k < 2; k++) {
        const HSD_TexAnim* t = pictures_of(DP(m->joint), DP(DP(m->matanims)[0]), k ? 7 : 9);
        for (i = 0; t != NULL && i < 10 && i < t->n_imagetbl; i++) {
            digit[k][i] = DP(DP(t->imagetbl)[i]);
        }
    }
}

/* ---- flat drawing ---- */

static struct { int on; f32 x, y, w, h, c, s; } card;   /* what is drawn lies on a card, turned round its upright middle */

static u8 byte(f32 v) { return v <= 0.0F ? 0 : v >= 1.0F ? 255 : (u8) (v * 255.0F + 0.5F); }

static void flat(void)
{
    Mtx m;
    HSD_FogSet(NULL);
    HSD_CObjGetViewingMtx(HSD_CObjGetCurrent(), m);
    GXLoadPosMtxImm(m, GX_PNMTX0);
    GXSetCurrentMtx(GX_PNMTX0);
    GXSetTexCoordGen2(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY, GX_DISABLE, GX_PTIDENTITY);
    HSD_StateSetNumChans(0);
    GXClearVtxDesc();
    GXSetCullMode(GX_CULL_NONE);
    GXSetZMode(GX_FALSE, GX_ALWAYS, GX_FALSE);
    GXSetNumTexGens(1);
    GXSetNumTevStages(1);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_TEX_ST, GX_F32, 0);
    GXSetVtxDesc(GX_VA_TEX0, GX_DIRECT);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
    GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
    GXSetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
    GXSetColorUpdate(GX_ENABLE);
    GXSetAlphaUpdate(GX_DISABLE);
    GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
    GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
}

/* How a picture meets the colour: not at all; its alpha only; both; its brightness goes from `dark` to the colour. */
enum { L_PLAIN, L_SHAPE, L_BOTH, L_BETWEEN };
static void look(int how, const f32* c, f32 a, const f32* dark)
{
    GXColor k = { byte(c[0]), byte(c[1]), byte(c[2]), byte(a) };
    GXSetTevColor(GX_TEVREG0, k);
    if (how == L_BETWEEN) {
        GXColor d = { byte(dark[0]), byte(dark[1]), byte(dark[2]), 0 };
        GXSetTevColor(GX_TEVREG1, d);
        GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_C1, GX_CC_C0, GX_CC_TEXC, GX_CC_ZERO);
    } else if (how == L_BOTH) {
        GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_C0, GX_CC_TEXC, GX_CC_ZERO);
    } else {
        GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_C0);
    }
    if (how == L_PLAIN) {
        GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_A0);
    } else {
        GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_TEXA, GX_CA_A0, GX_CA_ZERO);
    }
}

static void picture(const void* pixels, int w, int h, int format)
{
    GXTexObj t;
    GXInitTexObj(&t, (void*) pixels, (u16) w, (u16) h, (GXTexFmt) format, GX_CLAMP, GX_CLAMP, GX_FALSE);
    GXLoadTexObj(&t, GX_TEXMAP0);
}

static void corner(f32 x, f32 y, f32 u, f32 v)
{
    if (card.on) {
        const f32 a = (x / 640.0F - 0.5F) * card.w, b = (y / 480.0F - 0.5F) * card.h;
        GXPosition3f32((card.x + a * card.c - 320.0F) * PX, (240.0F - card.y - b) * PX, -a * card.s * PX);
    } else {
        GXPosition3f32((x - 320.0F) * PX, (240.0F - y) * PX, 0.0F);
    }
    GXTexCoord2f32(u, v);
}

static void sheet(f32 x0, f32 y0, f32 x1, f32 y1, f32 u0, f32 v0, f32 u1, f32 v1)
{
    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    corner(x0, y0, u0, v0);
    corner(x1, y0, u1, v0);
    corner(x1, y1, u1, v1);
    corner(x0, y1, u0, v1);
    GXEnd();
}

static void rect(f32 x0, f32 y0, f32 x1, f32 y1, const f32* c, f32 a)
{
    look(L_PLAIN, c, a, NULL);
    sheet(x0, y0, x1, y1, 0.0F, 0.0F, 1.0F, 1.0F);
}

static f32 wide_of(const char* p, f32 sx)
{
    f32 wide = 0.0F;
    for (; *p != 0; p++) {
        const u16 g = glyph[*p & 127];
        wide += g == 0xFFFF ? 16.0F : (f32) (34 - HSD_SisLib_8040CB00[g].left - HSD_SisLib_8040CB00[g].right);
    }
    return wide * sx;
}

/* Its capitals in the middle of y; w: made narrower to fit; align 0 left, 1 middle, 2 right. */
static void text(const char* p, f32 x, f32 y, f32 w, int align, f32 sx, f32 sy, const f32* c, f32 a)
{
    f32 wide = wide_of(p, sx);
    if (a <= 0.002F) {
        return;
    }
    if (w > 0.0F && wide > w) {
        sx *= w / wide;
        wide = w;
    }
    x += (w - wide) * 0.5F * (f32) align;
    y += 0.9F * sy;
    look(L_SHAPE, c, a, NULL);
    for (; *p != 0; p++) {
        const u16 g = glyph[*p & 127];
        f32 at;
        if (g == 0xFFFF) {
            x += sx * 16.0F;
            continue;
        }
        at = x - sx * (f32) (HSD_SisLib_8040CB00[g].left - 1);
        picture(HSD_SisLib_FontAtlas[g].data, 32, 32, GX_TF_I4);
        sheet(at, y - 16.0F * sy, at + 32.0F * sx, y + 16.0F * sy, 0.0F, 0.0F, 1.0F, 1.0F);
        x += sx * (f32) (34 - HSD_SisLib_8040CB00[g].left - HSD_SisLib_8040CB00[g].right);
    }
}

static const f32 white[3] = { 1.0F, 1.0F, 1.0F }, black[3] = { 0 }, gold[3] = { 1.0F, 0.8F, 0.3F }, grey[3] = { 0.75F, 0.78F, 0.85F },
                 dark[3] = { 0.02F, 0.02F, 0.06F }, red[3] = { 1.0F, 0.5F, 0.45F };

/* ---- a card ---- */

static void depth_clear(void)   /* of what the current camera draws in */
{
    static const f32 p[4][2] = { { -1.0F, 1.0F }, { 1.0F, 1.0F }, { 1.0F, -1.0F }, { -1.0F, -1.0F } };
    Mtx one;
    const f32 z = -0.98F * HSD_CObjGetFar(HSD_CObjGetCurrent());
    int i;
    hz_paint_begin(0);
    PSMTXIdentity(one);
    GXLoadPosMtxImm(one, GX_PNMTX0);
    GXSetZMode(GX_TRUE, GX_ALWAYS, GX_TRUE);
    GXSetColorUpdate(GX_DISABLE);
    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    for (i = 0; i < 4; i++) {
        GXPosition3f32(p[i][0] * -z, p[i][1] * -z, z);
        GXColor4u8(0, 0, 0, 0);
    }
    GXEnd();
    GXSetColorUpdate(GX_ENABLE);
    hz_paint_end();
}

/* The piece on it, seen by a camera of the card's own. The page's camera is set again after. */
static void card_piece(int kind, f32 frame, f32 alpha)
{
    const HzKind* k = &hz_kind[kind];
    const f32 high = k->h * 1.72F > k->w * 1.36F ? k->h * 1.72F : k->w * 1.36F, z = high * 0.5F / 0.17632698F;
    const f32 half = card.w * card.c * 0.5F * (4.0F / 3.0F) / aspect, mid = 320.0F + (card.x - 320.0F) * (4.0F / 3.0F) / aspect;
    Vec3 eye = { 0.0F, 0.0F, 0.0F }, at = { 0.0F, 0.0F, 0.0F };
    HSD_RectF32 view;
    if (half < 4.0F || card.y - card.h * 0.5F >= 478.0F) {
        return;
    }
    eye.y = at.y = -high * 0.135F;
    eye.z = z;
    HSD_CObjEndCurrent();
    HSD_CObjSetEyePosition(lens, &eye);
    HSD_CObjSetInterest(lens, &at);
    HSD_CObjSetNear(lens, z > 201.0F ? z - 200.0F : 1.0F);
    HSD_CObjSetFar(lens, z + 400.0F);
    HSD_CObjSetPerspective(lens, 20.0F, 64.0F / 70.0F);
    view.xmin = mid - half;
    view.xmax = mid + half;
    view.ymin = card.y - card.h * 0.5F;
    view.ymax = card.y + card.h * 0.5F;
    HSD_CObjSetViewportf(lens, &view);
    HSD_CObjSetScissorx4(lens, (u16) (view.xmin < 0.0F ? 0.0F : view.xmin), (u16) (view.xmax > 640.0F ? 640.0F : view.xmax),
                         (u16) view.ymin, (u16) (view.ymax > 480.0F ? 480.0F : view.ymax));
    if (HSD_CObjSetCurrent(lens)) {
        depth_clear();
        HSD_LObj_803668EC(hz_lights());
        HSD_LObjSetupInit(lens);
        hz_alpha = alpha;
        hz_model_draw(kind, 0.0F, 0.0F, 1, 0, 0, 1.0F, frame, NULL, NULL);
        hz_alpha = 1.0F;
        HSD_StateInvalidate(-1);
        HSD_CObjEndCurrent();
    }
    HSD_CObjSetCurrent(page);
    flat();
}

static void card_front(int kind, f32 frame, int flash, f32 a)
{
    static const f32 low[2][3] = { { 0.0F, 0.1F, 0.2F }, { 0.6F, 0.6F, 0.6F } }, high[2][3] = { { 0.52F, 0.6F, 0.72F }, { 1.0F, 1.0F, 1.0F } };
    int k;
    card.on = 1;
    rect(0.0F, 0.0F, 640.0F, 480.0F, black, a);
    picture(C.stripes, ICON_W, ICON_H, GX_TF_I4);
    look(L_BETWEEN, high[flash], a, low[flash]);
    sheet(0.0F, 0.0F, 640.0F, 480.0F, 0.0F, 0.0F, 1.0F, 1.0F);
    for (k = 1; k < 8; k++) {
        rect((f32) k * 80.0F - 1.5F, 0.0F, (f32) k * 80.0F + 1.5F, 345.0F, white, 0.2F * a);
        if (k < 6) {
            rect(0.0F, (f32) k * 60.0F - 1.2F, 640.0F, (f32) k * 60.0F + 1.2F, white, 0.2F * a);
        }
    }
    card_piece(kind, frame, a);
    picture(C.rim, ICON_W, ICON_H, GX_TF_RGBA8);
    look(L_BOTH, white, a, NULL);
    sheet(0.0F, 0.0F, 640.0F, 480.0F, 0.0F, 0.0F, 1.0F, 1.0F);
    text(hz_kind[kind].name, 40.0F, 407.0F, 560.0F, 1, 3.1F, 2.5F, white, a);
    card.on = 0;
}

static void card_back(void)
{
    static const f32 rim[3] = { 0.72F, 0.72F, 0.74F };
    card.on = 1;
    rect(0.0F, 0.0F, 640.0F, 480.0F, black, 1.0F);
    hz_board_load(1);
    look(L_BOTH, white, 1.0F, NULL);
    sheet(0.0F, 0.0F, 640.0F, 480.0F, 0.0F, 44.0F / 524.0F, 1.0F, 1.0F);
    rect(0.0F, 0.0F, 640.0F, 11.0F, rim, 1.0F);
    rect(0.0F, 469.0F, 640.0F, 480.0F, rim, 1.0F);
    rect(0.0F, 0.0F, 13.0F, 480.0F, rim, 1.0F);
    rect(627.0F, 0.0F, 640.0F, 480.0F, rim, 1.0F);
    card.on = 0;
}

static void card_at(int k, int i, f32* x, f32* y)
{
    const struct Lay* l = LAY;
    *x = l->mid[k] + ((f32) (i % l->cols) - (f32) (l->cols - 1) * 0.5F) * l->gap;
    *y = l->y + 35.0F * l->w / 64.0F + (f32) (i / l->cols) * (l->w * 70.0F / 64.0F + 4.0F);
}

static const f32* port_of(const HzPicker* p) { return port[p->slot % HZ_PLAYERS]; }

static void hand_draw(const HzPicker* p, int k)   /* one player's eight cards */
{
    const f32 s = (f32) p->s, leaves = p->state == HZS_TOOK ? ease((s - 14.0F) / 12.0F) : 0.0F;
    int i;
    if (p->state == HZS_PLACE || p->state == HZS_DONE) {
        return;
    }
    for (i = 0; i < HZ_CARDS; i++) {
        const int mine = i == p->at && p->state != HZS_DEAL;
        int kind = p->hand[i], back = 0, flash;
        f32 x, y, w = LAY->w, h = LAY->w * 70.0F / 64.0F, a = 0.0F, lift, alpha = 1.0F;
        card_at(k, i, &x, &y);
        if (p->state == HZS_DEAL && p->s < 100) {
            const f32 q = s - (f32) i * 3.0F;
            y += (1.0F - out(q / 12.0F)) * 190.0F;
            a = PI * (1.0F - ease((q - 16.0F) / 16.0F));
            if (a > PI * 0.5F) {
                back = 1;
                a -= PI;
            }
        } else if (p->state == HZS_DEAL) {   /* new cards: twice round */
            const f32 f = ease((s - 100.0F - (f32) i * 3.0F) / 26.0F) * 2.0F;
            if (f < 1.0F) {
                kind = p->last[i];
            }
            if (f <= 0.5F) {
                a = f * PI;
            } else if (f < 1.5F) {
                a = (f - 1.0F) * PI;
                back = 1;
            } else {
                a = (f - 2.0F) * PI;
            }
        }
        lift = !mine ? 0.0F : p->state == HZS_PICK ? out((f32) p->moved / 8.0F) : 1.0F;
        if (p->state == HZS_TOOK && !mine) {
            y += leaves * 200.0F;
        }
        if (y - h * 0.5F > 480.0F) {
            continue;
        }
        w *= 1.0F + 0.09F * lift;
        h *= 1.0F + 0.09F * lift;
        y -= 5.0F * lift;
        flash = p->state == HZS_TOOK && mine && ((p->s >= 1 && p->s <= 4) || (p->s >= 7 && p->s <= 10));
        if (p->state == HZS_TOOK && mine) {
            alpha = 1.0F - leaves;
            w *= 1.0F + leaves * 0.4F;
            h *= 1.0F + leaves * 0.4F;
            y -= leaves * 60.0F;
        }
        if (alpha <= 0.004F) {
            continue;
        }
        card.x = x;
        card.y = y;
        card.w = w;
        card.h = h;
        card.c = cosf(a);
        card.s = sinf(a);
        if (back) {
            card_back();
        } else {
            card_front(kind, mine ? (f32) (1 + p->moved % 59) : 0.0F, flash, alpha);
        }
        if (hz_pickers == 1 && p->state == HZS_PICK) {
            const f32 y0 = y - h * 0.5F - (mine ? 4.0F : 1.0F);
            static const f32 pale[3] = { 0.85F, 0.87F, 0.95F };
            rect(x - w * 0.5F, y0 - 12.5F, x + w * 0.5F, y0, dark, 0.72F);
            text(hz_cat_name[hz_kind[kind].cat], x - w * 0.5F + 2.0F, y0 - 6.0F, w - 4.0F, 1, 0.34F, 0.36F, mine ? gold : pale, 1.0F);
        }
        if (mine && alpha == 1.0F) {   /* its player's colour round it */
            const int beat = hz_age % 40;
            const f32 q = 2.0F + (f32) (beat < 20 ? beat : 40 - beat) * 0.03F;
            const f32 x0 = x - w * 0.5F - 1.0F, x1 = x + w * 0.5F + 1.0F, y0 = y - h * 0.5F - 1.0F, y1 = y + h * 0.5F + 1.0F;
            const f32* c = port_of(p);
            rect(x0 - q, y0 - q, x1 + q, y0, c, 1.0F);
            rect(x0 - q, y1, x1 + q, y1 + q, c, 1.0F);
            rect(x0 - q, y0, x0, y1, c, 1.0F);
            rect(x1, y0, x1 + q, y1, c, 1.0F);
        }
    }
}

/* ---- what is written, the clock, the hand ---- */

static void bar_draw(const HzPicker* p, int k)
{
    const int placing = p->state == HZS_PLACE || p->state == HZS_DONE, clock = p->state == HZS_PICK || p->state == HZS_PLACE;
    const HzKind* d = &hz_kind[placing || p->state == HZS_TOOK ? p->piece : p->hand[p->at]];
    const int eraser = d == &hz_kind[HZ_ERASER], left = (p->left + 59) / 60, low = clock && left <= 3 && p->left % 30 < 15;
    const f32 a = p->state == HZS_DEAL   ? ease(((p->s < 100 ? (f32) p->s : 70.0F) - 30.0F) / 10.0F)
                  : p->state == HZS_DONE ? 1.0F - ease((f32) p->s / 10.0F)
                                         : 1.0F;
    const f32 w = LAY->bar, x = LAY->mid[k] - w * 0.5F, y = hz_pickers == 1 ? 432.0F : 446.0F, tall = hz_pickers == 1 ? 31.0F : 14.0F;
    const char* wrong = placing && p->state != HZS_DONE ? p->why : NULL;
    if (a <= 0.0F) {
        return;
    }
    rect(x, y, x + w, y + tall, dark, 0.78F * a);
    rect(x, y, x + w, y + 1.2F, port_of(p), a);
    if (hz_pickers > 1) {
        const int still = (int) (d - hz_kind) - HZ_STILL;
        char whole[48];
        static const f32 late[3] = { 1.0F, 0.3F, 0.25F };
        if (still >= 0) {   /* 26 fighters have an UP TILT */
            sprintf(whole, "%s - %s", hz_wire_whose(still), d->name);
        }
        text(wrong != NULL && !eraser ? wrong : still >= 0 ? whole : d->name, x + 6.0F, y + 8.0F, w - 40.0F, 0, 0.36F, 0.38F, wrong != NULL ? red : gold, a);
        if (clock) {
            char n[8];
            sprintf(n, "%d", left);
            text(n, x + w - 32.0F, y + 8.0F, 26.0F, 2, 0.42F, 0.44F, low ? late : white, a);
        }
        return;
    }
    text(d->name, x + 8.0F, y + 8.0F, 0.0F, 0, 0.4F, 0.42F, gold, a);
    if (!eraser) {
        char of[24];
        sprintf(of, "%s hit", p->weak ? "Weak" : "Strong");
        text(placing && d->weaks ? of : hz_cat_long[d->cat], x + 18.0F + wide_of(d->name, 0.4F), y + 8.0F, 0.0F, 0, 0.4F, 0.42F, grey, a);
    }
    text(wrong != NULL ? wrong : d->says, x + 8.0F, y + 22.5F, w - 16.0F, 0, 0.4F, 0.42F, wrong != NULL ? red : white, a);
    text(!placing                              ? p->used ? "A - Take" : "A - Take   X - New cards"
         : eraser                              ? "A - Take away   B - Back"
         : d->weaks                            ? p->weak ? "A - Put down   X Y - Turn   L - Strong hit   B - Back" : "A - Put down   X Y - Turn   L - Weak hit   B - Back"
         : d->flags & (HZF_FACE | HZF_SPIN)    ? "A - Put down   X Y - Turn   B - Back"
                                               : "A - Put down   B - Back",
         x + 260.0F, y + 8.0F, w - 268.0F, 2, 0.4F, 0.42F, grey, a);
}

static void clock_draw(const HzPicker* p)   /* the match timer's digits, seen as its own camera sees them */
{
    static const f32 at[4][3] = { { 0.6F, 0.0F, 1.30078F }, { 3.2F, 0.0F, 1.30078F }, { 6.1F, -0.3F, 0.98828F }, { 8.05F, -0.3F, 0.98828F } };
    static const f32 late[3] = { 1.0F, 0.35F, 0.3F };
    const f32 z = 1.05F, sx = 10.835F, sy = 9.887F;
    const int left = p->left, low = left <= 180 && left % 30 < 15, part = left % 60 * 100 / 60;
    const int v[4] = { left / 600, left / 60 % 10, part / 10, part % 10 };
    int i;
    if (p->state != HZS_PICK && p->state != HZS_PLACE) {
        return;
    }
    if (digit[0][0] == NULL) {
        digits();
    }
    for (i = left < 600; i < 4; i++) {
        const HSD_ImageDesc* im = digit[i > 1][v[i] % 10];
        const f32 x = 320.0F + (at[i][0] - 4.325F) * z * sx, y = 240.0F - (20.5F + at[i][1] * z) * sy;
        const f32 w = at[i][2] * z * sx, h = at[i][2] * z * sy;
        if (im == NULL) {
            continue;
        }
        picture(DP(im->image_ptr), im->width, im->height, im->format);
        look(L_BOTH, low ? late : white, 1.0F, NULL);
        sheet(x - w, y - h, x + w, y + h, 0.0F, 0.0F, 1.0F, 1.0F);
    }
}

static void pointer_draw(const HzPicker* p)   /* the select's hand, its player's number on it */
{
    static const f32 shade[3] = { 0.0F, 0.0F, 0.2F };
    static const f32 label[4][3] = { { 1.0F, 0.2F, 0.2F }, { 0.398F, 0.4F, 1.0F }, { 1.0F, 0.8F, 0.0F }, { 0.0F, 0.8F, 0.3F } };
    const f32 sx = 0.66F * 9.417F, sy = 0.66F * 8.592F, x = p->hx - 4.95F * sx, y = p->hy - 0.6F * sy;
    if (p->state == HZS_DONE || !p->hand_in) {
        return;
    }
    picture(C.hand, HAND_W, HAND_H, GX_TF_IA8);
    look(L_BETWEEN, white, 1.0F, shade);
    sheet(x, y, x + 7.2F * sx, y + 9.6F * sy, 0.0F, 0.0F, 1.0F, 1.0F);
    if (p->slot < PORTS) {
        picture(C.label[p->slot], LABEL_W, LABEL_H, GX_TF_IA4);
        look(L_BETWEEN, label[p->slot], 1.0F, black);
        sheet(x + 1.58F * sx, y + 4.62F * sy, x + 4.58F * sx, y + 7.02F * sy, 0.0F, 0.0F, 1.0F, 1.0F);
    }
}

static void page_draw(HSD_GObj* gobj, intptr_t pass)
{
    int k;
    (void) pass;
    if (hz_pickers == 0 || !C.there || !HSD_CObjSetCurrent(gobj->hsd_obj)) {
        return;
    }
    flat();
    for (k = 0; k < hz_pickers; k++) {
        hand_draw(&hz_picker[k], k);
    }
    for (k = 0; k < hz_pickers; k++) {
        bar_draw(&hz_picker[k], k);
    }
    if (hz_pickers == 1) {
        clock_draw(&hz_picker[0]);
    }
    for (k = hz_pickers - 1; k >= 0; k--) {
        pointer_draw(&hz_picker[k]);
    }
    HSD_StateInvalidate(-1);
    HSD_CObjEndCurrent();
}

void hz_cards_load(void)
{
    HSD_GObj* gobj;
    if (!C.there) {
        return;
    }
    glyphs();
    memset(digit, 0, sizeof digit);
    aspect = mu_widescreen() ? 16.0F / 9.0F : 4.0F / 3.0F;
    page = HSD_CObjAlloc();
    lens = HSD_CObjAlloc();
    HSD_CObjSetEyePosition(page, &(Vec3) { 0.0F, 0.0F, EYE });
    HSD_CObjSetInterest(page, &(Vec3) { 0.0F, 0.0F, 0.0F });
    HSD_CObjSetNear(page, 1.0F);
    HSD_CObjSetFar(page, 300.0F);
    HSD_CObjSetPerspective(page, 25.0F, aspect);
    HSD_CObjSetViewportfx4(page, 0.0F, 640.0F, 0.0F, 480.0F);
    HSD_CObjSetScissorx4(page, 0, 640, 0, 480);
    gobj = GObj_Create(0x13, 0x14, 0);
    HSD_GObjObject_80390A70(gobj, HSD_GObj_CameraKind, page);
    GObj_SetupGXLinkMax(gobj, page_draw, 9);   /* just after the match display (8), as the score board */
}

/* ---- the piece on its way, in the stage's picture (the match's camera is current) ---- */

static void place_draw(const HzPicker* p)
{
    static const f32 lines[3] = { 0.85F, 0.75F, 1.0F }, bad_col[3] = { 1.0F, 0.18F, 0.15F }, bad_tint[3] = { 1.5F, 0.5F, 0.5F };
    const HzKind* d = &hz_kind[p->piece];
    const f32 u = p->state == HZS_PLACE ? ease((f32) p->s / 12.0F) : p->state == HZS_DONE ? 1.0F - ease((f32) p->s / 10.0F) : 0.0F;
    const int bad = p->why != NULL && p->state == HZS_PLACE;
    const f32 *col = bad ? bad_col : white, x = p->sx, y = p->sy;
    const f32 line = hz_view[2] * 0.0035F;
    f32 w, h, r, g, k, shake, edge[HZ_SHAPE][2];
    int i, n;
    if (u <= 0.0F) {
        return;
    }
    if (p->piece == HZ_ERASER) {
        if (p->state == HZS_PLACE) {
            const f32 unit = hz_view[2] / 480.0F;
            depth_clear();
            HSD_LObj_803668EC(hz_lights());
            HSD_LObjSetupInit(HSD_CObjGetCurrent());
            hz_model_draw(p->piece, hz_view[0] + (p->hx - 320.0F) * unit + 7.0F, hz_view[1] + (240.0F - p->hy) * unit + 7.0F, 1, 0, 0,
                          out((f32) p->s / 12.0F), 0.0F, NULL, NULL);
        }
        return;
    }
    hz_box(p->piece, p->turn, &w, &h);
    r = 30.0F + (w > h ? w : h) * 0.5F;
    hz_paint_begin(0);
    GXSetZMode(GX_FALSE, GX_ALWAYS, GX_FALSE);
#define FADE(dx, dy) (0.34F * u * (1.0F - ((dx) * (dx) + (dy) * (dy)) / (r * r)))
    for (g = ceilf((x - r) / 10.0F) * 10.0F; g <= x + r; g += 10.0F) {
        for (k = ceilf((y - r) / 10.0F) * 10.0F - 10.0F; k < y + r; k += 10.0F) {
            if (FADE(g - x, k + 5.0F - y) > 0.004F) {
                hz_paint_line(g, k, g, k + 10.0F, 0.35F, 0.0F, lines, FADE(g - x, k + 5.0F - y));
            }
        }
    }
    for (g = ceilf((y - r) / 10.0F) * 10.0F; g <= y + r; g += 10.0F) {
        for (k = ceilf((x - r) / 10.0F) * 10.0F - 10.0F; k < x + r; k += 10.0F) {
            if (FADE(k + 5.0F - x, g - y) > 0.004F) {
                hz_paint_line(k, g, k + 10.0F, g, 0.35F, 0.0F, lines, FADE(k + 5.0F - x, g - y));
            }
        }
    }
#undef FADE
    hz_paint_end();
    if (p->state == HZS_PLACE) {
        depth_clear();
        HSD_LObj_803668EC(hz_lights());
        HSD_LObjSetupInit(HSD_CObjGetCurrent());
        hz_model_draw(p->piece, x, y, p->dir, p->turn, p->weak, 0.2F + 0.8F * out((f32) p->s / 12.0F), (f32) (p->s % 60), bad ? bad_tint : NULL,
                      NULL);
    }
    hz_paint_begin(0);
    GXSetZMode(GX_FALSE, GX_ALWAYS, GX_FALSE);
    shake = p->no > 0 ? sinf((f32) p->no * 1.6F) * (f32) p->no * 0.12F : 0.0F;
    n = hz_shape(p->piece, p->dir, p->turn, x + shake, y, edge);
    for (i = 0; i < n; i += 2) {
        const f32 q[4][2] = { { x + shake, y }, { edge[i][0], edge[i][1] }, { edge[(i + 1) % n][0], edge[(i + 1) % n][1] },
                              { edge[(i + 2) % n][0], edge[(i + 2) % n][1] } };
        hz_paint_quad(q, 0.0F, col, 0.14F * u);
    }
    for (i = 0; i < n; i++) {
        hz_paint_line(edge[i][0], edge[i][1], edge[(i + 1) % n][0], edge[(i + 1) % n][1], line, 0.0F, col, u);
    }
    if (p->piece == HZ_BARREL) {   /* the way it shoots */
        const f32 a = (f32) (p->turn + 90) * 0.017453292F;
        const f32 c = cosf(a), s = sinf(a), from = (w > h ? w : h) * 0.5F + 5.0F + (f32) (hz_age % 24) / 24.0F * 7.0F;
        for (i = 0; i < 7; i++) {
            const f32 q = from + (f32) i * 7.0F;
            hz_paint_line(x + c * q, y + s * q, x + c * (q + 3.0F), y + s * (q + 3.0F), 0.9F, 0.0F, col, u * (1.0F - (f32) i / 7.0F));
        }
    }
    hz_paint_end();
}

void hz_places_draw(void)
{
    int k;
    for (k = 0; k < hz_pickers; k++) {
        if (hz_picker[k].state == HZS_PLACE || (hz_picker[k].state == HZS_DONE && hz_picker[k].placed)) {
            place_draw(&hz_picker[k]);
        }
    }
}

/* ---- once a frame ---- */

void hz_hand_place(HzPicker* p, int k)
{
    f32 x, y, by = 0.3F;
    if (p->state == HZS_PLACE || p->state == HZS_DONE) {
        const f32 v = p->s < 2 && p->state == HZS_PLACE ? 1.0F : 0.5F;
        p->sx += (p->gx - p->sx) * v;
        p->sy += (p->gy - p->sy) * v;
    }
    if (p->state == HZS_DONE || (p->state == HZS_DEAL && p->s < 50)) {
        return;
    }
    if (p->state == HZS_PLACE) {
        const f32 unit = 480.0F / hz_view[2];
        const int eraser = p->piece == HZ_ERASER, over = eraser && p->over >= 0;
        x = 320.0F + ((over ? hz_piece[p->over].x : eraser ? p->x : p->sx) - hz_view[0]) * unit;
        y = 240.0F - ((over ? hz_piece[p->over].y : eraser ? p->y : p->sy) - hz_view[1]) * unit;
        if (p->s > 12) {
            by = eraser ? 0.5F : 1.0F;
        }
    } else {
        card_at(k, p->at, &x, &y);
        y -= 5.0F;
    }
    if (!p->hand_in) {
        p->hand_in = 1;
        p->hx = x;
        p->hy = y + 200.0F;
    }
    p->hx += (x - p->hx) * by;
    p->hy += (y - p->hy) * by;
}
