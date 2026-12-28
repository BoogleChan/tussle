/* The contest of single-player modes with players on other PCs (shim/mu_contest_net.c).
 * SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef MU_CONTEST_NET_H
#define MU_CONTEST_NET_H
#include "mu_contest.h"

/* Every scene of the contest runs on the room match's connection: its scenes are online games of their own. */
int mu_contest_online(void);
int mu_contest_flat(void);        /* and the one on now is pages alone: no fighters, no camera of the match's */
int mu_contest_recorded(void);    /* the match on now is one to look at again, and Phillip's to see: the turn against him */
unsigned int mu_contest_checksum(void);        /* of what the contest has come to */
void mu_contest_gone(int port);                /* a player's PC left, as of this frame */
void mu_contest_broken(void);                  /* the connection is over, or the games differ */
int mu_contest_hold_exit(void);                /* gm_801A4B60: 1, not yet: the end isn't certain on every PC */
/* The buttons this PC is about to send for `port`, which the game reads in `frame`. */
void mu_contest_pad(int port, unsigned short* button, int frame);

/* The scene loop's ends (mu_contest.c, mu_contest_stage.c). */
void mu_contest_net_begin(int on, int host);   /* the contest starts: on that connection or not; whose menu it is */
void mu_contest_net_scene(int flat);           /* a scene of ours starts */
int mu_contest_net_next(void);                 /* and is over: 0, there is no next one with the others */
void mu_contest_net_over(void);                /* the contest is left */
void mu_contest_net_frame(void);
int mu_contest_net_lost(void);
int mu_contest_net_host(void);                 /* the port whose menu it is; -1 the first player's */
int mu_contest_net_here(int port);             /* that player plays on this PC */

/* A byte a frame from a player to everyone, in buttons the page has no use for: what everyone read from `port` now. */
int mu_contest_net_said(int port);
void mu_contest_net_say(int port, int byte);   /* from this PC, until it says something else; -1 nothing: their own buttons */
void mu_contest_net_settings(const MuContestSettings* mine);   /* the host's own, sent as the first scene begins */
int mu_contest_net_settled(MuContestSettings* out);            /* 1: they are here, once */
int mu_contest_net_known(void);                                /* they have been */

/* This PC's pads, for Phillip's AI: the controller whose place it takes on `port`; -1 it isn't played here. */
int mu_online_pad_source(int port);
int mu_online_frame_counter(void);
#endif
