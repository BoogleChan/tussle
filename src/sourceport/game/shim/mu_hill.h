/* King of the Hill (mu_hill.c), between its files. SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef MU_HILL_H
#define MU_HILL_H

#define HILL_SLOTS 6
enum { HILL_BEFORE, HILL_PLAY, HILL_OVER };
enum { HILL_NOBODY = -1, HILL_CONTESTED = -2 };

int hill_plays(int slot);
int hill_side(int slot);
int hill_is_king(int slot);
int hill_state(int* king);
int hill_frames_left(int side);
int hill_match_counts(void);
void mu_hill_hud_reset(void);

#endif
