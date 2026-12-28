/* A part of a replay in Training CE's Lab (shim/mu_lab_part.c). docs/replay-timeline-2026-12-21.md, "The export".
 * SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef MU_LAB_PART_H
#define MU_LAB_PART_H

enum { MU_LAB_PART_MAX = 3600 };   /* the Lab's recordings: a minute (REC_LENGTH) */

/* The host's MuLabPart in plain ints (shim/mu_lab_part_host.c). */
typedef struct MuLabPartInfo {
    int start, end;                   /* the replay's frames: the player takes over at `start`, the inputs go on to `end` */
    int still;                        /* the opponent stands still in place of repeating the match */
    int stage;
    int character, costume;           /* the player's */
    int opponent, opponent_costume;
    int port;                         /* the controller, 0-3 */
    int entry;                        /* its file on the disc */
    int match_port[2];                /* the ports the player and the opponent had in the match, 0-3 */
} MuLabPartInfo;
int mu_lab_part_host(int op, int entry, MuLabPartInfo* io);   /* MU_LAB_PART_* */

/* One frame's controller, as the Lab's recordings keep it (rec_data.h RecInputs). */
typedef struct MuLabPartPad {
    unsigned short buttons;           /* PAD_BUTTON_* */
    signed char stick_x, stick_y, cstick_x, cstick_y;   /* of 80 */
    unsigned char trigger;            /* of 140 */
} MuLabPartPad;

/* gm/gmscene.c's loop, through mu_practice_frame: in the menus, the launcher's "Practice in Training CE" was pressed. */
void mu_lab_part_menu_frame(void);
/* The results screen (shim/mu_results.c): its timeline's Practice in Training CE was pressed. 1: the game goes there. */
int mu_lab_part_from_results(void);
/* Solo practice begins (mu_practice_go): a part cut out on the room's results is what it is about. Its fighters, stage and
 * controller into pr; the file the Lab loads, -1 when there is none. */
struct MuPracticeInfo;
int mu_lab_part_practice(struct MuPracticeInfo* pr);
/* Event Match is about to start with this file as its recording: 1 when it is a part of a replay (the match is the
 * replay's from here on), 0 when not (-1: it starts with no such file). */
int mu_lab_part_arm(int entry);
int mu_lab_part_here(void);         /* this event's match is one: TM-CE's own rules (its combo counter's, its respawns) are off */
/* The port a fighter (0 or 1) had in the match: where it starts and comes back goes by it. The slot in any other match. */
int mu_lab_part_match_port(int slot);
/* shim/mu_replay.c, the match's data is the replay's now: what the Lab needs is put back. `lab` is what it was. */
struct StartMeleeData;
void mu_lab_part_rules(struct StartMeleeData* data, const struct StartMeleeData* lab);
/* The replay's own gameplay codes (MU_RC_*) once the Lab has begun on its part; `none` in any other match. */
unsigned int mu_lab_part_codes(unsigned int none);
/* The fighters are made (and so run) in the order of the match's ports: the n-th's slot, or a slot's place in that
 * order. n itself in any other match. */
int mu_lab_part_order(int n);
/* The replay plays towards the part's start: not drawn, not heard, the Lab not begun. */
int mu_lab_part_running(void);
/* Top of an engine frame: at the part's start the replay stops and the Lab begins. */
void mu_lab_part_frame_begin(void);
/* training_ce/src/lab.c, Record_ApplyRecording: this file is the part that just played (0: it is something else). */
int mu_lab_part_is(const unsigned char* file, unsigned int size);
int mu_lab_part_still(void);
/* The part's inputs (player 0 or 1) and seeds: how many frames. */
int mu_lab_part_pads(int player, const MuLabPartPad** pads, const unsigned int** seeds);
/* Record_Update plays a player's input: when it is still the part's own (not recorded over), the fighter gets the match's
 * exact values this frame, not the controller's rounded ones. */
void mu_lab_part_play(int player, int index, const MuLabPartPad* now);
/* The random seed goes in where the replay player puts it, before the stage's own use of it (the Lab's comes after).
 * Between two frames the Lab says which of the part's seeds the next frame has (-1 none: it is not the part's any more);
 * mu_lab_part_seed is that frame's start, 1 when it has one; mu_lab_part_seeded, that it had. */
void mu_lab_part_next_seed(int index, unsigned int recorded);
int mu_lab_part_seed(unsigned int* seed);
int mu_lab_part_seeded(void);
/* The players' damage and icon drawn afresh (after a state was loaded). */
void mu_lab_part_hud(void);
/* shim/mu_replay.c, a fighter reads its input and no replay plays. */
struct Fighter;
void mu_lab_part_input(struct Fighter* fp);
/* The import screen's X. */
int mu_lab_part_delete(int entry);

#endif
