/* Online Play > Settings and Options > Online (docs/online-settings-mockup-2026-12-24.md): the delays, Slippi's settings and
 * account, and what this port adds with YouGame's account. One set of pages with two ways in; the light, the titles and B's way
 * back follow the one taken.
 *
 * It is a menu of its own, the game's unused 0x16, whose list and pages are made of the parts of Melee's menus. Here is what the
 * buttons do; the port keeps the settings and the accounts (port/app/online_menu.cpp). SPDX-License-Identifier: GPL-2.0-or-later */
#include <math.h>
#include <stddef.h>
#include <string.h>
#include <dolphin/os.h>
#include <melee/gm/gm_1A36.h>
#include <melee/lb/lbaudio_ax.h>
#include <melee/mn/inlines.h>
#include <melee/mn/mnmain.h>
#include <melee/mn/types.h>
#include <sysdolphin/baselib/gobj.h>
#include <sysdolphin/baselib/gobjgxlink.h>
#include <sysdolphin/baselib/gobjplink.h>
#include <sysdolphin/baselib/gobjproc.h>
#include <sysdolphin/baselib/jobj.h>
#include <sysdolphin/baselib/tobj.h>
#include <mu_native.h>
#include "mu_menu_kit.h"
#include "mu_online_settings.h"

int snprintf(char* dst, __SIZE_TYPE__ size, const char* format, ...);

OsMenu O;

/* All of it belongs to a menu; a match never touches it. */
MU_EXCLUSIONS(online_settings, MU_EXCLUDE(O))

enum { ROW_OPTIONS = 6 };   /* Online's place in Options (mn/mnmain.c) */
#define host mu_online_settings_host

/* ---- the settings ---- */

int os_live(int page, u8* list)
{
    static const u8 rows[OP_SECTIONS][4] = { { MU_ONLINE_DELAY, MU_ONLINE_OFFLINE, MU_ONLINE_AUTO, MU_ONLINE_VARIABLE },
                                             { OR_ACCOUNT, MU_ONLINE_SUGGEST, MU_ONLINE_CHAT, MU_ONLINE_SPECTATORS },
                                             { MU_ONLINE_PING, MU_ONLINE_SKINS, MU_ONLINE_EARLY, OR_YOUGAME } };
    if (page < 0 || page >= OP_SECTIONS) {
        return 0;
    }
    memcpy(list, rows[page], 4);
    return 4;
}

int os_low(int row) { return row == MU_ONLINE_DELAY; }
int os_choices(int row) { return row >= MU_ONLINE_SETTINGS ? 0 : row == MU_ONLINE_DELAY ? 9 : row == MU_ONLINE_OFFLINE ? 10 : row == MU_ONLINE_CHAT ? 3 : 2; }

const char* os_word(int row, int v)
{
    static const char* const number[10] = { "OFF", "1", "2", "3", "4", "5", "6", "7", "8", "9" };
    static const char* const chat[3] = { "ON", "DIRECT", "OFF" };
    return row <= MU_ONLINE_OFFLINE ? number[v % 10] : row == MU_ONLINE_CHAT ? chat[v % 3] : row == MU_ONLINE_SKINS ? (v ? "EVERYONE'S" : "ONLY MINE") : v ? "ON" : "OFF";
}

const char* os_name(int row)
{
    static const char* const name[OR_COUNT] = { "Online delay", "Offline delay", "Auto delay", "Variable delay", "Input suggestions", "Quick chat",
                                                "Spectators", "Ping display", "Skins", "Early inputs", "Slippi account", "YouGame" };
    return name[row];
}

static const char* slippi_says(void)
{
    return O.s.slippi == MU_SLIPPI_IN ? "Logged in to Slippi." : O.s.slippi == MU_SLIPPI_LOOKING ? "Looking for Slippi Launcher's account." :
           O.s.slippi == MU_SLIPPI_NONE ? "No account found. Sign in to Slippi Launcher first." : "Uses the account signed in to Slippi Launcher.";
}

void os_yougame_says(char* to)
{
    const char* s = "Sign in to play in lobbies with your friends.";
    switch (O.s.yougame) {
    case MU_YOUGAME_IN: s = "Signed in to YouGame."; break;
    case MU_YOUGAME_CHECKING: s = "Checking your YouGame sign-in."; break;
    case MU_YOUGAME_ASKING: s = "Asking YouGame for a code."; break;
    case MU_YOUGAME_CODE: s = "Copied. YouGame's page is open in your browser."; break;
    case MU_YOUGAME_FAILED: s = O.s.message[0] != 0 ? O.s.message : "YouGame didn't answer. Press A to try again."; break;
    default: s = O.s.ran_out ? "The code ran out. Press A for a new one." : s; break;
    }
    snprintf(to, 128, "%s", s);
}

void os_say(int row, char* to)
{
    const int v = O.v[row];
    const char* s = "";
    switch (row) {
    case MU_ONLINE_DELAY: snprintf(to, 128, "In online matches, a press counts %d frame%s later.", v, v == 1 ? "" : "s"); return;
    case MU_ONLINE_OFFLINE:
        if (v > 0) {
            snprintf(to, 128, "In offline matches, a press counts %d frame%s later.", v, v == 1 ? "" : "s");
            return;
        }
        s = "In offline matches, no delay is added.";
        break;
    case MU_ONLINE_AUTO: s = v ? "Set by the ping. On Slippi: the Online delay you set." : "Every match uses the Online delay you set."; break;
    case MU_ONLINE_VARIABLE: s = v ? "1 on 1: a frame less on a good connection." : "The delay stays the same all match."; break;
    case MU_ONLINE_SUGGEST: s = v ? "Slippi players see your presses sooner." : "Slippi players see your presses with each frame."; break;
    case MU_ONLINE_CHAT: s = v == 0 ? "Quick chat in every online mode." : v == 1 ? "Quick chat in Direct only." : "No quick chat messages."; break;
    case MU_ONLINE_SPECTATORS: s = v ? "Slippi Launcher can watch and broadcast your games." : "Slippi Launcher can't watch your games."; break;
    case MU_ONLINE_PING: s = v ? "Each player's ping, at the top left of a match." : "No ping is shown in a match."; break;
    case MU_ONLINE_SKINS: s = v ? "In a room: you see the others' skins too." : "In a room: the others wear the game's own colors."; break;
    case MU_ONLINE_EARLY: s = v ? "Players on this build see your presses sooner." : "Players on this build see them with each frame."; break;
    case OR_ACCOUNT: s = slippi_says(); break;
    case OR_YOUGAME: os_yougame_says(to); return;
    }
    snprintf(to, 128, "%s", s);
}

/* As a match picks it (runtime/hle/slippi_online.cpp, chosen_delay). */
int os_auto(void)
{
    const int n = (int) (O.ping / 4.0f / 16.683f + 0.5f);
    return n < 2 ? 2 : n > 4 ? 4 : n;
}
int os_used(void) { return O.v[MU_ONLINE_AUTO] ? os_auto() : O.v[MU_ONLINE_DELAY]; }

static void set(int row, int v, int way)
{
    if (v == O.v[row]) {
        return;
    }
    O.old[row] = O.v[row];
    O.v[row] = v;
    O.k[row] = 0;
    O.way[row] = way;
    host(MU_ONLINE_OP_SET, row, v, NULL);
}

/* ---- heard ---- */

static void nothing_there(void)   /* a shake of the head */
{
    O.no = 0;
    lbAudioAx_80024030(3);
}

static void accounts(void)
{
    const int before = O.s.yougame;
    host(MU_ONLINE_OP_STATUS, 0, 0, &O.s);
    if (O.s.yougame != before) {
        O.yougame_at = 0;
    }
    if (O.s.slippi != O.slippi_now) {   /* Online Play's rows go by it */
        O.slippi_now = O.s.slippi;
        mu_slippi_fetch_app_state();
    }
}

static void tick(void)
{
    int i;
    O.t++;
    O.at++;
    O.out_at++;
    O.no++;
    O.on_at++;
    O.tapped++;
    O.pressed++;
    O.ask_at++;
    O.yougame_at++;
    O.cool -= O.cool > 0;
    for (i = 0; i < OP_SECTIONS; i++) {
        O.since[i]++;
    }
    for (i = 0; i < OR_COUNT; i++) {
        O.k[i]++;
    }
    accounts();
    os_stage_step();
}

/* ---- what the buttons do ---- */

static void open_page(int page, int back)
{
    int i;
    O.out = O.page;
    O.out_at = 0;
    O.page = page;
    O.at = 0;
    O.cool = 5;
    O.back = back;
    O.on_at = O.tapped = 99;
    O.grab = -1;
    for (i = 0; i < OP_SECTIONS; i++) {
        O.since[i] = 999;
    }
    memset(O.has, 0, sizeof O.has);
}

static void go_to(int row)
{
    if (row != O.row) {
        sfxMove();
        O.row = row;
        O.on_at = 0;
        O.no = 99;
    }
}

static int toward(int row, int dx, int dy)   /* the nearest that way, or round the ends: as Video's and Controllers' */
{
    const int a = dx ? 0 : 1, o = 1 - a, s = dx ? dx : dy;
    const f32* me = O.box[row];
    f32 best = 1e9f, far = 1e9f;
    int i, to = -1, round = -1;
    u8 l[OR_COUNT];
    const int n = os_live(O.page, l);
    for (i = 0; i < n; i++) {
        const f32* b = O.box[l[i]];
        f32 along, off, side, past;
        if (l[i] == row || !O.has[l[i]]) {
            continue;
        }
        along = (b[2 * a] + b[2 * a + 1] - me[2 * a] - me[2 * a + 1]) * 0.5f * s;
        off = fabsf(b[2 * o] + b[2 * o + 1] - me[2 * o] - me[2 * o + 1]) * 0.5f;
        side = (b[2 * o] > me[2 * o] ? b[2 * o] : me[2 * o]) - (b[2 * o + 1] < me[2 * o + 1] ? b[2 * o + 1] : me[2 * o + 1]);
        side = side < 0.0f ? 0.0f : side;
        past = s > 0 ? b[2 * a] - me[2 * a + 1] : me[2 * a] - b[2 * a + 1];
        if (past > -0.6f) {
            if (along + side * 3.0f + off * 0.3f < best) {
                best = along + side * 3.0f + off * 0.3f;
                to = l[i];
            }
        } else if (along < -1.0f && side < 0.2f && along + off * 0.3f < far) {
            far = along + off * 0.3f;
            round = l[i];
        }
    }
    return to >= 0 ? to : round >= 0 ? round : row;
}

static void leave_yougame(void)   /* a code nobody approved is dropped */
{
    if (O.s.yougame == MU_YOUGAME_ASKING || O.s.yougame == MU_YOUGAME_CODE) {
        host(MU_ONLINE_OP_CANCEL, 0, 0, NULL);
    }
    open_page(OP_RECOMP, 1);
    O.row = OR_YOUGAME;
}

static void ask(int what)
{
    O.ask = what;
    O.ask_at = 0;
    O.yes = 0;
}

static void account_pressed(int row)
{
    const int in = row == OR_ACCOUNT ? O.s.slippi == MU_SLIPPI_IN : O.s.yougame == MU_YOUGAME_IN;
    if (row == OR_ACCOUNT ? O.s.slippi == MU_SLIPPI_LOOKING : O.s.yougame == MU_YOUGAME_CHECKING) {
        nothing_there();   /* it is being looked up */
        return;
    }
    sfxForward();
    O.tapped = 0;
    if (in) {
        ask(row == OR_ACCOUNT ? ASK_SLIPPI : ASK_YOUGAME);
    } else if (row == OR_ACCOUNT) {
        host(MU_ONLINE_OP_LOG_IN, 0, 0, NULL);
    } else if (O.page == OP_YOUGAME && (O.s.yougame == MU_YOUGAME_ASKING || O.s.yougame == MU_YOUGAME_CODE)) {
        host(MU_ONLINE_OP_CANCEL, 0, 0, NULL);
    } else {
        if (O.page != OP_YOUGAME) {
            open_page(OP_YOUGAME, 0);
        }
        host(MU_ONLINE_OP_SIGN_IN, 0, 0, NULL);
    }
}

static void asked(unsigned int e, int dx)
{
    if (O.ask_at < 10) {
        return;
    }
    if (dx != 0 && O.yes != (dx > 0)) {
        sfxMove();
        O.yes = dx > 0;
    } else if (e & MenuInput_Back) {
        sfxBack();
        O.ask = ASK_NONE;
    } else if (e & (MenuInput_AButton | MenuInput_StartButton)) {
        if (O.yes) {
            sfxForward();
            host(O.ask == ASK_SLIPPI ? MU_ONLINE_OP_LOG_OUT : MU_ONLINE_OP_SIGN_OUT, 0, 0, NULL);
        } else {
            sfxBack();
        }
        O.ask = ASK_NONE;
    }
}

static void held(unsigned int e, int by, int yes)   /* a setting with more than two values, while it is held */
{
    const int row = O.grab, low = os_low(row), v = O.v[row] + by;
    if (yes) {
        sfxForward();
        O.grab = -1;
    } else if (e & MenuInput_Back) {
        sfxBack();
        set(row, O.was, O.was < O.v[row] ? -1 : 1);
        O.grab = -1;
    } else if (by != 0) {
        if (v < low || v >= low + os_choices(row)) {
            nothing_there();
        } else {
            sfxMove();
            set(row, v, by);
        }
    }
}

static void trying(unsigned int e, int dx)   /* the whole screen: A is only ever a press to watch */
{
    int i, b = 0;
    for (i = 0; i < 4; i++) {
        b |= (gm_GetButtonsPressed((u8) i) & 0x200) != 0;
    }
    O.leave = b && O.at > 20 ? O.leave + 1 : 0;
    if (O.leave > 60) {
        sfxBack();
        O.full = O.leave = 0;
        O.at = 20;
        O.cool = 14;
        return;
    }
    if (e & MenuInput_AButton && O.at > 10) {
        O.pressed = 0;
    }
    if (dx != 0 && O.ping + dx * 10 >= 0 && O.ping + dx * 10 <= 300) {
        sfxMove();
        O.ping += dx * 10;
    }
}

static void section_input(unsigned int e, int dx, int dy, int yes)
{
    u8 l[OR_COUNT];
    int i, n, at = 0;
    if (O.at < 16) {
        return;
    }
    if (O.ask != ASK_NONE) {
        asked(e, dx);
        return;
    }
    if (O.about) {
        if (e & (MenuInput_Back | MenuInput_XButton)) {
            sfxBack();
            O.about = 0;
        } else if ((dx || dy) && O.page != OP_YOUGAME) {
            n = os_live(O.page, l);
            for (i = 0; i < n; i++) {
                at = l[i] == O.row ? i : at;
            }
            go_to(l[(at + (dx ? dx : -dy) + n) % n]);
        }
        return;
    }
    if (O.grab >= 0) {
        held(e, dx ? dx : dy, yes);
        return;
    }
    if (e & MenuInput_Back) {
        sfxBack();
        if (O.page == OP_YOUGAME) {
            leave_yougame();
        } else {
            open_page(OP_LIST, 1);
        }
    } else if (e & MenuInput_XButton) {
        sfxForward();
        O.about = 1;
    } else if (O.page == OP_YOUGAME) {
        if (yes) {
            account_pressed(OR_YOUGAME);
        }
    } else if (e & MenuInput_YButton) {
        if (O.page == OP_DELAY) {
            sfxForward();
            O.full = 1;
            O.at = O.leave = 0;
            O.pressed = 999;
        }
    } else if (dx || dy) {
        go_to(toward(O.row, dx, dy));
    } else if (yes) {
        if (O.row >= MU_ONLINE_SETTINGS) {
            account_pressed(O.row);
        } else if (os_choices(O.row) == 2) {
            sfxForward();
            set(O.row, !O.v[O.row], O.v[O.row] ? -1 : 1);
        } else {
            sfxForward();
            O.was = O.v[O.row];
            O.grab = O.row;
            O.k[O.row] = 999;
        }
    }
}

static void input(HSD_GObj* gobj)
{
    unsigned int e;
    int dx, dy, yes;
    (void) gobj;
    if (!O.on || O.page == OP_GONE) {
        return;
    }
    tick();
    e = (unsigned int) Menu_GetAllInputs();
    dx = e & MenuInput_Left ? -1 : e & MenuInput_Right ? 1 : 0;
    dy = dx ? 0 : e & MenuInput_Up ? 1 : e & MenuInput_Down ? -1 : 0;
    yes = (e & (MenuInput_AButton | MenuInput_StartButton)) != 0;
    if (O.full) {
        trying(e, dx);
        return;
    }
    if (O.cool > 0) {
        return;
    }
    if (O.page != OP_LIST) {
        section_input(e, dx, dy, yes);
        return;
    }
    if (e & MenuInput_Back) {
        sfxBack();
        open_page(OP_GONE, 0);
        O.panel_left = 50;
        host(MU_ONLINE_OP_CLOSE, 0, 0, NULL);
        mn_804A04F0.entering_menu = 0;
        if (O.mint) {
            mn_80229894(MENU_KIND_8, (u16) mu_slippi_settings_row(), 3);   /* this GObj ends there */
        } else {
            mn_80229894(MENU_KIND_SETTINGS, ROW_OPTIONS, 3);
        }
        return;
    }
    if (O.at < 20) {
        return;
    }
    if (dy) {
        sfxMove();
        O.since[O.sec] = 0;
        O.sec = (O.sec + (dy > 0 ? OP_SECTIONS - 1 : 1)) % OP_SECTIONS;
        O.since[O.sec] = 0;
    } else if (yes) {
        u8 l[OR_COUNT];
        sfxForward();
        os_live(O.sec, l);
        open_page(O.sec, 0);
        O.row = l[0];
        O.on_at = 0;
    }
}

/* ---- with the game's menus ---- */

int mu_online_settings_on(void)
{
    static s8 known, there;
    if (there == 0) {
        static MuOnlineStatus s;
        there = host(MU_ONLINE_OP_STATUS, 0, 0, &s) ? 1 : -1;
    }
    if (known == 0 && there > 0) {
        if (mn_804D6BB8 == NULL) {
            return 1;   /* Online Play's rows are counted before the menu's file is read; its pictures are looked at after */
        }
        known = mk_letters() && os_words() ? 1 : -1;
    }
    return known > 0;
}

struct HSD_ImageDesc* mu_online_settings_preview(const HSD_TObj* window)
{
    const DISC_PTR(struct HSD_ImageDesc)* pic = (const void*) window->imagetbl;
    return pic != NULL && mu_online_settings_on() ? os_next(3, DP(pic[6])) : NULL;
}

struct HSD_ImageDesc* mu_online_settings_label(int settings) { return mu_online_settings_on() ? os_label(settings ? OW_SETTINGS : OW_ONLINE) : NULL; }
int mu_online_settings_mint(void) { return O.mint; }

static void models_gone(void)
{
    HSD_JObj** const all[9] = { &O.plates, &O.cursor, &O.rule, &O.digits, &O.box_model, &O.key, &O.warning, &O.no_key, &O.yes_key };
    int i;
    for (i = 0; i < 9; i++) {
        if (*all[i] != NULL) {
            HSD_JObjRemoveAll(*all[i]);
        }
        *all[i] = NULL;
    }
    os_stage_close();
}

static void closing(HSD_GObj* gobj)   /* the list goes, over the menu coming back */
{
    if (!O.on || O.page != OP_GONE) {
        return;
    }
    O.t++;
    if (++O.out_at >= 20) {
        O.on = 0;
        models_gone();
        O.gobj = NULL;
        HSD_GObjFree(gobj);
    }
}

int mu_online_settings_open(int from_online)
{
    static const char* const plates[4] = MK_MODEL("MenMainConTop_Top");
    static const char* const cursor[4] = MK_MODEL("MenMainCursor_Top");
    static const char* const rule[4] = MK_MODEL("MenMainCursorRl_Top");
    static const char* const digits[4] = MK_MODEL("MenMainNmRl_Top");
    static const char* const name[4] = MK_MODEL("MenMainConEtNw_Top");
    static const char* const warning[4] = MK_MODEL("MenMainWarCmn_Top");
    static int failed;
    int i;
    if (failed || !mu_online_settings_on()) {
        return 0;
    }
    if (O.on) {   /* back in before the last visit had gone */
        O.on = 0;
        models_gone();
        if (O.gobj != NULL) {
            HSD_GObjFree(O.gobj);
        }
    }
    memset(&O, 0, sizeof O);
    O.plates = mk_load(plates);
    O.cursor = mk_load(cursor);
    O.rule = mk_load(rule);
    O.digits = mk_load(digits);
    O.box_model = mk_load(name);
    O.key = mk_load(name);
    O.warning = mk_load(warning);
    O.no_key = mk_load(warning);
    O.yes_key = mk_load(warning);
    if (O.plates == NULL || O.cursor == NULL || O.rule == NULL || O.digits == NULL || O.box_model == NULL || O.key == NULL || O.warning == NULL ||
        O.no_key == NULL || O.yes_key == NULL) {
        failed = 1;
        OSReport("online settings: this disc's models aren't the ones expected\n");
        models_gone();
        return 0;
    }
    host(MU_ONLINE_OP_OPEN, 0, 0, NULL);
    os_stage_open();
    O.mint = from_online;
    O.page = OP_LIST;
    O.out = OP_GONE;
    O.no = O.on_at = O.out_at = O.tapped = O.yougame_at = 99;
    O.pressed = 999;
    O.ping = 60;
    O.grab = -1;
    for (i = 0; i < OP_SECTIONS; i++) {
        O.since[i] = 999;
    }
    for (i = 0; i < OR_COUNT; i++) {
        O.k[i] = 999;
        O.v[i] = i < MU_ONLINE_SETTINGS ? host(MU_ONLINE_OP_GET, i, 0, NULL) : 0;
    }
    host(MU_ONLINE_OP_STATUS, 0, 0, &O.s);
    O.slippi_now = O.s.slippi;
    O.on = 1;
    mn_804D6BC8.cooldown = 5;
    mn_804A04F0.entering_menu = 1;
    mn_804A04F0.prev_menu = mn_804A04F0.cur_menu;
    mn_804A04F0.cur_menu = MENU_KIND_22;
    mn_804A04F0.hovered_selection = 0;
    O.gobj = GObj_Create(6, 7, 0x80);
    GObj_SetupGXLink(O.gobj, os_draw, 4, 0x80);
    HSD_GObj_SetupProc(O.gobj, closing, 0)->flags_3 = HSD_GObj_804D783C;
    HSD_GObj_SetupProc(GObj_Create(0, 1, 0x80), input, 0)->flags_3 = HSD_GObj_804D783C;
    return 1;
}

void mu_online_settings_panel(HSD_JObj* panel)
{
    if (O.on && mn_804A04F0.cur_menu == MENU_KIND_22) {
        os_panel(panel);
    } else if (O.panel_left > 0) {   /* the window shut and opened again as the menu it came from is back */
        if (mn_804A04F0.cur_menu == (O.mint ? MENU_KIND_8 : MENU_KIND_SETTINGS) && --O.panel_left > 0) {
            O.at = 50 - O.panel_left;
            os_panel(panel);
        } else {
            O.panel_left = 0;
            os_panel_back(panel);
        }
    }
}
