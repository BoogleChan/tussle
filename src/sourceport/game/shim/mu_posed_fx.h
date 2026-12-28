/* The effects a posed model's animation asks for: the game's own, on a door of the character select (mu_posed_fx.c).
 * SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef MU_POSED_FX_H
#define MU_POSED_FX_H
#include "mu_posed.h"

typedef struct PosedFx PosedFx;

int mu_posed_fx_enter(void);         /* once in a scene that has no effects of its own; 0: no memory for them */
void mu_posed_fx_leave(void);
PosedFx* mu_posed_fx_make(PosedModel* m, int place);   /* place 0 to 3: whose particles they are; two models may share one */
void mu_posed_fx_free(PosedFx* fx);  /* before its model */
void mu_posed_fx_clear(PosedFx* fx);
void mu_posed_fx_step(PosedFx* fx, const PosedScript* s);   /* a frame of the pose, whose joints stand as they are in it */
void mu_posed_fx_run(void);          /* the particles of all, once a frame */
void mu_posed_fx_draw(PosedFx* fx);  /* by the camera that is set, over the model */
void mu_posed_fx_particles(int place);
#endif
