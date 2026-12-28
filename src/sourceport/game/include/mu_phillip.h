/* Phillip's AI on a CPU's port (slippi-crt-recomp): shim/mu_phillip.c, for gm/gmvs.c.
 * SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef MU_PHILLIP_H
#define MU_PHILLIP_H

/* A match is about to be built: which of its CPUs the host plays, a bit a player. Each player: character, type,
 * controller (the setup's own bytes), 0. NULL: a match that isn't recorded, which he can't see. */
int mu_phillip_host(const unsigned char players[4][4]);

#endif
