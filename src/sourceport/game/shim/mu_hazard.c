/* Hazard Mode (a lobby room's game mode, the user, 2026-12-26): Tennis Mode's match, and after each point everyone who was
 * knocked out puts a piece into the stage, where it stays for the rest of the match. This file has the rules: the cards,
 * picking and placing. mu_tennis.c runs the points, and asks for the placing between two of them.
 *
 * - Before the first point everyone places too: two each with two players, one each with more.
 * - Eight cards, dealt freely: the same category or the same piece can come several times. X or Y: new cards, once a placing.
 * - Pieces go anywhere the match's camera can show (the stage's camera limits), right against the stage and each other; only where someone starts is kept free.
 * - 10 seconds to pick, then the card pointed at is taken; 15 to place, then it stands at the nearest place it may.
 * - Pieces hurt everyone. Twelve at most: then the oldest goes. In teams each one who was knocked out on the losing side
 *   places one; after a let, everyone. Four can place at once: with more, those first by port.
 *
 * What everyone does is their pad as the game has it (mu_hazard_input, ft/fighter.c), so a replay, a viewer and a rollback
 * see the same. A CPU places by itself (pilot). Nothing here takes a number from the game's random list: the cards come from
 * the match's seed. All state is this file's statics, part of the rollback snapshots.
 * Design: docs/hazard-mode-2026-12-26.md. SPDX-License-Identifier: GPL-2.0-or-later */
#include <math.h>
#include <string.h>
#include <melee/cm/camera.h>
#include <melee/ft/fighter.h>
#include <melee/ft/types.h>
#include <melee/gm/forward.h>
#include <melee/gm/types.h>
#include <melee/gr/ground.h>
#include <melee/gr/stage.h>
#include <melee/lb/forward.h>
#include <melee/lb/lbaudio_ax.h>
#include <melee/pl/player.h>
#include <mu_native.h>
#include <mu_work.h>
#include <sysdolphin/baselib/controller.h>
#include <sysdolphin/baselib/random.h>
#include "mu_hazard.h"
#include "mu_tennis.h"

extern float floorf(float);
extern float atan2f(float, float);
extern float ceilf(float);

#define PICK 600
#define PUT 900
#define GRID 1.0F        /* what a piece moves by */
#define NUDGE 6.0F       /* how far one is moved out of the stage, to stand against it */
#define SFX_MOVE 2      /* the menus' */
#define SFX_TAKE 1
#define SFX_BACK 0
#define SFX_NO 3

const char* const hz_cat_name[HZ_CATS] = { "Hazard", "Platform", "Gimmick", "Fighter", "Wall", "Trap", "Eraser" };
const char* const hz_cat_long[HZ_CATS] = { "Stage hazard", "Platform", "Gimmick platform", "Fighter move", "Hurting wall", "Trap", "Eraser" };

/* Everything is as large as on the stage it is from (its file's size by its grGroundParam's scale), and hits with that
 * stage's own numbers (docs/hazard-mode-2026-12-26.md, "As the originals"). */
#define NO_CUT { 0 }, 0.0F, 0.0F, 0.0F
#define SLICK_W 28.3F
static const HzKind kinds[HZ_STILL] = {
    [HZ_KLAP] = { "KLAPTRAP", "Leaps out of the water, across and down again. Jungle Japes'.", HZC_HAZARD, HZF_FACE | HZF_BIG, 0, 17.7F, 8.3F,
                  NO_CUT, 1, 0, { { 0.0F, 0.0F, 8.0F, 30, 245, 100, 0, 10, HitElement_Slash, 2, 8 } } },
    [HZ_BILL] = { "BULLET BILL", "Flies until it hits the stage, digs in and blows up. Princess Peach's Castle's.", HZC_HAZARD,
                  HZF_SPIN | HZF_BIG, 0, 21.1F, 24.2F, NO_CUT, 1, 0, { { 0.0F, 0.0F, 9.0F, 8, 110, 70, 0, 50, HitElement_Normal, 1, 2 } } },
    [HZ_BARREL] = { "BARREL", "Catches you. A or B shoots you the way it points. Kongo Jungle's.", HZC_HAZARD, HZF_SPIN, 0, 22.0F, 18.7F, NO_CUT },
    [HZ_N64] = { "BARREL N64", "Goes to and fro and turns by itself. A or B shoots you out. Kongo Jungle N64's.", HZC_HAZARD, HZF_SPIN, 0,
                 21.2F, 21.2F, NO_CUT },
    [HZ_TOOLS] = { "FALLING TOOLS", "One tool after the other falls from here. Flat Zone's.", HZC_HAZARD, 0, 0, 13.0F, 15.7F,
                   NO_CUT, 1, 0, { { 0.0F, 0.0F, 4.0F, 10, 90, 130, 0, 0, HitElement_Slash, 2, 3 } } },
    [HZ_LEDGE] = { "PLATFORM", "A platform you can drop through. Rainbow Cruise's.", HZC_PLATFORM, 0, HZP_THROUGH, 39.6F, 5.1F, NO_CUT },
    [HZ_WIDE] = { "SOLID LEDGE", "You can jump up through it, but not drop down. Rainbow Cruise's.", HZC_PLATFORM, 0, HZP_THROUGH, 38.6F, 3.3F, NO_CUT },
    [HZ_BLOCK] = { "BLOCK", "Solid on every side. Princess Peach's Castle's.", HZC_PLATFORM, 0, HZP_SOLID, 10.1F, 10.1F, NO_CUT },
    [HZ_BRICK] = { "BRICK", "Breaks when hit, or with a head from below. Comes back. Mushroom Kingdom's.", HZC_GIMMICK, 0, HZP_SOLID, 8.5F, 8.5F, NO_CUT },
    [HZ_SPIN] = { "SPIN BLOCK", "Spins when hit, and you fall through it. Yoshi's Island's.", HZC_GIMMICK, 0, HZP_SOLID, 8.5F, 8.5F, NO_CUT },
    [HZ_DONUT] = { "DONUT BLOCK", "Shakes under you, then falls. Comes back. Rainbow Cruise's.", HZC_GIMMICK, 0, HZP_THROUGH, 9.9F, 7.9F, NO_CUT },
    [HZ_CARPET] = { "MAGIC CARPET", "Flies off up and over while someone rides it. Rainbow Cruise's.", HZC_GIMMICK, HZF_FACE, HZP_THROUGH, 39.6F, 3.0F, NO_CUT },
    [HZ_TILT] = { "TILTING BOARD", "Tips under your weight, faster the farther out you stand. Rainbow Cruise's.", HZC_GIMMICK, 0, HZP_SOLID, 72.6F, 5.6F, NO_CUT },
    [HZ_CLOUD] = { "CLOUD", "Sinks a little under you, and fades if you stay. Yoshi's Island N64's.", HZC_GIMMICK, 0, HZP_THROUGH,
                   52.4F, 22.5F, { 6.0F, 6.0F, 8.0F, 8.0F }, 44.0F, -0.5F, 0.0F },
    [HZ_PULLEY] = { "SCALES", "One side goes down, the other comes up. Too far, and both fall. Mushroom Kingdom's.", HZC_GIMMICK, 0, HZP_PULLEY,
                    133.5F, 53.6F, { 0 }, 23.0F, -20.0F, 0.0F },
    [HZ_SHOCK] = { "SHOCK BLOCK", "Whoever touches it gets a shock. Falco's target test's.", HZC_WALL, 0, HZP_SOLID, 25.0F, 20.0F, NO_CUT },
    [HZ_SQUARE] = { "SMALL SHOCK", "A shock on every side, in a small block. Fox's target test's.", HZC_WALL, 0, HZP_SOLID, 15.0F, 15.0F, NO_CUT },
    [HZ_RACE] = { "ELECTRIC WALL", "Slim, tall, and the strongest shock there is. Race to the Finish's.", HZC_WALL, HZF_SPIN | HZF_QUARTER | HZF_BIG,
                  HZP_SOLID, 7.7F, 56.0F, NO_CUT },
    [HZ_SPIKES] = { "SPIKED BLOCK", "Spikes on every side. Race to the Finish's.", HZC_WALL, HZF_BIG, HZP_SOLID, 26.9F, 28.2F, NO_CUT },
    /* The first version's, made from the target tests' walls: as they were, but solid (the user, 2026-12-27). */
    [HZ_FIRE] = { "FIRE WALL", "A slim wall that burns. Turn it any way you like.", HZC_WALL, HZF_SPIN, HZP_SOLID, 6.0F, 38.0F, NO_CUT },
    [HZ_LIGHT] = { "LIGHT WALL", "Longer, slimmer and weaker than the fire wall.", HZC_WALL, HZF_SPIN, HZP_SOLID, 4.0F, 52.0F, NO_CUT },
    [HZ_FLAME] = { "FIRE BLOCK", "Burns on every side.", HZC_WALL, 0, HZP_SOLID, 16.5F, 16.5F, { 4.8F, 4.8F, 4.8F, 4.8F } },
    [HZ_NEON] = { "NEON BLOCK", "A light shock on every side. Jigglypuff's target test's.", HZC_WALL, 0, HZP_SOLID, 14.0F, 14.0F, NO_CUT },
    [HZ_MINE] = { "MOTION BOMB", "Blows up when someone comes near, once it is armed.", HZC_TRAP, HZF_FLOOR | HZF_BIG, 0, 4.45F, 1.44F, NO_CUT },
    [HZ_BOBOMB] = { "BOB-OMB", "Sleeps, then walks about, then blows up.", HZC_TRAP, HZF_FACE | HZF_FLOOR | HZF_BIG, 0, 6.93F, 7.85F, NO_CUT },
    [HZ_BUMPER] = { "BUMPER", "Bounces everyone off, for as long as it stands.", HZC_TRAP, 0, 0, 11.7F, 14.0F, { 3.0F, 3.0F, 3.0F, 3.0F } },
    [HZ_FREEZE] = { "FREEZIE", "Slides along the floor. Throw it to freeze someone.", HZC_TRAP, HZF_FLOOR, 0, 9.4F, 9.2F, NO_CUT },
    [HZ_BOMB] = { "BOMB BLOCK", "You can stand on it. Hit it and it blows up. Green Greens'.", HZC_TRAP, HZF_BIG, HZP_SOLID, 7.5F, 7.5F,
                  NO_CUT, 1, 0, { { 0.0F, 2.25F, 12.0F, 22, 361, 50, 0, 50, HitElement_Fire, 2, 5 } } },
    [HZ_OIL] = { "OIL", "Slippery: you keep sliding. Flat Zone's.", HZC_TRAP, HZF_FLOOR, 0, SLICK_W, 4.3F, NO_CUT },
    [HZ_ERASER] = { "ERASER", "Takes one piece off the stage, whoever put it there.", HZC_ERASER, 0, 0, 12.03F, 16.3F, NO_CUT },
};

/* All of them: those above and a row for each move of the fighters', in the work memory: over 500 of them. */
static struct { HzKind kind[HZ_KINDS]; }* k_at;
MU_WORK(hazard_kinds, k_at)
const HzKind* hz_kind;

static void hits_of(HzHit* to, const HzMoveHit* from, int n)
{
    for (; n > 0; n--, to++, from++) {
        to->x = (f32) from->x * 0.01F;
        to->y = (f32) from->y * 0.01F;
        to->r = (f32) from->r * 0.01F;
        to->damage = from->damage;
        to->angle = from->angle;
        to->growth = from->growth;
        to->fixed = from->fixed;
        to->base = from->base;
        to->element = from->element;
        to->loud = from->loud;
        to->sound = from->sound;
    }
}

static void kinds_make(void)
{
    int i, c;
    hz_kind = k_at->kind;
    memcpy(k_at->kind, kinds, sizeof kinds);
    for (i = 0; i < HZ_STILLS; i++) {
        const HzMove* m = &hz_move[i];
        HzKind* k = &k_at->kind[HZ_STILL + i];
        k->name = m->name;
        k->says = m->says;
        k->cat = HZC_FIGHTER;
        k->flags = (u8) (HZF_FACE | HZF_SPIN | (m->big ? HZF_BIG : 0));
        k->w = (f32) m->size[0] * 0.01F;
        k->h = (f32) m->size[1] * 0.01F;
        for (c = 0; c < 4; c++) {
            k->cut[c] = (f32) m->size[2 + c] * 0.01F;
        }
        k->root = (f32) m->mid[0] * -0.01F;
        k->hits = m->hits;
        k->weaks = m->weaks;
        hits_of(k->hit, &hz_move_hit[m->first], m->hits);
        hits_of(k->weak, &hz_move_hit[m->first + m->hits], m->weaks);
    }
}

int hz_live, hz_age, hz_pickers;
HzPicker hz_picker[HZ_PICKERS];
f32 hz_view[3];

static int hazard_on;
static u32 hazard_seed;
static int hazard_point;                 /* placings so far */
static u16 hazard_born;
static u8 hazard_out[HZ_PLAYERS];        /* who places next */
static u8 hazard_more;                   /* and how many more each, after the first */
static u8 hazard_first;                  /* the placing before the first point */
static f32 hazard_edge[4];               /* where pieces may be: left, right, bottom, top */
static struct { f32 x, y, cx, cy; u32 held; } hazard_pad[HZ_PLAYERS];

#define HAZARD_MAGIC 0x485A4431u   /* "HZD1" */

void mu_hazard_rules(StartMeleeRules* rules)
{
    rules->x1C_pad[0] = HAZARD_MAGIC;
}

int mu_hazard_rules_on(const StartMeleeRules* rules)
{
    return rules->x1C_pad[0] == HAZARD_MAGIC;
}

int mu_hazard_now(void)
{
    return hazard_on;
}

/* A match starts (mu_tennis_match_start): before its stage is read. */
void mu_hazard_match_start(int on)
{
    hazard_on = on;
    if (on) {
        kinds_make();
    }
    hazard_first = hazard_more = 0;
    hz_live = hz_age = hz_pickers = hazard_point = hazard_born = 0;
    hazard_seed = *HSD_RandSeedPtr;
    memset(hz_piece, 0, sizeof hz_piece);
    memset(hz_picker, 0, sizeof hz_picker);
    memset(hazard_pad, 0, sizeof hazard_pad);
}

static u32 hazard_mix(u32 v)   /* as mu_knockback.c */
{
    v ^= v >> 16;
    v *= 0x85EBCA6Bu;
    v ^= v >> 13;
    v *= 0xC2B2AE35u;
    return v ^ v >> 16;
}

static int draw(HzPicker* p, int count)   /* 0 to count - 1 */
{
    p->seed = hazard_mix(p->seed + 0x9E3779B9u);
    return (int) ((p->seed >> 16) * (u32) count >> 16);
}

u32 hz_chance(int slot, int count)
{
    return (hazard_mix(hazard_seed ^ (u32) (hazard_point * 0x10001 + slot * 0x1000000 + hz_live * 0x101)) >> 16) * (u32) count >> 16;
}

static void sound(int id)
{
    lbAudioAx_80024030(id);
}

static f32 clampf(f32 v, f32 a, f32 b) { return v < a ? a : v > b ? b : v; }

void hz_box(int kind, int turn, f32* w, f32* h)   /* the box it takes up as it is turned */
{
    const HzKind* k = &hz_kind[kind];
    *w = k->w;
    *h = k->h;
    if (k->flags & HZF_SPIN) {
        const f32 a = (f32) turn * 0.017453292F, c = fabsf(cosf(a)), s = fabsf(sinf(a));
        *w = k->w * c + k->h * s;
        *h = k->w * s + k->h * c;
    }
}

static int on_stage(void)
{
    int i, n = 0;
    for (i = 0; i < HZ_SLOTS; i++) {
        n += hz_piece[i].on;
    }
    return n;
}

int hz_oldest(void)
{
    int i, at = -1;
    if (on_stage() < HZ_MOST) {
        return -1;
    }
    for (i = 0; i < HZ_SLOTS; i++) {
        if (hz_piece[i].on && (at < 0 || hz_piece[i].born < hz_piece[at].born)) {
            at = i;
        }
    }
    return at;
}

int mu_hazard_placing(void)
{
    return hazard_on && hz_pickers > 0;
}

/* ---- the cards ---- */

/* Several can be of one category, and one piece can come twice: of each card first its category is drawn, then the piece. One is always a
 * platform; one can be the eraser, once there is something to take away. Only one is of the strongest (HZF_BIG). */
static void deal(HzPicker* p)
{
    int i, big = 0;
    u8 had[HZ_KINDS] = { 0 };
    memcpy(p->last, p->hand, sizeof p->last);
    for (i = 0; i < HZ_CARDS; i++) {
        u16 may[HZ_KINDS];
        int n = 0, k;
        while (n == 0) {   /* a category can have run out */
            const int cat = i == 0 ? HZC_PLATFORM : draw(p, HZC_ERASER);
            for (k = 0; k < HZ_KINDS; k++) {
                if (hz_kind[k].cat == cat && had[k] < 2 && !(big && hz_kind[k].flags & HZF_BIG)) {
                    may[n++] = (u16) k;
                }
            }
        }
        p->hand[i] = may[draw(p, n)];
        had[p->hand[i]]++;
        big |= (hz_kind[p->hand[i]].flags & HZF_BIG) != 0;
    }
    if (on_stage() > 0 && !hazard_first && draw(p, 2)) {
        p->hand[HZ_CARDS - 1] = HZ_ERASER;
    }
    for (i = HZ_CARDS - 1; i > 0; i--) {
        const int k = draw(p, i + 1);
        const u16 was = p->hand[i];
        p->hand[i] = p->hand[k];
        p->hand[k] = was;
    }
}

static void go(HzPicker* p, int state)
{
    p->state = (u8) state;
    p->s = 0;
}

static void choose(HzPicker* p)
{
    p->piece = p->hand[p->at];
    p->weak = 0;
    p->dir = p->x > 0.0F ? -1 : 1;
    p->turn = 0;
    p->has_goal = 0;
    go(p, HZS_TOOK);
    sound(SFX_TAKE);
}

static void reroll(HzPicker* p)
{
    if (p->used) {
        sound(SFX_NO);
        return;
    }
    p->used = 1;
    deal(p);
    go(p, HZS_DEAL);
    p->s = 100;
    sound(SFX_TAKE);
}

/* ---- placing ---- */

static int under(f32 x, f32 y)   /* the piece the eraser is over */
{
    int i;
    for (i = 0; i < HZ_SLOTS; i++) {
        const HzPiece* q = &hz_piece[i];
        f32 w, h;
        if (q->on) {
            hz_box(q->kind, q->turn, &w, &h);
            if (fabsf(q->x - x) < w * 0.5F + 3.0F && fabsf(q->y - y) < h * 0.5F + 3.0F) {
                return i;
            }
        }
    }
    return -1;
}

/* The scales are two platforms: only these have to be clear of the stage. */
static const char* stage_in_way(const HzPicker* p, const f32 (*shape)[2])
{
    const HzKind* k = &hz_kind[p->piece];
    if (p->piece == HZ_PULLEY) {
        const char* wrong = NULL;
        int side, i;
        for (side = -1; side <= 1 && wrong == NULL; side += 2) {
            f32 to[HZ_SHAPE][2];
            for (i = 0; i < HZ_SHAPE; i++) {
                to[i][0] = p->gx + (f32) side * (k->w - k->floor_w) * 0.5F + (shape[i][0] > p->gx ? 0.5F : -0.5F) * k->floor_w;
                to[i][1] = shape[i][1];
            }
            wrong = hz_stage_in_way((const f32 (*)[2]) to, 0);
        }
        return wrong;
    }
    return hz_stage_in_way(shape, (k->flags & HZF_FLOOR) != 0);
}

const char* hz_wrong(const HzPicker* p)
{
    const HzKind* k = &hz_kind[p->piece];
    const char* stage;
    f32 shape[HZ_SHAPE][2];
    int i, n;
    if (p->piece == HZ_ERASER) {
        return p->over >= 0 ? NULL : "Point at a piece.";
    }
    n = hz_shape(p->piece, p->dir, p->turn, p->gx, p->gy, shape);
    for (i = 0; i < n; i++) {
        if (shape[i][0] < hazard_edge[0] - 0.01F || shape[i][0] > hazard_edge[1] + 0.01F || shape[i][1] < hazard_edge[2] - 0.01F ||
            shape[i][1] > hazard_edge[3] + 0.01F)
        {
            return "Too far out.";
        }
    }
    if (k->flags & HZF_FLOOR && p->line < 0) {
        return "It needs a floor under it.";
    }
    stage = stage_in_way(p, (const f32 (*)[2]) shape);
    if (stage != NULL) {
        return stage;
    }
    for (i = 0; i < HZ_PLAYERS; i++) {
        Vec3 at;
        if (mu_tennis_start_of(i, &at)) {
            const f32 him[4][2] = { { at.x - 7.0F, at.y }, { at.x + 7.0F, at.y }, { at.x + 7.0F, at.y + 20.0F }, { at.x - 7.0F, at.y + 20.0F } };
            if (hz_shapes_meet((const f32 (*)[2]) shape, n, him, 4)) {
                return "Someone starts there.";
            }
        }
    }
    for (i = 0; i < HZ_SLOTS; i++) {
        const HzPiece* q = &hz_piece[i];
        if (q->on) {
            f32 its[HZ_SHAPE][2];
            const int m = hz_shape(q->kind, q->dir, q->turn, q->x, q->y, its);
            if (hz_shapes_meet((const f32 (*)[2]) shape, n, (const f32 (*)[2]) its, m)) {
                return "Another piece is there.";
            }
        }
    }
    return NULL;
}

/* Within the edges; a piece that stands goes down onto the floor below it; one that is a little into something is moved
 * out of it, so it ends up against it. */
static void snap(HzPicker* p)
{
    p->line = -1;
    p->over = -1;
    if (p->piece == HZ_ERASER) {
        p->gx = p->x;
        p->gy = p->y;
        p->over = (s8) under(p->x, p->y);
    } else {
        const int stands = hz_kind[p->piece].flags & HZF_FLOOR;
        f32 w, h, top;
        hz_box(p->piece, p->turn, &w, &h);
        p->gx = clampf(floorf(p->x / GRID + 0.5F) * GRID, hazard_edge[0] + w * 0.5F, hazard_edge[1] - w * 0.5F);
        p->gy = clampf(floorf(p->y / GRID + 0.5F) * GRID, hazard_edge[2] + h * 0.5F, hazard_edge[3] - h * 0.5F);
        if (stands) {
            if ((p->line = (s16) hz_floor_under(p->gx, p->y, &top)) >= 0) {
                p->gy = top + h * 0.5F;
            }
        } else if (hz_wrong(p) != NULL) {
            static const f32 way[8][2] = { { 0, 1 }, { 0, -1 }, { 1, 0 }, { -1, 0 }, { 0.7071F, 0.7071F }, { -0.7071F, 0.7071F },
                                           { 0.7071F, -0.7071F }, { -0.7071F, -0.7071F } };
            const f32 x = p->gx, y = p->gy;
            f32 far, by;
            int i;
            for (far = 1.0F; far <= NUDGE; far += 1.0F) {
                for (i = 0; i < 8; i++) {
                    p->gx = x + way[i][0] * far;
                    p->gy = y + way[i][1] * far;
                    if (hz_wrong(p) == NULL) {
                        for (by = 0.5F; by > 0.05F; by *= 0.5F) {   /* back again as far as it goes */
                            const f32 bx = p->gx, b = p->gy;
                            p->gx -= way[i][0] * by;
                            p->gy -= way[i][1] * by;
                            if (hz_wrong(p) != NULL) {
                                p->gx = bx;
                                p->gy = b;
                            }
                        }
                        p->why = NULL;
                        return;
                    }
                }
            }
            p->gx = x;
            p->gy = y;
        }
    }
    p->why = hz_wrong(p);
}

static void nearest(HzPicker* p)   /* time ran out: the nearest place where it may stand, looked for in wider and wider rings */
{
    const f32 x0 = p->x, y0 = p->y, most = hazard_edge[1] - hazard_edge[0] + hazard_edge[3] - hazard_edge[2];
    f32 far;
    int i;
    for (far = 5.0F; far < most; far += 7.0F) {
        const int all = 8 + (int) (far * 0.4F);
        for (i = 0; i < all; i++) {
            const f32 a = (f32) i * 6.2831853F / (f32) all;
            p->x = clampf(x0 + cosf(a) * far, hazard_edge[0], hazard_edge[1]);
            p->y = clampf(y0 + sinf(a) * far, hazard_edge[2], hazard_edge[3]);
            snap(p);
            if (p->why == NULL) {
                return;
            }
        }
    }
}

static void take_away(int i)
{
    hz_dust(hz_piece[i].x, hz_piece[i].y);
    memset(&hz_piece[i], 0, sizeof hz_piece[i]);
}

static void put(HzPicker* p, int force)
{
    int i;
    snap(p);
    if (p->why != NULL && force) {
        nearest(p);
    }
    if (p->why != NULL) {
        p->no = 12;
        if (force) {
            go(p, HZS_DONE);   /* nowhere at all */
        } else {
            sound(SFX_NO);
        }
        return;
    }
    if (p->piece == HZ_ERASER) {
        take_away(p->over);
        lbAudioAx_800237A8(0xBA, 0x7F, 0x40);   /* as a block breaks */
    } else {
        HzPiece* q;
        if ((i = hz_oldest()) >= 0) {
            take_away(i);
        }
        for (i = 0; hz_piece[i].on; i++) {
        }
        q = &hz_piece[i];
        memset(q, 0, sizeof *q);
        q->on = 1;
        q->kind = p->piece;
        q->by = p->slot;
        q->dir = hz_kind[p->piece].flags & HZF_FACE ? p->dir : 1;
        q->turn = p->turn;
        q->weak = p->weak;
        q->x = p->gx;
        q->y = p->gy;
        q->line = p->line;
        q->born = ++hazard_born;
        q->grow_at = (f32) hz_age;
        hz_floor_keep(q);
        p->placed = 1;
        sound(SFX_TAKE);
    }
    go(p, HZS_DONE);
}

enum { P_LEFT = 1, P_RIGHT = 2, P_UP = 4, P_DOWN = 8, P_A = 16, P_B = 32, P_X = 64, P_Y = 128, P_LR = 256 };

static void turned(HzPicker* p, int dir, int turn)
{
    const int flags = hz_kind[p->piece].flags, was = p->dir, had = p->turn;
    if (flags & HZF_FACE) {
        p->dir = (s8) dir;
    }
    if (flags & HZF_SPIN) {
        p->turn = (s16) ((turn + 720) % 360);
    }
    if (p->dir != was || p->turn != had) {
        sound(SFX_MOVE);
    }
}

/* X: round to the right, or about; Y: to the left; L or R: a still's other hit; the C-stick: where it points. A still that
 * points to the left faces left, so it isn't on its head. */
static void turns(HzPicker* p, u32 hit)
{
    const HzKind* k = &hz_kind[p->piece];
    const int by = k->flags & HZF_QUARTER ? 90 : 45;
    const f32 x = hazard_pad[p->slot].cx, y = hazard_pad[p->slot].cy;
    if (hit & P_LR && k->weaks > 0) {   /* only a move that has one */
        p->weak = !p->weak;
        sound(SFX_MOVE);
    }
    if (hit & P_X) {
        turned(p, k->flags & HZF_SPIN ? p->dir : -p->dir, p->turn - by);
    } else if (hit & P_Y) {
        turned(p, k->flags & HZF_SPIN ? p->dir : -p->dir, p->turn + by);
    } else if (x * x + y * y > 0.4F && k->cat == HZC_FIGHTER) {
        const int dir = x > 0.35F ? 1 : x < -0.35F ? -1 : p->dir;
        turned(p, dir, (int) floorf(atan2f(y, x) * 57.29578F / (f32) by + 0.5F) * by - (dir < 0 ? 180 : 0));
    } else if (x * x + y * y > 0.4F) {
        const f32 up = p->piece == HZ_BILL ? 90.0F : -90.0F;   /* which way each points as it is dealt */
        turned(p, x > 0.35F ? 1 : x < -0.35F ? -1 : p->dir,
               (int) floorf((atan2f(y, x) * 57.29578F + up) / (f32) by + 0.5F) * by + 360);
    }
}

static f32 fast(void)   /* the pointer's way in a frame: the same on the screen whatever the stage */
{
    return hz_view[2] * 0.0085F;
}

/* ---- a computer player ---- */

static void pilot(HzPicker* p, int k)
{
    if (p->state == HZS_PICK) {
        if (p->s % 26 == 25 && p->s < 60 + k * 25) {
            p->at = (u8) draw(p, HZ_CARDS);
            p->moved = 0;
        } else if (p->s == 70 && !p->used && draw(p, 3) == 0) {
            reroll(p);
        } else if (p->s > 95 + k * 30) {
            choose(p);
        }
    } else if (p->state == HZS_PLACE) {
        f32 dx, dy, d;
        if (!p->has_goal || (p->s % 60 == 59 && p->why != NULL)) {
            const f32 x = p->x, y = p->y;
            int n;
            p->has_goal = 1;
            if (hz_kind[p->piece].flags & HZF_SPIN) {
                p->turn = (s16) (draw(p, hz_kind[p->piece].flags & HZF_QUARTER ? 2 : 8) * (hz_kind[p->piece].flags & HZF_QUARTER ? 90 : 45));
            }
            for (n = 0; n < 30; n++) {
                if (p->piece == HZ_ERASER) {
                    int i = draw(p, HZ_SLOTS);
                    while (!hz_piece[i].on) {
                        i = (i + 1) % HZ_SLOTS;
                    }
                    p->x = hz_piece[i].x;
                    p->y = hz_piece[i].y;
                } else {
                    p->x = hazard_edge[0] + (hazard_edge[1] - hazard_edge[0]) * (0.1F + 0.008F * (f32) draw(p, 101));
                    p->y = hazard_edge[2] + (hazard_edge[3] - hazard_edge[2]) * (0.15F + 0.007F * (f32) draw(p, 101));
                }
                snap(p);
                if (p->why == NULL) {
                    break;
                }
            }
            p->goal_x = p->x;
            p->goal_y = p->y;
            p->x = x;
            p->y = y;
        }
        dx = p->goal_x - p->x;
        dy = p->goal_y - p->y;
        d = sqrtf(dx * dx + dy * dy);
        if (d > fast()) {
            p->x += dx / d * fast();
            p->y += dy / d * fast();
        } else {
            p->x = p->goal_x;
            p->y = p->goal_y;
            if (p->s > 60) {
                put(p, 0);
            }
        }
    }
}

/* ---- a player ---- */

/* Their pad, before the game shuts it out (ft/fighter.c, where a replay's has been put in). */
void mu_hazard_input(Fighter* fp)
{
    if (hazard_on && fp->player_idx < HZ_PLAYERS && fp->kind != Ft_Kind_Nana && !fp->is_sub_fighter) {
        hazard_pad[fp->player_idx].x = fp->input.lstick[0].x;
        hazard_pad[fp->player_idx].y = fp->input.lstick[0].y;
        hazard_pad[fp->player_idx].cx = fp->input.cstick[0].x;
        hazard_pad[fp->player_idx].cy = fp->input.cstick[0].y;
        hazard_pad[fp->player_idx].held = fp->input.held_buttons[0];
    }
}

static u32 pressed(const HzPicker* p)
{
    const f32 x = hazard_pad[p->slot].x, y = hazard_pad[p->slot].y;
    const u32 b = hazard_pad[p->slot].held;
    u32 now = 0;
    now |= x < -0.5F || b & HSD_PAD_DPADLEFT ? P_LEFT : 0;
    now |= x > 0.5F || b & HSD_PAD_DPADRIGHT ? P_RIGHT : 0;
    now |= y > 0.5F || b & HSD_PAD_DPADUP ? P_UP : 0;
    now |= y < -0.5F || b & HSD_PAD_DPADDOWN ? P_DOWN : 0;
    now |= b & HSD_PAD_A ? P_A : 0;
    now |= b & HSD_PAD_B ? P_B : 0;
    now |= b & HSD_PAD_X ? P_X : 0;
    now |= b & HSD_PAD_Y ? P_Y : 0;
    now |= b & (HSD_PAD_L | HSD_PAD_R) ? P_LR : 0;
    return now;
}

static void player(HzPicker* p, u32 now)
{
    const u32 hit = now & ~p->was;
    if (p->state == HZS_PICK) {
        const int cards = HZ_CARDS, was = p->at;
        if (hit & P_LEFT) {
            p->at = (u8) ((p->at + cards - 1) % cards);
        }
        if (hit & P_RIGHT) {
            p->at = (u8) ((p->at + 1) % cards);
        }
        if (hz_pickers > 1) {   /* two rows of four */
            if (hit & P_DOWN && p->at < 4) {
                p->at = (u8) (p->at + 4 < cards ? p->at + 4 : cards - 1);
            } else if (hit & P_UP && p->at > 3) {
                p->at -= 4;
            }
        }
        if (p->at != was) {
            p->moved = 0;
            sound(SFX_MOVE);
        }
        if (hit & P_A) {
            choose(p);
        } else if (hit & (P_X | P_Y)) {
            reroll(p);
        }
    } else if (p->state == HZS_PLACE) {
        f32 x = hazard_pad[p->slot].x, y = hazard_pad[p->slot].y;
        const u32 b = hazard_pad[p->slot].held;
        if (b & (HSD_PAD_DPADLEFT | HSD_PAD_DPADRIGHT | HSD_PAD_DPADUP | HSD_PAD_DPADDOWN)) {
            x = (b & HSD_PAD_DPADRIGHT ? 1.0F : 0.0F) - (b & HSD_PAD_DPADLEFT ? 1.0F : 0.0F);
            y = (b & HSD_PAD_DPADUP ? 1.0F : 0.0F) - (b & HSD_PAD_DPADDOWN ? 1.0F : 0.0F);
        }
        if (p->s >= 6) {
            p->x = clampf(p->x + x * fast(), hazard_edge[0] + 1.0F, hazard_edge[1] - 1.0F);
            p->y = clampf(p->y + y * fast(), hazard_edge[2] + 1.0F, hazard_edge[3] - 2.0F);
        }
        turns(p, hit);
        if (hit & P_A) {
            put(p, 0);
        } else if (hit & P_B) {   /* back to the cards */
            go(p, HZS_DEAL);
            p->s = 49;
            p->left = p->left < PICK ? p->left : PICK;
            sound(SFX_BACK);
        }
    }
}

/* ---- the pause between two points (mu_tennis.c) ---- */

/* Who was knocked out in this point, of those who place after it: in teams the losing side's, after a let everyone's. */
void mu_hazard_knocked_out(const u8* out, int winner)
{
    int i;
    for (i = 0; i < HZ_PLAYERS; i++) {
        hazard_out[i] = (u8) (out[i] && (winner < 0 || mu_tennis_side(i) != winner));
    }
}

/* Before the first point: everyone places, two each when they are two, else one each (the user, 2026-12-26). */
void mu_hazard_first(void)
{
    int i, n = 0;
    for (i = 0; i < HZ_PLAYERS; i++) {
        Vec3 at;
        hazard_out[i] = (u8) mu_tennis_start_of(i, &at);
        n += hazard_out[i];
    }
    hazard_first = 1;
    hazard_more = n <= 2;
}

/* The stage has been set up again and everyone stands where they start: the camera draws back, the cards are dealt.
 * 0: nobody has anything to place. */
int mu_hazard_place_start(void)
{
    f32 high, wide;
    int i;
    hz_pickers = 0;
    hazard_point++;
    hazard_edge[0] = Stage_GetCamBoundsLeftOffset();   /* the camera's box (the user, 2026-12-27) */
    hazard_edge[1] = Stage_GetCamBoundsRightOffset();
    hazard_edge[2] = Stage_GetCamBoundsBottomOffset();
    hazard_edge[3] = Stage_GetCamBoundsTopOffset();
    high = (hazard_edge[3] - hazard_edge[2]) * 1.12F;
    wide = (hazard_edge[1] - hazard_edge[0]) * 1.02F / 1.2173F;
    hz_view[0] = (hazard_edge[0] + hazard_edge[1]) * 0.5F;
    hz_view[2] = high > wide ? high : wide;
    hz_view[1] = hazard_edge[3] - hz_view[2] * 0.48F;   /* what is left over is below, where the cards are */
    for (i = 0; i < HZ_PLAYERS && hz_pickers < HZ_PICKERS; i++) {
        Vec3 at;
        if (hazard_out[i] && mu_tennis_start_of(i, &at)) {
            HzPicker* p = &hz_picker[hz_pickers++];
            memset(p, 0, sizeof *p);
            p->slot = (u8) i;
            p->cpu = Player_GetPlayerSlotType(i) == Gm_PKind_Cpu;
            p->seed = hazard_mix(hazard_seed ^ (u32) (hazard_point * 0x10001 + i * 0x1000000));
            p->more = (u8) hazard_more;
            p->left = PICK;
            p->over = -1;
            p->line = -1;
            p->x = clampf(at.x * 1.95F, hazard_edge[0] + 10.0F, hazard_edge[1] - 10.0F);
            p->y = clampf(at.y + 45.0F, hazard_edge[2] + 10.0F, hazard_edge[3] - 10.0F);
            p->was = 0xFFFF;   /* what is held already does nothing */
            deal(p);
        }
    }
    memset(hazard_out, 0, sizeof hazard_out);
    hazard_more = 0;
    if (hz_pickers == 0) {
        return 0;
    }
    mu_slippi_names_hide(1);
    Ground_801C392C(hz_view[0], hz_view[1], hz_view[2] * 0.5F / 0.2679492F, 30.0F, 0.0F, 0.0F);   /* tan 15 */
    Camera_SetModeToFixed();
    lbAudioAx_800237A8(0xA9, 0x60, 0x40);
    return 1;
}

/* Once a frame of it: 1 when everyone is done. */
int mu_hazard_place_step(void)
{
    int k, left = 0;
    mu_slippi_names_hide(1);   /* at the match's start they are only made now */
    for (k = 0; k < hz_pickers; k++) {
        HzPicker* p = &hz_picker[k];
        const u32 now = p->cpu ? 0 : pressed(p);
        p->s++;
        p->moved++;
        if (p->no > 0) {
            p->no--;
        }
        if (p->state == HZS_DONE && p->s > 30 && p->more) {   /* the next one of the match's start */
            p->more--;
            p->placed = p->used = p->at = 0;
            p->piece = 0;
            p->left = PICK;
            p->moved = 0;
            deal(p);
            go(p, HZS_DEAL);
        }
        if (p->state == HZS_DEAL && p->s >= (p->s >= 100 ? 144 : 88)) {
            go(p, HZS_PICK);
        } else if (p->state == HZS_TOOK && p->s >= 26) {
            go(p, HZS_PLACE);
            p->left = PUT;
        }
        if (p->state == HZS_PICK || p->state == HZS_PLACE) {
            if (--p->left <= 0) {
                if (p->state == HZS_PICK) {
                    choose(p);
                } else {
                    put(p, 1);
                }
            } else {
                if (p->left < 180 && p->left % 60 == 59) {
                    sound(SFX_MOVE);
                }
                if (p->cpu) {
                    pilot(p, k);
                } else {
                    player(p, now);
                }
            }
        }
        p->was = now;
        if (p->state == HZS_PLACE) {
            snap(p);
        }
        hz_hand_place(p, k);
        left |= p->state != HZS_DONE || p->s <= 40;
    }
    if (!left) {
        hz_pickers = 0;
        hazard_first = 0;
        mu_slippi_names_hide(0);
    }
    return !left;
}
