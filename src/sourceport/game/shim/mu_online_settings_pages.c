/* The online settings' pages (docs/online-settings-mockup-2026-12-24.md): the list of three on Melee's plates; Delay, Custom Rules'
 * rows over one picture of frames; Slippi, Name Entry's box over three photos; CRT Recomp, one big picture of a match beside its
 * settings; YouGame's sign-in; the details, and the menu's frame round them. SPDX-License-Identifier: GPL-2.0-or-later */
#include <math.h>
#include <string.h>
#include <sysdolphin/baselib/cobj.h>
#include <sysdolphin/baselib/displayfunc.h>
#include <sysdolphin/baselib/dobj.h>
#include <sysdolphin/baselib/gobj.h>
#include <sysdolphin/baselib/jobj.h>
#include <sysdolphin/baselib/mobj.h>
#include <sysdolphin/baselib/tobj.h>
#include <mu_native.h>
#include "mu_menu_kit.h"
#include "mu_online_settings.h"

int snprintf(char* dst, __SIZE_TYPE__ size, const char* format, ...);

enum { CHOSEN = 0xFFD959, NIGHT = 0x080A24, LINE = 0x6B7394, EDGE = 0xFFD140, INK = 0x1A1A47, STAY = MU_ONLINE_VARIABLE + 1 };

typedef struct { f32 a, b, v; int at, on; } Move;   /* a value on its way */
static struct { Move lane[2 * STAY + 1]; } P;
MU_EXCLUSIONS(online_pages, MU_EXCLUDE(P))

static f32 least(f32 a, f32 b) { return a < b ? a : b; }
static f32 most(f32 a, f32 b) { return a > b ? a : b; }

static f32 move(Move* m, f32 to)   /* there in 10 frames, as the rules' dial */
{
    if (!m->on || O.t < m->at) {
        m->on = 1;
        m->a = m->b = m->v = to;
        m->at = O.t - 99;
    } else if (fabsf(m->b - to) > 1e-6f) {
        m->a = m->v;
        m->b = to;
        m->at = O.t;
    }
    m->v = O.t - m->at >= 10 ? m->b : vm_mix(m->a, m->b, vm_turn((f32) (O.t - m->at)));
    return m->v;
}

static void hide(HSD_JObj* j, int on)   /* with all that hangs on it */
{
    if (j != NULL) {
        if (on) {
            HSD_JObjSetFlagsAll(j, JOBJ_HIDDEN);
        } else {
            HSD_JObjClearFlagsAll(j, JOBJ_HIDDEN);
        }
    }
}
static void hide_mesh(HSD_JObj* j, int mesh, int on)
{
    HSD_DObj* d = j != NULL ? HSD_JObjGetDObj(j) : NULL;
    for (; d != NULL && mesh > 0; mesh--) {
        d = d->next;
    }
    if (d != NULL) {
        if (on) {
            HSD_DObjSetFlags(d, DOBJ_HIDDEN);
        } else {
            HSD_DObjClearFlags(d, DOBJ_HIDDEN);
        }
    }
}

static void put(HSD_JObj* j, f32 x, f32 y, f32 z)
{
    HSD_JObjSetTranslateX(j, x);
    HSD_JObjSetTranslateY(j, y);
    HSD_JObjSetTranslateZ(j, z);
}
static void size(HSD_JObj* j, f32 x, f32 y)
{
    HSD_JObjSetScaleX(j, x);
    HSD_JObjSetScaleY(j, y);
}

/* A model as it stands, darker: its materials' colours for this once. */
typedef struct { HSD_Material* m[48]; GXColor was[48]; int n; } Tint;
static void darken(HSD_JObj* j, f32 k, Tint* t)
{
    for (; j != NULL; j = j->next) {
        HSD_DObj* d;
        for (d = HSD_JObjGetDObj(j); d != NULL; d = d->next) {
            HSD_Material* m = d->mobj != NULL ? d->mobj->mat : NULL;
            if (m != NULL && t->n < 48) {
                t->m[t->n] = m;
                t->was[t->n++] = m->diffuse;
                m->diffuse.r = (u8) (m->diffuse.r * k);
                m->diffuse.g = (u8) (m->diffuse.g * k);
                m->diffuse.b = (u8) (m->diffuse.b * k);
            }
        }
        if (!(j->flags & JOBJ_INSTANCE)) {
            darken(j->child, k, t);
        }
    }
}
static void show(HSD_JObj* j, f32 k)
{
    Tint t;
    t.n = 0;
    if (k < 1.0f) {
        darken(j, k, &t);
    }
    mk_show(j, 0.0f, 0.0f);
    while (t.n-- > 0) {
        t.m[t.n]->diffuse = t.was[t.n];
    }
}

/* ---- words, digits, lines ---- */

void os_mc(const char* s, f32 x, f32 y, f32 w, int rgb, f32 k, int how, f32 z) { mc_text(s, x, y + 0.5f, w, rgb, k, how, z); }
#define names os_mc

static void two(const char* a, const char* b)
{
    vm_text(a, -9.2f, -7.86f, 18.4f, 0.64f, 0xBFBFBF, 17.0f, 1);
    vm_text(b, -9.2f, -9.12f, 18.4f, 0.5f, MC_GOLD, 17.0f, 1);
}

static void digit(int n, f32 x, f32 y, f32 k, int rgb, f32 a, f32 z)   /* the rules' own */
{
    const HSD_TObj* t = mk_tobj_of(O.digits, 1, 0);
    const DISC_PTR(struct HSD_ImageDesc)* at = t != NULL ? (const void*) t->imagetbl : NULL;
    if (at == NULL || DP(at[n]) == NULL) {
        return;
    }
    mk_flat(MK_LETTERS, 0.0f);
    mk_image(DP(at[n]));
    mk_color4(rgb >> 16 & 255, rgb >> 8 & 255, rgb & 255, (int) (255.0f * vm_clamp(a, 0.0f, 1.0f)));
    mk_quad(x - 0.42f * k, y + 0.56f * k, x + 0.42f * k, y - 0.56f * k, z, 0.0f, 0.0f, 1.0f, 1.0f);
}

/* A word in the screens' block letters: h as the mockup's, 0.8 of a letter's height. */
static void ink(const char* s, f32 x, f32 y, f32 h, f32 wide, int rgb, f32 a, f32 z)
{
    const f32 w = least(mk_block_width(s) / 20.0f * h, wide);
    mk_flat(MK_LETTERS, 0.0f);
    mk_color4(rgb >> 16 & 255, rgb >> 8 & 255, rgb & 255, (int) (255.0f * vm_clamp(a, 0.0f, 1.0f)));
    mk_block_wide(s, x - w, x + w, y, z, 1.6f * h);
}
static void dark(const char* s, f32 x, f32 y, f32 h, int rgb) { ink(s, x, y, h, 7.4f, rgb, 1.0f, 17.8f); }

static void capitals(const char* s, char* to, int n)   /* a name in those letters, without what they don't have */
{
    int k = 0;
    for (; *s != 0 && k < n - 1; s++) {
        const char one[2] = { (char) (*s >= 'a' && *s <= 'z' ? *s - 32 : *s), 0 };
        if (*s == ' ' || mk_block_width(one) > 4.1f) {
            to[k++] = one[0];
        }
    }
    to[k] = 0;
}

static void triangle(f32 x, f32 y, f32 s, int w, f32 z)
{
    mk_flat(MK_SHAPES, 0.0f);
    GXBegin(GX_TRIANGLES, GX_VTXFMT0, 3);
    GXPosition3f32(x - w * s * 0.5f, y + s, z); GXColor4u8(255, 204, 51, 255);
    GXPosition3f32(x + w * s * 0.6f, y, z); GXColor4u8(255, 204, 51, 255);
    GXPosition3f32(x - w * s * 0.5f, y - s, z); GXColor4u8(255, 204, 51, 255);
    GXEnd();
}

static void gold_edge(f32 x, f32 y, f32 w, f32 h, f32 z)
{
    const f32 q = 0.07f + 0.35f * (vm_pulse(O.t) - 1.0f);
    int d;
    for (d = -1; d < 2; d += 2) {
        mc_flat(x, y + d * h, w + q, q, EDGE, 1.0f, z);
        mc_flat(x + d * w, y, q, h + q, EDGE, 1.0f, z);
    }
}

static void place(int row, f32 x0, f32 x1, f32 y0, f32 y1)
{
    f32* b = O.box[row];
    b[0] = x0;
    b[1] = x1;
    b[2] = y0;
    b[3] = y1;
    O.has[row] = 1;
}

/* ---- Delay: Custom Rules. Each setting is one of its rows (MenMainCursorRl_Top): the plate with the name, the turning knob, the window ---- */

static void rule_row(int row, f32 x, f32 y)
{
    const f32 k = 0.9f, wide = 8.5f, push = vm_push(O.k[row]);
    const int on = O.row == row, held = O.grab == row, arrows = on && (held || os_choices(row) == 2), n = on ? 49 : 24, f = (on ? 25 : 0) + O.on_at;
    HSD_JObj* m = O.rule;
    HSD_TObj* t;
    HSD_ImageDesc* name = os_rule_name(row);
    mk_pose(m, (f32) (O.t % 200));
    mk_pose(mk_joint(m, 2), (f32) (f < n ? f : n));
    mk_pose(mk_joint(m, 7), on ? 1.0f : 0.0f);
    mk_pose(mk_joint(m, 16), (f32) (O.t % 100));
    t = mk_tobj_of(m, 7, 0);
    if (t != NULL && name != NULL) {
        t->imagedesc = name;
    }
    hide(mk_joint(m, 8), 1);
    hide(mk_joint(m, 13), !arrows);
    hide(mk_joint(m, 16), !on);
    put(m, x, y, 18.7f);
    HSD_JObjSetScaleX(m, k);
    HSD_JObjSetScaleY(m, k);
    HSD_JObjSetScaleZ(m, k);
    put(mk_joint(m, 5), 13.7f, 0.0f, 0.0f);
    put(mk_joint(m, 13), 0.0f, 0.0f, 0.0f);
    put(mk_joint(m, 14), wide - 0.58f + (O.way[row] > 0 ? 0.3f * push : 0.0f), 0.06f, 0.1f);
    put(mk_joint(m, 15), 0.38f - (O.way[row] < 0 ? 0.3f * push : 0.0f), -0.06f, 0.1f);
    mk_show(m, 0.0f, 0.0f);
    place(row, x - 10.9f * k, x + wide * k, y - 0.75f * k, y + 0.75f * k);
}

static void says(int row, int v, f32 x, f32 y, f32 a)
{
    const char* w = os_word(row, v);
    const int rgb = O.row == row ? CHOSEN : 0xEBEBEB;
    if (w[1] == 0) {
        digit(w[0] - '0', x, y, 1.22f * 0.9f, rgb, a, 19.0f);
    } else {
        ink(w, x, y, 0.72f * 0.9f, 4.0f, rgb, a, 18.95f);
    }
}
static void value(int row, f32 x, f32 y)   /* what the window says; a new one comes in from the side it was turned to, in Melee's 4 frames */
{
    const f32 k = 0.9f, q = O.k[row] < 4 ? (O.k[row] + 1) / 5.0f : 1.0f;
    if (q < 1.0f) {
        says(row, O.old[row], x + (4.25f - O.way[row] * 1.6f * q) * k, y, 1.0f - q);
    }
    says(row, O.v[row], x + (4.25f + O.way[row] * 1.6f * (1.0f - q)) * k, y, q);
}

#define COL(i) (-2.5f + (i) * 1.52f)

static void lane(Move* m, const char* who, f32 y, int n, int rgb, int save)   /* one kind of match: from the press to the frame it counts on */
{
    const int f = O.t % 150 - 24, lit = f >= 0 && f < 14;   /* the press they all show: at 0, then a frame of the game every 12 of these */
    const f32 to = move(m, (f32) n), end = to * 12.0f, head = f < 0 ? 0.0f : least(f / 12.0f, to), x0 = COL(0);
    const f32 land = f >= end && f < end + 10.0f ? 1.0f - (f - end) / 10.0f : 0.0f, half = lit && f < 6 ? 0.54f : 0.62f;
    int q;
    names(who, -11.5f, y, 7.8f, MC_WHITE, 0.5f, MC_LEFT, 18.9f);
    if (to > 0.0f) {
        vm_box(x0, y - 0.24f, COL(to), y + 0.24f, 18.8f, 0x2B3661, 1.0f);
    }
    if (f < 100 && head > 0.0f) {
        vm_box(x0, y - 0.24f, COL(head), y + 0.24f, 18.82f, 0x6680F2, 1.0f);
    }
    for (q = 0; q < 5 && save; q++) {
        mc_flat(COL(to) + 0.75f + q * 0.27f, y, 0.07f, 0.06f, rgb, 1.0f, 18.82f);
    }
    if (to > 0.02f) {
        const f32 k = 1.0f + 0.15f * land;
        mc_flat(COL(to), y, 0.56f * k, 0.62f * k, rgb, 1.0f, 18.94f);
        digit((int) (to + 0.5f), COL(to), y, 1.1f, 0x0D0A00, 1.0f, 18.94f);
    }
    mc_dot(x0, y, half * 0.822f, lit ? 0xFFFFFF : 0x73F2BF, 1.0f, 18.96f);   /* the A button: a thin rim, and see-through as the controller's parts */
    mc_dot(x0, y, half * 0.753f, lit ? 0x83764E : 0x3D7E72, 1.0f, 18.96f);
    ink("A", x0, y, half * 0.66f, 1.0f, lit ? 0x201400 : 0x73F2BF, 1.0f, 18.96f);
}

static void delay_page(int t)
{
    static const f32 rows[STAY] = { 6.35f, 4.6f, 2.85f, 1.1f };
    static const struct { s16 ping; u8 n; } at[3] = { { 48, 2 }, { 200, 3 }, { 270, 4 } };
    const int n = O.v[MU_ONLINE_DELAY], row = O.row < STAY ? O.row : 0, q = O.t / 150 % 3, green = 0x73FFB8, gold = 0xFFC733;
    Move* m = &P.lane[2 * row];
    char s[32];
    int i;
    if (t < 10) {
        return;
    }
    for (i = 0; i < STAY; i++) {
        rule_row(i, 1.1f, rows[i]);
        value(i, 1.1f, rows[i]);
    }
    if (t < 14) {
        return;
    }
    mc_flat(0.0f, -3.55f, 12.2f, 2.75f, LINE, 1.0f, 18.4f);
    mc_flat(0.0f, -3.55f, 12.13f, 2.68f, NIGHT, 1.0f, 18.5f);
    for (i = 1; i < 10; i++) {
        digit(i, COL(i), -1.55f, 0.95f, 0x808599, 1.0f, 18.9f);
        mc_flat(COL(i), -4.1f, 0.025f, 1.75f, 0x4D5273, 0.8f, 18.6f);
    }
    if (row == MU_ONLINE_OFFLINE || row == MU_ONLINE_DELAY) {
        lane(&P.lane[2 * STAY], row == MU_ONLINE_DELAY ? "Online" : "Offline", -4.1f, O.v[row], gold, 0);
    } else if (row == MU_ONLINE_AUTO) {
        const int on = O.v[row];
        snprintf(s, sizeof s, "This build, %d ms", at[q].ping);
        lane(m, on ? s : "This build", -3.3f, on ? at[q].n : n, on ? green : gold, 0);
        lane(m + 1, "Slippi", -4.95f, n, gold, 0);
    } else if (O.v[row] && n > 1) {
        lane(m, "Good connection", -3.3f, n - 1, green, 1);
        lane(m + 1, "Any other", -4.95f, n, gold, 0);
    } else {
        lane(&P.lane[2 * STAY], "Every connection", -4.1f, n, gold, 0);
    }
}

/* ---- Slippi: the account in Name Entry's box (MenMainConEtNw_Top), and three photos ---- */

static void name_box(f32 y, f32 sx, f32 sy, int frame, f32 lit)
{
    static const u8 off[] = { 1, 2, 4, 6, 13 };
    HSD_JObj* m = O.box_model;
    int i;
    mk_pose(m, (f32) frame);
    for (i = 0; i < (int) sizeof off; i++) {
        hide(mk_joint(m, off[i]), 1);
    }
    put(mk_joint(m, 12), 0.0f, y, 17.0f);
    size(mk_joint(m, 12), sx, sy);
    show(m, lit);
}

static void lamp(int row, f32 x, f32 y, f32 most_, f32 h, int right)   /* the setting's word, lit, and the arrows while it is held */
{
    const int v = O.v[row], low = os_low(row), off = row == MU_ONLINE_CHAT ? v == 2 : v == 0;
    const char* s = os_word(row, v);
    const f32 w = vm_clamp(mk_block_width(s) * 6.4f + 40.0f, 130.0f, 480.0f), half = least(most_, h * w / 136.0f), at = right ? x - half : x;
    int d;
    mc_sign(s, at, y, most_, h, 1.0f, off, 0);
    for (d = -1; d < 2 && O.grab == row; d += 2) {
        if (v + d >= low && v + d < low + os_choices(row)) {
            triangle(at + d * (half + 0.25f + (O.way[row] == d ? 0.25f * vm_push(O.k[row]) : 0.0f)), y, 0.3f, d, 17.7f);
        }
    }
}

static void slippi_page(int t)
{
    static const u8 rows[3] = { MU_ONLINE_SUGGEST, MU_ONLINE_CHAT, MU_ONLINE_SPECTATORS };
    const int in = O.s.slippi == MU_SLIPPI_IN, chosen = O.row == OR_ACCOUNT;
    char s[32];
    f32 up;
    int i;
    if (t < 10) {
        return;
    }
    up = 12.0f * (1.0f - vm_slide(t - 10));
    name_box(4.35f + up, 1.42f, 1.25f, 19, chosen ? 1.0f : 0.8f);
    if (t >= 19) {
        capitals(in ? O.s.slippi_name : O.s.slippi == MU_SLIPPI_LOOKING ? "LOOKING" : "LOG IN", s, sizeof s);
        dark(s, 0.0f, 4.35f, 0.9f, in ? INK : 0x595999);
        names(in ? "Slippi account" : "Slippi account: not logged in", -8.2f, 6.55f, 12.0f, chosen ? CHOSEN : MC_GREY, 0.54f, MC_LEFT, 17.75f);
        if (in) {
            names(O.s.slippi_code, 0.0f, 6.55f, 8.2f, MC_WHITE, 0.54f, MC_RIGHT, 17.75f);
        }
        if (chosen) {
            gold_edge(0.0f, 4.35f, 8.5f, 1.55f, 18.4f);
        }
    }
    place(OR_ACCOUNT, -8.5f, 8.5f, 2.8f, 6.0f);
    for (i = 0; i < 3; i++) {
        const int row = rows[i], on = O.row == row;
        const f32 x = (i - 1) * 8.3f, y = -0.85f - up;
        mc_flat(x, y, 3.92f, 2.62f, LINE, 1.0f, 18.0f);
        os_photo(row, x, y, 3.84f, 0.88f);
        if (O.k[row] < 10) {
            mc_flat(x, y, 3.84f, 2.54f, 0xFFFFFF, 0.5f * (1.0f - O.k[row] / 10.0f), 18.2f);
        }
        if (on) {
            gold_edge(x, y, 4.0f, 2.7f, 18.4f);
        }
        if (t >= 19) {
            names(os_name(row), x - 3.9f, -4.2f, 7.8f, on ? CHOSEN : MC_WHITE, 0.5f, MC_MID, 18.4f);
            lamp(row, x, -5.55f, 1.7f, 0.6f, 0);
        }
        place(row, x - 4.0f, x + 4.0f, -6.1f, 1.8f);
    }
}

/* ---- CRT Recomp: one big picture of a match, and the settings beside it ---- */

static void recomp_page(int t)
{
    static const u8 rows[4] = { MU_ONLINE_PING, MU_ONLINE_SKINS, MU_ONLINE_EARLY, OR_YOUGAME };
    f32 x, f = 0.0f;
    int i;
    if (t < 10) {
        return;
    }
    x = -5.3f - 20.0f * (1.0f - vm_slide(t - 10));
    f = most(O.row < MU_ONLINE_SETTINGS && O.k[O.row] < 10 ? 1.0f - O.k[O.row] / 10.0f : 0.0f, O.on_at < 6 ? 1.0f - O.on_at / 6.0f : 0.0f);
    mc_flat(x, 0.55f, 6.98f, 5.26f, LINE, 1.0f, 18.0f);
    os_photo(O.row, x, 0.55f, 6.88f, 1.0f);
    if (f > 0.0f) {
        mc_flat(x, 0.55f, 6.88f, 5.16f, 0x99B3FF, 0.35f * f, 18.2f);
    }
    for (i = 0; i < 4; i++) {
        const int row = rows[i], on = O.row == row;
        const f32 y = 4.62f - i * 2.72f;
        x = 7.35f + 20.0f * (1.0f - vm_slide(t - 10 - i * 2 < 0 ? 0 : t - 10 - i * 2));
        mc_flat(x, y, 5.0f, 1.17f, on ? 0x4D3B05 : NIGHT, on ? 0.95f : 0.85f, 18.0f);
        mc_flat(x, y - 1.17f, 5.0f, 0.04f, on ? EDGE : LINE, 1.0f, 18.1f);
        if (on) {
            gold_edge(x, y, 5.0f, 1.17f, 18.4f);
        }
        names(os_name(row), x - 4.65f, y, 5.4f, on ? CHOSEN : MC_WHITE, 0.52f, MC_LEFT, 18.4f);
        if (row == OR_YOUGAME) {
            const int in = O.s.yougame == MU_YOUGAME_IN;
            char s[32];
            f32 half;
            capitals(in ? O.s.name : "SIGN IN", s, sizeof s);
            half = least(1.6f, 0.55f * vm_clamp(mk_block_width(s) * 6.4f + 40.0f, 130.0f, 480.0f) / 136.0f);
            mc_sign(s, x + 4.65f - half, y, 1.6f, 0.55f, 1.0f, !in, 0);
        } else {
            lamp(row, x + 4.65f, y, 1.6f, 0.55f, 1);
        }
        place(row, 2.4f, 12.3f, y - 1.17f, y + 1.17f);
    }
}

/* ---- YouGame's sign-in: Name Entry. The name or the code in its box, the steps, and its long gold key at the bottom ---- */

static void gold_key(int t, const char* word)
{
    static const u8 off[] = { 1, 2, 6, 12, 13 };
    const f32 down = O.tapped < 3 ? 0.12f : 0.0f;
    HSD_JObj *m = O.key, *key = mk_joint(m, 4);
    int i;
    mk_pose(m, (f32) (t < 19 ? t : 19));
    for (i = 0; i < (int) sizeof off; i++) {
        hide(mk_joint(m, off[i]), 1);
    }
    hide_mesh(mk_joint(m, 5), 3, 1);
    size(key, 0.94f, O.tapped > 10 ? 0.985f + 0.5f * (vm_pulse(O.t) - 1.0f) : 1.0f);
    HSD_JObjSetTranslateY(key, -5.35f - down);
    mk_show(m, 0.0f, 0.0f);
    if (t >= 15) {
        dark(word, -1.2f, -5.98f - down, 0.52f, 0x1F1700);
    }
}

static void steps(void)
{
    static const char* const says_[3] = { "YouGame makes a code.", "Approve it in your browser.", "You're signed in." };
    const int now = O.s.yougame == MU_YOUGAME_CODE ? 1 : 0;
    int i;
    for (i = 0; i < 3; i++) {
        const f32 y = 1.35f - i * 1.65f;
        const int rgb = i == now ? 0xFFCC40 : i < now ? 0x73FFB8 : 0x666B80;
        mc_dot(-8.4f, y, 0.54f * (i == now ? vm_pulse(O.t) : 1.0f), rgb, 1.0f, 18.9f);
        digit(i + 1, -8.4f, y, 0.8f, 0x0D0D1A, 1.0f, 18.9f);
        names(says_[i], -7.2f, y, 16.6f, i == now ? MC_WHITE : i < now ? 0x99CCB3 : 0x8C8C99, 0.58f, MC_LEFT, 17.75f);
    }
}

static void yougame_page(int t)
{
    const int st = O.s.yougame, in = st == MU_YOUGAME_IN, code = st == MU_YOUGAME_CODE, busy = st == MU_YOUGAME_ASKING || st == MU_YOUGAME_CHECKING;
    const f32 o = vm_clamp((t - 10) / 5.0f, 0.0f, 1.0f);
    char s[32];
    int i, k = 0;
    if (t < 5) {
        return;
    }
    name_box(4.3f, 1.55f * most(0.01f, o), 1.35f, t < 19 ? t : 19, 1.0f);
    if (o >= 1.0f) {
        names(in ? "Signed in as" : code ? "Your code" : "Not signed in", -9.0f, 6.62f, 18.0f, MC_GREY, 0.56f, MC_LEFT, 17.75f);
        if (in) {
            capitals(O.s.name, s, sizeof s);
            dark(s, 0.0f, 4.3f, 0.95f, INK);
            names("Connect code", -9.0f, 0.9f, 6.0f, MC_GREY, 0.6f, MC_LEFT, 17.75f);
            names(O.s.code, -2.6f, 0.9f, 11.0f, MC_WHITE, 0.8f, MC_LEFT, 17.75f);
            names("You can make a lobby and join your friends' lobbies.", -9.0f, -1.3f, 18.0f, MC_GREY, 0.56f, MC_LEFT, 17.75f);
        } else {
            for (i = 0; i < 8; i++) {   /* the code's letters, four and four; the host's has a dash between them */
                const f32 x = (i - 3.5f) * 1.95f + (i < 4 ? -0.35f : 0.35f);
                const int u = O.yougame_at - i * 5 - 5;
                while (O.s.user_code[k] == '-' || O.s.user_code[k] == ' ') {
                    k++;
                }
                if (code && O.s.user_code[k] != 0) {
                    s[0] = O.s.user_code[k++];
                    s[1] = 0;
                    if (u >= 0) {
                        dark(s, x, 4.4f + (u < 9 ? 0.5f * (1.0f - vm_slide(u)) : 0.0f), 0.85f, INK);
                    }
                }
                mc_flat(x, 3.15f, 0.7f, 0.06f, busy && O.yougame_at / 8 % 8 == i ? 0xFFFFFF : 0x333373, 1.0f, 17.8f);
            }
            dark("-", 0.0f, 4.4f, 0.85f, INK);
            steps();
        }
        if (code) {
            const f32 left = vm_clamp(O.s.left / 1000.0f, 0.0f, 1.0f);
            mc_flat(0.0f, 2.62f, 9.0f, 0.05f, 0x4D4D5C, 1.0f, 17.8f);
            if (left > 0.0f) {
                vm_box(-9.0f, 2.53f, -9.0f + 18.0f * left, 2.71f, 17.8f, 0xFFCC4D, 1.0f);
            }
        }
    }
    gold_key(t, in ? "SIGN OUT" : code || st == MU_YOUGAME_ASKING ? "CANCEL" : "SIGN IN");
}

static void warning(void)   /* Melee's own (MenMainWarCmn_Top): it opens in 10 frames, NO is chosen first */
{
    const f32 f = O.ask_at < 10 ? (f32) O.ask_at : 10.0f, p = vm_pulse(O.t);
    HSD_JObj* const key[2] = { O.no_key, O.yes_key };
    int i;
    mk_pose(O.warning, f);
    hide(mk_joint(O.warning, 6), 1);
    hide(mk_joint(O.warning, 7), 1);
    hide(mk_joint(O.warning, 11), 1);
    mk_show(O.warning, 0.0f, 0.0f);
    if (O.ask_at < 10) {
        return;
    }
    for (i = 0; i < 2; i++) {
        const int on = O.yes == i;
        mk_pose(key[i], f);
        hide(mk_joint(key[i], 8), 1);
        hide(mk_joint(key[i], 11), 1);
        hide(mk_joint(key[i], i ? 7 : 6), 1);
        hide_mesh(mk_joint(key[i], 1), 0, 1);
        hide_mesh(mk_joint(key[i], 2), 0, 1);
        hide_mesh(mk_joint(key[i], 2), 1, 1);
        if (on) {
            size(mk_joint(key[i], i ? 6 : 7), p, p);
        }
        show(key[i], on ? 1.0f : 0.35f);
    }
    names(O.ask == ASK_SLIPPI ? "Log out of Slippi?" : "Sign out of YouGame?", -5.6f, 2.8f, 12.4f, MC_WHITE, 0.5f, MC_LEFT, 23.4f);
    names(O.ask == ASK_SLIPPI ? "This game forgets the account. The launcher keeps it." : "Signing in again needs a new code.", -5.6f, 1.9f, 12.4f, MC_GREY, 0.44f, MC_LEFT, 23.4f);
}

/* ---- X: what a setting does, in full ---- */

static const char* const about[OR_COUNT][2] = {
    { "How many frames after you press a button it counts, in every online match. With Auto delay on, it is the one used on Slippi. The other player's presses use that time to arrive. 2 is Slippi's default.",
      "Raise it on a poor connection: fewer jumps in the picture, but your fighter answers later." },
    { "Your controller reaches the game this many frames late in offline matches too, so offline feels like online.",
      "Set it to your usual online delay: 2 is the number both start on." },
    { "Each match picks its delay from the ping: 2 frames up to about 130 ms, 3 around 200 ms, 4 above that.",
      "It needs an opponent on this build or Melee Unlocked. Playing on Slippi always uses the Online delay you set." },
    { "When the connection has room, the match runs with one frame less and waits inside each frame instead, so your presses show sooner.",
      "Native engine, 1 on 1. It turns itself off for an opponent it doesn't suit." },
    { "Your controller's changes are sent between frames too, so the other player's game sees you sooner. It is like 16 ms less ping.",
      "This is Slippi's own, for players on Slippi." },
    { "Slippi's quick chat messages.", "On: in every online mode. Direct: only when you play someone by their code. Off: none are sent or shown." },
    { "Lets Slippi Launcher watch your games and broadcast them to others.", NULL },
    { "Shows each other player's name and ping in the top left during online matches.", NULL },
    { "For a lobby's rooms. Everyone's: you see the skins the others made for their characters. Only mine: you see your own, and theirs in the game's own colors.",
      "It is also in the lobby's Settings." },
    { "Each change of your controller is sent the moment it happens, not with the next frame. The other game guesses you right more often: fewer and shorter rollbacks.",
      "For players on this build or Melee Unlocked. On Native, theirs are used too. The frame's own inputs always decide." },
    { "Slippi's Unranked, Direct and Teams need a Slippi account. You sign in to it in Slippi Launcher, on this PC. Log in finds that account and uses it here.",
      "Log out: this game forgets it until you log in again. Slippi Launcher stays signed in." },
    { "YouGame is where lobbies are made and found. Signing in gives you a connect code, and your friends' lobbies let you in with it.",
      "Press A: a code is made, copied to your clipboard, and YouGame's page opens in your browser. Approve the code there. The game never asks for your password." },
};

static f32 paragraph(const char* s, f32 y)   /* returns where the next line goes */
{
    char l[128];
    while (*s != 0) {
        int n = 0, end = 0;
        while (s[n] != 0 && n < (int) sizeof l - 1) {
            l[n] = s[n];
            n++;
            if (s[n] == ' ' || s[n] == 0) {
                l[n] = 0;
                if (end > 0 && mk_line_width(l) * 0.0521f * 0.56f > 25.5f) {
                    break;
                }
                end = n;
            }
        }
        l[end] = 0;
        names(l, -13.0f, y, 26.0f, MC_GREY, 0.56f, MC_LEFT, 20.9f);
        y -= 1.05f;
        for (s += end; *s == ' '; s++) {
        }
    }
    return y;
}

static void about_page(void)
{
    const int row = O.page == OP_YOUGAME ? OR_YOUGAME : O.row;
    char s[24];
    f32 y;
    vm_sheet(0.0f, 0.5f, 14.2f, 7.6f, 1420.0f, 760.0f, 20.6f, 1.0f);
    vm_rounded(5, 5, 1410, 750, 34, 0, 0.95f);
    vm_rounded_line(5, 5, 1410, 750, 34, 8, 0x9696A0, 1.0f);
    vm_sheet_end();
    names(os_name(row), -13.0f, 6.6f, 17.0f, MC_GOLD, 0.8f, MC_LEFT, 20.9f);
    if (row <= MU_ONLINE_OFFLINE && O.v[row] > 0) {
        snprintf(s, sizeof s, "%d frame%s", O.v[row], O.v[row] == 1 ? "" : "s");
        names(s, 4.0f, 6.6f, 9.0f, MC_WHITE, 0.62f, MC_RIGHT, 20.9f);
    } else if (row < MU_ONLINE_SETTINGS) {
        names(row == MU_ONLINE_OFFLINE ? "Off" : os_word(row, O.v[row]), 4.0f, 6.6f, 9.0f, MC_WHITE, 0.62f, MC_RIGHT, 20.9f);
    }
    mc_flat(0.0f, 5.4f, 13.0f, 0.035f, 0x9E9EAD, 1.0f, 20.8f);
    y = paragraph(about[row][0], 4.4f) - 0.5f;
    if (about[row][1] != NULL) {
        paragraph(about[row][1], y);
    }
    names(O.page == OP_YOUGAME ? "B: Back" : "B: Back   Stick: Next setting", -13.0f, -5.9f, 26.0f, MC_GOLD, 0.56f, MC_LEFT, 20.9f);
}

/* ---- the frame round a page, and the buttons ---- */

static void under(void)
{
    char a[128], b[64];
    const char* does;
    const int st = O.s.yougame;
    if (O.page == OP_YOUGAME || O.row == OR_YOUGAME) {
        os_yougame_says(a);
        does = st == MU_YOUGAME_IN ? "A: Sign out" : O.page == OP_YOUGAME && (st == MU_YOUGAME_CODE || st == MU_YOUGAME_ASKING) ? "A: Cancel" : "A: Sign in";
    } else {
        os_say(O.row, a);
        does = O.row == OR_ACCOUNT ? (O.s.slippi == MU_SLIPPI_IN ? "A: Log out" : "A: Log in") : os_choices(O.row) == 2 && O.row != MU_ONLINE_SKINS ? "A: On / Off" : "A: Change";
    }
    snprintf(b, sizeof b, "%s%s   X: Details", does, O.page == OP_DELAY ? "   Y: Try it" : "");
    two(a, O.grab >= 0 ? "Stick: Change   A: Done   B: Undo" : b);
}

static void section(int page, int t)
{
    static void (*const pages[OP_SECTIONS + 1])(int) = { delay_page, slippi_page, recomp_page, yougame_page };
    pages[page](t);
}

/* ---- the list, on Melee's plates (MenMainConTop_Top in its three-row frame, a MenMainCursor_Top on each) ---- */

static f32 loop(int t, int a, int b, int l) { return (f32) (t <= b - a ? a + t : l + (t - (b - a)) % (b - l)); }

static void plates(int t, int start, int hover)   /* start: 320 and 360 coming, 340 and 380 going */
{
    static const u8 word[OP_SECTIONS] = { OW_DELAY, OW_SLIPPI, OW_RECOMP };
    const int gone = start == 340 || start == 380, n = O.since[hover];
    HSD_TObj* window;
    int k;
    mk_pose(O.plates, 0.0f);
    mk_pose(mk_joint(O.plates, 3), (f32) (start + (t < 19 ? t : 19)));
    for (k = 4; k < 14; k++) {
        mk_pose(mk_joint(O.plates, k), (f32) OP_SECTIONS);
    }
    hide(mk_joint(O.plates, 14), gone);   /* before its pose, which hides the other rows' pictures again */
    mk_pose(mk_joint(O.plates, 14), loop(gone ? 60 : t < n ? t : n, 1400, 1449, 1420));
    window = mk_tobj_of(O.plates, 40, 0);
    if (window != NULL && window->imagetbl != NULL) {
        const DISC_PTR(struct HSD_ImageDesc)* pic = (const void*) window->imagetbl;
        HSD_ImageDesc* d = os_next(hover, DP(pic[6]));   /* Screen Display's own: its frame and icons */
        if (d != NULL) {
            window->imagedesc = d;
        }
    }
    if (O.mint) {   /* the card in Online Play's colour, as each of vanilla's pages has its own (mn_Plates_Draw) */
        HSD_DObj* d = HSD_JObjGetDObj(mk_joint(O.plates, 15));
        for (; d != NULL; d = d->next) {
            if (d->mobj != NULL && d->mobj->mat != NULL) {
                d->mobj->mat->diffuse.r = 153;
                d->mobj->mat->diffuse.g = 255;
                d->mobj->mat->diffuse.b = 204;
            }
        }
    }
    mk_show(O.plates, 0.0f, 0.0f);
    for (k = 0; k < OP_SECTIONS; k++) {
        const int on = k == hover, m = gone ? 999 : O.since[k];
        HSD_JObj* spot = mk_joint(O.plates, 4 + k);
        HSD_TObj* label;
        Mtx view, to;
        mk_pose(O.cursor, 84.0f);   /* Screen Display's: a label as long as any */
        mk_pose(mk_joint(O.cursor, 2), (f32) ((on ? 50 : 0) + O.t % 50));
        mk_pose(mk_joint(O.cursor, 3), on ? 1.0f : 0.0f);
        mk_pose(mk_joint(O.cursor, 4), on ? loop(m, 50, 250, 50) : (f32) (m < 49 ? m : 49));
        mk_pose(mk_joint(O.cursor, 9), (f32) (m < 10 ? m : 10));
        hide(mk_joint(O.cursor, 11), 1);
        hide(mk_joint(O.cursor, 9), !on || m > 10);
        label = mk_tobj_of(O.cursor, 3, 0);
        if (label != NULL) {
            label->imagedesc = os_label(word[k]);
        }
        HSD_CObjGetViewingMtx(HSD_CObjGetCurrent(), view);
        HSD_JObjSetupMatrix(spot);
        MTXConcat(view, spot->mtx, to);
        HSD_JObjDispAll(O.cursor, to, HSD_TRSP_OPA | HSD_TRSP_XLU | HSD_TRSP_TEXEDGE, 0);
        HSD_CObjEndCurrent();
    }
}

void os_draw(HSD_GObj* gobj, intptr_t pass)
{
    static const char* const section_says[OP_SECTIONS] = { "Online delay, offline delay and Auto delay.", "Slippi's own settings and your Slippi account.",
                                                           "What this port adds, and your YouGame account." };
    (void) gobj;
    if (pass != 2 || !O.on) {
        return;
    }
    HSD_CObjEndCurrent();   /* the frame, before what stands in it */
    mk_start();
    vm_view();
    if (O.page == OP_LIST) {
        plates(O.at, O.back ? 360 : 320, O.sec);
        mk_start();
        vm_text(section_says[O.sec], -9.5f, -9.1f, 19.0f, 0.7f, 0xBFBFBF, 17.0f, 1);
    } else if (O.full) {
        os_try_it();
    } else if (O.page >= 0) {
        section(O.page, O.at);
        under();
        if (O.about) {
            about_page();
        }
        if (O.ask != ASK_NONE) {
            warning();
        }
    }
    if (O.out == OP_LIST && O.out_at < 20) {   /* the page just left, for the frames its going takes */
        plates(O.out_at, O.page == OP_GONE ? 380 : 340, O.sec);
    } else if (O.out == OP_YOUGAME && O.out_at < 5) {
        yougame_page(14 - O.out_at);
    }
    mk_models();
}

/* ---- the menu's frame round it (MenMainPanel_Top), after its own animation ---- */

static const u8 bays[] = { 60, 74, 65, 70, 71, 72, 73, 75, 76 };

void os_panel(HSD_JObj* panel)
{
    static const u8 word[OP_SECTIONS + 1] = { OW_DELAY, OW_SLIPPI, OW_RECOMP, OW_YOUGAME };
    const int t = O.at, in = O.page >= 0, ours = O.mint ? OW_SETTINGS : OW_ONLINE;
    const int shut = in ? t >= 10 || O.full || O.page == OP_YOUGAME || O.out >= 0 : O.page == OP_LIST && O.back && t < 10;   /* no window: shut in 10 frames, open in 10 */
    const f32 bay = t < 50 ? (f32) (850 + t) : loop(t - 50, 900, 999, 920);
    HSD_TObj *upper, *title;
    int i;
    if (O.page != OP_GONE) {
        const int at = O.page == OP_LIST && O.back ? 90 + t : O.full ? 50 + t : t;
        mk_pose(mk_joint(panel, 41), at < 50 ? (f32) (3600 + at) : loop(at - 50, 3700, 3799, 3720));
    }
    mk_pose(mk_joint(panel, 60), bay);
    mk_pose(mk_joint(panel, 74), bay);
    for (i = 0; i < (int) sizeof bays; i++) {
        hide(mk_joint(panel, bays[i]), i < 2 ? shut : 1);
    }
    upper = mk_tobj_of(panel, 84, 0);
    title = mk_tobj_of(panel, 85, 0);
    if (title != NULL) {
        title->imagedesc = os_title(in ? word[O.page] : ours);
    }
    if (upper != NULL && in) {
        upper->imagedesc = os_title(O.page == OP_YOUGAME ? OW_RECOMP : ours);
    } else if (upper != NULL && O.mint && mu_online_play_title() != NULL) {
        upper->imagedesc = mu_online_play_title();
    }
}

void os_panel_back(HSD_JObj* panel)   /* the frame as the game has it: what its animation doesn't set again */
{
    int i;
    for (i = 0; i < (int) sizeof bays; i++) {
        hide(mk_joint(panel, bays[i]), 0);
    }
}
