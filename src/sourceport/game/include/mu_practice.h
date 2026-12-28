/* Solo practice from a YouGame lobby (shim/mu_practice.c). docs/solo-practice-2026-12-21.md.
 * SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef MU_PRACTICE_H
#define MU_PRACTICE_H

/* The host's struct in plain ints (shim/mu_practice_host.c). */
typedef struct MuPracticeInfo {
    int page, event;                  /* event -1: Training CE's event select */
    int character, costume;           /* -1: picked on the character select */
    int opponent, opponent_costume;   /* -1: picked there; -2: the event has none, or its own */
    int port;                         /* the controller, 0-3 */
    int scene;
    int under;                        /* POLL: MU_PRACTICE_UNDER and its other bits (mu_host.h); HINT: Y spectates */
    int stage;                        /* mu_practice_event: the match's stage; -1: the event's own way */
} MuPracticeInfo;
int mu_practice_host(int op, MuPracticeInfo* io);

/* The practice buttons were pressed on the lobby's screen, or on a room's select by a player waiting there: the game
 * mode to go to, with everything set for it (GM_EVENT, or GM_MENU for the event select); 0: not asked. */
int mu_practice_go(void);
/* From a menu straight into an event's match, both fighters and the stage known, without a lobby (shim/mu_lab_part.c: a part
 * of a replay). `recording`: the file on the disc the Lab loads, -1 none. The game mode to go to. */
int mu_practice_event(int page, int event, int character, int costume, int opponent, int opponent_costume, int stage,
                      int port, int recording);
int mu_practice_mode(void);   /* that mode, while practising */
int mu_practice_on(void);
/* gm/gm_1A3F.c, a game mode loaded: the state Event Match begins with. 0 the character select (as always); with both
 * fighters known already, 1 the match or 2 the stage select. */
int mu_practice_first_state(int mode);
/* gm/gm_1A3F.c, before a state's preload: with the character select passed over, what it leaves for the event. */
void mu_practice_prepare_scene(int mode, int state);
/* gm/gmscene.c, each engine frame: asks the host whether a call (the player's turn, an invitation) takes the player
 * back, and leaves the scene when it does. */
void mu_practice_frame(void);
/* The scene's exit: the host has called the player back (nothing else is to follow this scene). */
int mu_practice_called(void);
/* Out of the event, where it goes back to `mode`: the mode to go to instead (the lobby's page, the room's select; from an
 * event picked on the event select, that again). `mode` itself when not practising. */
int mu_practice_leave(int mode);
/* mn/mncharsel.c, once as a select opens: 1 when it opens from practice, not from the room's match. */
int mu_practice_returned(void);
/* Somebody was invited into the event on screen: it is the room's now, not practice (mn/mncharsel.c). */
void mu_practice_into_room(void);
/* B on Training CE's event select: 1, and the menu is left for the lobby; 0 when not practising. */
int mu_practice_leave_list(void);
/* B on the stage select the event began with: 1, and the event is left (there is no character select before it). */
int mu_practice_sss_back(void);
/* training_ce/src/events.c: how far its parts make room for the window at the top right (the room's match, a notice),
 * 0-256; 0 when not practising. */
int mu_practice_room(void);
/* mn/mncharsel.c, a room's select: the line its message box shows in turns with the rules' (their place in the line, how
 * to practise), written into out; 0 when there is none of that number (0, 1). */
int mu_practice_spectates(void);
int mu_practice_hint(int n, char* out, int size);
/* shim/mu_slippi_menu.c, the menu opens: 1 back to the lobby's page, 2 on Training CE's event select, 0 neither. */
int mu_practice_menu_enter(void);

#endif
