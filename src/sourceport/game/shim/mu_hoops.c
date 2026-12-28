/* Smashketball and Soccer (a lobby room's game modes, the user, 2026-12-25): Smash Remix's VS mode of that name
 * (github.com/JSsixtyfour/smashremix), written anew for Melee from its rules. This file is the match and the court;
 * mu_hoops_ball.c is the ball.
 *
 * - Two sides. Hit the ball into the other side's hoop, from above, or over the other side's goal line: 1, or 3 with the
 *   golden ball. A ball that leaves Soccer's court by the roof comes back golden.
 * - The first side to the room's goals wins. When the room's time is up the side in front wins; level, the next goal does.
 * - Fighters hurt each other as ever; a fall costs nothing but the time. The barrels over the hoops shoot down.
 * - Three goals in a row by one player and the crowd cheers for them.
 *
 * The courts (GrSkb.dat, GrSoc.dat) keep Remix's shapes, sizes and layout; their models, pictures and light are ours
 * (tools/court_builder/). As Volleyball Mode does (mu_volley.c), the match keeps Dream Land N64 as its stage number and
 * only the stage's code and file are swapped, and the mode travels in the match's rules, so replays and viewers play it.
 * All state is these files' statics and the game's own objects: part of the rollback snapshots.
 * Design: docs/smashketball-mode-2026-12-25.md. SPDX-License-Identifier: GPL-2.0-or-later */
#include <math.h>
#include <string.h>
#include <dolphin/dvd.h>
#include <dolphin/os.h>
#include <melee/cm/camera.h>
#include <melee/ef/efsync.h>
#include <melee/ft/fighter.h>
#include <melee/ft/ftdevice.h>
#include <melee/ft/ftlib.h>
#include <melee/ft/types.h>
#include <melee/ft/kinds/ftCommon/ftCo_BarrelWait.h>
#include <melee/gm/forward.h>
#include <melee/gm/gm_1A3F.h>
#include <melee/gm/gmvs.h>
#include <melee/gm/types.h>
#include <melee/gr/ground.h>
#include <melee/gr/grzakogenerator.h>
#include <melee/gr/inlines.h>
#include <melee/gr/stage.h>
#include <melee/gr/types.h>
#include <melee/if/iftime.h>
#include <melee/lb/lb_0195.h>
#include <melee/lb/lbaudio_ax.h>
#include <melee/lb/types.h>
#include <melee/pl/player.h>
#include <mu_native.h>
#include <sysdolphin/baselib/axdriver.h>
#include <sysdolphin/baselib/dobj.h>
#include <sysdolphin/baselib/gobj.h>
#include <sysdolphin/baselib/gobjproc.h>
#include <sysdolphin/baselib/jobj.h>
#include <sysdolphin/baselib/mobj.h>
#include <sysdolphin/baselib/synth.h>
#include <sysdolphin/baselib/tobj.h>
#include "mu_hoops.h"
#include "mu_volley.h"

#define HOOPS_MAGIC 0x48500000u   /* "HP", the kind, the goals */
#define HOOPS_RANK 0x400000       /* a standing's score: past Volleyball Mode's (mu_volley.c) */
#define HOOPS_SOUND 610100        /* bank 61, past Volleyball Mode's */
#define SLOTS 6
#define START_WAIT 60
#define SCORED_WAIT 60
#define LAST_SECONDS 10
#define GOALS_IN_A_ROW 3
#define CROWD_CHEER 0x147
#define CROWD_UPSET 0x148
#define SFX_BARREL_IN 0x129
#define SFX_BARREL_OUT 0x12A
#define SFX_GOAL 0xF0             /* a target broken */
#define BARREL_HOLD 90
#define BARREL_REACH 12.0F

/* The files' models (courts.py, Court.save) */
enum { M_POINTS, M_ARENA, M_PEOPLE, M_FLOOR, M_WALLS, M_HOOPS, M_BOARD, M_BARREL, M_END };
enum { S_BEFORE, S_WAIT, S_PLAY, S_SCORED, S_OVER };

typedef struct Barrel {
    HSD_GObj* gobj;
    HSD_GObj* in;                 /* the fighter in it */
    s16 timer;                    /* until it shoots; after that, until it takes the next */
    s16 swell;                    /* frames since something came in or went out */
} Barrel;

extern StageData mu_hoops_StageData;
static u8 hoops_on;               /* HOOPS_* */
static u8 hoops_state, hoops_late, hoops_goal;
static s8 hoops_sides[SLOTS];
static s8 hoops_row_slot, hoops_row;
static s32 hoops_score[2];
static s32 hoops_made[SLOTS];     /* 6 for each goal's worth of their own, less for their side's others */
static s16 hoops_phase, hoops_timer, hoops_joy, hoops_swish[2];
static HSD_GObj* hoops_ball;
static Barrel hoops_barrel[2];

int hoops_kind(void)
{
    return hoops_on;
}

/* ---- the match ---- */

void mu_hoops_rules(StartMeleeRules* rules, int kind, int goals)
{
    rules->x1C_pad[0] = HOOPS_MAGIC | (u32) kind << 8 | (goals < 1 ? 1 : goals > 99 ? 99 : goals);
    rules->match_kind = 0;      /* no stocks: the goals or the room's clock end it */
    rules->is_stock = 0;
    rules->x2_5 = 0;            /* no "SCORE -1" over a fall: it is not the score here */
}

static const char* hoops_court(int kind)
{
    return kind == HOOPS_SOCCER ? "/TCE/GrSoc.dat" : "/TCE/GrSkb.dat";
}

int mu_hoops_here(int kind)
{
    return DVDConvertPathToEntrynum(hoops_court(kind)) >= 0;
}

int mu_hoops_goals(int slot, int* won)
{
    const int side = slot >= 0 && slot < SLOTS ? hoops_sides[slot] : -1;
    *won = side >= 0 && hoops_state == S_OVER && hoops_score[side] > hoops_score[!side];
    return side < 0 ? 0 : hoops_score[side];
}

void mu_hoops_match_start(const StartMeleeRules* rules)
{
    const u32 word = rules->x1C_pad[0];
    const int kind = word >> 8 & 0xFF;
    hoops_on = HOOPS_OFF;
    if ((word & 0xFFFF0000u) == HOOPS_MAGIC && (kind == HOOPS_BASKET || kind == HOOPS_SOCCER) &&
        (gm_GetCurrentGameMode() == GM_VS || mu_replay_on()))
    {
        if (mu_hoops_here(kind) && rules->stkind == St_Kind_OldPupupu) {
            hoops_on = (u8) kind;
        } else {
            OSReport("smashketball: %s; a plain match\n", mu_hoops_here(kind) ? "another stage was chosen" : "its court is not there");
        }
    }
    if (hoops_on) {
        mu_hoops_StageData.data1 = (char*) hoops_court(hoops_on);
    }
    hoops_goal = (u8) (word & 0xFF);
    hoops_state = S_BEFORE;
    hoops_late = 0;
    hoops_row_slot = -1;
    hoops_row = 0;
    hoops_phase = 0;
    hoops_timer = 0;
    hoops_joy = 0;
    hoops_ball = NULL;
    memset(hoops_swish, 0, sizeof hoops_swish);
    memset(hoops_sides, -1, sizeof hoops_sides);
    memset(hoops_score, 0, sizeof hoops_score);
    memset(hoops_made, 0, sizeof hoops_made);
    memset(hoops_barrel, 0, sizeof hoops_barrel);
}

int mu_hoops_now(void)
{
    return hoops_on;
}

int mu_hoops_grkind(int grkind)
{
    return hoops_on && grkind == Gr_Kind_OldPupupu ? Gr_Kind_Unk35 : mu_contest_grkind(grkind);
}

/* Where a player starts: each side's own half, the first of them nearest to the middle. 1: placed. */
int mu_hoops_place(int slot)
{
    static const f32 at[3] = { HP(1615.0F), HP(3042.0F), HP(2328.0F) };
    Vec3 pos;
    int i, k = 0;
    if (!hoops_on || slot < 0 || slot >= SLOTS) {
        return 0;
    }
    mu_volley_deal(hoops_sides);
    if (hoops_sides[slot] < 0) {
        return 1;
    }
    for (i = 0; i < slot; i++) {
        k += hoops_sides[i] == hoops_sides[slot];
    }
    pos.x = hoops_sides[slot] ? at[k % 3] : -at[k % 3];
    pos.y = HP(5.0F);
    pos.z = 0.0F;
    Player_80032768(slot, &pos);
    Player_LoadPlayerCoords(slot, &pos);
    Player_SetFacingDirection(slot, hoops_sides[slot] ? -1.0F : 1.0F);
    return 1;
}

static void hoops_end(void)
{
    hoops_state = S_OVER;
}

/* The match has ended, and the game has stopped every sound (gm/gmvs.c): the buzzer. */
void mu_hoops_over(void)
{
    if (hoops_on && hoops_state == S_OVER) {
        hoops_sfx(HOOPS_SFX_END);
    }
}

/* The match is won (gm/gmvs.c, through mu_tennis_won). The clock: at 0 with a side in front the game's own TIME! ends it;
 * level, it goes on until the next goal (x5_0 is the game's own "nothing ends this match"). */
int mu_hoops_won(void)
{
    StartMeleeRules* rules = gm_GetStartMeleeRules();
    if (!hoops_on) {
        return 0;
    }
    if (hoops_state != S_OVER && !hoops_late && rules->timer_enabled && !rules->timer_counts_up &&
        gm_8016AEEC() == 0 && gm_8016AF0C() == 0)
    {
        if (hoops_score[0] != hoops_score[1]) {
            hoops_end();
            return 0;
        }
        hoops_late = 1;
        ifTime_FreeCountdown();   /* its "1" would stay */
        rules->x5_0 = 1;
        lbAudioAx_8002411C(CROWD_CHEER);
    }
    if (hoops_state == S_OVER) {
        rules->x5_0 = 0;
        return hoops_late || hoops_score[0] >= hoops_goal || hoops_score[1] >= hoops_goal;
    }
    return 0;
}

/* The standings (gm/gm_1601.c, through mu_volley_standings): the side's score, then who made it, then the port. A side
 * that won has one winner on the results screen when there are no teams, never a Sudden Death. */
void mu_hoops_standings(MatchEnd* end, int teams)
{
    int i;
    if (!hoops_on || end->match_kind != 0) {
        return;
    }
    for (i = 0; i < SLOTS; i++) {
        const int side = hoops_sides[i];
        int score;
        if (end->player_standings[i].pkind == Gm_PKind_NA || side < 0) {
            continue;
        }
        score = HOOPS_RANK | (hoops_score[side] & 0x7F) << 14;
        if (!teams) {
            end->player_standings[i].score = score | (hoops_made[i] > 0x3FF ? 0x3FF : hoops_made[i]) << 4 | (15 - i);
        } else if (end->is_teams == 1) {
            const int team = end->player_standings[i].team;
            end->team_standings[team].score = score | (15 - team);
        }
    }
}

int mu_hoops_shown(int score)
{
    return score >= HOOPS_RANK && score < 2 * HOOPS_RANK ? score >> 14 & 0x7F : score;
}

/* ---- sounds: Remix's ball and buzzers (volley.ssm's bank) ---- */

#define W(x) __builtin_bswap32(x)
static const u32 hoops_scripts[HOOPS_SFX_COUNT][5] = {
    { W(0x01000620), W(0x10000001), W(0x0400000F), W(0x060000CC), W(0x0E000000) },
    { W(0x01000621), W(0x10000001), W(0x0400000F), W(0x060000CC), W(0x0E000000) },
    { W(0x01000622), W(0x10000001), W(0x0400000F), W(0x060000B0), W(0x0E000000) },
    { W(0x01000623), W(0x10000001), W(0x0400000F), W(0x060000B0), W(0x0E000000) },
};
#undef W

const void* mu_hoops_script(int sound)
{
    const int id = sound - HOOPS_SOUND;
    return id >= 0 && id < HOOPS_SFX_COUNT ? hoops_scripts[id] : NULL;
}

static int hoops_sounds_in;

void hoops_sfx(int id)
{
    if (hoops_sounds_in) {
        HSD_AudioSFXStartParam(HOOPS_SOUND + id, 0xFE, 0x80, 0, 7);
    }
}

/* With the match's other sounds (mu_volley_sounds). Once, after Volleyball Mode's in the same bank of audio memory. */
void mu_hoops_sounds(void)
{
    if (!hoops_on || hoops_sounds_in || DVDConvertPathToEntrynum("/TCE/hoops.ssm") < 0) {
        return;
    }
    hoops_sounds_in = 1;
    HSD_SynthSFXLoad("/TCE/hoops.ssm", 3, NULL, 0);
    HSD_SynthSFXWaitForLoadCompletion(lb_800195D0);
}

/* ---- goals ---- */

static int hoops_others(int slot)   /* players on their side */
{
    int i, n = 0;
    for (i = 0; i < SLOTS; i++) {
        n += hoops_sides[i] == hoops_sides[slot];
    }
    return n;
}

static void hoops_burst(int side)
{
    Vec3 pos;
    int i;
    pos.x = hoops_on == HOOPS_BASKET ? HOOP_X : GOAL_LINE + 8.0F;
    pos.x = side ? pos.x : -pos.x;
    pos.y = hoops_on == HOOPS_BASKET ? HOOP_Y - 4.0F : HP(1250.0F);
    pos.z = 0.0F;
    efSync_Spawn(0x40F, hoops_ball, &pos);
    for (i = 0; i < 3; i++) {
        Vec3 p = pos;
        p.x += (f32) (i - 1) * 9.0F;
        efSync_Spawn(0x405, hoops_ball, &p);
    }
    Camera_RequestQuake(QuakeKind_Medium, &pos);
}

static void hoops_board(HSD_GObj* gobj);

/* In the hoop or goal of `side`: the other side's point. The last to hit it has it; put in their own, the others share it. */
static void hoops_goal_made(int side)
{
    const int team = !side, worth = hoops_ball_golden(hoops_ball) ? 3 : 1, by = hoops_ball_hitter(hoops_ball);
    int i;
    hoops_score[team] += worth;
    if (hoops_score[team] > 99) {
        hoops_score[team] = 99;
    }
    hoops_burst(side);
    lbAudioAx_800237A8(SFX_GOAL, 0x7F, 0x40);
    hoops_swish[side] = 40;
    hoops_joy = 150;
    if (by >= 0 && hoops_sides[by] == team) {
        hoops_made[by] += 6 * worth;
        hoops_row = hoops_row_slot == by ? hoops_row + 1 : 1;
        hoops_row_slot = (s8) by;
        lbAudioAx_8002411C(CROWD_CHEER);
        if (hoops_row >= GOALS_IN_A_ROW) {
            hoops_joy = 400;
        }
    } else {
        for (i = 0; i < SLOTS; i++) {
            if (hoops_sides[i] == team) {
                hoops_made[i] += 6 * worth / hoops_others(i);
            }
        }
        hoops_row = 0;
        hoops_row_slot = -1;
        lbAudioAx_8002411C(by >= 0 ? CROWD_UPSET : CROWD_CHEER);
    }
    hoops_ball_hide(hoops_ball);
    hoops_state = S_SCORED;
    hoops_timer = SCORED_WAIT;
    if (hoops_late || hoops_score[team] >= hoops_goal) {
        hoops_board(Ground_GetStageGObj(M_BOARD));   /* the match stands still from here: the last goal is on it */
        hoops_end();
    }
}

/* ---- the barrels ---- */

int hoops_barrel_free(int side)
{
    return hoops_barrel[side].in == NULL;
}

static Vec3 hoops_barrel_at(int side)
{
    Vec3 pos;
    pos.x = side ? BARREL_X : -BARREL_X;
    pos.y = BARREL_Y;
    pos.z = 0.0F;
    return pos;
}

static void hoops_barrel_stay(Fighter_GObj* fighter)
{
    Fighter* fp = GET_FIGHTER(fighter);
    fp->cur_pos = hoops_barrel_at(hoops_barrel[1].in == fighter);
}

/* Does this barrel take the fighter (ft/ftcoll.c, as Kongo Jungle's)? */
static bool hoops_barrel_takes(Ground_GObj* ground, Fighter_GObj* fighter)
{
    const int side = hoops_barrel[1].gobj == ground;
    Barrel* b = &hoops_barrel[side];
    Vec3 at = hoops_barrel_at(side), ft;
    ftLib_80086644(fighter, &ft);
    if (b->in != NULL || b->timer != 0 || (hoops_ball != NULL && hoops_ball_barrel(hoops_ball) == side) ||
        !((at.x - ft.x) * (at.x - ft.x) + (at.y - ft.y) * (at.y - ft.y) < BARREL_REACH * BARREL_REACH))
    {
        return false;
    }
    b->in = fighter;
    b->timer = BARREL_HOLD;
    b->swell = 0;
    Ground_801C4D70(ground, &at, 0.0F);   /* where the game's own barrel code puts them this frame */
    lbAudioAx_800237A8(SFX_BARREL_IN, 0x7F, side ? 0x60 : 0x20);
    efSync_Spawn(0x405, ground, &ft);
    ftLib_80086C18(fighter, 0xD, 0x1E);
    return true;
}

static void hoops_barrel_think(int side)
{
    Barrel* b = &hoops_barrel[side];
    Vec3 at = hoops_barrel_at(side);
    HSD_JObj* jobj = GET_JOBJ(b->gobj);
    const int ball_in = hoops_ball != NULL && hoops_ball_barrel(hoops_ball) == side;
    f32 s;
    if (b->in != NULL) {
        Fighter* fp = GET_FIGHTER(b->in);
        if (fp->motion_id != ftCo_MS_BarrelWait) {   /* taken out some other way */
            b->in = NULL;
            b->timer = 20;
        } else {
            fp->accessory1_cb = hoops_barrel_stay;
            if (--b->timer <= 0 || (b->timer < BARREL_HOLD - 10 && (fp->input.pressed_buttons & HSD_PAD_AB))) {
                static const lbColl_80008D30_arg1 shot = { HitCapsule_Enabled, 0, 361, 0, 0, 90 };
                lbColl_80008D30_arg1 hit = shot;
                HSD_GObj* fighter = b->in;
                b->in = NULL;
                b->timer = 30;
                b->swell = 0;
                ftCo_8009EC70(fighter, &at, &hit, 270.0F);
                lbAudioAx_800237A8(SFX_BARREL_OUT, 0x7F, side ? 0x60 : 0x20);
                efSync_Spawn(0x405, b->gobj, &at);
            }
        }
    } else if (b->timer > 0) {
        b->timer--;
    }
    /* it swells as something goes in or out, and trembles with what is in it */
    s = b->swell < 12 ? 1.0F + 0.016F * (f32) (12 - b->swell) : 1.0F;
    if (b->swell < 12) {
        b->swell++;
    }
    jobj = HSD_JObjGetChild(jobj);
    jobj->scale.x = jobj->scale.z = s;
    jobj->scale.y = 2.0F - s;
    jobj->translate.x = side ? BARREL_X : -BARREL_X;
    jobj->translate.y = BARREL_Y;
    if (b->in != NULL || ball_in) {
        jobj->translate.x += gm_GetFrameCount() & 2 ? 0.35F : -0.35F;
    }
    HSD_JObjSetMtxDirtySub(jobj);
}

void hoops_barrel_ball(int side)   /* the ball went in or out */
{
    hoops_barrel[side].swell = 0;
}

/* ---- the court's moving parts ---- */

static void hoops_people(HSD_GObj* gobj)
{
    int k;
    hoops_phase = (s16) ((hoops_phase + (hoops_joy > 0 ? 3 : 1)) % 72);
    if (hoops_joy > 0) {
        hoops_joy--;
    }
    for (k = 0; k < 2; k++) {
        HSD_JObj* jobj = Ground_801C3FA4(gobj, 1 + k);
        const f32 s = sinf((f32) (hoops_phase + k * 18) * 0.0436332F);
        jobj->translate.y = (s < 0.0F ? -s : s) * (hoops_joy > 0 ? 4.0F : 1.2F);
        HSD_JObjSetMtxDirtySub(jobj);
    }
}

static void hoops_nets(HSD_GObj* gobj)
{
    int side;
    for (side = 0; side < 2 && hoops_on == HOOPS_BASKET; side++) {
        if (hoops_swish[side] > 0) {
            HSD_JObj* jobj = Ground_801C3FA4(gobj, 2 + side * 2);
            const f32 t = (f32) --hoops_swish[side] / 40.0F;
            const f32 w = t * t * sinf((1.0F - t) * 22.0F);
            jobj->scale.y = 1.0F + 0.45F * w;
            jobj->scale.x = jobj->scale.z = 1.0F - 0.16F * w;
            HSD_JObjSetMtxDirtySub(jobj);
        }
    }
}

/* The board's digits: one picture, 16 to its width (0 to 9, a dash, nothing). */
static void hoops_digit(HSD_GObj* board, int joint, int digit)
{
    HSD_JObj* jobj = Ground_801C3FA4(board, joint);
    HSD_TObj* tobj = jobj->u.dobj->mobj->tobj;
    const f32 x = (f32) digit * -0.0625F;
    if (tobj->translate.x != x) {
        tobj->translate.x = x;
        tobj->flags |= TEX_MTX_DIRTY;
    }
}

static void hoops_board(HSD_GObj* gobj)
{
    const StartMeleeRules* rules = gm_GetStartMeleeRules();
    int side;
    if (rules->timer_enabled && !rules->timer_counts_up) {
        const int left = gm_8016AEEC();
        const int blink = hoops_late && (gm_GetFrameCount() & 32);
        hoops_digit(gobj, 2, blink ? 11 : left / 600 % 10);
        hoops_digit(gobj, 3, blink ? 11 : left / 60 % 10);
        hoops_digit(gobj, 4, blink ? 11 : left % 60 / 10);
        hoops_digit(gobj, 5, blink ? 11 : left % 10);
    } else {
        for (side = 0; side < 4; side++) {
            hoops_digit(gobj, 2 + side, 10);
        }
    }
    for (side = 0; side < 2; side++) {
        hoops_digit(gobj, 6 + side * 2, hoops_score[side] / 10);
        hoops_digit(gobj, 7 + side * 2, hoops_score[side] % 10);
    }
}

static void hoops_judge(HSD_GObj* gobj)
{
    int side;
    (void) gobj;
    /* the time is on the board; the game's own clock comes for the last seconds */
    if (!ifTime_IsTimerHidden() && gm_8016AEEC() >= LAST_SECONDS) {
        ifTime_HideTimers();
    } else if (ifTime_IsTimerHidden() && gm_8016AEEC() < LAST_SECONDS && !hoops_late) {
        ifTime_ShowTimers();
    }
    if (hoops_on == HOOPS_BASKET) {
        hoops_barrel_think(0);
        hoops_barrel_think(1);
    }
    switch (hoops_state) {
    case S_WAIT:
        if (--hoops_timer <= 0) {
            hoops_ball = hoops_ball_make();
            hoops_ball_start(hoops_ball, 0);
            hoops_state = S_PLAY;
        }
        break;
    case S_PLAY:
        if ((side = hoops_ball_scored(hoops_ball)) >= 0) {
            hoops_goal_made(side);
        }
        break;
    case S_SCORED:
        if (--hoops_timer <= 0) {
            hoops_ball_start(hoops_ball, 0);
            hoops_state = S_PLAY;
        }
        break;
    default: break;
    }
}

static void hoops_go(HSD_GObj* gobj)
{
    (void) gobj;
    hoops_state = S_WAIT;
    hoops_timer = START_WAIT;
}

/* ---- the stage ---- */

static bool hoops_false(HSD_GObj* gobj)
{
    (void) gobj;
    return false;
}

static void hoops_nothing(HSD_GObj* gobj)
{
    (void) gobj;
}

static void hoops_judge_made(HSD_GObj* gobj)
{
    HSD_GObj_SetupProc(gobj, hoops_judge, 0xC);
}

static StageCallbacks hoops_models[M_END + 1] = {
    { hoops_judge_made, hoops_false, hoops_nothing, hoops_nothing, 0 },
    { hoops_nothing, hoops_false, hoops_nothing, hoops_nothing, 0 },
    { hoops_nothing, hoops_false, hoops_people, hoops_nothing, 0 },
    { hoops_nothing, hoops_false, hoops_nothing, hoops_nothing, 0 },
    { hoops_nothing, hoops_false, hoops_nothing, hoops_nothing, 0 },
    { hoops_nothing, hoops_false, hoops_nets, hoops_nothing, 0 },
    { hoops_nothing, hoops_false, hoops_board, hoops_nothing, 0 },
    { hoops_nothing, hoops_false, hoops_nothing, hoops_nothing, 0 },
    { 0 },
};

static HSD_GObj* hoops_map(int id)
{
    HSD_GObj* gobj = Ground_GetStageGObj(id);
    if (gobj != NULL) {
        Ground_SetupStageCallbacks(gobj, &hoops_models[id]);
    }
    return gobj;
}

static void hoops_init(void)
{
    int i;
    Ground_801C10B8(hoops_map(M_POINTS), hoops_go);
    for (i = M_ARENA; i <= M_BOARD; i++) {
        hoops_map(i);
    }
    for (i = 0; i < 2 && hoops_on == HOOPS_BASKET; i++) {
        hoops_barrel[i].gobj = hoops_map(M_BARREL);
        hoops_barrel[i].swell = 12;
        hoops_barrel_think(i);
    }
    Ground_801C39C0();
    Ground_801C3BB4();
}

static void hoops_start(void)
{
    int i;
    for (i = 0; i < 2 && hoops_on == HOOPS_BASKET; i++) {   /* the list is emptied between the court's loading and here (gm/gmvs.c) */
        ftCo_800C0764(hoops_barrel[i].gobj, 2, hoops_barrel_takes);
    }
    grZakoGenerator_801CAE04(NULL);
}

static void hoops_demo(int arg)
{
    (void) arg;
}

static void hoops_load(void)
{
}

static bool hoops_no(void)
{
    return false;
}

static DynamicsDesc* hoops_line(enum_t line)
{
    (void) line;
    return NULL;
}

static bool hoops_shadow(Vec3* pos, int arg, HSD_JObj* jobj)
{
    (void) pos;
    (void) arg;
    (void) jobj;
    return true;
}

StageData mu_hoops_StageData = {
    Gr_Kind_Unk35, hoops_models, "/TCE/GrSkb.dat", hoops_init, hoops_demo, hoops_load,
    hoops_start,   hoops_no,     hoops_line,       hoops_shadow, 1,
};

