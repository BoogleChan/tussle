/* The results screen with the match's highlights in a card of its own (shim/mu_results.c).
 * docs/results-highlights-2026-12-21.md. SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef MU_RESULTS_H
#define MU_RESULTS_H

#include <dolphin/mtx.h>

struct HSD_GObj;

/* The host's struct in plain types (shim/mu_results_host.c). */
typedef struct MuResultsReel {
    int play;                       /* the reel runs, its picture in x0..y1 (of 640 by 480) */
    float x0, y0, x1, y1, alpha;
    int by, who, ko;                /* ports, and the match's frame */
    float bright;
    /* The big window's tabs (MuHostApi::results, version 59). In: */
    int big, stay;
    unsigned int held;              /* PAD's bits, and MU_REEL_LEFT and on */
    float timeline, page;           /* how far their insides have come */
    const void* card;               /* the cards' frame */
    int card_width, card_height, card_format;
    /* out: */
    int tab;
    unsigned int flags;             /* MU_REEL_PLAYING and on */
    int hits, damage;               /* a combo that took no stock; 0 hits: a KO */
} MuResultsReel;
enum { MU_REEL_LEFT = 1 << 16, MU_REEL_RIGHT = 1 << 17, MU_REEL_DOWN = 1 << 18, MU_REEL_UP = 1 << 19,
       MU_REEL_C_LEFT = 1 << 20, MU_REEL_C_RIGHT = 1 << 21, MU_REEL_C_DOWN = 1 << 22, MU_REEL_C_UP = 1 << 23 };
enum { MU_REEL_PLAYING = 1, MU_REEL_CUT = 2, MU_REEL_USE = 4, MU_REEL_CLOSEST = 8, MU_REEL_BACK = 16, MU_REEL_PRACTISE = 32,
       MU_REEL_SIMPLE = 64 };
enum { MU_REEL_NONE = 0, MU_REEL_LOADING = 1, MU_REEL_READY = 2 };
int mu_results_host_open(void);
int mu_results_host_step(MuResultsReel* io);
void mu_results_host_close(void);

/* A player's statistics as Slippi counts them (MuHostApi::match_stats): 1 there, 0 not yet, -1 none. */
typedef struct MuResultsStats {
    int kills, openings, conversions;
    float damage;
    int neutral_wins, counter_hits, good_trades;
    int rolls, air_dodges, spot_dodges, wavedashes, wavelands, dash_dances, ledge_grabs;
    float inputs, digital;
    int l_cancels, l_cancels_missed;
} MuResultsStats;
int mu_results_host_stats(MuResultsStats out[4]);

/* gm/gmresult.c: where the others' portraits stand during the winner's pose, a column a port (before the screen is
 * entered below). */
void mu_results_columns(const Vec3 at[4]);
/* gm/gmresult.c: the screen entered and left. */
void mu_results_enter(void);
void mu_results_exit(void);
/* gm/gmresultplayer.c: the panels are about to be made (is there something to show? the layout is settled here), and
 * made; and each frame, before the screen reads its controllers. */
void mu_results_panels(void);
void mu_results_made(void);
void mu_results_frame(void);
/* The text canvas of the cards' KO times, which this file draws. 0, vanilla's, without highlights. */
int mu_results_canvas(void);
/* gm/gmresult.c fn_80174B4C: a player's list at its page and place: with the highlights it is Slippi's statistics, which
 * this file draws. 0: vanilla's. And how far it scrolls (`max`: vanilla's list). */
int mu_results_list(int slot);
int mu_results_scroll_max(int slot, int max);
/* gm/gmresult.c fn_80175038: the panel without what this file draws; 0: draw it as always. */
int mu_results_draw_panel(struct HSD_GObj* gobj, unsigned int trsp);

#endif
