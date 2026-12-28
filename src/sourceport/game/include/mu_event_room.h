/* A lobby's players in a Training CE event (shim/mu_lobby.c; docs/training-ce-multiplayer-2026-12-22.md, "Online").
 * SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef MU_EVENT_ROOM_H
#define MU_EVENT_ROOM_H

/* MU_EVENT_ROOM_* and MuEventRoom of the host's (mu_host.h), in plain ints. */
enum { MU_ER_OPEN = 0, MU_ER_LIST = 1, MU_ER_ROW = 2, MU_ER_ASK = 3, MU_ER_UNASK = 4, MU_ER_NEWS = 5, MU_ER_PLAY = 6,
       MU_ER_OVER = 7 };
typedef struct MuEventRoomInfo {
    int page, event, opener, port, row;
    unsigned int ports;
    signed char cpu_level[4];
    signed char cpu_character[4];
    unsigned char cpu_costume[4];
    int character, costume;
    int color;
    int state;
    char name[25];
    char place[67];
} MuEventRoomInfo;
int mu_event_room(int op, MuEventRoomInfo* io);   /* 0 with no such host */

/* The select, the stage select or the match on screen is a lobby room's event. */
int mu_lobby_event_here(void);
/* The select just left was one: 1, once (shim/mu_slippi_menu.c: B goes back to the lobby). */
int mu_lobby_event_left(void);
/* The port the room's event counts as its opener's, the same on every PC: its owner's, or the first player's. */
struct MuLobbyInfo;
int mu_lobby_event_opener(const struct MuLobbyInfo* room);

#endif
