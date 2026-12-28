/* A Training CE event with players on other PCs (training_ce/shim/mu_event_online.c;
 * docs/training-ce-multiplayer-2026-12-22.md, "Online"). SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef MU_EVENT_ONLINE_H
#define MU_EVENT_ONLINE_H

/* One of the event's doors, in port order. */
typedef struct MuEventDoor {
    signed char kind;        /* 0 a player, 1 a CPU, -1 nobody */
    signed char character;   /* external id */
    unsigned char costume;
    unsigned char cpu_level;
} MuEventDoor;

typedef struct MuEventOnline {
    int page, event;
    int opener;              /* the port that opened it: the same on every PC */
    int stage;               /* the stage select's id; used only by an event that has one to choose */
    MuEventDoor door[4];
    MuEventDoor target;      /* the CPU of an event with a target, when no door has one (kind 1) */
} MuEventOnline;

struct CSSData;
struct MuLobbyInfo;
struct PlayerInitData;
/* training_ce/shim/mu_tmce_event.c: a room's connected match as its event, from the room's ports and the match's players
 * (in the netplay's order, as mu_online_lobby_ready leaves them). */
void mu_tmce_ev_room_setup(MuEventOnline* ev, const struct MuLobbyInfo* room, const struct PlayerInitData* players);
/* training_ce/shim/mu_tmce_event.c: the event's doors, as its select would have left them. */
void mu_tmce_ev_online_doors(struct CSSData* css, const MuEventOnline* ev);
/* mu_tmce.c, Training CE has just been loaded. */
void mu_ev_online_boot(void);
/* A contest's turn: the events' options as Training CE comes with them (1), and this PC's own back (0). */
void mu_ev_options_fresh(int start);

/* The match is connected and armed (mu_online_arm): the event it is. Answers the game mode to go to (GM_EVENT). */
int mu_ev_online_go(const MuEventOnline* setup);
/* The game is in such an event, from that call until it is left. */
int mu_ev_online(void);
/* gm/gm_1A3F.c through shim/mu_practice.c: Event Match begins with its match; what its select would have left. */
int mu_ev_online_first_state(void);
int mu_ev_online_prepare_scene(int state);
/* gm/gmscene.c gm_801A4B60, the scene is asked to end: 1, not yet (every PC has to have this frame for certain). */
int mu_ev_online_hold_exit(void);
/* The game mode the event was started from, to go back to. */
int mu_ev_online_back(void);
/* Each engine body, before the pads (shim/mu_training_ce.c). */
void mu_ev_online_frame(void);
/* gm/gmevent.c onExitVs: 1 when this was one (it says where to go next itself). */
int mu_ev_online_exit(int outcome);
/* An event of a lobby room begins, on this PC alone or with others: its players' names for the notices. */
struct MuLobbyInfo;
void mu_ev_online_room(const struct MuLobbyInfo* room);
/* gm/gmevent.c onExitVs, a room's event played on this PC alone: 1, and it goes back to the room's select. */
int mu_ev_online_room_back(void);
/* training_ce/src/menu.c: a player set an option, or chose one that does something (value NULL). The others are told
 * once, when the frame is certain. */
void mu_ev_online_changed(int port, const char* option, const char* value);
/* Tests only: MELEE_TEST_ONLINE_EVENT=page:event plays a direct match as that event (page:eventr: as a room's). */
int mu_ev_online_test(void* start_melee_data);

#endif
