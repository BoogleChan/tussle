/* The contest's own stage (docs/stadium-mode-2026-12-22.md): Tournament's page as a place to move about in, with Break
 * the Targets' targets, while a wheel turns or while the host sets the contest up. It is a match like any other - the
 * game's fighters, items and collision - without a clock, stocks or display; fighters don't hit each other. Break the
 * Targets' first stage lends it its file (the targets, the lights); its models are never made, and its lines are ours:
 * the page's frame, solid all round with the title's plate hanging into it, the ledges, and the wheel's top, a platform.
 *
 * Places are the page's pixels (mu_contest_kit.h). The camera stands still, a fighter as large as the mockup has them.
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include <string.h>
#include <melee/cm/camera.h>
#include <melee/ft/ftlib.h>
#include <melee/gm/forward.h>
#include <melee/gm/gm_1601.h>
#include <melee/gm/gm_1A3F.h>
#include <melee/gm/gm_1B03.h>
#include <melee/gm/gmmain_lib.h>
#include <melee/gm/gmvs.h>
#include <melee/gm/types.h>
#include <melee/gr/ground.h>
#include <melee/gr/inlines.h>
#include <melee/gr/types.h>
#include <melee/if/ifall.h>
#include <melee/it/inlines.h>
#include <melee/it/item.h>
#include <melee/it/itzako.h>
#include <melee/it/types.h>
#include <melee/mp/types.h>
#include <melee/pl/player.h>
#include <mu_native.h>
#include <sysdolphin/baselib/fog.h>
#include <sysdolphin/baselib/gobj.h>
#include <sysdolphin/baselib/gobjgxlink.h>
#include <sysdolphin/baselib/gobjplink.h>
#include <sysdolphin/baselib/gobjproc.h>
#include <sysdolphin/baselib/jobj.h>
#include <sysdolphin/baselib/random.h>
#include "mu_contest_kit.h"
#include "mu_contest_net.h"
#include "mu_contest_screens.h"

/* Pixels to the stage's units. A match's picture is a little wider than high for the same length (its camera's aspect,
 * 1.2173 for a 4:3 screen), so across and up differ; on the page both come out where they are asked for. */
#define UNIT 3.1f
#define ACROSS (UNIT * (4.0f / 3.0f) / 1.2173333f)
#define WX(px) (((px) - 320.0f) / ACROSS)
#define WY(px) ((240.0f - (px)) / UNIT)
#define FOV 25.0f
#define AWAY 349.23f                  /* 480 pixels high at FOV: 240 / UNIT / tan(FOV / 2) */

#define N MU_CONTEST_PLAYERS
#define MARKS 5
#define SPOTS 15

static struct {
    int on, wheel;                    /* a match of ours; the wheel's box is on it */
    int soon;
    struct { Item_GObj* item; Vec3 pos; int spot, t; f32 size; } mark[MARKS];
} G;
int mu_ct_broke[N];                   /* the targets each has broken since they came here */

static const s16 spots[SPOTS][2] = {
    { 150, 150 }, { 230, 180 }, { 320, 140 }, { 410, 180 }, { 490, 150 }, { 182, 250 }, { 458, 250 }, { 320, 186 },
    { 320, 300 }, { 210, 320 }, { 430, 320 }, { 76, 220 }, { 564, 220 }, { 76, 330 }, { 564, 330 },
};

/* ---- its lines, as a stage's file has them ---- */

enum { FLOOR, CEILING, RIGHT, LEFT, KINDS };   /* RIGHT: a solid's right side, met by going left */
enum { LINES = 32, JOINTS = 2 };

static struct DISC_STRUCT { f32 x, y; } vert[LINES * 2];
static MapLine line[LINES];
static MapJoint joint[JOINTS];
static MapCollData coll;

typedef struct Side { s16 v0, v1, prev, next; u8 kind, joint, flags; } Side;   /* flags: 1 dropped through */
static Side side[LINES];
static int sides, verts;

static void point(f32 px, f32 py)
{
    vert[verts].x = WX(px);
    vert[verts++].y = WY(py);
}

/* A closed line of n points, each side's kind by the way it runs: round a solid as a clock goes, round a room the other
 * way. */
static void ring(int j, const s16 (*p)[2], int n)
{
    const int v = verts, s = sides;
    int i;
    for (i = 0; i < n; i++) {
        const s16 *a = p[i], *b = p[(i + 1) % n];
        Side* q = &side[sides++];
        q->v0 = (s16) (v + i);
        q->v1 = (s16) (v + (i + 1) % n);
        q->prev = (s16) (s + (i + n - 1) % n);
        q->next = (s16) (s + (i + 1) % n);
        q->kind = (u8) (b[0] > a[0] ? FLOOR : b[0] < a[0] ? CEILING : b[1] > a[1] ? RIGHT : LEFT);
        q->joint = (u8) j;
        q->flags = 0;
        point(a[0], a[1]);
    }
}

static void ledge(int j, int x0, int x1, int y, int drop)
{
    Side* q = &side[sides++];
    q->v0 = (s16) verts;
    q->v1 = (s16) (verts + 1);
    q->prev = q->next = -1;
    q->kind = FLOOR;
    q->joint = (u8) j;
    q->flags = (u8) drop;
    point((f32) x0, (f32) y);
    point((f32) x1, (f32) y);
}

static MapCollData* lines_make(int wheel)
{
    /* The room: its floor, up its right side, over the top and the title's plate, down its left side. The sides stand 8
     * pixels inside the frame: a fighter's body is wider than what the game stops at a wall. */
    static const s16 room[8][2] = { { 55, 436 }, { 584, 436 }, { 584, 36 }, { 536, 36 },
                                    { 536, 82 }, { 104, 82 }, { 104, 36 }, { 55, 36 } };
    s16 to[LINES];
    int i, j, k, n = 0, first;
    memset(joint, 0, sizeof joint);
    memset(&coll, 0, sizeof coll);
    sides = verts = 0;
    ring(0, room, 8);
    ledge(0, 104, 536, 356, 0);
    ledge(0, 122, 242, 288, 1);
    ledge(0, 398, 518, 288, 1);
    first = verts;
    if (wheel) {
        ledge(1, 205, 435, 172, 1);   /* its top: jumped up through and dropped through (the user, 2026-12-26) */
    } else {
        ledge(1, 260, 380, 220, 1);
    }
    for (k = 0; k < KINDS; k++) {     /* the file's order: by kind, and in each by joint */
        coll.ranges[k].start = (s16) n;
        for (j = 0; j < JOINTS; j++) {
            joint[j].ranges[k].start = (s16) n;
            for (i = 0; i < sides; i++) {
                if (side[i].kind == k && side[i].joint == j) {
                    to[i] = (s16) n++;
                }
            }
            joint[j].ranges[k].count = (s16) (n - joint[j].ranges[k].start);
        }
        coll.ranges[k].count = (s16) (n - coll.ranges[k].start);
    }
    for (j = 0; j < JOINTS; j++) {
        joint[j].left_bound = WX(j == 0 ? 47 : 205) - 8.0f;
        joint[j].right_bound = WX(j == 0 ? 592 : 435) + 8.0f;
        joint[j].top_bound = WY(j == 0 ? 36 : 172) + 8.0f;
        joint[j].bottom_bound = WY(j == 0 ? 436 : 266) - 8.0f;
        joint[j].vtx_start = (s16) (j == 0 ? 0 : first);
        joint[j].vtx_count = (s16) (j == 0 ? first : verts - first);
    }
    for (i = 0; i < sides; i++) {
        const Side* q = &side[i];
        MapLine* m = &line[to[i]];
        m->v0_idx = (u16) q->v0;
        m->v1_idx = (u16) q->v1;
        m->prev_id0 = q->prev < 0 ? -1 : to[q->prev];
        m->next_id0 = q->next < 0 ? -1 : to[q->next];
        m->prev_id1 = m->next_id1 = -1;
        m->hi_flags = (u16) (1 << q->kind);
        m->lo_flags = (u16) ((q->flags ? LINE_FLAG_PLATFORM : 0) | mp_Terrain_LightMetal);
    }
    DISC_SET(coll.verts, (Vec2_BE*) vert);
    coll.vert_count = verts;
    DISC_SET(coll.lines, line);
    coll.line_count = sides;
    DISC_SET(coll.joints, joint);
    coll.joint_count = JOINTS;
    return &coll;
}

/* ---- the stage, for gr/ground.c ---- */

static void nothing(void) {}
static void nothing_demo(int unused) { (void) unused; }
static bool no(void) { return false; }
static DynamicsDesc* no_line(int unused) { (void) unused; return NULL; }
static bool no_shadow(Vec3* pos, int unused, HSD_JObj* jobj) { (void) pos; (void) unused; (void) jobj; return true; }

static void stage_init(void)
{
    stage_info.unk8C.b4 = false;
    stage_info.unk8C.b5 = true;
    Ground_801C392C(0.0f, 0.0f, AWAY, FOV, 0.0f, 0.0f);   /* the camera's place */
    if (stage_info.x12C != NULL) {                        /* no fog between it and the page */
        HSD_GObjFree(stage_info.x12C);
        stage_info.x12C = NULL;
    }
    Camera_SetBackgroundColor(0, 0, 0);
}

static StageCallbacks no_models[] = { { 0 } };

StageData mu_contest_StageData = {
    Gr_Kind_Unk23, no_models, "/GrTMr.dat", stage_init, nothing_demo, nothing, nothing, no, no_line, no_shadow, 1, NULL, 0,
};

int mu_contest_grkind(int grkind)
{
    return G.on ? Gr_Kind_Unk23 : grkind;
}

/* The lines the stage's file has, or ours (gr/ground.c). */
struct MapCollData* mu_contest_lines(struct MapCollData* file)
{
    return G.on ? lines_make(G.wheel) : file;
}

int mu_contest_song(int song)
{
    return G.on ? gmMainLib_8015ECB0() : song;   /* the menus' goes on */
}

/* Where a player starts: along the long ledge, looking inwards. */
int mu_contest_place(int slot)
{
    Vec3 pos;
    if (!G.on) {
        return 0;
    }
    pos.x = WX(140.0f + 120.0f * slot);
    pos.y = WY(356.0f);
    pos.z = 0.0f;
    Player_80032768(slot, &pos);
    Player_LoadPlayerCoords(slot, &pos);
    Player_SetFacingDirection(slot, slot < 2 ? 1.0f : -1.0f);
    return 1;
}

/* ---- the targets ---- */

/* One is broken (it/kinds/itmato.c). 0: not one of ours. */
int mu_contest_target(HSD_GObj* item)
{
    int i;
    if (!G.on) {
        return 0;
    }
    for (i = 0; i < MARKS; i++) {
        if (G.mark[i].item == item) {
            const Item* it = GET_ITEM(item);
            HSD_GObj* by = it->xCEC_fighterGObj != NULL ? it->xCEC_fighterGObj : it->xCF0_itemGObj;
            const int slot = by != NULL && ftLib_80086960(by) ? ftLib_80086BE0(by) : -1;
            if (slot >= 0 && slot < N) {
                mu_ct_broke[slot]++;
            }
            G.mark[i].item = NULL;
        }
    }
    return 1;
}

static int in_the_box(int s)   /* the wheel is where it would be */
{
    return spots[s][0] > 180 && spots[s][0] < 460 && spots[s][1] > 147 && spots[s][1] < 291;
}

static void mark_new(int m)
{
    int s, i, n = 0, at[SPOTS];
    for (s = 0; s < SPOTS; s++) {
        int taken = G.wheel && in_the_box(s);
        for (i = 0; i < MARKS; i++) {
            taken |= G.mark[i].item != NULL && G.mark[i].spot == s;
        }
        if (!taken) {
            at[n++] = s;
        }
    }
    if (n > 0) {
        Vec3 pos;
        s = at[HSD_Randi(n)];
        pos.x = WX(spots[s][0]);
        pos.y = WY(spots[s][1]);
        pos.z = 0.0f;
        G.mark[m].item = it_8027B5B0(It_Kind_Mato, &pos, NULL, NULL, 0);
        G.mark[m].pos = pos;
        G.mark[m].spot = s;
        G.mark[m].t = 0;
        G.mark[m].size = G.mark[m].item != NULL ? HSD_JObjGetScaleX(GET_JOBJ(G.mark[m].item)) : 1.0f;
    }
}

static void marks_step(void)
{
    int i;
    G.soon--;
    for (i = 0; i < MARKS; i++) {
        if (G.mark[i].item == NULL) {
            if (G.soon <= 0) {
                G.soon = 45;
                mark_new(i);
            }
        }
        if (G.mark[i].item != NULL) {   /* making an item puts it down on what is under it; a target hangs */
            GET_ITEM(G.mark[i].item)->pos = G.mark[i].pos;
            HSD_JObjSetTranslate(GET_JOBJ(G.mark[i].item), &G.mark[i].pos);
        }
        if (G.mark[i].item != NULL && G.mark[i].t < 8) {   /* it grows in */
            const f32 k = G.mark[i].size * ++G.mark[i].t / 8.0f;
            HSD_JObjSetScaleX(GET_JOBJ(G.mark[i].item), k);
            HSD_JObjSetScaleY(GET_JOBJ(G.mark[i].item), k);
            HSD_JObjSetScaleZ(GET_JOBJ(G.mark[i].item), k);
        }
    }
}

/* ---- the match ---- */

static void page_draw(HSD_GObj* gobj, intptr_t pass)
{
    (void) gobj;
    if (pass != 0) {   /* it is asked once for each of a model's passes */
        return;
    }
    ck_behind(mu_contest_stage_draw);
}

static void page_step(HSD_GObj* gobj)
{
    (void) gobj;
    marks_step();
    mu_contest_stage_step();
}

static void begins(void)
{
    HSD_GObj* gobj;
    Camera_SetModeToFixed();
    Camera_8002F3AC();
    ifAll_802F3394();   /* no display: the page has its own */
    if (!mu_contest_stage_open(G.wheel)) {
        return;
    }
    gobj = GObj_Create(HSD_GOBJ_CLASS_STAGE, 5, 0);
    HSD_GObj_SetupProc(gobj, page_step, 4);
    GObj_SetupGXLink(gobj, page_draw, 0, 0);
    HSD_GObjGXLink_80390908(gobj, 0, 0);   /* before the stage's own lights are set */
}

void mu_contest_stage_enter(GameModeState* state)
{
    StartMeleeData* start = gm_GetGameModeStateEnterData(state);
    int i;
    mu_contest_net_scene(0);
    memset(&G, 0, sizeof G);
    memset(mu_ct_broke, 0, sizeof mu_ct_broke);
    G.on = 1;
    G.wheel = mu_ct_page == CP_WHEEL;
    G.soon = 30;
    gm_SetupRulesDefaults(&start->rules);
    start->rules.stkind = (StKind) 0x21;   /* Break the Targets, Mario: the stage whose file it is */
    start->rules.match_kind = 0;
    start->rules.timer_enabled = false;
    start->rules.item_freq = -1;
    start->rules.disable_pausing = true;
    start->rules.x1_2 = true;             /* no "Ready", no "Go!" */
    start->rules.x1_3 = true;
    start->rules.x2_5 = false;
    start->rules.x5_2 = true;             /* fighters don't hit each other */
    start->rules.on_match_start = begins;
    gm_SetupAllPlayerDefaults(start->players);
    for (i = 0; i < N; i++) {
        const MuContestPlayer* p = &mu_ct_player[i];
        if (mu_contest_stage_has(i, G.wheel)) {
            gm_SetupHumanPlayer(&start->players[i], p->character, p->costume, 1, p->port);
            start->players[i].xC_b1 = false;   /* they are here already */
        }
    }
    gm_LoadRumbleEnabled(start);
}

void mu_contest_stage_exit(GameModeState* state)
{
    (void) state;
    mu_contest_stage_close();
    memset(&G, 0, sizeof G);
    gm_SetNextGameModeStateId(0);
    mu_contest_scene_over();
}

int mu_contest_stage_on(void) { return G.on; }
