/* A part of a replay in Training CE's Lab (slippi-crt-recomp; docs/replay-timeline-2026-12-21.md, "The export"): the
 * launcher's replay timeline cuts a part out, and the Lab opens at its first frame with the player in control and the
 * opponent repeating the match.
 *
 * How it gets there: the Lab's match starts as the replay's own match (its rules, fighters, seed) and the replay player
 * (shim/mu_replay.c) plays it from its first frame, undrawn and unheard, about 5000 frames a second. Nothing is guessed:
 * items, grabs, stale moves and the stage are where the match had them. At the part's first frame the replay player
 * stops, the Lab begins (TM-CE's EventLoad, held back until then), saves its state there, and gets both players' inputs
 * and the random seeds in its first recording slot (training_ce/src/lab.c, Record_ApplyRecording).
 *
 * The file is the host's (source_host.cpp, "parts of replays"): a small recording in the disc's TMREC folder, which the
 * Lab's import screen lists under ISO. The replay itself stays with the host.
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include <string.h>
#include <dolphin/os.h>
#include <sysdolphin/baselib/controller.h>
#include <melee/ft/types.h>
#include <melee/gm/forward.h>
#include <melee/gm/gm_1601.h>
#include <melee/gm/gm_1A36.h>
#include <melee/gm/gm_1A3F.h>
#include <melee/gm/gmscene.h>
#include <melee/gm/gmvs.h>
#include <melee/gm/types.h>
#include <melee/if/ifstatus.h>
#include <melee/if/types.h>
#include <melee/lb/lbaudio_ax.h>
#include <melee/mn/types.h>

#include "mu_native.h"
#include "mu_lab_part.h"
#include "mu_practice.h"

enum { OP_GO = 0, OP_LOAD = 1, OP_PLAYED = 2, OP_DELETE = 3 };   /* MU_LAB_PART_* */

int mu_replay_abi_fetch(int frame);
int mu_replay_abi_frame_seed(unsigned int* seed);
int mu_replay_abi_character(int port, int follower, float* f, unsigned int* buttons, unsigned int* action,
                            unsigned int* seed, unsigned char* raw);
void mu_replay_abi_refresh(void);
unsigned int mu_replay_abi_codes(void);
int mu_replay_abi_last_result(void);

static MuLabPartInfo part;
static int armed;          /* the next match is the replay's */
static int here;           /* this event's match is one */
static int running;        /* the replay plays towards the part's start */
static StartMeleeRules lab_rules;
static MuLabPartPad pads[2][MU_LAB_PART_MAX];
static unsigned int seeds[MU_LAB_PART_MAX];
static struct {
    float f[5];               /* left stick, C stick, trigger */
    unsigned int buttons;
    signed char raw[4];
} exact[2][MU_LAB_PART_MAX];
static int play[2] = { -1, -1 };   /* this frame's, for mu_lab_part_input */
static int frames;         /* of them */
static int next_seed = -1; /* the next frame's, of seeds */
static int seeded;         /* this frame's went in */
static unsigned int codes; /* the replay's gameplay codes */

/* ---- in ---- */

void mu_lab_part_menu_frame(void)
{
    int mode = gm_GetCurrentGameMode();
    if (mode != GM_MENU || gm_GetCurrentSceneIndex() != 0 || mu_practice_on() || mu_online_active() ||
        !mu_lab_part_host(OP_GO, 0, &part)) {
        return;
    }
    OSReport("lab part: from the menu to the Lab, frame %d to %d\n", part.start, part.end);
    ((MenuExitData*) gm_GetCurrentSceneExitData())->pending_mode =
        mu_practice_event(1, 0, part.character, part.costume, part.opponent, part.opponent_costume, part.stage,
                          part.port, part.entry);
    gm_801A4B60();
}

int mu_lab_part_from_results(void)
{
    int to;
    if (mu_practice_on() || mu_online_active() || (to = mu_lab_part_host(OP_GO, 0, &part)) == 0) {
        return 0;
    }
    if (to == 2) {   /* a lobby room's match: its select first, which goes on to it (mu_practice_go) */
        OSReport("lab part: from a room's results to its select\n");
        gm_801A4B60();
        return 1;
    }
    OSReport("lab part: from the results to the Lab, frame %d to %d\n", part.start, part.end);
    gm_ChangeGameModeAfterCurrentScene(mu_practice_event(1, 0, part.character, part.costume, part.opponent,
                                                         part.opponent_costume, part.stage, part.port, part.entry));
    gm_801A4B60();
    return 1;
}

int mu_lab_part_practice(MuPracticeInfo* pr)
{
    if (!mu_lab_part_host(OP_GO, 0, &part)) {
        return -1;
    }
    OSReport("lab part: from the room to the Lab, frame %d to %d\n", part.start, part.end);
    pr->page = 1;
    pr->event = 0;
    pr->character = part.character;
    pr->costume = part.costume;
    pr->opponent = part.opponent;
    pr->opponent_costume = part.opponent_costume;
    pr->stage = part.stage;
    pr->port = part.port;
    return part.entry;
}

int mu_lab_part_arm(int entry)
{
    armed = running = here = 0;
    frames = 0;
    play[0] = play[1] = next_seed = -1;
    seeded = 0;
    if (entry < 0 || !mu_lab_part_host(OP_LOAD, entry, &part)) {
        return 0;
    }
    armed = here = 1;
    mu_replay_abi_refresh();   /* the host has a replay to play from here on */
    return 1;
}

void mu_lab_part_rules(StartMeleeData* data, const StartMeleeData* lab)
{
    if (!armed) {
        return;
    }
    armed = 0;
    running = 1;
    lab_rules = lab->rules;
    /* What the player sees of the match is the Lab's: no clock, its HUD. */
    data->rules.timer_enabled = lab->rules.timer_enabled;
    data->rules.timer_counts_up = lab->rules.timer_counts_up;
    data->rules.x0_3 = lab->rules.x0_3;
}

/* The mode too: `here` stays until the next event, and no other match may be touched. */
int mu_lab_part_here(void) { return here && gm_GetCurrentGameMode() == GM_EVENT; }
int mu_lab_part_running(void) { return running; }
unsigned int mu_lab_part_codes(unsigned int none) { return mu_lab_part_here() && !running ? codes : none; }
int mu_lab_part_order(int n)
{
    return (unsigned) n <= 1 && mu_lab_part_here() && part.match_port[0] > part.match_port[1] ? 1 - n : n;
}
int mu_lab_part_match_port(int slot) { return (unsigned) slot <= 1 && mu_lab_part_here() ? part.match_port[slot] : slot; }

/* ---- the part's start ---- */

static signed char stick(float v)
{
    float s = v * 80.0f;
    return (signed char) (s < 0.0f ? s - 0.5f : s + 0.5f);
}

/* Both players' inputs from the part's first frame to its last, as the Lab's recorder would have kept them. */
static void read_pads(void)
{
    int frame, player;
    frames = 0;
    for (frame = part.start; frame <= part.end && frames < MU_LAB_PART_MAX; frame++) {
        if (mu_replay_abi_fetch(frame) != 1 /* REPLAY_CONTINUE */) {
            break;
        }
        seeds[frames] = 0;
        mu_replay_abi_frame_seed(&seeds[frames]);
        for (player = 0; player < 2; player++) {
            float f[9];
            unsigned int buttons = 0, action, seed;
            unsigned char raw[4];
            MuLabPartPad* p = &pads[player][frames];
            memset(f, 0, sizeof f);
            mu_replay_abi_character(player, 0, f, &buttons, &action, &seed, raw);
            p->buttons = (unsigned short) buttons;
            p->stick_x = stick(f[0]);
            p->stick_y = stick(f[1]);
            p->cstick_x = stick(f[2]);
            p->cstick_y = stick(f[3]);
            p->trigger = (unsigned char) (f[4] * 140.0f + 0.5f);
            memcpy(exact[player][frames].f, f, sizeof exact[player][frames].f);
            exact[player][frames].buttons = buttons;
            memcpy(exact[player][frames].raw, raw, 4);
        }
        frames++;
    }
}

void mu_lab_part_frame_begin(void)
{
    VsSceneController* match;
    if (!running) {
        return;
    }
    if (mu_replay_abi_last_result() == 1 && mu_replay_frame_index() < part.start - 1) {
        return;
    }
    if (mu_replay_abi_last_result() != 1 && mu_replay_abi_last_result() != 2) {
        return;   /* before the first frame */
    }
    running = 0;
    codes = mu_replay_abi_codes();
    read_pads();
    next_seed = frames > 0 ? 0 : -1;
    mu_lab_part_host(OP_PLAYED, 0, NULL);
    mu_replay_abi_refresh();
    match = gmVs_GetSceneController();
    /* What decides hits and who is whose ally stays the match's (Nana picks her target by it). */
    lab_rules.is_teams = match->start.is_teams;
    lab_rules.friendly_fire = match->start.friendly_fire;
    lab_rules.x30 = match->start.x30;   /* damage ratio */
    match->start = lab_rules;
    OSReport("lab part: the replay is at frame %d: the Lab begins, %d frames of inputs\n", mu_replay_frame_index(), frames);
    if (lab_rules.on_match_start != NULL) {
        lab_rules.on_match_start();   /* TM-CE's EventLoad */
    }
    match->state.timer_seconds = 0;   /* the clock is the part's */
    match->state.unk_2C = 0;
    mu_lab_part_hud();
}

/* The damage and the stock icon drawn afresh, the Lab's way (one icon, as in a timed match): when the Lab begins, and
 * after its state is loaded, as the waiting for the first input would stop a number in the middle of its shake. */
void mu_lab_part_hud(void)
{
    if (mu_lab_part_here() && !running) {
        int i, k;
        for (i = 0; i < 2; i++) {
            ifStatus_802F6E1C(i);
            for (k = 0; k < 30 && ifStatus_GetHUDInfo()->players[i].HUD_parent_entity != NULL; k++) {
                ifStatus_802F4EDC(ifStatus_GetHUDInfo()->players[i].HUD_parent_entity);   /* its number fades in */
            }
        }
    }
}

/* ---- the Lab's side ---- */

int mu_lab_part_is(const unsigned char* file, unsigned int size)
{
    return size >= 0x48 && memcmp(file + 0x40, "SLPPART1", 8) == 0;
}

int mu_lab_part_still(void) { return part.still; }

int mu_lab_part_pads(int player, const MuLabPartPad** p, const unsigned int** s)
{
    *p = pads[player];
    *s = seeds;
    return frames;
}

void mu_lab_part_play(int player, int index, const MuLabPartPad* now)
{
    const MuLabPartPad* was;
    if ((unsigned) player > 1 || index < 0 || index >= frames || !mu_lab_part_here()) {
        return;
    }
    was = &pads[player][index];
    if (((was->buttons ^ now->buttons) & (HSD_PAD_DPADUP | HSD_PAD_A | HSD_PAD_B | HSD_PAD_X | HSD_PAD_Y | HSD_PAD_L |
                                          HSD_PAD_R | HSD_PAD_Z)) == 0 &&
        was->stick_x == now->stick_x && was->stick_y == now->stick_y && was->cstick_x == now->cstick_x &&
        was->cstick_y == now->cstick_y && was->trigger == now->trigger) {
        play[player] = index;
    }
}

void mu_lab_part_next_seed(int index, unsigned int recorded)
{
    next_seed = index >= 0 && index < frames && mu_lab_part_here() && recorded == seeds[index] ? index : -1;
}

int mu_lab_part_seed(unsigned int* seed)
{
    seeded = next_seed >= 0 && mu_lab_part_here();
    if (seeded) {
        *seed = seeds[next_seed];
    }
    next_seed = -1;
    return seeded;
}

int mu_lab_part_seeded(void) { return seeded; }

/* As the replay player gives a fighter its frame (mu_replay_input), the raw stick UCF reads included. */
void mu_lab_part_input(Fighter* fp)
{
    int player = fp->player_idx, index, queue;
    PADStatus* pad;
    if ((unsigned) player > 1 || fp->is_sub_fighter || play[player] < 0) {
        return;
    }
    index = play[player];
    play[player] = -1;
    if (!mu_lab_part_here() || running) {
        return;
    }
    fp->input.lstick[0].x = exact[player][index].f[0];
    fp->input.lstick[0].y = exact[player][index].f[1];
    fp->input.cstick[0].x = exact[player][index].f[2];
    fp->input.cstick[0].y = exact[player][index].f[3];
    fp->input.triggers[0] = exact[player][index].f[4];
    fp->input.held_buttons[0] = exact[player][index].buttons;
    queue = HSD_PadLibData.qread - 1;
    pad = &HSD_PadLibData.queue[queue < 0 ? queue + 5 : queue].stat[fp->pad_port];
    pad->stickX = exact[player][index].raw[0];
    pad->stickY = exact[player][index].raw[1];
    pad->substickX = exact[player][index].raw[2];
    pad->substickY = exact[player][index].raw[3];
}

int mu_lab_part_delete(int entry)
{
    return mu_lab_part_host(OP_DELETE, entry, NULL);
}

/* Left out of the snapshots: only the start of a match changes them. */
MU_EXCLUSIONS(lab_part,
              MU_EXCLUDE(part),
              MU_EXCLUDE(armed),
              MU_EXCLUDE(here),
              MU_EXCLUDE(running),
              MU_EXCLUDE(lab_rules),
              MU_EXCLUDE(pads),
              MU_EXCLUDE(seeds),
              MU_EXCLUDE(exact),
              MU_EXCLUDE(play),
              MU_EXCLUDE(frames),
              MU_EXCLUDE(codes),
              MU_EXCLUDE(next_seed),
              MU_EXCLUDE(seeded))
