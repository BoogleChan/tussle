/* The drawing kit of the contest's screens (mu_contest_kit.h). SPDX-License-Identifier: GPL-2.0-or-later */
#include <string.h>
#include <dolphin/gx.h>
#include <dolphin/os.h>
#include <melee/gm/forward.h>
#include <melee/gm/gm_1601.h>
#include <melee/lb/lb_00B0.h>
#include <melee/lb/lbarchive.h>
#include <melee/lb/lbspdisplay.h>
#include <melee/sc/types.h>
#include <mu_native.h>
#include <sysdolphin/baselib/cobj.h>
#include <sysdolphin/baselib/displayfunc.h>
#include <sysdolphin/baselib/dobj.h>
#include <sysdolphin/baselib/fog.h>
#include <sysdolphin/baselib/jobj.h>
#include <sysdolphin/baselib/lobj.h>
#include <sysdolphin/baselib/mobj.h>
#include <sysdolphin/baselib/sislib_font.h>
#include <sysdolphin/baselib/state.h>
#include <sysdolphin/baselib/tev.h>
#include <sysdolphin/baselib/tobj.h>
#include "mu_contest_kit.h"
#include "mu_tennis.h"   /* the large letters */

float cosf(float);
float sinf(float);

#define PX 0.0979151f   /* a pixel, on the plane the parts stand on */
#define JOINT_LIMIT 128

const CkColor ck_white = { 1.0f, 1.0f, 1.0f, 1.0f }, ck_gold = { 1.0f, 203 / 255.0f, 75 / 255.0f, 1.0f },
              ck_grey = { 170 / 255.0f, 170 / 255.0f, 170 / 255.0f, 1.0f }, ck_dim = { 0.5f, 0.5f, 0.5f, 1.0f },
              ck_green = { 70 / 255.0f, 220 / 255.0f, 70 / 255.0f, 1.0f },
              ck_port[4] = { { 1.0f, 0.35f, 0.33f, 1.0f }, { 0.45f, 0.56f, 1.0f, 1.0f }, { 1.0f, 0.8f, 0.25f, 1.0f },
                             { 0.35f, 0.85f, 0.42f, 1.0f } };
int ck_t;

typedef struct Picture { const HSD_ImageDesc* im; const HSD_TlutDesc* pal; } Picture;
/* A picture that a texture animation chooses: portraits and stock icons. */
typedef struct Reel { HSD_TObj* tobj; } Reel;

enum { P_PLATE, P_BOX, P_RING, P_WINDOW, P_EDGE, PICTURES };
enum { FILES = 7 };

static struct {
    int ok;
    HSD_Archive* file[FILES];
    HSD_CObj* cobj;
    HSD_LObj* lights;
    HSD_Fog* fog;
    HSD_JObj *sphere, *frame, *line, *champion;
    HSD_JObj* in_line[4];
    Picture pic[PICTURES];
    Reel faces, own_face[4], own_icon[4], stages[4];
    int flat;                /* the flat drawing's states are set */
    u16 glyph[128];
} K;

#define NONE 0xFFFF

/* ---- the disc's files ---- */

static HSD_JObj* model(const SceneDesc* scene, int i, int anim)
{
    DynamicModelDesc* m = DP(DP(scene->models)[i]);
    HSD_JObj* j = HSD_JObjLoadJoint(DP(m->joint));
    HSD_JObjAddAnimAll(j, DISC_NULL(m->anims) ? NULL : DP(DP(m->anims)[anim]),
                       DISC_NULL(m->matanims) ? NULL : DP(DP(m->matanims)[anim]),
                       DISC_NULL(m->shapeanims) ? NULL : DP(DP(m->shapeanims)[anim]));
    return j;
}

/* The picture on the nth mesh of a joint. */
static Picture picture(const HSD_Joint* j, int mesh)
{
    Picture p = { NULL, NULL };
    const HSD_DObjDesc* d = j != NULL ? DP(j->u.dobjdesc) : NULL;
    const HSD_TObjDesc* t;
    while (d != NULL && mesh-- > 0) {
        d = DP(d->next);
    }
    if (d == NULL || DISC_NULL(d->mobjdesc) || (t = DP(DP(d->mobjdesc)->texdesc)) == NULL) {
        return p;
    }
    p.im = DP(t->imagedesc);
    p.pal = DP(t->tlutdesc);
    return p;
}

static const HSD_Joint* root_of(const SceneDesc* scene, int i)
{
    return DP(DP(DP(scene->models)[i])->joint);
}

/* The nth joint, root first, and what animates its materials. */
static int nth_joint(const HSD_Joint* j, const HSD_MatAnimJoint* m, int* n, const HSD_Joint** to, const HSD_MatAnimJoint** to_m)
{
    for (; j != NULL; j = DP(j->next), m = m != NULL ? DP(m->next) : NULL) {
        if ((*n)-- == 0) {
            *to = j;
            *to_m = m;
            return 1;
        }
        if (nth_joint(DP(j->child), m != NULL ? DP(m->child) : NULL, n, to, to_m)) {
            return 1;
        }
    }
    return 0;
}

/* The one on the nth joint's `mesh`. */
static void reel(Reel* r, const HSD_Joint* root, const HSD_MatAnimJoint* mats, int nth, int mesh)
{
    const HSD_DObjDesc* d;
    const HSD_MatAnim* a;
    const HSD_Joint* j;
    const HSD_MatAnimJoint* m;
    r->tobj = NULL;
    if (!nth_joint(root, mats, &nth, &j, &m) || m == NULL || DISC_NULL(m->matanim) || DISC_NULL(j->u.dobjdesc)) {
        return;
    }
    for (d = DP(j->u.dobjdesc), a = DP(m->matanim); mesh > 0 && d != NULL && a != NULL; mesh--) {
        d = DP(d->next);
        a = DP(a->next);
    }
    if (d == NULL || a == NULL) {
        return;
    }
    r->tobj = HSD_TObjLoadDesc((HSD_TObjDesc*) DP(DP(d->mobjdesc)->texdesc));
    HSD_TObjAddAnimAll(r->tobj, DP(a->texanim));
}

/* Full width, as the game's text has its letters. */
static void glyphs(void)
{
    static const struct { char c; u8 lead, trail; } sign[] = {
        { ':', 0x81, 0x46 }, { '.', 0x81, 0x44 }, { '/', 0x81, 0x5E }, { '%', 0x81, 0x93 }, { '-', 0x81, 0x7C },
        { ',', 0x81, 0x43 }, { '\'', 0x81, 0x66 }, { '&', 0x81, 0x95 }, { '+', 0x81, 0x7B }, { '<', 0x81, 0x83 },
        { '>', 0x81, 0x84 }, { '!', 0x81, 0x49 }, { '?', 0x81, 0x48 },
    };
    int i, k, c;
    memset(K.glyph, 0xFF, sizeof K.glyph);
    for (c = '!'; c <= 'z'; c++) {
        u8 lead = 0x82, trail = (u8) (c + (c >= 'a' ? 0x20 : 0x1F));
        for (i = 0; i < (int) ARRAY_SIZE(sign) && sign[i].c != c; i++) {
        }
        if (i < (int) ARRAY_SIZE(sign)) {
            lead = sign[i].lead;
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
        if (K.glyph[c] == NONE) {
            OSReport("contest: the font has no %c\n", c);
        }
    }
}

int ck_open(int portraits)
{
    SceneDesc *one = NULL, *two = NULL, *three = NULL, *four = NULL;
    DISC_PTR(DynamicModelDesc)* stock = NULL;
    u8* select = NULL;
    int i;
    memset(&K, 0, sizeof K);
    ck_t = 0;
    K.file[0] = lbArchive_80016DBC("GmTou1p", (void*) &one, "ScGamTour_scene_data", NULL);
    K.file[1] = lbArchive_80016DBC("GmTou2p", (void*) &two, "ScGamTour_scene_data", NULL);
    K.file[2] = lbArchive_80016DBC("GmTou3p", (void*) &three, "ScGamTour_scene_data", NULL);
    K.file[3] = lbArchive_80016DBC("GmTou4p", (void*) &four, "ScGamTour_scene_data", NULL);
    if (portraits) {
        K.file[4] = lbArchive_80016DBC("MnSlChr", (void*) &select, "MnSelectChrDataTable", NULL);
    }
    K.file[5] = lbArchive_80016DBC("IfAll", (void*) &stock, "Stc_scemdls", NULL);
    if (one == NULL || two == NULL || three == NULL || four == NULL || (portraits && select == NULL) || stock == NULL) {
        OSReport("contest: the screens' files could not be read\n");
        return 0;
    }
    K.cobj = lb_80013B14(&DP(DP(one->cameras)[0].desc)->perspective);
    K.lights = lb_80011AC4(DP(one->lights));
    K.fog = HSD_FogLoadDesc(DP(DP(one->fogs)[0].desc));
    K.sphere = model(one, 5, 0);
    K.frame = model(one, 4, 0);
    K.line = model(four, 1, 0);
    for (i = 0; i < 4; i++) {
        K.in_line[i] = model(four, 3, 0);
    }
    K.champion = model(three, 0, 2);
    K.pic[P_PLATE] = picture(DP(root_of(one, 0)->child), 0);
    K.pic[P_BOX] = picture(DP(root_of(one, 0)->child), 1);
    K.pic[P_RING] = picture(DP(root_of(one, 1)->child), 0);
    K.pic[P_WINDOW] = picture(DP(root_of(two, 4)->child), 0);
    K.pic[P_EDGE] = picture(root_of(two, 6), 0);
    if (portraits) {   /* the select's own model of its page: its joint 0x33 is a door's portrait */
        const StaticModelDesc* menu = (const StaticModelDesc*) (select + 0x40);
        reel(&K.faces, DP(menu->joint), DP(menu->matanim_joint), 0x33, 0);
        for (i = 0; i < 4; i++) {
            reel(&K.own_face[i], DP(menu->joint), DP(menu->matanim_joint), 0x33, 0);
        }
    }
    for (i = 0; i < 4; i++) {
        const DynamicModelDesc* icon = DP(stock[0]);
        reel(&K.own_icon[i], DP(icon->joint), DP(DP(icon->matanims)[0]), 1, 0);
    }
    glyphs();
    K.ok = (!portraits || K.faces.tobj != NULL) && K.own_icon[0].tobj != NULL;
    for (i = 0; i < PICTURES; i++) {
        K.ok &= K.pic[i].im != NULL;
    }
    if (!K.ok) {
        OSReport("contest: some of the screens' parts are missing\n");
    }
    return K.ok;
}

void ck_close(void)
{
    int i;
    for (i = 0; i < FILES; i++) {
        if (K.file[i] != NULL) {
            lbArchive_80016EFC(K.file[i]);
        }
    }
    memset(&K, 0, sizeof K);
}

/* ---- flat drawing ---- */

static void flat(void)
{
    Mtx m;
    if (K.flat) {
        return;
    }
    K.flat = 1;
    HSD_FogSet(NULL);
    HSD_StateSetZMode(GX_FALSE, GX_NEVER, GX_FALSE);
    HSD_CObjGetViewingMtx(K.cobj, m);
    GXSetCurrentMtx(0);
    GXLoadPosMtxImm(m, 0);
    GXSetTexCoordGen2(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY, GX_DISABLE, GX_PTIDENTITY);
    HSD_StateSetNumChans(0);
    GXClearVtxDesc();
    GXSetCullMode(GX_CULL_NONE);
    GXSetNumTexGens(1);
    GXSetNumTevStages(1);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_TEX_ST, GX_F32, 0);
    GXSetVtxDesc(GX_VA_TEX0, GX_DIRECT);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
    GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
    GXSetAlphaCompare(GX_GREATER, 0, GX_AOP_OR, GX_GREATER, GX_NEVER);
    GXSetColorUpdate(GX_ENABLE);
    GXSetAlphaUpdate(GX_DISABLE);
    GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_FALSE, GX_TEVPREV);
    GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_FALSE, GX_TEVPREV);
}

/* Back to the game's own models. */
static void solid(void)
{
    if (K.flat) {
        K.flat = 0;
        HSD_StateInvalidate(-1);
    }
    HSD_FogSet(K.fog);
    HSD_LObj_803668EC(K.lights);
    HSD_LObjSetupInit(K.cobj);
}

void ck_begin(void)
{
    if (!K.ok) {
        return;
    }
    HSD_CObjSetCurrent(K.cobj);
    K.flat = 0;
}

void ck_end(void)
{
    if (!K.ok) {
        return;
    }
    K.flat = 0;
    HSD_StateInvalidate(-1);
    HSD_FogSet(NULL);
    HSD_CObjEndCurrent();
}

void ck_behind(void (*draw)(void))
{
    HSD_CObj* was = HSD_CObjGetCurrent();
    if (!K.ok) {
        return;
    }
    ck_begin();
    draw();
    ck_end();
    HSD_CObjSetCurrent(was);
    HSD_CObjEraseScreen(was, 0, 0, 1);   /* what stands in the page is in front of it */
}

static u8 byte(f32 v) { return v <= 0.0f ? 0 : v >= 1.0f ? 255 : (u8) (v * 255.0f + 0.5f); }

/* How a picture meets the colour: not at all; its alpha only; its colour only; both. */
enum { L_PLAIN, L_SHAPE, L_SHADE, L_BOTH };
static void look(int how, CkColor c)
{
    GXColor k;
    k.r = byte(c.r);
    k.g = byte(c.g);
    k.b = byte(c.b);
    k.a = byte(c.a);
    GXSetTevColor(GX_TEVREG0, k);
    if (how == L_SHADE || how == L_BOTH) {
        GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_C0, GX_CC_TEXC, GX_CC_ZERO);
    } else {
        GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_C0);
    }
    if (how == L_SHAPE || how == L_BOTH) {
        GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_TEXA, GX_CA_A0, GX_CA_ZERO);
    } else {
        GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_A0);
    }
}

static CkColor rgba(f32 r, f32 g, f32 b, f32 a)
{
    CkColor c;
    c.r = r;
    c.g = g;
    c.b = b;
    c.a = a;
    return c;
}

static void texture(void* pixels, int w, int h, int format, void* lut, int lut_format, int entries, GXTexWrapMode wrap)
{
    GXTexObj tex;
    if (format == GX_TF_C4 || format == GX_TF_C8 || format == GX_TF_C14X2) {
        GXTlutObj tl;
        GXInitTlutObj(&tl, lut, (GXTlutFmt) lut_format, (u16) entries);
        GXLoadTlut(&tl, GX_TLUT0);
        GXInitTexObjCI(&tex, pixels, (u16) w, (u16) h, (GXTexFmt) format, wrap, wrap, GX_FALSE, GX_TLUT0);
    } else {
        GXInitTexObj(&tex, pixels, (u16) w, (u16) h, (GXTexFmt) format, wrap, wrap, GX_FALSE);
    }
    GXLoadTexObj(&tex, GX_TEXMAP0);
}

static void use(int which)
{
    const Picture* p = &K.pic[which];
    texture(DP(p->im->image_ptr), p->im->width, p->im->height, p->im->format, p->pal != NULL ? DP(p->pal->lut) : NULL,
            p->pal != NULL ? p->pal->fmt : 0, p->pal != NULL ? p->pal->n_entries : 0,
            which == P_WINDOW ? GX_MIRROR : GX_CLAMP);
}

static void corner(f32 x, f32 y, f32 u, f32 v)
{
    GXPosition3f32((x - 320.0f) * PX, (240.0f - y) * PX, 0.0f);
    GXTexCoord2f32(u, v);
}

static void quad(f32 x0, f32 y0, f32 x1, f32 y1, f32 u0, f32 v0, f32 u1, f32 v1)
{
    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    corner(x0, y0, u0, v0);
    corner(x1, y0, u1, v0);
    corner(x1, y1, u1, v1);
    corner(x0, y1, u0, v1);
    GXEnd();
}

void ck_rect(f32 x0, f32 y0, f32 x1, f32 y1, CkColor c)
{
    if (!K.ok) {
        return;
    }
    flat();
    look(L_PLAIN, c);
    quad(x0, y0, x1, y1, 0.0f, 0.0f, 1.0f, 1.0f);
}

/* Tournament's selection box (GmTou2p 6), its picture a corner drawn four ways round. */
void ck_outline(f32 x0, f32 y0, f32 x1, f32 y1, f32 c, CkColor col)
{
    static const f32 us[4] = { 0.0f, 1.0f, 1.0f, 0.0f }, vs[4] = { 1.0f, 0.0f, 0.0f, 1.0f };
    const f32 xs[4] = { x0, x0 + c, x1 - c, x1 }, ys[4] = { y0, y0 + c, y1 - c, y1 };
    int i, k;
    if (!K.ok) {
        return;
    }
    flat();
    use(P_EDGE);
    look(L_BOTH, col);
    for (i = 0; i < 3; i++) {
        for (k = 0; k < 3; k++) {
            quad(xs[i], ys[k], xs[i + 1], ys[k + 1], us[i], vs[k], us[i + 1], vs[k + 1]);
        }
    }
}

f32 ck_width(const char* p, f32 sx)
{
    f32 wide = 0.0f;
    for (; *p != 0; p++) {
        const u16 g = K.glyph[*p & 127];
        wide += g == NONE ? 16.0f : 34 - HSD_SisLib_8040CB00[g].left - HSD_SisLib_8040CB00[g].right;
    }
    return wide * sx;
}

void ck_text(const char* p, f32 x, f32 y, f32 w, int align, f32 sx, f32 sy, CkColor c)
{
    f32 wide;
    if (!K.ok || c.a <= 0.002f) {
        return;
    }
    wide = ck_width(p, sx);
    if (w > 0.0f && wide > w) {
        sx *= w / wide;
        wide = w;
    }
    x += (w - wide) * 0.5f * align;
    y += 0.9f * sy;
    flat();
    look(L_SHAPE, c);
    for (; *p != 0; p++) {
        const u16 g = K.glyph[*p & 127];
        GXTexObj tex;
        f32 at;
        if (g == NONE) {
            x += sx * 16.0f;
            continue;
        }
        at = x - sx * (HSD_SisLib_8040CB00[g].left - 1);
        GXInitTexObj(&tex, HSD_SisLib_FontAtlas[g].data, 32, 32, GX_TF_I4, GX_CLAMP, GX_CLAMP, GX_FALSE);
        GXLoadTexObj(&tex, GX_TEXMAP0);
        quad(at, y - 16.0f * sy, at + 32.0f * sx, y + 16.0f * sy, 0.0f, 0.0f, 1.0f, 1.0f);
        x += sx * (34 - HSD_SisLib_8040CB00[g].left - HSD_SisLib_8040CB00[g].right);
    }
}

/* ---- Tournament's parts, flat ---- */

/* GmTou1p 0 and 1, as the Game Mode window draws them (mn/mncharsel.c, mu_mode_row): the ends keep their shape. */
void ck_plate(f32 x, f32 y, f32 w, int lit, f32 size, f32 box0, f32 box1, f32 v)
{
    const f32 k = size / PX, h = 1.6f * k, l = 1.6f * k, r = 3.1f * k;
    if (!K.ok) {
        return;
    }
    flat();
    if (box1 > box0) {
        const f32 e = 1.443f * k, bh = 1.15f * k, m = x + (box0 + box1) * 0.5f;
        use(P_BOX);
        look(L_SHADE, rgba(0.451f * v, 0.396f * v, 0.286f * v, 1.0f));
        quad(x + box0, y - bh, x + box0 + e, y + bh, 0.0f, 0.0f, 0.9062f, 1.0f);
        quad(x + box0 + e, y - bh, m, y + bh, 0.9062f, 0.0f, 1.0f, 1.0f);
        quad(m, y - bh, x + box1 - e, y + bh, 1.0f, 0.0f, 0.9062f, 1.0f);
        quad(x + box1 - e, y - bh, x + box1, y + bh, 0.9062f, 0.0f, 0.0f, 1.0f);
    }
    use(P_PLATE);
    if (!lit) {
        look(L_SHAPE, rgba(0.452f * v, 0.397f * v, 0.288f * v, 1.0f));
    } else if (ck_t % 10 < 5) {
        look(L_SHAPE, rgba(v, 0.8f * v, 0.0f, 1.0f));
    } else {
        look(L_SHAPE, rgba(0.8f * v, 0.6f * v, 0.2f * v, 1.0f));
    }
    quad(x, y - h, x + l, y + h, 0.0f, 0.0f, 0.3332f, 1.0f);
    quad(x + l, y - h, x + w - r, y + h, 0.3332f, 0.0f, 0.3543f, 1.0f);
    quad(x + w - r, y - h, x + w, y + h, 0.3543f, 0.0f, 1.0f, 1.0f);
    if (lit) {
        const f32 turn = 6.2831853f * (f32) (ck_t % 101) / 100.0f, cx = x + w - 1.6f * k, q = 1.495f * k;
        const f32 c = cosf(turn) * q, n = sinf(turn) * q;
        use(P_RING);
        look(L_BOTH, rgba(v, v, v, 1.0f));
        GXBegin(GX_QUADS, GX_VTXFMT0, 4);
        corner(cx - c - n, y + n - c, 0.0f, 0.0f);
        corner(cx + c - n, y - n - c, 1.0f, 0.0f);
        corner(cx + c + n, y - n + c, 1.0f, 1.0f);
        corner(cx - c + n, y + n + c, 0.0f, 1.0f);
        GXEnd();
    }
}

int ck_window(f32 x0, f32 y0, f32 x1, f32 y1, const char* title, const char* right, int age)
{
    static const f32 us[4] = { 0.0f, 0.5f, 1.5f, 2.0f }, vs[4] = { -1.0f, -0.5f, 0.5f, 1.0f };
    const CkColor pale = { 0.8f, 0.8f, 0.84f, 1.0f };
    const f32 u = age >= 9 ? 1.0f : age / 9.0f, e = 0.8f / PX, mid = (y0 + y1) * 0.5f;
    const f32 half = ((y1 - y0) * 0.5f - 8.2f) * (u < 0.02f ? 0.02f : u);
    const f32 xs[4] = { x0, x0 + e, x1 - e, x1 }, ys[4] = { mid - half - e, mid - half, mid + half, mid + half + e };
    int x, y;
    if (!K.ok) {
        return 0;
    }
    ck_rect(-240.0f, -40.0f, 880.0f, 520.0f, rgba(0.0f, 0.0f, 0.0f, 0.72f));   /* past a wide picture's sides too */
    use(P_WINDOW);
    look(L_BOTH, rgba(0.812f, 0.798f, 0.8f, 1.0f));
    for (y = 0; y < 3; y++) {
        for (x = 0; x < 3; x++) {
            quad(xs[x], ys[y], xs[x + 1], ys[y + 1], us[x], vs[y], us[x + 1], vs[y + 1]);
        }
    }
    if (u < 1.0f) {
        return 0;
    }
    ck_text(title, x0 + 12.0f, y0 + 12.0f, 0.0f, 0, 0.42f, 0.46f, pale);
    ck_text(right, x1 - 132.0f, y0 + 12.0f, 120.0f, 2, 0.42f, 0.46f, pale);
    ck_rect(x0 + 10.0f, y0 + 21.0f, x1 - 10.0f, y0 + 22.2f, rgba(0.6f, 0.6f, 0.64f, 0.8f));
    return 1;
}

void ck_hints(const char* const* says, int n, int age)
{
    const f32 gap = 6.0f, slide = 1.0f - (age < 0 ? 0 : age > 10 ? 10 : age) / 10.0f;
    f32 x = 54.0f, spare = 586.0f - 54.0f - gap * (n - 1);
    int i;
    if (!K.ok || n <= 0) {
        return;
    }
    for (i = 0; i < n; i++) {
        spare -= ck_width(says[i], 0.44f) + 26.0f;
    }
    spare /= n;
    for (i = 0; i < n; i++) {
        const f32 w = ck_width(says[i], 0.44f) + 26.0f + spare, a = x + slide * slide * (i * 2 < n ? -640.0f : 640.0f);
        ck_rect(a, 413.0f, a + w, 433.0f, rgba(0.13f, 0.42f, 0.5f, 1.0f));
        ck_rect(a + 1.2f, 414.2f, a + w - 1.2f, 431.8f, rgba(0.02f, 0.11f, 0.15f, 1.0f));
        ck_text(says[i], a, 423.0f, w, 1, 0.44f, 0.54f, ck_white);
        x += w + gap;
    }
}

/* ---- the fighters' pictures ---- */

static int reel_use(const Reel* r, f32 frame, int picture_kind, int who, int ckind, int costume)
{
    HSD_TObj* t = r->tobj;
    const HSD_Tlut* pal;
    if (t == NULL) {
        return 0;
    }
    HSD_TObjReqAnimAll(t, frame);
    HSD_TObjAnimAll(t);
    if (who >= 0) {
        mu_cosmetics_picture(t, picture_kind, 0, who, ckind, costume);
    }
    if (t->imagedesc == NULL) {
        return 0;
    }
    pal = t->tluttbl != NULL && t->tlut_no != (u16) -1 ? t->tluttbl[t->tlut_no] : t->tlut;
    texture(DP(t->imagedesc->image_ptr), t->imagedesc->width, t->imagedesc->height, t->imagedesc->format,
            pal != NULL ? pal->lut : NULL, pal != NULL ? pal->fmt : 0, pal != NULL ? pal->n_entries : 0, GX_CLAMP);
    return 1;
}

static f32 frame_of(int who, int ckind, int costume)
{
    const int base = who >= 0 ? mu_cosmetics_base(0, who, ckind, costume) : costume;
    return gm_80168B34((CharacterKind) ckind, 0, base < 0 ? 0 : base);
}

void ck_icon(int who, int ckind, int costume, f32 x, f32 y, f32 size, f32 v)
{
    if (!K.ok || who < 0 || who > 3) {
        return;
    }
    flat();
    if (reel_use(&K.own_icon[who], frame_of(who, ckind, costume), 0, who, ckind, costume)) {
        look(L_BOTH, rgba(v, v, v, 1.0f));
        quad(x - size / 2, y - size / 2, x + size / 2, y + size / 2, 0.0f, 0.0f, 1.0f, 1.0f);
    }
}

void ck_portrait(int who, int ckind, int costume, f32 x, f32 y, f32 h)
{
    const f32 w = h * 136.0f / 188.0f;
    if (!K.ok || who < 0 || who > 3 || h < 1.0f) {
        return;
    }
    ck_rect(x - w / 2, y - h / 2, x + w / 2, y + h / 2,
            rgba(ck_port[who].r * 0.42f, ck_port[who].g * 0.42f, ck_port[who].b * 0.42f, 0.92f));
    if (reel_use(&K.own_face[who], frame_of(who, ckind, costume), 1, who, ckind, costume)) {
        look(L_BOTH, ck_white);
        quad(x - w / 2, y - h / 2, x + w / 2, y + h / 2, 0.0f, 0.0f, 1.0f, 1.0f);
    }
}

void ck_portrait_of(int ckind, int costume, f32 x, f32 y, f32 w, f32 h, f32 v)
{
    if (!K.ok) {
        return;
    }
    flat();
    if (reel_use(&K.faces, frame_of(-1, ckind, costume), 1, -1, ckind, costume)) {
        look(L_BOTH, rgba(v, v, v, 1.0f));
        quad(x - w / 2, y - h / 2, x + w / 2, y + h / 2, 0.0f, 0.0f, 1.0f, 1.0f);
    }
}

/* The stage select's icons (mn/mnstagesel.c): the pairs' lower and upper, the small ones, the two at the sides. The
 * picture is the second mesh, over a rounded edge. */
int ck_stages(void)
{
    static const struct { u8 at, joint; } from[4] = { { 0x50, 1 }, { 0x50, 2 }, { 0x30, 1 }, { 0x10, 1 } };
    u8* table = NULL;
    int i, all = 1;
    if (!K.ok) {
        return 0;
    }
    if (K.file[6] == NULL) {
        K.file[6] = lbArchive_80016DBC("MnSlMap", (void*) &table, "MnSelectStageDataTable", NULL);
        for (i = 0; i < 4 && table != NULL; i++) {
            const StaticModelDesc* m = (const StaticModelDesc*) (table + from[i].at);
            reel(&K.stages[i], DP(m->joint), DP(m->matanim_joint), from[i].joint, 1);
        }
    }
    for (i = 0; i < 4; i++) {
        all &= K.stages[i].tobj != NULL;
    }
    return all;
}

void ck_stage(int place, f32 x, f32 y, f32 w, f32 h, f32 v)
{
    const int kind = place >= 24 ? 2 : place >= 22 ? 3 : !(place & 1);
    /* the frames mnStageSel gives them, by the icon's number (x9: places 12 on are not in its order) */
    static const u8 pair[11] = { 0, 1, 2, 4, 5, 6, 3, 9, 8, 7, 10 };
    const int frame = place >= 24 ? place - 24 + 2 : place >= 22 ? place - 22 + 2 : pair[place >> 1] + 2;
    if (!K.ok) {
        return;
    }
    flat();
    if (reel_use(&K.stages[kind], (f32) frame, 0, -1, 0, 0)) {
        look(L_SHADE, rgba(v, v, v, 1.0f));
        quad(x - w / 2, y - h / 2, x + w / 2, y + h / 2, 0.0f, 0.0f, 1.0f, 1.0f);
    }
}

/* ---- the models ---- */

static HSD_JObj* joint(HSD_JObj* root, int k)
{
    HSD_JObj* j = NULL;
    lb_80011E24(root, &j, k, -1);
    return j;
}

static void pose(HSD_JObj* j, f32 frame)
{
    HSD_JObjReqAnimAll(j, frame);
    HSD_JObjAnimAll(j);
}

static void show(HSD_JObj* j)
{
    solid();
    HSD_JObjDispAll(j, NULL, HSD_TRSP_OPA | HSD_TRSP_XLU | HSD_TRSP_TEXEDGE, 0);
}

void ck_background(void)
{
    if (K.ok) {
        pose(K.sphere, (f32) (ck_t % 801));
        show(K.sphere);
    }
}

void ck_screen(const char* title)
{
    int i;
    if (!K.ok) {
        return;
    }
    pose(K.frame, (f32) (ck_t < 10 ? ck_t : 10 + (ck_t - 10) % 30));
    for (i = 14; i <= 17; i++) {
        HSD_JObjSetFlagsAll(joint(K.frame, i), JOBJ_HIDDEN);
    }
    show(K.frame);
    if (ck_t > 20) {
        ck_text(title, 124.5f, 59.0f, 391.0f, 1, 0.8f, 0.789f, ck_white);
    }
}

void ck_people(const int* ckind, const int* costume, int n)
{
    int i;
    if (!K.ok) {
        return;
    }
    pose(K.line, 0.0f);
    pose(joint(K.line, 3), (f32) n);
    pose(joint(K.line, 6), 1.0f);
    show(K.line);
    for (i = 0; i < n && i < 4; i++) {
        pose(K.in_line[i], frame_of(-1, ckind[i], costume[i]));
        HSD_JObjSetTranslateX(K.in_line[i], 6.0f * i - 21.5f);
        HSD_JObjSetTranslateY(K.in_line[i], 17.0f);
        HSD_JObjSetTranslateZ(K.in_line[i], 0.01f);
        show(K.in_line[i]);
    }
}

void ck_champion(int frame)
{
    if (!K.ok) {
        return;
    }
    pose(K.champion, (f32) (frame > 110 ? 110 : frame));
    HSD_JObjSetTranslateY(K.champion, 5.0f);
    show(K.champion);
}

void ck_letters(const char* names)
{
    mu_tennis_letters_of(names);
}

void ck_name(const char* s, f32 x, f32 y, f32 size, f32 w, CkColor c, int enter)
{
    if (K.ok && enter >= 0) {
        const f32 col[3] = { c.r, c.g, c.b };
        flat();
        mu_tennis_letters(s, x, y, size, w, col, c.a, (f32) enter);
    }
}
