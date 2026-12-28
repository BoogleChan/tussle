/* The contest of single-player modes, working name Stadium (slippi-crt-recomp; docs/stadium-mode-2026-12-22.md): its turns.
 *
 * A turn is the real mode, not a copy of it: Home-Run Contest, Break the Targets, the Multi-Man Melees and Event Match
 * (for Training CE's events) are game modes of their own, and much of their code asks which one is on. So a turn goes to
 * that mode, begins at its match, and its end comes here (mu_contest_exit) in place of the mode's own, which would save
 * records, unlock things and bring challengers.
 *
 * Five events are one match with everyone in it (mu_contest_together): VS mode's, as Phillip's is, and one turn of theirs
 * scores for all.
 *
 * In: the character select's own enter and exit run without the select between them, as shim/mu_practice.c does.
 * What the mode keeps on the memory card's data (picks, records, unlocks) is put back after each turn.
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdlib.h>
#include <string.h>
#include <dolphin/os.h>
#include <melee/ft/forward.h>
#include <melee/gm/forward.h>
#include <melee/gm/gm_1601.h>
#include <melee/gm/gm_1A36.h>
#include <melee/gm/gm_1A3F.h>
#include <melee/gm/gm_1B03.h>
#include <melee/gm/gmhomerun.h>
#include <melee/gm/gmmain_lib.h>
#include <melee/gm/gmregclear.h>
#include <melee/gm/gmscdata.h>
#include <melee/gm/gmscene.h>
#include <melee/gm/gmvs.h>
#include <melee/gm/gmvsmelee.h>
#include <melee/gm/types.h>
#include <melee/gr/forward.h>
#include <melee/gr/ground.h>
#include <melee/lb/lbaudio_ax.h>
#include <melee/lb/lbdvd.h>
#include <melee/lb/types.h>
#include <melee/mn/types.h>
#include <sysdolphin/baselib/random.h>

#include "mu_native.h"
#include "mu_tmce_event.h"
#include "mu_practice.h"
#include "mu_event_online.h"
#include "mu_contest.h"
#include "mu_contest_net.h"
#include "mu_contest_screens.h"
#include "mu_contest_news.h"

extern const char* mu_test_getenv(const char* name);
int mu_tmce_event_page(void);
void mu_tmce_set_event_page(int page);

enum { STATE_CSS = 0, STATE_MATCH = 1 };
enum { VS_MATCH = 2 };                         /* VS mode's (gm/gmvsmode.c) */
enum { VS_STOCKS = 4, WAR_STOCKS = 2, TAG_STOCKS = 3, GOALS = 5, VS_SECONDS = 8 * 60, WAR_SECONDS = 4 * 60 };   /* the matches: standard ones, no items */
enum { END_TIME = 0 };        /* gm_8016B33C: "Time!" */
enum { CLOCK_SECONDS = 60 };  /* for the events that have no end of their own */
enum { TARGETS_FRAMES = 2 * 60 * 60 };   /* Break the Targets ends then: it would wait for a player who left it forever */
enum { ST_BATTLEFIELD = 31, ST_FD = 32 };

typedef struct ContestEvent {
    unsigned char mode;
    signed char page, event;     /* Training CE's (training_ce/src/events.c) */
    signed char stage;           /* for those that ask for one; -1 */
    unsigned char clock;         /* no end of its own: ours */
    const char* name;
} ContestEvent;

static const ContestEvent events[MU_CE_EVENTS] = {
    [MU_CE_HOME_RUN] = { GM_HOME_RUN_CONTEST, -1, -1, -1, 0, "Home-Run Contest" },
    [MU_CE_TARGETS] = { GM_TARGET_TEST, -1, -1, -1, 0, "Break the Targets" },
    [MU_CE_10MAN] = { GM_10MAN_VS, -1, -1, -1, 0, "10-Man Melee" },
    [MU_CE_100MAN] = { GM_100MAN_VS, -1, -1, -1, 0, "100-Man Melee" },
    [MU_CE_3MIN] = { GM_3MIN_VS, -1, -1, -1, 0, "3-Minute Melee" },
    [MU_CE_15MIN] = { GM_15MIN_VS, -1, -1, -1, 0, "15-Minute Melee" },
    [MU_CE_ENDLESS] = { GM_ENDLESS_VS, -1, -1, -1, 0, "Endless Melee" },
    [MU_CE_CRUEL] = { GM_CRUEL_VS, -1, -1, -1, 0, "Cruel Melee" },
    [MU_CE_EGGS] = { GM_EVENT, 0, 0, ST_BATTLEFIELD, 0, "Eggs-ercise" },
    [MU_CE_SLALOM] = { GM_EVENT, 0, 1, -1, 0, "Slalom" },
    [MU_CE_SHINED_BLIND] = { GM_EVENT, 0, 2, -1, 0, "Shined Blind" },
    [MU_CE_REACTION] = { GM_EVENT, 0, 3, -1, 0, "Reaction Test" },
    [MU_CE_UNDER_FIRE] = { GM_EVENT, 0, 4, -1, 0, "Under Fire" },
    [MU_CE_LCANCEL] = { GM_EVENT, 1, 1, ST_FD, 1, "L-Cancel" },
    [MU_CE_LEDGEDASH] = { GM_EVENT, 1, 2, ST_FD, 1, "Ledgedash" },
    [MU_CE_WAVEDASH] = { GM_EVENT, 1, 3, ST_FD, 1, "Wavedash" },
    [MU_CE_COMBO] = { GM_EVENT, 1, 5, ST_FD, 1, "Combo Training" },
    [MU_CE_SDI] = { GM_EVENT, 1, 8, ST_FD, 1, "SDI Training" },
    [MU_CE_LEDGETECH] = { GM_EVENT, 1, 10, ST_FD, 1, "Ledgetech" },
    [MU_CE_TECH_COUNTER] = { GM_EVENT, 2, 0, ST_FD, 1, "Ledgetech Counter" },
    [MU_CE_LASER_LAND] = { GM_EVENT, 2, 3, ST_BATTLEFIELD, 1, "Laser Land" },
    [MU_CE_PHILLIP] = { GM_VS, -1, -1, -1, 0, "Fight Phillip" },
    [MU_CE_FREE_FOR_ALL] = { GM_VS, -1, -1, -1, 0, "Free for All" },
    [MU_CE_DOUBLES] = { GM_VS, -1, -1, -1, 0, "Doubles" },
    [MU_CE_WAR] = { GM_VS, -1, -1, -1, 0, "War Mode" },
    [MU_CE_TAG] = { GM_VS, -1, -1, -1, 0, "Tag" },
    [MU_CE_KNOCKBACK] = { GM_VS, -1, -1, -1, 0, "Random Knockback" },
    [MU_CE_TENNIS] = { GM_VS, -1, -1, -1, 0, "Tennis" },
    [MU_CE_VOLLEYBALL] = { GM_VS, -1, -1, -1, 0, "Volleyball" },
    [MU_CE_SMASHKETBALL] = { GM_VS, -1, -1, -1, 0, "Smashketball" },
    [MU_CE_SOCCER] = { GM_VS, -1, -1, -1, 0, "Soccer" },
};

/* The pool's places, of target stages and of fighters: the character select's order (the mockup's STAGES). */
static const unsigned char pool_character[MU_CONTEST_STAGES] = {
    CKind_DrMario, CKind_Mario,    CKind_Luigi, CKind_Koopa,   CKind_Peach, CKind_Yoshi,  CKind_Donkey,
    CKind_Captain, CKind_Ganon,    CKind_Falco, CKind_Fox,     CKind_Ness,  CKind_PopoNana, CKind_Kirby,
    CKind_Samus,   CKind_Zelda,    CKind_Link,  CKind_CLink,   CKind_Pichu, CKind_Pikachu, CKind_Purin,
    CKind_Mewtwo,  CKind_GameWatch, CKind_Mars, CKind_Emblem,
};

/* The stages of the matches: the stage select's places (mnStageSel_803F06D0). */
static const unsigned char arena_kind[MU_CONTEST_ARENAS] = {
    St_Kind_Castle,   St_Kind_RCruise,  St_Kind_Kongo,    St_Kind_Garden,   St_Kind_GreatBay, St_Kind_Shrine,
    St_Kind_Story,    St_Kind_Yoster,   St_Kind_Izumi,    St_Kind_Greens,   St_Kind_Corneria, St_Kind_Venom,
    St_Kind_Zebes,    St_Kind_Kraid,    St_Kind_Onett,    St_Kind_Fourside, St_Kind_MuteCity, St_Kind_BigBlue,
    St_Kind_PStadium, St_Kind_Pura,     St_Kind_Inishie1, St_Kind_Inishie2, St_Kind_Icemt,    St_Kind_Flatzone,
    St_Kind_Battle,   St_Kind_Last,     St_Kind_OldPupupu, St_Kind_OldYoshi, St_Kind_OldKongo,
};

#define c mu_ct
#define player mu_ct_player
MuContest mu_ct;
MuContestPlayer mu_ct_player[MU_CONTEST_PLAYERS];
MuContestSettings mu_ct_set;
int mu_ct_page, mu_ct_wheel_fighter = -1;
static MuContestPlayer as_came[MU_CONTEST_PLAYERS];
static int back_to;
static int plain;      /* no screens: a test */
static int on;
static int turn;       /* whose match is on (everyone's: the first of them); -1 none */
static int prepare;
static int port_was, tce_was_on;
static int his_port;   /* Phillip's, in his turn */
static int room;       /* a lobby room's match: over with its champion */
static int champion;   /* as a bit; 0 nobody */
static int came_back;  /* the room's select hasn't asked yet */
static int again;      /* the turn's match doesn't count: it is played once more */
static int leaving;    /* no next scene of the contest's */
static int telling;    /* those who wait and watch hear of it (tell_watchers) */
static MuContestSettings mine;   /* what this player has set as the host */
static int mine_have;

/* What a turn may change of the player's own, back after it. */
static struct gmm_x0 card_was;
static VsModeData home_run_was;
static int page_was;
static int kept;

/* The match's, and rolls back with it. */
static struct {
    int count;
    int over;
} match;

int mu_contest_on(void) { return on; }

void mu_contest_count(int value)
{
    if (on && turn >= 0) {
        match.count = value;
    }
}

int mu_contest_clock(void)
{
    return on && turn >= 0 && events[c.event].clock;
}

static void keep(void)
{
    card_was = *gmMainLib_804D3EE0;
    home_run_was = gmHomeRun_VsModeData;
    page_was = mu_tmce_event_page();
    kept = 1;
}

static void put_back(void)
{
    if (!kept) {
        return;
    }
    kept = 0;
    *gmMainLib_804D3EE0 = card_was;
    gmHomeRun_VsModeData = home_run_was;
    mu_tmce_set_event_page(page_was);
}

const char* mu_contest_event_name(int event) { return event >= 0 && event < MU_CE_EVENTS ? events[event].name : ""; }
int mu_contest_pool_character(int place) { return pool_character[place]; }
int mu_contest_arena_kind(int place) { return place >= 0 && place < MU_CONTEST_ARENAS ? arena_kind[place] : ST_BATTLEFIELD; }

/* The turn on is a match: Phillip's, or everyone's. */
static int versus(void) { return on && turn >= 0 && events[c.event].mode == GM_VS; }

/* Pokemon Stadium doesn't change in the contest's matches. The recording says so too (mu_stadium_frozen_match). */
int mu_contest_stadium_frozen(void) { return versus(); }

static void settle(void)
{
    int i;
    mu_contest_settle(&c);
    for (i = 0; i < MU_CONTEST_PLAYERS; i++) {
        if (c.present[i]) {
            OSReport("contest:   player %d: +%d, %d points\n", i + 1, c.gained[i], c.total[i]);
        }
    }
}

/* The mode of the turn that is up. */
static int play(void)
{
    const ContestEvent* e = &events[c.event];
    const MuContestPlayer* p;
    turn = mu_contest_turn(&c);
    p = &player[turn];
    if (mu_contest_together(c.event)) {
        OSReport("contest:   a match of %d\n", mu_contest_entrants(&c));
    } else {
        OSReport("contest:   player %d's turn (controller %d)\n", turn + 1, p->port + 1);
    }
    prepare = 1;
    again = 0;
    keep();
    if (c.event == MU_CE_PHILLIP) {
        if (plain) {   /* no page to wait on */
            mu_contest_phillip_step();
            mu_contest_phillip_skip();
        }
        his_port = mu_contest_phillip_port(turn);
        mu_contest_phillip_seat(his_port);
    } else if (e->mode == GM_VS) {
        mu_contest_phillip_nobody();
    }
    if (e->mode != GM_EVENT) {
        mu_training_ce_set(0);
        gm_801677E8(p->port);
        return e->mode;
    }
    /* The CPU of the events that have one, the same for everyone: Fox, as training mode's own first. */
    return mu_practice_event(e->page, e->event, p->character, p->costume, CKind_Fox, 0, e->stage, p->port, -1);
}

static void finish(void)
{
    if (!on) {
        return;
    }
    on = 0;
    turn = -1;
    mu_contest_phillip_seat(-1);
    gm_801677E8(port_was);
    mu_training_ce_set(tce_was_on);
}

/* Without screens: on to the next turn, its game mode; a vote is drawn. GM_MENU: the contest is over. */
static int go_on(void)
{
    while (c.event < 0 || mu_contest_turn(&c) < 0) {
        if (c.event >= 0) {
            settle();
        }
        if (!mu_contest_next(&c)) {
            int order[MU_CONTEST_PLAYERS];
            const int n = mu_contest_rank(&c, order);
            finish();
            OSReport("contest: over after %d events, player %d wins\n", c.round, n > 0 ? order[0] + 1 : 0);
            return GM_MENU;
        }
        if (c.event < 0) {
            static const int nobody[MU_CONTEST_PLAYERS] = { -1, -1, -1, -1 };
            mu_contest_voted(&c, nobody);
        }
        OSReport("contest: event %d of %d: %s\n", c.round, mu_contest_rounds(&c), events[c.event].name);
    }
    return play();
}

static int fast_only(void)
{
    int i, fast = 1;
    for (i = 0; i < MU_CONTEST_PLAYERS; i++) {
        fast &= player[i].kind != 1 || player[i].character == CKind_Fox || player[i].character == CKind_Falco;
    }
    return fast;
}

static int start(const MuContestSettings* set, unsigned int seed)
{
    int present[MU_CONTEST_PLAYERS], i;
    for (i = 0; i < MU_CONTEST_PLAYERS; i++) {
        present[i] = player[i].kind == 1;
    }
    /* One fighter for everyone: it can still be Fox, and which it is comes later (mu_contest_dressed). */
    if (mu_contest_start(&c, set, present, set->same != MU_CONTEST_OWN || fast_only(), seed) == 0 || mu_contest_here(&c) < 2) {
        return 0;
    }
    turn = -1;
    mu_contest_phillip_fresh();
    if (!on) {
        port_was = gm_801677F0();
        tce_was_on = mu_training_ce_on();
    }
    on = 1;
    OSReport("contest: %d players, %d events, %d tries each\n", mu_contest_here(&c), mu_contest_rounds(&c), c.set.tries);
    return 1;
}

/* The events whose court isn't among this PC's files. */
unsigned int mu_contest_no_courts(void)
{
    return (mu_volley_here() ? 0 : 1u << MU_CE_VOLLEYBALL) | (mu_hoops_here(1) ? 0 : 1u << MU_CE_SMASHKETBALL) |
           (mu_hoops_here(2) ? 0 : 1u << MU_CE_SOCCER);
}

int mu_contest_begin(const MuContestSettings* set, const MuContestPlayer* players, unsigned int seed)
{
    MuContestSettings s;
    if (on) {
        return -1;
    }
    memcpy(player, players, sizeof player);
    plain = 1;
    s = *set;
    s.preset_count = mu_contest_presets_here();
    s.no_court = mu_contest_no_courts();
    return start(&s, seed) ? go_on() : -1;
}

/* ---- with its screens: a game mode of its own, in the place of one the game never opens ---- */

enum { MODE = GM_HANYU_SSS, SCENE = GS_UNK10 };

static StartMeleeData stage_start;   /* the stage everyone moves about on */
static MatchExitInfo stage_exit;
static void pages_exit(GameModeState* state)
{
    (void) state;
    mu_contest_scene_over();
}

static GameModeState states[] = {
    { 0, lbDvdPreload_3, 0, NULL, pages_exit, { SCENE, NULL, NULL } },
    { 1, lbDvdPreload_3, 0, mu_contest_stage_enter, mu_contest_stage_exit, { GS_VS, &stage_start, &stage_exit } },
    { GM_GAMEMODESTATE_TERMINATE },
};

static void install(void)
{
    GameMode* m;
    GameScene* s;
    for (m = gm_GetAllGameModes(); m->kind != GM_COUNT; m++) {
        if (m->kind == MODE) {
            m->preloaded = true;
            m->states = states;
        }
    }
    for (s = gm_GetAllGameScenes(); s->kind != GS_COUNT; s++) {
        if (s->kind == SCENE) {
            s->on_frame = mu_contest_scene_frame;
            s->on_enter = mu_contest_scene_enter;
            s->on_exit = mu_contest_scene_exit;
        }
    }
}

/* For the lobby's players who wait and watch (lobby_spectate.h Contest): where the contest is. Four times a second: between
 * PCs the game may be a frame or two ahead of what it knows for certain. */
static void tell_watchers(int over)
{
    static int wait;
    MuContestNewsInfo n;
    int i;
    if (!telling || (!over && ++wait % 15 != 0)) {
        return;
    }
    if (over) {
        telling = 0;
        mu_contest_news(NULL);
        return;
    }
    memset(&n, 0, sizeof n);
    n.who = -1;
    if (on && turn >= 0) {
        n.state = CN_TURN;
        n.who = turn;
    } else {
        switch (mu_ct_page) {
        case CP_FIGHTER:
        case CP_COSTUME: n.state = CN_FIGHTER; break;
        case CP_VOTE: n.state = CN_VOTE; break;
        case CP_WHEEL: n.state = CN_DRAW; break;
        case CP_TURN:
            n.state = CN_TURN;
            n.who = mu_contest_turn(&c);
            break;
        case CP_RESULT: n.state = CN_SCORES; break;
        case CP_CHAMPION: n.state = CN_CHAMPION; break;
        default: n.state = CN_SETUP; break;
        }
    }
    if (n.state == CN_TURN && mu_contest_together(c.event)) {
        n.state = CN_MATCH;
        n.who = -1;
    }
    if (n.state == CN_CHAMPION) {
        for (i = 0; i < MU_CONTEST_PLAYERS; i++) {
            n.who = champion == 1 << i ? i : n.who;
        }
    }
    n.tries = n.state == CN_SETUP ? mu_ct_set.tries : c.set.tries;
    n.vote = (n.state == CN_SETUP ? mu_ct_set.pick : c.set.pick) == MU_CONTEST_VOTE;
    if (n.state != CN_SETUP) {
        n.round = c.round;
        n.rounds = mu_contest_rounds(&c);
    }
    if (n.state >= CN_TURN && n.state <= CN_SCORES) {
        strncpy(n.event, mu_contest_event_name(c.event), sizeof n.event - 1);
    }
    for (i = 0; i < MU_CONTEST_PLAYERS; i++) {
        n.character[i] = -1;
        if (player[i].kind != 1) {
            continue;
        }
        n.character[i] = (signed char) player[i].character;
        n.costume[i] = (unsigned char) player[i].costume;
        if (n.state != CN_SETUP) {
            n.points[i] = c.total[i];
        }
        if (n.event[0] != 0) {
            strncpy(n.score[i], mu_contest_score_text(c.event, &c.best[i]), sizeof n.score[i] - 1);
        }
    }
    mu_contest_news(&n);
}

static int open_menu(const MuContestPlayer* players, int back, int online, int host)
{
    install();
    if (on) {
        finish();
    }
    memcpy(player, players, sizeof player);
    memcpy(as_came, players, sizeof as_came);
    if (!mine_have) {
        mine_have = 1;
        mine = mu_contest_defaults();
    }
    /* Online every PC starts from the settings the contest comes with, and gets the host's as its menu opens. */
    mu_ct_set = online ? mu_contest_defaults() : mine;
    mu_ct_set.preset_count = mu_contest_presets_here();
    mu_ct_set.no_court = mu_contest_no_courts();
    memset(&c, 0, sizeof c);
    c.event = -1;
    plain = leaving = champion = 0;
    turn = -1;
    back_to = back;
    mu_contest_net_begin(online, host);
    if (online) {
        mu_contest_net_settings(&mine);
    }
    mu_ct_page = CP_SETUP;
    mu_ct_wheel_fighter = -1;
    return MODE;
}

int mu_contest_open_menu(const MuContestPlayer* players, int back)
{
    room = 0;
    return open_menu(players, back, 0, -1);
}

/* ---- a lobby room's ---- */

/* The match's setup has the players by netplay index (mu_online_lobby_ready): the room port's is the map's. */
static int net_index(const MuLobbyInfo* r, int port)
{
    int k;
    for (k = 0; r->net == 2 && r->net_map && k < 4; k++) {
        if (r->net_port[k] == port) {
            return k;
        }
    }
    return port;
}

int mu_contest_room_go(const void* vs)
{
    const PlayerInitData* from = ((const VsModeData*) vs)->start.players;
    MuContestPlayer p[MU_CONTEST_PLAYERS];
    MuLobbyInfo r;
    int i, n = 0;
    if (!mu_lobby_info(&r) || r.phase != 2 || r.rule_special != 15) {
        return 0;
    }
    memset(p, 0, sizeof p);
    for (i = 0; i < MU_CONTEST_PLAYERS && i < r.ports; i++) {
        const PlayerInitData* q = &from[net_index(&r, i)];
        const int drawn = q->ckind < 0 || q->ckind >= CKind_Playable_Count;   /* (Random, still) */
        if (r.port[i].kind != 1) {
            continue;
        }
        n++;
        p[i].kind = 1;
        p[i].port = i;
        p[i].character = drawn ? r.port[i].character : q->ckind;
        p[i].costume = drawn ? r.port[i].costume : q->color;
        strncpy(p[i].name, r.port[i].name, sizeof p[i].name - 1);
        OSReport("contest: port %d: character %d, costume %d\n", i + 1, p[i].character, p[i].costume);
    }
    if (n < 2) {
        return 0;
    }
    room = came_back = 1;
    i = r.owner_port >= 0 && r.owner_port < MU_CONTEST_PLAYERS && p[r.owner_port].kind == 1 ? r.owner_port : -1;
    for (n = 0; i < 0 && n < MU_CONTEST_PLAYERS; n++) {   /* the owner sits out: the first player */
        i = p[n].kind == 1 ? n : -1;
    }
    gm_ChangeGameModeAfterCurrentScene(open_menu(p, GM_VS, r.net == 2, i));
    telling = 1;
    return 1;
}

int mu_contest_room_back(int* winner)
{
    if (!came_back) {
        return 0;
    }
    came_back = 0;
    *winner = champion;
    OSReport("contest: back in the room, champion 0x%x\n", champion);
    return 1;
}

int mu_contest_in_room(void) { return room; }

int mu_contest_ready(void)
{
    mu_ct_set.preset_count = mu_contest_presets_here();
    mu_ct_set.no_court = mu_contest_no_courts();
    return start(&mu_ct_set, (unsigned int) HSD_Randi(0x7FFFFFFF));
}

void mu_contest_as_came(void)
{
    memcpy(player, as_came, sizeof player);
}

void mu_contest_dressed(void)
{
    c.only_fast = fast_only();
}

/* Over, with the points as they are. */
int mu_contest_end(void)
{
    int order[MU_CONTEST_PLAYERS];
    champion = mu_contest_rank(&c, order) > 0 ? 1 << order[0] : 0;
    finish();
    return CP_CHAMPION;
}

int mu_contest_event_done(void)
{
    settle();
    return CP_RESULT;
}

int mu_contest_go_next(void)
{
    if (!mu_contest_next(&c)) {
        return mu_contest_end();
    }
    if (c.event < 0) {
        return CP_VOTE;
    }
    /* The wheel only when it was the wheel's to draw: a vote's last event, or a deciding one, is there at once. */
    return c.set.pick == MU_CONTEST_RANDOM ? CP_WHEEL : CP_TURN;
}

void mu_contest_play(void)
{
    gm_ChangeGameModeAfterCurrentScene(play());
    gm_801A4B60();
}

void mu_contest_leave(void)
{
    finish();
    tell_watchers(1);
    leaving = 1;
    gm_ChangeGameModeAfterCurrentScene(back_to);
    gm_801A4B60();
}

/* A scene of ours is over: on with the others, or out. */
int mu_contest_scene_over(void)
{
    if (!leaving && mu_contest_net_next()) {
        return 0;
    }
    if (mu_contest_net_here(mu_contest_net_host()) && mu_contest_net_known()) {
        mine = mu_ct_set;
    }
    finish();
    tell_watchers(1);
    mu_contest_net_over();
    gm_ChangeGameModeAfterCurrentScene(back_to);
    return 1;
}

/* A player's PC left. In their own turn: it is over, and not scored. */
void mu_contest_gone(int port)
{
    if (port < 0 || port >= MU_CONTEST_PLAYERS || player[port].kind != 1) {
        return;
    }
    player[port].kind = as_came[port].kind = 0;
    OSReport("contest: player %d left\n", port + 1);
    if (on) {
        const int playing = turn >= 0 && mu_contest_together(c.event) && c.best[port].have == 0;
        const int sided = mu_contest_sided(&c);   /* (three aren't, by the Doubles setting) */
        mu_contest_left(&c, port);
        if (playing && sided) {
            again = 1;   /* the sides aren't even any more: new ones play it, everyone for themselves, or nobody */
        } else if (playing) {
            fn_8016EF98(port);   /* out of the match, which goes on, as in a room's own */
        }
        if (turn >= 0 && turn != port && c.event == MU_CE_PHILLIP && port == his_port && mu_contest_phillip_state() == CPH_READY) {
            again = 1;   /* it was their PC that Phillip played on */
        }
        if (((turn == port && !playing) || again) && !match.over) {
            match.over = 1;
            gm_8016B33C(END_TIME);
            gm_8016B328();
        }
    }
    if (turn < 0) {
        mu_contest_page_gone();
    }
}

int mu_contest_recorded(void) { return versus(); }

unsigned int mu_contest_checksum(void)
{
    const int more[4] = { turn, match.count, match.over, leaving };
    unsigned int sum = 0x811C9DC5u;
    unsigned int i;
#define ADD(what)                                                          \
    for (i = 0; i < sizeof(what) / sizeof(int); i++) {                     \
        sum = (sum ^ (unsigned int) ((const int*) &(what))[i]) * 0x01000193u; \
    }
    ADD(c)
    ADD(mu_ct_set)
    ADD(more)
#undef ADD
    for (i = 0; i < MU_CONTEST_PLAYERS; i++) {
        sum = (sum ^ (unsigned int) (player[i].kind | player[i].character << 1 | player[i].costume << 9)) * 0x01000193u;
    }
    return mu_contest_phillip_sum(mu_contest_page_sum(sum));
}

/* A turn is over: the next game mode. */
static int after_turn(void)
{
    turn = -1;
    if (plain) {
        return go_on();
    }
    if (mu_contest_turn(&c) >= 0) {
        mu_ct_page = CP_TURN;
    } else {
        settle();
        mu_ct_page = CP_RESULT;
    }
    return MODE;
}

static int is_turn(int mode)
{
    return on && turn >= 0 && mode == events[c.event].mode;
}

static int first_state(int mode)
{
    return mode == GM_VS ? VS_MATCH : STATE_MATCH;
}

int mu_contest_first_state(int mode)
{
    if (mode == MODE) {   /* online, the host's menu is on the stage the others move about on */
        return mu_contest_online() && mu_ct_page == CP_SETUP;
    }
    return is_turn(mode) && mode != GM_EVENT ? first_state(mode) : 0;   /* (Event Match's is mu_practice_event's) */
}

static GameModeState* css_of(int mode)
{
    GameMode* m;
    for (m = gm_GetAllGameModes(); m->kind != GM_COUNT; m++) {
        if (m->kind == mode) {
            return &m->states[STATE_CSS];
        }
    }
    return NULL;
}

/* VS mode's setup, as its select would leave it: the player on their controller, and a CPU on the next port, which
 * Phillip plays (mu_contest_phillip_seat). With other PCs he has another player's port, and his pads come from there: a
 * player to every game. It is the save data's: put back after the turn. */
static void versus_players(const MuContestPlayer* p)
{
    PlayerInitData* q = gmVsMelee_GetVsData()->start.players;
    const int port = p->port & 3, his = his_port;
    gm_SetupAllPlayerDefaults(q);
    gm_SetupHumanPlayer(&q[port], p->character, p->costume, VS_STOCKS, port);
    if (mu_contest_online() && mu_contest_phillip_state() == CPH_READY) {
        gm_SetupHumanPlayer(&q[his], mu_contest_phillip_kind(), mu_contest_phillip_costume(p), VS_STOCKS, his);
    } else {
        gm_SetupCpuPlayer(&q[his], mu_contest_phillip_kind(), mu_contest_phillip_costume(p), VS_STOCKS, his);
        q[his].cpu_level = 9;
        q[his].cpu_kind = 4;   /* VS mode's */
    }
    gmVsMelee_GetVsData()->start.rules.is_teams = 0;
}

/* Everyone's match: each on their own port, two sides as red and blue. */
static void group_players(void)
{
    PlayerInitData* q = gmVsMelee_GetVsData()->start.players;
    const int sides = mu_contest_sided(&c) && mu_contest_entrants(&c) > 2;
    int i;
    gm_SetupAllPlayerDefaults(q);
    for (i = 0; i < MU_CONTEST_PLAYERS; i++) {
        const MuContestPlayer* p = &player[i];
        if (!mu_contest_enters(&c, i)) {
            continue;
        }
        gm_SetupHumanPlayer(&q[i], p->character, p->costume, VS_STOCKS, p->port & 3);
        if (sides) {
            q[i].team = (u8) c.side[i];
            q[i].color = mu_slippi_team_costume(c.side[i] + 1, p->character);
        }
    }
    gmVsMelee_GetVsData()->start.rules.is_teams = (u8) sides;
}

static void match_players(void)
{
    if (mu_contest_together(c.event)) {
        group_players();
    } else {
        versus_players(&player[turn]);
    }
}

static int match_stage(void)
{
    return mu_contest_court(c.event) ? St_Kind_OldPupupu : mu_contest_arena_kind(c.arena);
}

/* The rules of a match, whatever this player's own are. */
static void versus_rules(StartMeleeData* start)
{
    StartMeleeRules* r = &start->rules;
    const int stocks = c.event == MU_CE_WAR ? WAR_STOCKS : c.event == MU_CE_TAG ? TAG_STOCKS : VS_STOCKS;
    int i;
    r->match_kind = 1;
    r->is_stock = 1;
    r->timer_enabled = 1;
    r->timer_counts_up = 0;
    r->time_limit = c.event == MU_CE_WAR ? WAR_SECONDS : VS_SECONDS;
    r->item_freq = -1;
    r->is_teams = gmVsMelee_GetVsData()->start.rules.is_teams;
    r->friendly_fire = 1;
    r->x3_0 = 0;    /* no score display */
    r->x30 = 1.0f;  /* damage ratio */
    r->stkind = (u16) match_stage();
    for (i = 0; i < 6; i++) {
        start->players[i].stocks = (s8) stocks;
        start->players[i].attack_ratio = start->players[i].defense_ratio = 1.0f;
    }
    switch (c.event) {   /* the room's game modes, by the word they travel in (shim/mu_lobby_match.c) */
    case MU_CE_WAR: mu_war_rules(r, 1); break;
    case MU_CE_TAG: mu_tag_rules(r); break;
    case MU_CE_KNOCKBACK: mu_knockback_rules(r); break;
    case MU_CE_TENNIS:
        r->match_kind = 0;
        r->is_stock = 0;
        r->x2_5 = 0;   /* no "SCORE +1 / -1" over a KO */
        mu_tennis_rules(r);
        break;
    case MU_CE_VOLLEYBALL: mu_volley_rules_one(r); break;
    case MU_CE_SMASHKETBALL: mu_hoops_rules(r, 1, GOALS); break;
    case MU_CE_SOCCER: mu_hoops_rules(r, 2, GOALS); break;
    default: mu_war_rules(r, 0); break;
    }
}

/* 1: seen to. Event Match's own part is mu_practice_prepare_scene's. */
int mu_contest_prepare_scene(int mode, int state)
{
    const MuContestPlayer* p;
    GameModeState* css_state;
    CSSData* css;
    struct GameCache* cache;
    u64 sounds;
    if (!is_turn(mode) || state != first_state(mode) || !prepare) {
        return 0;
    }
    prepare = 0;
    mu_contest_net_scene(0);
    match.count = match.over = 0;
    p = &player[turn];
    if (mode == GM_EVENT) {
        /* The event starts as Training CE comes, whatever this player has set in it, and without a best to beat. */
        mu_ev_options_fresh(1);
        gmMainLib_8015CF70(events[c.event].event, 0);
        return 0;
    }
    /* The fighter where the select finds the last one picked, then its enter and exit with nothing changed between. */
    switch (mode) {
    case GM_HOME_RUN_CONTEST:
        gmHomeRun_VsModeData.start.players[0].ckind = p->character;
        gmHomeRun_VsModeData.start.players[0].color = p->costume;
        gmHomeRun_VsModeData.start.players[0].nametag = 0x78;
        break;
    case GM_TARGET_TEST:
        gmMainLib_804D3EE0->vs.unk_530.unk_584.unk_584 = p->character;
        gmMainLib_804D3EE0->vs.unk_530.unk_584.unk_585 = p->costume;
        gmMainLib_804D3EE0->vs.unk_530.unk_584.unk_586 = 0x78;
        break;
    case GM_VS: match_players(); break;
    default: {
        PlayerInitData* q = gmMainLib_804D3EE0->modes.table[GmVsMode_Multiman].start.players;
        q->ckind = p->character;
        q->color = p->costume;
        q->nametag = 0x78;
        break;
    }
    }
    css_state = css_of(mode);
    css = css_state->info.enter_data;
    lbDvd_80018CF4(css_state->preload);
    css_state->on_enter(css_state);
    css->pending_scene_change = 0;
    css_state->on_exit(css_state);
    if (mode == GM_VS) {   /* (the enter closes the doors of controllers that aren't there) */
        match_players();
    }
    gm_SetNextGameModeStateId((u8) -1);
    sounds = lbAudioAx_80026E84(p->character);
    cache = &lbDvd_GetPreloadCacheScene()->game_cache;
    cache->entries[0].char_id = p->character;
    cache->entries[0].color = p->costume;
    if (mode == GM_VS) {
        const PlayerInitData* q = gmVsMelee_GetVsData()->start.players;
        int i, n = 0;
        for (i = 0; i < MU_CONTEST_PLAYERS; i++) {
            if (q[i].slot_type == Gm_PKind_Human || q[i].slot_type == Gm_PKind_Cpu) {
                cache->entries[n].char_id = q[i].ckind;
                cache->entries[n++].color = q[i].color;
                sounds |= lbAudioAx_80026E84(q[i].ckind);
            }
        }
        cache->stkind = match_stage();
    }
    if (mode == GM_TARGET_TEST) {
        cache->stkind = mu_contest_target_stage(0);
    }
    lbDvd_80018254();
    lbAudioAx_80026F2C(0x14);   /* the fighter's sounds, as the select's exit loads them */
    lbAudioAx_8002702C(4, sounds);
    if (mode == GM_VS) {   /* and the stage's, as the stage select's exit does */
        lbAudioAx_80026F2C(0x18);
        lbAudioAx_8002702C(8, lbAudioAx_80026EBC(match_stage()));
    }
    lbAudioAx_80027168();
    lbDvd_80018C2C(199);
    lbDvd_80017700(4);
    lbAudioAx_80024F6C();
    return 1;
}

int mu_contest_target_stage(int own)
{
    return on && turn >= 0 && c.event == MU_CE_TARGETS && c.stage >= 0 ? gm_801647F8(pool_character[c.stage]) : own;
}

void mu_contest_entered(int mode, GameModeState* state)
{
    StartMeleeRules* r;
    if (!is_turn(mode) || state->id != first_state(mode)) {
        return;
    }
    if (mode == GM_VS) {
        versus_rules(state->info.enter_data);
    }
    r = &((StartMeleeData*) state->info.enter_data)->rules;
    r->disable_pausing = 1;
    r->x3_2 = 0;   /* Z to start over */
    r->x3_4 = 0;   /* L+R+A+Start */
    if (events[c.event].clock) {
        r->timer_enabled = 1;
        r->timer_counts_up = 0;
        r->timer_shows_hours = 0;
        r->time_limit = CLOCK_SECONDS;
        r->x2_6 = 1;   /* the display, for the clock */
    }
}

void mu_contest_frame(void)
{
    mu_contest_net_frame();
    tell_watchers(0);
    if (!on || turn < 0 || !is_turn(gm_GetCurrentGameMode()) || match.over) {
        return;
    }
    if (events[c.event].clock ? gm_8016AEEC() == 0 && gm_8016AEFC() == 59
                              : c.event == MU_CE_TARGETS && gm_GetFrameCount() >= TARGETS_FRAMES) {
        match.over = 1;
        gm_8016B33C(END_TIME);
        gm_8016B328();
    }
}

/* What each made of everyone's match. */
static void group_scores(const MatchEnd* m, MuContestScore* made)
{
    const int sides = mu_contest_sided(&c) && mu_contest_entrants(&c) > 2;
    int i, k;
    for (i = 0; i < MU_CONTEST_PLAYERS; i++) {
        int stocks = 0, percent = 0, out_at = 0;
        memset(&made[i], 0, sizeof made[i]);
        if (!mu_contest_enters(&c, i)) {
            continue;
        }
        made[i].have = 1;
        if (c.event == MU_CE_VOLLEYBALL) {
            made[i].value = mu_volley_points(i, &made[i].finished);
        } else if (mu_contest_court(c.event)) {
            made[i].value = mu_hoops_goals(i, &made[i].finished);
        } else if (c.event == MU_CE_TENNIS) {
            made[i].value = mu_tennis_made(m->player_standings[i].score, &made[i].finished);
        } else {
            for (k = 0; k < MU_CONTEST_PLAYERS; k++) {   /* a side's together */
                const struct MatchPlayerData* s = &m->player_standings[k];
                if (k != i && (!sides || !mu_contest_enters(&c, k) || c.side[k] != c.side[i])) {
                    continue;
                }
                if (s->stocks > 0) {
                    stocks += s->stocks;
                    percent += s->percent;
                } else if ((int) s->x28 > out_at) {
                    out_at = (int) s->x28;
                }
            }
            made[i].value = mu_contest_group_score(stocks, percent, out_at, &made[i].finished);
        }
        OSReport("contest:   player %d: %d%s\n", i + 1, made[i].value, made[i].finished ? ", in it at the end" : "");
    }
}

int mu_contest_exit(int mode, GameModeState* state)
{
    MatchExitInfo* info;
    int value, finished = 0, best;
    if (!is_turn(mode) || state->id != first_state(mode)) {
        return 0;
    }
    info = gm_GetGameModeStateExitData(state);
    if (mu_contest_together(c.event)) {
        MuContestScore made[MU_CONTEST_PLAYERS];
        mu_contest_phillip_seat(-1);
        put_back();
        if (!again && mu_contest_turn(&c) >= 0) {
            group_scores(&info->match_end, made);
            mu_contest_played(&c, made);
        }
        gm_ChangeGameModeAfterCurrentScene(after_turn());
        mu_contest_scene_over();
        return 1;
    }
    switch (c.event) {
    case MU_CE_HOME_RUN:
        value = gm_80180AE4();   /* centimetres, in steps of ten */
        break;
    case MU_CE_TARGETS: {
        s32 left, all;
        Ground_801C1DE4(&left, &all);
        finished = left == 0;
        value = finished ? (int) info->match_end.frame_count : all - left;
        break;
    }
    case MU_CE_10MAN:
    case MU_CE_100MAN:
        finished = gm_80181A14() != 0;
        value = finished ? gm_80181A34() : (int) gm_80181A24();
        break;
    case MU_CE_3MIN:
    case MU_CE_15MIN:
    case MU_CE_ENDLESS:
    case MU_CE_CRUEL:
        value = (int) gm_80181A24();
        break;
    case MU_CE_PHILLIP: {
        const int port = player[turn].port & 3, his = his_port;
        const MatchEnd* m = &info->match_end;
        value = mu_contest_match_score(m->player_standings[port].stocks, m->player_standings[port].percent,
                                       m->player_standings[his].stocks, m->player_standings[his].percent, VS_STOCKS,
                                       &finished);
        OSReport("contest:   stocks %d to %d, damage %d to %d\n", m->player_standings[port].stocks,
                 m->player_standings[his].stocks, m->player_standings[port].percent, m->player_standings[his].percent);
        mu_contest_phillip_seat(-1);
        break;
    }
    default:
        value = match.count;
        break;
    }
    if (mode == GM_EVENT) {
        mu_ev_options_fresh(0);
    }
    put_back();
    if (!c.present[turn] || again) {   /* they left, or Phillip did */
        gm_ChangeGameModeAfterCurrentScene(after_turn());
        mu_contest_scene_over();
        return 1;
    }
    best = mu_contest_scored(&c, value, finished);
    OSReport("contest:   player %d: %d%s%s (outcome %d, %d frames)\n", turn + 1, value,
             !finished ? "" : c.event == MU_CE_PHILLIP ? ", won" : " frames, finished", best ? "" : ", not their best", info->match_end.outcome,
             (int) info->match_end.frame_count);
    gm_ChangeGameModeAfterCurrentScene(after_turn());
    mu_contest_scene_over();
    return 1;
}

/* ---- tests ----
 * MELEE_TEST_CONTEST="players:events:seed[:tries]", from the main menu, 2 s after it opens: players by their characters
 * ("2,9" Fox and Marth), events a hex mask of MU_CE_*. Every player has the first controller.
 * With an m before it ("m2,9:0"): the screens, on the host's menu (w: the stage of those who wait), each player with their own controller. */
void mu_contest_test(void)
{
    static int menu, asked;
    const char* v;
    char* end;
    MuContestSettings s;
    MuContestPlayer p[MU_CONTEST_PLAYERS];
    unsigned int seed;
    int n = 0, mode, menus;
    if (asked || gm_GetCurrentGameMode() != GM_MENU || ++menu < 120) {
        return;
    }
    asked = 1;
    v = mu_test_getenv("MELEE_TEST_CONTEST");
    if (v == NULL) {
        return;
    }
    menus = *v == 'm' || *v == 'w';
    v += menus;
    memset(p, 0, sizeof p);
    s = mu_contest_defaults();
    s.pick = MU_CONTEST_RANDOM;
    s.length = 0;
    for (end = (char*) v; n < MU_CONTEST_PLAYERS; n++) {
        p[n].kind = 1;
        p[n].port = menus ? n : 0;
        p[n].character = (int) strtol(end, &end, 10);
        if (*end != ',') {
            break;
        }
        end++;
    }
    if (*end++ != ':') {
        return;
    }
    s.events = (unsigned int) strtol(end, &end, 16);
    seed = *end == ':' ? (unsigned int) strtol(end + 1, &end, 10) : 1;
    if (*end == ':') {
        s.tries = (int) strtol(end + 1, &end, 10);
    }
    if (menus) {
        mode = mu_contest_open_menu(p, GM_MENU);
        if (v[-1] == 'w') {   /* the stage of those who wait */
            mu_ct_page = CP_WAIT;
        }
        mu_ct_set.events = s.events != 0 ? s.events : mu_ct_set.events;
    } else {
        mode = mu_contest_begin(&s, p, seed);
    }
    if (mode >= 0) {
        ((MenuExitData*) gm_GetCurrentSceneExitData())->pending_mode = mode;   /* the menu's exit reads it there */
        gm_801A4B60();
    } else {
        OSReport("contest: can't begin\n");
    }
}

/* With other PCs, from a direct match the menus made (shim/mu_slippi_menu.c): MELEE_TEST_CONTEST="n", or "n:<hex events>". */
int mu_contest_test_online(void* start_melee_data)
{
    const PlayerInitData* from = ((const StartMeleeData*) start_melee_data)->players;
    const char* v = mu_test_getenv("MELEE_TEST_CONTEST");
    MuContestPlayer p[MU_CONTEST_PLAYERS];
    int i, mode;
    if (v == NULL || *v != 'n') {
        return 0;
    }
    memset(p, 0, sizeof p);
    for (i = 0; i < MU_CONTEST_PLAYERS; i++) {
        if (from[i].slot_type == Gm_PKind_Human) {
            p[i].kind = 1;
            p[i].port = i;
            p[i].character = from[i].ckind;
            p[i].costume = from[i].color;
        }
    }
    room = 1;
    if (!mine_have) {
        mine_have = 1;
        mine = mu_contest_defaults();
    }
    if (v[1] == ':') {
        char* end;
        mine.events = (unsigned int) strtoul(v + 2, &end, 16);
        mine.length = 0;
        if (*end == ':') {   /* and Phillip's presets */
            mine.presets = (unsigned int) strtoul(end + 1, NULL, 16);
        }
    }
    mode = open_menu(p, GM_MENU, 1, 0);
    return mode;
}
