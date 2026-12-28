/* Options > Controllers: the parts its pages are made of, most of them Rumble's (mn/mnvibration.c): its frames and their
 * cream, cords, numbers, lamps, ruled names, orange cursor and red X. SPDX-License-Identifier: GPL-2.0-or-later */
#include <math.h>
#include <string.h>
#include <dolphin/gx.h>
#include <sysdolphin/baselib/dobj.h>
#include <sysdolphin/baselib/jobj.h>
#include <sysdolphin/baselib/tobj.h>
#include <mu_native.h>
#include "mu_controllers.h"
#include "mu_menu_kit.h"

const int mc_port_rgb[4] = { 0xFF6666, 0x8C99FF, 0xFFCC33, 0x33CC66 };

static f32 least(f32 a, f32 b) { return a < b ? a : b; }
static f32 most(f32 a, f32 b) { return a > b ? a : b; }

int mc_rgb(f32 r, f32 g, f32 b)
{
    return (int) (vm_clamp(r, 0, 1) * 255.0f + 0.5f) << 16 | (int) (vm_clamp(g, 0, 1) * 255.0f + 0.5f) << 8 | (int) (vm_clamp(b, 0, 1) * 255.0f + 0.5f);
}
int mc_dim(int rgb, f32 on) { return mc_rgb((rgb >> 16 & 255) / 255.0f * on, (rgb >> 8 & 255) / 255.0f * on, (rgb & 255) / 255.0f * on); }

/* Rumble's times: its frames come up in frames 5 to 10, what is in them is there from frame 10 on (mnvibration.c). */
f32 mc_up(int t) { return vm_rise((f32) (t - 5)); }
f32 mc_nudge(void) { return 2.4f * vm_shiver(C.no); }
int mc_blink(int t) { return t % 40 <= 25; }

void mc_place(int row, f32 x0, f32 x1, f32 y0, f32 y1)
{
    f32* b = C.box[row];
    b[0] = x0;
    b[1] = x1;
    b[2] = y0;
    b[3] = y1;
    C.has[row] = 1;
}

/* ---- words ---- */

void mc_text(const char* s, f32 x, f32 top, f32 w, int rgb, f32 k, int how, f32 z)
{
    if (how == MC_RIGHT) {
        x += most(0.0f, w - mk_line_width(s) * 0.0521f * k);
    }
    vm_text(s, x, top, w, k, rgb, z, how == MC_MID);
}
void mc_words(const char* s, f32 x, f32 y, f32 w, int rgb, f32 k, int how) { mc_text(s, x, y + 0.5f, w, rgb, k, how, 17.75f); }

void mc_two(const char* a, const char* b)
{
    vm_text(a, -9.45f, -7.92f, 18.9f, 0.7f, 0xBFBFBF, 17.0f, 1);
    vm_text(b, -9.45f, -9.03f, 18.9f, 0.7f, MC_GOLD, 17.0f, 1);
}

f32 mc_paragraph(const char* s, f32 x, f32 y, f32 w, int rgb)   /* returns where the next line goes */
{
    char line[160];
    while (*s != 0) {
        int n = 0, end = 0;
        while (s[n] != 0 && n < (int) sizeof line - 1) {
            line[n] = s[n];
            n++;
            if (s[n] == ' ' || s[n] == 0) {
                line[n] = 0;
                if (end > 0 && mk_line_width(line) * 0.0521f * 0.5f > w) {
                    break;
                }
                end = n;
            }
        }
        end = end > 0 ? end : n;
        line[end] = 0;
        mc_text(line, x, y, w, rgb, 0.5f, MC_LEFT, 17.8f);
        y -= 0.9f;
        s += end;
        while (*s == ' ') {
            s++;
        }
    }
    return y;
}

void mc_four(f32 v, char* to)
{
    int q = (int) ((v < 0 ? -v : v) * 10000.0f + 0.5f), i;
    if (v < 0 && q > 0) {
        *to++ = '-';
    }
    *to++ = (char) ('0' + q / 10000 % 10);
    *to++ = '.';
    for (i = 1000; i > 0; i /= 10) {
        *to++ = (char) ('0' + q / i % 10);
    }
    *to = 0;
}

/* ---- lines ---- */

void mc_flat(f32 x, f32 y, f32 hw, f32 hh, int rgb, f32 a, f32 z) { vm_box(x - hw, y - hh, x + hw, y + hh, z, rgb, a); }
void mc_rule(f32 x0, f32 x1, f32 y, f32 half, int rgb) { vm_box(x0, y - half, x1, y + half, MC_Z, rgb, 1.0f); }
void mc_post(f32 x, f32 y0, f32 y1, f32 half, int rgb) { vm_box(x - half, y0, x + half, y1, MC_Z, rgb, 1.0f); }

void mc_line(f32 x0, f32 y0, f32 x1, f32 y1, f32 half, int rgb, f32 a, f32 z)
{
    const f32 dx = x1 - x0, dy = y1 - y0, l = sqrtf(dx * dx + dy * dy), k = l > 0.0f ? half / l : 0.0f, u = -dy * k, v = dx * k;
    const f32 p[4][2] = { { x0 + u, y0 + v }, { x1 + u, y1 + v }, { x1 - u, y1 - v }, { x0 - u, y0 - v } };
    int i;
    mk_flat(MK_SHAPES, 0.0f);
    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    for (i = 0; i < 4; i++) {
        GXPosition3f32(p[i][0], p[i][1], z);
        GXColor4u8((u8) (rgb >> 16), (u8) (rgb >> 8), (u8) rgb, (u8) (vm_clamp(a, 0, 1) * 255.0f));
    }
    GXEnd();
}

static void round_line(f32 x, f32 y, f32 r, int n, f32 half, int rgb, f32 z)
{
    f32 px = x + r, py = y;
    int i;
    for (i = 1; i <= n; i++) {
        const f32 a = i * 2.0f * VM_PI / n, qx = x + r * cosf(a), qy = y + r * sinf(a);
        mc_line(px, py, qx, qy, half, rgb, 1.0f, z);
        px = qx;
        py = qy;
    }
}
void mc_gate(f32 x, f32 y, f32 r, f32 half, int rgb, f32 z) { round_line(x, y, r, 8, half, rgb, z); }
void mc_ring(f32 x, f32 y, f32 r, f32 half, int rgb, f32 z) { round_line(x, y, r, 28, half, rgb, z); }

void mc_edge(f32 x0, f32 x1, f32 y0, f32 y1, int rgb, f32 t)
{
    vm_box(x0 - t, y1 - t, x1 + t, y1 + t, MC_Z, rgb, 1.0f);
    vm_box(x0 - t, y0 - t, x1 + t, y0 + t, MC_Z, rgb, 1.0f);
    vm_box(x0 - t, y0, x0 + t, y1, MC_Z, rgb, 1.0f);
    vm_box(x1 - t, y0, x1 + t, y1, MC_Z, rgb, 1.0f);
}

void mc_frame(f32 x0, f32 x1, f32 y0, f32 y1, int t, int rgb)
{
    if (t >= 5) {
        const f32 y = vm_mix(y0, y1, mc_up(t));
        vm_box(x0, y0, x1, y, MC_Z, 0, 0.28f);
        mc_edge(x0, x1, y0, y, rgb, 0.05f);
    }
}

void mc_cord(const f32 (*p)[2], int n, int rgb)
{
    int i;
    for (i = 0; i + 1 < n; i++) {
        mc_line(p[i][0], p[i][1], p[i + 1][0], p[i + 1][1], 0.07f, rgb, 1.0f, 17.64f);
    }
}
void mc_cord_up(f32 x, f32 y0, f32 y1) { mc_line(x, y0, x, y1, 0.07f, 0x454545, 1.0f, 17.64f); }

void mc_plate(f32 x, f32 y, f32 hw, f32 hh)   /* what is said over a page stands on this */
{
    const f32 w = hw * 100.0f, h = hh * 100.0f;
    vm_sheet(x, y, hw, hh, w, h, MC_Z, 1.0f);
    vm_rounded(5, 5, w - 10, h - 10, 34, 0, 0.95f);
    vm_rounded_line(5, 5, w - 10, h - 10, 34, 8, 0x9696A0, 1.0f);
    vm_sheet_end();
}

/* ---- Rumble's own parts ---- */

void mc_heading(const char* s, f32 x, f32 y, f32 w) { vm_side(s, x, y, w, 0.46f, MC_HINT); }
void mc_small_heading(const char* s, f32 x, f32 y, f32 w, f32 h) { vm_side(s, x, y, w, h, MC_HINT); }

/* A lamp with any word in it, no wider than `most_`; returns half its width. */
f32 mc_sign(const char* s, f32 x, f32 y, f32 most_, f32 h, f32 on, int dead, int red)
{
    const f32 w = vm_clamp(mk_block_width(s) * 6.4f + 40.0f, 130.0f, 480.0f);
    const f32 half = least(most_, h * w / 136.0f), px = half * 2.0f / w, hh = h * 84.0f / 136.0f, ink = px * (w - 34.0f) * 0.5f;
    const int rgb = mc_dim(dead ? 0 : red ? 0xC81E18 : 0x008C00, on), letters = dead ? mc_dim(0x787878, on) : 0;
    if (!dead) {
        mc_glow(x - half, y - hh, x + half, y + hh, 16.0f * px, h * 32.0f / 136.0f, rgb);
    }
    vm_box(x - half, y - hh, x + half, y + hh, MC_Z, rgb, 1.0f);
    mk_flat(MK_LETTERS, 0.0f);
    mk_color(letters >> 16 & 255, letters >> 8 & 255, letters & 255);
    mk_block_wide(s, x - ink, x + ink, y, MC_Z, h * 2.0f * 51.2f / 136.0f);
    return half;
}

void mc_cursor(f32 x0, f32 x1, f32 y0, f32 y1)
{
    const f32 k = (x1 - x0) / 5.22f;
    HSD_JObjSetTranslateX(C.bar, x0 + 0.9f * k);
    HSD_JObjSetTranslateY(C.bar, (y0 + y1) * 0.5f);
    HSD_JObjSetTranslateZ(C.bar, 17.62f);
    HSD_JObjSetScaleX(C.bar, k);
    HSD_JObjSetScaleY(C.bar, (y1 - y0) / 1.2f);
    mk_pose(C.bar, 0.0f);
    mk_show(C.bar, 0.0f, 0.0f);
}

void mc_red_x(f32 x, f32 y, f32 s)   /* for no controller */
{
    HSD_JObj *root = C.pad, *body = mk_joint(root, 1), *lamp = mk_joint(root, 2), *number = mk_joint(root, 3);
    mk_pose(root, 20.0f);
    HSD_JObjSetFlags(lamp, JOBJ_HIDDEN);
    HSD_JObjSetFlags(number, JOBJ_HIDDEN);
    if (HSD_JObjGetDObj(root) != NULL) {
        HSD_DObjSetFlags(HSD_JObjGetDObj(root), DOBJ_HIDDEN);
    }
    if (HSD_JObjGetDObj(body) != NULL) {
        HSD_DObjSetFlags(HSD_JObjGetDObj(body), DOBJ_HIDDEN);
    }
    HSD_JObjSetTranslateX(root, x);
    HSD_JObjSetTranslateY(root, y);
    HSD_JObjSetTranslateZ(root, 17.7f);
    HSD_JObjSetScaleX(root, s);
    HSD_JObjSetScaleY(root, s);
    HSD_JObjSetScaleZ(root, s);
    mk_show(root, 0.0f, 0.0f);
}

void mc_numeral(int port, f32 x, f32 y, f32 hw, f32 hh)
{
    const HSD_TObj* t = mk_tobj_of(C.pad, 3, 0);
    const DISC_PTR(struct HSD_ImageDesc)* at = t != NULL ? (const void*) t->imagetbl : NULL;
    const int rgb = mc_port_rgb[port];
    if (at == NULL || DP(at[port]) == NULL) {
        return;
    }
    mk_flat(MK_LETTERS, 0.0f);
    mk_image(DP(at[port]));
    mk_color(rgb >> 16 & 255, rgb >> 8 & 255, rgb & 255);
    mk_quad(x - hw, y + hh, x + hw, y - hh, MC_Z, 0.0f, 0.0f, 1.0f, 1.0f);
}

static int arrow(void)
{
    const HSD_TObj* o = mk_tobj_of(C.vi, 22, 0);   /* the first 0.36 of it: without its P1 */
    const HSD_ImageDesc* d = o != NULL ? o->imagedesc : NULL;
    GXTlutObj lut;
    GXTexObj t;
    if (d == NULL || o->tlut == NULL) {
        return 0;
    }
    mk_flat(MK_PICTURES, 0.0f);
    GXInitTlutObj(&lut, o->tlut->lut, o->tlut->fmt, o->tlut->n_entries);   /* it has a palette */
    GXLoadTlut(&lut, GX_TLUT0);
    GXInitTexObjCI(&t, DP(d->image_ptr), d->width, d->height, d->format, GX_CLAMP, GX_CLAMP, GX_FALSE, GX_TLUT0);
    GXLoadTexObj(&t, GX_TEXMAP0);
    mk_color(255, 255, 255);
    return 1;
}
void mc_mark(f32 x, f32 y)
{
    const f32 k = vm_pulse(C.t);
    if (arrow()) {
        mk_quad(x - 0.56f * k, y - 0.1f + 0.45f * k, x + 0.56f * k, y - 0.1f - 0.45f * k, 17.9f, 0.0f, 0.0f, 0.36f, 1.0f);
    }
}
void mc_side_arrow(f32 x, f32 y, f32 s, int way)
{
    const f32 p[4][4] = { { x - way * s, y + s, 0.0f, 1.0f }, { x + way * s, y + s, 0.0f, 0.0f }, { x + way * s, y - s, 0.36f, 0.0f }, { x - way * s, y - s, 0.36f, 1.0f } };
    int i;
    if (!arrow()) {
        return;
    }
    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    for (i = 0; i < 4; i++) {
        GXPosition3f32(p[i][0], p[i][1], 17.9f);
        GXTexCoord2f32(p[i][2], p[i][3]);
    }
    GXEnd();
}
void mc_hold_arrows(f32 x0, f32 x1, f32 y, int row, f32 s)   /* on both sides of a value held: the way it went pushes out */
{
    const f32 k = 0.25f * vm_push(C.r[row].k);
    mc_side_arrow(x0 - (C.r[row].way == -1 ? k : 0.0f), y, s, -1);
    mc_side_arrow(x1 + (C.r[row].way == 1 ? k : 0.0f), y, s, 1);
}

/* A line of Rumble's table: a name, and its lamp in the cell beside it. */
void mc_entry(int row, f32 x0, f32 x1, f32 y, f32 h, const char* name, McEntry o)
{
    const f32 cw = o.cell > 0.0f ? o.cell : 3.4f, on = o.on > 0.0f ? o.on : 1.0f;
    const f32 c0 = o.left ? x0 : x1 - cw, n0 = o.left ? x0 + cw : x0, n1 = o.left ? x1 : x1 - cw;
    const int sel = row == C.row;
    mc_place(row, x0, x1, y - h, y + h);
    if (sel) {
        mc_cursor(n0, n1, y - h, y + h);
    }
    mc_words(name, n0 + 0.3f + (sel ? mc_nudge() : 0.0f), y, n1 - n0 - 0.5f, mc_rgb(0.85f * on, 0.85f * on, 0.85f * on), 0.576f, MC_LEFT);
    if (!o.blink && o.lamp != NULL) {
        mc_sign(o.lamp, c0 + cw * 0.5f, y, cw * 0.5f - 0.12f, h * 0.78f * (sel ? least(1.2f, vm_bump(C.r[row].k)) : 1.0f), on,
                strcmp(o.lamp, "OFF") == 0 || strcmp(o.lamp, "NONE") == 0 || strcmp(o.lamp, "--") == 0, o.red);
    }
    mc_rule(x0, x1, y - h, 0.04f, MC_RIM);
    mc_post(o.left ? x0 + cw : c0, y - h, y + h, 0.04f, MC_RIM);
}

void mc_wait(f32 left)
{
    left = vm_clamp(left, 0.0f, 1.0f);
    mc_flat(0.0f, -7.55f, 9.0f, 0.05f, 0x4D4D4D, 1.0f, MC_Z);
    if (left > 0.0f) {
        vm_box(-9.0f, -7.65f, -9.0f + 18.0f * left, -7.45f, MC_Z, 0xFFCC4D, 1.0f);
    }
}

/* ---- what is pressed ---- */

static const s8 push[8][2] = { { 0, 1 }, { 0, -1 }, { -1, 0 }, { 1, 0 }, { 0, 1 }, { 0, -1 }, { -1, 0 }, { 1, 0 } };   /* CU on */

int mc_input_cap(const char* name)
{
    static const char* const is[CAP_STICK] = { "A", "B", "X", "Y", "Z", "START", "L", "R", "D-UP", "D-DOWN", "D-LEFT", "D-RIGHT" };
    int i;
    for (i = 0; i < CAP_STICK; i++) {
        if (strcmp(name, is[i]) == 0) {
            return i;
        }
    }
    return -1;
}

int mc_act_cap(int act)
{
    static const u8 is[MU_CTL_DR + 1] = { CAP_A, CAP_B, CAP_X, CAP_Y, CAP_Z, CAP_START, CAP_L, CAP_R, CAP_DU, CAP_DD, CAP_DL, CAP_DR };
    if (act <= MU_CTL_DR) {
        return is[act];
    }
    if (act <= MU_CTL_CR) {
        return CAP_C + act - MU_CTL_CU;
    }
    if (act <= MU_CTL_SR) {
        return CAP_STICK + act - MU_CTL_SU;
    }
    return act == MU_CTL_LA ? CAP_L : act == MU_CTL_RA || act == MU_CTL_LIGHT || act == MU_CTL_MID ? CAP_R : act == MU_CTL_MODY ? CAP_STICK + 5 : CAP_STICK + 4;
}

void mc_pressing(McPad* p, int act, f32 q)   /* how it looks with one action pressed q deep */
{
    memset(p, 0, sizeof *p);
    if (act >= MU_CTL_CU && act <= MU_CTL_SR) {
        const s8* v = push[act - MU_CTL_CU];
        f32* at = act <= MU_CTL_CR ? p->c : p->stick;
        at[0] = v[0] * q;
        at[1] = v[1] * q;
        *(act <= MU_CTL_CR ? &p->c_lit : &p->stick_lit) = 1;
        return;
    }
    p->press[act] = q;
    p->lit = 1u << act;
}

void mc_reading(McPad* p, const MuControllerPad* from)
{
    int a;
    memset(p, 0, sizeof *p);
    for (a = 0; a <= MU_CTL_DR; a++) {
        if (from->actions >> a & 1) {
            p->press[a] = 1.0f;
            p->lit |= 1u << a;
        }
    }
    p->press[MU_CTL_LA] = from->l / 140.0f;
    p->press[MU_CTL_RA] = from->r / 140.0f;
    p->lit |= (u32) (from->l > 7) << MU_CTL_LA | (u32) (from->r > 7) << MU_CTL_RA;
    p->stick[0] = from->sx / 80.0f;
    p->stick[1] = from->sy / 80.0f;
    p->c[0] = from->cx / 80.0f;
    p->c[1] = from->cy / 80.0f;
    p->stick_lit = p->stick[0] * p->stick[0] + p->stick[1] * p->stick[1] > 0.0784f;
    p->c_lit = p->c[0] * p->c[0] + p->c[1] * p->c[1] > 0.0784f;
}

f32 mc_melee(int v) { return v > -23 && v < 23 ? 0.0f : v / 80.0f; }   /* nothing under 23 */
