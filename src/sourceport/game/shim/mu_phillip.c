/* Phillip's AI on a CPU's port (slippi-crt-recomp): the host's call for gm/gmvs.c, MuHostApi::match_start (version 53).
 * The host runs the AI (runtime/hle/phillip_ai.cpp): it reads the match from the recording's events (mu_replay.c) and
 * answers through the controller of the port. Apart from gmvs.c because the host's headers and the decomp's each
 * define ssize_t.
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include "mu_shim.h"
#include "mu_phillip.h"

int mu_phillip_host(const unsigned char players[4][4])
{
    MuMatchSlot p[4];
    int i;
    if (mu_host == NULL || mu_host->version < 53 || mu_host->match_start == NULL) return 0;
    if (players == NULL) return mu_host->match_start(NULL);
    for (i = 0; i < 4; i++) {
        p[i].character = (int8_t) players[i][0];
        p[i].type = players[i][1];
        p[i].controller = players[i][2];
        p[i].reserved = 0;
    }
    return mu_host->match_start(p);
}
