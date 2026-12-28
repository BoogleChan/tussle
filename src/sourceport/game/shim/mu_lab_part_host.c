/* A part of a replay in the Lab: the host's call for shim/mu_lab_part.c, MuHostApi::lab_part. Apart from it because the
 * host's headers and the decomp's controller header each define ssize_t (as shim/mu_practice_host.c).
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include <string.h>
#include "mu_shim.h"
#include "mu_lab_part.h"

int mu_lab_part_host(int op, int entry, MuLabPartInfo* io)
{
    MuLabPart p;
    int answer;
    if (mu_host == NULL || mu_host->version < 55 || mu_host->lab_part == NULL) return 0;
    memset(&p, 0, sizeof p);
    answer = mu_host->lab_part(op, entry, &p);
    if (answer && io != NULL) {
        io->start = p.start;
        io->end = p.end;
        io->still = p.still;
        io->stage = p.stage;
        io->character = p.character;
        io->costume = p.costume;
        io->opponent = p.opponent;
        io->opponent_costume = p.opponent_costume;
        io->port = p.port;
        io->entry = p.entry;
        io->match_port[0] = p.match_port[0];
        io->match_port[1] = p.match_port[1];
    }
    return answer;
}
