/* A Training CE event with players on other PCs (slippi-crt-recomp; docs/training-ce-multiplayer-2026-12-22.md, "Online").
 *
 * The event runs in Event Match as it does offline, with Slippi's netplay (shim/mu_online.c) under its match: the pads
 * of all PCs reach the event's code on the players' ports, and a rollback's snapshot holds the whole game, TM-CE's own
 * data included. So its menu, pause, savestates and recordings are the same everywhere as long as every PC
 *  - starts the event from the same players, the same settings and the same port as its opener: TM-CE keeps its options
 *    in its modules' data for as long as the program runs, and some on the memory card. An online event starts from the
 *    options TM-CE comes with, and this PC's own are put back when it ends;
 *  - counts online frames by the counter that never stops (mu_online.c global_frame): the Lab's frame advance holds the
 *    other one;
 *  - leaves the match on a frame whose inputs are certain: a menu's Exit ends an offline event at once, and a rollback
 *    can't bring an ended scene back.
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include <string.h>
#include <stdlib.h>
#include <dolphin/os.h>
#include <melee/ft/forward.h>
#include <melee/gm/forward.h>
#include <melee/gm/gm_1601.h>
#include <melee/gm/gm_1A36.h>
#include <melee/gm/gm_1A3F.h>
#include <melee/gm/gmevent.h>
#include <melee/gm/gmmain_lib.h>
#include <melee/gm/gmscene.h>
#include <melee/gm/gmvs.h>
#include <melee/gm/types.h>
#include <melee/lb/lbaudio_ax.h>
#include <melee/lb/lbdvd.h>
#include <melee/lb/types.h>
#include <melee/mn/types.h>
#include <sysdolphin/baselib/controller.h>

#include "mu_native.h"
#include "mu_tmce_event.h"
#include "mu_event_online.h"
#include "mu_contest_net.h"

int snprintf(char* dst, __SIZE_TYPE__ size, const char* format, ...);

enum { STATE_MATCH = 1 };
enum { HOLD_FRAMES = 10 };   /* past the deepest rollback (7) */

int mu_tmce_event_page(void);
void mu_tmce_set_event_page(int page);
void mu_tmce_card_online(int on);          /* native/tmce_runtime.c */
unsigned char tmce_eventMenu_GetIsSelectStage(int page, int event);
extern GameModeState gm_Mode_Event_States[];
extern void* mu_tmce_ref_stc_css_hmnport;
extern void* mu_tmce_ref_stc_css_cpuport;
extern int mu_tmce_onload_fileno;
extern s8 mu_tmce_onload_slot;
extern const char* mu_test_getenv(const char* name);
int mu_online_lobby_again(const MatchEnd* tie);

/* ---- the event modules' options, as TM-CE comes with them ----
 * native/region.c brackets each module's data with these names. */
#define MODULES(X) X(lab) X(lcancel) X(ledgedash) X(wavedash) X(eggs) X(techchase)
#define DECL(m)                                                                                     \
    extern char tmce_region_##m##_data_lo[], tmce_region_##m##_data_hi[];                           \
    extern char tmce_region_##m##_bss_lo[], tmce_region_##m##_bss_hi[];
MODULES(DECL)
#undef DECL
typedef struct Span { char *lo, *hi; } Span;
#define SPANS(m) { tmce_region_##m##_data_lo, tmce_region_##m##_data_hi }, { tmce_region_##m##_bss_lo, tmce_region_##m##_bss_hi },
static const Span spans[] = { MODULES(SPANS) };
#undef SPANS

#define KEEP_SIZE (192 * 1024)
static char fresh[KEEP_SIZE];   /* as the program starts: before any event has run (mu_ev_online_boot) */
static char mine[KEEP_SIZE];    /* this PC's own, while an online event runs */
static int fresh_have;

enum { COPY_OUT, COPY_IN };
static int spans_copy(char* buf, int way)
{
    unsigned i, at = 0;
    for (i = 0; i < sizeof spans / sizeof spans[0]; i++) {
        const unsigned n = (unsigned) (spans[i].hi - spans[i].lo);
        if (spans[i].hi < spans[i].lo || at + n > KEEP_SIZE) {
            OSReport("event online: the events' data does not fit (part %u: %u bytes after %u)\n", i, n, at);
            return 0;
        }
        if (way == COPY_OUT) {
            memcpy(buf + at, spans[i].lo, n);
        } else {
            memcpy(spans[i].lo, buf + at, n);
        }
        at += n;
    }
    return 1;
}

/* mu_tmce_boot (mu_tmce.c), once: Training CE's modules have just been loaded and no event has run. */
void mu_ev_online_boot(void)
{
    if (!fresh_have) {
        fresh_have = spans_copy(fresh, COPY_OUT);
    }
}

/* ---- in and out ---- */
static int on;
static int prepare;
static MuEventOnline ev;
static int tce_was_on, page_was, mode_was, port_was;
static struct EventData data_was;          /* the player's own Event Match picks, on the memory card */
static PlayerInitData picks_was[2];        /* and TM-CE's (mu_tmce_event.c ev_backup) */

/* These two are the match's, and roll back with it. */
static int leaving;      /* bodies since the scene was asked to end, 0 not */
static int again;        /* A and B were held then: the event starts over */

/* ---- a lobby room's event ---- */
static int room;               /* the match on now is a room's */
static char room_name[4][25];  /* its players, by port */
static int room_ours;          /* a bit per port of this PC's */

/* Who set what: part of the match, so a rollback takes it back with the change itself. It is told when no rollback
 * can reach it any more and the player has stopped going through the values. */
enum { CHANGES = 8, SETTLED = 40 };
typedef struct Change {
    int frame, port;
    const char* option;
    char value[32];            /* empty: something it does */
} Change;
static Change changes[CHANGES];
static int change_n, bodies;
static int told;               /* this PC's: how many of them it has seen to */

void mu_ev_online_changed(int port, const char* option, const char* value)
{
    Change* c = change_n > 0 ? &changes[(change_n - 1) % CHANGES] : NULL;
    if (!on || !room || option == NULL) {
        return;
    }
    if (c == NULL || c->port != port || c->option != option || bodies - c->frame >= SETTLED) {
        c = &changes[change_n++ % CHANGES];
    }
    c->frame = bodies;
    c->port = port;
    c->option = option;
    snprintf(c->value, sizeof c->value, "%s", value != NULL ? value : "");
}

static void tell(void)
{
    if (told < change_n - CHANGES) {
        told = change_n - CHANGES;
    }
    while (told < change_n) {
        const Change* c = &changes[told % CHANGES];
        MuEventRoomInfo q;
        if (bodies - c->frame < SETTLED) {
            return;
        }
        told++;
        if (c->port < 0 || c->port > 3 || (room_ours >> c->port & 1)) {
            continue;
        }
        memset(&q, 0, sizeof q);
        q.page = ev.page;
        q.event = ev.event;
        snprintf(q.name, sizeof q.name, "%s", room_name[c->port]);
        if (c->value[0] != 0) {
            snprintf(q.place, sizeof q.place, "set %.28s\nto %.28s.", c->option, c->value);
        } else {
            snprintf(q.place, sizeof q.place, "chose\n%.40s.", c->option);
        }
        mu_event_room(MU_ER_NEWS, &q);
    }
}

void mu_ev_online_room(const MuLobbyInfo* r)
{
    int i;
    room = 1;
    room_ours = 0;
    for (i = 0; i < 4; i++) {
        snprintf(room_name[i], sizeof room_name[i], "%s", r->port[i].name);
        if (r->port[i].kind == 1 && r->port[i].local >= 0) {
            room_ours |= 1 << i;
        }
    }
}

static void room_over(void)
{
    MuEventRoomInfo q;
    if (room) {
        memset(&q, 0, sizeof q);
        mu_event_room(MU_ER_OVER, &q);
    }
    room = 0;
}

int mu_ev_online_room_back(void)
{
    if (!room) {
        return 0;
    }
    room_over();
    gm_SetNextGameModeStateId(0);
    return 1;
}

/* A contest's turn (shim/mu_contest.c) begins from the same options, and gives this PC's back. */
void mu_ev_options_fresh(int start)
{
    if (fresh_have && start) {
        spans_copy(mine, COPY_OUT);
        spans_copy(fresh, COPY_IN);
    } else if (fresh_have) {
        spans_copy(mine, COPY_IN);
    }
    mu_tmce_card_online(start);
}

int mu_ev_online(void) { return on; }
int mu_ev_online_back(void) { return mode_was; }

static PlayerInitData* picks(void)
{
    return gmMainLib_804D3EE0->modes.table[GmVsMode_Training].start.players;
}

int mu_ev_online_go(const MuEventOnline* setup)
{
    ev = *setup;
    mode_was = gm_GetCurrentGameMode();
    tce_was_on = mu_training_ce_on();
    mu_training_ce_set(1);
    page_was = mu_tmce_event_page();
    port_was = gm_801677F0();
    data_was = gmMainLib_804D3EE0->vs.unk_530;
    memcpy(picks_was, picks(), sizeof picks_was);
    mu_tmce_set_event_page(ev.page);
    gm_801BEB74(ev.event);
    gm_801677E8(ev.opener);
    mu_tmce_card_online(1);
    if (ev.target.kind == 1) {
        picks()[1].ckind = ev.target.character;
        picks()[1].color = ev.target.costume;
    } else {
        picks()[1].ckind = CKind_Fox;   /* training mode's own first CPU */
        picks()[1].color = 0;
    }
    on = prepare = 1;
    leaving = again = 0;
    bodies = change_n = told = 0;
    memset(changes, 0, sizeof changes);
    OSReport("event online: page %d event %d, opened by port %d, stage %d\n", ev.page, ev.event, ev.opener + 1, ev.stage);
    return GM_EVENT;
}

static void leave(void)
{
    if (!on) {
        return;
    }
    on = prepare = 0;
    if (fresh_have) {
        spans_copy(mine, COPY_IN);
    }
    mu_tmce_card_online(0);
    gmMainLib_804D3EE0->vs.unk_530 = data_was;
    memcpy(picks(), picks_was, sizeof picks_was);
    mu_tmce_set_event_page(page_was);
    gm_801677E8(port_was);
    mu_training_ce_set(tce_was_on);
}

int mu_ev_online_first_state(void)
{
    return on ? STATE_MATCH : 0;
}

/* Before the match's preload: the doors as the event's select would have left them, without the select (as
 * mu_practice_prepare_scene), then the fighters and their sounds. */
int mu_ev_online_prepare_scene(int state)
{
    CSSData* css = gm_Mode_Event_States[0].info.enter_data;
    struct GameCache* cache;
    int i;
    if (!on) {
        return 0;
    }
    leaving = again = 0;
    if (!prepare || state != STATE_MATCH) {
        return 1;
    }
    prepare = 0;
    if (fresh_have) {   /* (here, after Event Match has loaded Training CE if this program hadn't) */
        spans_copy(mine, COPY_OUT);
        spans_copy(fresh, COPY_IN);
    }
    mu_tmce_onload_fileno = -1;   /* no recording to load */
    mu_tmce_onload_slot = -1;
    lbDvd_80018CF4(gm_Mode_Event_States[0].preload);
    mu_tmce_ev_online_doors(css, &ev);
    *(s8*) mu_tmce_ref_stc_css_hmnport = ev.opener;
    *(s8*) mu_tmce_ref_stc_css_cpuport = ev.opener == 0 ? 1 : 0;
    cache = &lbDvd_GetPreloadCacheScene()->game_cache;
    for (i = 0; i < 4; i++) {
        if (ev.door[i].kind >= 0) {
            cache->entries[i].char_id = ev.door[i].character;
            cache->entries[i].color = ev.door[i].costume;
        }
    }
    if (ev.stage >= 0 && tmce_eventMenu_GetIsSelectStage(ev.page, ev.event)) {
        cache->stkind = ev.stage;
    }
    lbDvd_80018254();
    lbDvd_80018C2C(199);
    lbDvd_80017700(4);
    lbAudioAx_80024F6C();
    return 1;
}

/* ---- the match's end ---- */
static int let_go;   /* the held end is due */

int mu_ev_online_hold_exit(void)
{
    VsSceneController* match;
    if (mu_contest_hold_exit()) {   /* the contest of single-player modes holds its scenes' ends the same way */
        return 1;
    }
    if (!on || !mu_online_active() || let_go) {
        return 0;
    }
    if (leaving == 0) {
        leaving = 1;
        again = mu_tmce_ev_ab_reset();
        match = gmVs_GetSceneController();
        match->state.unk_0 = 4;   /* none of the match's phases: it only waits (gm_Scene_Vs_OnFrame) */
        if (match->state.match_result == OUTCOME_NONE) {
            match->state.match_result = OUTCOME_NO_CONTEST;
            match->state.pauser = -1;
        }
    }
    return 1;
}

void mu_ev_online_frame(void)
{
    bodies++;
    if (room && !mu_online_resim_active()) {
        MuEventRoomInfo q;
        memset(&q, 0, sizeof q);
        q.page = mu_tmce_event_page();
        q.event = gm_801BEB80();
        q.state = on && mu_online_pads_waiting();   /* the Syncing window, in READY/GO's place (the user, 2026-12-23) */
        mu_event_room(MU_ER_PLAY, &q);
        tell();
    }
    if (!on || leaving == 0 || ++leaving <= HOLD_FRAMES) {
        return;
    }
    let_go = 1;
    gm_801A4B60();
    let_go = 0;
}

int mu_ev_online_exit(int outcome)
{
    if (!on) {
        return 0;
    }
    if ((outcome == OUTCOME_RETRY || again) && !mu_online_disconnected() && mu_online_lobby_again(NULL) != 0) {
        OSReport("event online: again\n");
        gm_SetNextGameModeStateId(STATE_MATCH);
        return 1;
    }
    OSReport("event online: over (outcome %d)\n", outcome);
    leave();
    if (mode_was == GM_EVENT) {   /* from the room's select of this event: there again */
        room_over();
        gm_SetNextGameModeStateId(0);
        return 1;
    }
    room_over();
    gm_ChangeGameModeAfterCurrentScene(mu_ev_online_back());
    return 1;
}

/* ---- tests ---- */
int mu_ev_online_test(void* start_melee_data)
{
    const StartMeleeData* start = start_melee_data;
    const char* v = mu_test_getenv("MELEE_TEST_ONLINE_EVENT");
    MuEventOnline e;
    int i;
    if (v == NULL || v[0] < '0' || v[0] > '9' || v[1] != ':') {
        return 0;
    }
    if (strchr(v, 'r') != NULL) {   /* "1:0r": as a lobby room's match, by its ports */
        MuLobbyInfo r;
        if (!mu_lobby_info(&r)) {
            return 0;
        }
        mu_tmce_ev_room_setup(&e, &r, start->players);
        return mu_ev_online_go(&e);
    }
    memset(&e, 0, sizeof e);
    e.page = v[0] - '0';
    e.event = atoi(v + 2);
    e.stage = start->rules.stkind;
    for (i = 0; i < 4; i++) {
        const PlayerInitData* p = &start->players[i];
        MuEventDoor* d = &e.door[i];
        d->kind = p->slot_type == Gm_PKind_Human ? 0 : p->slot_type == Gm_PKind_Cpu ? 1 : -1;
        d->character = p->ckind;
        d->costume = p->color;
        d->cpu_level = 1;
        if (d->kind < 0 && strchr(v, 'c') != NULL) {   /* "1:0c": the free doors have CPUs */
            d->kind = 1;
            d->character = CKind_Mars;
        }
    }
    return mu_ev_online_go(&e);
}

MU_EXCLUSIONS(event_online,
              MU_EXCLUDE(fresh),
              MU_EXCLUDE(mine),
              MU_EXCLUDE(fresh_have),
              MU_EXCLUDE(on),
              MU_EXCLUDE(prepare),
              MU_EXCLUDE(room),
              MU_EXCLUDE(told),
              MU_EXCLUDE(let_go))
