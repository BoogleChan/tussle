/* The contest's match against Phillip (docs/stadium-mode-2026-12-22.md, "Fight Phillip"): which fighter the drawn preset
 * plays, and his AIs, one for each player's fighter, on this PC before anyone fights him. Everyone meets the same preset
 * with the same fighter; when his AI can't be had, everyone meets Melee's level 9 CPU instead.
 *
 * The presets, the lists and the downloads are the host's (mu_phillip_menu.h): nothing here waits for a disk or the
 * network, the page of whose turn it is asks every frame.
 *
 * With players on other PCs a turn's Phillip plays on the PC of the next player, who has nothing to do then, on that
 * player's port and pads: to every game he is a player like any other. Each PC gets the AIs of the turns it plays him
 * in, and what they agree on (A) goes round in the players' pads (mu_contest_net_say). SPDX-License-Identifier: GPL-2.0-or-later */
#include <string.h>
#include <dolphin/os.h>
#include <melee/ft/forward.h>
#include <melee/gm/forward.h>
#include "mu_native.h"
#include "mu_contest_net.h"
#include "mu_contest_screens.h"

enum { ASK_WAIT = 90 };   /* frames the host may take to begin what it was asked */
enum { LISTING, DRAWING, GETTING, SETTLED };

static struct {
    int round;             /* the contest's event this is about; 0 none */
    int phase, t;
    int listed;            /* 1 the server's list was asked for, 2 it is being fetched */
    int id;                /* the preset by the host's number */
    MuCtPreset preset;
    int kind, costume;     /* his fighter */
    int asked[MU_CONTEST_PLAYERS], asked_at[MU_CONTEST_PLAYERS];
    int percent, plays;
    int turns;             /* a bit a turn: whose AIs this PC gets */
} P;                       /* this PC's */
static MuCtState host_state;
/* The contest's, the same on every PC. */
static struct { int round, state, kind, costume, percent, here; } A;
enum { SAY_READY = 30, SAY_NONE = 31, SAY_PERCENT = 128 };   /* a kind + 1 is less */
/* Frames of the page. Before frame 76 of an online game no wrong guess at a pad can be taken back (mu_online.c). */
enum { SAY_FROM = 90, HEAR_FROM = 86 };

static int id_of(int n) { return n == 0 ? 1 : MU_CT_PRESET_ID + n; }

int mu_contest_preset(int n, MuCtPreset* out) { return mu_phillip_menu(MU_CT_PRESET, id_of(n), 0, out); }

/* How many presets there are to fight; 0: he can't play here. */
int mu_contest_presets_here(void)
{
    MuCtPreset p;
    int n = 0;
    if (!mu_phillip_menu(MU_CT_MATCH, -1, 0, NULL)) {   /* (a host from before it) */
        return 0;
    }
    mu_phillip_menu(MU_CT_STATE, 0, 0, &host_state);
    if (host_state.runs == 2 && !mu_contest_online()) {   /* (online another PC may) onnxruntime doesn't load */
        return 0;
    }
    while (n < 32 && mu_contest_preset(n, &p)) {
        n++;
    }
    return n;
}

static int match_of(int kind, int player) { return kind | (mu_ct_player[player].character + 1) << 8; }

/* He has an AI for this fighter against each of the players. */
static int has(int kind)
{
    int i;
    for (i = 0; i < mu_ct.turn_count; i++) {
        if ((P.turns >> i & 1) && !mu_phillip_menu(MU_CT_WANT, P.id, match_of(kind, mu_ct.turns[i]), NULL)) {
            return 0;
        }
    }
    return 1;
}

static void settle(int plays)
{
    P.phase = SETTLED;
    P.plays = plays;
    P.percent = 100;
    OSReport("contest: preset %s, character %d, %s\n", P.preset.name, P.kind, plays ? "ready" : "no AI: a level 9 CPU");
}

static void draw(void)
{
    int can[MU_CONTEST_STAGES + 1], n = 0, i;
    P.turns = ~0;
    if (P.preset.who >= 0) {
        P.kind = P.preset.who;
        P.costume = P.preset.costume;
        n = has(P.kind);
    } else {
        for (i = 0; i <= MU_CONTEST_STAGES; i++) {
            const int kind = i < MU_CONTEST_STAGES ? mu_contest_pool_character(i) : CKind_Seak;
            if (has(kind)) {
                can[n++] = kind;
            }
        }
        P.kind = n > 0 ? can[mu_ct.foe % (unsigned int) n] : CKind_Fox;
        P.costume = 0;
    }
    P.phase = GETTING;
    if (n == 0) {
        settle(0);
    }
}

/* Every player's AI: 1 once each is here, or the best of those that are. */
static void get(void)
{
    int i, k, sum = 0, done = 1, all = 0;
    for (i = 0; i < mu_ct.turn_count; i++) {
        const int match = match_of(P.kind, mu_ct.turns[i]);
        int want;
        MuCtAi a;
        if (!(P.turns >> i & 1)) {
            continue;
        }
        all++;
        want = mu_phillip_menu(MU_CT_WANT, P.id, match, NULL);
        if (want == 0 || !mu_phillip_menu(MU_CT_AI, want, 0, &a)) {
            done = 0;   /* the list is being made again */
            continue;
        }
        if (a.here) {
            sum += 100;
            continue;
        }
        if (P.asked[i] != want) {
            P.asked[i] = want;
            P.asked_at[i] = P.t;
            for (k = 0; k < i && P.asked[k] != want; k++) {
            }
            if (k == i) {
                mu_phillip_menu(MU_CT_DOWNLOAD, want, 1, NULL);
            }
        }
        if (a.download < 0 && P.t - P.asked_at[i] > ASK_WAIT) {
            if (!mu_phillip_menu(MU_CT_PICK, P.id, match, NULL)) {
                settle(0);
                return;
            }
            sum += 100;   /* another of his does */
            continue;
        }
        done = 0;
        sum += a.download > 0 ? a.percent : 0;
    }
    P.percent = all > 0 ? sum / all : 100;
    if (done) {
        settle(1);
    }
}

int mu_contest_phillip_state(void) { return A.state; }

/* Alone on this PC: what it has come to is the contest's. */
static int agree(void)
{
    A.round = P.round;
    A.state = P.phase == SETTLED ? P.plays ? CPH_READY : CPH_NONE : P.phase == GETTING ? CPH_GETTING : CPH_LISTING;
    A.kind = P.kind;
    A.costume = P.costume;
    A.percent = P.percent;
    return A.state;
}

static void begin(void)
{
    if (P.round != mu_ct.round) {
        memset(&P, 0, sizeof P);
        P.round = mu_ct.round;
        P.id = id_of(mu_ct.preset);
        P.kind = -1;
        if (!mu_contest_preset(mu_ct.preset, &P.preset)) {
            P.kind = CKind_Fox;
            settle(0);
        }
    }
}

/* His list of AIs, as far as it is known: P.phase is DRAWING then. */
static void listing(void)
{
    mu_phillip_menu(MU_CT_STATE, 0, 0, &host_state);
    if (host_state.ready) {
        if (host_state.date[0] == 0 && P.listed == 0) {   /* no list of the server's yet */
            P.listed = 1;
            P.t = 0;
            mu_phillip_menu(MU_CT_REFRESH, 0, 0, NULL);
        } else if (P.listed == 1 && host_state.refresh > 0) {
            P.listed = 2;
        } else if (P.listed == 0 || (host_state.refresh <= 0 && (P.listed == 2 || P.t > ASK_WAIT))) {
            P.phase = DRAWING;
        }
    }
}

int mu_contest_phillip_step(void)
{
    begin();
    if (P.phase != SETTLED) {
        P.t++;
        switch (P.phase) {
        case LISTING: listing(); break;
        case DRAWING: draw(); break;
        default: get(); break;
        }
    }
    return agree();
}

/* ---- with other PCs ---- */

int mu_contest_phillip_port(int turn)
{
    const int port = mu_ct_player[turn].port & 3;
    int i;
    for (i = 1; mu_contest_online() && i < MU_CONTEST_PLAYERS; i++) {
        if (mu_ct.present[(port + i) & 3]) {
            return (port + i) & 3;
        }
    }
    return (port + 1) & 3;
}

static int speaker(void)   /* whose PC draws his fighter */
{
    int i;
    for (i = 0; i < MU_CONTEST_PLAYERS - 1 && !mu_ct.present[i]; i++) {
    }
    return i;
}

/* This PC's part: what its players' pads say this frame. */
static void say(int t)
{
    int i, turns = 0, byte;
    begin();
    P.t++;
    for (i = mu_ct.at; i < mu_ct.turn_count; i++) {
        turns |= (mu_ct.present[mu_ct.turns[i]] && mu_contest_net_here(mu_contest_phillip_port(mu_ct.turns[i]))) << i;
    }
    if (P.phase == LISTING) {
        listing();
    } else if (A.kind < 0) {
        if (P.phase == DRAWING && mu_contest_net_here(speaker())) {
            draw();
        }
    } else if (P.phase == DRAWING || P.kind != A.kind || P.turns == ~0 || (turns & ~P.turns)) {   /* he is drawn, or there are more turns to see to */
        P.kind = A.kind;
        P.turns = turns;
        P.phase = GETTING;
        if (host_state.runs == 2 || !has(P.kind)) {
            settle(0);
        }
    } else if (P.phase == GETTING) {
        get();
    }
    for (i = 0; i < MU_CONTEST_PLAYERS; i++) {
        if (!mu_ct.present[i] || !mu_contest_net_here(i)) {
            continue;
        }
        byte = 0;
        if (A.kind < 0) {
            if (i == speaker() && P.phase >= GETTING) {
                byte = P.phase == SETTLED && !P.plays ? SAY_NONE : P.kind + 1;
            }
        } else if (P.kind == A.kind && P.phase >= GETTING) {
            byte = P.phase == GETTING ? SAY_PERCENT + P.percent : P.plays ? SAY_READY : SAY_NONE;
        }
        mu_contest_net_say(i, t < SAY_FROM ? 0 : byte);
    }
}

static void hear(void)
{
    int i, all = 0, low = 100;
    if (A.kind < 0) {
        const int b = mu_contest_net_said(speaker());
        if (b == SAY_NONE) {
            A.kind = CKind_Fox;
            A.state = CPH_NONE;
        } else if (b >= 1 && b <= CKind_Playable_Count) {
            MuCtPreset p;
            A.kind = b - 1;
            A.costume = mu_contest_preset(mu_ct.preset, &p) && p.who == A.kind ? p.costume : 0;
            A.state = CPH_GETTING;
        }
        return;
    }
    for (i = mu_ct.at; i < mu_ct.turn_count; i++) {
        if (mu_ct.present[mu_ct.turns[i]]) {
            all |= 1 << mu_contest_phillip_port(mu_ct.turns[i]);
        }
    }
    for (i = 0; i < MU_CONTEST_PLAYERS; i++) {
        if ((all & ~A.here) >> i & 1) {
            const int b = mu_contest_net_said(i);
            if (b == SAY_READY) {
                A.here |= 1 << i;
            } else if (b == SAY_NONE) {
                A.state = CPH_NONE;
                return;
            } else {
                low = b >= SAY_PERCENT && b - SAY_PERCENT < low ? b - SAY_PERCENT : b < SAY_PERCENT ? 0 : low;
            }
        }
    }
    A.percent = low;
    A.state = all & ~A.here ? CPH_GETTING : CPH_READY;
}

/* Each frame of the page of whose turn it is. */
int mu_contest_phillip_page(int t)
{
    if (!mu_contest_online()) {
        return mu_contest_phillip_step();
    }
    if (A.round != mu_ct.round) {
        memset(&A, 0, sizeof A);
        A.round = mu_ct.round;
        A.state = CPH_LISTING;
        A.kind = -1;
    }
    if (A.state == CPH_NONE) {
        return A.state;
    }
    if (t == 1) {   /* who gets whose may have changed: a player left */
        A.here = 0;
        A.state = A.kind < 0 ? CPH_LISTING : CPH_GETTING;
    }
    if (!mu_online_resim_active()) {
        say(t);
    }
    if (t >= HEAR_FROM && A.state != CPH_READY) {
        hear();
    }
    return A.state;
}

unsigned int mu_contest_phillip_sum(unsigned int sum)
{
    const int v[6] = { A.round, A.state, A.kind, A.costume, A.percent, A.here };
    int i;
    for (i = 0; i < 6; i++) {
        sum = (sum ^ (unsigned int) v[i]) * 0x01000193u;
    }
    return sum;
}

/* Another contest: its first round is a new one. */
void mu_contest_phillip_fresh(void) { P.round = A.round = 0; }

void mu_contest_phillip_skip(void)
{
    if (mu_contest_online()) {
        A.kind = A.kind >= 0 ? A.kind : CKind_Fox;
        A.state = CPH_NONE;
        return;
    }
    if (P.phase != SETTLED) {
        P.kind = P.kind >= 0 ? P.kind : CKind_Fox;
        settle(0);
    }
    agree();
}

int mu_contest_phillip_percent(void) { return A.percent; }
const char* mu_contest_phillip_name(void) { return P.preset.name; }
int mu_contest_phillip_pro(void) { return P.preset.kind == MU_CT_PRO; }
int mu_contest_phillip_kind(void) { return A.kind; }
/* Another costume when the player has his, on the same fighter. */
int mu_contest_phillip_costume(const MuContestPlayer* p)
{
    return p->character == A.kind && p->costume == A.costume ? A.costume == 0 : A.costume;
}

/* The match's CPU, on `port`, is his (between PCs: the player there, when this is the PC he plays on); -1: the match is over, and the player's own settings count again. */
void mu_contest_phillip_seat(int port)
{
    int pad = port >= 0 && mu_contest_online() ? mu_online_pad_source(port) : -1;   /* the controller he takes the place of */
    const int plays = port >= 0 && A.state == CPH_READY && (!mu_contest_online() || pad >= 0);
    mu_phillip_menu(MU_CT_MATCH, port, plays ? id_of(mu_ct.preset) : 0, mu_contest_online() ? &pad : NULL);
}

void mu_contest_phillip_nobody(void) { mu_phillip_menu(MU_CT_MATCH, 0, 0, NULL); }

MU_EXCLUSIONS(contest_phillip, MU_EXCLUDE(P), MU_EXCLUDE(host_state))
