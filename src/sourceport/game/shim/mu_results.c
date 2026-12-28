/* The results screen with the match's highlights (the user, 2026-12-21): "a replay window can appear with highlights from
 * the match ... faithful to how the results screen plays out". Agreed mockup and its numbers:
 * docs/results-highlights-2026-12-21.md. Vanilla's screen (gm/gmresult.c, gm/gmresultplayer.c) runs as it always does;
 * this file changes where its parts are drawn and adds one card.
 *
 * - The highlights' card, the player card's own frame, stands in the middle and rises with the others. The host plays the
 *   reel (MuHostApi::results) and paints its picture inside the card at the end of the frame (mu_frame_overlay); the card,
 *   the caption, and all else is drawn here.
 * - Two players: vanilla's cards, one on each side whatever the ports, the lower port on the left. Three and four: a card
 *   in each corner (P1 P2 over P3 P4), a slot nobody played keeps NO ENTRANT.
 * - The KOs/Falls/SDs table goes; each card has its player's tag and KO time, and its list is Slippi's statistics (the
 *   user, 2026-12-22): two pages, paged, scrolled and put away as vanilla's three are.
 * - During the winner's pose the others' portraits already stand where their cards will rise (the user, 2026-12-22).
 * - A part is moved or scaled by the viewport it is drawn under, so its own drawing and motion are vanilla's exactly.
 * - Y: the highlights nearly as large as the screen; Y or B: back (the user, 2026-12-22; it was Z). The hint stands under
 *   the highlights' caption. The big window's tabs, L and R between them (the user, 2026-12-22): Highlights; Timeline, the
 *   replay manager's own on this match; View in replay manager. The host runs and draws the last two's insides; the tabs,
 *   the card and the hints are drawn here. No picture of the Y button was found on the disc: the hints' buttons are made
 *   here in the manner of Camera Mode's L and R (the button, its letter on it), the letters the game's own.
 * - Nothing to show (no KOs, No Contest, a bonus-score match, a replay playing, an older host): vanilla's screen unchanged.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdio.h>
#include <string.h>
#include <dolphin/gx.h>
#include <dolphin/os.h>
#include <melee/gm/gm_unsplit.h>
#include <melee/gm/gmresult.h>
#include <melee/gm/gmresultplayer.static.h>
#include <melee/gm/types.h>
#include <melee/lb/lb_00B0.h>
#include <melee/lb/lbspdisplay.h>
#include <melee/lb/lbvector.h>
#include <mu_native.h>
#include <sysdolphin/baselib/cobj.h>
#include <sysdolphin/baselib/controller.h>
#include <sysdolphin/baselib/displayfunc.h>
#include <sysdolphin/baselib/dobj.h>
#include <sysdolphin/baselib/gobj.h>
#include <sysdolphin/baselib/gobjgxlink.h>
#include <sysdolphin/baselib/gobjplink.h>
#include <sysdolphin/baselib/jobj.h>
#include <sysdolphin/baselib/mobj.h>
#include <sysdolphin/baselib/sislib.h>
#include <sysdolphin/baselib/sislib_font.h>
#include <sysdolphin/baselib/state.h>
#include <sysdolphin/baselib/tev.h>
#include <sysdolphin/baselib/tobj.h>
#include "mu_lab_part.h"
#include "mu_results.h"

extern ResultsData lbl_8046DBE8;

#define TEXT_LINK 50            /* a GX link no camera draws: this file draws its texts itself */
#define CARD_W 141.0f           /* a player card's frame, in pixels; the numbers below are the mockup's */
#define WAIT_H 118.5f           /* its height while waiting, and with the stats open in a corner */
#define OPEN_H 130.0f
#define VANILLA_BOTTOM 426.0f
#define VIEW_TOP 42.0f          /* a corner list's window, under the card's top */
#define VIEW_H 76.0f
#define ROW 15.2f
#define CORNER_LINES 5          /* the lines a list shows: in a corner, and in vanilla's tall card */
#define SIDE_LINES 10
#define BIG_FRAMES 14
#define TAB_FRAMES 10
#define TOP_BOTTOM 268.0f       /* the upper corner cards' foot */
#define PAGES 2
#define NONE 0xFFFF

static struct {
    u8 opened, on, corners, want_big;
    u8 place[4];                /* the slot (0-3, vanilla's columns) whose place slot n's card takes */
    int canvas, state;
    int up;                     /* frames since the cards began to rise */
    int big, pic, t;
    int timeline, page;         /* how far those tabs' insides have come, to TAB_FRAMES */
    int leaving;                /* to Training CE */
    MuResultsReel reel;
    HSD_JObj* root;
    HSD_JObj* column[4];        /* the cards' height bones */
    HSD_JObj* lines[4];         /* the lines about their lists */
    HSD_JObj* pose[4];          /* the pose's portraits */
    MuResultsStats stats[4];
    int counted;                /* the statistics: 1 there, 0 not yet, -1 none */
    f32 rest[4];                /* where the portraits stand while waiting */
    HSD_JObj* arrows;           /* the scroll arrows' parent */
    HSD_JObj* table[4];
    HSD_JObj* portraits;
    HSD_ImageDesc *frame, *tag, *kod;
    u16 glyph[128];             /* the font's picture of a letter, NONE without one */
} R;

static f32 soft(f32 u) { u = u < 0.0f ? 0.0f : u > 1.0f ? 1.0f : u; return u * u * (3.0f - 2.0f * u); }
static f32 mix(f32 a, f32 b, f32 u) { return a + (b - a) * u; }

int mu_results_canvas(void) { return R.on ? R.canvas : 0; }

static const MatchEnd* end(void) { return lbl_8046DBE8.x94; }
static int played(int n) { return end()->player_standings[n].pkind != Gm_PKind_NA; }
/* They stand beside the winner's pose in a portrait. */
static int lost(int n)
{
    const MatchPlayerData* p = &end()->player_standings[n];
    return end()->is_teams == 0 ? p->is_big_loser : end()->team_standings[p->team].is_big_loser;
}

/* ---- the screen's life ---- */
static Vec3 columns[4];
void mu_results_columns(const Vec3 at[4]) { memcpy(columns, at, sizeof columns); }

static void pose_places(void);

void mu_results_enter(void)
{
    memset(&R, 0, sizeof R);
    R.opened = mu_results_host_open() != 0;
    R.state = R.opened ? MU_REEL_LOADING : MU_REEL_NONE;
    pose_places();
}

void mu_results_exit(void)
{
    if (R.opened) {
        mu_results_host_close();
    }
    memset(&R, 0, sizeof R);
}

static void layer_draw(HSD_GObj* gobj, intptr_t pass);

static HSD_JObj* joint(int k)
{
    HSD_JObj* j = NULL;
    lb_80011E24(R.root, &j, k, -1);
    return j;
}

static HSD_ImageDesc* picture(HSD_JObj* j, int dobj)
{
    HSD_DObj* d = j->u.dobj;
    while (d != NULL && dobj-- > 0) {
        d = d->next;
    }
    return d != NULL && d->mobj != NULL && d->mobj->tobj != NULL ? d->mobj->tobj->imagedesc : NULL;
}

static void glyphs(void)
{
    static const struct { char c; u8 lead, trail; } sign[] = {
        { ':', 0x81, 0x46 }, { '.', 0x81, 0x44 }, { '/', 0x81, 0x5E }, { '%', 0x81, 0x93 }, { '-', 0x81, 0x7C },
        { ',', 0x81, 0x43 }, { '+', 0x81, 0x7B },
    };
    int i, k, c;
    memset(R.glyph, 0xFF, sizeof R.glyph);
    for (c = '%'; c <= 'z'; c++) {
        u8 lead = 0x82, trail = (u8) (c + (c >= 'a' ? 0x20 : 0x1F));   /* full width, as the game's text has them */
        for (i = 0; i < (int) (sizeof sign / sizeof sign[0]) && sign[i].c != c; i++) {
        }
        if (i < (int) (sizeof sign / sizeof sign[0])) {
            lead = sign[i].lead;
            trail = sign[i].trail;
        } else if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'))) {
            continue;
        }
        for (k = 0; k < 255; k++) {
            if (lbl_8040C8C0[k].lead == lead && lbl_8040C8C0[k].trail == trail) {
                const int code = HSD_SisLib_8040C680[k].hi << 8 | HSD_SisLib_8040C680[k].lo;
                if (code >= 0x2000 && code < 0x2000 + 287) {
                    R.glyph[c] = (u16) (code - 0x2000);
                }
                break;
            }
        }
    }
}

/* Is this a match the highlights can be shown for? And whose card goes where. */
static int places(void)
{
    const MatchEnd* me = lbl_8046DBE8.x94;
    int i, players = 0, first = 1;
    if (!R.opened || lbl_8046DBE8.x0_5 || gm_WasMatchCanceled(me->outcome) || me->match_kind > 2) {
        return 0;
    }
    for (i = 0; i < 4; i++) {
        players += me->player_standings[i].pkind != Gm_PKind_NA;
    }
    if (players < 2) {
        return 0;
    }
    R.corners = players > 2;
    for (i = 0; i < 4; i++) {
        if (R.corners) {
            R.place[i] = i & 1 ? 3 : 0;
        } else if (me->player_standings[i].pkind != Gm_PKind_NA) {
            R.place[i] = first ? 0 : 3;
            first = 0;
        }
    }
    return 1;
}

/* The pose: the others' portraits (gm_1798.c's gobjs) go where their cards will rise, as vanilla has them over its own
 * columns. Whether there will be highlights isn't known yet: when somebody KO'd somebody there are, and if the host finds
 * none after all they go back. */
static void pose_move(int moved)
{
    Vec3 a, b;
    f32 up;
    int i;
    lbVector_WorldToScreen(lbl_8046DBE8.cobj, &columns[0], &a, 0);
    b = columns[0];
    b.y += 1.0f;
    lbVector_WorldToScreen(lbl_8046DBE8.cobj, &b, &b, 0);
    up = (VANILLA_BOTTOM - TOP_BOTTOM) / (a.y - b.y);
    for (i = 0; i < 4; i++) {
        if (R.pose[i] != NULL) {
            Vec3 at = columns[i];
            if (moved) {
                at.x = columns[R.place[i]].x;
                at.y += R.corners && i < 2 ? up : 0.0f;
            }
            HSD_JObjSetTranslate(R.pose[i], &at);
        }
    }
}

static void pose_places(void)
{
    const MatchEnd* me = lbl_8046DBE8.x94;
    int i, k, kos = 0;
    if (!places()) {
        return;
    }
    for (i = 0; i < 4; i++) {
        const MatchPlayerData* p = &me->player_standings[i];
        for (k = 0; k < 4 && p->pkind != Gm_PKind_NA; k++) {
            if (k != i && me->player_standings[k].pkind != Gm_PKind_NA &&
                !(me->is_teams == 1 && me->player_standings[k].team == p->team)) {
                kos += p->kills[k];
            }
        }
    }
    if (kos == 0) {
        return;
    }
    for (i = 0; i < 4; i++) {
        R.pose[i] = played(i) && lost(i) ? GET_JOBJ(mu_results_display.gobjs[i]) : NULL;
    }
    pose_move(1);
}

/* fn_80178BB4, before the panels and their texts are made: with the highlights, or as always. */
void mu_results_panels(void)
{
    R.on = 0;
    if (!places()) {
        return;
    }
    R.state = mu_results_host_step(&R.reel);
    if (R.state == MU_REEL_NONE) {
        return;
    }
    R.canvas = HSD_SisLib_803A611C(0, lbl_8046DBE8.x18, 9, 0xD, 0, TEXT_LINK, 0, 0x13);
    R.on = 1;
    lbl_8046DBE8.num_pages = PAGES;
}

/* The tags' icons take their opacity from the picture alone: from the material too, so they fade with their caption. */
static void icon_fades(HSD_JObj* plate)
{
    HSD_DObj* d;
    for (d = plate->u.dobj; d != NULL; d = d->next) {
        HSD_TObj* t = d->mobj->tobj;
        if (t != NULL && tobj_alphamap(t) == TEX_ALPHAMAP_BLEND) {
            t->flags = (t->flags & ~TEX_ALPHAMAP_MASK) | TEX_ALPHAMAP_MODULATE;
            HSD_MObjCompileTev(d->mobj);
        }
    }
}

/* The same function, with everything made. */
void mu_results_made(void)
{
    static const u8 tables[4] = { 0x0C, 0x10, 0x11, 0x15 };
    static const u8 tags[3] = { 0x16, 0x12, 0x0D };   /* what the KO time's row is called: by time, stock and coin */
    HSD_GObj* gobj;
    int i;
    if (!R.on) {
        return;
    }
    R.root = GET_JOBJ(lbl_8046DBE8.x18);
    for (i = 0; i < 4; i++) {
        R.table[i] = joint(tables[i]);
        R.column[i] = joint(0x20 + 8 * i);
        R.lines[i] = joint(0x22 + 8 * i);
        icon_fades(lbl_8046DBE8.player_data[i].jobjs[7]);
        if (lbl_8046DBE8.player_data[i].ko_count != NULL) {
            lbl_8046DBE8.player_data[i].ko_count->hidden = 1;
        }
    }
    R.arrows = joint(0x6A);
    R.portraits = joint(0x41);
    R.frame = picture(joint(0x1E), 0);
    R.kod = picture(joint(0x12), 1);
    R.tag = picture(joint(tags[lbl_8046DBE8.x94->match_kind]), 1);
    glyphs();
    /* In the panel's own camera, over its texts. */
    gobj = GObj_Create(0xE, 0xF, 0);
    if (gobj == NULL || R.frame == NULL || R.kod == NULL) {
        OSReport("results: no card for the highlights\n");
        R.on = 0;
        return;
    }
    GObj_SetupGXLink(gobj, layer_draw, 14, 1);
}

/* ---- the highlights' card: outside edges ---- */
typedef struct Box { f32 x0, y0, x1, y1; } Box;

static Box window_box(void)
{
    const f32 u = soft(R.big / (f32) BIG_FRAMES);
    Box b;
    b.x0 = mix(188.0f, 60.0f, u);
    b.x1 = mix(454.0f, 580.0f, u);
    b.y1 = mix(392.0f, 444.0f, u);
    b.y0 = b.y1 - 22.0f - (b.x1 - b.x0 - 18.0f) * 0.75f;
    return b;
}

static int gone(void) { return R.state == MU_REEL_NONE; }   /* the host couldn't load it after all: no card */

static int toward(int now, int on)
{
    now += on ? 1 : -1;
    return now < 0 ? 0 : now > TAB_FRAMES ? TAB_FRAMES : now;
}

/* What a controller holds, for the tabs. */
static unsigned int holds(const HSD_PadStatus* p)
{
    const f32 far = 0.55f;
    return (p->button & 0xFFFF) | (p->nml_stickX < -far ? MU_REEL_LEFT : 0) | (p->nml_stickX > far ? MU_REEL_RIGHT : 0) |
           (p->nml_stickY < -far ? MU_REEL_DOWN : 0) | (p->nml_stickY > far ? MU_REEL_UP : 0) |
           (p->nml_subStickX < -far ? MU_REEL_C_LEFT : 0) | (p->nml_subStickX > far ? MU_REEL_C_RIGHT : 0) |
           (p->nml_subStickY < -far ? MU_REEL_C_DOWN : 0) | (p->nml_subStickY > far ? MU_REEL_C_UP : 0);
}

/* fn_80179350, before the screen reads the controllers: Y and B, and the reel's next frame. */
void mu_results_frame(void)
{
    int i, y = 0, b = 0;
    unsigned int held = 0;
    Box w;
    if (R.opened && !R.on && lbl_8046DBE8.x1 < 1 && R.state != MU_REEL_NONE) {   /* the pose */
        R.state = mu_results_host_step(&R.reel);
        if (R.state == MU_REEL_NONE) {
            pose_move(0);
        }
    }
    if (!R.on) {
        return;
    }
    if (R.counted == 0) {
        R.counted = mu_results_host_stats(R.stats);
    }
    R.t++;
    if (R.up < 24) {
        R.up++;
    }
    for (i = 0; i < 4; i++) {
        if (HSD_PadCopyStatus[i].err == 0) {
            y |= HSD_PadCopyStatus[i].trigger & PAD_BUTTON_Y;
            b |= HSD_PadCopyStatus[i].trigger & PAD_BUTTON_B;
            held |= holds(&HSD_PadCopyStatus[i]);
        }
        HSD_PadCopyStatus[i].trigger &= ~PAD_BUTTON_Y;
        if (R.want_big) {   /* the lists wait behind it; START still says READY */
            HSD_PadCopyStatus[i].trigger &= PAD_BUTTON_START;
            HSD_PadCopyStatus[i].nml_stickY = 0.0f;
        }
    }
    /* Open, B is the tab's: the host says when it leaves the window. */
    b = b && R.state != MU_REEL_READY;
    if (R.reel.flags & MU_REEL_BACK) {
        b = 1;
    }
    if (R.up >= 16 && !gone() && (y || (R.want_big && b))) {
        R.want_big ^= 1;
        fn_80174380();   /* the lists' page sound */
    }
    if (gone()) {
        R.want_big = 0;
    }
    R.big += R.want_big ? 1 : -1;
    R.big = R.big < 0 ? 0 : R.big > BIG_FRAMES ? BIG_FRAMES : R.big;
    w = window_box();
    R.reel.play = R.up >= 16 && R.state == MU_REEL_READY;
    R.reel.x0 = w.x0 + 9.0f;
    R.reel.x1 = w.x1 - 9.0f;
    R.reel.y0 = w.y0 + 9.0f;
    R.reel.y1 = w.y0 + 9.0f + (w.x1 - w.x0 - 18.0f) * 0.75f;
    if (R.reel.play && R.pic < 14) {
        R.pic++;
    }
    R.timeline = toward(R.timeline, R.want_big && R.reel.tab == 1);
    R.page = toward(R.page, R.want_big && R.reel.tab == 2);
    R.reel.timeline = R.timeline / (f32) TAB_FRAMES;
    R.reel.page = R.page / (f32) TAB_FRAMES;
    {   /* the reel goes in the first half of another tab's coming */
        const f32 away = 2.0f * (R.reel.timeline > R.reel.page ? R.reel.timeline : R.reel.page);
        R.reel.alpha = soft(R.pic / 14.0f) * (away < 1.0f ? 1.0f - away : 0.0f);
    }
    R.reel.big = R.want_big;
    R.reel.held = held;
    R.reel.stay = gm_GetCurrentGameMode() == GM_TOURNAMENT || mu_online_active();
    R.reel.card = DP(R.frame->image_ptr);
    R.reel.card_width = R.frame->width;
    R.reel.card_height = R.frame->height;
    R.reel.card_format = R.frame->format;
    R.reel.flags = 0;
    R.state = mu_results_host_step(&R.reel);
    if (R.state != MU_REEL_READY) {
        R.pic = 0;
    }
    if (!R.leaving && (R.reel.flags & MU_REEL_PRACTISE)) {
        R.leaving = mu_lab_part_from_results();
    }
}

/* ---- drawing ---- */
static HSD_CObj* cam;
static Vec3 origin, unit;       /* where 0 0 0 lands on the picture, and a unit's size there */

static Vec3 seen(const Vec3* p)
{
    Vec3 s;
    lbVector_WorldToScreen(cam, p, &s, 0);
    return s;
}

static Vec3 joint_seen(HSD_JObj* j)
{
    Vec3 p;
    lb_8000B1CC(j, NULL, &p);
    return seen(&p);
}

/* What is drawn next, moved and scaled: a pixel x, y goes to ox + x sx, oy + y sy. */
static void view(f32 ox, f32 oy, f32 sx, f32 sy)
{
    GXSetViewport(ox, oy, 640.0f * sx, 480.0f * sy, 0.0f, 1.0f);
}
static void view_all(void) { view(0.0f, 0.0f, 1.0f, 1.0f); }

/* A joint and everything under it, see-through parts too, under the view as it is now. */
static void part(HSD_JObj* j, f32 alpha)
{
    if (alpha <= 0.002f) {
        return;
    }
    mu_alpha_scale = alpha > 1.0f ? 1.0f : alpha;
    HSD_JObjDispAll(j, NULL, HSD_TRSP_OPA | HSD_TRSP_XLU | HSD_TRSP_TEXEDGE, 0);
    HSD_CObjEndCurrent();
    _HSD_ZListClear();
    mu_alpha_scale = 1.0f;
}

/* ... scaled about the point p of the picture, which goes to x, y. */
static void part_at(HSD_JObj* j, Vec3 p, f32 x, f32 y, f32 s, f32 alpha)
{
    view(x - p.x * s, y - p.y * s, s, s);
    part(j, alpha);
}

static void flat_begin(void)
{
    Mtx m;
    view_all();
    HSD_StateSetZMode(GX_FALSE, GX_NEVER, GX_FALSE);
    HSD_CObjGetViewingMtx(cam, m);
    GXSetCurrentMtx(0);
    GXLoadPosMtxImm(m, 0);
    GXSetTexCoordGen2(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY, GX_DISABLE, GX_PTIDENTITY);
    HSD_StateSetNumChans(0);
    GXClearVtxDesc();
    GXSetCullMode(GX_CULL_NONE);
    GXSetNumTexGens(1);
    GXSetNumTevStages(1);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_RGBA6, 0);
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_POS_XYZ, GX_RGBA6, 0);
    GXSetVtxDesc(GX_VA_TEX0, GX_DIRECT);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
    GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
    GXSetAlphaCompare(GX_GREATER, 0, GX_AOP_OR, GX_GREATER, GX_NEVER);
    GXSetColorUpdate(GX_ENABLE);
    GXSetAlphaUpdate(GX_DISABLE);
    GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_FALSE, GX_TEVPREV);
    GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_FALSE, GX_TEVPREV);
}
static void flat_end(void) { HSD_StateInvalidate(-1); }

static void quad(f32 x0, f32 y0, f32 x1, f32 y1, f32 u0, f32 v0, f32 u1, f32 v1)
{
    x0 = (x0 - origin.x) / unit.x;
    x1 = (x1 - origin.x) / unit.x;
    y0 = (origin.y - y0) / unit.y;
    y1 = (origin.y - y1) / unit.y;
    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    GXPosition3f32(x0, y0, 0.0f);
    GXTexCoord2f32(u0, v0);
    GXPosition3f32(x1, y0, 0.0f);
    GXTexCoord2f32(u1, v0);
    GXPosition3f32(x1, y1, 0.0f);
    GXTexCoord2f32(u1, v1);
    GXPosition3f32(x0, y1, 0.0f);
    GXTexCoord2f32(u0, v1);
    GXEnd();
}

static u8 byte(f32 a) { return a <= 0.0f ? 0 : a >= 1.0f ? 255 : (u8) (a * 255.0f + 0.5f); }

static void color(f32 r, f32 g, f32 b, f32 a)
{
    GXColor c;
    c.r = byte(r);
    c.g = byte(g);
    c.b = byte(b);
    c.a = byte(a);
    GXSetTevColor(GX_TEVREG0, c);
}

static void plain(f32 x0, f32 y0, f32 x1, f32 y1, f32 grey, f32 alpha)
{
    if (alpha <= 0.002f || y1 <= y0) {
        return;
    }
    color(grey, grey, grey, alpha);
    GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_C0);
    GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_A0);
    quad(x0, y0, x1, y1, 0.0f, 0.0f, 1.0f, 1.0f);
}

static void textured(HSD_ImageDesc* im)
{
    GXTexObj tex;
    GXInitTexObj(&tex, DP(im->image_ptr), im->width, im->height, im->format, GX_CLAMP, GX_CLAMP, GX_FALSE);
    GXLoadTexObj(&tex, GX_TEXMAP0);
    GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_TEXC, GX_CC_C0, GX_CC_ZERO);
    GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_TEXA, GX_CA_A0, GX_CA_ZERO);
}

/* The player card's frame at any size: its corners kept, its middles stretched. */
static void frame_in(Box b, f32 red, f32 green, f32 blue, f32 alpha)
{
    const f32 c = 33.0f, t = 14.5f, f = 17.3f;
    const f32 xs[4] = { b.x0, b.x0 + c, b.x1 - c, b.x1 }, us[4] = { 0.0f, 1.0f, 1.0f, 0.0f };
    int i;
    textured(R.frame);
    color(red, green, blue, alpha);
    for (i = 0; i < 3; i++) {
        quad(xs[i], b.y0, xs[i + 1], b.y0 + t, us[i], 0.0f, us[i + 1], 0.469f);
        quad(xs[i], b.y0 + t, xs[i + 1], b.y1 - f, us[i], 0.469f, us[i + 1], 0.5f);
        quad(xs[i], b.y1 - f, xs[i + 1], b.y1, us[i], 0.5f, us[i + 1], 1.0f);
    }
}

static void frame(Box b, f32 alpha) { frame_in(b, 0.62f, 0.62f, 0.66f, alpha); }

static void word(HSD_ImageDesc* im, f32 x0, f32 y0, f32 x1, f32 y1, f32 alpha)
{
    if (im == NULL || alpha <= 0.002f) {
        return;
    }
    textured(im);
    color(1.0f, 1.0f, 1.0f, alpha);
    quad(x0, y0, x1, y1, 0.0f, 0.0f, 1.0f, 1.0f);
}

static f32 letters_width(const char* p)   /* at size 1 */
{
    f32 wide = 0.0f;
    for (; *p != 0; p++) {
        const u16 g = R.glyph[*p & 127];
        wide += g == NONE ? 16.0f : 34 - HSD_SisLib_8040CB00[g].left - HSD_SisLib_8040CB00[g].right;
    }
    return wide;
}

/* The game's letters, their own shape stretched: from x (align 0), centred on it (1) or ending at it (2); y their middle;
 * sx, sy: 1 is 32 pixels. The color is set by the caller, after letters_begin. */
static void letters_begin(void)
{
    GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_C0);
    GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_TEXA, GX_CA_A0, GX_CA_ZERO);
}

static void letters_at(const char* p, f32 x, f32 y, f32 sx, f32 sy, int align)
{
    x -= letters_width(p) * sx * 0.5f * align;
    for (; *p != 0; p++) {
        const u16 g = R.glyph[*p & 127];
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

static void letters(const char* s, f32 x, f32 y, f32 size, int align, f32 grey, f32 alpha)
{
    if (alpha <= 0.002f) {
        return;
    }
    letters_begin();
    color(grey, grey, grey + 0.04f, alpha);
    letters_at(s, x, y, size, size, align);
}

static void whole_scissor(void) { GXSetScissor(0, 0, 640, 480); }

static void text(HSD_Text* t, f32 alpha)
{
    if (t == NULL || alpha <= 0.002f) {
        return;
    }
    mu_alpha_scale = alpha > 1.0f ? 1.0f : alpha;
    HSD_SisLib_803A84BC(t->entity, 2);
    mu_alpha_scale = 1.0f;
    HSD_StateInvalidate(-1);
    whole_scissor();
}

/* ---- the panel without what stands elsewhere now ---- */
#define DRAWN (7u << 28 | 7u << 18)   /* the passes a joint's children and its own shapes are drawn in */

int mu_results_draw_panel(HSD_GObj* gobj, unsigned int trsp)
{
    HSD_JObj* skip[32];
    u32 kept[32];
    int i, n = 0;
    if (!R.on || R.root != GET_JOBJ(gobj)) {
        return 0;
    }
    for (i = 0; i < 4; i++) {
        const struct ResultsPlayerData* p = &lbl_8046DBE8.player_data[i];
        skip[n++] = R.table[i];
        skip[n++] = p->jobjs[1];
        skip[n++] = p->jobjs[3];
        skip[n++] = p->jobjs[4];
        skip[n++] = p->jobjs[6];
        skip[n++] = p->jobjs[7];
    }
    skip[n++] = R.arrows;
    skip[n++] = R.portraits;
    for (i = 0; i < n; i++) {
        kept[i] = skip[i]->flags;
        skip[i]->flags &= ~DRAWN;
    }
    HSD_JObjDispAll(R.root, NULL, trsp, 0);
    for (i = n - 1; i >= 0; i--) {
        skip[i]->flags = kept[i];
    }
    return 1;
}

/* ---- the cards ---- */
/* The card lies on its other side: READY. */
static int turned(int n)
{
    const struct ResultsPlayerData* p = &lbl_8046DBE8.player_data[n];
    return end()->player_standings[n].pkind == Gm_PKind_Human && lbl_8046DBE8.x0_23 != 0 && p->x0_0;
}

/* A player's tag and when they were KO'd: the plate's middle, the word's, the time's. */
static void label(int n, f32 px, f32 py, f32 kx, f32 ky, f32 alpha)
{
    const struct ResultsPlayerData* p = &lbl_8046DBE8.player_data[n];
    if (alpha <= 0.002f) {
        return;
    }
    part_at(p->jobjs[7], joint_seen(p->jobjs[7]), px, py, 0.8f, alpha);
    flat_begin();
    word(R.tag, kx - 17.0f, ky - 6.0f, kx + 17.0f, ky + 7.6f, alpha);
    flat_end();
    if (p->ko_time != NULL) {   /* vanilla's own number, small */
        Vec3 at;
        const f32 sx = 0.36f, sy = 0.57f;
        at.x = p->ko_time->pos_x;
        at.y = -p->ko_time->pos_y;
        at.z = p->ko_time->pos_z;
        at = seen(&at);
        view(kx + 33.5f - at.x * sx, ky - 4.0f - at.y * sy, sx, sy);
        text(p->ko_time, alpha);
    }
}

/* How far the card has grown to show its list, 0 to 1 (its height bone, moved by the screen's own animation). */
static f32 opened(int n)
{
    const f32 u = (HSD_JObjGetTranslationY(R.column[n]) + 7.0f) / 13.5f;
    return u < 0.0f ? 0.0f : u > 1.0f ? 1.0f : u;
}

/* ---- Slippi's statistics, in the cards' lists ---- */
enum {
    ROW_OFFENSE, ROW_KILLS, ROW_DAMAGE, ROW_CONVERSIONS, ROW_PER_KILL, ROW_PER_OPENING,
    ROW_GENERAL, ROW_INPUTS, ROW_DIGITAL, ROW_L_CANCELS,
    ROW_NEUTRAL, ROW_NEUTRAL_WINS, ROW_COUNTER_HITS, ROW_GOOD_TRADES,
    ROW_ACTIONS, ROW_ROLLS, ROW_AIR_DODGES, ROW_SPOT_DODGES, ROW_WAVEDASHES, ROW_WAVELANDS, ROW_DASH_DANCES, ROW_LEDGE_GRABS,
    ROWS
};
static const char* const row_name[ROWS] = {
    "Offense", "Kills", "Damage done", "Conversion rate", "Openings/kill", "Damage/opening",
    "General", "Inputs/minute", "Digital/minute", "L-cancels",
    "Neutral", "Neutral wins", "Counter hits", "Beneficial trades",
    "Actions", "Rolls", "Air dodges", "Spot dodges", "Wavedashes", "Wavelands", "Dash dances", "Ledge grabs",
};
static const u8 page_row[PAGES + 1] = { ROW_OFFENSE, ROW_NEUTRAL, ROWS };

static int heading(int row) { return row == ROW_OFFENSE || row == ROW_GENERAL || row == ROW_NEUTRAL || row == ROW_ACTIONS; }

static void row_value(int row, const MuResultsStats* s, char* out)
{
    int count = -1;
    strcpy(out, "-");
    if (R.counted != 1) {
        return;
    }
    switch (row) {
    case ROW_KILLS: count = s->kills; break;
    case ROW_DAMAGE: sprintf(out, "%.1f%%", s->damage); break;
    case ROW_CONVERSIONS: if (s->openings) sprintf(out, "%.1f%%", 100.0f * s->conversions / s->openings); break;
    case ROW_PER_KILL: if (s->kills) sprintf(out, "%.1f", (f32) s->openings / s->kills); break;
    case ROW_PER_OPENING: if (s->openings) sprintf(out, "%.1f", s->damage / s->openings); break;
    case ROW_INPUTS: sprintf(out, "%.1f", s->inputs); break;
    case ROW_DIGITAL: sprintf(out, "%.1f", s->digital); break;
    case ROW_L_CANCELS:
        if (s->l_cancels + s->l_cancels_missed) sprintf(out, "%.1f%%", 100.0f * s->l_cancels / (s->l_cancels + s->l_cancels_missed));
        break;
    case ROW_NEUTRAL_WINS: count = s->neutral_wins; break;
    case ROW_COUNTER_HITS: count = s->counter_hits; break;
    case ROW_GOOD_TRADES: count = s->good_trades; break;
    case ROW_ROLLS: count = s->rolls; break;
    case ROW_AIR_DODGES: count = s->air_dodges; break;
    case ROW_SPOT_DODGES: count = s->spot_dodges; break;
    case ROW_WAVEDASHES: count = s->wavedashes; break;
    case ROW_WAVELANDS: count = s->wavelands; break;
    case ROW_DASH_DANCES: count = s->dash_dances; break;
    case ROW_LEDGE_GRABS: count = s->ledge_grabs; break;
    }
    if (count >= 0) {
        sprintf(out, "%d", count);
    }
}

static int list_rows(int page) { return page < PAGES ? page_row[page + 1] - page_row[page] : 0; }
static int list_lines(void) { return R.corners ? CORNER_LINES : SIDE_LINES; }

int mu_results_scroll_max(int slot, int max)
{
    return R.on ? list_rows(lbl_8046DBE8.player_data[slot].page) - list_lines() : max;
}

int mu_results_list(int slot)
{
    struct ResultsPlayerData* p = &lbl_8046DBE8.player_data[slot];
    if (!R.on) {
        return 0;
    }
    p->x0_1 = p->scroll_offset > 0.0f;   /* the arrows */
    p->x0_2 = p->scroll_offset < (f32) mu_results_scroll_max(slot, 0);
    p->x0_3 = p->page != 0;
    p->x0_4 = p->page < PAGES - 1;
    return 1;
}

/* A list is up: once the cards have grown, until READY. */
static int listed(int n) { return lbl_8046DBE8.x0_23 == 2 && !turned(n); }

/* The player's page in x0..x1, its first line's top at `top`, the lines `step` apart, in the window top..bottom. */
static void statistics(int n, f32 x0, f32 x1, f32 top, f32 bottom, f32 step, f32 sx, f32 sy)
{
    const struct ResultsPlayerData* p = &lbl_8046DBE8.player_data[n];
    const int first = (int) p->scroll_offset, rows = list_rows(p->page);
    int i;
    flat_begin();
    GXSetScissor(0, (u32) top, 640, (u32) (bottom - top));
    letters_begin();
    for (i = first; i < rows && top + step * (i - p->scroll_offset) < bottom; i++) {
        const int row = page_row[p->page] + i;
        const f32 y = top + step * (i - p->scroll_offset + 0.5f);
        f32 wide, room = x1 - x0;
        if (!heading(row)) {
            char value[24];
            row_value(row, &R.stats[n], value);
            color(1.0f, 1.0f, 1.0f, 1.0f);
            letters_at(value, x1, y, sx, sy, 2);
            room -= letters_width(value) * sx + 5.0f;
            color(0.8f, 0.8f, 0.86f, 1.0f);
        } else {
            color(1.0f, 0.82f, 0.3f, 1.0f);
        }
        wide = letters_width(row_name[row]) * sx;   /* a long name is squeezed, as the game's are */
        letters_at(row_name[row], x0, y, wide > room ? sx * room / wide : sx, sy, 0);
    }
    flat_end();
    whole_scissor();
}

static f32 shift(HSD_JObj* from, HSD_JObj* to) { return joint_seen(to).x - joint_seen(from).x; }

/* Two players: vanilla's card, in the first column or the last. */
static void side_card(int n)
{
    static const u8 parts[] = { 1, 0, 4, 6, 8, 9 };
    struct ResultsPlayerData *p = &lbl_8046DBE8.player_data[n], *q = &lbl_8046DBE8.player_data[R.place[n]];
    const f32 u = opened(n), on = soft((R.up - 12) / 10.0f), x = joint_seen(q->jobjs[1]).x - CARD_W / 2;
    int i;
    for (i = 0; i < (int) sizeof parts; i++) {
        view(shift(p->jobjs[parts[i]], q->jobjs[parts[i]]), 0.0f, 1.0f, 1.0f);
        part(p->jobjs[parts[i]], 1.0f);
    }
    if (listed(n)) {
        const f32 top = (f32) ((u32) seen(&p->stats_position).y & 0xFFFC), foot = (f32) ((u32) joint_seen(p->jobjs[0xD]).y & 0xFFDC);
        statistics(n, x + 11.0f, x + CARD_W - 11.0f, top, foot, (foot - top) / SIDE_LINES, 0.42f, 0.42f);
    }
    label(n, x + 27.0f, u < 0.5f ? 403.5f : 152.0f, x + 82.0f, u < 0.5f ? 403.5f : 152.0f, on * (u < 0.5f ? 1.0f - 2.0f * u : 2.0f * u - 1.0f));
}

/* Three and four: a card in its corner. */
static void corner_card(int n)
{
    struct ResultsPlayerData *p = &lbl_8046DBE8.player_data[n], *q = &lbl_8046DBE8.player_data[R.place[n]];
    const f32 base = n < 2 ? TOP_BOTTOM : 426.0f, dy = base - VANILLA_BOTTOM, a = n < 2 ? soft((R.up - 1) / 7.0f) : 1.0f;
    const f32 x = joint_seen(q->jobjs[1]).x - CARD_W / 2;
    f32 u, y0, s, from_x;
    if (!played(n)) {
        view(shift(p->jobjs[3], q->jobjs[3]), dy, 1.0f, 1.0f);
        part(p->jobjs[3], a);
        return;
    }
    u = opened(n);
    y0 = base - mix(WAIT_H, OPEN_H, u);
    from_x = joint_seen(p->jobjs[1]).x - CARD_W / 2;
    view(shift(p->jobjs[1], q->jobjs[1]), dy, 1.0f, 1.0f);
    {   /* it grows only a little here: the bone goes less far while the card is drawn */
        const f32 y = HSD_JObjGetTranslationY(R.column[n]);
        const u32 lines = R.lines[n]->flags;
        R.lines[n]->flags &= ~(7u << 18);   /* its list has its own, below */
        if (y > -7.0f) {
            HSD_JObjSetTranslateY(R.column[n], -7.0f + (y + 7.0f) * ((OPEN_H - WAIT_H) / 130.5f));
        }
        part(p->jobjs[1], a);
        if (y > -7.0f) {
            HSD_JObjSetTranslateY(R.column[n], y);
        }
        R.lines[n]->flags = lines;
    }
    /* The portrait, the place and its crown: the header, small over an open list. (They go up with vanilla's tall card.) */
    s = mix(1.0f, 0.42f, u);
    {
        const f32 at = joint_seen(p->jobjs[0]).y;
        if (u <= 0.0f) {
            R.rest[n] = at;
        }
        view(x + 5.0f * u - from_x * s, y0 + 5.0f * u - (VANILLA_BOTTOM - WAIT_H + at - R.rest[n]) * s, s, s);
    }
    part(p->jobjs[0], 1.0f);
    part(p->jobjs[4], 1.0f);
    if (lbl_8046DBE8.x0_23 != 0) {
        const Vec3 r = joint_seen(p->jobjs[6]);
        view(x + CARD_W / 2 - r.x, y0 + 65.0f - r.y, 1.0f, 1.0f);
        part(p->jobjs[6], 1.0f);
    }
    if (turned(n)) {
        return;
    }
    if (listed(n)) {
        const f32 top = y0 + VIEW_TOP;
        flat_begin();
        plain(x + 8.0f, top - 2.0f, x + CARD_W - 8.0f, top - 0.8f, 0.6f, 1.0f);
        plain(x + 8.0f, top + VIEW_H, x + CARD_W - 8.0f, top + VIEW_H + 1.2f, 0.6f, 1.0f);
        flat_end();
        statistics(n, x + 11.0f, x + CARD_W - 11.0f, top, top + VIEW_H, ROW, 0.42f, 0.44f);
        part_at(p->jobjs[8], joint_seen(p->jobjs[8]), x + CARD_W - 16.0f, top - 5.0f, 0.7f, 1.0f);
        part_at(p->jobjs[9], joint_seen(p->jobjs[9]), x + CARD_W - 16.0f, top + VIEW_H + 5.0f, 0.7f, 1.0f);
    }
    {
        const f32 on = soft((R.up - 12) / 10.0f);
        if (u < 0.5f) {
            label(n, x + 27.0f, y0 + 96.0f, x + 82.0f, y0 + 96.0f, on * (1.0f - 2.0f * u));
        } else {
            label(n, x + 104.0f, y0 + 13.0f, x + 84.0f, y0 + 28.0f, on * (2.0f * u - 1.0f));
        }
    }
}

/* ---- the highlights ---- */
/* A button's picture: BUTTON_SIZE pixels across for 23 of the screen's, I4, tiles of 8 x 8. */
#define BUTTON_SIZE 64
#define BUTTON_WIDE 23.0f
enum { BTN_A, BTN_B, BTN_X, BTN_Y, BTN_Z, BTN_L, BTN_R, BTN_C, BTNS };
static const struct { char letter; u8 white; f32 wide, r, g, b; } button_look[BTNS] = {
    { 'A', 1, 15.0f, 0.16f, 0.67f, 0.47f }, { 'B', 1, 14.0f, 0.78f, 0.2f, 0.24f }, { 'X', 0, 16.0f, 0.7f, 0.7f, 0.74f },
    { 'Y', 0, 22.0f, 0.7f, 0.7f, 0.74f },   { 'Z', 1, 21.0f, 0.33f, 0.31f, 0.88f }, { 'L', 0, 22.0f, 0.55f, 0.55f, 0.59f },
    { 'R', 0, 22.0f, 0.55f, 0.55f, 0.59f }, { 'C', 0, 15.0f, 0.92f, 0.76f, 0.16f },
};
static u8 button_picture[BTNS][BUTTON_SIZE * BUTTON_SIZE / 2];

static f32 length(f32 x, f32 y) { return __builtin_sqrtf(x * x + y * y); }

/* The bean lying round a point below its middle (X and Y, over the A button): how far inside it, in its pixels. */
static f32 bean(f32 across, f32 up)
{
    const f32 ex = 15.0f, ey = 16.1f, ax = across < 0.0f ? -across : across;
    f32 away;
    if (ax * ey <= up * ex) {   /* beside the bend: how far off its middle line; past its ends: how far from them */
        away = length(across, up) - 22.0f;
        away = away < 0.0f ? -away : away;
    } else {
        away = length(ax - ex, up - ey);
    }
    return 16.0f - away;
}

static f32 button_inside(int b, f32 x, f32 y)   /* from the picture's middle, down positive */
{
    const f32 k = BUTTON_SIZE / BUTTON_WIDE;
    f32 q, u;
    switch (b) {
    case BTN_Y: return bean(x, 18.0f - y);
    case BTN_X: return bean(y, x + 18.0f);
    case BTN_Z:   /* a bar with round ends */
        q = (x < 0.0f ? -x : x) - (10.5f - 5.5f) * k;
        return 5.5f * k - length(q > 0.0f ? q : 0.0f, y);
    case BTN_L:
    case BTN_R:   /* a shoulder: round above, flat below */
        u = 6.0f * k - y;
        q = (1.0f - length(x / (11.0f * k), u / (12.5f * k))) * 11.0f * k;
        return q < u ? q : u;
    default: return button_look[b].wide * 0.5f * k - length(x, y);
    }
}

static void button_make(int b)
{
    int x, y;
    for (y = 0; y < BUTTON_SIZE; y++) {
        for (x = 0; x < BUTTON_SIZE; x++) {   /* its edge soft over three of its pixels, one of the screen's */
            f32 in = button_inside(b, x + 0.5f - BUTTON_SIZE / 2, y + 0.5f - BUTTON_SIZE / 2);
            in = in < 0.0f ? 0.0f : in > 3.0f ? 1.0f : in / 3.0f;
            button_picture[b][(y / 8 * (BUTTON_SIZE / 8) + x / 8) * 32 + y % 8 * 4 + x % 8 / 2] |= (u8) (in * 15.0f + 0.5f) << (x & 1 ? 0 : 4);
        }
    }
}

/* A button, its left end at x and its middle at y, `s` times its size. */
static void button(int b, f32 x, f32 y, f32 s, f32 alpha)
{
    static u8 made[BTNS];
    const f32 mid = x + button_look[b].wide * s * 0.5f, h = BUTTON_WIDE * s * 0.5f, ink = button_look[b].white ? 1.0f : 0.08f;
    const char letter[2] = { button_look[b].letter, 0 };
    GXTexObj tex;
    if (!made[b]) {
        button_make(b);
        made[b] = 1;
    }
    letters_begin();
    GXInitTexObj(&tex, button_picture[b], BUTTON_SIZE, BUTTON_SIZE, GX_TF_I4, GX_CLAMP, GX_CLAMP, GX_FALSE);
    GXLoadTexObj(&tex, GX_TEXMAP0);
    color(button_look[b].r, button_look[b].g, button_look[b].b, alpha);
    quad(mid - h, y - h, mid + h, y + h, 0.0f, 0.0f, 1.0f, 1.0f);
    color(ink, ink, ink + 0.02f, alpha);
    letters_at(letter, mid, y + (b == BTN_Y ? -0.6f : b == BTN_L || b == BTN_R ? 0.6f : 0.0f) * s, (b == BTN_Y ? 0.4f : 0.375f) * s,
               (b == BTN_Y ? 0.34f : 0.375f) * s, 1);
}

/* [Y] and what it does, its middle at x. */
static void y_hint(const char* s, f32 x, f32 y, f32 alpha)
{
    const f32 size = 0.46f, w = 23.0f, left = x - (w + 5.0f + letters_width(s) * size) * 0.5f;
    if (alpha <= 0.002f) {
        return;
    }
    button(BTN_Y, left + 0.5f, y, 1.0f, alpha);
    letters(s, left + w + 5.0f, y, size, 0, 0.86f, alpha);
}

/* The big window's hints: a button (or two, or a direction's name) and what it does; the last at the row's right end. */
typedef struct Hint { signed char button, second; const char *way, *what; } Hint;
#define HINT_SIZE 0.406f

static f32 hint_draw(const Hint* h, f32 x, f32 y, f32 s, f32 alpha, int draw)   /* where it ends */
{
    const signed char b[2] = { h->button, h->second };
    int i;
    for (i = 0; i < 2; i++) {
        if (b[i] >= 0) {
            if (draw) {
                button(b[i], x, y, s, alpha);
            }
            x += (button_look[b[i]].wide + 2.0f) * s;
        }
    }
    if (h->way != NULL) {
        if (draw) {
            letters_begin();
            color(1.0f, 0.84f, 0.35f, alpha);
            letters_at(h->way, x, y, HINT_SIZE * s, HINT_SIZE * s, 0);
        }
        x += (letters_width(h->way) * HINT_SIZE + 5.0f) * s;
    }
    x += 2.0f * s;
    if (draw) {
        letters(h->what, x, y, HINT_SIZE * s, 0, 0.86f, alpha);
    }
    return x + letters_width(h->what) * HINT_SIZE * s;
}

static void hints(const Hint* list, int n, f32 x0, f32 x1, f32 y, f32 alpha)
{
    f32 all = 0.0f, s, gap, x = x0;
    int i;
    if (alpha <= 0.002f) {
        return;
    }
    for (i = 0; i < n; i++) {
        all += hint_draw(&list[i], 0.0f, y, 1.0f, 0.0f, 0);
    }
    s = (x1 - x0) / (all + 9.0f * (n - 1));   /* a long row is drawn smaller */
    s = s > 1.0f ? 1.0f : s;
    gap = n > 1 ? (x1 - x0 - all * s) / (n - 1) : 0.0f;
    gap = gap > 15.0f ? 15.0f : gap;
    for (i = 0; i < n - 1; i++) {
        x = hint_draw(&list[i], x, y, s, alpha, 1) + gap;
    }
    hint_draw(&list[n - 1], x1 - hint_draw(&list[n - 1], 0.0f, y, s, 0.0f, 0), y, s, alpha, 1);
}

static void tab_hints(f32 alpha)
{
    static const Hint back[] = { { BTN_Y, -1, NULL, "Back" } };
    static const Hint cut[] = {
        { BTN_L, BTN_R, NULL, "Start or end" }, { -1, -1, "Left Right", "Move it" }, { BTN_C, -1, NULL, "One frame" },
        { BTN_Z, -1, NULL, "Zoom" }, { BTN_A, -1, NULL, "Use it" }, { BTN_B, -1, NULL, "Cancel" },
    };
    const f32 v = 2.0f * R.reel.timeline - 1.0f, w = 2.0f * R.reel.page - 1.0f;
    const f32 h = 1.0f - 2.0f * (R.reel.timeline > R.reel.page ? R.reel.timeline : R.reel.page);
    if (alpha <= 0.0f) {
        return;
    }
    hints(back, 1, 64.0f, 576.0f, 456.0f, alpha * (h > w ? h : w));
    if (v > 0.0f && !(R.reel.flags & MU_REEL_USE)) {
        if (R.reel.flags & MU_REEL_CUT) {
            hints(cut, 6, 64.0f, 576.0f, 456.0f, alpha * v);
        } else {
            Hint t[] = {
                { BTN_A, -1, NULL, "Play" }, { -1, -1, "Up Down", "KOs, combos" }, { BTN_X, -1, NULL, "Cut out" },
                { BTN_Z, -1, NULL, "Zoom" }, { BTN_C, -1, NULL, "Frame, speed" }, { BTN_Y, -1, NULL, "Back" },
            };
            t[0].what = R.reel.flags & MU_REEL_PLAYING ? "Pause" : "Play";
            t[3].what = R.reel.flags & MU_REEL_SIMPLE ? "Detail" : R.reel.flags & MU_REEL_CLOSEST ? "Simple" : "Zoom";
            hints(t, 6, 64.0f, 576.0f, 456.0f, alpha * v);
        }
    }
}

/* The tabs: the card's own frame, the most of it behind the card, so that only their heads show; the open one in gold. */
static void tabs(f32 alpha)
{
    static const struct { const char* name; f32 x0, x1; } tab[3] = {
        { "Highlights", 88.0f, 214.0f }, { "Timeline", 220.0f, 334.0f }, { "View in replay manager", 336.0f, 556.0f },
    };
    int k;
    if (alpha <= 0.002f) {
        return;
    }
    for (k = 1; k <= 3; k++) {   /* the open one last, over its neighbours */
        const int i = (R.reel.tab + k) % 3, on = i == R.reel.tab;
        const Box b = { tab[i].x0, on ? 17.0f : 21.0f, tab[i].x1, on ? 81.0f : 85.0f };
        plain(b.x0 + 4.0f, b.y0 + 4.0f, b.x1 - 4.0f, 60.0f, 0.0f, alpha);
        if (on) {
            color(0.13f, 0.1f, 0.03f, alpha);
            quad(b.x0 + 4.0f, b.y0 + 4.0f, b.x1 - 4.0f, 60.0f, 0.0f, 0.0f, 1.0f, 1.0f);
            frame_in(b, 1.0f, 0.85f, 0.36f, alpha);
        } else {
            plain(b.x0 + 4.0f, b.y0 + 4.0f, b.x1 - 4.0f, 60.0f, 0.08f, alpha);
            frame_in(b, 0.42f, 0.42f, 0.46f, alpha);
        }
        letters_begin();
        if (on) {
            color(1.0f, 0.82f, 0.3f, alpha);
        } else {
            color(0.62f, 0.62f, 0.68f, alpha);
        }
        letters_at(tab[i].name, (b.x0 + b.x1) * 0.5f, on ? 35.0f : 37.0f, 0.46f, 0.46f, 1);
    }
    button(BTN_L, 62.0f, 35.0f, 1.0f, alpha);
    button(BTN_R, 559.0f, 35.0f, 1.0f, alpha);
}

static void caption(f32 cx, f32 y, f32 s, f32 alpha)   /* [icon P1] KO'd [icon P2]  0:17, or [icon P1] 5 hits [icon P2]  +49%  0:17 */
{
    const int combo = R.reel.hits > 0;
    const f32 far = R.reel.damage >= 100 ? 8.0f : 0.0f;
    const f32 left = cx - (combo ? 117.0f + far * 0.5f : 91.0f) * s;
    char time[16];
    if (alpha <= 0.002f) {
        return;
    }
    if (R.reel.by >= 0 && R.reel.by < 4) {
        HSD_JObj* j = lbl_8046DBE8.player_data[R.reel.by].jobjs[7];
        part_at(j, joint_seen(j), left + 11.0f * s, y, 0.92f * s, alpha);
    }
    if (R.reel.who >= 0 && R.reel.who < 4) {
        HSD_JObj* j = lbl_8046DBE8.player_data[R.reel.who].jobjs[7];
        part_at(j, joint_seen(j), left + (combo ? 117.0f : 109.0f) * s, y, 0.92f * s, alpha);
    }
    sprintf(time, "%d:%02d", R.reel.ko / 3600, R.reel.ko / 60 % 60);
    flat_begin();
    if (combo) {
        char what[16];
        f32 size = 0.44f * s, wide;
        sprintf(what, "%d hits", R.reel.hits);
        letters_begin();
        color(1.0f, 1.0f, 1.0f, alpha);
        wide = letters_width(what) * size;
        letters_at(what, left + 75.0f * s, y, wide > 44.0f * s ? size * 44.0f * s / wide : size, 0.46f * s, 1);
        sprintf(what, "+%d%%", R.reel.damage);
        color(1.0f, 214.0f / 255.0f, 90.0f / 255.0f, alpha);   /* the timeline's gold */
        letters_at(what, left + 161.0f * s, y, 0.46f * s, 0.46f * s, 0);
        letters(time, left + (209.0f + far) * s, y, 0.46f * s, 0, 1.0f, alpha);
    } else {
        word(R.kod, left + 56.0f * s, y - 6.4f * s, left + 92.0f * s, y + 8.2f * s, alpha);
        letters(time, left + 157.0f * s, y, 0.46f * s, 0, 1.0f, alpha);
    }
    flat_end();
}

static void highlights(void)
{
    const f32 u = soft(R.big / (f32) BIG_FRAMES);
    f32 a = 1.0f, hint;
    Box b = window_box();
    const Box pic = { b.x0 + 9.0f, b.y0 + 9.0f, b.x1 - 9.0f, b.y0 + 9.0f + (b.x1 - b.x0 - 18.0f) * 0.75f };
    const f32 away = R.reel.timeline + R.reel.page;
    f32 shown;
    if (R.up < 14) {   /* up with the other cards: from under the picture in 5 frames, to its height in 10 */
        const f32 down = (1.0f - soft(R.up / 7.0f)) * 60.0f;
        b.y0 = mix(b.y1 - 34.0f, b.y0, soft(R.up / 14.0f)) + down;
        b.y1 += down;
        a = soft((R.up - 3) / 8.0f);
    }
    shown = pic.y1 < b.y1 - 13.0f ? pic.y1 : b.y1 - 13.0f;
    flat_begin();
    plain(-10.0f, -10.0f, 650.0f, 490.0f, 0.0f, 0.88f * u);
    if (!gone()) {
        tabs(2.0f * u - 1.0f);
    }
    plain(b.x0 + 4.0f, b.y0 + 4.0f, b.x1 - 4.0f, b.y1 - 6.0f, 0.0f, 0.8f * a + 0.2f * a * u);
    frame(b, a);
    plain(pic.x0, b.y0 + 9.0f, pic.x1, shown, 0.0f, a * soft((R.up - 12) / 8.0f));
    if (away > 0.0f && u > 0.0f) {   /* another tab's inside is the host's: the card's whole room, black */
        plain(b.x0 + 9.0f, b.y0 + 9.0f, b.x1 - 9.0f, b.y1 - 15.0f, 0.0f, 2.0f * away);
        if (R.reel.page > 0.5f) {
            const Box page = { 141.0f, 57.0f, 499.0f, 343.0f };
            frame(page, (2.0f * R.reel.page - 1.0f) * u);
        }
    }
    if (R.pic == 0 && R.up >= 16 && R.state == MU_REEL_LOADING) {
        letters("Loading", (pic.x0 + pic.x1) / 2.0f, (pic.y0 + pic.y1) / 2.0f, 0.55f, 1, 1.0f,
                (0.55f + 0.35f * __builtin_sinf(R.t / 9.0f)) * soft((R.up - 14) / 10.0f));
    }
    hint = 0.85f * soft((R.up - 14) / 10.0f);
    if (!gone()) {
        y_hint("View replay", (b.x0 + b.x1) / 2.0f, b.y1 + 28.0f, hint * (1.0f - 3.0f * u));
        tab_hints(2.0f * u - 1.0f);
    }
    flat_end();
    if (R.pic != 0) {
        caption((b.x0 + b.x1) / 2.0f, b.y1 + 9.0f, mix(1.0f, 1.15f, u), R.reel.alpha * R.reel.bright * a);
    }
}

static void layer_draw(HSD_GObj* gobj, intptr_t pass)
{
    static const Vec3 zero = { 0.0f, 0.0f, 0.0f }, one = { 1.0f, 1.0f, 0.0f };
    int n;
    (void) gobj;
    if (pass != 2 || !R.on || R.up == 0) {
        return;
    }
    cam = HSD_CObjGetCurrent();
    HSD_CObjEndCurrent();   /* the panel's see-through parts, before the views change */
    origin = seen(&zero);
    unit = seen(&one);
    unit.x -= origin.x;
    unit.y = origin.y - unit.y;
    for (n = 0; n < 4; n++) {
        if (R.corners) {
            corner_card(n);
        } else if (played(n)) {
            side_card(n);
        }
    }
    if (!gone()) {
        highlights();
    }
    view_all();
    whole_scissor();
    HSD_StateInvalidate(-1);
}
