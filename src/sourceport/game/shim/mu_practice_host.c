/* Solo practice (slippi-crt-recomp): the host's call for shim/mu_practice.c, MuHostApi::practice (version 52). Apart
 * from it because the host's headers and the decomp's controller header each define ssize_t.
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include <string.h>
#include "mu_shim.h"
#include "mu_practice.h"

int mu_practice_host(int op, MuPracticeInfo* io)
{
    MuPractice p;
    int answer;
    if (mu_host == NULL || mu_host->version < 52 || mu_host->practice == NULL) return 0;
    memset(&p, 0, sizeof p);
    p.page = io->page;
    p.event = io->event;
    p.scene = io->scene;
    if (op == MU_PRACTICE_POLL) p.port = io->under;
    answer = mu_host->practice(op, &p);
    if (op == MU_PRACTICE_HINT && answer) {
        io->page = p.page;
        io->character = p.character;
        io->costume = p.costume;
        io->opponent = p.opponent;
        io->opponent_costume = p.opponent_costume;
        io->under = p.port;
    }
    if (op == MU_PRACTICE_GO && answer) {
        io->page = p.page;
        io->event = p.event;
        io->character = p.character;
        io->costume = p.costume;
        io->opponent = p.opponent;
        io->opponent_costume = p.opponent_costume;
        io->port = p.port;
    }
    return answer;
}
