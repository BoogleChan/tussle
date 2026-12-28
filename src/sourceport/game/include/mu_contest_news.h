/* How a lobby room's Stadium contest goes, for those of the room who wait and watch: mu_host.h's MuContestNews, for files
 * that include the game's headers (checked in shim/mu_lobby.c, which hands it to the host).
 * SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef MU_CONTEST_NEWS_H
#define MU_CONTEST_NEWS_H
enum { CN_SETUP, CN_FIGHTER, CN_VOTE, CN_DRAW, CN_TURN, CN_MATCH, CN_SCORES, CN_CHAMPION };   /* MU_CONTEST_NEWS_* */
typedef struct MuContestNewsInfo {
    int state, who;
    int round, rounds;
    int tries, vote;
    int points[4];
    signed char character[4];
    unsigned char costume[4];
    char event[32];
    char score[4][24];
} MuContestNewsInfo;
void mu_contest_news(const MuContestNewsInfo* news);   /* NULL: this PC has left it */
#endif
