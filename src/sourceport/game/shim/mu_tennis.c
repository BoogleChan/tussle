/* Tennis Mode (a lobby room's game mode, the user, 2026-12-21; from the 20XX Hack Pack): the match in points. When one
 * side is left the game freezes for a moment, then everyone is back where the match started, at their starting percent,
 * and Ready and Go play again. 20XX puts them on the respawn platforms instead. It is a Time match (mu_lobby_match.c
 * tennis_setup), scored as in tennis (the rules agreed with the user, 2026-12-21 and 22):
 *
 * - A player who is knocked out stays out until the next point. The last one standing takes the point, whoever did the
 *   knocking out; in Team Battle the last team, with any of its players left.
 * - The last ones out on the same frame: a let, the point is played again. A star KO counts from the frame the player
 *   leaves, so the one left has the point even if they fall during the flight.
 * - Points: 0, 15, 30, 40. At 40 the next point wins the game, unless another side is at 40 too: then it gives the
 *   advantage, and the point after that wins. Someone else's point takes the advantage away; one who was at 40 stays
 *   there. A team shares one score.
 * - One game is the match: the board, then the engine's own GAME! (mu_tennis_won, gm/gmvs.c gm_GetMatchOutcome).
 * - Time up, whatever the points (the user, 2026-12-22): the side with the most players left wins, then the lowest
 *   percent (a team's players left added up). Level on both: the most points, then vanilla's Sudden Death. The results
 *   screen ranks by the same (mu_tennis_standings) and shows the points.
 * - The score is seen while the game is frozen after the point: the board (mu_tennis_board.c).
 * - At game point, so at 40 or with the advantage, the Break the Targets song plays, as Mario Tennis changes its music;
 *   at deuce, the stage's song from its start (the user, 2026-12-24). A point sounds as a trophy picked up, one that
 *   gives the advantage as the game's warning siren instead (the user, 2026-12-22). All come as the board's number changes: 40 frames after the KO, later
 *   than any rollback reaches, so a KO that is taken back never touched them.
 *
 * - Deuce has Volleyball Mode's sign and sound, over the board (the user, 2026-12-24). Reaching game point has the
 *   challenger screen's warning on that player's card (the user, 2026-12-26).
 * - Every point has the match's whole time (the user, 2026-12-24); the clock stands still from the KO to the next Go.
 * - Between points: every item, projectile and creature goes; transformations, copied abilities and stale moves are as
 *   at the start. The stage is set up again (gr/ground.c mu_Ground_Again), so its moving parts, timers and
 *   transformations start over. The music goes on.
 *
 * The fighters stay the same objects, started again the way a respawn does it (ft/ft_0D4D.c ftCo_800D4FF4), then given
 * the match's entrance. The mode travels in the match's rules as War Mode does (shim/mu_war.c), so replays and viewers
 * play it too. All state is this file's statics: part of the rollback snapshots.
 * Design: docs/lobby-design-2026-12-18.md. SPDX-License-Identifier: GPL-2.0-or-later */
#include <string.h>
#include <melee/cm/camera.h>
#include <melee/ef/eflib.h>
#include <melee/ft/fighter.h>
#include <melee/ft/ft_0C31.h>
#include <melee/ft/ft_0D31.h>
#include <melee/ft/ft_0D4D.h>
#include <melee/ft/ftcolanim.h>
#include <melee/ft/ftcommon.h>
#include <melee/ft/ftlib.h>
#include <melee/ft/kinds/ftCommon/forward.h>
#include <melee/ft/types.h>
#include <melee/gm/forward.h>
#include <melee/gm/gm_1601.h>
#include <melee/gm/gm_1A3F.h>
#include <melee/gm/gmscene.h>
#include <melee/gm/gmvs.h>
#include <melee/gm/types.h>
#include <melee/gr/grpstadium.h>
#include <melee/gr/ground.h>
#include <melee/gr/stage.h>
#include <melee/if/if_2F6E.h>
#include <melee/if/ifnametag.h>
#include <melee/if/ifstatus.h>
#include <melee/it/forward.h>
#include <melee/it/it_26B1.h>
#include <melee/it/item.h>
#include <melee/lb/lbaudio_ax.h>
#include <melee/if/iftime.h>
#include <melee/mn/types.h>
#include <melee/pl/player.h>
#include <melee/pl/plstale.h>
#include <mu_native.h>
#include "mu_hazard.h"
#include "mu_tennis.h"
#include "mu_volley.h"
#include <sysdolphin/baselib/gobj.h>
#include <sysdolphin/baselib/gobjplink.h>

#define TENNIS_MAGIC 0x544E5336u   /* "TNS6"; TNS3 stood still 106 frames for every point, TNS2 scored every KO and counted games, TNS1 had no tennis score */
#define TENNIS_NO_WARNING 0x544E5335u   /* "TNS5": replays from before game point had its warning, which the match stands still for */
#define TENNIS_ONE_CLOCK 0x544E5334u   /* "TNS4": replays from before every point had the whole time and deuce its sign */
#define TENNIS_FREEZE 60           /* frames the game stands still after a let; with the
                                    * board up, as long as the scorer's victory pose (tennis_show) */
#define TENNIS_RANK 0x100000       /* a standing's score is this + tennis_time * 16 + the points, Ad 4, the winner 8
                                    * (mu_tennis_standings) */
#define TENNIS_AD_SONG 0x53        /* target.hps, Break the Targets (lb/lbaudio_ax.static.h hps_files) */
#define TENNIS_POINT_SFX 0xAA      /* a trophy picked up (it/kinds/itcoin.c) */
#define TENNIS_AD_SFX 0xBC         /* the siren of Erase Data's "are you sure" (mn/mndatadel.c) */
#define TENNIS_AD_VOLUME 0x20      /* of 0x7F: too loud at full (the user); Tag Mode's is the same */
#define TENNIS_HOLD_FLAG 4         /* the engine's freeze at GAME!: fighters, items, stage; not the HUD or camera */

#define TENNIS_PLACE_FLAG 7        /* the stage and the items stand still, the fighters don't (gm/gmscene.c) */

enum { PLAY, FREEZE, PLACE, READY, OVER };   /* PLACE: Hazard Mode's (mu_hazard.c) */

static int tennis_on;
static int tennis_clocks;                   /* every point has the whole time; deuce has its sign */
static u8 tennis_phase;
static u8 tennis_timer;
static u8 tennis_freeze;                    /* this freeze's length */
static u8 tennis_board;                     /* the score changed: the board shows it */
static u8 tennis_died[TENNIS_PLAYERS];      /* knocked out this point: the fall has been counted */
static u8 tennis_out[TENNIS_PLAYERS];       /* and from the frame they left the stage */
static u8 tennis_decided;                   /* the point is over: its last KOs only have to land */
static s8 tennis_winner;                    /* the side left, -1 a let */
static u8 tennis_wait[TENNIS_PLAYERS];      /* whose KO decided it */
static TennisScore tennis_score;
static s32 tennis_stage_song;               /* the stage's, taken as play starts: its restart forgets it */
static Vec3 tennis_pos[TENNIS_PLAYERS];     /* where each player started, which way, as which fighter */
static f32 tennis_dir[TENNIS_PLAYERS];
static s32 tennis_kind[TENNIS_PLAYERS];

void mu_tennis_rules(StartMeleeRules* rules)
{
    rules->x1C_pad[0] = TENNIS_MAGIC;
}

static void tennis_new_point(void)
{
    tennis_decided = 0;
    tennis_winner = -1;
    memset(tennis_died, 0, sizeof tennis_died);
    memset(tennis_out, 0, sizeof tennis_out);
    memset(tennis_wait, 0, sizeof tennis_wait);
}

void mu_tennis_match_start(const StartMeleeRules* rules)
{
    const int hazard = mu_hazard_rules_on(rules);
    const int warns = rules->x1C_pad[0] == TENNIS_MAGIC || hazard;
    tennis_clocks = warns || rules->x1C_pad[0] == TENNIS_NO_WARNING;
    tennis_on = (tennis_clocks || rules->x1C_pad[0] == TENNIS_ONE_CLOCK) && (gm_GetCurrentGameMode() == GM_VS || mu_replay_on());
    tennis_phase = PLAY;
    tennis_timer = 0;
    tennis_board = 0;
    memset(&tennis_score, 0, sizeof tennis_score);
    tennis_score.warns = (u8) warns;
    tennis_score.scorer = -1;
    tennis_stage_song = -1;
    tennis_new_point();
    mu_tennis_board_make();
    mu_hazard_match_start(tennis_on && hazard);
}

int mu_tennis_now(void)
{
    return tennis_on;
}

static int tennis_plays(int slot)
{
    const int kind = Player_GetPlayerSlotType(slot);
    return (kind == Gm_PKind_Human || kind == Gm_PKind_Cpu) && Player_GetEntityAtIndex(slot, 0) != NULL;
}

/* In the match still: the modes that count stocks (Stock, and Stamina's) put a player with none out. */
static int tennis_in(int slot)
{
    return !((gm_8016B094() || gm_8016B0E8()) && Player_GetStocks(slot) <= 0);
}

/* The match's fighters are made: their starting places. */
void mu_tennis_spawned(void)
{
    int i;
    if (!tennis_on) {
        return;
    }
    for (i = 0; i < TENNIS_PLAYERS; i++) {
        if (tennis_plays(i)) {
            Player_LoadPlayerCoords(i, &tennis_pos[i]);
            tennis_dir[i] = Player_GetFacingDirection(i);
            tennis_kind[i] = GET_FIGHTER(Player_GetEntityAtIndex(i, 0))->kind;
        }
    }
    mu_tennis_board_cards();
    if (mu_hazard_now()) {
        hz_models_load();
        hz_stage_again();
    }
}

int mu_tennis_start_of(int slot, Vec3* at)
{
    if (!tennis_plays(slot) || !tennis_in(slot)) {
        return 0;
    }
    *at = tennis_pos[slot];
    return 1;
}

/* A player's own fighter (not Nana) is gone: every mode, stocks or not. */
void mu_tennis_died(int slot)
{
    if (tennis_on && slot >= 0 && slot < TENNIS_PLAYERS) {
        tennis_died[slot] = 1;
    }
}

/* A player's side: their team, or themselves. */
int mu_tennis_side(int slot)
{
    const int side = gm_8016B168() ? Player_GetTeam(slot) : slot;
    return side >= 0 && side < TENNIS_PLAYERS ? side : slot;
}

/* Out until the next point: no respawn (gm/gm_1601.c gm_80167320). */
int mu_tennis_out(int slot)
{
    return tennis_on && slot >= 0 && slot < TENNIS_PLAYERS && (tennis_out[slot] || tennis_died[slot]);
}

static int tennis_at_40(int but)   /* a side other than this one is at 40 */
{
    int s;
    for (s = 0; s < TENNIS_PLAYERS; s++) {
        if (s != but && tennis_score.now[s].points == 3) {
            return 1;
        }
    }
    return 0;
}

static void tennis_game_points(void)
{
    int s;
    for (s = 0; s < TENNIS_PLAYERS; s++) {
        TennisSide* t = &tennis_score.now[s];
        t->game = t->ad || (t->points == 3 && !tennis_at_40(s));
    }
}

static int tennis_deuce(const TennisSide* t)   /* two or more at 40, and nobody with the advantage */
{
    int s, n = 0;
    for (s = 0; s < TENNIS_PLAYERS; s++) {
        if (t[s].ad) {
            return 0;
        }
        n += t[s].points == 3;
    }
    return n > 1;
}

static int tennis_game_point(const TennisSide* t)   /* someone's next point wins */
{
    int s;
    for (s = 0; s < TENNIS_PLAYERS; s++) {
        if (t[s].game) {
            return 1;
        }
    }
    return 0;
}

static int tennis_ad(const TennisSide* t)   /* someone has the advantage */
{
    int s;
    for (s = 0; s < TENNIS_PLAYERS; s++) {
        if (t[s].ad) {
            return 1;
        }
    }
    return 0;
}

/* The point is decided: the score. Returns whether it changed. */
static int tennis_point(void)
{
    TennisSide* now = tennis_score.now;
    const int w = tennis_winner;
    int s, took = 0;
    memcpy(tennis_score.was, now, sizeof tennis_score.was);
    tennis_score.scorer = (s8) w;
    tennis_score.deuce = tennis_score.reached = 0;
    if (w < 0) {
        return 0;
    }
    if (now[w].game) {
        tennis_score.won = 1;   /* the points stay as they ended */
        for (s = 0; s < TENNIS_PLAYERS; s++) {
            now[s].game = 0;
        }
        return 1;
    }
    for (s = 0; s < TENNIS_PLAYERS; s++) {
        if (s != w && now[s].ad) {
            now[s].ad = 0;
            took = 1;
        }
    }
    if (now[w].points < 3) {
        now[w].points++;
    } else if (!took) {
        now[w].ad = 1;
    }
    tennis_game_points();
    tennis_score.deuce = tennis_clocks && tennis_deuce(now) && !tennis_deuce(tennis_score.was);
    for (s = 0; s < TENNIS_PLAYERS; s++) {
        tennis_score.reached |= now[s].game && !tennis_score.was[s].game;
    }
    return 1;
}

/* The board for this point: which victory pose each scorer takes, and how long the game stands still for it. */
static int tennis_show(void)
{
    int i, n = 0, longest = 0, out;
    for (i = 0; i < TENNIS_PLAYERS; i++) {
        if (!tennis_plays(i)) {
            continue;
        }
        n++;
        tennis_score.kind[i] = (u8) GET_FIGHTER(Player_GetEntity(i))->kind;
        if (mu_tennis_side(i) == tennis_score.scorer) {
            const int pose = mu_tennis_pose_pick(tennis_score.kind[i], tennis_score.scored[i]++);
            const int frames = mu_tennis_pose_frames(tennis_score.kind[i], pose);
            tennis_score.pose[i] = (u8) pose;
            longest = frames > longest ? frames : longest;
        }
    }
    out = BOARD_IN + (n - 1) * BOARD_STAGGER + longest + 6;
    out = out < BOARD_OUT ? BOARD_OUT : out > 255 - BOARD_LEAVE ? 255 - BOARD_LEAVE : out;   /* tennis_freeze is a u8 */
    if (tennis_score.deuce && out < DEUCE_IN + DEUCE_LONG) {
        out = DEUCE_IN + DEUCE_LONG;
    }
    if (tennis_score.warns && tennis_score.reached && out < WARN_IN + WARN_LONG) {
        out = WARN_IN + WARN_LONG;
    }
    tennis_score.out = (u8) out;
    return out + BOARD_LEAVE;
}

/* The game is won and its board has been seen: the match is over. */
int mu_tennis_won(void)
{
    return (tennis_on && tennis_phase == OVER && tennis_score.won) || mu_volley_won();   /* Volleyball Mode's, Smashketball's and King of the Hill's too */
}

/* Game point's song is playing: Mushroom Kingdom's last 20 seconds leave it alone. */
int mu_tennis_song(void)
{
    return tennis_on && (tennis_score.won || tennis_game_point(tennis_score.now));
}

const TennisScore* mu_tennis_score(int* age)
{
    if (!tennis_on || tennis_phase != FREEZE || !tennis_board) {
        return NULL;
    }
    *age = tennis_freeze - tennis_timer;
    return &tennis_score;
}

static int tennis_dead(const Fighter* fp)
{
    return fp->motion_id >= ftCo_MS_DeadDown && fp->motion_id < ftCo_MS_Sleep;
}

/* Once a frame of play: who leaves the stage (a star or screen KO is counted only after the flight), and whether that
 * decides the point. */
static void tennis_leaving(void)
{
    u8 sides[TENNIS_PLAYERS] = { 0 }, now[TENNIS_PLAYERS] = { 0 };   /* a side: 1 in the match, 2 with someone left */
    int i, any = 0, all = 0, left = 0, last = -1;
    if (tennis_decided) {
        return;
    }
    for (i = 0; i < TENNIS_PLAYERS; i++) {
        if (!tennis_plays(i)) {
            continue;
        }
        if (!tennis_out[i] && (tennis_died[i] || tennis_dead(GET_FIGHTER(Player_GetEntityAtIndex(i, 0))))) {
            tennis_out[i] = now[i] = 1;
        }
        any |= tennis_out[i];
        sides[mu_tennis_side(i)] |= tennis_out[i] ? 1 : 3;
    }
    for (i = 0; i < TENNIS_PLAYERS; i++) {
        all += sides[i] & 1;
        if (sides[i] & 2) {
            left++;
            last = i;
        }
    }
    if (any && left <= (all > 1 ? 1 : 0)) {
        tennis_decided = 1;
        tennis_winner = (s8) last;
        memcpy(tennis_wait, now, sizeof tennis_wait);
    }
}

/* Time up: how a side stands, more is better. Players left first, then the lower percent; under 0x10000. */
static int tennis_time(int side)
{
    int i, left = 0, percent = 0;
    for (i = 0; i < TENNIS_PLAYERS; i++) {
        if (tennis_plays(i) && mu_tennis_side(i) == side && !tennis_out[i]) {
            left++;
            percent += Player_GetDamage(i);
        }
    }
    return left == 0 ? 0 : left * 8000 - (percent < 7999 ? percent : 7999);
}

/* The match's standings (gm/gm_1601.c gm_80166378): the players' scores before they are ranked, then the teams' (the
 * game adds up its players'; a tennis team shares one). A point decided on the match's last frame counts. */
void mu_tennis_standings(MatchEnd* end, int teams)
{
    int i;
    mu_volley_standings(end, teams);
    if (!tennis_on || end->match_kind != 0) {
        return;
    }
    if (!teams && tennis_phase == PLAY && gm_GetMatchOutcome() != OUTCOME_NONE) {
        tennis_leaving();
        if (tennis_decided) {
            tennis_point();
        }
        tennis_phase = OVER;
    }
    for (i = 0; i < TENNIS_PLAYERS; i++) {
        if (end->player_standings[i].pkind != Gm_PKind_NA) {
            const int side = mu_tennis_side(i);
            const TennisSide* t = &tennis_score.now[side];
            const int score = TENNIS_RANK + (tennis_score.won ? 0 : tennis_time(side) * 16) +
                              (tennis_score.won && tennis_score.scorer == side ? 8 : t->points + t->ad);
            if (!teams) {
                end->player_standings[i].score = score;
            } else if (end->is_teams == 1) {
                end->team_standings[end->player_standings[i].team].score = score;
            }
        }
    }
}

/* A standing's score for the contest: more is better. */
int mu_tennis_made(int score, int* won)
{
    score = score >= TENNIS_RANK && score < 2 * TENNIS_RANK ? score - TENNIS_RANK : 0;
    *won = (score & 8) != 0;
    return score;
}

/* A standing's score as the game shows it: in Tennis Mode the points. */
int mu_tennis_shown(int score)
{
    static const u8 read[4] = { 0, 15, 30, 40 };
    if (score < TENNIS_RANK || score >= 2 * TENNIS_RANK) {
        return mu_volley_shown(score);
    }
    score &= 15;
    return read[score < 3 ? score : 3];
}

/* Between a KO and the next Go: the "defeated" call-outs still count down (gm/gmvs.c fn_8016CD98). */
int mu_tennis_between(void)
{
    return tennis_on && tennis_phase != PLAY;
}

/* Those still flying off are counted out now: the point is over before they'd land. */
static void tennis_flying(void)
{
    int i;
    for (i = 0; i < TENNIS_PLAYERS; i++) {
        if (tennis_plays(i) && !tennis_died[i]) {
            HSD_GObj* gobj = Player_GetEntityAtIndex(i, 0);
            const Fighter* fp = GET_FIGHTER(gobj);
            if (tennis_dead(fp) && !fp->invisible) {   /* invisible: gone already, the stock with it */
                ftCo_800D34E0(gobj);
            }
        }
    }
}

static void tennis_items(void)
{
    HSD_GObj* g;
    while ((g = HSD_GObjPLinkHead[HSD_GOBJ_PLINK_ITEM]) != NULL) {   /* one item's end may take others with it */
        Item_8026A8EC(g);
    }
}

/* The camera's subjects that nobody has now: a stage takes some and never gives them back (it has no need: its match
 * ends with it). The fighters keep theirs. */
static void tennis_subjects(void)
{
    extern CmSubject* cm_804D6460;   /* the list's head (cm/camera.c) */
    CmSubject* s = cm_804D6460;
    while (s != NULL) {
        CmSubject* next = s->next;
        HSD_GObj* g = HSD_GObjPLinkHead[HSD_GOBJ_PLINK_FIGHTER];
        while (g != NULL && GET_FIGHTER(g)->x890_cameraBox != s) {
            g = g->next;
        }
        if (g == NULL) {
            Camera_800290D4(s);
        }
        s = next;
    }
}

/* Off the stage, as a player who is out leaves it: grabs let go, held things dropped, sounds stopped. */
static void tennis_clear(int slot)
{
    int k;
    for (k = 0; k < 2; k++) {
        HSD_GObj* gobj = Player_GetEntityAtIndex(slot, k);
        Fighter* fp;
        if (gobj == NULL) {
            continue;
        }
        fp = GET_FIGHTER(gobj);
        if (!fp->is_sleeping) {
            if (tennis_dead(fp)) {
                ftCo_800BFD04(gobj);   /* a death has cleaned up already */
            } else {
                ftCo_800D4F24(gobj, 0);
            }
            ftCommon_8007ED2C(fp);
        }
        efLib_DestroyAll(gobj);
    }
}

/* Zelda and Sheik: the form the player started as. */
static void tennis_form(int slot)
{
    HSD_GObj* now = Player_GetEntityAtIndex(slot, 0);
    HSD_GObj* other = Player_GetEntityAtIndex(slot, 1);
    if (other != NULL && GET_FIGHTER(now)->kind != tennis_kind[slot] && GET_FIGHTER(other)->kind == tennis_kind[slot]) {
        Player_SwapTransformedStates(slot, 0, 1);
        GET_FIGHTER(now)->is_sub_fighter = true;
        GET_FIGHTER(other)->is_sub_fighter = false;
    }
}

static void tennis_spawn(int slot, int entrance)   /* 0: they stand there */
{
    int k;
    Player_80032768(slot, &tennis_pos[slot]);
    Player_SetFacingDirection(slot, tennis_dir[slot]);
    for (k = 0; k < 2; k++) {
        HSD_GObj* gobj = Player_GetEntityAtIndex(slot, k);
        if (gobj == NULL || (k == 1 && GET_FIGHTER(gobj)->kind != Ft_Kind_Nana)) {
            continue;
        }
        Player_SetHPByIndex(slot, k, gmVs_GetSceneState()->fighters[slot].x6);
        Fighter_Spawn(gobj);
        if (entrance && Player_GetFlagsBit3(slot)) {   /* the match's entrance, as Fighter_Create gives it */
            ftCo_800C61B0(gobj);
        } else {
            ftCommon_8007D92C(gobj);
        }
    }
    ifStatus_802F6508(slot);
}

static void tennis_go_over(int unused)
{
    tennis_phase = PLAY;
    fn_8016B784();   /* the clock and the pause, as after the match's first Go */
}

/* As the match's own (gm/gmvs.c fn_8016B7F8). */
static void tennis_ready_over(int unused)
{
    ftLib_EnableAllInput();
    Stage_802252E4(gm_GetStartMeleeRules()->stkind, NULL);
    grStadium_801D4040();
    ifStatus_802F6EA4(gm_GetStartMeleeRules()->x1_3 ? 8 : 4, -1, -1, 0, NULL, (Event) tennis_go_over);
    un_802FD428();
}

/* A new point has the match's whole time, as it started with it (gm/gmvs.c). */
static void tennis_clock(void)
{
    const StartMeleeRules* rules = gm_GetStartMeleeRules();
    VsSceneController* match = gmVs_GetSceneController();
    const int last = match->state.timer_seconds <= 5;
    if (!tennis_clocks || !rules->timer_enabled || rules->timer_counts_up || rules->time_limit == 0) {
        return;
    }
    match->state.timer_seconds = rules->time_limit;
    match->state.unk_2C = rules->x14 != 0 ? rules->x14 - 1 : 0x3B;
    if (last) {   /* the last seconds' large numbers took the clock's place, for good (if/iftime.c) */
        const int hidden = ifTime_IsTimerHidden();
        ifTime_FreeTimers();
        ifTime_CreateTimers();
        if (hidden) {
            ifTime_HideTimers();
        }
    }
}

static void tennis_ready(void)   /* everyone is where they start: Ready */
{
    Stage_80225298();
    Ground_EnableMatchCamera();
    ftLib_DisableAllInput();
    Camera_8002F3AC();
    tennis_phase = READY;
    ifStatus_802F6EA4(gm_GetStartMeleeRules()->x1_2 ? 8 : 3, -1, -1, 0, (Event) fn_8016B7B4,
                      (Event) tennis_ready_over);
}

/* Hazard Mode: everything has been put down. The match's own entrance, now that everyone looks at the game again. */
static void tennis_placed(void)
{
    int i;
    gm_ClearDbPauseFlag(TENNIS_PLACE_FLAG);
    for (i = 0; i < TENNIS_PLAYERS; i++) {
        if (tennis_plays(i) && tennis_in(i)) {
            tennis_clear(i);
            tennis_spawn(i, 1);
        }
    }
    hz_live_start();
    Ground_801C392C(stage_info.param->x50, stage_info.param->x54, stage_info.param->x58, stage_info.param->x5C,
                    stage_info.param->x60, stage_info.param->x64);   /* a stage's own fixed camera (gr/ground.c) */
    tennis_ready();
}

/* Hazard Mode before the first point: Ready waits until everyone has placed (gm/gmvs.c, once the match is set up).
 * 1: they do, and Ready comes after. */
int mu_tennis_first(void)
{
    int i;
    if (!mu_hazard_now()) {
        return 0;
    }
    mu_hazard_first();
    ftLib_DisableAllInput();
    if (!mu_hazard_place_start()) {
        return 0;
    }
    for (i = 0; i < TENNIS_PLAYERS; i++) {   /* they stand there meanwhile: the entrance comes with Ready */
        if (tennis_plays(i) && tennis_in(i)) {
            tennis_clear(i);
            tennis_spawn(i, 0);
        }
    }
    tennis_phase = PLACE;
    gm_SetDbPauseFlag(TENNIS_PLACE_FLAG);
    return 1;
}

static void tennis_round(void)
{
    const int hazard = mu_hazard_now();
    int i;
    tennis_clock();   /* after a let; with the board up it has been done */
    for (i = 0; i < TENNIS_PLAYERS; i++) {
        if (!tennis_plays(i)) {
            continue;
        }
        if (tennis_in(i)) {
            tennis_clear(i);
        } else if (tennis_dead(GET_FIGHTER(Player_GetEntityAtIndex(i, 0)))) {
            ftCo_800BFD9C(Player_GetEntityAtIndex(i, 0));   /* out: gone now, not after the KO's wait */
        }
    }
    mu_Ground_Clear();   /* the stage before its items: Icicle Mountain's parts remove their own */
    tennis_items();
    tennis_subjects();
    mu_Ground_Again();
    Ground_801C5A84(tennis_stage_song);   /* Mushroom Kingdom's hurry-up asks for it */
    if (hazard) {
        hz_stage_again();
    }
    /* from here as the match's setup (gm/gmvs.c fn_8016E730): stage, fighters, camera */
    Camera_80030730(Ground_801C20D0());
    for (i = 0; i < TENNIS_PLAYERS; i++) {
        if (!tennis_plays(i) || !tennis_in(i)) {
            continue;
        }
        tennis_form(i);
        plStale_ResetStaleMoveTableForPlayer(i);
        tennis_spawn(i, !hazard);
    }
    if (hazard) {
        ftLib_DisableAllInput();
        if (mu_hazard_place_start()) {
            tennis_phase = PLACE;
            gm_SetDbPauseFlag(TENNIS_PLACE_FLAG);
        } else {
            tennis_placed();
        }
        return;
    }
    tennis_ready();
}

/* Once an unpaused frame while the match goes on (gm/gmvs.c fn_8016CFE0). */
void mu_tennis_frame(void)
{
    int i;
    if (!tennis_on) {
        return;
    }
    hz_age += mu_hazard_now();
    if (tennis_phase == FREEZE) {
        tennis_timer--;
        if (tennis_board && tennis_freeze - tennis_timer == BOARD_CHANGE) {
            const int ad = tennis_ad(tennis_score.now), was = tennis_ad(tennis_score.was);
            if (ad && !was) {
                lbAudioAx_800237A8(TENNIS_AD_SFX, TENNIS_AD_VOLUME, 0x40);
            } else {
                lbAudioAx_800237A8(TENNIS_POINT_SFX, 0x7F, 0x40);
            }
            if (!tennis_score.won) {
                const int point = tennis_game_point(tennis_score.now);
                if (point != tennis_game_point(tennis_score.was)) {
                    lbAudioAx_80023F28(point ? TENNIS_AD_SONG : tennis_stage_song);
                }
                tennis_clock();   /* the match display is hidden: it comes back with the new time */
            }
        }
        if (tennis_board && tennis_score.deuce && tennis_freeze - tennis_timer == DEUCE_IN + DEUCE_SOUND) {
            vly_deuce_sound();
        }
        if (tennis_timer == 0) {
            if (tennis_score.won) {
                tennis_phase = OVER;   /* still frozen, as GAME! has it */
                return;
            }
            gm_ClearDbPauseFlag(TENNIS_HOLD_FLAG);
            tennis_round();
        }
        return;
    }
    if (tennis_phase == PLACE) {
        if (mu_hazard_place_step()) {
            tennis_placed();
        }
        return;
    }
    if (tennis_phase != PLAY) {
        return;   /* a KO before Go is over waits for it */
    }
    if (tennis_stage_song < 0) {
        tennis_stage_song = Ground_801C5A94();
    }
    if (mu_hazard_now()) {
        hz_live_step();
    }
    tennis_leaving();
    if (!tennis_decided || gm_GetMatchOutcome() != OUTCOME_NONE) {
        return;   /* the match's last frame: mu_tennis_standings counts it */
    }
    for (i = 0; i < TENNIS_PLAYERS; i++) {
        if (tennis_wait[i] && !tennis_died[i]) {
            return;   /* a star KO: its flight first */
        }
    }
    tennis_board = (u8) tennis_point();
    tennis_flying();
    mu_hazard_knocked_out(tennis_out, tennis_winner);
    tennis_new_point();
    tennis_freeze = (u8) (tennis_board ? tennis_show() : TENNIS_FREEZE);
    tennis_phase = FREEZE;
    tennis_timer = tennis_freeze;
    gmVs_GetSceneController()->state.hud_enabled = 0;   /* no clock, no pause */
    gm_SetDbPauseFlag(TENNIS_HOLD_FLAG);
}
