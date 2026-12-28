/* Options > Controllers: Mapping's sticks, triggers and keyboard, and the input test. What the controller gives and what the
 * game gets from it, drawn as it happens. SPDX-License-Identifier: GPL-2.0-or-later */
#include <math.h>
#include <string.h>
#include <mu_native.h>
#include "mu_controllers.h"
#include "mu_menu_kit.h"

int snprintf(char* dst, __SIZE_TYPE__ size, const char* format, ...);

#define PADY 1.95f
#define PADR 2.4f
#define ROW 0.76f
#define FOOT (-7.2f)
#define GATE 0x9E9EAD
#define FAINT 0x4D4D57
#define DIMMED 0.35f

static f32 least(f32 a, f32 b) { return a < b ? a : b; }

static void percent(int v, char* to) { snprintf(to, 8, "%d%%", v); }

/* A line of the table: what it says, and the stick's arrows while it is held. on: 0, as bright as the page is. */
static void line_of(int row, f32 x0, f32 x1, f32 y, const char* name, const char* lamp, f32 on)
{
    McEntry o = { 2.95f, on > 0.0f ? on : C.cap >= 0 || C.round >= 0 ? DIMMED : 1.0f, lamp, 0, 0, 0 };
    char number[8];
    if (lamp == NULL) {
        percent(mc_value(row), number);
        o.lamp = number;
    }
    mc_entry(row, x0, x1, y, ROW, name, o);
    if (C.grab == row) {
        mc_hold_arrows(x1 - 2.85f, x1 - 0.1f, y, row, 0.3f);
    }
}

/* The same for an action: what is on it, or that it listens. */
static void action_line(int act, f32 x0, f32 x1, f32 y, const char* name)
{
    const int here = C.cap == act;
    McEntry o = { 2.95f, (C.cap >= 0 && !here) || C.round >= 0 ? DIMMED : 1.0f, C.d.name[act][0] != 0 ? C.d.name[act] : "NONE", 0, 0, 0 };
    if (here) {
        o.lamp = "PRESS";
        o.red = 1;
        o.blink = !mc_blink(C.cap_at);
    }
    mc_entry(R_ACT(act), x0, x1, y, ROW, name, o);
}

/* ---- sticks ---- */

static void way_lamp(int act, f32 x, f32 y)   /* a direction's lamp, where that direction is */
{
    const f32 w = 1.62f, h = 0.46f;
    const int row = R_ACT(act), sel = C.row == row, here = C.cap == act;
    const f32 on = C.round >= 0 || (C.cap >= 0 && !here) ? DIMMED : 1.0f, dx = sel ? mc_nudge() : 0.0f;
    mc_place(row, x - w, x + w, y - h, y + h);
    if (sel) {
        mc_cursor(x - w - 0.16f, x + w + 0.16f, y - h - 0.14f, y + h + 0.14f);
    }
    if (here) {
        if (mc_blink(C.cap_at)) {
            mc_sign("PRESS", x + dx, y, w, h, 1.0f, 0, 1);
        }
    } else {
        const int none = C.d.name[act][0] == 0;
        mc_sign(none ? "NONE" : C.d.name[act], x + dx, y, w, h * least(1.15f, vm_bump(C.r[row].k)), on, none, 0);
    }
}

static void measured(f32 x, const f32* ring, int now)   /* the edge as it was measured; now: while it is */
{
    int i;
    for (i = 0; i < 32; i++) {
        const int j = (i + 1) % 32, done = ring[2 + i] > 0.5f && ring[2 + j] > 0.5f;
        const f32 a = i * VM_PI / 16, b = j * VM_PI / 16;
        mc_line(x + PADR * (ring[0] + ring[2 + i] * cosf(a)), PADY + PADR * (ring[1] + ring[2 + i] * sinf(a)),
                x + PADR * (ring[0] + ring[2 + j] * cosf(b)), PADY + PADR * (ring[1] + ring[2 + j] * sinf(b)), now ? 0.07f : 0.03f,
                now ? done ? 0x66FF80 : 0x80808C : 0x59B2BF, 1.0f, 17.67f);
        if (now && !done) {
            mc_dot(x + PADR * cosf(a), PADY + PADR * sinf(a), 0.09f, 0xFFCB4B, C.t % 40 < 25 ? 1.0f : 0.4f, 17.72f);
        }
    }
}

static void numbers(const char* what, f32 x, f32 a, f32 b, int rgb)
{
    char s[12];
    mc_words(what, x + 0.1f, -0.55f, 2.6f, 0x8C8C99, 0.42f, MC_MID);
    mc_four(a, s);
    mc_words(s, x, -1.2f, 2.8f, rgb, 0.46f, MC_MID);
    mc_four(b, s);
    mc_words(s, x, -1.95f, 2.8f, rgb, 0.46f, MC_MID);
}

void mc_sticks(int t)
{
    int w;
    for (w = 0; w < 2; w++) {
        const f32 x0 = w ? 0.3f : -13.2f, x1 = w ? 13.2f : -0.3f, x = w ? 6.75f : -6.75f;
        const int measuring = C.round == w, dead_row = w ? R_CDEAD : R_SDEAD, range_row = w ? R_CRANGE : R_SRANGE;
        const int lit_dead = C.row == dead_row && C.round < 0, lit_range = C.row == range_row && C.round < 0;
        const f32 dimmed = C.round >= 0 && !measuring ? DIMMED : 1.0f, range = mc_value(range_row) / 100.0f, dead = mc_value(dead_row) / 100.0f;
        const f32 rx = C.s.raw[2 * w] / 127.0f, ry = C.s.raw[2 * w + 1] / 127.0f;
        const int gx = w ? C.s.focus.cx : C.s.focus.sx, gy = w ? C.s.focus.cy : C.s.focus.sy, first = w ? MU_CTL_CU : MU_CTL_SU;
        mc_heading(w ? "C STICK" : "CONTROL STICK", x, 7.25f, 3.6f);
        mc_frame(x0, x1, FOOT, 6.45f, t, MC_RIM);
        if (t < 12) {
            continue;
        }
        /* the gate: its edge for the game, the range inside it, the dead zone in the middle, and the edge measured */
        mc_line(x - PADR, PADY, x + PADR, PADY, 0.02f, FAINT, 1.0f, 17.6f);
        mc_line(x, PADY - PADR, x, PADY + PADR, 0.02f, FAINT, 1.0f, 17.6f);
        mc_gate(x, PADY, PADR, 0.045f, mc_dim(GATE, dimmed), 17.6f);
        if (range < 1.0f || lit_range) {
            mc_gate(x, PADY, PADR * range, 0.05f, lit_range ? MC_LIT : mc_port_rgb[C.port], 17.68f);
        }
        if (dead > 0.0f) {
            mc_dot(x, PADY, PADR * dead, 0xFF786E, lit_dead ? 0.5f : 0.28f, 17.66f);
            mc_ring(x, PADY, PADR * dead, 0.035f, lit_dead ? MC_LIT : 0xE68075, 17.68f);
        } else if (lit_dead) {
            mc_ring(x, PADY, 0.1f, 0.03f, MC_LIT, 17.68f);
        }
        if (measuring ? C.round_roll : C.d.measured[w]) {
            measured(x, measuring ? C.s.ring : C.d.ring[w], measuring);
        }
        mc_dot(x + rx * PADR, PADY + ry * PADR, 0.17f, 0xBEBECD, 0.8f, 17.74f);
        if (C.round < 0) {
            mc_dot(x + gx / 80.0f * PADR, PADY + gy / 80.0f * PADR, 0.2f, MC_LIT, 1.0f, 17.76f);
        } else if (measuring && !C.round_roll) {
            mc_dot(x, PADY, 0.45f, 0xFFFFFF, C.t % 50 < 30 ? 0.35f : 0.1f, 17.72f);
        }
        numbers("Game", x - 6.3f, mc_melee(gx), mc_melee(gy), MC_WHITE);
        numbers("Stick", x + 3.5f, rx, ry, MC_GREY);
        way_lamp(first, x, PADY + 3.45f);
        way_lamp(first + 1, x, PADY - 3.3f);
        way_lamp(first + 2, x - 4.4f, PADY);
        way_lamp(first + 3, x + 4.4f, PADY);
        if (t < 14) {
            continue;
        }
#define LINE(i) (FOOT + ROW * (5 - 2 * (i)))
        mc_rule(x - 6.45f, x + 6.45f, FOOT + 6 * ROW, 0.04f, MC_RIM);
        mc_post(x, FOOT + (w ? 4 : 0) * ROW, FOOT + 6 * ROW, 0.04f, MC_RIM);
        if (!w) {
            const int modifier = C.d.name[MU_CTL_STICKMOD][0] != 0;
            action_line(MU_CTL_STICKMOD, x0, x, LINE(0), "Modifier");
            line_of(R_PUSH, x, x1, LINE(0), "Push", NULL, modifier && C.cap < 0 && C.round < 0 ? 1.0f : 0.45f);
            line_of(R_SDEAD, x0, x, LINE(1), "Dead zone", NULL, 0.0f);
            line_of(R_SRANGE, x, x1, LINE(1), "Range", NULL, 0.0f);
            line_of(R_LISTS, x0, x, LINE(2), "List", "STICKS", 0.0f);
            line_of(R_SROUND, x, x1, LINE(2), "Calibrate", C.d.measured[0] ? "DONE" : "START", 0.0f);
        } else {
            line_of(R_CDEAD, x0, x, LINE(0), "Dead zone", NULL, 0.0f);
            line_of(R_CRANGE, x, x1, LINE(0), "Range", NULL, 0.0f);
            line_of(R_CROUND, x0, x1, LINE(1), "Calibrate", C.d.measured[1] ? "DONE" : "START", 0.0f);
            line_of(R_RESET, x0, x1, LINE(2), "All as at first", "RESET", 0.0f);
        }
    }
}

/* ---- triggers: each beside its own travel, grey what it reads, bright what the game gets, and the marks it is set to ---- */

#define BAR0 (-1.75f)
#define BAR1 5.55f
#define DOWN(v) (BAR1 - (BAR1 - BAR0) * (v))   /* the travel runs down, as the trigger does */

static void travel_mark(int row, f32 bx, f32 v, const char* word, int on, int right)
{
    const f32 y = DOWN(v), half = 0.62f;
    const int rgb = !on ? 0x52525C : C.row == row ? MC_LIT : 0xD9D9E6;
    mc_flat(bx + (right ? 0.3f : -0.3f), y, half + 0.3f, 0.045f, rgb, 1.0f, 17.7f);
    mc_words(word, right ? bx + half + 0.75f : bx - half - 2.75f, vm_clamp(y, BAR0 + 0.1f, BAR1 - 0.1f), 2.0f, rgb, 0.44f, right ? MC_LEFT : MC_RIGHT);
}

void mc_triggers(int t)
{
    int w;
    for (w = 0; w < 2; w++) {
        const f32 x0 = w ? 0.3f : -13.2f, x1 = w ? 13.2f : -0.3f, x = w ? 6.75f : -6.75f, side = w ? -1.0f : 1.0f;
        const f32 bx = x + 1.35f * side, tx = x - 3.85f * side, half = 0.62f;
        const int light = w ? MU_CTL_RA : MU_CTL_LA, click = w ? MU_CTL_R : MU_CTL_L;
        const int start_row = w ? R_RSTART : R_LSTART, click_row = w ? R_RCLICK : R_LCLICK, top_row = w ? R_RTOP : R_LTOP, dep_row = w ? R_RDEP : R_LDEP;
        const int own = mc_travels(light), clicks = mc_travels(click), full = C.s.focus.actions >> click & 1, gets = w ? C.s.focus.r : C.s.focus.l;
        const f32 raw = C.s.depth[light] / 255.0f, start = mc_value(start_row) / 100.0f, top = own ? mc_value(top_row) / 100.0f : 1.0f;
        const f32 v = full ? 1.0f : own ? raw < start ? 0.0f : least(raw, top) : raw > 0.0f ? mc_value(dep_row) / 100.0f : 0.0f;
        const int more = own ? top_row : dep_row, has = C.d.name[light][0] != 0;
        const f32 on = C.cap >= 0 ? DIMMED : 1.0f, more_on = C.cap >= 0 || !has ? 0.45f : 1.0f;
        const char* more_name = own ? "Goes up to" : "Presses";
        char s[16];
        mc_heading(w ? "R TRIGGER" : "L TRIGGER", x, 7.25f, 3.0f);
        mc_frame(x0, x1, FOOT, 6.45f, t, MC_RIM);
        if (t < 12) {
            continue;
        }
        mc_line(tx - 1.9f, -0.05f, tx + 1.9f, -0.05f, 0.03f, 0x666673, 1.0f, 17.6f);
        mc_cap(w ? CAP_R : CAP_L, tx, 3.0f - 1.1f * raw, 2.15f, full);
        mc_words(full ? "Full press" : gets >= 43 ? "Light shield" : gets > 0 ? "Too light" : "Let go", tx - 2.0f, -0.8f, 4.0f,
                 full ? MC_LIT : gets >= 43 ? MC_WHITE : MC_GREY, 0.54f, MC_MID);
        snprintf(s, sizeof s, "%d of 140", gets);
        mc_words(s, tx - 1.55f, -1.65f, 3.1f, MC_GREY, 0.46f, MC_MID);

        vm_box(bx - half, BAR0, bx + half, BAR1, MC_Z, 0x1A1A1F, 1.0f);
        if (raw > 0.0f) {
            vm_box(bx - half, DOWN(raw), bx + half, BAR1, MC_Z, 0x666675, 1.0f);
        }
        if (v > 0.0f) {
            vm_box(bx - half * 0.62f, DOWN(v), bx + half * 0.62f, BAR1, 17.67f, full ? MC_LIT : mc_port_rgb[C.port], 1.0f);
        }
        mc_edge(bx - half, bx + half, BAR0, BAR1, GATE, 0.04f);
        travel_mark(start_row, bx, start, "Start", own, 0);
        travel_mark(click_row, bx, mc_value(click_row) / 100.0f, "Click", clicks && !(own && strcmp(C.d.name[light], C.d.name[click]) == 0 && top < 1.0f), 1);
        if (own) {
            travel_mark(top_row, bx, top, "Most", 1, 0);
        } else {
            travel_mark(dep_row, bx, mc_value(dep_row) / 100.0f, "Press", has, 0);
        }
        if (t < 14) {
            continue;
        }
        mc_rule(x - 6.45f, x + 6.45f, FOOT + 6 * ROW, 0.04f, MC_RIM);
        mc_post(x, FOOT, FOOT + 6 * ROW, 0.04f, MC_RIM);
        action_line(light, x0, x, LINE(0), "Light press");
        action_line(click, x, x1, LINE(0), "Click");
        line_of(start_row, x0, x, LINE(1), "Starts at", NULL, C.cap >= 0 ? DIMMED : own ? 1.0f : 0.45f);
        line_of(click_row, x, x1, LINE(1), "Clicks at", NULL, C.cap >= 0 ? DIMMED : clicks ? 1.0f : 0.45f);
        if (!w) {
            line_of(R_LISTS, x0, x, LINE(2), "List", "TRIGGERS", on);
            line_of(more, x, x1, LINE(2), more_name, NULL, more_on);
        } else {
            line_of(more, x0, x, LINE(2), more_name, NULL, more_on);
            line_of(R_RESET, x, x1, LINE(2), "Defaults", "RESET", on);
        }
    }
}

void mc_depth_bar(f32 x, f32 y, f32 w, int act)   /* an input with travel, on a button: how far it is, and where it counts */
{
    const f32 now = C.s.depth[act] / 255.0f, at = C.d.depth[act] / 100.0f;
    const int held = C.grab == R_LEVEL;
    char s[8];
    y += 0.25f;
    vm_box(x - w, y - 0.2f, x + w, y + 0.2f, MC_Z, 0x1A1A1F, 1.0f);
    if (now > 0.0f) {
        vm_box(x - w, y - 0.2f, x - w + 2 * w * now, y + 0.2f, MC_Z, now >= at ? MC_LIT : 0x80808F, 1.0f);
    }
    mc_edge(x - w, x + w, y - 0.2f, y + 0.2f, GATE, 0.03f);
    mc_flat(x - w + 2 * w * at, y, 0.05f, 0.27f, MC_LIT, 1.0f, 17.7f);
    percent(C.d.depth[act], s);
    mc_words(s, x - w, y - 0.68f, 2 * w, held ? MC_LIT : MC_GREY, 0.44f, MC_MID);
    if (held) {
        mc_hold_arrows(x - w - 0.35f, x + w + 0.35f, y, R_LEVEL, 0.28f);
    }
}

/* ---- the keyboard: a box controller, seen from above, with a key for each of its buttons ---- */

#define BS 0.0172f
#define BX(px) (((px) - 746) * BS)
#define BY(py) ((412 - (py)) * BS - 0.33f)

void mc_keyboard(int t)
{
    static const struct { u8 act; s8 sx, sy; const char* word; } said[] = {
        { MU_CTL_L, 0, -1, "L" }, { MU_CTL_SL, 0, -1, "Left" }, { MU_CTL_SD, 0, -1, "Down" }, { MU_CTL_SR, 0, 1, "Right" }, { MU_CTL_START, 0, 1, "START" },
        { MU_CTL_R, -1, 0, "R" }, { MU_CTL_Y, 0, -1, "Y" }, { MU_CTL_LIGHT, 0, -1, "Light" }, { MU_CTL_MID, 0, -1, "Mid" }, { MU_CTL_B, -1, 0, "B" },
        { MU_CTL_X, 0, 1, "X" }, { MU_CTL_Z, 0, 1, "Z" }, { MU_CTL_SU, 0, 1, "Up" }, { MU_CTL_CU, -1, 0, "C up" }, { MU_CTL_CR, 1, 0, "C right" },
        { MU_CTL_CL, -1, 0, "C left" }, { MU_CTL_A, 1, 0, "A" }, { MU_CTL_CD, 0, 1, "C down" }, { MU_CTL_MODX, 0, -1, "Mod X" }, { MU_CTL_MODY, 0, 1, "Mod Y" },
    };
    const int act = C.row >= R_ACT0 && C.row < R_ACT0 + MU_CTL_ACTIONS ? C.row - R_ACT0 : -1, rgb = mc_port_rgb[C.port];
    const McEntry back = { 2.4f, C.cap >= 0 ? DIMMED : 1.0f, "RESET", 0, 0, 0 };
    int a, i;
    mc_heading("BOX", 0.0f, 7.25f, 2.8f);
    mc_frame(-13.35f, 13.35f, FOOT, 6.62f, t, MC_RIM);
    if (t < 11) {
        return;
    }
    for (a = 0; a < MU_CTL_ACTIONS; a++) {
        const f32 x = BX(mc_key_at[a][0]), y = BY(mc_key_at[a][1]), r = (a >= MU_CTL_DU && a <= MU_CTL_DR ? 35 : 52) * BS;
        if (mc_key_at[a][0] == 0) {
            continue;
        }
        mc_place(R_ACT(a), x - r, x + r, y - r, y + r);
        if (a == act) {
            const f32 s = r * least(1.35f, vm_bump(C.r[C.row].k)) + 0.2f;
            mc_dot(x + mc_nudge(), y, s, 0xFFA028, 1.0f, 17.66f);
            mc_ring(x + mc_nudge(), y, s, 0.05f, 0xFFE68C, 17.67f);
        }
    }
    mc_box_back(BX(746), BY(412), 766 * BS, 395 * BS, rgb);
    for (a = 0; a < MU_CTL_ACTIONS; a++) {
        const int small = a >= MU_CTL_DU && a <= MU_CTL_DR, listens = C.cap == a, lit = listens || (C.s.focus.actions >> a & 1);
        const f32 x = BX(mc_key_at[a][0]), y = BY(mc_key_at[a][1]), r = small ? 35.0f : 52.0f;
        if (mc_key_at[a][0] == 0) {
            continue;
        }
        mc_key(x, y, r * BS, small, 0xD6D6E6, lit ? 0.95f : a == act ? 0.3f : 0.45f, lit);
        if (!listens) {
            const char* n = C.d.name[a][0] != 0 ? C.d.name[a] : "NONE";
            const f32 wide = mk_block_width(n), h = least(r * 0.74f, r * 1.62f * 20.0f / wide), w = wide * h / 20.0f * BS;
            const int ink = lit ? 0x201400 : 0xD6D6E6;
            mk_flat(MK_LETTERS, 0.0f);
            mk_color(ink >> 16 & 255, ink >> 8 & 255, ink & 255);
            mk_block_wide(n, x - w * 0.5f, x + w * 0.5f, y, 17.7f, h * 0.8f * BS);
        }
    }
    for (i = 0; i < (int) (sizeof said / sizeof said[0]); i++) {
        const int sx = said[i].sx, sy = said[i].sy;
        const f32 x = BX(mc_key_at[said[i].act][0]) + sx * 1.15f, y = BY(mc_key_at[said[i].act][1]) - sy * (sy > 0 ? 1.45f : 1.25f);
        mc_words(said[i].word, sx > 0 ? x : sx < 0 ? x - 3.0f : x - 1.5f, y, 3.0f, said[i].act == act ? MC_LIT : C.cap >= 0 ? 0x666666 : MC_GREY, 0.46f,
                 sx > 0 ? MC_LEFT : sx < 0 ? MC_RIGHT : MC_MID);
    }
    mc_words("D-pad", BX(683) - 3.85f, BY(150), 3.0f, MC_GREY, 0.46f, MC_RIGHT);
    if (C.cap >= 0 && mc_blink(C.cap_at)) {
        mc_sign("PRESS", BX(mc_key_at[C.cap][0]), BY(mc_key_at[C.cap][1]), 1.5f, 0.42f, 1.0f, 0, 1);
    }
    if (t < 14) {
        return;
    }
    mc_numeral(C.port, -12.2f, -6.1f, 0.5f, 0.56f);
    mc_sign(mc_lamp(mc_dev()), -9.4f, -6.1f, 2.1f, 0.5f * least(1.15f, vm_bump(C.port_k)), 1.0f, 0, 0);
    if (act >= 0) {
        const int none = C.d.name[act][0] == 0;
        if (C.cap < 0) {
            mc_sign(none ? "NONE" : C.d.name[act], -11.3f, -4.1f, 1.35f, 0.5f, 1.0f, none, 0);
        } else if (mc_blink(C.cap_at)) {
            mc_sign("PRESS", -11.3f, -4.1f, 1.35f, 0.5f, 1.0f, 0, 1);
        }
        mc_side_arrow(-9.55f + (C.cap >= 0 ? 0.0f : 0.3f * vm_push(C.r[C.row].k)), -4.1f, 0.38f, 1);
        mc_cap(mc_act_cap(act), -8.15f, -4.1f, 0.92f, 1);
    }
    mc_edge(7.75f, 12.95f, -6.75f, -5.35f, MC_RIM, 0.04f);
    mc_entry(R_RESET, 7.75f, 12.95f, -6.05f, 0.7f, "Defaults", back);
}

/* ---- the test: Rumble's four frames, each controller as the game reads it, all at once ---- */

static void plot(f32 x, f32 y, f32 r, int vx, int vy, int port, int c)   /* a stick's place in its gate, with where it has just been */
{
    char s[12];
    int i;
    mc_gate(x, y, r, 0.04f, 0x80808F, 17.6f);
    mc_line(x - r, y, x + r, y, 0.02f, FAINT, 1.0f, 17.6f);
    mc_line(x, y - r, x, y + r, 0.02f, FAINT, 1.0f, 17.6f);
    for (i = 0; i < C.trail_n; i++) {
        const signed char* p = &C.trail[port][(C.t + 40 - C.trail_n + 1 + i) % 40][c * 2];
        mc_flat(x + p[0] / 80.0f * r, y + p[1] / 80.0f * r, 0.05f, 0.05f, mc_port_rgb[port], i / (f32) C.trail_n * 0.7f, MC_Z);
    }
    mc_flat(x + vx / 80.0f * r, y + vy / 80.0f * r, 0.13f, 0.13f, MC_LIT, 1.0f, MC_Z);
    mc_four(mc_melee(vx), s);
    mc_words(s, x - r - 0.1f, y - r - 0.62f, 2 * r + 0.3f, MC_GREY, 0.46f, MC_LEFT);
    mc_four(mc_melee(vy), s);
    mc_words(s, x - r - 0.1f, y - r - 1.42f, 2 * r + 0.3f, MC_GREY, 0.46f, MC_LEFT);
}

void mc_test(void)
{
    const int t = C.at;
    int i, k;
    mc_heading("INPUT TEST", -8.6f, 7.25f, 3.4f);
    for (i = 0; i < 2; i++) {
        const f32 x = i ? 10.2f : 5.2f;
        const int hot = C.hot[i] < 20;
        mc_words(i ? "Clip" : "Menu", x - 2.3f, 7.25f, 2.2f, MC_GREY, 0.54f, MC_LEFT);
        mc_sign(C.s.option[i ? MU_CTL_CLIP : MU_CTL_MENU] ? "ON" : "OFF", x + 0.9f, 7.25f, 1.3f, 0.42f, hot ? 1.0f : DIMMED, !hot, 0);
    }
    for (i = 0; i < 4; i++) {
        const f32 x = -10.05f + 6.7f * i, y = 4.15f, w = 2.95f;
        const int d = C.ports[i], ok = d != 0 && mc_here(d), rgb = ok ? mc_port_rgb[i] : 0x808080;
        const MuControllerPad* p = &C.s.pad[i];
        McPad pad;
        mc_reading(&pad, p);
        mc_frame(x - 3.2f, x + 3.2f, FOOT, 6.45f, t, p->actions != 0 || pad.stick_lit || pad.c_lit ? MC_LIT : MC_RIM);
        if (t < 10 + i) {
            continue;
        }
        mc_cord_up(x, y + w * 784 / 1204 - 0.08f, 6.45f);
        mc_live_pad(x, y, w, rgb, &pad);
        if (!ok) {
            mc_red_x(x, y, 1.5f);
        }
        mc_numeral(i, x - 2.6f, 1.55f, 0.42f, 0.46f);
        if (d == 0) {
            continue;
        }
        mc_sign(mc_lamp(d), x + 0.55f, 1.55f, 2.0f, 0.42f, ok ? 1.0f : 0.6f, !ok, 0);
        plot(x - 1.62f, -0.75f, 1.25f, p->sx, p->sy, i, 0);
        plot(x + 1.62f, -0.75f, 1.25f, p->cx, p->cy, i, 1);
        for (k = 0; k < 2; k++) {
            const f32 v = (k ? p->r : p->l) / 140.0f, half = 1.15f, bx = x + (k ? 1.62f : -1.62f) + 0.22f, by = -4.9f;
            mc_words(k ? "R" : "L", bx - 1.72f, by, 0.8f, MC_GREY, 0.5f, MC_LEFT);
            mc_edge(bx - half, bx + half, by - 0.2f, by + 0.2f, 0x666673, 0.025f);
            if (v > 0.0f) {
                vm_box(bx - half, by - 0.18f, bx - half + 2 * half * v, by + 0.18f, MC_Z, p->actions >> (k ? MU_CTL_R : MU_CTL_L) & 1 ? MC_LIT : rgb, 1.0f);
            }
        }
        if (C.s.does[i] >= 0 && C.s.pressed[i][0] != 0) {
            char s[40];
            snprintf(s, sizeof s, "%s: %s", C.s.pressed[i], mc_label(C.s.does[i]));
            mc_words(s, x - 3.05f, -6.72f, 6.1f, MC_WHITE, 0.5f, MC_LEFT);
        }
    }
    if (C.leave > 0) {
        mc_wait((60 - C.leave) / 60.0f);
    }
    mc_two("Press the buttons, move the sticks.", "Hold B: Back");
}
