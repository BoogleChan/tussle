/* Solo practice from a YouGame lobby (slippi-crt-recomp; docs/solo-practice-2026-12-21.md): the practice buttons take the
 * player into Training CE's events, the lobby still open. The host (source_host.cpp h_practice) knows the buttons, what
 * is saved and when the player is called back; this is the way in and out.
 *
 * In: the online menu (under the lobby's screen) or a room's select asks the host each frame (mu_practice_go). Event
 * Match then begins with the character select only when somebody is still to be picked: the picks go into TM-CE's own
 * backup of its last choices, and the select's enter and exit run without the select between them.
 * Out: wherever an event goes back to the menu, or at once when the host calls (mu_practice_frame).
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include <string.h>
#include <dolphin/os.h>
#include <melee/cm/camera.h>
#include <melee/ft/fighter.h>
#include <melee/ft/forward.h>
#include <melee/ft/types.h>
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
#include <melee/lb/lbvector.h>
#include <melee/lb/types.h>
#include <melee/mn/types.h>
#include <sysdolphin/baselib/gobj.h>
#include <sysdolphin/baselib/gobjplink.h>

#include "mu_native.h"
#include "mu_tmce_event.h"
#include "mu_practice.h"
#include "mu_lab_part.h"
#include "mu_event_online.h"
#include "mu_contest.h"

int snprintf(char* dst, __SIZE_TYPE__ size, const char* format, ...);

enum { HOST_GO = 0, HOST_POLL = 1, HOST_OVER = 2, HOST_ROOM = 3, HOST_HINT = 4, HOST_SPECTATES = 5 };   /* MU_PRACTICE_* */
enum { UNDER = 1, IN_MATCH = 2 };                         /* MU_PRACTICE_UNDER...; the rest is mu_tmce_practice_busy's */
enum { TO_LOBBY = 1, TO_ROOM = 2 };                       /* the host's answers */
enum { STATE_CSS = 0, STATE_MATCH = 1, STATE_SSS = 2 };   /* training_ce/shim/mu_tmce_event.c's list */

int mu_tmce_event_page(void);
int mu_tmce_practice_busy(void);   /* training_ce/src/events.c */
void mu_tmce_set_event_page(int page);
unsigned char tmce_eventMenu_GetIsSelectStage(int page, int event);
extern GameModeState gm_Mode_Event_States[];
extern void* mu_tmce_ref_stc_css_hmnport;
extern void* mu_tmce_ref_stc_css_cpuport;
extern void* mu_tmce_ref_stc_css_exitkind;
extern int mu_tmce_onload_fileno;
extern s8 mu_tmce_onload_slot;
void fn_8016C7F0(void);   /* the match ends: TM-CE's Match_EndVS */

static int on;            /* the player practises */
static int event_list;          /* it was opened as Training CE's event select */
static int direct;        /* the event was opened from a menu by itself, no lobby (mu_practice_event) */
static int first;         /* Event Match's first state isn't its character select: STATE_* */
static int prepare;       /* and it hasn't been prepared yet */
static int called;        /* the host called the player back: TO_* */
static int recording = -1;   /* the file the Lab loads (mu_practice_event) */
static int lobby_due;     /* the menu opens next, for the lobby's page */
static int returned;      /* the room's select opens next, from practice */
static MuPracticeInfo pr;
static int room;          /* the window's share of the picture, asked once a frame */

int mu_practice_on(void) { return on; }
int mu_practice_mode(void) { return event_list ? GM_MENU : GM_EVENT; }
int mu_practice_called(void) { return on && called; }
int mu_practice_room(void) { return on ? room : 0; }

/* This player is in the room to spectate: their hand starts at the bottom of the select, not on a port's HMN tab, where
 * the first A took the port (the user, 2026-12-23: spectating put them in the game). The tab still takes it. */
int mu_practice_spectates(void)
{
    MuPracticeInfo h;
    return mu_practice_host(HOST_SPECTATES, &h);
}

int mu_practice_hint(int n, char* out, int size)
{
    MuPracticeInfo h;
    char keys[16];
    int place;
    if (size < 40 || !mu_practice_host(HOST_HINT, &h)) {
        return 0;
    }
    memcpy(keys, &h.character, 4);
    memcpy(keys + 4, &h.costume, 4);
    memcpy(keys + 8, &h.opponent, 4);
    memcpy(keys + 12, &h.opponent_costume, 4);
    keys[15] = 0;
    place = h.page;
    if (n == 2) {   /* (the spectate window over the select) */
        snprintf(out, size, "Y: spectate the room");
        return h.under != 0;
    }
    if (keys[0] == 0) {
        return 0;   /* no practising now */
    }
    if (n == 1) {
        /* (the text's encoder takes a plus as the game's own two-byte letter only) */
        char named[2 * sizeof keys];
        int i, k = 0;
        for (i = 0; keys[i] != 0; i++) {
            if (keys[i] == '+') {
                named[k++] = (char) 0x81;
                named[k++] = (char) 0x7B;
            } else {
                named[k++] = keys[i];
            }
        }
        named[k] = 0;
        snprintf(out, size, "%s: train while you wait", named);
        return 1;
    }
    if (n == 0 && place == -1) {
        snprintf(out, size, "You're spectating");
        return 1;
    }
    if (n != 0 || place <= 0) {
        return 0;
    }
    if (place == 1) {
        snprintf(out, size, "You're next in line");
    } else {
        const int t = place % 100, u = place % 10;
        snprintf(out, size, "You're %d%s in line", place,
                 t >= 11 && t <= 13 ? "th" : u == 1 ? "st" : u == 2 ? "nd" : u == 3 ? "rd" : "th");
    }
    return 1;
}

/* The picks and the controller of `pr`, where the event reads them. */
static void set_picks(void)
{
    PlayerInitData* pick;
    /* TM-CE's own backup of its last choices: the character select opens on them, and an event reads them. */
    pick = gmMainLib_804D3EE0->modes.table[GmVsMode_Training].start.players;
    if (pr.character >= 0) {
        pick[0].ckind = pr.character;
        pick[0].color = pr.costume;
    }
    if (pr.opponent >= 0) {
        pick[1].ckind = pr.opponent;
        pick[1].color = pr.opponent_costume;
    }
    gm_801677E8(pr.port);   /* the controller, as the event select's A */
}

int mu_practice_event(int page, int event, int character, int costume, int opponent, int opponent_costume, int stage,
                      int port, int file)
{
    pr.page = page;
    pr.event = event;
    pr.character = character;
    pr.costume = costume;
    pr.opponent = opponent;
    pr.opponent_costume = opponent_costume;
    pr.stage = stage;
    pr.port = port;
    direct = 1;
    recording = file;
    prepare = 0;
    first = STATE_MATCH;
    mu_training_ce_set(1);
    mu_tmce_boot();
    set_picks();
    mu_tmce_set_event_page(page);
    gm_801BEB74(event);
    return GM_EVENT;
}

int mu_practice_go(void)
{
    if (on || !mu_practice_host(HOST_GO, &pr)) {
        return 0;
    }
    on = 1;
    event_list = pr.event < 0;
    first = prepare = called = lobby_due = direct = 0;
    pr.stage = -1;
    recording = mu_lab_part_practice(&pr);
    mu_training_ce_set(1);
    mu_tmce_boot();   /* (in the menus; from a room's select, Event Match's load does it) */
    set_picks();
    if (event_list) {
        OSReport("practice: Training CE's event select\n");
        return GM_MENU;
    }
    mu_tmce_set_event_page(pr.page);
    gm_801BEB74(pr.event);
    if (recording >= 0) {
        first = STATE_MATCH;
    } else if (pr.character >= 0 && pr.opponent != -1) {
        first = tmce_eventMenu_GetIsSelectStage(pr.page, pr.event) ? STATE_SSS : STATE_MATCH;
    }
    OSReport("practice: page %d event %d, from its %s\n", pr.page, pr.event,
             first == STATE_MATCH ? "match" : first == STATE_SSS ? "stage select" : "character select");
    return GM_EVENT;
}

int mu_practice_first_state(int mode)
{
    if (mode == GM_EVENT && mu_ev_online_first_state() != 0) {
        return mu_ev_online_first_state();   /* an event with other PCs (shim/mu_event_online.c) */
    }
    if (mu_contest_first_state(mode) != 0) {
        return mu_contest_first_state(mode);   /* a contest's turn (shim/mu_contest.c) */
    }
    if (mode != GM_EVENT || !(on || direct) || !first || !mu_tmce_active()) {
        return STATE_CSS;
    }
    prepare = 1;
    if (direct) {   /* once: the event's next start is its own */
        const int state = first;
        direct = first = 0;
        return state;
    }
    return first;
}

void mu_practice_prepare_scene(int mode, int state)
{
    GameModeState* css_state = &gm_Mode_Event_States[STATE_CSS];
    CSSData* css = css_state->info.enter_data;
    struct GameCache* cache;
    int port = pr.port;
    if (mode == GM_EVENT && mu_ev_online_prepare_scene(state)) {
        return;
    }
    if (mu_contest_prepare_scene(mode, state)) {
        return;
    }
    if (mode != GM_EVENT || !prepare) {
        return;
    }
    prepare = 0;
    lbDvd_80018CF4(css_state->preload);
    /* The select's own enter and exit, with nothing changed between them (its music and models are the scene's, which
     * isn't run): the event's data, TM-CE's backup and the fighters' sounds. */
    mu_tmce_ev_group_alone();
    css_state->on_enter(css_state);
    css->pending_scene_change = 0;
    css_state->on_exit(css_state);
    mu_tmce_ev_group_pair();
    gm_SetNextGameModeStateId((u8) -1);   /* the exit asked for the state after it: this one is running */
    /* What the select keeps while it is open (mnCharSel_Scene_OnFrame): the fighters to load, and whose ports. */
    *(s8*) mu_tmce_ref_stc_css_hmnport = port;
    *(s8*) mu_tmce_ref_stc_css_cpuport = port == 0 ? 1 : 0;
    cache = &lbDvd_GetPreloadCacheScene()->game_cache;
    cache->entries[0].char_id = pr.character;
    cache->entries[0].color = pr.costume;
    if (pr.opponent >= 0) {
        cache->entries[1].char_id = pr.opponent == CKind_Zelda ? CKind_Seak : pr.opponent;   /* as EventInit makes it */
        cache->entries[1].color = pr.opponent_costume;
    }
    if (pr.stage >= 0) {
        cache->stkind = pr.stage;
    }
    if (recording >= 0) {   /* as the Lab's import screen leaves it (training_ce/src/lab_css.c) */
        mu_tmce_onload_fileno = recording;
        mu_tmce_onload_slot = -1;
        recording = -1;
    }
    lbDvd_80018254();
    if (state == STATE_MATCH) {   /* (the stage select loads them meanwhile, as after a character select) */
        lbDvd_80018C2C(199);
        lbDvd_80017700(4);
        lbAudioAx_80024F6C();
    }
}

/* Is a fighter (anybody's, or the bubble that shows one off the screen) behind the window at the top right? It lets more
 * of the game through then (the user, 2026-12-23). The box is lobby_screen.cpp Menu::window_draw's, of 640 by 480. */
static int under_window(void)
{
    enum { LEFT = 450, TOP = 20, RIGHT = 618, BOTTOM = 164, BUBBLE = 36 };
    HSD_GObj* camera = Camera_80030A50();
    HSD_GObj* gobj;
    if (camera == NULL || camera->hsd_obj == NULL) {
        return 0;
    }
    for (gobj = HSD_GObjPLinkHead[HSD_GOBJ_PLINK_FIGHTER]; gobj != NULL; gobj = gobj->next) {
        Fighter* fp = GET_FIGHTER(gobj);
        Vec3 low, high, a, b;
        f32 x, y, half, up;
        if (fp->motion_id <= ftCo_MS_Sleep || fp->is_sleeping || fp->invisible) {
            continue;   /* KO'd, or not there */
        }
        low = fp->cur_pos;
        if (!(fabsf(low.x) < 5000.0f && fabsf(low.y) < 5000.0f && fabsf(low.z) < 5000.0f)) {
            continue;
        }
        up = fp->coll_data.ecb.top.y;
        high = low;
        high.y += up > 6.0f && up < 60.0f ? up + 2.0f : 8.0f;
        lbVector_WorldToScreen(camera->hsd_obj, &low, &a, 0);
        lbVector_WorldToScreen(camera->hsd_obj, &high, &b, 0);
        half = 0.45f * (a.y - b.y);
        x = a.x;
        y = 0.5f * (a.y + b.y);
        if (x < 0.0f || x > 640.0f || y < 0.0f || y > 480.0f) {   /* its bubble, at the edge */
            x = x < BUBBLE ? BUBBLE : x > 640 - BUBBLE ? 640 - BUBBLE : x;
            y = y < BUBBLE ? BUBBLE : y > 480 - BUBBLE ? 480 - BUBBLE : y;
            half = BUBBLE;
            a.y = y + BUBBLE;
            b.y = y - BUBBLE;
        }
        if (x + half > LEFT && x - half < RIGHT && a.y > TOP && b.y < BOTTOM) {
            return 1;
        }
    }
    return 0;
}

void mu_practice_frame(void)
{
    int mode, state;
    mu_lab_part_menu_frame();
    if (!on || called) {
        return;
    }
    mode = gm_GetCurrentGameMode();
    if (mode != GM_EVENT && mode != GM_MENU) {
        return;
    }
    state = gm_GetCurrentSceneIndex();
    pr.page = mu_tmce_event_page();
    pr.event = mode == GM_EVENT ? gm_801BEB80() : -1;
    pr.scene = mode == GM_EVENT ? state : -1;
    room = mu_practice_host(HOST_ROOM, &pr);
    pr.under = 0;
    if (mode == GM_EVENT && state == STATE_MATCH) {
        pr.under = IN_MATCH | (under_window() ? UNDER : 0) | mu_tmce_practice_busy();
    }
    called = mu_practice_host(HOST_POLL, &pr);
    if (!called) {
        return;
    }
    OSReport("practice: called back (%s)\n", called == TO_ROOM ? "the room" : "the lobby");
    if (mode == GM_MENU) {
        MenuExitData* data = gm_GetCurrentSceneExitData();
        data->pending_mode = mu_practice_leave(GM_MENU);
    } else if (state == STATE_MATCH) {
        VsSceneController* match = gmVs_GetSceneController();
        if (match->state.unk_0 == 0) {   /* TM-CE's own way out of an event (lab.c Event_Exit) */
            match->state.unk_0 = 3;
            fn_8016C7F0();
        }
    } else if (state == STATE_CSS) {
        *(u8*) mu_tmce_ref_stc_css_exitkind = 2;   /* as B leaves it */
    }
    gm_801A4B60();
}

void mu_practice_into_room(void)
{
    if (!on) {
        return;
    }
    on = event_list = first = prepare = called = room = lobby_due = 0;   /* (Training CE stays on: its event goes on) */
    OSReport("practice: the select is a room's now\n");
}

int mu_practice_leave(int mode)
{
    int to;
    if (!on) {
        return mode;
    }
    if (event_list && !called && gm_GetCurrentGameMode() == GM_EVENT) {
        return GM_MENU;   /* the event select again */
    }
    pr.scene = called;
    to = mu_practice_host(HOST_OVER, &pr);
    on = event_list = first = prepare = called = room = 0;
    mu_training_ce_set(0);
    lobby_due = to != TO_ROOM;
    returned = to == TO_ROOM;
    OSReport("practice: over, back to %s\n", to == TO_ROOM ? "the room" : "the lobby");
    return to == TO_ROOM ? GM_VS : GM_MENU;
}

int mu_practice_returned(void)
{
    const int was = returned;
    returned = 0;
    return was;
}

int mu_practice_leave_list(void)
{
    MenuExitData* data;
    if (!on) {
        return 0;
    }
    data = gm_GetCurrentSceneExitData();
    data->pending_mode = mu_practice_leave(GM_MENU);
    gm_801A4B60();
    return 1;
}

int mu_practice_sss_back(void)
{
    return on && first == STATE_SSS;
}

int mu_practice_menu_enter(void)
{
    if (lobby_due) {
        lobby_due = 0;
        return 1;
    }
    return on && event_list ? 2 : 0;
}

/* Left out of the snapshots: a savestate loaded in the Lab must not undo a call. */
MU_EXCLUSIONS(practice,
              MU_EXCLUDE(on),
              MU_EXCLUDE(event_list),
              MU_EXCLUDE(direct),
              MU_EXCLUDE(recording),
              MU_EXCLUDE(first),
              MU_EXCLUDE(prepare),
              MU_EXCLUDE(called),
              MU_EXCLUDE(room),
              MU_EXCLUDE(lobby_due),
              MU_EXCLUDE(returned),
              MU_EXCLUDE(pr))
