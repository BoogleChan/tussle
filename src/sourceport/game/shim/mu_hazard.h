/* Hazard Mode's own parts (mu_hazard.c the rules, mu_hazard_pieces.c what the pieces do, mu_hazard_models.c and
 * mu_hazard_wire.c what they look like, mu_hazard_cards.c the cards and the placing).
 * SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef MU_HAZARD_H
#define MU_HAZARD_H
#include <Runtime/platform.h>
#include <dolphin/mtx.h>
#include <melee/ft/forward.h>
#include <melee/gr/forward.h>
#include <melee/it/forward.h>
#include <sysdolphin/baselib/forward.h>

enum { HZ_PLAYERS = 6, HZ_PICKERS = 4, HZ_CARDS = 8, HZ_MOST = 12, HZ_SLOTS = HZ_MOST + 1, HZ_SHAPE = 8 };

enum { HZC_HAZARD, HZC_PLATFORM, HZC_GIMMICK, HZC_FIGHTER, HZC_WALL, HZC_TRAP, HZC_ERASER, HZ_CATS };

#include "mu_hazard_moves.h"   /* HZ_STILLS */
enum {
    HZ_KLAP, HZ_BILL, HZ_BARREL, HZ_N64, HZ_TOOLS,
    HZ_LEDGE, HZ_WIDE, HZ_BLOCK,
    HZ_BRICK, HZ_SPIN, HZ_DONUT, HZ_CARPET, HZ_TILT, HZ_CLOUD, HZ_PULLEY,
    HZ_SHOCK, HZ_SQUARE, HZ_RACE, HZ_SPIKES, HZ_FIRE, HZ_LIGHT, HZ_FLAME, HZ_NEON,
    HZ_MINE, HZ_BOBOMB, HZ_BUMPER, HZ_FREEZE, HZ_BOMB, HZ_OIL,
    HZ_ERASER,
    HZ_STILL, HZ_KINDS = HZ_STILL + HZ_STILLS   /* the fighters' moves, one after the other */
};

enum { HZF_SPIN = 1, HZF_FACE = 2, HZF_FLOOR = 4, HZF_BIG = 8, HZF_QUARTER = 16 };   /* turned by 45 degrees; left or right; stands on a floor */
enum { HZP_NONE, HZP_THROUGH, HZP_SOLID, HZP_PULLEY };            /* what one can stand on */

typedef struct HzHit {   /* where it hurts, from its middle as it faces right, and the attack's own numbers */
    f32 x, y, r;
    s16 damage, angle, growth, fixed, base;   /* fixed: 0, or what is counted with in place of the percent */
    u8 element, loud, sound;                  /* HitElement_, sfx_severity, sfx_kind */
} HzHit;

typedef struct HzKind {
    const char *name, *says;
    u8 cat, flags, solid;
    f32 w, h;            /* its size, in the stage's units */
    f32 cut[4];          /* what is missing at its corners, slantwise: top right, top left, bottom left, bottom right */
    f32 floor_w, floor_y;   /* the floor on it: how wide (0: as it is) and how far over its middle */
    f32 root;            /* whom it hits flies away from here: a still's own feet, from its middle */
    u8 hits, weaks;
    HzHit hit[4], weak[4];   /* weak: the move's other hit (HzPiece weak), if weaks */
} HzKind;
extern const HzKind* hz_kind;                    /* HZ_KINDS of them, from a match's start on */

/* A fighter's move as tools/hazard_moves.py writes it (mu_hazard_moves.h says what is what); lengths in hundredths. */
typedef struct HzMoveHit {
    s16 x, y, r, damage, angle, growth, fixed, base;
    u8 element, loud, sound;
} HzMoveHit;
/* What it holds that isn't of its own model (mu_hazard_arms.inc): which of its file's articles, the part that holds it, the
 * article's animation (-1 none) and its frame. */
enum { HZ_HOLDS_NOTHING, HZ_HOLDS_ITEM, HZ_HOLDS_UNDER, HZ_HOLDS_NUMBER, HZ_HOLDS_CHAIN, HZ_HOLDS_YOYO, HZ_HOLDS_EFFECT };
typedef struct HzHeld { s8 how, article, part, anim, frame; } HzHeld;
typedef struct HzMove {
    const char *name, *says;
    u8 of;
    s16 move, frame;
    u8 big, hits, weaks;
    s16 first, mid[3], size[6];
    s8 show[11];
    HzHeld held;
} HzMove;
extern const HzMove hz_move[HZ_STILLS];
extern const HzMoveHit hz_move_hit[];
extern const char* const hz_cat_name[HZ_CATS];   /* above the cards */
extern const char* const hz_cat_long[HZ_CATS];

typedef struct HzPiece {
    u8 on, by;
    u8 weak;                 /* a still's: its weak hit */
    u16 kind;
    s8 dir;                  /* a "face" piece: 1 right, -1 left */
    s16 turn;                /* a "spin" piece: degrees */
    u16 born;                /* the match's nth */
    f32 x, y;                /* its middle, as it was put down */
    s16 line;                /* the floor it stands on, -1: none */
    f32 along;               /* and how far from that line's first end */
    f32 grow_at;             /* the frame it was put down (hz_age), for its picture */
    /* from here: this point's, new at each start */
    f32 dx, dy, tip, v;      /* v: how fast it goes, or how far */
    s16 way, t, spent, ridden, refresh;   /* way: what it is doing, t: for how long */
    s16 hold, fire, back;    /* a barrel's: frames with someone in it (below 0: it takes nobody yet), until it fires;
                                since it came back (it blinks) */
    u8 away;                 /* broken, turning: nobody can stand on it */
    HSD_GObj* rider;         /* in the barrel */
    HSD_GObj* item;          /* what does the hurting */
} HzPiece;
extern HzPiece hz_piece[HZ_SLOTS];
extern int hz_live;          /* frames since this point's Go; 0: nothing moves or hurts */
extern int hz_age;           /* frames of the match, the placing's too */

enum { HZS_DEAL, HZS_PICK, HZS_TOOK, HZS_PLACE, HZS_DONE };
typedef struct HzPicker {
    u8 slot, state, at, used, cpu, placed, more;   /* more: to place after this one */
    u16 piece, hand[HZ_CARDS], last[HZ_CARDS];
    s16 s, left, moved, no;
    s8 dir;
    u8 weak;
    s16 turn;
    f32 x, y, gx, gy;        /* where it points; where the piece would be */
    s16 line;
    const char* why;         /* NULL: it can stand there */
    s8 over;                 /* the eraser's: the piece under it, -1 none */
    f32 goal_x, goal_y;
    u8 has_goal;
    u32 seed;
    u32 was;
    f32 sx, sy, hx, hy;      /* the picture's: the piece and the fingertip as they glide */
    u8 hand_in;
} HzPicker;
extern HzPicker hz_picker[HZ_PICKERS];
extern int hz_pickers;       /* placing now: how many */
extern f32 hz_view[3];       /* the placing's picture: its middle, and how high it is */

int mu_tennis_start_of(int slot, Vec3* at);   /* where a player of the match starts (mu_tennis.c); 0: they play no more */
int hz_klap_frame(void);             /* of its leap, the original's frames; -1 while it is under water */
f32 hz_seen(const HzPiece* q);       /* how much of it is seen: 1 all, 0 nothing */
u32 hz_chance(int slot, int count);  /* 0 to count - 1, the same for everyone in the match (mu_hazard.c) */
enum { BILL_WAIT, BILL_FLY, BILL_DRILL, BILL_FLASH, BILL_BLAST, BILL_GONE };
enum { DONUT_STILL, DONUT_SHAKE, DONUT_FALL, DONUT_GONE };
int hz_oldest(void);         /* the piece the next one takes away, -1: there is room */
void hz_box(int kind, int turn, f32* w, f32* h);
const char* hz_wrong(const HzPicker* p);

void hz_floor_keep(HzPiece* q);    /* it stands on q->line: remember where on it */

/* the match (mu_tennis.c asks) */
struct StartMeleeRules;
int mu_hazard_rules_on(const struct StartMeleeRules* rules);
void mu_hazard_match_start(int on);
void mu_hazard_knocked_out(const u8* out, int winner);
void mu_hazard_first(void);
int mu_hazard_place_start(void);
int mu_hazard_place_step(void);

/* the pieces (mu_hazard_pieces.c) */
void hz_stage_again(void);   /* the stage has been set up: the pieces on it */
void hz_live_start(void);    /* a point is about to start */
void hz_live_step(void);     /* once a frame of play */
int hz_floor_under(f32 x, f32 y, f32* top);     /* the line of the highest floor at x under y + 6, -1 none */
const char* hz_stage_in_way(const f32 (*shape)[2], int stands);
int hz_shape(int kind, int dir, int turn, f32 x, f32 y, f32 (*to)[2]);   /* its outline: HZ_SHAPE points */
int hz_shapes_meet(const f32 (*a)[2], int n, const f32 (*b)[2], int m);
void hz_dust(f32 x, f32 y);                     /* a piece breaks or goes */

/* what is seen */
void hz_models_load(void);   /* a match's start: reads the disc */
void hz_look_make(void);     /* the stage has been set up: what draws the pieces */
/* A piece's model at (x, y): size 1 as placed; tint NULL for its own colours. From the draw of a GObj, a camera current. */
void hz_model_draw(int kind, f32 x, f32 y, int dir, int turn, int weak, f32 size, f32 frame, const f32* tint, const HzPiece* live);
HSD_LObj* hz_lights(void);             /* fighters' own light, for the cards */
void hz_tlut_near(void* tobjdesc);             /* its palettes into memory a palette can be in */
void hz_paint_begin(int add);                  /* plain colours in the current camera's space, until hz_paint_end */
void hz_paint_end(void);
void hz_paint_quad(const f32 (*p)[2], f32 z, const f32* c, f32 a);
void hz_paint_line(f32 x0, f32 y0, f32 x1, f32 y1, f32 wide, f32 z, const f32* c, f32 a);
void hz_wire_load(void);
const char* hz_wire_whose(int still);        /* the fighter's name */
void hz_wire_step(void);                      /* once a frame that is drawn: makes the stills that are wanted, a little at a time */
void hz_board_load(int board);                /* the wire frames' lines (0) or their board with the emblem (1), as texture 0 */
void hz_wire_draw(int still, int weak, Mtx at, const f32* tint);
int hz_cards_read(u8* room, u32 most);        /* once a session, before the models: `room` is only borrowed */
void hz_cards_load(void);
void mu_slippi_names_hide(int hide);          /* mu_slippi_splash.c */
void hz_places_draw(void);                    /* the pieces being placed, by the match's camera */
extern f32 hz_alpha;                          /* a model's, 1 but for a card that goes */
void hz_hand_place(HzPicker* p, int k);         /* the fingertip's way, once a frame */
#endif
