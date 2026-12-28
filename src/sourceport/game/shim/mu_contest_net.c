/* The contest of single-player modes with players on other PCs (slippi-crt-recomp; docs/stadium-mode-2026-12-22.md,
 * "Online"): what keeps every PC at the same place of the same contest.
 *
 * Each scene of it - pages, the stage everyone moves about on, a turn's own mode - is an online game of Slippi's netplay
 * (shim/mu_online.c) on the room match's connection, as a set's games follow one another: every PC runs the same scene
 * from the same pads, a player's turn is watched by the others because their games play it too, and the contest's own
 * state is the game's, so a rollback takes it back like a fighter's place. So
 *  - a scene ends on a frame nobody's late pad can change any more: a held end, HOLD_FRAMES later on every PC;
 *  - what only one PC knows (the host's own settings, whether Phillip's AI is here) reaches the others through that
 *    player's pad, in buttons the page doesn't use: a byte a frame, read by all of them on the same frame.
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include <string.h>
#include <dolphin/os.h>
#include <melee/gm/forward.h>
#include <melee/gm/gmscene.h>
#include <melee/gm/gmvs.h>
#include <melee/gm/types.h>
#include <sysdolphin/baselib/controller.h>
#include "mu_native.h"
#include "mu_contest_net.h"
#include "mu_contest_screens.h"

int mu_online_lobby_again(const MatchEnd* tie);

enum { HOLD_FRAMES = 10 };    /* past the deepest rollback (7) */
enum { FIRST_FRAME = 90 };    /* the settings': past the frames an online game reads no pads in (START_SYNC_FRAME) */
enum { MARK = 0xA5, WORDS = 5, BYTES = 6 + 4 * WORDS, SENT = BYTES + 2 };

/* The same between a scene's first frame and its last. */
static int on, flat, menu_host = -1;
static int sending;                       /* the host's settings go out with this scene */
static unsigned char blob[SENT];
/* This PC's own, and out of the snapshots. */
static int lost, let_go;
static signed char source_of[4] = { -1, -1, -1, -1 };   /* the controller of a port played here (mu_online_pad_source) */
static int say[4] = { -1, -1, -1, -1 };

/* The match's, and rolled back with it. */
static int leaving;                       /* bodies since the scene was asked to end, 0 not */
static struct { int at, done, bad; unsigned char byte[SENT]; } got;

int mu_contest_online(void) { return on; }
int mu_contest_flat(void) { return on && flat; }
int mu_contest_net_lost(void) { return on && lost; }
int mu_contest_net_host(void) { return menu_host; }

void mu_contest_net_begin(int online, int host)
{
    on = online;
    menu_host = host;
    sending = lost = leaving = 0;
    memset(&got, 0, sizeof got);
    memset(say, 0xFF, sizeof say);
    memset(source_of, 0xFF, sizeof source_of);
}

int mu_contest_net_here(int port)
{
    return !on || (port >= 0 && port < 4 && source_of[port] >= 0);
}

void mu_contest_broken(void)
{
    lost = 1;
}

/* ---- a byte in a pad's buttons ---- */

static const unsigned short bits[8] = { HSD_PAD_DPADLEFT, HSD_PAD_DPADRIGHT, HSD_PAD_DPADDOWN, HSD_PAD_DPADUP,
                                        HSD_PAD_Z, HSD_PAD_R, HSD_PAD_L, HSD_PAD_Y };

static unsigned short with(unsigned short button, int byte)
{
    int i;
    for (i = 0; i < 8; i++) {
        button = (unsigned short) (byte >> i & 1 ? button | bits[i] : button & ~bits[i]);
    }
    return button;
}

int mu_contest_net_said(int port)
{
    const u32 b = HSD_PadCopyStatus[port & 3].button;
    int i, byte = 0;
    for (i = 0; i < 8; i++) {
        byte |= (b & bits[i]) != 0 ? 1 << i : 0;
    }
    return byte;
}

void mu_contest_net_say(int port, int byte)
{
    say[port & 3] = byte;
}

void mu_contest_pad(int port, unsigned short* button, int frame)
{
    if (sending && port == menu_host && frame < FIRST_FRAME + SENT) {
        *button = frame < FIRST_FRAME ? 0 : with(0, blob[frame - FIRST_FRAME]);
    } else if (say[port & 3] >= 0) {
        *button = with(*button, say[port & 3]);
    }
}

/* ---- the host's settings ---- */

/* (Every PC has them ready: only the host's pads go out from its own.) */
void mu_contest_net_settings(const MuContestSettings* s)
{
    const unsigned int word[WORDS] = { s->events, s->stages, s->fighters, s->presets, s->arenas };
    int i, sum = 0;
    blob[0] = MARK;
    blob[1] = (unsigned char) s->pick;
    blob[2] = (unsigned char) s->length;
    blob[3] = (unsigned char) s->tries;
    blob[4] = (unsigned char) s->order;
    blob[5] = (unsigned char) s->same;
    blob[6] = (unsigned char) s->doubles;
    for (i = 0; i < 4 * WORDS; i++) {
        blob[7 + i] = (unsigned char) (word[i / 4] >> 8 * (i % 4));
    }
    for (i = 1; i <= BYTES; i++) {
        sum += blob[i];
    }
    blob[SENT - 1] = (unsigned char) sum;
    sending = 1;
}

int mu_contest_net_known(void) { return !on || got.done; }

int mu_contest_net_settled(MuContestSettings* out)
{
    const unsigned char* b = got.byte;
    unsigned int word[WORDS] = { 0 };
    int i, sum = 0;
    if (got.done || !on) {
        return 0;
    }
    if (got.at == 0 && mu_contest_net_said(menu_host) != MARK) {
        if (mu_online_frame_counter() > FIRST_FRAME + 4 * SENT) {   /* the host is gone: as it comes */
            got.done = 1;
        }
        return got.done;
    }
    got.byte[got.at++] = (unsigned char) mu_contest_net_said(menu_host);
    if (got.at < SENT) {
        return 0;
    }
    got.done = 1;
    for (i = 1; i <= BYTES; i++) {
        sum += b[i];
    }
    if ((unsigned char) sum != b[SENT - 1] || b[1] > 1 || b[3] < 1 || b[3] > MU_CONTEST_TRIES || b[4] > 1 || b[5] > 2 || b[6] > 1) {
        got.bad = 1;   /* (or a guess at the host's pads: a rollback takes it back) */
        return 1;
    }
    for (i = 0; i < 4 * WORDS; i++) {
        word[i / 4] |= (unsigned int) b[7 + i] << 8 * (i % 4);
    }
    out->pick = b[1];
    out->length = b[2];
    out->tries = b[3];
    out->order = b[4];
    out->same = b[5];
    out->doubles = b[6];
    out->events = word[0];
    out->stages = word[1];
    out->fighters = word[2];
    out->presets = word[3];
    out->arenas = word[4];
    return 1;
}

/* ---- the scenes ---- */

void mu_contest_net_scene(int is_flat)
{
    flat = is_flat;
    leaving = 0;
    if (on && is_flat) {
        static StartMeleeData none;   /* no match: the netplay reads no more of it than its rules' teams */
        memset(&none, 0, sizeof none);
        mu_online_start_melee(&none);
        if (!mu_online_active()) {
            lost = 1;
        }
    }
}

int mu_contest_net_next(void)
{
    if (!on) {
        return 1;
    }
    if (got.bad) {
        got.bad = 0;
        OSReport("contest online: the host's settings did not come through\n");
    }
    memset(say, 0xFF, sizeof say);
    sending = 0;
    mu_online_match_exit();   /* (a match's scene has done it) */
    if (!lost && !mu_online_disconnected() && mu_online_lobby_again(NULL) == 1) {
        return 1;
    }
    OSReport("contest online: the connection is over\n");
    lost = 1;
    return 0;
}

void mu_contest_net_over(void)
{
    if (on) {
        mu_online_match_exit();
        mu_contest_net_begin(0, -1);
    }
}

int mu_contest_hold_exit(void)
{
    if (!mu_contest_online() || !mu_online_active() || let_go || lost || mu_online_disconnected()) {
        return 0;
    }
    if (leaving == 0) {
        leaving = 1;
        if (!flat) {
            VsSceneController* match = gmVs_GetSceneController();
            match->state.unk_0 = 4;   /* none of the match's phases: it only waits (gm_Scene_Vs_OnFrame) */
            if (match->state.match_result == OUTCOME_NONE) {
                match->state.match_result = OUTCOME_NO_CONTEST;
                match->state.pauser = -1;
            }
        }
    }
    return 1;
}

void mu_contest_net_frame(void)
{
    int i;
    for (i = 0; i < 4 && on && mu_online_active(); i++) {
        source_of[i] = (signed char) mu_online_pad_source(i);
    }
    if (!mu_contest_online() || leaving == 0 || ++leaving <= HOLD_FRAMES) {
        return;
    }
    let_go = 1;
    gm_801A4B60();
    let_go = 0;
}

MU_EXCLUSIONS(contest_net, MU_EXCLUDE(lost), MU_EXCLUDE(let_go), MU_EXCLUDE(say), MU_EXCLUDE(source_of))
