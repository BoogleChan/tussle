/* Volleyball Mode: what the court (mu_volley.c) and the ball (mu_volley_ball.c) share.
 * SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef MU_VOLLEY_H
#define MU_VOLLEY_H
#include <melee/cm/forward.h>
#include <melee/gr/forward.h>
#include <melee/it/forward.h>
#include <sysdolphin/baselib/forward.h>

#define VLY_DMG_MIN 95          /* the ball's damage at the serve, and what it decays to */

/* The ball's states. */
enum { VLY_SPAWN, VLY_WAIT, VLY_OUTPLAY, VLY_LAND, VLY_GONE };

/* The sounds of Akaneia's volley.ssm, by their scripts. */
enum { VLY_SFX_HIT = 0, VLY_SFX_BOUNCE = 5, VLY_SFX_POINT = 10, VLY_SFX_GAME = 11, VLY_SFX_DEUCE = 12 };

/* The court */
void vly_sfx(int id);
void vly_deuce_sound(void);       /* Tennis Mode's deuce has it too; silent if the sounds are not there */
HSD_GObj* vly_map(int id);        /* makes one of the stage's models with its callbacks */
int vly_side_of(int slot);        /* 0 left, 1 right */
void vly_touched(int slot);       /* for the results' order */
Vec3 vly_serve_point(int side);

/* The ball */
HSD_GObj* vly_ball_make(int side);
void vly_ball_explode(HSD_GObj* ball);
void vly_ball_outplay(HSD_GObj* ball);
void vly_ball_return(HSD_GObj* ball, f32 dir);   /* one player: it comes back by itself */
int vly_ball_served(HSD_GObj* ball);
int vly_ball_touches(HSD_GObj* ball, int* side);  /* in a row, by this side (-1 none yet) */
int vly_ball_take_landed(HSD_GObj* ball);
int vly_ball_take_net_hit(HSD_GObj* ball);
#endif
