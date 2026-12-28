/* Training CE's event menu (docs/event-menu-2026-12-24.md): what the buttons do, and the menu's frame round it.
 *
 * It takes Event Match's place in 1P > Training CE alone, with Event Match's frame, score bar and text box; Event Match keeps
 * its own page. L and R go through six tabs; in Characters the stick goes over the stock icons and A into that fighter's
 * events; A opens the character select, Y the displays (which L did), X the tutorials' code (which R did).
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdlib.h>
#include <string.h>
#include <melee/gm/gmevent.h>
#include <melee/gm/types.h>
#include <melee/gm/gm_1601.h>
#include <melee/lb/lbaudio_ax.h>
#include <melee/mn/inlines.h>
#include <melee/mn/mnmain.h>
#include <melee/mn/types.h>
#include <sysdolphin/baselib/dobj.h>
#include <sysdolphin/baselib/gobj.h>
#include <sysdolphin/baselib/gobjgxlink.h>
#include <sysdolphin/baselib/gobjplink.h>
#include <sysdolphin/baselib/gobjproc.h>
#include <sysdolphin/baselib/jobj.h>
#include <mu_native.h>
#include <mu_event_demos.h>
#include <mu_event_menu.h>
#include <mu_practice.h>
#include <mu_tmce_ess.h>
#include <mu_tmce_event.h>
#include "mu_event_menu.h"
#include "mu_menu_kit.h"

int snprintf(char* dst, __SIZE_TYPE__ size, const char* format, ...);   /* the decomp's headers haven't it */
int mu_tmce_event_page(void);
void mu_tmce_set_event_page(int page);

enum { MENU_1P = 1, MENU_EVENTS = 7, SHUT_IN = 10 };

MeMenu E;
static struct {
    int left;    /* frames the menu's frame still plays our way out for */
    int ready;   /* the television's example */
} F;

MU_EXCLUSIONS(event_menu, MU_EXCLUDE(E), MU_EXCLUDE(F))

int me_has(int fig) { return me_who[fig].all; }
int me_rows(int tab) { return tab == TAB_CHARS ? me_who[E.fig].all : me_tabs[tab].rows; }
int me_event_at(int tab, int row) { return tab == TAB_CHARS ? me_who[E.fig].event[row] : me_tabs[tab].row[row]; }
int me_icons(void) { return E.tab == TAB_CHARS && !E.into; }

static MeShown here(void)
{
    MeShown s;
    s.event = (s16) me_event_at(E.tab, E.row);
    s.who = (s16) (E.tab == TAB_CHARS ? E.fig : -1);
    return s;
}

static int same(MeShown a, MeShown b) { return a.event == b.event && a.who == b.who; }

/* The event the cursor is on: its page is Training CE's own, for the scores and all that follows, and its best score is read
 * once, here. */
static void chosen(void)
{
    const MeEvent* e = &me_events[me_event_at(E.tab, E.row)];
    s32 best;
    mu_tmce_set_event_page(e->page);
    E.rest = 0;
    E.timed = mu_tmce_ess_score_type(e->event) != 0;
    strcpy(E.score, "-");
    if (!mu_tmce_ess_played(e->event)) {
        return;
    }
    best = mu_tmce_ess_load_score(e->event);
    if (E.timed) {
        snprintf(E.score, sizeof E.score, "%02d:%02d %02d", (int) (best / 3600 % 60), (int) (best / 60 % 60), (int) (99 * (best % 60) / 59));
    } else {
        snprintf(E.score, sizeof E.score, "%d", (int) best);
    }
}

static int is_at(int tab, int row, int page, int event)
{
    const MeEvent* e = &me_events[me_event_at(tab, row)];
    return e->page == page && e->event == event;
}

/* Back from a match or the displays: where the cursor was, or, if that isn't the event, wherever it is. */
static void find(int page, int event)
{
    int t, r;
    if (E.row < me_rows(E.tab) && is_at(E.tab, E.row, page, event)) {
        return;
    }
    for (t = 0; t < ME_TABS; t++) {
        for (r = 0; t != TAB_CHARS && r < me_tabs[t].rows; r++) {
            if (is_at(t, r, page, event)) {
                E.tab = t;
                E.row = E.rows[t] = r;
                E.into = 0;
                return;
            }
        }
    }
    for (t = 0; t < (int) ARRAY_SIZE(me_who); t++) {
        for (r = 0; r < me_who[t].all; r++) {
            if (me_events[me_who[t].event[r]].page == page && me_events[me_who[t].event[r]].event == event) {
                E.tab = TAB_CHARS;
                E.fig = t;
                E.row = r;
                E.into = 1;
                return;
            }
        }
    }
}

/* ---- the buttons ---- */

static void to_tab(int d)
{
    sfxMove();
    if (d < 0) {
        E.since_l = 0;
    } else {
        E.since_r = 0;
    }
    E.rows[E.tab] = E.row;
    E.old_tab = E.tab;
    E.tab = (E.tab + d + ME_TABS) % ME_TABS;
    E.into = 0;
    E.row = E.tab == TAB_CHARS ? 0 : E.rows[E.tab];
    E.tab_at = E.row_at = 0;
    chosen();
}

/* The stick over the stock icons, by where they are: the nearest fighter with events that way, the same line first; past the
 * edge, round to the far side. */
static void to_fighter(int dx, int dy)
{
    const int cx = E.fig % 9, cy = E.fig / 9;
    int i, best = -1, least = 1 << 30;
    for (i = 0; i < (int) ARRAY_SIZE(me_who); i++) {
        const int x = i % 9 - cx, y = i / 9 - cy, on = dx ? x * dx : y * dy, off = abs(dx ? y : x);
        const int far = on > 0 ? (dx ? on + (off ? 20 + 2 * off : 0) : 2 * on + off) : 1000 + on + (dx ? 50 : 10) * off;
        if (i != E.fig && me_has(i) && !(on == 0 && off) && far < least) {
            least = far;
            best = i;
        }
    }
    if (best >= 0) {
        sfxMove();
        E.fig = best;
        E.fig_at = E.row = 0;
        chosen();
    }
}

static void start(void)   /* the character select, as Event Match opens it */
{
    const MeShown s = here();
    int i;
    for (i = 0; s.who >= 0 && i < me_who[s.who].own; i++) {
        if (me_who[s.who].event[i] == s.event) {   /* a fighter's own: with them chosen (a CharacterKind has Sheik before Falco) */
            const int c = me_who[s.who].character;
            mu_tmce_ev_css_choose(c == 25 ? 19 : c > 18 ? c + 1 : c);
        }
    }
    sfxForward();
    gm_801BEB74(me_events[s.event].event);
    gm_801677E8((s8) mn_802295AC());
    mn_80229860(GM_EVENT);
}

static void think(HSD_GObj* gobj)
{
    u64 b;
    (void) gobj;
    if (mn_804D6BC8.cooldown != 0) {
        mn_804D6BC8.cooldown--;
        mn_804D6BC8.x2 = 0;
        mn_804D6BC8.x4 = 0;
        return;
    }
    b = mn_804A04F0.buttons = mn_80229624(4);
    if (mu_tmce_ess_help_step()) {   /* any button takes the code away */
        return;
    }
    if (b & MenuInput_Back) {
        sfxBack();
        if (E.tab == TAB_CHARS && E.into) {
            E.into = E.fig_at = E.row = 0;
            chosen();
            return;
        }
        mn_804A04F0.entering_menu = 0;
        if (mu_practice_leave_list()) {   /* opened from a lobby (shim/mu_practice.c): back there */
            return;
        }
        mn_80229894(MENU_1P, MN_TCE_SLOT, 3);
        return;
    }
    if (E.at < 20) {
        return;
    }
    if (!(b & MenuInput_LTrigger) != !(b & MenuInput_RTrigger)) {   /* the click at the bottom, as in the game's menus: a light press does nothing */
        to_tab(b & MenuInput_LTrigger ? -1 : 1);
    } else if (b & MenuInput_Confirm) {
        if (me_icons()) {
            sfxForward();
            E.into = 1;
            E.row = E.row_at = 0;
        } else {
            start();
        }
    } else if (b & MenuInput_YButton) {
        mu_tmce_ess_open_displays(me_events[here().event].event);
    } else if (b & MenuInput_XButton) {
        mu_tmce_ess_open_help();
    } else if (me_icons()) {
        if (b & (MenuInput_Left | MenuInput_Right)) {
            to_fighter(b & MenuInput_Left ? -1 : 1, 0);
        } else if (b & (MenuInput_Up | MenuInput_Down)) {
            to_fighter(0, b & MenuInput_Up ? -1 : 1);
        }
    } else if (b & (MenuInput_Up | MenuInput_Down)) {
        const int n = me_rows(E.tab);
        if (n > 1) {
            sfxMove();
            E.row = (E.row + (b & MenuInput_Up ? n - 1 : 1)) % n;
            E.row_at = 0;
            chosen();
        }
    }
}

/* ---- every frame ---- */

static void hide(HSD_JObj* j, int on)
{
    HSD_DObj* d = j != NULL && union_type_dobj(j) ? j->u.dobj : NULL;
    for (; d != NULL; d = d->next) {
        if (on) {
            d->flags |= DOBJ_HIDDEN;
        } else {
            d->flags &= ~DOBJ_HIDDEN;
        }
    }
}

static void gone(void)
{
    me_stage_close();
    if (E.bar != NULL) {
        HSD_JObjRemoveAll(E.bar);
    }
    E.bar = NULL;
    E.gobj = NULL;
    E.on = 0;
}

static void frame(HSD_GObj* gobj)
{
    const MeShown to = here();
    int resting;
    E.t++;
    if (mn_804A04F0.cur_menu != MENU_EVENTS) {   /* it shuts as it opened */
        if (E.out == 0) {
            me_clip_close();
        }
        if (++E.out > SHUT_IN) {
            gone();
            HSD_GObjFree(gobj);
        }
        return;
    }
    E.at++;
    E.tab_at++;
    E.row_at++;
    E.fig_at++;
    E.rest++;
    E.since_l++;
    E.since_r++;
    resting = E.rest >= 8;
    me_stage_step();
    if (!same(E.shown, to) || E.played.over) {   /* the television goes dark, and shows the next once the cursor rests */
        E.win = E.win > 5 ? 4 : E.win > 0 ? E.win - 1 : 0;
        if (E.win == 0 && (resting || same(E.shown, to))) {   /* (nothing is loaded for a cursor on its way) */
            E.shown = to;
            E.demo = 0;
        }
    } else if (E.at >= 16 && F.ready) {
        E.win++;
        if (E.win > 5) {
            E.win = 6;
            E.demo++;
        }
    }
    if (E.at >= 5) {
        f32 box[4];
        me_television_box(box);
        F.ready = me_clip_step(E.shown, E.demo, box, E.win / 6.0f, &E.played) == 2;
    }
    if (E.bar != NULL) {
        static const u8 not[] = { 2, 3, 11 };
        int i;
        mk_pose(E.bar, (f32) (E.t % 200));
        mk_pose(mk_joint(E.bar, 4), 25.0f);
        mk_pose(mk_joint(E.bar, 9), E.timed ? 1.0f : 0.0f);
        for (i = 0; i < (int) ARRAY_SIZE(not); i++) {
            HSD_JObjSetFlagsAll(mk_joint(E.bar, not[i]), JOBJ_HIDDEN);
        }
    }
}

int mu_event_menu_open(int event, int first_time)
{
    static const char* const model[4] = MK_MODEL("MenMainConEv_Top");
    const int from_1p = first_time && mn_804A04F0.prev_menu == MENU_1P;
    HSD_GObjProc* proc;
    if (E.on) {   /* opened again while it still shut */
        HSD_GObj* old = E.gobj;
        gone();
        if (old != NULL) {
            HSD_GObjFree(old);
        }
    }
    if (!me_draw_open()) {
        return 0;
    }
    E.bar = mk_load(model);
    if (!me_has(E.fig)) {   /* the first visit: Fox */
        for (E.fig = 0; me_who[E.fig].character != 2; E.fig++) {
        }
    }
    if (from_1p) {
        E.into = 0;
        E.row = E.tab == TAB_CHARS ? 0 : E.rows[E.tab];
    } else {
        find(mu_tmce_event_page(), event);
    }
    F.left = F.ready = 0;
    memset(&E.played, 0, sizeof E.played);
    E.on = 1;
    E.out = E.win = E.demo = 0;
    E.at = first_time ? 0 : 60;
    E.old_tab = E.tab;
    E.tab_at = E.row_at = E.fig_at = E.since_l = E.since_r = 99;
    chosen();
    E.rest = 99;
    E.shown = here();
    me_stage_open();
    E.gobj = GObj_Create(6, 7, 0x80);
    GObj_SetupGXLink(E.gobj, me_draw, 4, 0x80);
    proc = HSD_GObj_SetupProc(E.gobj, frame, 0);
    proc->flags_3 = HSD_GObj_804D783C;
    proc = HSD_GObj_SetupProc(GObj_Create(0, 1, 0x80), think, 1);
    proc->flags_3 = HSD_GObj_804D783C;
    return 1;
}

void mu_event_menu_scene(void)   /* what it had went with the scene's memory */
{
    E.on = 0;
    E.gobj = NULL;
    E.bar = NULL;
    F.left = 0;
}

/* ---- the menu's frame: 1-P Mode > Training's own window, wider, with Event Match's score bar and character button ---- */

#define WIDER 1.42f   /* its left side goes out by this much, for a wider picture */
static f32 on_from(int t, int start, int end, int again) { return (f32) (t <= end - start ? start + t : again + (t - (end - start)) % (end - again)); }

static void dress(HSD_JObj* panel, f32 title, f32 window, f32 event)
{
    static const u8 match[] = { 77, 89, 91, 101, 104, 105 };
    int i;
    mk_pose(mk_joint(panel, 41), title);
    mk_pose(mk_joint(panel, 60), window);
    mk_pose(mk_joint(panel, 74), window);
    for (i = 0; i < (int) ARRAY_SIZE(match); i++) {
        mk_pose(mk_joint(panel, match[i]), event);
    }
}

static void widen(HSD_JObj* panel, int on)
{
    static f32 rest[3];
    static HSD_JObj* of;
    HSD_JObj *side = mk_joint(panel, 59), *a = mk_joint(panel, 63), *b = mk_joint(panel, 64);
    if (of != panel || on < 0) {
        of = panel;
        rest[0] = HSD_JObjGetTranslationX(side);
        rest[1] = HSD_JObjGetTranslationX(a);
        rest[2] = HSD_JObjGetTranslationX(b);
        return;
    }
    if (!on) {
        HSD_JObjSetTranslateX(side, rest[0]);
        HSD_JObjSetTranslateX(a, rest[1]);
        HSD_JObjSetTranslateX(b, rest[2]);
        return;
    }
    HSD_JObjSetTranslateX(side, -WIDER);   /* its right side stays where it is */
    HSD_JObjSetTranslateX(a, HSD_JObjGetTranslationX(a) * (1.0f + WIDER * 1.06f / 4.4f));
    HSD_JObjSetTranslateX(b, HSD_JObjGetTranslationX(b) * (1.0f + WIDER * 1.06f / 4.4f));
}

void mu_event_panel(HSD_JObj* panel)
{
    static int worn;
    if (E.on && mn_804A04F0.cur_menu == MENU_EVENTS) {
        const f32 in = 2000.0f + E.at;   /* its way in, 50 frames */
        if (F.left == 0) {
            widen(panel, -1);
        }
        F.left = 50;
        worn = 1;
        widen(panel, 0);
        dress(panel, E.at < 50 ? in : on_from(E.at - 50, 2100, 2199, 2120), E.at < 50 ? in : 2100.0f, (f32) (E.at < 49 ? 1400 + E.at : 1449));
        widen(panel, 1);
        hide(mk_joint(panel, 88), 1);
    } else if (F.left > 0) {
        if (mn_804A04F0.cur_menu == MENU_1P && --F.left > 0) {
            widen(panel, 0);
            dress(panel, (f32) (2099 - F.left), (f32) (2099 - F.left), (f32) (1499 - F.left));
            widen(panel, 1);
        } else {
            F.left = 0;
        }
        if (F.left == 0 && worn) {
            worn = 0;
            widen(panel, 0);
            hide(mk_joint(panel, 88), 0);
        }
    }
}
