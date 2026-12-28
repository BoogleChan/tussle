/* Options > Controllers' pages: the list of five on Melee's plates, Ports, Mapping's buttons, Shortcuts, the details, and the
 * menu's frame round them (docs/controllers-menu-mockup-2026-12-24.md). SPDX-License-Identifier: GPL-2.0-or-later */
#include <math.h>
#include <string.h>
#include <sysdolphin/baselib/cobj.h>
#include <sysdolphin/baselib/displayfunc.h>
#include <sysdolphin/baselib/gobj.h>
#include <sysdolphin/baselib/jobj.h>
#include <sysdolphin/baselib/tobj.h>
#include <mu_native.h>
#include "mu_controllers.h"
#include "mu_menu_kit.h"

int snprintf(char* dst, __SIZE_TYPE__ size, const char* format, ...);

#define TALL (784.0f / 1204.0f)

typedef struct { f32 a, b, v; int at, on; } Move;   /* a value on its way */
enum { MOVE_X, MOVE_Y, MOVE_SIZE, MOVE_OUT, MOVES };
static struct { Move m[MU_CTL_KINDS * 4][MOVES]; } P;
MU_EXCLUSIONS(controllers_pages, MU_EXCLUDE(P))

static f32 least(f32 a, f32 b) { return a < b ? a : b; }

static f32 move(Move* m, f32 to)   /* there in 5 frames, as Rumble's posts */
{
    if (!m->on) {
        m->on = 1;
        m->a = m->b = m->v = to;
        m->at = C.t - 99;
    } else if (fabsf(m->b - to) > 1e-6f) {
        m->a = m->v;
        m->b = to;
        m->at = C.t;
    }
    m->v = C.t - m->at >= 5 ? m->b : vm_mix(m->a, m->b, vm_rise((f32) (C.t - m->at)));
    return m->v;
}

/* ---- Ports: the front of the console, and four controllers hanging from it by their cords; what is in no port lies on the
 * shelf below. A picks one up, cord and all ---- */

#define PORT_X(i) (-9.98f + 6.65f * (i))
#define SOCKET_Y 6.17f

static void plug(f32 x, f32 y, f32 w, f32 h, f32 y2, f32 s)   /* a cord's end */
{
    mc_flat(x, y, w, h, 0x666670, 1.0f, 17.66f);
    mc_flat(x, y2, s, s, 0xB2B2BD, 1.0f, 17.66f);
}

static void a_controller(int d, int at, int row, int t)   /* at: its port, or 4 and its place on the shelf */
{
    const int port = at < 4, ok = mc_here(d), carried = C.hold == d, sel = row == C.row;
    const f32 x = move(&P.m[d][MOVE_X], port ? PORT_X(at) : (at - 4 - (C.n_loose - 1) * 0.5f) * 4.38f);
    const f32 y = move(&P.m[d][MOVE_Y], port ? 1.95f - (carried ? 0.5f : 0.0f) : -3.55f);
    const f32 w = move(&P.m[d][MOVE_SIZE], port ? 2.5f : carried ? 1.8f : 1.62f), out = move(&P.m[d][MOVE_OUT], carried || !port ? 1.0f : 0.0f);
    const f32 wag = ok && !carried ? 2.0f * vm_shiver(C.r[row].k) : 0.0f, top = y + w * TALL - 0.1f;
    const int rgb = !ok ? 0x808080 : port ? mc_port_rgb[at] : 0xC7C7D6;
    if (t < 10 + (at < 6 ? at : 6)) {
        return;
    }
    if (out < 0.02f && port) {
        mc_cord_up(x, top, SOCKET_Y);
        mc_flat(x, SOCKET_Y, 0.27f, 0.27f, 0x3D3D45, 1.0f, 17.66f);
        mc_flat(x, SOCKET_Y, 0.18f, 0.18f, rgb, 1.0f, 17.67f);
    } else if (port) {
        mc_cord_up(x, top, SOCKET_Y - 1.5f);
        plug(x, SOCKET_Y - 1.32f, 0.17f, 0.22f, SOCKET_Y - 1.02f, 0.1f);
    } else {
        const f32 q = x + w * 1.12f, y1 = y + w * TALL * 0.5f;
        const f32 p[4][2] = { { x, top - 0.06f }, { x, top + 0.16f }, { q, top + 0.16f }, { q, y1 } };
        mc_cord(p, 4, 0x454545);
        plug(q, y1 - 0.16f, 0.15f, 0.18f, y1 - 0.4f, 0.08f);
    }
    mc_device(mc_kind(d), x + (sel ? mc_nudge() : 0.0f), y + wag, w, rgb);
    if (!ok) {
        mc_red_x(x, y, 1.05f);
    }
    if (!port) {
        mc_place(row, x - 2.1f, x + 2.1f, -5.7f, -2.35f);
        if (sel) {
            mc_cursor(x - 2.1f, x + 2.1f, -5.62f, -4.72f);
        }
        mc_sign(mc_lamp(d), x, -5.17f, 1.9f, 0.4f, 1.0f, 0, 0);
    }
}

void mc_ports(int t)
{
    const f32 f = vm_clamp((t - 5) / 5.0f, 0.0f, 1.0f);
    const int aim = C.hold ? MC_ORANGE : MC_RIM, on_shelf = C.row >= R_LOOSE0 && C.row < R_BACK, next = mc_next_port();
    int i, pass;
    if (f > 0.0f) {
        mc_console(6.05f, 1.07f * f);
        for (i = 0; i < 4 && f >= 1.0f; i++) {
            mc_numeral(i, PORT_X(i) + 1.35f, SOCKET_Y, 0.5f, 0.56f);
        }
    }
    for (i = 0; i < 4; i++) {
        const f32 x = PORT_X(i);
        const int sel = C.row == R_PORT0 + i, d = C.ports[i];
        mc_place(R_PORT0 + i, x - 3.15f, x + 3.15f, -1.35f, 4.65f);
        mc_frame(x - 3.15f, x + 3.15f, -1.35f, 4.65f, t, sel ? aim : MC_RIM);
        if (t < 10 + i) {
            continue;
        }
        if (sel) {
            mc_cursor(x - 3.1f, x + 3.1f, -1.3f, -0.2f);
            if (!C.hold) {
                mc_mark(x, -1.4f);
            }
        }
        if (d != 0) {
            mc_sign(mc_lamp(d), x, -0.75f, 2.4f, 0.5f * least(1.15f, vm_bump(C.r[R_PORT0 + i].k)), 1.0f, !mc_here(d), 0);
        } else if (i == next && C.n_loose > 0) {
            mc_sign("NEXT", x, -0.75f, 1.7f, 0.5f, 1.0f, C.t % 60 > 40, 0);
            mc_words("Press a button", x - 2.9f, 1.7f, 5.8f, MC_GREY, 0.5f, MC_LEFT);
        } else {
            mc_sign("FREE", x, -0.75f, 1.7f, 0.5f, 1.0f, 1, 0);
        }
    }
    mc_heading("NOT IN USE", 0.0f, -2.02f, 2.9f);
    mc_frame(-13.13f, 13.13f, -5.7f, -2.35f, t, C.hold && on_shelf ? aim : MC_RIM);
    if (t >= 12 && C.n_loose == 0) {
        mc_words("Every controller plugged in has a port.", -9.0f, -4.0f, 18.0f, MC_GREY, 0.56f, MC_LEFT);
    }
    if (t < 10) {
        memset(&P, 0, sizeof P);
        return;
    }
    for (pass = 0; pass < 2; pass++) {   /* the one carried is over the others */
        for (i = 0; i < 4 + C.n_loose; i++) {
            const int d = i < 4 ? C.ports[i] : C.loose[i - 4];
            if (d != 0 && (d == C.hold) == pass) {
                a_controller(d, i, i < 4 ? R_PORT0 + i : R_LOOSE0 + i - 4, t);
            }
        }
    }
    if (t >= 14) {
        const McEntry o = { 3.4f, 1.0f, C.s.option[MU_CTL_BACKGROUND] ? "ON" : "OFF", 0, 0, 0 };
        mc_flat(0.0f, -6.72f, 13.13f, 0.5f, 0, 0.28f, MC_Z);
        mc_edge(-13.13f, 13.13f, -7.22f, -6.22f, MC_RIM, 0.05f);
        mc_entry(R_BACK, -13.13f, 13.13f, -6.72f, 0.48f, "Controllers work behind other windows", o);
    }
}

/* ---- Mapping: one of Rumble's frames, twice the size, for the controller that pressed a button last. The controller presses
 * the button the line in the tables is about, and under it that button and what the game gets from it ---- */

static void mapping_middle(int act)
{
    const int d = mc_dev(), k = C.port_k, listens = C.cap >= 0;
    const f32 w = 4.05f, y = 2.6f + (k > 2 && k < 17 ? 2.0f * vm_shiver(k - 3) : 0.0f);
    McPad p;
    memset(&p, 0, sizeof p);
    if (act >= 0) {
        mc_pressing(&p, act, listens ? 0.5f + 0.5f * vm_spark(C.cap_at % 50) : C.on_at < 6 ? vm_push(C.on_at) * 0.5f + 0.5f : 1.0f);
        if (C.no < 13) {
            memset(p.press, 0, sizeof p.press);
        }
    }
    mc_cord_up(0.0f, y + w * TALL - 0.1f, 7.1f);
    mc_numeral(C.port, -3.5f, 6.2f, 0.55f, 0.62f);
    if (k > 2) {
        mc_live_pad(0.0f, y, w, d != 0 ? mc_port_rgb[C.port] : 0x808080, &p);
    }
    if (d == 0) {
        mc_red_x(0.0f, y, 2.0f);
    }
    if (act >= 0 && d != 0) {
        const char* name = C.d.name[act];
        const int cap = mc_input_cap(name);
        mc_small_heading("CONTROLLER", -2.3f, -1.05f, 1.6f, 0.3f);
        mc_small_heading("GAME", 2.5f, -1.05f, 1.1f, 0.3f);
        if (listens) {
            if (mc_blink(C.cap_at)) {
                mc_sign("PRESS", -2.3f, -2.95f, 1.7f, 0.55f, 1.0f, 0, 1);
            }
        } else if (cap >= 0) {
            mc_cap(cap, -2.3f, -2.95f, 1.35f, 0);
        } else {
            mc_sign(name[0] != 0 ? name : "NONE", -2.3f, -2.95f, 1.75f, 0.55f, 1.0f, name[0] == 0, 0);
        }
        mc_side_arrow(0.3f + (listens ? 0.0f : 0.3f * vm_push(C.r[C.row].k)), -2.95f, 0.5f, 1);
        mc_cap(mc_act_cap(act), 2.5f, -2.95f, 1.35f, 1);
        mc_words(mc_label(act), 0.7f, -4.65f, 3.6f, MC_GREY, 0.5f, MC_LEFT);
        if (!listens && mc_deep(C.row)) {
            mc_depth_bar(-2.3f, -4.65f, 1.5f, act);
        }
    }
    mc_rule(-4.4f, 4.4f, -5.4f, 0.04f, MC_RIM);
    mc_sign(mc_lamp(d), 0.0f, -6.3f, 2.6f, 0.56f * least(1.15f, vm_bump(k)), 1.0f, d == 0, 0);
}

static void mapping_buttons(int t)
{
    static const u8 list[2][7] = { { MU_CTL_LA, MU_CTL_L, MU_CTL_START, MU_CTL_DU, MU_CTL_DL, MU_CTL_DR, MU_CTL_DD },
                                   { MU_CTL_RA, MU_CTL_R, MU_CTL_Z, MU_CTL_Y, MU_CTL_X, MU_CTL_A, MU_CTL_B } };
    const f32 h = 0.76f, others = C.cap >= 0 ? 0.35f : 1.0f;
    const int act = C.row >= R_ACT0 && C.row < R_ACT0 + MU_CTL_ACTIONS ? C.row - R_ACT0 : -1;
    int w, i;
    mc_frame(-4.4f, 4.4f, -7.2f, 7.1f, t, MC_RIM);
    mc_heading("BUTTON", -8.95f, 7.25f, 2.8f);
    mc_heading("BUTTON", 8.95f, 7.25f, 2.8f);
    if (t >= 10) {
        mapping_middle(act);
    }
    for (w = 0; w < 2; w++) {
        const f32 x0 = w ? 4.65f : -13.3f, x1 = x0 + 8.65f;
        int line = 0;
        mc_frame(x0, x1, -7.2f, 6.48f, t, MC_RIM);
        if (t < 14 || mc_dev() == 0) {
            continue;
        }
        for (i = 0; i < 7; i++) {
            const int a = list[w][i], here = C.cap == a;
            McEntry o = { 3.4f, here ? 1.0f : others, C.d.name[a][0] != 0 ? C.d.name[a] : "NONE", (u8) w, 0, 0 };
            if (!mc_shown(R_ACT(a))) {
                continue;
            }
            if (here) {
                o.lamp = "PRESS";
                o.red = 1;
                o.blink = !mc_blink(C.cap_at);
            }
            mc_entry(R_ACT(a), x0, x1, 5.72f - 2 * h * line++, h, mc_label(a), o);
        }
        if (w || mc_pads()) {
            const McEntry o = { 3.4f, others, w ? "RESET" : "BUTTONS", (u8) w, 0, 0 };
            mc_rule(x0, x1, -7.2f + 2 * h, 0.04f, MC_RIM);
            mc_entry(w ? R_RESET : R_LISTS, x0, x1, -7.2f + h, h, w ? "All as at first" : "List", o);
        }
    }
}

void mc_mapping(int t)
{
    switch (mc_page()) {
    case PG_STICKS: mc_sticks(t); break;
    case PG_TRIGGERS: mc_triggers(t); break;
    case PG_KEYS: mc_keyboard(t); break;
    default: mapping_buttons(t); break;
    }
}

/* ---- Shortcuts: a controller with its buttons held, wired to what they bring up ---- */

static void combo_pad(McPad* p, int mask, f32 q)
{
    static const struct { u16 bit; u8 act; } is[12] = {
        { 1, MU_CTL_DL }, { 2, MU_CTL_DR }, { 4, MU_CTL_DD }, { 8, MU_CTL_DU }, { 0x10, MU_CTL_Z }, { 0x20, MU_CTL_R },
        { 0x40, MU_CTL_L }, { 0x100, MU_CTL_A }, { 0x200, MU_CTL_B }, { 0x400, MU_CTL_X }, { 0x800, MU_CTL_Y }, { 0x1000, MU_CTL_START },
    };
    int i;
    memset(p, 0, sizeof *p);
    for (i = 0; i < 12; i++) {
        if (mask & is[i].bit) {
            p->press[is[i].act] = q;
            p->lit |= (u32) (q > 0.0f) << is[i].act;
        }
    }
}

void mc_shortcuts(int t)
{
    int i;
    for (i = 0; i < 2; i++) {
        const f32 x = i ? 6.75f : -6.75f, x0 = x - 6.45f, x1 = x + 6.45f, h = 0.98f;
        const int row = i ? R_CLIP : R_MENU, keys_row = i ? R_CLIPKEYS : R_MENUKEYS, v = C.s.option[i ? MU_CTL_CLIP : MU_CTL_MENU];
        const int rec = C.rec == keys_row, c = (C.t + (i ? 50 : 0)) % 200, act = v && C.rec < 0 ? c : 0;
        const int n = !v ? -1 : act < 24 ? 0 : act < 28 ? act - 23 : act < 150 ? 4 : act < 154 ? 154 - act : 0;
        const int keys = rec ? C.peak : C.s.option[i ? MU_CTL_CLIP_BUTTONS : MU_CTL_MENU_BUTTONS], wire = v ? 0x737380 : 0x38383D;
        const f32 dimmed = C.rec >= 0 && !rec ? 0.35f : 1.0f, px = x - 3.2f, tx = x + 3.15f, w = 2.95f, py = 0.55f, hi = 5.35f;
        const f32 land = i ? tx - 1.95f : tx, foot = i ? 1.55f : 3.05f, y0 = py + w * TALL - 0.1f, y = -7.2f + 3 * h;
        McEntry o = { 3.8f, dimmed, v ? "ON" : "OFF", 0, 0, 0 };
        McPad p;
        char s[128];
        mc_heading(i ? "CLIP" : "MENU", x, 7.25f, 2.4f);
        mc_frame(x0, x1, -7.2f, 6.45f, t, MC_RIM);
        if (t < 10) {
            continue;
        }
        if (v) {
            const f32 q[4][2] = { { px, y0 }, { px, hi }, { land, hi }, { land, foot } };
            mc_cord(q, 4, wire);
        } else {
            const f32 q[3][2] = { { px, y0 }, { px, hi }, { px + 1.7f, hi } }, r[3][2] = { { px + 2.7f, hi }, { land, hi }, { land, foot } };
            mc_cord(q, 3, wire);
            mc_cord(r, 3, wire);
        }
        combo_pad(&p, keys, rec || (act >= 20 && act < 60) ? 1.0f : 0.0f);
        mc_live_pad(px, py + 2.0f * vm_shiver(C.r[keys_row].k), w, v || rec ? 0xDBDBEB : 0x6B6B75, &p);
        mc_screen(i, n, tx, 0.75f);
        if (t < 14) {
            continue;
        }
        mc_rule(x0, x1, -7.2f + 4 * h, 0.04f, MC_RIM);
        mc_place(keys_row, x0, x1, y - h, y + h);
        if (C.row == keys_row) {
            mc_cursor(x0, x1, y - h, y + h);
        }
        mc_words(mc_keys(keys, s), x0 + 0.3f + (C.row == keys_row ? mc_nudge() : 0.0f), y, 12.3f, mc_rgb(0.9f * dimmed, 0.9f * dimmed, 0.9f * dimmed), 0.72f, MC_LEFT);
        if (rec && keys == 0 && C.rec_t % 40 < 25) {
            mc_sign("HOLD", x, y, 2.2f, 0.7f, 1.0f, 0, 1);
        }
        mc_rule(x0, x1, y - h, 0.04f, MC_RIM);
        mc_entry(row, x0, x1, -7.2f + h, h, i ? "Marks a clip" : "Opens the menu", o);
    }
}

/* ---- Details, and the question ---- */

static const char* lamp_of(int row, char* room)
{
    switch (row) {
    case R_BACK: return C.s.option[MU_CTL_BACKGROUND] ? "ON" : "OFF";
    case R_MENU: return C.s.option[MU_CTL_MENU] ? "ON" : "OFF";
    case R_CLIP: return C.s.option[MU_CTL_CLIP] ? "ON" : "OFF";
    case R_LISTS: return C.lists == PG_BUTTONS ? "BUTTONS" : C.lists == PG_STICKS ? "STICKS" : "TRIGGERS";
    case R_SROUND: case R_CROUND: return C.d.measured[row == R_CROUND] ? "DONE" : "START";
    case R_RESET: return "RESET";
    default: snprintf(room, 8, "%d%%", mc_value(row)); return room;
    }
}

static void about_page(void)
{
    const int row = C.row, act = row >= R_ACT0 && row < R_ACT0 + MU_CTL_ACTIONS ? row - R_ACT0 : -1;
    const int now = row == R_LISTS ? C.lists : row == R_BACK ? C.s.option[MU_CTL_BACKGROUND] : C.s.option[row == R_CLIP ? MU_CTL_CLIP : MU_CTL_MENU];
    char s[96];
    int blue, i;
    f32 y = 5.1f;
    McAbout a;
    McPad p;
    mc_plate(0.0f, -0.4f, 14.2f, 10.6f);
    memset(&p, 0, sizeof p);
    if (row < R_LOOSE0) {
        const int d = C.ports[row];
        if (d != 0) {
            mc_device(mc_kind(d), -11.1f, 7.55f, 1.95f, mc_here(d) ? mc_port_rgb[row] : 0x808080);
        } else {
            mc_numeral(row, -11.2f, 7.55f, 0.9f, 1.0f);
        }
    } else if (act >= 0 || row == R_ACAL || row == R_CCAL) {
        if (act >= 0) {
            mc_pressing(&p, act, 1.0f);
        } else {
            *(row == R_ACAL ? &p.stick_lit : &p.c_lit) = 1;
        }
        mc_live_pad(-11.1f, 7.55f, 1.95f, mc_port_rgb[C.port], &p);
    } else if (mc_ps_of(row) >= 0 || (row >= R_GOL && row <= R_GOM)) {
        mc_live_pad(-11.1f, 7.55f, 1.95f, mc_port_rgb[C.port], &p);
    } else if (row == R_MENUKEYS || row == R_CLIPKEYS) {
        combo_pad(&p, C.s.option[row == R_CLIPKEYS ? MU_CTL_CLIP_BUTTONS : MU_CTL_MENU_BUTTONS], 1.0f);
        mc_live_pad(-11.1f, 7.55f, 1.95f, 0xDBDBEB, &p);
    } else {
        const char* lamp = lamp_of(row, s);
        mc_sign(lamp, -11.1f, 7.55f, 1.9f, 0.62f, 1.0f, strcmp(lamp, "OFF") == 0, 0);
    }
    vm_side(mc_side(row), -4.6f, 8.6f, 3.9f, 0.46f, 0xFFFFFF);
    mc_details(row, s, &blue);
    mc_text(s, -8.4f, 7.4f, 21.4f, blue ? 0x99D9F2 : MC_GOLD, 0.5f, MC_LEFT, 17.8f);
    mc_rule(-13.0f, 13.0f, 5.42f, 0.035f, 0x9E9EAD);
    mc_about(row, &a);
    y = mc_paragraph(a.what, -13.0f, y, 26.0f, MC_WHITE);
    for (i = 0; i < 4 && a.each[i] != NULL; i++) {
        const f32 gap = i == 0 ? 0.62f : 0.26f;
        mc_rule(-13.0f, 13.0f, y - gap * 0.5f - 0.02f, i == 0 ? 0.035f : 0.02f, i == 0 ? 0x9E9EAD : 0x45454F);
        y -= gap;
        if (a.name[0] != NULL) {
            mc_text(a.name[i], -13.0f, y, 6.0f, i == now ? 0xFFCC4D : MC_GOLD, 0.5f, MC_LEFT, 17.8f);
            y = mc_paragraph(a.each[i], -6.6f, y, 19.4f, MC_GREY);
        } else {
            y = mc_paragraph(a.each[i], -13.0f, y, 26.0f, MC_GREY);
        }
    }
    if (a.each[0] != NULL) {
        mc_rule(-13.0f, 13.0f, y - 0.33f, 0.035f, 0x9E9EAD);
    }
    mc_rule(-13.0f, 13.0f, -7.72f, 0.035f, 0x9E9EAD);
    mc_text("Stick: Next setting   B: Back", -13.0f, -8.4f, 26.0f, MC_GOLD, 0.54f, MC_MID, 17.8f);
}

static void ask_page(void)
{
    char s[64];
    mc_plate(0.0f, -4.5f, 9.6f, 2.7f);
    mc_text(mc_pads() ? "Put everything of this controller back?" : "Put every button of this controller back?", -9.0f, -2.7f, 18.0f, MC_WHITE, 0.66f, MC_MID, 17.8f);
    snprintf(s, sizeof s, "%s, port %d", mc_name(mc_dev()), C.port + 1);
    mc_text(s, -9.0f, -4.0f, 18.0f, MC_GREY, 0.56f, MC_MID, 17.8f);
    mc_text("A: Yes   B: No", -9.0f, -5.5f, 18.0f, MC_GOLD, 0.6f, MC_MID, 17.8f);
}

/* ---- a section, and the line under it ---- */

static void does(int row, char* to)
{
    const char *a, *b, *what = "A: Change";
    if (C.hold) {
        strcpy(to, C.h_ask ? C.h_at < 4 ? "Stick: Choose   A: Replace   B: Cancel" : "Stick: Choose a port   B: Cancel" :
                   C.h_at < 4 ? "Stick: Carry   A: Plug in   B: Put back" : "Stick: Carry   A: Leave here   B: Put back");
        return;
    }
    if (C.grab >= 0) {
        strcpy(to, "Stick: Move   A: Done   B: Undo");
        return;
    }
    if (row < R_LOOSE0) {
        what = C.ports[row] != 0 ? "A: Move" : NULL;
    } else if (row >= R_ACT0 && row < R_ACT0 + MU_CTL_ACTIONS) {
        what = mc_deep(row) ? "A: Record   Z: Depth" : "A: Record";
    } else if (mc_ps_of(row) >= 0 || (row >= R_GOL && row <= R_GOM)) {
        what = mc_ps_does(row);
    } else {
        switch (row) {
        case R_RESET: what = "A: Reset"; break;
        case R_ACAL: case R_CCAL: what = mc_needs(&a, &b) ? NULL : "A: Calibrate"; break;
        case R_SROUND: case R_CROUND: what = "A: Calibrate"; break;
        case R_MENUKEYS: case R_CLIPKEYS: what = "A: Record"; break;
        case R_LISTS: what = "A: Next list"; break;
        case R_BACK: case R_MENU: case R_CLIP: what = "A: On / Off"; break;
        default: break;
        }
    }
    to[0] = 0;
    if (what != NULL) {
        strcpy(to, what);
        strcat(to, "   ");
    }
    strcat(to, "Y: Test   X: Details");
}

static void carrying(char* to)
{
    const char* n = mc_name(C.hold);
    const int was = C.h_at < 4 ? C.h_base[C.h_at] : 0;
    if (C.h_ask) {
        if (C.h_at < 4) {
            snprintf(to, 96, "%s: replace port %d?", n, C.h_at + 1);
        } else {
            snprintf(to, 96, "%s: replace which port?", n);
        }
    } else if (C.h_at == 4) {
        snprintf(to, 96, "%s: in no port.", n);
    } else if (was != 0 && was != C.hold) {
        snprintf(to, 96, "%s: changes places.", n);
    } else {
        snprintf(to, 96, "%s: port %d.", n, C.h_at + 1);
    }
}

static void round_says(void)
{
    const char* its = C.round ? "C-stick" : "control stick";
    char s[64];
    if (!C.round_roll) {
        snprintf(s, sizeof s, "Let go of the %s.", its);
        mc_two(s, "A: Next   B: Cancel");
    } else if (C.s.closed) {
        mc_two("The ring is closed. Go around once more if you like.", "A: Save   B: Cancel");
    } else {
        snprintf(s, sizeof s, "Roll the %s around its edge.", its);
        mc_two(s, "B: Cancel");
    }
}

static void under(void)
{
    char a[128], b[96];
    if (C.hear) {
        mc_ps_two(a, b);
        mc_two(a, b);
    } else if (C.cap >= 0) {
        char what[32];
        mc_spoken(C.cap, what);
        snprintf(a, sizeof a, "%s for %s.", mc_kind(mc_dev()) == MU_CTL_KEYBOARD ? "Press the key" :
                 mc_pads() && C.cap >= MU_CTL_CU && C.cap <= MU_CTL_SR ? "Push a stick or press a button" : "Press the button to use", what);
        mc_two(a, "Wait: leave it as it was");
        mc_wait(1.0f - C.cap_at / (f32) LISTEN);
    } else if (C.rec >= 0) {
        mc_two("Hold the buttons together, then let go.", "Wait: leave them as they were");
        if (C.peak == 0) {
            mc_wait(1.0f - C.rec_t / (f32) LISTEN);
        }
    } else if (C.round >= 0) {
        round_says();
    } else if (C.grab != R_LEVEL && C.told_at < TOLD) {
        mc_two(C.told[0], C.told[1]);
    } else {
        if (C.hold) {
            carrying(a);
        } else {
            mc_say(C.grab == R_LEVEL ? R_LEVEL : C.row, a);
        }
        does(C.row, b);
        mc_two(a, b);
    }
}

static void section(int sec, int t)
{
    static void (*const page[S_COUNT])(int) = { mc_ports, mc_mapping, mc_phob, NULL, mc_shortcuts };
    if (page[sec] != NULL) {
        page[sec](t);
    }
}

/* ---- the list, on Melee's plates (MenMainConTop_Top in its five-row frame, a MenMainCursor_Top on each) ---- */

static f32 loop(int t, int a, int b, int l) { return (f32) (t <= b - a ? a + t : l + (t - (b - a)) % (b - l)); }

static void hide(HSD_JObj* j, int on)
{
    if (j != NULL) {
        if (on) {
            HSD_JObjSetFlags(j, JOBJ_HIDDEN);
        } else {
            HSD_JObjClearFlags(j, JOBJ_HIDDEN);
        }
    }
}

static void plates(int t, int start, int hover)   /* start: 320 and 360 coming, 340 and 380 going */
{
    static const u8 places[5] = { 0, 1, 2, 4, 5 };
    const int gone = start == 340 || start == 380, n = C.since[hover], own = hover == S_RUMBLE, at = own ? 1300 : 1400;
    HSD_TObj* window;
    int k;
    mk_pose(C.plates, 0.0f);
    mk_pose(mk_joint(C.plates, 3), (f32) (start + (t < 19 ? t : 19)));
    for (k = 4; k < 14; k++) {
        mk_pose(mk_joint(C.plates, k), 5.0f);
    }
    mk_pose(mk_joint(C.plates, 14), loop(gone ? 60 : t < n ? t : n, at, at + 49, at + 20));
    hide(mk_joint(C.plates, 14), gone);
    window = mk_tobj_of(C.plates, 40, 0);
    if (window != NULL && window->imagetbl != NULL && !own) {   /* Rumble's window is Melee's */
        const DISC_PTR(struct HSD_ImageDesc)* pic = (const void*) window->imagetbl;
        HSD_ImageDesc* d = mc_next_picture(hover, DP(pic[6]));   /* Screen Display's own: its frame and icons */
        if (d != NULL) {
            window->imagedesc = d;
        }
    }
    mk_show(C.plates, 0.0f, 0.0f);
    for (k = 0; k < 5; k++) {
        const int on = k == hover, m = gone ? 999 : C.since[k];
        HSD_JObj* place = mk_joint(C.plates, 4 + k);
        HSD_TObj* label;
        HSD_ImageDesc* own_label;
        Mtx view, to;
        mk_pose(C.cursor, (f32) (80 + 2 * (k == S_RUMBLE ? 0 : places[k])));
        mk_pose(mk_joint(C.cursor, 2), (f32) ((on ? 50 : 0) + C.t % 50));
        label = mk_tobj_of(C.cursor, 3, 0);
        own_label = label != NULL ? label->imagedesc : NULL;   /* the word at 80, Rumble's: the light's pose changes it */
        mk_pose(mk_joint(C.cursor, 3), on ? 1.0f : 0.0f);
        mk_pose(mk_joint(C.cursor, 4), on ? loop(m, 50, 250, 50) : (f32) (m < 49 ? m : 49));
        mk_pose(mk_joint(C.cursor, 9), (f32) (m < 10 ? m : 10));
        hide(mk_joint(C.cursor, 11), 1);
        hide(mk_joint(C.cursor, 9), !on || m > 10);
        if (label != NULL) {
            label->imagedesc = k == S_RUMBLE ? own_label : mc_word_label(k < S_RUMBLE ? 1 + k : 4);
        }
        HSD_CObjGetViewingMtx(HSD_CObjGetCurrent(), view);
        HSD_JObjSetupMatrix(place);
        MTXConcat(view, place->mtx, to);
        HSD_JObjDispAll(C.cursor, to, HSD_TRSP_OPA | HSD_TRSP_XLU | HSD_TRSP_TEXEDGE, 0);
        HSD_CObjEndCurrent();
    }
}

static void leaving(void)   /* the page just left, for the frames its going takes */
{
    if (C.out == P_LIST && C.out_at < 20) {
        plates(C.out_at, C.page == P_OPTIONS ? 380 : 340, C.sec);
        mk_start();
    } else if (C.out >= 0 && C.out_at < 5) {
        const int now = C.phob;
        C.phob = C.out == S_PHOB ? C.phob_out : now;   /* one of Phob's pages going for another */
        section(C.out, 9 - C.out_at);
        C.phob = now;
    }
}

void mc_draw(HSD_GObj* gobj, intptr_t pass)
{
    (void) gobj;
    if (pass != 2 || !C.on) {
        return;
    }
    HSD_CObjEndCurrent();   /* the frame, before what stands in it */
    mk_start();
    vm_view();
    if (C.page == P_LIST) {
        plates(C.at, C.back ? 360 : 320, C.sec);
        mk_start();
        vm_text(mc_section(C.sec), -9.5f, -9.1f, 19.0f, 0.7f, 0xBFBFBF, 17.0f, 1);
        mc_warm();
        if (C.at < 3) {   /* its shader compiles now, unseen: a page's first frame would show a stand-in for it */
            McPad p;
            memset(&p, 0, sizeof p);
            mc_live_pad(0.0f, 0.0f, 0.01f, 0, &p);   /* smaller than a pixel */
        }
    } else if (C.page >= 0 && C.page != S_RUMBLE) {
        if (C.full) {
            mc_test();
        } else if (C.cal) {
            mc_phob_page();
        } else {
            section(C.page, C.at);
            under();
            if (C.about) {
                about_page();
            }
            if (C.ask) {
                ask_page();
            }
        }
    }
    if (C.out_at < 20) {
        leaving();
    }
    mk_models();
}

/* ---- the menu's frame round it (MenMainPanel_Top), after its own animation ---- */

static const u8 bays[] = { 60, 74, 65, 70, 71, 72, 73, 75, 76 };

void mc_panel(HSD_JObj* panel)
{
    const int t = C.at, in = C.page >= 0, rumble = C.page == S_RUMBLE, base = rumble ? 3200 : 3600;
    const int shut = in ? C.full || C.cal || rumble || t >= 10 : C.page == P_LIST && C.back && t < 10;   /* no window: shut in 10 frames, open in 10 */
    const f32 bay = t < 50 ? (f32) (850 + t) : loop(t - 50, 900, 999, 920);
    HSD_TObj *upper, *title;
    int i;
    if (C.page != P_OPTIONS) {
        const int at = C.page == P_LIST && C.back ? 90 + t : in && (C.full || C.cal) ? 50 + t : t;
        mk_pose(mk_joint(panel, 41), at < 50 ? (f32) (base + at) : loop(at - 50, base + 100, base + 199, base + 120));
    }
    mk_pose(mk_joint(panel, 60), bay);
    mk_pose(mk_joint(panel, 74), bay);
    for (i = 0; i < (int) sizeof bays; i++) {
        hide(mk_joint(panel, bays[i]), i < 2 ? shut : !(rumble && (bays[i] == 70 || bays[i] == 73)));
    }
    upper = mk_tobj_of(panel, 84, 0);
    title = mk_tobj_of(panel, 85, 0);
    if (title != NULL) {
        const DISC_PTR(struct HSD_ImageDesc)* own = (const void*) title->imagetbl;
        title->imagedesc = !in ? mc_word_title(0) : !rumble ? mc_word_title(C.page < S_RUMBLE ? 1 + C.page : 4) : own != NULL ? DP(own[10]) : title->imagedesc;
    }
    if (upper != NULL && in) {
        upper->imagedesc = mc_word_title(0);
    }
}

void mc_panel_back(HSD_JObj* panel)   /* the frame as the game has it: what its animation doesn't set again */
{
    int i;
    for (i = 0; i < (int) sizeof bays; i++) {
        hide(mk_joint(panel, bays[i]), 0);
    }
}
