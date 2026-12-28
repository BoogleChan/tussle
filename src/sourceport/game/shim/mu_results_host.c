/* The results screen's highlights: the host's calls for shim/mu_results.c, MuHostApi::results (version 54). Apart from
 * it because the host's headers and the decomp's controller header each define ssize_t.
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include <string.h>
#include "mu_shim.h"
#include "mu_results.h"

static int have(void) { return mu_host != NULL && mu_host->version >= 68 && mu_host->results != NULL; }

int mu_results_host_open(void) { return have() ? mu_host->results(MU_RESULTS_OPEN, NULL) : 0; }

void mu_results_host_close(void)
{
    if (have()) mu_host->results(MU_RESULTS_CLOSE, NULL);
}

int mu_results_host_step(MuResultsReel* io)
{
    MuResults r;
    int state;
    if (!have()) return MU_REEL_NONE;
    memset(&r, 0, sizeof r);
    r.play = io->play;
    r.x0 = io->x0;
    r.y0 = io->y0;
    r.x1 = io->x1;
    r.y1 = io->y1;
    r.alpha = io->alpha;
    r.big = io->big;
    r.tab = io->tab;
    r.stay = io->stay;
    r.held = io->held;
    r.timeline = io->timeline;
    r.page = io->page;
    r.card = io->card;
    r.card_width = io->card_width;
    r.card_height = io->card_height;
    r.card_format = io->card_format;
    state = mu_host->results(MU_RESULTS_STEP, &r);
    io->by = r.by;
    io->who = r.who;
    io->ko = r.ko;
    io->bright = r.bright;
    io->tab = r.tab;
    io->flags = r.flags;
    io->hits = r.hits;
    io->damage = r.damage;
    return state;
}

int mu_results_host_stats(MuResultsStats out[4])
{
    MuMatchStats in[4];
    int i, state;
    if (mu_host == NULL || mu_host->version < 57 || mu_host->match_stats == NULL) return -1;
    state = mu_host->match_stats(in);
    for (i = 0; state == 1 && i < 4; i++) {
        out[i].kills = in[i].kills;
        out[i].openings = in[i].openings;
        out[i].conversions = in[i].conversions;
        out[i].damage = in[i].damage;
        out[i].neutral_wins = in[i].neutral_wins;
        out[i].counter_hits = in[i].counter_hits;
        out[i].good_trades = in[i].good_trades;
        out[i].rolls = in[i].rolls;
        out[i].air_dodges = in[i].air_dodges;
        out[i].spot_dodges = in[i].spot_dodges;
        out[i].wavedashes = in[i].wavedashes;
        out[i].wavelands = in[i].wavelands;
        out[i].dash_dances = in[i].dash_dances;
        out[i].ledge_grabs = in[i].ledge_grabs;
        out[i].inputs = in[i].inputs;
        out[i].digital = in[i].digital;
        out[i].l_cancels = in[i].l_cancels;
        out[i].l_cancels_missed = in[i].l_cancels_missed;
    }
    return state;
}

_Static_assert((int) MU_REEL_NONE == (int) MU_RESULTS_NONE && (int) MU_REEL_LOADING == (int) MU_RESULTS_LOADING &&
               (int) MU_REEL_READY == (int) MU_RESULTS_READY,
               "mu_results.h's reel states are the host's");
_Static_assert((int) MU_REEL_LEFT == (int) MU_RESULTS_LEFT && (int) MU_REEL_C_UP == (int) MU_RESULTS_C_UP &&
               (int) MU_REEL_CLOSEST == (int) MU_RESULTS_CLOSEST && (int) MU_REEL_PRACTISE == (int) MU_RESULTS_PRACTISE &&
               (int) MU_REEL_SIMPLE == (int) MU_RESULTS_SIMPLE,
               "and its tabs' bits");
