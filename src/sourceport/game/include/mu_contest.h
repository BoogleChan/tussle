/* The contest of single-player modes (shim/mu_contest.c; docs/stadium-mode-2026-12-22.md): its turns.
 * SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef MU_CONTEST_H
#define MU_CONTEST_H
#include "mu_contest_rules.h"

typedef struct MuContestPlayer {
    int kind;                 /* 1 a player, 0 nobody */
    int character, costume;   /* CharacterKind */
    int port;                 /* the controller, 0-3 */
    char name[24];            /* empty: P1 to P4 */
} MuContestPlayer;

/* Opens the contest on the host's menu (the first player's): the game mode to go to for it, and the one to go back to. */
int mu_contest_open_menu(const MuContestPlayer* players, int back);
/* Without its screens, for tests: the game mode of its first turn, -1 when nothing that is on can be played. */
int mu_contest_begin(const MuContestSettings* set, const MuContestPlayer* players, unsigned int seed);
int mu_contest_on(void);
int mu_contest_online(void);   /* with players on other PCs (mu_contest_net.h) */
/* A lobby room's game mode (gm/gmvsmelee.c, mn/mncharsel.c). go: the room's match begins, `vs` is VS mode's data as the
 * stage select left it; 1: it is a contest, and the next game mode is set. back: the select is there again; 1: from a
 * contest, and *winner is its champion's port as a bit, 0 when nobody won. */
int mu_contest_room_go(const void* vs);
int mu_contest_room_back(int* winner);
int mu_contest_test_online(void* start_melee_data);   /* tests: the game mode to go to, 0 not asked for */
/* From an event of Training CE, as its score changes: the count so far (Reaction Test: frames over its five shines). */
void mu_contest_count(int value);
int mu_contest_clock(void);   /* the event on has no end of its own: the contest's clock is at the top of the screen */
/* gm/gm_1A3F.c, around a turn's match. */
struct GameModeState;
int mu_contest_first_state(int mode);               /* 1: the match, its character select passed over */
int mu_contest_prepare_scene(int mode, int state);  /* before the preload: what the select would have left */
void mu_contest_entered(int mode, struct GameModeState* state);   /* its rules are set: no pause, no retry, our clock */
int mu_contest_exit(int mode, struct GameModeState* state);       /* 1: a turn ended here, not the mode's own way */
/* gm/gmmultiman.c: Break the Targets' stage, `own` when no contest is on. */
int mu_contest_target_stage(int own);
int mu_contest_stadium_frozen(void);   /* Pokemon Stadium stays as it is: shim/mu_replay_abi.c */
void mu_contest_frame(void);
void mu_contest_test(void);

#endif
