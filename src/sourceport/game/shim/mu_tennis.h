/* Tennis Mode's score, between its rules (mu_tennis.c) and its board (mu_tennis_board.c, mu_tennis_fighter.c,
 * mu_tennis_letters.c).
 * SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef MU_TENNIS_H
#define MU_TENNIS_H
#include <Runtime/platform.h>
#include <dolphin/gx/GXStruct.h>

#define TENNIS_PLAYERS 6

typedef struct TennisSide {   /* a player, or a team */
    u8 points;   /* 0-3: 0, 15, 30, 40 */
    u8 ad;       /* the advantage */
    u8 game;     /* game point: the side's next point wins the match */
} TennisSide;

typedef struct TennisScore {
    TennisSide was[TENNIS_PLAYERS], now[TENNIS_PLAYERS];   /* by side: before the point, and after it */
    s8 scorer;   /* the side that scored, -1 none */
    u8 won;      /* and won the game, the match with it */
    u8 deuce;    /* it is deuce with this point: level at 40, or level again after an advantage */
    u8 warns;    /* game point has its warning (not in replays from before it) */
    u8 reached;  /* a side came to game point with this point */
    u8 out;      /* the frame the board starts to leave: the scorer's victory pose has ended */
    u8 kind[TENNIS_PLAYERS];   /* by player: the fighter they were as the point was scored (Zelda or Sheik) */
    u8 pose[TENNIS_PLAYERS];   /* its victory pose, 1-3 */
    u8 scored[TENNIS_PLAYERS]; /* the points they have taken: the poses come up in turn */
} TennisScore;

/* The score while the board is up, and the frames since the KO; NULL otherwise. */
const TennisScore* mu_tennis_score(int* age);
int mu_tennis_side(int slot);
int mu_tennis_now(void);   /* this match is Tennis Mode's */

/* The board's times, in frames from the KO (the agreed mockup's): each card follows the one before it. It leaves at
 * TennisScore.out, never before BOARD_OUT, and is gone BOARD_LEAVE later. */
enum { BOARD_IN = 8, BOARD_STAGGER = 2, BOARD_CHANGE = 40, BOARD_OUT = 92, BOARD_LEAVE = 22 };
/* Volleyball's deuce sign goes by over the board once the numbers have come in: when, how long, and its sound's frame. */
enum { DEUCE_IN = 62, DEUCE_LONG = 50, DEUCE_SOUND = 8 };
/* Game point's warning, on the card of whoever is there: it starts once the number has come in, and the board stays until
 * it has come in too (its own 50 frames) and been read. */
enum { WARN_IN = 62, WARN_LONG = 80 };
void mu_tennis_board_make(void);    /* a match starts: no board yet */
void mu_tennis_board_cards(void);   /* its fighters are made: everything the board draws is loaded here */

/* The victory poses: how long one is, and which comes up for a fighter's nth point. The match's length depends on them. */
int mu_tennis_pose_frames(int kind, int pose);
int mu_tennis_pose_pick(int kind, int nth);

/* The board's own parts. */
void mu_tennis_fighters_clear(void);
void mu_tennis_fighter_make(int card, int slot);
void mu_tennis_fighter_draw(int card, int kind, int pose, f32 frame, const f32* box, f32 wide, GXColor back, f32 alpha);
void mu_tennis_letters_make(void);
void mu_tennis_letters_of(const char* used);   /* others than the board's, for the contest's screens; "0" among them */
void mu_tennis_letters(const char* s, f32 x, f32 y, f32 size, f32 w, const f32* color, f32 alpha, f32 enter);
void mu_tennis_quad(f32 x0, f32 y0, f32 x1, f32 y1);
#endif
