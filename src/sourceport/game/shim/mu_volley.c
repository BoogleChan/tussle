/* Volleyball Mode (a lobby room's game mode, the user, 2026-12-22): the Akaneia Build's Volleyball, from its 1.0.1 court
 * GrMVb.dat. This file is the match and the court; mu_volley_ball.c is the ball.
 *
 * - Two sides, a net between them. A side scores when the ball lands on the other half, when the other side touches it
 *   more than 4 times in a row, or when the other side leaves its serve for 8 seconds.
 * - Points to 11; at 10 each it is deuce, and the advantage comes before the point. 3 games win the match.
 * - Nobody takes damage and nobody hits the other side: a hitbox that reaches over the net is cancelled.
 * - One player alone: practice. The ball comes back by itself and nothing is counted.
 * - Three or more: the arena is drawn a tenth larger, as Akaneia's.
 *
 * Ours, where Akaneia's plays badly in a room: the sides are given out before anyone starts (teams, or players in port
 * order, take left and right) instead of read from where each fighter happened to start, so two teams are never
 * on one half; a match without teams for three or four has one winner on the results screen, the one with the most
 * touches on the side that won, not a Sudden Death. The results show the games won.
 *
 * Akaneia's court is served as TCE/GrMVb.dat, its sounds as TCE/volley.ssm: built on the player's PC, the pieces Melee
 * made read from their disc (../akaneia/assets/README.md). The match keeps Dream Land N64 as its stage number (the court
 * was made from that stage's settings, and only it has them in the file), so replays stay readable by Slippi's tools;
 * only the stage's code and file are swapped, while the mode is on.
 *
 * The rules follow Akaneia's compiled code as Melee Unlocked 1.0.95 read it into C (mexstages/volleyball,
 * GPL-2.0-or-later); its parry, which Akaneia ships turned off, and its developer menu are left out. The mode travels in
 * the match's rules as War Mode does (mu_war.c), so replays and viewers play it. All state is these files' statics and
 * the game's own objects: part of the rollback snapshots. Design: docs/volleyball-mode-2026-12-22.md.
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include <math.h>
#include <string.h>
#include <dolphin/dvd.h>
#include <dolphin/mtx.h>
#include <dolphin/os.h>
#include <melee/cm/camera.h>
#include <melee/ef/efsync.h>
#include <melee/ft/fighter.h>
#include <melee/ft/types.h>
#include <melee/gm/forward.h>
#include <melee/gm/gm_1A3F.h>
#include <melee/gm/gmvs.h>
#include <melee/gm/types.h>
#include <melee/gr/granime.h>
#include <melee/gr/grcorneria.h>
#include <melee/gr/grlib.h>
#include <melee/gr/ground.h>
#include <melee/gr/grzakogenerator.h>
#include <melee/gr/inlines.h>
#include <melee/gr/stage.h>
#include <melee/gr/types.h>
#include <melee/if/ifstatus.h>
#include <melee/it/inlines.h>
#include <melee/it/item.h>
#include <melee/it/types.h>
#include <melee/lb/lb_00B0.h>
#include <melee/lb/lb_00F9.h>
#include <melee/lb/lb_0195.h>
#include <melee/lb/lbaudio_ax.h>
#include <melee/lb/lbcollision.h>
#include <melee/lb/lbdvd.h>
#include <melee/mn/types.h>
#include <melee/mp/mplib.h>
#include <melee/pl/player.h>
#include <mu_native.h>
#include <sysdolphin/baselib/aobj.h>
#include <sysdolphin/baselib/axdriver.h>
#include <sysdolphin/baselib/gobj.h>
#include <sysdolphin/baselib/gobjproc.h>
#include <sysdolphin/baselib/jobj.h>
#include <sysdolphin/baselib/random.h>
#include <sysdolphin/baselib/synth.h>
#include "mu_tennis.h"
#include "mu_volley.h"

#define VOLLEY_MAGIC 0x564C5931u   /* "VLY1" */
#define VOLLEY_MAGIC_ONE 0x564C5932u   /* "VLY2": one game wins the match (the contest's) */
#define VOLLEY_RANK 0x200000       /* a standing's score: past Tennis Mode's (mu_tennis.c) */
#define VOLLEY_SONG 0x53           /* target.hps, Break the Targets, as Akaneia has it */
#define VOLLEY_COURT "/TCE/GrMVb.dat"
#define VOLLEY_SOUNDS "/TCE/volley.ssm"
#define VOLLEY_BANK 61             /* Akaneia's number for its sounds: Melee's own end at 54 */
#define VOLLEY_AUDIO_BANK 3        /* audio memory of its own, past the game's three (lb/lbaudio_ax.c) */

#define SCORE_MAX 11
#define GAMES_MAX 3
#define TOUCHES_MAX 4
#define POINT_WAIT 45
#define SERVE_TIME 480
#define SERVE_DANGER 336
#define CHEER_RALLY 6
#define CROWD_UPSET 0x148
#define CROWD_CHEER 0x147
#define ANNOUNCE_GAME 0x145
#define POINT_SERVE 0x24           /* stage points: the left serve, the right, the net */
#define POINT_NET 0x26
#define NET_BAND 5.0F              /* items other than the ball that move this near to the net go */
#define CEILING_LINE 0
#define SLOTS 6

/* The stage's models */
enum { M_ARENA, M_COURT, M_JUDGE, M_NET, M_BOARD, M_MARKER, M_CEILING, M_BLIMP, M_DEUCE, M_END };
enum { J_BEFORE, J_SERVE, J_RALLY, J_POINT, J_OVER };

static int volley_on;
static s8 volley_need = GAMES_MAX;  /* games that win the match */
static u8 volley_state;
static u8 volley_single;            /* one player: practice */
static s8 volley_sides[SLOTS];      /* each player's half; -1 no player */
static s32 volley_score[2], volley_adv[2], volley_games[2];
static s32 volley_touched[SLOTS];
static HSD_GObj* volley_ball;
static s32 volley_wait, volley_server, volley_last, volley_rally;
static u8 volley_board_new;         /* the board has something new to show */
static s32 volley_blimp;            /* frames to the next one */
static u8 volley_blimp_at, volley_blimp_order[8];
static HSD_GObj* volley_marked;     /* the ball under the serve marker */
static s32 volley_mark_frames;
static u8 volley_mark_side, volley_mark_done;
static Vec3 volley_net_rest, volley_net_push;
static s32 volley_deuce_frames;

/* ---- the match ---- */

void mu_volley_rules(StartMeleeRules* rules)
{
    rules->x1C_pad[0] = VOLLEY_MAGIC;
    rules->match_kind = 0;      /* no stocks and no clock: the games won end it */
    rules->is_stock = 0;
    rules->x0_3 = 0;
    rules->timer_enabled = 0;
    rules->timer_counts_up = 1;
    rules->x2_5 = 0;            /* no "SCORE -1" over a fall: it is not the score here */
    rules->x5_2 = 1;            /* fighters don't hit each other */
}

void mu_volley_rules_one(StartMeleeRules* rules)
{
    mu_volley_rules(rules);
    rules->x1C_pad[0] = VOLLEY_MAGIC_ONE;
}

int mu_volley_here(void)
{
    return DVDConvertPathToEntrynum(VOLLEY_COURT) >= 0;
}

int mu_volley_points(int slot, int* won)
{
    const int side = vly_side_of(slot);
    *won = side >= 0 && volley_state == J_OVER && volley_games[side] == volley_need;
    return side < 0 ? 0 : volley_score[side];
}

void mu_volley_match_start(const StartMeleeRules* rules)
{
    mu_hoops_match_start(rules);
    mu_hill_match_start(rules);
    mu_knockback_match_start(rules);
    volley_need = rules->x1C_pad[0] == VOLLEY_MAGIC_ONE ? 1 : GAMES_MAX;
    volley_on = (rules->x1C_pad[0] == VOLLEY_MAGIC || volley_need == 1) && (gm_GetCurrentGameMode() == GM_VS || mu_replay_on());
    if (volley_on && (!mu_volley_here() || rules->stkind != St_Kind_OldPupupu)) {
        OSReport("volleyball: %s; a plain match\n", rules->stkind != St_Kind_OldPupupu ? "another stage was chosen" : "its court is not there");
        volley_on = 0;
    }
    volley_state = J_BEFORE;
    volley_single = 0;
    memset(volley_sides, -1, sizeof volley_sides);
    memset(volley_score, 0, sizeof volley_score);
    memset(volley_adv, 0, sizeof volley_adv);
    memset(volley_games, 0, sizeof volley_games);
    memset(volley_touched, 0, sizeof volley_touched);
    volley_ball = NULL;
    volley_marked = NULL;
    volley_rally = 0;
    volley_last = -1;
    volley_board_new = 0;
}

int mu_volley_now(void)
{
    return volley_on;
}

/* The stage's code and file: the court's in place of Dream Land N64's (gr/stage.c). */
int mu_volley_grkind(int grkind)
{
    return volley_on && grkind == Gr_Kind_OldPupupu ? Gr_Kind_Unk26 : mu_hoops_grkind(grkind);
}

int mu_volley_song(int song)
{
    return volley_on ? VOLLEY_SONG : mu_contest_song(song);
}

static int volley_plays(int slot)
{
    return Player_GetPlayerSlotType(slot) != Gm_PKind_NA;
}

/* Left and right in turn: the players in port order, or the teams (red is always on the left and blue on the right, as the
 * board's two marks are; green takes the place of the one that isn't there). */
int mu_volley_deal(s8* sides)
{
    const int teams = gm_8016B168();
    static const u8 order[3] = { 0, 2, 1 };   /* red, green, blue */
    s8 team_side[8];
    int slot, i, next = 0, n = 0;
    memset(team_side, 0, sizeof team_side);
    for (i = 0; teams && i < 3; i++) {
        for (slot = 0; slot < SLOTS && !(volley_plays(slot) && Player_GetTeam(slot) == order[i]); slot++) {
        }
        if (slot < SLOTS) {
            team_side[order[i]] = (s8) (next++ & 1);
        }
    }
    for (slot = 0; slot < SLOTS; slot++) {
        sides[slot] = -1;
        if (!volley_plays(slot)) {
            continue;
        }
        n++;
        sides[slot] = teams ? team_side[Player_GetTeam(slot) & 7] : (s8) (next++ & 1);
    }
    return n;
}

/* Where a player starts (gm/gmvs.c, after the game has placed them): the court's starting points on their half. */
void mu_volley_place(int slot)
{
    Vec3 net, pos, at[4];
    int i, k = 0, n = 0;
    if (mu_contest_place(slot) || mu_hoops_place(slot)) {   /* they have places of their own */
        return;
    }
    if (!volley_on || slot < 0 || slot >= SLOTS) {
        return;
    }
    volley_single = mu_volley_deal(volley_sides) == 1;
    if (volley_sides[slot] < 0) {
        return;
    }
    for (i = 0; i < slot; i++) {
        k += volley_sides[i] == volley_sides[slot];
    }
    Ground_801C2D24(POINT_NET, &net);
    for (i = 0; i < 4; i++) {
        if (Ground_801C2D24(i, &pos) && !(pos.x < net.x) == volley_sides[slot]) {
            at[n++] = pos;
        }
    }
    if (n == 0) {
        Ground_801C2D24(POINT_SERVE + volley_sides[slot], &at[n++]);
    }
    pos = at[k % n];
    if (k >= n) {
        pos.x += volley_sides[slot] ? 8.0F : -8.0F;
    }
    pos.z = 0.0F;
    Player_80032768(slot, &pos);
    Player_LoadPlayerCoords(slot, &pos);
    Player_SetFacingDirection(slot, volley_sides[slot] ? -1.0F : 1.0F);
}

int vly_side_of(int slot)
{
    return slot >= 0 && slot < SLOTS ? volley_sides[slot] : -1;
}

void vly_touched(int slot)
{
    if (slot >= 0 && slot < SLOTS && volley_touched[slot] < 0x1FF) {
        volley_touched[slot]++;
    }
}

int mu_volley_won(void)
{
    return (volley_on && volley_state == J_OVER) || mu_hoops_won() || mu_hill_won();
}

/* The standings (from mu_tennis_standings, gm/gm_1601.c): the games won, then the points of the last game, then the
 * touches, then the port. Never level: volleyball has no Sudden Death. */
void mu_volley_standings(MatchEnd* end, int teams)
{
    int i, j;
    mu_hoops_standings(end, teams);
    mu_hill_standings(end, teams);
    if (!volley_on || end->match_kind != 0) {
        return;
    }
    for (i = 0; i < SLOTS; i++) {
        int side, touches = 0, score;
        if (end->player_standings[i].pkind == Gm_PKind_NA || (side = vly_side_of(i)) < 0) {
            continue;
        }
        for (j = 0; j < SLOTS; j++) {
            if (j == i || (teams && end->player_standings[j].pkind != Gm_PKind_NA &&
                           end->player_standings[j].team == end->player_standings[i].team))
            {
                touches += volley_touched[j];
            }
        }
        score = VOLLEY_RANK | (volley_games[side] & 3) << 17 | (volley_score[side] & 15) << 13 |
                (touches > 0x1FF ? 0x1FF : touches) << 4;
        if (!teams) {
            end->player_standings[i].score = score | (15 - i);
        } else if (end->is_teams == 1) {
            const int team = end->player_standings[i].team;
            end->team_standings[team].score = score | (15 - team);
        }
    }
}

int mu_volley_shown(int score)
{
    return score >= VOLLEY_RANK && score < 2 * VOLLEY_RANK ? (score >> 17) & 3 : mu_hoops_shown(mu_hill_shown(score));
}

/* ---- sounds ---- */

/* The 13 scripts of Akaneia's bank (its smash2.sem): which sample, reverb, pitch, priority, volume, end. Disc order. */
#define W(x) __builtin_bswap32(x)
static const u32 volley_hit[5][6] = {
    { W(0x01000618), W(0x10000001), W(0x0C00FF9C), W(0x0400000F), W(0x07000096), W(0x0E000000) },
    { W(0x01000618), W(0x10000014), W(0x0C000000), W(0x0400000F), W(0x07000096), W(0x0E000000) },
    { W(0x01000618), W(0x10000001), W(0x0C000064), W(0x0400000F), W(0x07000096), W(0x0E000000) },
    { W(0x01000618), W(0x10000001), W(0x0C0000C8), W(0x0400000F), W(0x07000096), W(0x0E000000) },
    { W(0x0100061A), W(0x10000001), W(0x0C000190), W(0x0400000F), W(0x060000CC), W(0x0E000000) },
};
static const u32 volley_bounce[5][6] = {
    { W(0x01000617), W(0x10000001), W(0x0C000000), W(0x0400000F), W(0x060000CC), W(0x0E000000) },
    { W(0x01000617), W(0x10000001), W(0x0C00001E), W(0x0400000F), W(0x060000CC), W(0x0E000000) },
    { W(0x01000617), W(0x10000001), W(0x0C00003C), W(0x0400000F), W(0x060000CC), W(0x0E000000) },
    { W(0x01000617), W(0x10000001), W(0x0C00005A), W(0x0400000F), W(0x060000CC), W(0x0E000000) },
    { W(0x01000617), W(0x10000001), W(0x0C000078), W(0x0400000F), W(0x060000CC), W(0x0E000000) },
};
static const u32 volley_calls[3][5] = {
    { W(0x01000619), W(0x10000001), W(0x0400000F), W(0x060000CC), W(0x0E000000) },
    { W(0x0100061B), W(0x10000001), W(0x0400000F), W(0x060000CC), W(0x0E000000) },
    { W(0x0100061C), W(0x06000080), W(0x0E000000) },
};
#undef W

/* The script of a sound past the game's banks (sysdolphin/baselib/axdriver.c); NULL: not one of these. */
const void* mu_volley_script(int sound)
{
    const int id = sound - VOLLEY_BANK * 10000;
    if (id < 0 || id > VLY_SFX_DEUCE) {
        return mu_hoops_script(sound);
    }
    return id < VLY_SFX_BOUNCE ? volley_hit[id]
           : id < VLY_SFX_POINT ? volley_bounce[id - VLY_SFX_BOUNCE] : volley_calls[id - VLY_SFX_POINT];
}

void vly_sfx(int id)
{
    HSD_AudioSFXStartParam(VOLLEY_BANK * 10000 + id, 0xFE, 0x80, 0, 7);
}

static int volley_sounds_in;

void vly_deuce_sound(void)
{
    if (volley_sounds_in) {
        vly_sfx(VLY_SFX_DEUCE);
    }
}

/* With the match's other sounds (lb/lbaudio_ax.c). Once: their memory is their own, and nothing else is put there. */
static void volley_sounds(void)
{
    if (!(volley_on || mu_tennis_now()) || volley_sounds_in || DVDConvertPathToEntrynum(VOLLEY_SOUNDS) < 0) {
        return;
    }
    volley_sounds_in = 1;
    HSD_SynthSFXLoad(VOLLEY_SOUNDS, VOLLEY_AUDIO_BANK, NULL, 0);
    HSD_SynthSFXWaitForLoadCompletion(lb_800195D0);
}

void mu_volley_sounds(void)
{
    volley_sounds();
    mu_hoops_sounds();
}

/* ---- the judge ---- */

static f32 volley_net_x(void)
{
    Vec3 net;
    Ground_801C2D24(POINT_NET, &net);
    return net.x;
}

static void volley_burst(void)
{
    HSD_GObj* board = Ground_GetMapGObj(M_BOARD);
    int i;
    for (i = 0; i < 10; i++) {
        Vec3 pos;
        f32 r;
        lb_8000B1CC(Ground_801C3FA4(board, 0xF), NULL, &pos);
        r = HSD_Randf() * -20.0F;
        pos.x += r + (f32) HSD_Randi(40);
        r = HSD_Randf() * -20.0F;
        pos.y += r + (f32) HSD_Randi(40);
        grLib_801C96F8(0x7532, 0x1E, &pos);
        pos.x = -pos.x;
        grLib_801C96F8(0x7532, 0x1E, &pos);
    }
}

/* A point for `scorer`; the other side serves. */
static void volley_point(int scorer)
{
    const int other = !scorer;
    volley_state = J_POINT;
    volley_wait = POINT_WAIT;
    if (volley_single) {
        return;
    }
    volley_server = other;
    if (volley_score[0] == SCORE_MAX - 1 && volley_score[1] == SCORE_MAX - 1) {
        if (volley_adv[scorer]) {
            volley_score[scorer]++;
        } else if (volley_adv[other]) {
            volley_adv[other] = 0;
        } else {
            volley_adv[scorer] = 1;
        }
    } else {
        volley_score[scorer]++;
        if (volley_score[0] == SCORE_MAX - 1 && volley_score[1] == SCORE_MAX - 1) {
            vly_map(M_DEUCE);
        }
    }
    volley_board_new = 1;
    if (volley_score[scorer] == SCORE_MAX) {
        vly_sfx(VLY_SFX_GAME);
        Ground_801C53EC(ANNOUNCE_GAME);
        volley_burst();
        return;
    }
    vly_sfx(VLY_SFX_POINT);
    if (volley_rally == 0) {
        lbAudioAx_8002411C(CROWD_UPSET);
    } else if (volley_rally >= CHEER_RALLY) {
        lbAudioAx_8002411C(CROWD_CHEER);
    }
}

static void volley_serve(int side)
{
    if (volley_ball != NULL) {
        Item_8026A8EC(volley_ball);
    }
    volley_rally = 0;
    volley_last = -1;
    volley_ball = vly_ball_make(side);
    volley_server = side;
    volley_marked = volley_ball;
    volley_mark_side = (u8) side;
    volley_mark_done = 0;
    volley_mark_frames = 0;
    {
        HSD_JObj* mark = GET_JOBJ(vly_map(M_MARKER));
        mark->translate = vly_serve_point(side);
        HSD_JObjSetMtxDirtySub(mark);
    }
    volley_state = J_SERVE;
    volley_board_new = 1;
}

/* A game won ends the match at the third (or the first: volley_need), else the next one starts. */
static void volley_next(void)
{
    const int won = volley_score[0] == SCORE_MAX ? 0 : volley_score[1] == SCORE_MAX ? 1 : -1;
    if (won >= 0) {
        volley_games[won]++;
        volley_board_new = 1;
        if (volley_games[won] == volley_need) {
            volley_state = J_OVER;   /* mu_volley_won: the engine's own GAME! */
            return;
        }
        memset(volley_score, 0, sizeof volley_score);
        memset(volley_adv, 0, sizeof volley_adv);
    }
    volley_serve(volley_server);
}

static void volley_play(void)
{
    int side;
    const int touches = vly_ball_touches(volley_ball, &side);
    if (volley_last != side) {
        volley_last = side;
        volley_rally++;
        volley_board_new = 1;
    }
    if (touches > TOUCHES_MAX) {
        vly_ball_explode(volley_ball);
        lbAudioAx_8002411C(CROWD_UPSET);
        volley_point(side == 0);
        return;
    }
    if (vly_ball_take_landed(volley_ball)) {
        const int half = !(GET_ITEM(volley_ball)->pos.x < volley_net_x());
        if (volley_single && half != volley_server) {
            vly_ball_return(volley_ball, half ? 1.0F : -1.0F);
            return;
        }
        volley_point(!half);
        vly_ball_outplay(volley_ball);
    }
}

/* Items other than the ball that move by the net go. */
static void volley_items(f32 net)
{
    HSD_GObj* gobj = HSD_GObjPLinkHead[9];
    while (gobj != NULL) {
        HSD_GObj* next = gobj->next;
        const Item* ip = GET_ITEM(gobj);
        if (gobj != volley_ball && ip->pos.x > net - NET_BAND && ip->pos.x < net + NET_BAND &&
            (ip->x40_vel.x != 0.0F || ip->x40_vel.y != 0.0F))
        {
            Item_8026A8EC(gobj);
        }
        gobj = next;
    }
}

/* A hitbox that reaches over the net is cancelled; every other counts as having hit each fighter across it already.
 * Nobody keeps damage, and no move goes stale. */
static void volley_fighters(f32 net)
{
    HSD_GObj *f, *o;
    int k;
    for (f = HSD_GObjPLinkHead[8]; f != NULL; f = f->next) {
        Fighter* fp = GET_FIGHTER(f);
        const int side = vly_side_of(fp->player_idx);
        for (k = 0; k < 4; k++) {
            HitCapsule* hit = &fp->x914[k];
            const f32 half = hit->scale * 0.5F;
            if (hit->state == HitCapsule_Disabled || side < 0) {
                continue;
            }
            if (side == 0 ? hit->x4C.x + half > net || hit->x58.x + half > net
                          : hit->x4C.x - half < net || hit->x58.x - half < net)
            {
                hit->state = HitCapsule_Disabled;
                efSync_Spawn(0x41C, NULL, &hit->x4C);
                HSD_AudioSFXStartParam(0x6A, 0x80, 0x80, 0x9C, 7);
                continue;
            }
            for (o = HSD_GObjPLinkHead[8]; o != NULL; o = o->next) {
                Fighter* other = GET_FIGHTER(o);
                if (o != f && vly_side_of(other->player_idx) != side && !lbColl_8000ACFC(other, hit)) {
                    lbColl_80008688(hit, 0, other);
                }
            }
        }
        fp->dmg.x1830_percent = 0.0F;
        Player_SetHUDDamage(fp->player_idx, 0);
    }
    for (k = 0; k < SLOTS; k++) {
        if (volley_plays(k)) {
            memset(Player_GetStaleMoveTableIndexPtr(k), 0, 0x2C);
        }
    }
}

static void volley_judge(HSD_GObj* gobj)
{
    const f32 net = volley_net_x();
    (void) gobj;
    ifStatus_802F6898();
    switch (volley_state) {
    case J_SERVE:
        if (vly_ball_served(volley_ball)) {
            volley_state = J_RALLY;
        }
        break;
    case J_RALLY: volley_play(); break;
    case J_POINT:
        if (--volley_wait <= 0) {
            volley_next();
        }
        break;
    default: break;
    }
    volley_items(net);
    volley_fighters(net);
}

/* Go: the first serve, for a random side. */
static void volley_go(HSD_GObj* gobj)
{
    int slot;
    (void) gobj;
    if (volley_single) {
        for (slot = 0; slot < SLOTS && volley_sides[slot] < 0; slot++) {
        }
        volley_serve(vly_side_of(slot));
    } else {
        volley_serve(HSD_Randi(2));
    }
}

static void volley_judge_made(HSD_GObj* gobj)
{
    Ground* gp = HSD_GObjGetUserData(gobj);
    int i;
    grAnime_801C8138(gobj, gp->map_id, 0);
    volley_blimp = HSD_Randi(600) + 1200;
    volley_blimp_at = 0;
    for (i = 0; i < 8; i++) {
        volley_blimp_order[i] = (u8) i;
    }
    for (i = 0; i < 8; i++) {
        const int j = HSD_Randi(8);
        const u8 was = volley_blimp_order[i];
        volley_blimp_order[i] = volley_blimp_order[j];
        volley_blimp_order[j] = was;
    }
    HSD_GObj_SetupProc(gobj, volley_judge, 0xC);
    Ground_InitMapColl(GET_JOBJ(gobj), gp->map_id);
}

/* A blimp every 20 to 30 seconds, on the next of its shuffled ways. */
static void volley_judge_frame(HSD_GObj* gobj)
{
    if (Ground_GetMapGObj(M_BLIMP) == NULL && --volley_blimp <= 0) {
        HSD_GObj* blimp = vly_map(M_BLIMP);
        grAnime_801C8138(blimp, ((Ground*) HSD_GObjGetUserData(blimp))->map_id, volley_blimp_order[volley_blimp_at]);
        volley_blimp_at = (volley_blimp_at + 1) & 7;
        volley_blimp = HSD_Randi(600) + 1200;
    }
    Ground_UpdateMapColl(gobj);
    lb_800115F4();
}

/* ---- the net: its joint is pushed by the ball and springs back ---- */

static void volley_net_think(HSD_GObj* gobj)
{
    HSD_JObj* joint = Ground_801C3FA4(gobj, 2);
    Vec3 off;
    if (volley_ball != NULL && vly_ball_take_net_hit(volley_ball)) {
        const Item* ip = GET_ITEM(volley_ball);
        const f32 angle = atan2f(volley_net_rest.y - ip->pos.y, volley_net_rest.x - ip->pos.x);
        f32 speed = sqrtf(ip->x40_vel.x * ip->x40_vel.x + ip->x40_vel.y * ip->x40_vel.y);
        if (speed > 6.0F) {
            speed = 6.0F;
        }
        volley_net_push.x = 2.0F * (cosf(angle) * speed);
        volley_net_push.y = 2.0F * (sinf(angle) * speed);
    }
    PSVECAdd(&joint->translate, &volley_net_push, &joint->translate);
    PSVECSubtract(&joint->translate, &volley_net_rest, &off);
    volley_net_push.x = 0.9F * (volley_net_push.x - off.x * 0.3F);
    volley_net_push.y = 0.9F * (volley_net_push.y - off.y * 0.3F);
    HSD_JObjSetMtxDirtySub(joint);
}

static void volley_net_made(HSD_GObj* gobj)
{
    memset(&volley_net_push, 0, sizeof volley_net_push);
    lb_8000B1CC(Ground_801C3FA4(gobj, 2), NULL, &volley_net_rest);
    HSD_GObj_SetupProc(gobj, volley_net_think, 0xC);
}

/* ---- the score board ---- */

static void volley_digit(HSD_GObj* board, int joint, int frame)
{
    HSD_JObj* jobj = Ground_801C3FA4(board, joint);
    HSD_JObjReqAnimByFlags(jobj, 0x10, (f32) frame);
    HSD_JObjAnim(jobj);
    HSD_ForeachAnim(jobj, JOBJ_TYPE, TOBJ_MASK, HSD_AObjStopAnim, AOBJ_ARG_AOV, NULL, NULL);
}

static void volley_mark(HSD_GObj* board, int joint, int show)
{
    HSD_JObj* jobj = Ground_801C3FA4(board, joint);
    if (show) {
        HSD_JObjClearFlags(jobj, JOBJ_HIDDEN);
    } else {
        HSD_JObjSetFlags(jobj, JOBJ_HIDDEN);
    }
}

static void volley_board_made(HSD_GObj* gobj)
{
    HSD_JObj* jobj = GET_JOBJ(gobj);
    CmSubject* cam;
    Vec3 pos;
    grAnime_801C8138(gobj, ((Ground*) HSD_GObjGetUserData(gobj))->map_id, 0);
    HSD_JObjReqAnimAllByFlags(jobj, 0x10, 0.0F);
    HSD_JObjAnimAll(jobj);
    HSD_ForeachAnim(jobj, JOBJ_TYPE, TOBJ_MASK, HSD_AObjStopAnim, AOBJ_ARG_AOV, NULL, NULL);
    volley_mark(gobj, 7, 0);
    volley_mark(gobj, 8, 0);
    lb_8000B1CC(jobj, NULL, &pos);
    cam = Camera_80029020();   /* the camera keeps the board in view */
    if (cam != NULL) {
        cam->ext.h.x = cam->target_ext.h.x = -30.0F;
        cam->ext.h.y = cam->target_ext.h.y = 30.0F;
        cam->ext.v.x = cam->target_ext.v.x = 60.0F;
        cam->ext.v.y = cam->target_ext.v.y = 40.0F;
    }
}

static void volley_board_frame(HSD_GObj* gobj)
{
    int side, i;
    if (!volley_board_new) {
        return;
    }
    volley_board_new = 0;
    for (side = 0; side < 2; side++) {
        volley_digit(gobj, 1 + side * 2, volley_score[side] / 10 % 10);
        volley_digit(gobj, 2 + side * 2, volley_score[side] % 10);
        for (i = 0; i < GAMES_MAX; i++) {
            volley_digit(gobj, 9 + side * 3 + i, volley_games[side] > i);
        }
        volley_mark(gobj, 7 + side, volley_adv[side]);
    }
    volley_digit(gobj, 5, volley_rally / 10 % 10);
    volley_digit(gobj, 6, volley_rally % 10);
}

/* ---- the serve marker: coming, there (2: hurry), leaving ---- */

static void volley_look(HSD_GObj* gobj, int look)
{
    Ground* gp = HSD_GObjGetUserData(gobj);
    grAnime_801C8138(gobj, gp->map_id, look);
    gp->x20[1] = look;
}

static void volley_look_first(HSD_GObj* gobj)
{
    volley_look(gobj, 0);
}

static void volley_marker_frame(HSD_GObj* gobj)
{
    const int look = ((Ground*) HSD_GObjGetUserData(gobj))->x20[1];
    if (look == 3) {
        if (grAnime_801C83D0(gobj, 0, 7) == 1) {
            Ground_801C4A08(gobj);
        }
        return;
    }
    if (look == 0) {
        if (grAnime_801C84A4(gobj, 0, 7) == 1) {
            volley_look(gobj, 1);
        }
        return;
    }
    if (!volley_mark_done && volley_marked == volley_ball && !vly_ball_served(volley_ball)) {
        if (volley_single) {
            return;
        }
        if (++volley_mark_frames == SERVE_DANGER) {
            volley_look(gobj, 2);
        }
        if (volley_mark_frames < SERVE_TIME) {
            return;
        }
        vly_ball_explode(volley_ball);
        volley_point(!volley_mark_side);
    }
    volley_mark_done = 1;
    volley_look(gobj, 3);
}

/* ---- the ceiling: moves when the ball meets it; the blimp; the deuce sign ---- */

static void volley_ceiling_hit(void* data, int joint, CollData* coll, int x50, mpLib_GroundEnum kind, float f)
{
    Ground* gp = data;
    (void) joint;
    (void) coll;
    (void) x50;
    (void) kind;
    (void) f;
    if (gp->x20[1] != 1) {
        volley_look(gp->gobj, 1);
    }
}

static void volley_ceiling_made(HSD_GObj* gobj)
{
    volley_look(gobj, 0);
    mpJointSetCb2(CEILING_LINE, HSD_GObjGetUserData(gobj), volley_ceiling_hit);
}

static void volley_ceiling_frame(HSD_GObj* gobj)
{
    if (((Ground*) HSD_GObjGetUserData(gobj))->x20[1] == 1 && grAnime_801C83D0(gobj, 0, 7) == 1) {
        volley_look(gobj, 0);
    }
}

static void volley_leaves(HSD_GObj* gobj)   /* at its animation's end */
{
    if (grAnime_801C83D0(gobj, 0, 7) == 1) {
        Ground_801C4A08(gobj);
    }
}

static void volley_deuce_made(HSD_GObj* gobj)
{
    volley_look(gobj, 0);
    volley_deuce_frames = 0;
    gobj->render_cb = smashTaunt_801E24AC;
}

static void volley_deuce_frame(HSD_GObj* gobj)
{
    if (++volley_deuce_frames == 8) {
        vly_sfx(VLY_SFX_DEUCE);
    }
    volley_leaves(gobj);
}

/* ---- the stage ---- */

static bool volley_false(HSD_GObj* gobj)
{
    (void) gobj;
    return false;
}

static void volley_nothing(HSD_GObj* gobj)
{
    (void) gobj;
}

static void volley_arena_made(HSD_GObj* gobj)
{
    grAnime_801C8138(gobj, ((Ground*) HSD_GObjGetUserData(gobj))->map_id, 0);
}

static void volley_court_made(HSD_GObj* gobj)
{
    Ground_InitMapCollAndAnim(gobj);
}

static void volley_court_frame(HSD_GObj* gobj)
{
    Ground_UpdateMapColl(gobj);
}

static StageCallbacks volley_models[M_END + 1] = {
    { volley_arena_made, volley_false, volley_nothing, volley_nothing, 0 },
    { volley_court_made, volley_false, volley_court_frame, volley_nothing, 0 },
    { volley_judge_made, volley_false, volley_judge_frame, volley_nothing, 0 },
    { volley_net_made, volley_false, volley_nothing, volley_nothing, 0 },
    { volley_board_made, volley_false, volley_board_frame, volley_nothing, 0 },
    { volley_look_first, volley_false, volley_marker_frame, volley_nothing, 0 },
    { volley_ceiling_made, volley_false, volley_ceiling_frame, volley_nothing, 0 },
    { volley_nothing, volley_false, volley_leaves, volley_nothing, 0 },
    { volley_deuce_made, volley_false, volley_deuce_frame, volley_nothing, 0x20000000 },
    { 0 },
};

HSD_GObj* vly_map(int id)
{
    HSD_GObj* gobj = Ground_GetStageGObj(id);
    if (gobj != NULL) {
        Ground_SetupStageCallbacks(gobj, &volley_models[id]);
    }
    return gobj;
}

Vec3 vly_serve_point(int side)
{
    Vec3 at;
    Ground_801C2D24(POINT_SERVE + side, &at);
    return at;
}

static void volley_init(void)
{
    static const u8 larger[3] = { M_ARENA, M_JUDGE, M_CEILING };
    HSD_GObj* judge;
    int i;
    vly_map(M_ARENA);
    vly_map(M_COURT);
    judge = vly_map(M_JUDGE);
    vly_map(M_NET);
    vly_map(M_BOARD);
    vly_map(M_CEILING);
    Ground_801C10B8(judge, volley_go);
    if (gm_8016B558() > 2) {
        for (i = 0; i < 3; i++) {
            HSD_JObj* jobj = GET_JOBJ(Ground_GetMapGObj(larger[i]));
            jobj->scale.x *= 1.1F;
            jobj->scale.y *= 1.1F;
            jobj->scale.z *= 1.1F;
            HSD_JObjSetMtxDirtySub(jobj);
        }
    }
    Ground_801C39C0();
    Ground_801C3BB4();
}

static void volley_load(void)
{
    StartMeleeRules* rules = gm_GetStartMeleeRules();
    rules->timer_enabled = 0;
    rules->timer_counts_up = 0;
}

static void volley_start(void)
{
    grZakoGenerator_801CAE04(NULL);
}

static void volley_demo(int arg)
{
    (void) arg;
}

static bool volley_no(void)
{
    return false;
}

static DynamicsDesc* volley_line(enum_t line)
{
    (void) line;
    return NULL;
}

static bool volley_shadow(Vec3* pos, int arg, HSD_JObj* jobj)
{
    (void) pos;
    (void) arg;
    (void) jobj;
    return true;
}

StageData mu_volley_StageData = {
    Gr_Kind_Unk26, volley_models, VOLLEY_COURT, volley_init, volley_demo, volley_load,
    volley_start,  volley_no,     volley_line,  volley_shadow, 1,
};
