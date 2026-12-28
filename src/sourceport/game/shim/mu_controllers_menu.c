/* Options > Rumble as Controllers (docs/controllers-menu-mockup-2026-12-24.md): which controller plays as which port, what each
 * button does, a Phob's calibration, Melee's Rumble, and the shortcuts.
 *
 * All of it is inside the game's Rumble menu (menu 0x13, mn/mnvibration.c): a list of five on Melee's plates comes up where its
 * screen did, and that screen, unchanged, is behind the list's fourth entry. Here is what the buttons do; the port keeps the
 * settings and hears the controllers (port/app/controllers_menu.cpp). Without the port's, or with a disc whose pictures aren't
 * the ones expected, Rumble is the game's alone. SPDX-License-Identifier: GPL-2.0-or-later */
#include <math.h>
#include <stddef.h>
#include <string.h>
#include <dolphin/os.h>
#include <melee/gm/gm_1A36.h>
#include <melee/lb/lbaudio_ax.h>
#include <melee/mn/inlines.h>
#include <melee/mn/mnmain.h>
#include <melee/mn/mnvibration.h>
#include <melee/mn/types.h>
#include <sysdolphin/baselib/gobj.h>
#include <sysdolphin/baselib/gobjgxlink.h>
#include <sysdolphin/baselib/gobjplink.h>
#include <sysdolphin/baselib/gobjproc.h>
#include <sysdolphin/baselib/jobj.h>
#include <mu_native.h>
#include "mu_controllers.h"
#include "mu_menu_kit.h"

int snprintf(char* dst, __SIZE_TYPE__ size, const char* format, ...);

McMenu C;

/* All of it belongs to a menu; a match never touches it. */
MU_EXCLUSIONS(controllers_menu, MU_EXCLUDE(C))

enum { MENU_RUMBLE = 0x13, MENU_OPTIONS = 4, KEYS_MASK = 0x1F7F, NO_PORT = 4 };
#define ask_host mu_controllers_host

/* ---- what there is ---- */

int mc_here(int ctl) { return ctl != 0 && (C.s.here >> ctl & 1); }
int mc_dev(void) { return C.ports[C.port]; }
int mc_pads(void) { return mc_dev() != 0 && C.d.own; }
int mc_travels(int a) { return C.d.travels[a]; }

int mc_page(void)
{
    return mc_kind(mc_dev()) == MU_CTL_KEYBOARD ? PG_KEYS : mc_pads() ? C.lists : PG_BUTTONS;
}

static int act_of(int row) { return row >= R_ACT0 && row < R_ACT0 + MU_CTL_ACTIONS ? row - R_ACT0 : -1; }
int mc_deep(int row) { return act_of(row) >= 0 && C.page == S_MAPPING && mc_pads() && C.lists == PG_BUTTONS && mc_travels(act_of(row)); }

int mc_next_port(void)
{
    int i;
    for (i = 0; i < 4; i++) {
        if (C.ports[i] == 0) {
            return i;
        }
    }
    return -1;
}

static int port_of(int ctl)
{
    int i;
    for (i = 0; i < 4 && ctl != 0; i++) {
        if (C.ports[i] == ctl) {
            return i;
        }
    }
    return -1;
}

static const struct { u8 row, id, lo, hi; } numbers[] = {
    { R_SDEAD, MU_CTL_SDEAD, 0, 50 }, { R_SRANGE, MU_CTL_SRANGE, 50, 100 }, { R_CDEAD, MU_CTL_CDEAD, 0, 50 }, { R_CRANGE, MU_CTL_CRANGE, 50, 100 },
    { R_PUSH, MU_CTL_PUSH, 5, 95 }, { R_LSTART, MU_CTL_LSTART, 0, 60 }, { R_LCLICK, MU_CTL_LCLICK, 10, 100 }, { R_LTOP, MU_CTL_LTOP, 20, 100 },
    { R_LDEP, MU_CTL_LDEP, 20, 99 }, { R_RSTART, MU_CTL_RSTART, 0, 60 }, { R_RCLICK, MU_CTL_RCLICK, 10, 100 }, { R_RTOP, MU_CTL_RTOP, 20, 100 },
    { R_RDEP, MU_CTL_RDEP, 20, 99 }, { R_LEVEL, MU_CTL_DEPTH, 5, 100 },
};
static int number_at(int row)
{
    int i;
    for (i = 0; i < (int) (sizeof numbers / sizeof numbers[0]); i++) {
        if (numbers[i].row == row) {
            return i;
        }
    }
    return -1;
}

int mc_value(int row)
{
    const int n = number_at(row), act = act_of(C.row);
    return row == R_LEVEL ? act >= 0 ? C.d.depth[act] : 0 : n >= 0 ? C.d.value[numbers[n].id] : 0;
}

int mc_live(int sec, u8* list)
{
    static const u8 buttons[] = { MU_CTL_LA, MU_CTL_L, MU_CTL_START, MU_CTL_DU, MU_CTL_DL, MU_CTL_DR, MU_CTL_DD, MU_CTL_RA, MU_CTL_R, MU_CTL_Z, MU_CTL_Y, MU_CTL_X, MU_CTL_A, MU_CTL_B };
    static const u8 ways[] = { MU_CTL_SU, MU_CTL_SL, MU_CTL_SR, MU_CTL_SD, MU_CTL_MODX, MU_CTL_MODY, MU_CTL_CU, MU_CTL_CL, MU_CTL_CR, MU_CTL_CD, MU_CTL_LIGHT, MU_CTL_MID };
    static const u8 stick_rows[] = { R_LISTS, R_ACT(MU_CTL_STICKMOD), R_SDEAD, R_SRANGE, R_SROUND, R_CDEAD, R_CRANGE, R_CROUND, R_PUSH, R_RESET };
    int n = 0, i;
#define ADD(r) (list[n++] = (u8) (r))
    if (sec == S_PORTS) {
        for (i = 0; i < 4; i++) {
            ADD(R_PORT0 + i);
        }
        for (i = 0; i < C.n_loose && C.hold; i++) {
            ADD(R_LOOSE0 + i);
        }
        ADD(R_BACK);
    } else if (sec == S_MAPPING && mc_dev() != 0) {
        const int page = mc_page(), pads = mc_pads();
        for (i = 0; i < (int) sizeof buttons; i++) {
            const int a = buttons[i], light = a == MU_CTL_LA || a == MU_CTL_RA, trigger = light || a == MU_CTL_L || a == MU_CTL_R;
            if (page == PG_BUTTONS ? !(pads && trigger) : page == PG_KEYS ? !light : page == PG_TRIGGERS && trigger) {
                ADD(R_ACT(a));
            }
        }
        for (i = 0; i < (int) sizeof ways; i++) {
            if (page == PG_KEYS || (page == PG_STICKS && ways[i] <= MU_CTL_SR)) {
                ADD(R_ACT(ways[i]));
            }
        }
        if (page == PG_STICKS) {
            for (i = 0; i < (int) sizeof stick_rows; i++) {
                ADD(stick_rows[i]);
            }
            return n;
        }
        if (pads) {
            ADD(R_LISTS);
        }
        if (page == PG_TRIGGERS) {
            ADD(R_LSTART);
            ADD(R_LCLICK);
            ADD(mc_travels(MU_CTL_LA) ? R_LTOP : R_LDEP);
            ADD(R_RSTART);
            ADD(R_RCLICK);
            ADD(mc_travels(MU_CTL_RA) ? R_RTOP : R_RDEP);
        }
        ADD(R_RESET);
    } else if (sec == S_PHOB) {
        static const u8 pages[5][11] = {
            { R_GOL, R_GOA, R_PS(PS_TOURN), R_GOR, R_PS(PS_REMAP), R_GOC, R_PS(PS_SAFE), R_PS(PS_RUMBLE), R_PS(PS_AUTO), R_GOM, 0 },
            { R_PS(PS_SX), R_PS(PS_SY), R_PS(PS_WX), R_PS(PS_WY), R_PS(PS_MX), R_PS(PS_MY), R_PS(PS_CARD), R_PS(PS_SCALE), R_ACAL, R_PS(PS_SHOWA), 0 },
            { R_PS(PS_CMX), R_PS(PS_CMY), R_PS(PS_CWX), R_PS(PS_CWY), R_PS(PS_CCARD), R_PS(PS_CSCALE), R_CCAL, R_PS(PS_SHOWC), 0 },
            { R_PS(PS_LM), R_PS(PS_RM), R_PS(PS_LO), R_PS(PS_RO), R_PS(PS_SHOWT), 0 },
            { R_PS(PS_RAW), R_PS(PS_UNMAP), R_PS(PS_VERSION), R_PS(PS_SOFT), R_PS(PS_HARD), 0 } };
        for (i = 0; pages[C.phob][i] != 0; i++) {
            ADD(pages[C.phob][i]);
        }
    } else if (sec == S_SHORTCUTS) {
        ADD(R_MENU);
        ADD(R_CLIP);
        ADD(R_MENUKEYS);
        ADD(R_CLIPKEYS);
    }
    return n;
}

static int first_row(int sec)
{
    u8 l[R_COUNT];
    return sec == S_SHORTCUTS ? R_MENUKEYS : sec == S_PHOB && C.phob == PH_MAIN ? R_GOA : mc_live(sec, l) > 0 ? l[0] : R_RESET;
}

int mc_shown(int row)
{
    u8 l[R_COUNT];
    int i, n = mc_live(C.sec, l);
    for (i = 0; i < n; i++) {
        if (l[i] == row) {
            return 1;
        }
    }
    return 0;
}

/* ---- said and heard ---- */

static void nothing_there(void)   /* a shake of the head */
{
    C.no = 0;
    lbAudioAx_80024030(3);
}

void mc_tell(int bad, const char* a, const char* b)
{
    snprintf(C.told[0], sizeof C.told[0], "%s", a);
    snprintf(C.told[1], sizeof C.told[1], "%s", b);
    C.told_at = 0;
    C.bad = bad;
    if (bad) {
        nothing_there();
    }
}

static void changed(int row, int way)
{
    C.r[row].k = 0;
    C.r[row].way = way;
}

static void device_again(void)
{
    if (mc_dev() == 0 || !ask_host(MU_CTL_OP_DEVICE, mc_dev(), 0, &C.d)) {
        memset(&C.d, 0, sizeof C.d);
    }
}

static void fresh(void)   /* the page is about another controller, or its own is another now */
{
    ask_host(MU_CTL_OP_FOCUS, mc_dev(), 0, NULL);
    device_again();
    if (C.page == S_MAPPING && !mc_shown(C.row)) {
        C.row = first_row(S_MAPPING);
    }
}

static void about_this_one(void)   /* which controller the page is about */
{
    char s[64];
    snprintf(s, sizeof s, "%s, port %d.", mc_name(mc_dev()), C.port + 1);
    mc_tell(0, s, "For another one, press a button on it.");
}

static void on_shelf(void)   /* what is in no port, in the order it came */
{
    int i;
    C.n_loose = 0;
    for (i = 0; i < C.orders && C.n_loose < 6; i++) {
        if (port_of(C.order[i]) < 0) {
            C.loose[C.n_loose++] = C.order[i];
        }
    }
}

static int shelf_row(int ctl)
{
    int i;
    for (i = 0; i < C.n_loose; i++) {
        if (C.loose[i] == ctl) {
            return R_LOOSE0 + i;
        }
    }
    return -1;
}

/* ---- a controller carried from place to place: what stood where it is put goes to where it came from ---- */

static void pick(int ctl, int from, int ask)
{
    C.hold = ctl;
    C.h_from = C.h_at = from;
    C.h_col = -1;
    C.h_ask = ask;
    C.h_row = C.row;
    memcpy(C.h_base, C.ports, sizeof C.h_base);
    ask_host(MU_CTL_OP_CARRY, 1, 0, NULL);
    if (ask) {   /* it plays nowhere yet: the game does not read it */
        ask_host(MU_CTL_OP_FOCUS, ctl, 0, NULL);
        C.h_wait = 3;
    }
}

static unsigned int asker(void)   /* what the controller that asks for a port presses, as the menu's inputs */
{
    const MuControllerPad* p = &C.s.focus;
    const unsigned int now = (p->sx < -45 || (p->button & 1) ? MenuInput_Left : 0) | (p->sx > 45 || (p->button & 2) ? MenuInput_Right : 0) |
        (p->sy < -45 || (p->button & 4) ? MenuInput_Down : 0) | (p->sy > 45 || (p->button & 8) ? MenuInput_Up : 0) |
        (p->button & 0x100 ? MenuInput_AButton : 0) | (p->button & 0x200 ? MenuInput_Back : 0) | (p->button & 0x1000 ? MenuInput_StartButton : 0);
    const unsigned int fresh_ones = now & ~C.h_was;
    C.h_was = now;
    if (C.h_wait > 0) {   /* the press that asked */
        C.h_wait--;
        return 0;
    }
    return fresh_ones;
}

static void carry(int at)
{
    if (at < 0 || at > NO_PORT) {
        nothing_there();
        return;
    }
    sfxMove();
    C.h_at = at;
    memcpy(C.ports, C.h_base, sizeof C.ports);
    if (C.h_from < NO_PORT) {
        C.ports[C.h_from] = at < NO_PORT ? C.h_base[at] : 0;
    }
    if (at < NO_PORT) {
        C.h_col = at;
        C.ports[at] = C.hold;
    }
    on_shelf();
    C.row = at < NO_PORT ? R_PORT0 + at : shelf_row(C.hold);
    C.row = C.row < 0 ? C.h_row : C.row;
    C.on_at = 0;
}

static void put_back(void)
{
    memcpy(C.ports, C.h_base, sizeof C.ports);
    C.hold = 0;
    on_shelf();
    C.row = C.h_row;
    C.r[C.row].k = 5;
    ask_host(MU_CTL_OP_CARRY, 0, 0, NULL);
}

static void put_down(void)
{
    const int d = C.hold, at = C.h_at, was = C.h_ask ? C.h_base[at & 3] : 0;
    if (C.h_ask && at == NO_PORT) {
        nothing_there();
        return;
    }
    sfxForward();
    ask_host(MU_CTL_OP_SEAT, d, at, NULL);
    ask_host(MU_CTL_OP_CARRY, 0, 0, NULL);
    C.hold = 0;
    if (C.h_ask) {
        C.me = d;
        C.cool = 8;   /* the game reads it from now on, and this same press first */
    }
    if (at < NO_PORT) {
        C.r[R_PORT0 + at].k = 0;
    }
    if (C.h_from < NO_PORT) {
        if (C.h_from != at) {
            C.r[R_PORT0 + C.h_from].k = 0;
        }
        C.row = at < NO_PORT ? C.row : R_PORT0 + C.h_from;
    }
    if (was != 0) {
        char a[64], b[64];
        snprintf(a, sizeof a, "%s: port %d.", mc_name(d), at + 1);
        snprintf(b, sizeof b, "%s: not in use now.", mc_name(was));
        mc_tell(0, a, b);
    }
}

static void carrying(int dx, int dy)
{
    if (C.h_at == NO_PORT) {
        if (C.h_ask && dx) {
            carry(dx < 0 ? 0 : 3);
        } else if (dy > 0) {
            const int next = mc_next_port();
            carry(C.h_col >= 0 ? C.h_col : next >= 0 ? next : 0);
        } else {
            nothing_there();
        }
    } else if (dx) {
        carry(C.h_at + dx > 3 ? -1 : C.h_at + dx);
    } else if (dy < 0) {
        carry(NO_PORT);
    } else {
        nothing_there();
    }
}

/* ---- every frame ---- */

static void plugged_in(void)
{
    int i, k, n = 0;
    for (i = 0; i < C.orders; i++) {
        if (mc_here(C.order[i])) {
            C.order[n++] = C.order[i];
        }
    }
    C.orders = n;
    for (k = 4; k < MU_CTL_KINDS * 4; k++) {
        for (i = 0; i < C.orders && C.order[i] != k; i++) {
        }
        if (mc_here(k) && i == C.orders && C.orders < 28) {
            C.order[C.orders++] = k;
        }
    }
}

static void seats(int pressed)   /* the port gives them out (port/runtime/host/port_seats.h); here it is said */
{
    int i, moved = 0;
    if (C.hold) {
        if (!mc_here(C.hold)) {   /* unplugged in your hands */
            put_back();
        }
        return;
    }
    for (i = 0; i < 4; i++) {
        const int d = C.s.port[i], was = C.ports[i];
        if (d == was) {
            continue;
        }
        C.ports[i] = d;
        C.r[R_PORT0 + i].k = 0;
        moved = 1;
        if (d != 0 && C.page != P_LIST) {
            char s[64];
            const int by_itself = mc_kind(d) == MU_CTL_GC && !(pressed && C.s.last == d);
            snprintf(s, sizeof s, "%s: port %d.", mc_name(d), i + 1);
            mc_tell(0, s, by_itself ? "It took the free port by itself." : mc_next_port() >= 0 ? "The next one takes the next free port." : "All four ports are taken now.");
        }
    }
    on_shelf();
    if (moved && C.hear) {   /* the Phob listened to may be gone */
        C.hear = 0;
        ask_host(MU_CTL_OP_QUIET, 0, 0, NULL);
    }
    if (moved && (C.page == S_MAPPING || C.page == S_PHOB) && !C.cal) {
        if (C.cap >= 0 || C.round >= 0) {   /* its controller may be gone */
            ask_host(MU_CTL_OP_CAPTURE, 0, 0, NULL);
            ask_host(MU_CTL_OP_ROUND, 0, MU_CTL_DROP, NULL);
            C.cap = C.round = -1;
        }
        C.grab = -1;
        C.ask = 0;
        fresh();
    }
}

static void listening(void)
{
    const int act = C.cap, row = R_ACT(act);
    char s[64];
    C.cap_at++;
    if (C.s.capture == MU_CTL_PLACED) {
        const int o = C.s.other;
        C.cap = -1;
        C.cool = 8;
        changed(row, 0);
        device_again();
        C.told_at = 999;
        sfxForward();
        if (o >= 0 && o < MU_CTL_ACTIONS) {
            changed(R_ACT(o), 0);
            snprintf(s, sizeof s, "%s and %s traded places.", mc_label(act), mc_label(o));
            mc_tell(0, s, "One button does one thing.");
        }
        if (act == MU_CTL_LA || act == MU_CTL_RA) {
            changed(R_ACT(act == MU_CTL_LA ? MU_CTL_L : MU_CTL_R), 0);
        }
    } else if (C.s.capture == MU_CTL_REFUSED) {
        C.cap = -1;
        C.cool = 8;
        snprintf(s, sizeof s, "%s has that button already.", mc_label(C.s.other));
        mc_tell(1, s, "A light press needs a button of its own.");
    } else if (C.s.capture == MU_CTL_CANCELLED || C.cap_at >= LISTEN) {
        ask_host(MU_CTL_OP_CAPTURE, 0, 0, NULL);
        C.cap = -1;
        C.cool = 8;
        nothing_there();
    }
}

static int held_keys(void)
{
    int i, all = 0;
    for (i = 0; i < 4; i++) {
        all |= C.s.pad[i].button;
    }
    return all & KEYS_MASK;
}

static void recording(void)
{
    const int now = held_keys(), menu = C.rec == R_MENUKEYS;
    C.rec_t++;
    if (C.rec_t > 12 && now != 0) {
        if (now & ~C.peak) {
            sfxMove();
        }
        C.peak |= now;
        C.rec_last = C.rec_t;
    }
    if (C.peak != 0 && now == 0 && C.rec_t - C.rec_last > 2) {
        const int row = C.rec, one = (C.peak & (C.peak - 1)) == 0;
        C.rec = -1;
        C.cool = 8;
        ask_host(MU_CTL_OP_QUIET, 0, 0, NULL);
        if (menu && one && !(C.peak & 0xF)) {
            mc_tell(1, "One button the game uses would open it always.", "Hold two, or use a D-pad direction.");
            return;
        }
        sfxForward();
        ask_host(MU_CTL_OP_OPTION, menu ? MU_CTL_MENU_BUTTONS : MU_CTL_CLIP_BUTTONS, C.peak, NULL);
        ask_host(MU_CTL_OP_OPTION, menu ? MU_CTL_MENU : MU_CTL_CLIP, 1, NULL);
        changed(row, 0);
        changed(menu ? R_MENU : R_CLIP, 1);
    } else if (C.peak == 0 && C.rec_t >= LISTEN) {
        C.rec = -1;
        C.cool = 8;
        ask_host(MU_CTL_OP_QUIET, 0, 0, NULL);
        nothing_there();
    }
}

static void set_number(int row, int v)
{
    const int n = number_at(row), act = act_of(C.row);
    int io = v;
    if (n >= 0) {
        ask_host(MU_CTL_OP_SET, mc_dev(), row == R_LEVEL ? MU_CTL_DEPTH + act : numbers[n].id, &io);
        device_again();
    }
}

/* On Mapping and Phob only the controller the page is about counts while something is asked, held or measured. */
static int its_own(int port) { return (C.page != S_MAPPING && C.page != S_PHOB) || port == C.port; }

static void turning(void)   /* a value held: the stick moves it, faster the longer it is held */
{
    const int n = number_at(C.grab), room = numbers[n].hi - numbers[n].lo + 1;
    int i, way = 0, v, step;
    for (i = 0; i < 4 && way == 0; i++) {
        const MuControllerPad* p = &C.s.pad[i];
        if (!its_own(i)) {
            continue;
        }
        way = p->sx > 45 || (p->button & 2) || p->sy > 45 || (p->button & 8) ? 1 : p->sx < -45 || (p->button & 1) || p->sy < -45 || (p->button & 4) ? -1 : 0;
    }
    if (way == 0 || C.rep * way < 0) {
        C.rep = 0;
    }
    if (way == 0) {
        return;
    }
    C.rep += way;
    i = C.rep < 0 ? -C.rep : C.rep;
    if (i != 1 && !(i > 24 && i % 3 == 0)) {
        return;
    }
    step = room > 60 && i > 70 ? 5 : 1;
    v = mc_value(C.grab) + way * step;
    v = v < numbers[n].lo ? numbers[n].lo : v > numbers[n].hi ? numbers[n].hi : v;
    if (v == mc_value(C.grab)) {
        if (i == 1) {
            nothing_there();
        }
        return;
    }
    sfxMove();
    set_number(C.grab, v);
    changed(C.grab, way);
    if (i > 1) {
        C.r[C.grab].k = 9;
    }
}

static void whole_test(int on)
{
    C.full = on;
    C.at = on ? 0 : 20;
    C.leave = 0;
    C.cool = 10;
    C.trail_n = 0;
    C.hot[0] = C.hot[1] = 99;
    ask_host(MU_CTL_OP_QUIET, on, 0, NULL);
}

static void testing(void)
{
    int i, k, b = 0;
    for (k = 0; k < 2; k++) {
        const int mask = C.s.option[k ? MU_CTL_CLIP_BUTTONS : MU_CTL_MENU_BUTTONS];
        C.hot[k]++;
        for (i = 0; i < 4; i++) {
            if (C.s.option[k ? MU_CTL_CLIP : MU_CTL_MENU] && mask != 0 && (C.s.pad[i].button & mask) == mask) {
                C.hot[k] = 0;
            }
        }
    }
    for (i = 0; i < 4; i++) {
        const MuControllerPad* p = &C.s.pad[i];
        signed char* to = C.trail[i][C.t % 40];
        to[0] = p->sx;
        to[1] = p->sy;
        to[2] = p->cx;
        to[3] = p->cy;
        b |= p->button & 0x200;
    }
    C.trail_n += C.trail_n < 40;
    C.leave = b && C.at > 20 ? C.leave + 1 : 0;
    if (C.leave > 60) {
        sfxBack();
        whole_test(0);
    }
}

static void tick(void)
{
    int i, pressed;
    C.t++;
    C.at++;
    C.out_at++;
    C.no++;
    C.on_at++;
    C.told_at++;
    C.port_k++;
    C.cool -= C.cool > 0;
    for (i = 0; i < S_COUNT; i++) {
        C.since[i]++;
    }
    for (i = 0; i < R_COUNT; i++) {
        C.r[i].k++;
    }
    ask_host(MU_CTL_OP_FRAME, 0, 0, &C.s);
    pressed = C.s.presses != C.presses;
    C.presses = C.s.presses;
    if (pressed && C.s.last != 0) {
        C.me = C.s.last;
    }
    plugged_in();
    seats(pressed);
    if (C.s.asks != 0 && C.page >= 0 && C.page != S_RUMBLE && !C.hold && !C.full && !C.cal && !C.hear && !C.about && !C.ask && C.grab < 0 && C.cap < 0 && C.rec < 0 && C.round < 0) {
        if (C.page == S_PORTS && shelf_row(C.s.asks) >= 0) {   /* no port is free: whoever pressed chooses which one */
            pick(C.s.asks, NO_PORT, 1);
            C.row = shelf_row(C.s.asks);
            C.r[C.row].k = 20;
            C.on_at = 0;
            C.no = 99;
            C.told_at = 999;
        } else {
            mc_tell(0, "All four ports are taken.", "Choose one to replace in Ports.");
        }
    }
    if (C.cap >= 0) {
        listening();
    }
    if (C.rec >= 0) {
        recording();
    }
    if (C.round >= 0) {
        C.round_t++;
    }
    if (C.grab >= 0) {
        turning();
    }
    if (C.full) {
        testing();
    }
    if (C.cal) {
        mc_phob_tick();
        if (!C.cal && !C.hear) {
            ask_host(MU_CTL_OP_QUIET, 0, 0, NULL);
        }
    } else if (C.hear) {
        mc_ps_tick();
    }
}

/* ---- what the buttons do ---- */

static void open_page(int page, int back)
{
    int i;
    C.out = C.page;
    C.out_at = 0;
    C.page = page;
    C.at = 0;
    C.cool = 5;
    C.back = back;
    C.on_at = 99;
    C.told_at = 999;
    C.grab = C.cap = C.rec = C.round = -1;
    for (i = 0; i < S_COUNT; i++) {
        C.since[i] = 999;
    }
}

static void enter(int sec)
{
    C.phob = PH_MAIN;
    if (sec == S_MAPPING || sec == S_PHOB) {
        const int p = port_of(C.me);
        int i;
        for (i = 0; p < 0 && i < 3 && C.ports[i] == 0; i++) {
        }
        C.port = p >= 0 ? p : i;
        C.port_k = 99;
    }
    open_page(sec, 0);
    if (sec == S_RUMBLE) {
        mnVibration_Open();
        return;
    }
    memset(C.has, 0, sizeof C.has);
    C.on_at = 0;
    C.no = 99;
    if (sec == S_MAPPING || sec == S_PHOB) {
        fresh();
        if (mc_dev() != 0 && (sec == S_MAPPING || mc_kind(mc_dev()) == MU_CTL_GC)) {
            about_this_one();
        }
    }
    C.row = first_row(sec);
}

/* The part the stick points at: the nearest that way, straight ahead before off to the side; past the last one, round to the far side. */
static int toward(int row, int dx, int dy)
{
    u8 l[R_COUNT];
    const int n = mc_live(C.sec, l), a = dx ? 0 : 1, o = 1 - a, s = dx + dy;
    const f32* me = C.box[row];
    f32 best = 1e9f, far = 1e9f;
    int i, to = -1, round = -1;
    if (n > 0 && !C.has[row]) {
        return l[0];
    }
    for (i = 0; i < n; i++) {
        const f32* b = C.box[l[i]];
        f32 along, off, side, past;
        if (l[i] == row || !C.has[l[i]]) {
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

static int next_row(int way)   /* in order, round the ends */
{
    u8 l[R_COUNT];
    const int n = mc_live(C.sec, l);
    int i, at = 0;
    for (i = 0; i < n; i++) {
        at = l[i] == C.row ? i : at;
    }
    return n > 0 ? l[(at + way + n) % n] : C.row;
}

static void go_to(int row)
{
    if (row != C.row) {
        sfxMove();
        C.row = row;
        C.on_at = 0;
        C.no = 99;
    }
}

static void measuring(unsigned int e, int yes)   /* a stick: its middle, then around its edge */
{
    if (C.round_t < 10) {
        return;
    }
    if (e & MenuInput_Back) {
        sfxBack();
        ask_host(MU_CTL_OP_ROUND, C.round, MU_CTL_DROP, NULL);
        C.round = -1;
        C.cool = 8;
    } else if (yes && !C.round_roll) {
        if (ask_host(MU_CTL_OP_ROUND, C.round, MU_CTL_MIDDLE, NULL)) {
            sfxForward();
            C.round_roll = 1;
            C.round_t = 0;
        } else {
            nothing_there();
        }
    } else if (yes) {
        if (ask_host(MU_CTL_OP_ROUND, C.round, MU_CTL_KEEP, NULL)) {
            sfxForward();
            changed(C.round ? R_CROUND : R_SROUND, 0);
            C.round = -1;
            C.cool = 8;
            device_again();
            mc_tell(0, "Calibrated and saved.", "All the way is all the way now.");
        } else {
            nothing_there();
        }
    }
}

static void grab(int row)
{
    sfxForward();
    C.from = mc_value(row);
    C.grab = row;
    C.told_at = 999;
    C.rep = 0;
    C.r[row].way = 0;
}

static int went = R_GOA;   /* the part whose page is open */
static void phob_page(int page, int back)
{
    C.phob_out = C.phob;
    C.phob = page;
    open_page(S_PHOB, back);
    memset(C.has, 0, sizeof C.has);
    C.on_at = 0;
    C.no = 99;
}

static void take(void)   /* A */
{
    const int row = C.row, act = act_of(row);
    const char *a, *b;
    u8 l[R_COUNT];
    int i;
    if (row < R_LOOSE0) {
        if (C.ports[row] == 0) {
            nothing_there();
            return;
        }
        sfxForward();
        pick(C.ports[row], row, 0);
        C.r[row].k = 20;
        return;
    }
    if (act >= 0) {
        sfxForward();
        C.cap = act;
        C.cap_at = 0;
        ask_host(MU_CTL_OP_CAPTURE, mc_dev(), act, NULL);
        return;
    }
    if ((row >= R_GOL && row <= R_GOM) || mc_ps_of(row) >= 0) {
        if (mc_needs(&a, &b)) {
            mc_tell(1, a, b);
            return;
        }
        sfxForward();
        if (row >= R_GOL) {   /* a part's own page */
            went = row;
            phob_page(row == R_GOA ? PH_STICK : row == R_GOC ? PH_CSTICK : row == R_GOM ? PH_MORE : PH_TRIGGERS, 0);
            C.row = row == R_GOR ? R_PS(PS_RM) : first_row(S_PHOB);
        } else if (mc_ps_is_open()) {
            mc_ps_listen(row);
        } else {   /* safe mode first */
            ask_host(MU_CTL_OP_QUIET, 1, 0, NULL);
            mc_phob_unlock(row);
        }
        return;
    }
    switch (row) {
    case R_ACAL: case R_CCAL:
        if (mc_needs(&a, &b)) {
            mc_tell(1, a, b);
            return;
        }
        sfxForward();
        ask_host(MU_CTL_OP_QUIET, 1, 0, NULL);
        mc_phob_start(row == R_ACAL ? 1 : 2);
        return;
    case R_RESET:
        sfxForward();
        C.ask = 1;
        return;
    case R_LISTS:
        sfxForward();
        C.lists = (C.lists + 1) % 3;
        changed(R_LISTS, 1);
        for (i = mc_live(S_MAPPING, l) - 1; i >= 0; i--) {   /* placed as soon as it is drawn */
            C.has[l[i]] = l[i] == R_LISTS;
        }
        return;
    case R_SROUND: case R_CROUND:
        sfxForward();
        C.round = row == R_CROUND;
        C.round_t = C.round_roll = 0;
        return;
    case R_MENUKEYS: case R_CLIPKEYS:
        sfxForward();
        C.rec = row;
        C.rec_t = C.rec_last = C.peak = 0;
        ask_host(MU_CTL_OP_QUIET, 1, 0, NULL);
        return;
    case R_BACK: case R_MENU: case R_CLIP: {
        const int id = row == R_BACK ? MU_CTL_BACKGROUND : row == R_MENU ? MU_CTL_MENU : MU_CTL_CLIP, v = C.s.option[id];
        sfxForward();
        ask_host(MU_CTL_OP_OPTION, id, !v, NULL);
        C.s.option[id] = !v;
        changed(row, v ? -1 : 1);
        return;
    }
    default:
        grab(row);
        return;
    }
}

static int takes(void)   /* Mapping and Phob are about the controller that pressed a button last; a Phob is a GameCube controller */
{
    const int p = port_of(C.me);
    if ((C.page != S_MAPPING && C.page != S_PHOB) || p < 0 || p == C.port || (C.page == S_PHOB && mc_kind(C.me) != MU_CTL_GC)) {
        return 0;
    }
    sfxMove();
    if (C.page == S_PHOB) {
        mc_ps_new();   /* another Phob: nothing is known of it */
    }
    C.port = p;
    C.port_k = 0;
    fresh();
    about_this_one();
    return 1;
}

static void section_input(unsigned int e, int z, int dx, int dy, int yes)
{
    int i;
    if (C.at < 16) {
        return;
    }
    if ((C.round >= 0 || C.grab >= 0 || C.ask || C.about) && port_of(C.me) >= 0 && !its_own(port_of(C.me))) {
        return;
    }
    if (C.round >= 0) {
        measuring(e, yes);
        return;
    }
    if (C.grab >= 0) {   /* the stick is read in turning() */
        if (yes) {
            sfxForward();
            C.grab = -1;
        } else if (e & MenuInput_Back) {
            sfxBack();
            set_number(C.grab, C.from);
            C.grab = -1;
        }
        return;
    }
    if (!C.hold && !C.ask && !C.about && (e != 0 || z) && takes()) {   /* another controller's first press only makes the page about it */
        return;
    }
    if (C.ask) {
        if (e & MenuInput_AButton) {
            sfxForward();
            ask_host(MU_CTL_OP_RESET, mc_dev(), 0, NULL);
            device_again();
            C.ask = 0;
            for (i = 0; i < MU_CTL_ACTIONS; i++) {
                changed(R_ACT(i), 0);
            }
            changed(R_RESET, 0);
        } else if (e & MenuInput_Back) {
            sfxBack();
            C.ask = 0;
        }
        return;
    }
    if (C.about) {
        if (e & (MenuInput_Back | MenuInput_XButton)) {
            sfxBack();
            C.about = 0;
        } else if (dx || dy) {
            go_to(next_row(dx ? dx : -dy));
        }
        return;
    }
    if (C.hold) {
        if (yes) {
            put_down();
        } else if (e & MenuInput_Back) {
            sfxBack();
            put_back();
        } else if (dx || dy) {
            carrying(dx, dy);
        }
        return;
    }
    if (z) {
        if (mc_deep(C.row)) {
            grab(R_LEVEL);
        }
        return;
    }
    if (e == 0) {
        return;
    }
    if (e & (MenuInput_Back | MenuInput_XButton | MenuInput_YButton) || yes || dx || dy) {
        C.told_at = 999;
    }
    if (e & MenuInput_Back) {
        sfxBack();
        if (C.page == S_PHOB && C.phob != PH_MAIN) {
            phob_page(PH_MAIN, 1);
            C.row = went;
        } else {
            open_page(P_LIST, 1);
        }
    } else if (e & MenuInput_XButton) {
        if (mc_shown(C.row)) {
            sfxForward();
            C.about = 1;
        }
    } else if (e & MenuInput_YButton) {
        sfxForward();
        whole_test(1);
    } else if (dx || dy) {
        go_to(toward(C.row, dx, dy));
    } else if (yes && mc_shown(C.row)) {
        take();
    }
}

static void input(HSD_GObj* gobj)
{
    unsigned int e;
    int dx, dy, yes, z;
    (void) gobj;
    if (!C.on) {
        return;
    }
    tick();
    if (C.page == S_RUMBLE) {   /* the game's own screen has the controllers */
        return;
    }
    z = (gm_GetButtonsTriggered(4) & 0x10) != 0 && mn_804D6BC8.cooldown == 0;
    e = (unsigned int) Menu_GetAllInputs();
    if (C.hold && C.h_ask) {
        e = asker();   /* only that one counts */
    }
    dx = e & MenuInput_Left ? -1 : e & MenuInput_Right ? 1 : 0;
    dy = dx ? 0 : e & MenuInput_Up ? 1 : e & MenuInput_Down ? -1 : 0;
    yes = (e & (MenuInput_AButton | MenuInput_StartButton)) != 0;
    if (C.full || C.cal || C.hear || C.cap >= 0 || C.rec >= 0 || C.cool > 0) {
        return;
    }
    if (C.page != P_LIST) {
        section_input(e, z, dx, dy, yes);
        return;
    }
    if (e & MenuInput_Back) {
        sfxBack();
        open_page(P_OPTIONS, 0);
        C.panel_left = 50;
        ask_host(MU_CTL_OP_CLOSE, 0, 0, NULL);
        mn_804A04F0.entering_menu = 0;
        mn_80229894(MENU_OPTIONS, 0, 3);   /* this GObj ends there */
        return;
    }
    if (C.at < 20) {
        return;
    }
    if (dy) {
        sfxMove();
        C.since[C.sec] = 0;
        C.sec = (C.sec + (dy > 0 ? S_COUNT - 1 : 1)) % S_COUNT;
        C.since[C.sec] = 0;
    } else if (yes) {
        sfxForward();
        enter(C.sec);
    }
}

/* ---- with the game's menus ---- */

int mu_controllers_on(void)
{
    static s8 known;
    if (known == 0) {
        static MuControllersStatus s;
        known = ask_host(MU_CTL_OP_FRAME, 0, 0, &s) && mk_letters() && mc_words_ready() ? 1 : -1;
    }
    return known > 0;
}

struct HSD_ImageDesc* mu_controllers_label(void) { return mu_controllers_on() ? mc_word_label(0) : NULL; }
struct HSD_ImageDesc* mu_controllers_title(void) { return mu_controllers_on() ? mc_word_title(0) : NULL; }

static void models_gone(void)
{
    HSD_JObj** const all[5] = { &C.plates, &C.cursor, &C.bar, &C.pad, &C.vi };
    int i;
    for (i = 0; i < 5; i++) {
        if (*all[i] != NULL) {
            HSD_JObjRemoveAll(*all[i]);
        }
        *all[i] = NULL;
    }
}

static void closing(HSD_GObj* gobj)   /* the list goes, over Options coming back */
{
    if (!C.on || C.page != P_OPTIONS) {
        return;
    }
    C.t++;
    if (++C.out_at >= 20) {
        C.on = 0;
        models_gone();
        C.gobj = NULL;
        HSD_GObjFree(gobj);
    }
}

int mu_controllers_init(void)
{
    static const char* const plates[4] = MK_MODEL("MenMainConTop_Top");
    static const char* const cursor[4] = MK_MODEL("MenMainCursor_Top");
    static const char* const bar[4] = { "MenMainCursorVi_Top_joint", "MenMainCursorVi_Top_animjoint", "MenMainCursorVi_Top_matanim_joint", "MenMainCursorVi_Top_shapeanim_joint" };
    static const char* const pad[4] = MK_MODEL("MenMainCtlVi_Top");
    static const char* const vi[4] = MK_MODEL("MenMainConVi_Top");
    static int failed;
    int i;
    C.on = 0;
    if (failed || !mu_controllers_on() || !ask_host(MU_CTL_OP_OPEN, 0, 0, NULL)) {
        return 0;
    }
    memset(&C, 0, sizeof C);
    mc_ps_new();
    C.plates = mk_load(plates);
    C.cursor = mk_load(cursor);
    C.bar = mk_load(bar);
    C.pad = mk_load(pad);
    C.vi = mk_load(vi);
    if (C.plates == NULL || C.cursor == NULL || C.bar == NULL || C.pad == NULL || C.vi == NULL) {
        failed = 1;
        OSReport("controllers menu: this disc's pictures aren't the ones expected; Rumble stays the game's\n");
        models_gone();
        ask_host(MU_CTL_OP_CLOSE, 0, 0, NULL);
        return 0;
    }
    mk_pose(C.vi, 0.0f);
    mk_pose(C.pad, 0.0f);
    C.page = P_LIST;
    C.out = P_OPTIONS;
    C.no = C.on_at = C.out_at = C.port_k = 99;
    C.told_at = 999;
    C.cap = C.rec = C.round = C.grab = -1;
    for (i = 0; i < S_COUNT; i++) {
        C.since[i] = 999;
    }
    for (i = 0; i < R_COUNT; i++) {
        C.r[i].k = 999;
    }
    ask_host(MU_CTL_OP_FRAME, 0, 0, &C.s);
    C.presses = C.s.presses;
    C.me = C.s.last;
    memcpy(C.ports, C.s.port, sizeof C.ports);
    plugged_in();
    on_shelf();
    C.on = 1;
    C.gobj = GObj_Create(6, 7, 0x80);
    GObj_SetupGXLink(C.gobj, mc_draw, 4, 0x80);
    HSD_GObj_SetupProc(C.gobj, closing, 0)->flags_3 = HSD_GObj_804D783C;
    HSD_GObj_SetupProc(GObj_Create(0, 1, 0x80), input, 0)->flags_3 = HSD_GObj_804D783C;
    return 1;
}

int mu_controllers_still(void)
{
    return C.on && mn_804A04F0.cur_menu == MENU_RUMBLE && (C.full || C.cal || C.cap >= 0 || C.page == S_PHOB || (C.page == S_MAPPING && mc_pads() && C.lists == PG_STICKS));
}

int mu_controllers_rumble(void) { return !C.on || C.page == S_RUMBLE; }

int mu_controllers_rumble_back(void)
{
    if (!C.on || C.page != S_RUMBLE) {
        return 0;
    }
    open_page(P_LIST, 1);
    C.out = P_OPTIONS;   /* the game's screen goes at once */
    C.out_at = 99;
    mn_804D6BC8.cooldown = 5;
    return 1;
}

void mu_controllers_panel(HSD_JObj* panel)
{
    if (C.on && mn_804A04F0.cur_menu == MENU_RUMBLE) {
        mc_panel(panel);
    } else if (C.panel_left > 0) {   /* the window shut and opened again as Options comes back */
        if (mn_804A04F0.cur_menu == MENU_OPTIONS && --C.panel_left > 0) {
            C.at = 50 - C.panel_left;
            mc_panel(panel);
        } else {
            C.panel_left = 0;
            mc_panel_back(panel);
        }
    }
}
