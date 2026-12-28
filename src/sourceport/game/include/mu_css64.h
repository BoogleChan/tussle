/* The character select's Smash 64 style (mu_css64.c). Melee's files know it by these alone.
 * SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef MU_CSS64_H
#define MU_CSS64_H
struct HSD_JObj;
struct HSD_CObj;
struct HSD_LObj;
struct HSD_Fog;

/* The select is made: its doors' portraits (`doors` of them), its camera, lights and fog, put back after a fighter is drawn. */
void mu_css64_enter(struct HSD_JObj* const* portraits, int doors, struct HSD_CObj* camera, struct HSD_LObj* lights, struct HSD_Fog* fog);
void mu_css64_leave(void);
int mu_css64_on(void);
/* Each frame. ckind: the fighter in the door, -1 none; costume: vanilla's (an added one's base), added 1 on, or 0;
 * held: its coin is still in a hand. */
void mu_css64_door(int door, int ckind, int costume, int added, int held);
void mu_css64_frame(void);
void mu_css64_tint(int door, int k);   /* how dark the select shows the door, 255 as it is */

/* Cosmetics > Character select's Try it: the menu opens Versus' own select in that style; anything that would leave it
 * goes back (nothing chosen is kept: that is what going back does), and the page opens again. */
int mu_css_try_begin(void);    /* the menu, each frame: 1 when the page has asked */
int mu_css_trying(void);
int mu_css_try_over(void);     /* the menu is made: 1 when it comes back from one */
#endif
