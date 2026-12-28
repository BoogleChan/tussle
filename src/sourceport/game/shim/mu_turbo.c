/* Turbo Mode (a lobby room's game mode, the user, 2026-12-21; the Akaneia Build's Turbo Melee, from its 1.0.1 code
 * ScMjTrb.dat).
 *
 * - A hit on another fighter gives turbo for 30 frames: the fighter flashes pink (Akaneia's colour animation). A throw
 *   gives it when it lets go; a pummel doesn't, nor does a projectile that can be both reflected and absorbed.
 * - With turbo the move can be cancelled into a different one, in hitlag too: attacks, specials, grab, jump, dash, turn,
 *   spot dodge, taunt; in the air aerials, specials, jump, Z-air, item throws and Peach's float. The move that hit is
 *   left out; every jab is one move.
 * - Using it, being hit or being knocked out ends it. A new hit gives it again.
 *
 * Every fighter has its own (Nana and Popo; Zelda and Sheik). Akaneia's procs, their order, checks and tables are kept.
 * The mode travels in the match's rules as War Mode does (mu_war.c), so replays and viewers play it. All state is this
 * file's statics: part of the rollback snapshots. Design: docs/tag-turbo-modes-2026-12-21.md.
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include <math.h>
#include <string.h>
#include <melee/ft/fighter.h>
#include <melee/ft/ft_0DF1.h>
#include <melee/ft/ftcolanim.h>
#include <melee/ft/ftcommon.h>
#include <melee/ft/ftparts.h>
#include <melee/ft/kinds/ftCommon/forward.h>
#include <melee/ft/kinds/ftCommon/ftCo_09F7.h>
#include <melee/ft/kinds/ftCommon/ftCo_AirCatch.h>
#include <melee/ft/kinds/ftCommon/ftCo_AppealS.h>
#include <melee/ft/kinds/ftCommon/ftCo_Attack1.h>
#include <melee/ft/kinds/ftCommon/ftCo_Attack100.h>
#include <melee/ft/kinds/ftCommon/ftCo_AttackAir.h>
#include <melee/ft/kinds/ftCommon/ftCo_AttackHi3.h>
#include <melee/ft/kinds/ftCommon/ftCo_AttackHi4.h>
#include <melee/ft/kinds/ftCommon/ftCo_AttackLw3.h>
#include <melee/ft/kinds/ftCommon/ftCo_AttackLw4.h>
#include <melee/ft/kinds/ftCommon/ftCo_AttackS3.h>
#include <melee/ft/kinds/ftCommon/ftCo_AttackS4.h>
#include <melee/ft/kinds/ftCommon/ftCo_Dash.h>
#include <melee/ft/kinds/ftCommon/ftCo_Escape.h>
#include <melee/ft/kinds/ftCommon/ftCo_ItemThrow.h>
#include <melee/ft/kinds/ftCommon/ftCo_Jump.h>
#include <melee/ft/kinds/ftCommon/ftCo_JumpAerial.h>
#include <melee/ft/kinds/ftCommon/ftCo_SpecialAir.h>
#include <melee/ft/kinds/ftCommon/ftCo_SpecialS.h>
#include <melee/ft/kinds/ftCommon/ftCo_Turn.h>
#include <melee/ft/kinds/ftFox/ftfoxappeals.h>
#include <melee/ft/kinds/ftPeach/ftpeachfloat.h>
#include <melee/ft/types.h>
#include <melee/gm/forward.h>
#include <melee/gm/gm_1A3F.h>
#include <melee/gm/gmvs.h>
#include <melee/gm/types.h>
#include <melee/gr/ground.h>
#include <melee/it/forward.h>
#include <melee/it/types.h>
#include <melee/mn/types.h>
#include <mu_native.h>
#include <sysdolphin/baselib/controller.h>
#include <sysdolphin/baselib/gobj.h>
#include <sysdolphin/baselib/gobjproc.h>
#include "mu_akaneia.h"

#define TURBO_MAGIC 0x54524231u   /* "TRB1" */
#define TURBO_FIGHTERS 12
#define TURBO_FRAMES 30

/* The attack ids (Fighter::x2068_attackID) the tables leave out when they are the move that hit. */
enum { MOVE_ANY = 0, MOVE_JAB = 2, MOVE_F_TILT = 7, MOVE_U_TILT, MOVE_D_TILT, MOVE_F_SMASH, MOVE_U_SMASH, MOVE_D_SMASH,
       MOVE_N_AIR, MOVE_F_AIR, MOVE_B_AIR, MOVE_U_AIR, MOVE_D_AIR, MOVE_N_SPECIAL, MOVE_S_SPECIAL, MOVE_U_SPECIAL,
       MOVE_D_SPECIAL };

typedef struct Turbo {
    Fighter_GObj* gobj;
    Fighter_GObj* held;   /* whom the fighter held last frame */
    int left;             /* frames of turbo left */
    int move;             /* what hit */
} Turbo;
static int turbo_on;
static int turbo_count;
static Turbo turbos[TURBO_FIGHTERS];
static struct Fighter_804D653C_t* turbo_flash;

void mu_turbo_rules(StartMeleeRules* rules)
{
    rules->x1C_pad[0] = TURBO_MAGIC;
}

void mu_turbo_match_start(const StartMeleeRules* rules)
{
    turbo_on = rules->x1C_pad[0] == TURBO_MAGIC && (gm_GetCurrentGameMode() == GM_VS || mu_replay_on());
    turbo_count = 0;
    turbo_flash = NULL;
    memset(turbos, 0, sizeof turbos);
}

/* The tie's Sudden Death keeps Turbo, as it keeps vanilla's Special Melee modes; the others are taken off. */
int mu_turbo_rules_on(const StartMeleeRules* rules)
{
    return rules->x1C_pad[0] == TURBO_MAGIC;
}

int mu_turbo_now(void)
{
    return turbo_on;
}

/* fp->x21EC while a cancel is tried: the change of state leaves the old move as its own end would. */
static HSD_GObjEvent turbo_was_cb;
static void turbo_leave_move(Fighter_GObj* gobj)
{
    Fighter* fp = GET_FIGHTER(gobj);
    const HSD_GObjEvent was = turbo_was_cb;
    if (fp->allow_sdi) {
        Fighter_8006D10C(gobj);   /* out of hitlag */
    }
    ftCommon_8007DB58(gobj);
    if (fp->x594_b0) {   /* a move that carries the fighter: at most 2 units a frame of it stay */
        const f32 x = fp->self_vel.x, y = fp->self_vel.y;
        if (sqrtf(x * x + y * y) > 2.0f) {
            const f32 angle = atan2f(y, x);
            fp->self_vel.x = 2.0f * cosf(angle);
            fp->self_vel.y = 2.0f * sinf(angle);
        }
    }
    if (was != NULL) {
        was(gobj);
        turbo_was_cb = NULL;
    }
}

static bool turbo_item_throw(Fighter_GObj* gobj)
{
    return ftCo_80095328(gobj, NULL);
}

typedef struct { int move; bool (*check)(Fighter_GObj*); } TurboCheck;
static const TurboCheck turbo_ground[] = {
    { MOVE_S_SPECIAL, ftCo_SpecialS_CheckInput }, { MOVE_U_SPECIAL, ftCo_Attack100_CheckInput },
    { MOVE_N_SPECIAL, ftCo_800D6824 },            { MOVE_D_SPECIAL, ftCo_800D68C0 },
    { MOVE_ANY, ftCo_Catch_CheckInput },          { MOVE_F_SMASH, ftCo_AttackS4_CheckInput },
    { MOVE_U_SMASH, ftCo_AttackHi4_CheckInput },  { MOVE_D_SMASH, ftCo_AttackLw4_CheckInput },
    { MOVE_F_TILT, ftCo_AttackS3_CheckInput },    { MOVE_U_TILT, ftCo_AttackHi3_CheckInput },
    { MOVE_D_TILT, ftCo_AttackLw3_CheckInput },   { MOVE_ANY, ftCo_80099794 },
    { MOVE_ANY, ftFx_AppealS_CheckInput },        { MOVE_ANY, ftCo_800DE9D8 },
    { MOVE_ANY, ftCo_Jump_CheckInput },           { MOVE_ANY, ftCo_Dash_CheckInput },
    { MOVE_ANY, ftCo_Turn_CheckInput },
};
static const TurboCheck turbo_air[] = {
    { MOVE_ANY, turbo_item_throw }, { MOVE_ANY, ftCo_800D7100 }, { MOVE_N_AIR, ftCo_800C3B10 },
    { MOVE_ANY, ftCo_800D705C },    { MOVE_ANY, ftPe_8011BA54 }, { MOVE_ANY, ftCo_800CB870 },
};

static int turbo_table(Fighter_GObj* gobj, int move, const TurboCheck* t, int n)
{
    int i;
    for (i = 0; i < n; i++) {
        if (t[i].move != move && t[i].check(gobj)) {
            return 1;
        }
    }
    return 0;
}

/* Cancels into what the player asks for; 1 when it did. */
static int turbo_cancel(Fighter* fp, int move)
{
    Fighter_GObj* gobj = fp->gobj;
    const f32 x = fp->input.lstick[0].x, y = fp->input.lstick[0].y;
    if (fp->ground_or_air == GA_Ground) {
        if (turbo_table(gobj, move, turbo_ground, ARRAY_SIZE(turbo_ground))) {
            return 1;
        }
        /* A jab only with the stick at rest: with a direction it would be the tilt that just hit. */
        return move != MOVE_JAB && ABS(x) < p_ftCommonData->attackhi3_stick_threshold_y &&
               ABS(y) < p_ftCommonData->attackhi3_stick_threshold_y &&
               ftCo_Attack1_CheckInput(gobj);
    }
    if ((fp->input.pressed_buttons & HSD_PAD_A) || ftCo_800DF478(fp)) {
        const int aerial = ftCo_AttackAir_GetMsidFromCStick(fp) - ftCo_MS_AttackAirN;
        if (aerial < 0 || aerial > 4 || MOVE_N_AIR + aerial == move) {
            return 0;
        }
        ftCo_AttackAir_CheckItemThrowInput(gobj);
        return 1;
    }
    if (fp->input.pressed_buttons & HSD_PAD_B) {
        int special;
        if (fp->x686 == 0 && y > p_ftCommonData->x21C) {
            special = MOVE_U_SPECIAL;
        } else if (fp->x687 == 0 && y < -p_ftCommonData->x21C) {
            special = MOVE_D_SPECIAL;
        } else if (fp->x688 == 0 && ABS(x) > p_ftCommonData->x218) {
            special = MOVE_S_SPECIAL;
        } else if (fp->x689 == 0) {
            special = MOVE_N_SPECIAL;
        } else {
            return 0;
        }
        if (special == move) {
            return 0;
        }
        ftCo_SpecialAir_CheckInput(gobj);
        return 1;
    }
    return turbo_table(gobj, move, turbo_air, ARRAY_SIZE(turbo_air));
}

static void turbo_effect(Fighter_GObj* gobj, int id, Fighter_Part part)
{
    Vec3 at = { 0.0f, 0.0f, 0.0f }, spread = { 0.0f, 0.0f, 0.0f };
    ftCo_8009F834(gobj, id, part, 0, 0, &at, &spread, 0.0f);
}

static void turbo_input_one(Turbo* t)
{
    Fighter* fp = GET_FIGHTER(t->gobj);
    if (fp->x221C_b6) {   /* hit */
        t->left = 0;
        return;
    }
    if (t->left <= 0) {
        return;
    }
    t->left--;
    if (fp->x1A5C != NULL || fp->victim_gobj != NULL) {
        return;
    }
    turbo_was_cb = fp->x21EC;
    fp->x21EC = turbo_leave_move;
    if (fp->x2219_b5) {   /* in hitlag the game reads no new presses: they are worked out here */
        const HSD_Pad held = fp->input.held_buttons[0], was = fp->input.held_buttons[1];
        fp->input.pressed_buttons = held & ~was;
        fp->input.released_buttons = was & ~held;
        Fighter_UnkIncrementCounters_8006ABEC(t->gobj);
    }
    if (turbo_cancel(fp, t->move)) {
        Fighter_Part head;
        t->left = 0;
        ftCo_800C0200(fp, 1);
        turbo_effect(t->gobj, 1017, 0);
        turbo_effect(t->gobj, 1011, 0);
        head = ftParts_GetBoneIndex(fp, 35) & 0xFF;
        turbo_effect(t->gobj, 15, head == 0xFF ? 0 : head);
        Ground_801C53EC(237);
    }
    if (t->left == 0) {
        ftCo_800C0200(fp, 1);
    }
    fp->x21EC = turbo_was_cb;
}

static void turbo_give(Turbo* t, Fighter* fp, int move)
{
    t->held = NULL;
    if (turbo_flash != NULL && Fighter_804D653C[fp->x408.x28_colanim.i].unk4 <= turbo_flash->unk4) {
        /* As the game starts one of its own (lb_800144C8), standing in as its number 1. */
        fp->x408.x28_colanim.i = 1;
        fp->x408.x4_pri = 0;
        fp->x408.x8_ptr1 = DP(turbo_flash->unk);
        fp->x408.x0_timer = 0;
        fp->x408.xC_loop = 0;
        fp->x408.x7C_color_enable = fp->x408.x7C_flag2 = false;
    }
    t->left = TURBO_FRAMES;
    t->move = move >= 3 && move <= 5 ? MOVE_JAB : move;
}

static void turbo_hits_one(Turbo* t)
{
    Fighter* fp = GET_FIGHTER(t->gobj);
    Fighter_GObj* hit = fp->x2094;
    const HSD_GObj* from;
    if (fp->x221F_b1) {
        return;
    }
    if (fp->x2219_b1 && fp->motion_id != ftCo_MS_Rebirth && fp->motion_id != ftCo_MS_RebirthWait) {
        t->left = 0;   /* out */
    } else if (hit != NULL && fp->x1A5C == NULL && !fp->x221C_b6) {
        fp->x2094 = NULL;
        if (t->held != NULL) {   /* let go of: a throw */
            turbo_give(t, fp, fp->x2068_attackID);
            return;
        }
        from = GET_FIGHTER(hit)->dmg.x1868_source;
        if (fp->x1064_thrownHitbox.owner == NULL && from != NULL && fp->x2068_attackID != 50 && fp->x2068_attackID != 51) {
            if (from->classifier == HSD_GOBJ_CLASS_FIGHTER) {
                turbo_give(t, fp, fp->x2068_attackID);
                return;
            }
            if (from->classifier == HSD_GOBJ_CLASS_ITEM && from->user_data != NULL && mu_item_strikes(from->user_data)) {
                turbo_give(t, fp, ((Item*) from->user_data)->xD88_attackID);
                return;
            }
        }
    }
    t->held = fp->x1A5C;
}

/* The fighters in the match, in the game's order; one that is gone has no turn. */
static void turbo_each(void (*one)(Turbo*))
{
    HSD_GObj* g;
    HSD_GObj* next;
    for (g = HSD_GObjPLinkHead[HSD_GOBJ_PLINK_FIGHTER]; g != NULL; g = next) {
        int i;
        next = g->next;
        for (i = 0; i < turbo_count; i++) {
            if (turbos[i].gobj == g) {
                one(&turbos[i]);
                break;
            }
        }
    }
}

/* Priority 3, after the fighters read their controllers. */
static void turbo_input(HSD_GObj* gobj)
{
    (void) gobj;
    turbo_each(turbo_input_one);
}

/* Priority 13, after the frame's hits. */
static void turbo_hits(HSD_GObj* gobj)
{
    (void) gobj;
    turbo_each(turbo_hits_one);
}

/* The match's fighters are made. */
void mu_turbo_spawned(void)
{
    HSD_GObj* g;
    if (!turbo_on) {
        return;
    }
    turbo_flash = mu_akaneia_art(AK_TURBO);
    for (g = HSD_GObjPLinkHead[HSD_GOBJ_PLINK_FIGHTER]; g != NULL && turbo_count < TURBO_FIGHTERS; g = g->next) {
        turbos[turbo_count++].gobj = g;
    }
    g = GObj_Create(15, 14, 0);
    HSD_GObj_SetupProc(g, turbo_input, 3);
    HSD_GObj_SetupProc(g, turbo_hits, 13);
}
