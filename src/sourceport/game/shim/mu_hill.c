/* King of the Hill (a lobby room's game mode, the user, 2026-12-26), after Smash Remix's mode of that name
 * (github.com/JSsixtyfour/smashremix), written anew for Melee from its rules. This file is the match and the light on the
 * hill; mu_hill_hud.c is the match display's part.
 *
 * - A stretch of the stage's floor is the hill. Alone on it, or with team-mates, a player is king and their side's clock
 *   runs down from the room's seconds. The first at zero wins.
 * - An opponent on it too: contested, no clock runs, nor for half a second after. Someone held in a king's grab is there too.
 * - The first hill comes 2 seconds after Go. Each stays 20 to 40 seconds, at random, blinks for its last 3 and is never the
 *   same stretch twice in a row. One whose floor is gone for 2 seconds moves at once.
 * - No stocks: a KO costs the time it takes to come back. When the room's time is up whoever has held it longest wins;
 *   level, the next to get ahead does.
 *
 * Ours: a long floor is cut into stretches about as wide as a platform (Remix makes all of it the hill).
 * The mode travels in the match's rules as War Mode does (mu_war.c), so replays and viewers play it. All state is these
 * files' statics: part of the rollback snapshots. Design: docs/king-of-the-hill-mockup-2026-12-26.md.
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include <math.h>
#include <string.h>
#include <dolphin/gx.h>
#include <dolphin/mtx.h>
#include <dolphin/os.h>
#include <melee/cm/camera.h>
#include <melee/ft/fighter.h>
#include <melee/ft/types.h>
#include <melee/ft/kinds/ftCommon/forward.h>
#include <melee/gm/forward.h>
#include <melee/gm/gm_1601.h>
#include <melee/gm/gm_1A3F.h>
#include <melee/gm/gmvs.h>
#include <melee/gm/types.h>
#include <melee/gr/ground.h>
#include <melee/gr/stage.h>
#include <melee/if/iftime.h>
#include <melee/lb/lbaudio_ax.h>
#include <melee/mp/mplib.h>
#include <melee/mp/types.h>
#include <melee/pl/player.h>
#include <mu_native.h>
#include <sysdolphin/baselib/cobj.h>
#include <sysdolphin/baselib/gobj.h>
#include <sysdolphin/baselib/gobjgxlink.h>
#include <sysdolphin/baselib/gobjproc.h>
#include <sysdolphin/baselib/random.h>
#include <sysdolphin/baselib/state.h>
#include <sysdolphin/baselib/tev.h>
#include "mu_hill.h"

#define HILL_MAGIC 0x484C0000u   /* "HL", the seconds */
#define HILL_RANK 0x800000       /* a standing's score: past Smashketball's (mu_hoops.c) */
#define FIRST 120                /* frames from Go to the first hill */
#define GROW 20                  /* it comes up; nobody is king before */
#define STAY_LEAST 1200
#define STAY_MORE 1200
#define GONE 120
#define CALM 30                  /* contested: nobody is king this long after */
#define LEAVE 10                 /* the last hill's light goes out */
#define STRETCH 40.0F            /* a stretch of a long floor, the game's units */
#define ROOM 57.0F               /* the floor each stretch takes, itself and what lies between */
#define WHOLE 50.0F              /* a floor no wider is one hill */
#define LEAST 12.0F
#define LINES 24                 /* of one floor */
#define PLACES 64
#define DEPTH 5.0F               /* the light reaches this far behind and in front of where fighters stand */
#define RISE 15.0F

typedef struct Hill {
    s16 line;    /* the floor's first line; -1 none */
    f32 from, to;   /* from that line's left end, so a floor that moves takes the hill along */
} Hill;

static u8 hill_on;
static u8 hill_goal;       /* seconds */
static u8 hill_phase;      /* HILL_BEFORE, HILL_PLAY, HILL_OVER */
static u8 hill_late;       /* the time was up, level */
static int hill_age;       /* frames since Go */
static int hill_at;        /* the age it came */
static int hill_stay, hill_gone, hill_calm;
static Hill hill_now, hill_last;
static int hill_king;      /* a side; HILL_NOBODY, HILL_CONTESTED */
static int hill_left[HILL_SLOTS];   /* frames, by side: the team, else the port */
static f32 hill_tint[3];

void mu_hill_rules(StartMeleeRules* rules, int seconds)
{
    rules->x1C_pad[0] = HILL_MAGIC | (seconds < 1 ? 1 : seconds > 99 ? 99 : seconds);
    rules->match_kind = 0;   /* no stocks: a clock ends it */
    rules->is_stock = 0;
    rules->x2_5 = 0;         /* no "SCORE -1" over a fall: it is not the score here */
    rules->x3_0 = 0;         /* and no score or stock row over the percents: the clocks are there */
    rules->x4_2 = 0;
}

void mu_hill_match_start(const StartMeleeRules* rules)
{
    int i;
    hill_on = (rules->x1C_pad[0] & 0xFFFF0000u) == HILL_MAGIC && (gm_GetCurrentGameMode() == GM_VS || mu_replay_on());
    hill_goal = (u8) (rules->x1C_pad[0] & 0xFF);
    hill_phase = HILL_BEFORE;
    hill_late = 0;
    hill_age = hill_at = hill_stay = hill_gone = hill_calm = 0;
    hill_now.line = hill_last.line = -1;
    hill_king = HILL_NOBODY;
    for (i = 0; i < HILL_SLOTS; i++) {
        hill_left[i] = hill_goal * 60;
    }
    hill_tint[0] = hill_tint[1] = hill_tint[2] = 1.0F;
    mu_hill_hud_reset();
}

int mu_hill_now(void)
{
    return hill_on;
}

int hill_side(int slot)
{
    return gm_8016B168() ? Player_GetTeam(slot) : slot;
}

int hill_is_king(int slot)
{
    return hill_king >= 0 && hill_side(slot) == hill_king;
}

int hill_state(int* king)
{
    *king = hill_king;
    return hill_phase;
}

int hill_frames_left(int side)
{
    return hill_left[side];
}

int hill_plays(int slot)
{
    const int kind = Player_GetPlayerSlotType(slot);
    return (kind == Gm_PKind_Human || kind == Gm_PKind_Cpu) && Player_GetEntity(slot) != NULL;
}

/* ---- the floor ---- */

static int hill_floor(int line)
{
    return mpLib_80054ED8(line) && mpLineGetKind(line) == CollLine_Floor;
}

/* The floor `line` begins, left to right: its corners; how many. */
static int hill_corners(int line, Vec3* at)
{
    MapCollData* coll = mpLib_8004D164();
    int n = 0;
    if (line < 0 || line >= coll->line_count || !hill_floor(line)) {
        return 0;
    }
    mpLineGetV0Pos(line, &at[n++]);
    while (n <= LINES) {
        mpLineGetV1Pos(line, &at[n]);
        if (at[n].x <= at[n - 1].x || fabsf(at[n].y - at[n - 1].y) > at[n].x - at[n - 1].x) {
            break;   /* too steep to stand on */
        }
        n++;
        line = DP(coll->lines)[line].next_id0;
        if (line < 0 || line >= coll->line_count || !hill_floor(line)) {
            break;
        }
    }
    return n > 1 ? n : 0;
}

static f32 hill_height(const Vec3* at, int n, f32 x)
{
    int i;
    for (i = 1; i < n - 1 && x > at[i].x; i++) {
    }
    return at[i - 1].y + (at[i].y - at[i - 1].y) * (x - at[i - 1].x) / (at[i].x - at[i - 1].x);
}

/* The hill's ends as the floor lies now; 0 when it is not there. */
static int hill_ends(const Hill* h, Vec3* at, f32* x0, f32* x1)
{
    const int n = h->line < 0 ? 0 : hill_corners(h->line, at);
    if (n == 0) {
        return 0;
    }
    *x0 = at[0].x + h->from;
    *x1 = at[0].x + h->to < at[n - 1].x ? at[0].x + h->to : at[n - 1].x;
    return *x1 - *x0 > 1.0F ? n : 0;
}

/* Inside what the camera shows: a floor that has scrolled away, or not come yet, is no hill. */
static int hill_seen(const Vec3* at, int n, f32 x0, f32 x1)
{
    const f32 x = 0.5F * (x0 + x1), y = hill_height(at, n, x);
    return x > Stage_GetCamBoundsLeftOffset() && x < Stage_GetCamBoundsRightOffset() && y < Stage_GetCamBoundsTopOffset() &&
           y > Stage_GetCamBoundsBottomOffset();
}

/* Every place a hill may be. The middle of a floor is always one: they come in odd numbers. */
static int hill_places(Hill* to)
{
    MapCollData* coll = mpLib_8004D164();
    Vec3 at[LINES + 2];
    int line, k, count = 0;
    for (line = 0; line < coll->line_count; line++) {
        const int before = DP(coll->lines)[line].prev_id0;
        f32 wide;
        int n, parts;
        if (!hill_floor(line)) {
            continue;
        }
        if (before >= 0 && before < coll->line_count && hill_floor(before)) {
            Vec3 a, b;   /* the middle of a floor, unless the one before is too steep */
            mpLineGetV0Pos(before, &a);
            mpLineGetV1Pos(before, &b);
            if (b.x > a.x && fabsf(b.y - a.y) <= b.x - a.x) {
                continue;
            }
        }
        n = hill_corners(line, at);
        if (n == 0 || (wide = at[n - 1].x - at[0].x) < LEAST) {
            continue;
        }
        parts = (int) (wide / ROOM);
        parts -= parts > 0 && parts % 2 == 0;
        for (k = 0; k < (parts < 1 ? 1 : parts) && count < PLACES; k++) {
            Hill h;
            h.line = (s16) line;
            h.from = 0.0F;
            h.to = wide;
            if (wide > WHOLE) {
                h.from = wide * (k + 0.5F) / (parts < 1 ? 1 : parts) - 0.5F * STRETCH;
                h.to = h.from + STRETCH;
            }
            if (hill_seen(at, n, at[0].x + h.from, at[0].x + h.to)) {
                to[count++] = h;
            }
        }
    }
    return count;
}

static void hill_move(void)
{
    Hill place[PLACES];
    const int n = hill_places(place);
    int i, k = -1;
    for (i = 0; i < n; i++) {
        if (place[i].line == hill_now.line && fabsf(place[i].from - hill_now.from) < 1.0F) {
            k = i;
        }
    }
    if (n == 0) {
        hill_gone = 0;   /* nowhere now: looked for again in a while */
        return;
    }
    i = HSD_Randi(k >= 0 && n > 1 ? n - 1 : n);
    i += k >= 0 && n > 1 && i >= k;
    hill_last = hill_now;
    hill_now = place[i];
    hill_at = hill_age;
    hill_stay = STAY_LEAST + HSD_Randi(STAY_MORE + 1);
    hill_gone = hill_calm = 0;
    hill_king = HILL_NOBODY;
}

/* ---- who is king ---- */

static int hill_stands(const Fighter* fp, f32 x0, f32 x1)
{
    int line = hill_now.line, k;
    if (fp->ground_or_air != GA_Ground || fp->cur_pos.x < x0 || fp->cur_pos.x > x1 ||
        (fp->motion_id >= ftCo_MS_DeadDown && fp->motion_id <= ftCo_MS_RebirthWait))
    {
        return 0;
    }
    for (k = 0; k < LINES && line >= 0; k++, line = DP(mpLib_8004D164()->lines)[line].next_id0) {
        if (fp->coll_data.floor.index == line) {
            return 1;
        }
    }
    return 0;
}

static void hill_rule(void)
{
    Vec3 at[LINES + 2];
    f32 x0, x1;
    const int n = hill_ends(&hill_now, at, &x0, &x1);
    int slot, sides = 0, count = 0, one = -1;
    if (n == 0 || !hill_seen(at, n, x0, x1)) {
        hill_king = HILL_NOBODY;
        if (++hill_gone >= GONE) {
            hill_move();
        }
        return;
    }
    hill_gone = 0;
    if (hill_age - hill_at < GROW) {
        return;
    }
    for (slot = 0; slot < HILL_SLOTS; slot++) {
        const Fighter* fp;
        if (!hill_plays(slot)) {
            continue;
        }
        fp = GET_FIGHTER(Player_GetEntity(slot));
        if (!hill_stands(fp, x0, x1)) {
            continue;
        }
        sides |= 1 << hill_side(slot);
        if (fp->victim_gobj != NULL) {   /* whoever they hold is on it with them */
            const int held = GET_FIGHTER(fp->victim_gobj)->player_idx;
            if (held < HILL_SLOTS && hill_plays(held)) {
                sides |= 1 << hill_side(held);
            }
        }
    }
    for (slot = 0; slot < HILL_SLOTS; slot++) {
        if (sides >> slot & 1) {
            one = slot;
            count++;
        }
    }
    if (count > 1) {
        hill_king = HILL_CONTESTED;
        hill_calm = CALM;
    } else if (hill_calm > 0) {
        hill_calm--;
        hill_king = count ? HILL_CONTESTED : HILL_NOBODY;
    } else {
        hill_king = one;
    }
    if (hill_king >= 0 && hill_left[hill_king] > 0) {
        const int left = --hill_left[hill_king];
        if (left > 0 && left <= 300 && left % 60 == 0 && !hill_match_counts()) {
            /* the announcer's five to one, as in the match's own last seconds (gm/gmvs.c) */
            lbAudioAx_800237A8(gmVs_GetSceneController()->state.unk_1C[left / 60], 0x7F, 0x40);
        }
    }
}

/* The match's own last five seconds are on screen: they are the ones counted. */
int hill_match_counts(void)
{
    const StartMeleeRules* rules = gm_GetStartMeleeRules();
    return rules->timer_enabled && !rules->timer_counts_up && gm_8016AEEC() < 6;
}

static void hill_colour(f32* to)
{
    static const f32 light[HILL_SLOTS][3] = { { 1.0F, 0.25F, 0.2F }, { 0.3F, 0.45F, 1.0F }, { 1.0F, 0.75F, 0.1F },
                                              { 0.2F, 0.9F, 0.35F }, { 1.0F, 0.45F, 0.8F }, { 0.3F, 0.95F, 0.95F } };
    const int teams = gm_8016B168();
    unsigned char c[3];
    int k, most;
    if (hill_king < 0) {
        for (k = 0; k < 3; k++) {
            to[k] = hill_king == HILL_NOBODY ? 1.0F : k == 2 ? 0.65F : 0.6F;
        }
        return;
    }
    memcpy(to, light[teams && hill_king == 2 ? 3 : hill_king], sizeof light[0]);   /* the third team is green */
    if (!teams && mu_player_color(hill_king, &c[0], &c[1], &c[2])) {   /* the room's own: at full brightness, as light is */
        most = c[0] > c[1] ? c[0] : c[1];
        most = most > c[2] ? most : c[2];
        for (k = 0; k < 3 && most >= 48; k++) {
            to[k] = (f32) c[k] / most > 0.12F ? (f32) c[k] / most : 0.12F;
        }
    }
}

/* Once a frame, once the fighters have moved. */
static void hill_think(HSD_GObj* gobj)
{
    f32 want[3];
    int k;
    if (hill_phase != HILL_PLAY) {
        return;
    }
    hill_age++;
    if (hill_age == FIRST || (hill_now.line >= 0 && hill_age - hill_at >= hill_stay)) {
        hill_move();
    } else if (hill_now.line < 0 && hill_age > FIRST && hill_age % 60 == 0) {
        hill_move();   /* there was no floor for one */
    }
    if (hill_now.line >= 0) {
        hill_rule();
    }
    hill_colour(want);
    for (k = 0; k < 3; k++) {
        hill_tint[k] += (want[k] - hill_tint[k]) * 0.25F;
    }
}

static void hill_go(HSD_GObj* gobj)
{
    if (hill_phase == HILL_BEFORE) {
        hill_phase = HILL_PLAY;
    }
}

/* ---- how it ends ---- */

/* Ahead of everyone else: a side; -1 when two are level. */
static int hill_leader(void)
{
    int slot, best = -1, level = 0;
    for (slot = 0; slot < HILL_SLOTS; slot++) {
        const int kind = Player_GetPlayerSlotType(slot);
        int side;
        if (kind != Gm_PKind_Human && kind != Gm_PKind_Cpu) {
            continue;
        }
        side = hill_side(slot);
        if (best < 0 || hill_left[side] < hill_left[best]) {
            best = side;
            level = 0;
        } else if (side != best && hill_left[side] == hill_left[best]) {
            level = 1;
        }
    }
    return level ? -1 : best;
}

int mu_hill_won(void)
{
    StartMeleeRules* rules = gm_GetStartMeleeRules();
    int leader;
    if (!hill_on || hill_phase == HILL_BEFORE) {
        return 0;
    }
    leader = hill_leader();
    if (hill_phase == HILL_PLAY && !hill_late && rules->timer_enabled && !rules->timer_counts_up && gm_8016AEEC() == 0 &&
        gm_8016AF0C() == 0)
    {
        if (leader >= 0) {
            hill_phase = HILL_OVER;   /* the game's own TIME! */
            return 0;
        }
        hill_late = 1;
        ifTime_FreeCountdown();   /* its "1" would stay */
        rules->x5_0 = 1;
    }
    if (hill_phase == HILL_PLAY && leader >= 0 && (hill_late || hill_left[leader] == 0)) {
        hill_phase = HILL_OVER;
    }
    if (hill_phase == HILL_OVER) {
        rules->x5_0 = 0;
        return hill_late || (leader >= 0 && hill_left[leader] == 0);
    }
    return 0;
}

/* The standings (gm/gm_1601.c, asked by Tennis Mode's): by the time held, so there is no Sudden Death. */
void mu_hill_standings(MatchEnd* end, int teams)
{
    int i;
    if (!hill_on || end->match_kind != 0) {
        return;
    }
    for (i = 0; i < HILL_SLOTS; i++) {
        int score;
        if (end->player_standings[i].pkind == Gm_PKind_NA) {
            continue;
        }
        score = HILL_RANK | (hill_goal * 60 - hill_left[hill_side(i)]) << 4;
        if (!teams) {
            end->player_standings[i].score = score | (15 - i);
        } else if (end->is_teams == 1) {
            const int team = end->player_standings[i].team;
            end->team_standings[team].score = score | (15 - team);
        }
    }
}

/* A standing's score as the results show it: whole seconds. */
int mu_hill_shown(int score)
{
    return score >= HILL_RANK && score < 2 * HILL_RANK ? (score >> 4 & 0x3FFF) / 60 : score;
}

/* ---- the light: drawn by hand, the disc has none like it ---- */

#define COLUMNS (LINES + 12)
#define ROWS 5
typedef struct Glow { f32 x, y, soft; } Glow;

static int hill_columns(const Hill* h, Glow* g)
{
    static const f32 end[5] = { 0.0F, 0.024F, 0.047F, 0.07F, 0.094F };   /* its ends fade over a tenth of it */
    Vec3 at[LINES + 2];
    f32 x0, x1;
    const int n = hill_ends(h, at, &x0, &x1);
    int i, k = 0, corner = 1;
    if (n == 0) {
        return 0;
    }
    for (i = 0; i < 10; i++) {
        const f32 u = i < 5 ? end[i] : 1.0F - end[9 - i], x = x0 + (x1 - x0) * u;
        for (; corner < n - 1 && at[corner].x < x; corner++) {   /* where the floor bends */
            if (at[corner].x > x0 && k < COLUMNS) {
                const f32 v = (at[corner].x - x0) / (x1 - x0), e = (v < 0.5F ? v : 1.0F - v) / 0.094F;
                g[k].x = at[corner].x;
                g[k].y = at[corner].y;
                g[k++].soft = e >= 1.0F ? 1.0F : e * e * (3.0F - 2.0F * e);
            }
        }
        if (k < COLUMNS) {
            const f32 e = (i < 5 ? end[i] : end[9 - i]) / 0.094F;
            g[k].x = x;
            g[k].y = hill_height(at, n, x);
            g[k++].soft = e * e * (3.0F - 2.0F * e);
        }
    }
    return k;
}

static void hill_vertex(const Glow* g, f32 up, f32 z, f32 alpha)
{
    const f32 a = alpha * g->soft * 255.0F;
    GXPosition3f32(g->x, g->y + up, z);
    GXColor4u8((u8) (hill_tint[0] * 255.0F), (u8) (hill_tint[1] * 255.0F), (u8) (hill_tint[2] * 255.0F),
               (u8) (a > 255.0F ? 255.0F : a));
}

static void hill_band(const Glow* g, int n, f32 up0, f32 z0, f32 a0, f32 up1, f32 z1, f32 a1)
{
    int i;
    GXBegin(GX_TRIANGLESTRIP, GX_VTXFMT0, (u16) (2 * n));
    for (i = 0; i < n; i++) {
        hill_vertex(&g[i], up0, z0, a0);
        hill_vertex(&g[i], up1, z1, a1);
    }
    GXEnd();
}

static void hill_curtain(const Glow* g, int n, f32 z, f32 rise, f32 alpha)
{
    static const f32 row[ROWS] = { 0.0F, 0.15F, 0.35F, 0.6F, 1.0F };
    static const f32 fade[ROWS] = { 1.0F, 0.699F, 0.388F, 0.133F, 0.0F };   /* (1 - row) to the 2.2 */
    int k;
    for (k = 1; k < ROWS; k++) {
        hill_band(g, n, rise * row[k - 1], z, alpha * fade[k - 1], rise * row[k], z, alpha * fade[k]);
    }
}

static void hill_shine(const Hill* h, f32 u, int back)
{
    Glow g[COLUMNS];
    const int n = hill_columns(h, g);
    const f32 lit = u * (hill_king == HILL_CONTESTED ? 0.55F : 1.0F);
    const f32 rise = RISE * u * (hill_king >= 0 ? 1.0F : hill_king == HILL_CONTESTED ? 0.35F : 0.7F);
    if (n < 2) {
        return;
    }
    if (back) {
        hill_band(g, n, 0.15F, -DEPTH, 0.55F * lit, 0.15F, DEPTH, 0.55F * lit);   /* on the floor */
        hill_curtain(g, n, -DEPTH, rise, 0.75F * lit);
    } else {
        hill_curtain(g, n, DEPTH, 0.55F * rise, 0.4F * lit);
        hill_band(g, n, -0.55F, DEPTH, lit, 0.3F, DEPTH, lit);   /* along its front edge */
    }
}

/* How much of the hill is lit: it comes up, and blinks for its last 3 seconds. */
static f32 hill_lit(void)
{
    const int t = hill_age - hill_at, left = hill_stay - t;
    const f32 u = t < GROW ? (f32) t / GROW : 1.0F;
    return left < 180 && hill_phase != HILL_OVER && !(left >> 3 & 1) ? 0.45F * u : u;
}

static void hill_draw(HSD_GObj* gobj, intptr_t pass)
{
    const int gone = hill_age - hill_at;
    Mtx view;
    int back;
    /* The camera draws this link several times (fn_800301D0): last before the fighters, and next once they are drawn. */
    if (Camera_8003108C() != 0 || pass < 1 || pass > 2) {
        return;
    }
    back = pass == 1;
    HSD_StateSetZMode(GX_TRUE, GX_LEQUAL, GX_FALSE);
    HSD_CObjGetViewingMtx(HSD_CObjGetCurrent(), view);
    GXLoadPosMtxImm(view, GX_PNMTX0);
    GXSetCurrentMtx(GX_PNMTX0);
    HSD_StateSetNumChans(1);
    GXSetChanCtrl(GX_COLOR0A0, GX_FALSE, GX_SRC_REG, GX_SRC_VTX, 0, GX_DF_NONE, GX_AF_NONE);
    GXSetCullMode(GX_CULL_NONE);
    GXSetNumTexGens(0);
    GXSetNumTevStages(1);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR0A0);
    GXSetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetVtxDesc(GX_VA_CLR0, GX_DIRECT);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
    GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_ONE, GX_LO_CLEAR);
    GXSetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
    GXSetColorUpdate(GX_ENABLE);
    GXSetAlphaUpdate(GX_DISABLE);
    if (hill_now.line < 0) {   /* until the first one, too faint to see: its shader is there when it comes */
        static const Glow dot[2] = { { 0.0F, 0.0F, 0.0F }, { 0.1F, 0.0F, 0.0F } };
        hill_band(dot, 2, 0.0F, 0.0F, 0.0F, 0.1F, 0.0F, 0.0F);
    } else {
        if (gone < LEAVE && hill_last.line >= 0) {
            hill_shine(&hill_last, 1.0F - (f32) gone / LEAVE, back);
        }
        hill_shine(&hill_now, hill_lit(), back);
    }
    HSD_StateInvalidate(-1);
}

/* The match's fighters are made. */
void mu_hill_spawned(void)
{
    HSD_GObj* gobj;
    if (!hill_on) {
        return;
    }
    gobj = GObj_Create(3, 5, 0);
    GObj_SetupGXLink(gobj, hill_draw, 3, 0);
    HSD_GObj_SetupProc(gobj, hill_think, 16);
    Ground_801C10B8(gobj, hill_go);
}
