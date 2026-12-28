/* The contest of single-player modes, between its turns (mu_contest.c) and its screens (mu_contest_screens.c).
 * SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef MU_CONTEST_SCREENS_H
#define MU_CONTEST_SCREENS_H
#include "mu_contest.h"
#include "mu_phillip_menu.h"

enum { CP_SETUP, CP_FIGHTER, CP_COSTUME, CP_VOTE, CP_WHEEL, CP_TURN, CP_RESULT, CP_CHAMPION, CP_WAIT };

extern MuContest mu_ct;                                  /* the contest, once it has begun */
extern MuContestPlayer mu_ct_player[MU_CONTEST_PLAYERS]; /* what each plays now; as they came: mu_contest_as_came */
extern MuContestSettings mu_ct_set;                      /* what the host has set */
extern int mu_ct_page;                                   /* the page the next scene of ours opens on */
extern int mu_ct_wheel_fighter;                          /* the wheel's: a fighter for everyone, by place; -1: the event */

const char* mu_contest_event_name(int event);
int mu_contest_pool_character(int place);                /* the pool's 25 places, as the character select has them */
int mu_contest_arena_kind(int place);                    /* StKind of the stage select's place */
#define MU_CONTEST_FAST (1u << 9 | 1u << 10)             /* Falco's and Fox's */

int mu_contest_ready(void);       /* the host begins: 0 when nothing that is on can be played */
void mu_contest_as_came(void);    /* everyone's own fighter again */
void mu_contest_dressed(void);    /* the fighters are settled: which events they can play */
const char* mu_contest_score_text(int event, const MuContestScore* s);   /* as the pages write it; empty when not played */
int mu_contest_go_next(void);     /* the next event: CP_VOTE, CP_WHEEL, CP_TURN, or CP_CHAMPION */
void mu_contest_play(void);       /* off to the turn of mu_contest_turn(&mu_ct) */
void mu_contest_leave(void);      /* back to where it was opened from */
int mu_contest_end(void);         /* over, with the points as they are: CP_CHAMPION */
int mu_contest_event_done(void);  /* everyone still here has played: its points are given: CP_RESULT */
int mu_contest_scene_over(void);  /* a scene of the contest's is over: 1, there is none after it */
int mu_contest_in_room(void);     /* a lobby room's match */
void mu_contest_page_gone(void);
unsigned int mu_contest_page_sum(unsigned int sum);

/* A match against Phillip (mu_contest_phillip.c). Presets by their number in the host's order, as the rules draw them. */
enum { CPH_LISTING, CPH_GETTING, CPH_READY, CPH_NONE };
unsigned int mu_contest_no_courts(void);         /* bits: the events whose court this PC lacks */
int mu_contest_presets_here(void);               /* how many there are; 0: he can't play here */
int mu_contest_preset(int n, MuCtPreset* out);
int mu_contest_phillip_page(int t);              /* the same, as the players' PCs agree on it: t, frames of its page */
int mu_contest_phillip_port(int turn);           /* whose port he plays on in that player's turn */
unsigned int mu_contest_phillip_sum(unsigned int sum);
int mu_contest_phillip_step(void);               /* each frame until he is READY, or NONE: a level 9 CPU has his place */
int mu_contest_phillip_state(void);              /* the same, to draw it */
void mu_contest_phillip_fresh(void);
void mu_contest_phillip_skip(void);              /* don't wait: NONE */
int mu_contest_phillip_percent(void);            /* of his AIs' download */
const char* mu_contest_phillip_name(void);       /* the preset's */
int mu_contest_phillip_pro(void);
int mu_contest_phillip_kind(void);               /* CharacterKind; -1 not drawn yet */
int mu_contest_phillip_costume(const MuContestPlayer* against);
void mu_contest_phillip_seat(int port);
void mu_contest_phillip_nobody(void);            /* a match without him, whatever this PC's own settings say of its ports */

/* The stage everyone moves about on (mu_contest_stage.c), a match: with the wheel's box (CP_WHEEL), or waiting. */
struct GameModeState;
void mu_contest_stage_enter(struct GameModeState* state);
void mu_contest_stage_exit(struct GameModeState* state);
int mu_contest_stage_on(void);
extern int mu_ct_broke[MU_CONTEST_PLAYERS];
/* Its page (mu_contest_screens.c). */
int mu_contest_stage_has(int slot, int wheel);   /* that player moves about on it */
int mu_contest_stage_open(int wheel);
void mu_contest_stage_draw(void);
void mu_contest_stage_step(void);
void mu_contest_stage_close(void);

/* The screens' scene. */
void mu_contest_scene_enter(void* data);
void mu_contest_scene_frame(void);
void mu_contest_scene_exit(void* data);
#endif
