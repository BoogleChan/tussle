/* Smashketball and Soccer: what the match (mu_hoops.c) and the ball (mu_hoops_ball.c) share.
 * SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef MU_HOOPS_H
#define MU_HOOPS_H
#include <melee/gr/forward.h>
#include <melee/it/forward.h>
#include <sysdolphin/baselib/forward.h>

enum { HOOPS_OFF, HOOPS_BASKET, HOOPS_SOCCER };

/* The courts' numbers, as tools/court_builder/courts.py builds them (Remix's units, 30 to one of Melee's). */
#define HP(x) ((x) / 30.0F)
#define HOOP_X HP(3882.5F)        /* the rings' middles */
#define HOOP_Y HP(1068.15F)       /* a ball that comes down past this, */
#define HOOP_NEAR HP(3504.0F)     /* this far out, is in */
#define GOAL_LINE HP(4288.0F)
#define BARREL_X HP(3954.0F)
#define BARREL_Y HP(2944.0F)
#define PIT_Y HP(-4480.0F)
#define PIT_X HP(3926.0F)          /* the middle of the gap between the floor and the wall */

enum { HOOPS_SFX_BOUNCE, HOOPS_SFX_FIRE, HOOPS_SFX_START, HOOPS_SFX_END, HOOPS_SFX_COUNT };

/* The match */
int hoops_kind(void);
void hoops_sfx(int id);
int hoops_barrel_free(int side);                 /* nobody is in it */
void hoops_barrel_ball(int side);                 /* the ball went in or out of it */

/* The ball */
HSD_GObj* hoops_ball_make(void);
void hoops_ball_start(HSD_GObj* ball, int golden);   /* appears in the middle */
void hoops_ball_hide(HSD_GObj* ball);
int hoops_ball_scored(HSD_GObj* ball);           /* -1, or the side whose hoop or goal it went in: 0 left, 1 right */
int hoops_ball_golden(HSD_GObj* ball);
int hoops_ball_hitter(HSD_GObj* ball);           /* the last player to hit it; -1 nobody */
int hoops_ball_barrel(HSD_GObj* ball);           /* the barrel it is in; -1 none */
#endif
