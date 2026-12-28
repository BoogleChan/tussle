/* Options > Video's objects: one for each setting, about 6 wide and 4.6 high round its middle, each moving as its setting does
 * (docs/video-menu-mockup-2026-12-23.md). SPDX-License-Identifier: GPL-2.0-or-later */
#include <math.h>
#include <stddef.h>
#include "mu_video.h"

float floorf(float);   /* the decomp's math.h hasn't it */

/* the solids' own numbers */
enum { M_CATCH = 1, M_HAND, M_SPARK, M_REV, M_GRIP, M_BOLT, M_PULL, M_RAY, M_ARROW, M_KNOB, M_SHIELD, M_SHACKLE, M_DISH, M_WAVE, M_CHAN,
       M_POINT, M_STAND, M_REEL, M_WEIGHT, M_EYE, M_CONE, M_GEAR = 40, M_STAIR = 60 };

#define ADD(m, col, x, y, z) vm_add(o, m, col, x, y, z)
#define BAR(w, h, d, col, x, y, z) vm_add(o, vm_bar(w, h, d), col, x, y, z)
#define DISC(r, ri, d, col, x, y, z) vm_add(o, vm_disc(r, ri, d), col, x, y, z)
#define OUTLINE(id, p, d, b) vm_solid(id, p, (int) (sizeof p / sizeof p[0]), d, b)

static void turn(VmPart* p, f32 x, f32 y, f32 z) { p->r[0] = x; p->r[1] = y; p->r[2] = z; }
static VmPart* size(VmPart* p, f32 x, f32 y, f32 z) { p->s[0] = x; p->s[1] = y; p->s[2] = z; return p; }
static f32 out1(const VmState* r) { return r->k < 7 ? vm_push(r->k) : 0.0f; }   /* a handle just used */
static f32 more_than(f32 v, f32 least) { return v > least ? v : least; }

static VmPart* grip(VmObj* o, f32 x, f32 y, f32 z, f32 turned)
{
    static const f32 p[3][2] = { { 0.0f, -0.45f }, { 0.62f, 0.0f }, { 0.0f, 0.45f } };
    VmPart* q = ADD(OUTLINE(M_GRIP, p, 0.5f, 0.08f), RED, x, y, z);
    q->r[2] = turned;
    return q;
}

static VmMesh gear(int n, f32 r0)
{
    f32 r[64];
    int i;
    for (i = 0; i < n * 4; i++) {
        r[i] = i % 4 < 2 ? r0 : r0 - 0.32f;
    }
    return vm_round(M_GEAR + n, r, n * 4, 0.42f, 0.7f, 0.07f);
}

static VmMesh notched(int id, int n, int every, int high, f32 big, f32 small, f32 ri, f32 d, f32 b)
{
    f32 r[48];
    int i;
    for (i = 0; i < n; i++) {
        r[i] = i % every < high ? big : small;
    }
    return vm_round(id, r, n, ri, d, b);
}

/* A blind drawn over the edge of the picture, a slat for each few lines. */
static void shade(VmObj* o, const VmState* r, f32 d)
{
    const f32 n = r->e / 20.0f * 5.0f;
    int i;
    BAR(4.8f, 0.36f, 0.7f, GOLD, 0, d * 2.0f, 0);
    BAR(0.3f, 4.0f, 0.5f, GOLD, -2.3f, 0, 0);
    BAR(0.3f, 4.0f, 0.5f, GOLD, 2.3f, 0, 0);
    BAR(4.4f, 3.8f, 0.1f, DARK, 0, 0, -0.2f);
    for (i = 0; i < 5; i++) {
        const f32 k = vm_clamp(n - i, 0.0f, 1.0f);
        if (k > 0.02f) {
            VmPart* p = BAR(4.2f, 0.5f, 0.22f, RED, 0, d * (1.55f - i * 0.56f + 0.28f * (1.0f - k)), 0.1f);
            p->r[0] = d * (1.0f - k) * 1.1f;
            p->s[1] = k;
        }
    }
    DISC(0.2f, 0, 0.5f, GOLD, 1.2f, d * (1.6f - n * 0.56f) - d * 0.5f, 0.4f);
}

/* A television's thumb wheel, half sunk in its slot. */
static void wheel(VmObj* o, const VmState* r, int up)
{
    const f32 a = r->e / (up ? 20.0f : 40.0f) * 2.4f;
    int i, d;
    for (i = 0; i < 22; i++) {
        const f32 q = i / 22.0f * 2.0f * VM_PI + a, c = cosf(q), s = sinf(q) * 1.9f, z = c * 1.1f - 0.4f;
        VmPart* p;
        if (c < -0.1f) {
            continue;
        }
        p = up ? BAR(1.5f, 0.36f, 0.3f, i == 0 ? RED : GOLD, 0, -s, z) : BAR(0.36f, 1.5f, 0.3f, i == 0 ? RED : GOLD, s, 0, z);
        p->r[up ? 0 : 1] = q;
    }
    for (d = -1; d <= 1; d += 2) {
        VmPart* p;
        if (up) {
            BAR(0.5f, 4.6f, 0.8f, GOLD, d * 1.15f, 0, 0);
            BAR(2.7f, 0.4f, 0.8f, GOLD, 0, d * 2.2f, 0);
            p = grip(o, 0, d * 2.55f, 0, d * VM_PI * 0.5f);
        } else {
            BAR(4.6f, 0.5f, 0.8f, GOLD, 0, d * 1.15f, 0);
            BAR(0.4f, 2.7f, 0.8f, GOLD, d * 2.2f, 0, 0);
            p = grip(o, d * 2.55f, 0, 0, d < 0 ? VM_PI : 0);
        }
        p->s[0] = 0.7f + 0.25f * more_than(d * r->way * (up ? -1 : 1) * out1(r), 0.0f);
    }
}

static void screen_objects(int row, VmObj* o, const VmState* r)
{
    int i, k;
    switch (row) {
    case MU_VIDEO_OUTPUT: {   /* a plug that goes into one of three sockets */
        const f32 y = 1.55f - r->e * 1.45f, span = fabsf(r->v - r->f), fr = fabsf(r->v - r->e) / (span > 1.0f ? span : 1.0f);
        const f32 x = vm_mix(-1.9f, -0.75f, fabsf(2.0f * fr - 1.0f));
        BAR(2.6f, 4.7f, 0.5f, GOLD, 0.9f, 0.1f, 0);
        for (i = 0; i < 3; i++) {
            const f32 Y = 1.55f - i * 1.45f;
            BAR(1.7f, 1.02f, 0.2f, DARK, 0.9f, Y, 0.24f);
            if (i == 0) {
                BAR(1.1f, 0.62f, 0.1f, GOLD, 0.9f, Y, 0.36f);
            } else if (i == 1) {
                BAR(0.8f, 0.7f, 0.1f, GOLD, 0.9f, Y, 0.36f);
                BAR(0.55f, 0.45f, 0.06f, DARK, 0.9f, Y, 0.42f);
            } else {
                BAR(1.2f, 0.3f, 0.1f, GOLD, 0.9f, Y - 0.12f, 0.36f);
                DISC(0.13f, 0, 0.1f, RED, 1.3f, Y + 0.22f, 0.36f);
            }
        }
        BAR(1.5f, 0.8f, 0.8f, RED, x, y, 0.5f);
        BAR(0.5f, 0.24f, 0.16f, GOLD, x + 0.95f, y + 0.18f, 0.5f);
        BAR(0.5f, 0.24f, 0.16f, GOLD, x + 0.95f, y - 0.18f, 0.5f);
        BAR(1.4f, 0.26f, 0.26f, DARK, x - 1.35f, y, 0.5f);
        break;
    }
    case MU_VIDEO_MISTER: {   /* a dish that turns, looking for a MiSTer, and stands still with its red lamp lit when it has one */
        f32 rim[32];
        BAR(2.2f, 0.5f, 1.4f, GOLD, 0, -1.9f, 0);
        BAR(0.3f, 1.5f, 0.3f, GOLD, 0, -1.0f, 0);
        for (i = 0; i < 32; i++) {
            rim[i] = 1.55f;
        }
        ADD(vm_round(M_DISH, rim, 32, 0.3f, 0.5f, 0.16f), GOLD, 0, 0.7f, 0.1f);
        DISC(0.34f, 0, 0.9f, GOLD, 0, 0.7f, 0.5f);
        DISC(0.24f, 0, 0.3f, V.looking || r->v == 0 ? DARK : RED, 0, 0.7f, 1.05f);
        if (V.looking) {
            const f32 q = V.t % 45 / 45.0f, w = 0.4f + q * 1.3f;
            for (i = 0; i < 32; i++) {
                rim[i] = 1.0f;
            }
            size(ADD(vm_round(M_WAVE, rim, 32, 0.88f, 0.1f, 0.02f), RED, 0, 0.7f, 1.0f + q * 2.0f), w, w, 1.0f);
            o->r[1] = 0.8f * vm_cross(V.t);
        }
        break;
    }
    case MU_VIDEO_LZ4: {   /* a press: LZ4 squeezes the block flat */
        const f32 h = vm_mix(2.3f, 0.75f, r->e), y = -1.62f + h + 0.22f;
        BAR(4.2f, 0.5f, 2.0f, GOLD, 0, -1.9f, 0);
        BAR(0.36f, 4.2f, 0.36f, GOLD, -1.8f, 0.2f, 0);
        BAR(0.36f, 4.2f, 0.36f, GOLD, 1.8f, 0.2f, 0);
        BAR(4.2f, 0.4f, 1.4f, GOLD, 0, 2.3f, 0);
        size(BAR(1, 1, 1, 0x969696, 0, -1.62f + h * 0.5f, 0), vm_mix(1.7f, 2.6f, r->e), h, 1.4f);
        BAR(3.2f, 0.42f, 1.7f, RED, 0, y, 0);
        size(BAR(0.5f, 1, 0.5f, GOLD, 0, (y + 2.3f) * 0.5f, 0), 1, more_than(2.3f - y, 0.1f), 1);
        break;
    }
    case MU_VIDEO_LINES: {   /* a comb of lines: 480i lights the two halves in turn; 240p pulls one half out */
        const int f = V.t / 12 % 2;
        for (i = 0; i < 10; i++) {
            const int odd = i % 2, lit = r->v ? !odd : odd == f;
            const f32 y = 1.95f - i * 0.43f;
            VmPart* p = BAR(4.2f, 0.3f, 0.5f, lit ? GOLD : 0x463E28, odd ? r->e * 3.1f : 0.0f, y, odd ? -r->e * 0.3f : 0.0f);
            if (odd) {
                p->s[0] = 1.0f - 0.82f * r->e;
            }
        }
        BAR(0.3f, 4.7f, 0.8f, GOLD, -2.25f, 0, 0);
        BAR(0.3f, 4.7f, 0.8f, GOLD, 2.25f, 0, 0);
        break;
    }
    case MU_VIDEO_TVTYPE: {   /* the channel knob of a television, clicking round to one of three */
        const f32 a = VM_PI * 0.75f - r->e * VM_PI * 0.25f;
        BAR(4.2f, 4.2f, 0.5f, GOLD, 0, 0.1f, -0.2f);
        DISC(1.75f, 0, 0.2f, DARK, 0, -0.1f, 0.1f);
        ADD(notched(M_CHAN, 36, 2, 1, 1.08f, 1.18f, 0, 0.8f, 0.12f), GOLD, 0, -0.1f, 0.5f);
        BAR(0.42f, 2.0f, 0.5f, RED, 0, -0.1f, 1.0f)->r[2] = a - VM_PI * 0.5f;
        for (i = 0; i < 3; i++) {
            const f32 q = VM_PI * 0.75f - i * VM_PI * 0.25f;
            BAR(0.34f, 0.34f, 0.2f, i == r->v ? PALE : 0x5A5032, 1.48f * cosf(q), -0.1f + 1.48f * sinf(q), 0.22f);
        }
        break;
    }
    case MU_VIDEO_CLOCK: {   /* a toothed rack running past a pointer: 2560 fine teeth, or 640 coarse ones */
        static const f32 point[3][2] = { { -0.4f, 0.7f }, { 0.0f, -0.5f }, { 0.4f, 0.7f } };
        const int n = r->v ? 4 : 11, every = r->v ? 24 : 60;
        const f32 w = 5.0f / n, go = V.t % every / (f32) every;
        BAR(5.2f, 0.7f, 0.9f, GOLD, 0, -1.1f, 0);
        BAR(5.2f, 0.3f, 0.9f, GOLD, 0, 1.9f, 0);
        for (i = 0; i < n; i++) {
            BAR(1, 1.5f, 0.7f, GOLD, -2.5f + (i + go) * w + w * 0.5f, -0.1f, 0)->s[0] = w * 0.55f;
        }
        ADD(OUTLINE(M_POINT, point, 0.5f, 0.06f), RED, 0, 1.35f - (go < 0.5f ? 0.14f : 0.0f), 0.2f);
        break;
    }
    case MU_VIDEO_DISPLAY: {   /* a monitor with a loose window in it, that grows to its edges; Exclusive bolts it down */
        const f32 w = r->e < 1.0f ? r->e : 1.0f, b = more_than(r->e - 1.0f, 0.0f), q = vm_mix(0.52f, 1.0f, w);
        BAR(5.4f, 0.34f, 0.7f, GOLD, 0, 1.75f, 0);
        BAR(5.4f, 0.34f, 0.7f, GOLD, 0, -1.35f, 0);
        BAR(0.34f, 3.44f, 0.7f, GOLD, -2.6f, 0.2f, 0);
        BAR(0.34f, 3.44f, 0.7f, GOLD, 2.6f, 0.2f, 0);
        BAR(0.7f, 0.5f, 0.5f, GOLD, 0, -1.75f, 0);
        BAR(2.4f, 0.26f, 1.0f, GOLD, 0, -2.05f, 0);
        BAR(4.9f, 2.8f, 0.1f, DARK, 0, 0.2f, -0.25f);
        size(BAR(4.9f, 2.8f, 0.22f, GOLD, vm_mix(-0.5f, 0, w), vm_mix(0, 0.2f, w), vm_mix(0.9f, 0.1f, w)), q, q, 1);
        if (w < 0.98f) {
            size(BAR(4.9f, 0.5f, 0.2f, RED, vm_mix(-0.5f, 0, w), vm_mix(0, 0.2f, w) + q * 1.18f, vm_mix(1.0f, 0.2f, w)), q, 1.0f - w, 1);
        }
        if (b > 0.02f) {
            f32 rim[6];
            for (i = 0; i < 6; i++) {
                rim[i] = 0.34f;
            }
            for (i = 0; i < 4; i++) {
                ADD(vm_round(M_BOLT, rim, 6, 0, 0.3f, 0.06f), RED, i & 1 ? 2.05f : -2.05f, i & 2 ? 1.2f : -0.8f, vm_mix(2.2f, 0.32f, b))->r[2] = b * 6.0f;
            }
        }
        break;
    }
    case MU_VIDEO_WINDOW: {   /* a frame pulled bigger by its corner */
        static const f32 pull[10][2] = { { -0.95f, 0 }, { -0.35f, -0.6f }, { -0.35f, -0.24f }, { 0.35f, -0.24f }, { 0.35f, -0.6f },
                                         { 0.95f, 0 }, { 0.35f, 0.6f }, { 0.35f, 0.24f }, { -0.35f, 0.24f }, { -0.35f, 0.6f } };
        const int at = r->v < V.sizes ? r->v : V.sizes > 0 ? V.sizes - 1 : 0;
        const f32 a = V.sizes > 0 ? V.size[at][0] / (f32) V.size[at][1] : 1.2167f, most = 5.0f / a < 3.7f ? 5.0f / a : 3.7f;
        const f32 h = most * vm_mix(0.42f, 1.0f, V.sizes > 1 ? r->e / (V.sizes - 1) : 1.0f), w = h * a, x0 = -2.5f, y0 = 1.9f;
        const f32 p = 0.35f * out1(r) * r->way;
        VmPart* q;
        size(BAR(1, 0.3f, 0.5f, GOLD, x0 + w * 0.5f, y0, 0), w, 1, 1);
        size(BAR(1, 0.3f, 0.5f, GOLD, x0 + w * 0.5f, y0 - h, 0), w, 1, 1);
        size(BAR(0.3f, 1, 0.5f, GOLD, x0, y0 - h * 0.5f, 0), 1, h, 1);
        size(BAR(0.3f, 1, 0.5f, GOLD, x0 + w, y0 - h * 0.5f, 0), 1, h, 1);
        size(BAR(1, 1, 0.1f, DARK, x0 + w * 0.5f, y0 - h * 0.5f, -0.1f), w, h, 1);
        q = ADD(OUTLINE(M_PULL, pull, 0.5f, 0.09f), RED, x0 + w + p * 0.7f, y0 - h - p * 0.7f, 0.5f);
        q->r[2] = -VM_PI * 0.25f;
        size(q, 0.85f, 0.85f, 1);
        o->s = 0.9f;
        o->y = 0.2f;
        break;
    }
    }
    (void) k;
}

static void sync_objects(int row, VmObj* o, const VmState* r)
{
    int i, d;
    switch (row) {
    case MU_VIDEO_SYNC: {   /* the game's wheel (big) and the display's: apart, waiting for each other, following, or held by a catch */
        static const f32 stop[5][2] = { { -0.28f, -1.1f }, { 0.28f, -1.1f }, { 0.2f, 0.5f }, { 0, 0.95f }, { -0.2f, 0.5f } };
        const f32 off = more_than(1.0f - r->e, 0.0f), a = V.t % 200 / 200.0f * 2.0f * VM_PI, whole = V.t / 100.0f * VM_PI;
        const f32 vr = r->v == 2 ? 1.06f + 0.07f * vm_cross(V.t) : 1.0f, rate = r->v == 0 ? 1.37f : 1.0f, c = vm_clamp(r->e - 2.0f, 0.0f, 1.0f);
        VmPart* p;
        ADD(gear(16, 1.65f), GOLD, -1.05f - 0.2f * off, 0.3f, 0)->r[2] = -a;
        p = ADD(gear(9, 1.0f), RED, vm_mix(1.42f, 1.95f, off) + (vr - 1.0f) * 0.9f, 0.3f - 0.75f * off, 0);
        p->r[2] = whole * 16.0f / 9.0f * rate + VM_PI / 9.0f + VM_PI / 36.0f;
        size(p, vr, vr, 1);
        if (c > 0.02f) {
            const f32 q = a * 16.0f / 2.0f / VM_PI;
            ADD(OUTLINE(M_CATCH, stop, 0.5f, 0.08f), GOLD, -1.05f, vm_mix(-3.4f, -1.95f, c) + (q - floorf(q) < 0.25f ? 0.16f : 0), 0.1f);
        }
        break;
    }
    case MU_VIDEO_VRRDELAY: {   /* a stopwatch: On, the hand goes most of the way round before the game starts */
        static const f32 hand[4][2] = { { -0.12f, -0.3f }, { 0.12f, -0.3f }, { 0.05f, 1.15f }, { -0.05f, 1.15f } };
        const f32 cyc = V.t % 100 / 100.0f, go = vm_mix(0.04f, 0.72f, r->e);
        DISC(1.85f, 1.5f, 0.7f, GOLD, 0, -0.1f, 0);
        DISC(1.5f, 0, 0.2f, DARK, 0, -0.1f, -0.2f);
        BAR(0.5f, 0.5f, 0.5f, GOLD, 0, 2.05f, 0);
        BAR(0.9f, 0.26f, 0.6f, GOLD, 0, 2.4f - (cyc < 0.06f ? 0.14f : 0), 0);
        for (i = 0; i < 12; i++) {
            const f32 a = VM_PI * 0.5f - i / 12.0f * 2.0f * VM_PI;
            const int lit = i / 12.0f >= go && i / 12.0f < go + 0.26f;
            BAR(0.32f, 0.12f, 0.14f, lit ? PALE : 0x787878, 1.24f * cosf(a), -0.1f + 1.24f * sinf(a), 0.02f)->r[2] = a;
        }
        ADD(OUTLINE(M_HAND, hand, 0.16f, 0.03f), RED, 0, -0.1f, 0.22f)->r[2] = -cyc * 2.0f * VM_PI;
        break;
    }
    case MU_VIDEO_FLIP: {   /* a lever on a rail with its stops: down is earlier, up is later, a notch at Auto */
        const f32 y = r->e > 0 ? r->e / 10.0f * 1.05f + 0.55f : 0.55f + r->e / 20.0f * 2.1f;
        BAR(0.34f, 4.2f, 0.4f, GOLD, -1.1f, 0.15f, 0);
        BAR(0.34f, 4.2f, 0.4f, GOLD, 1.1f, 0.15f, 0);
        BAR(2.6f, 0.34f, 0.6f, GOLD, 0, 2.2f, 0);
        BAR(2.6f, 0.34f, 0.6f, GOLD, 0, -1.9f, 0);
        BAR(1.86f, 3.8f, 0.1f, DARK, 0, 0.15f, -0.2f);
        for (i = 0; i <= 6; i++) {
            BAR(i == 4 ? 0.8f : 0.42f, 0.1f, 0.2f, i == 4 ? PALE : GOLD, i == 4 ? 1.75f : 1.55f, -1.55f + i * 0.525f, 0);
        }
        BAR(3.3f, 0.5f, 0.9f, RED, 0, y, 0.4f);
        DISC(0.42f, 0, 1.1f, GOLD, 0, y, 0.6f);
        break;
    }
    case MU_VIDEO_REFLEX: {   /* a button and its spark: Off, the spark sets out late; Boost turns the crank as well */
        static const f32 bolt[7][2] = { { 0.25f, 1.9f }, { -0.95f, -0.15f }, { -0.15f, -0.15f }, { -0.5f, -1.9f }, { 0.95f, 0.45f }, { 0.1f, 0.45f }, { 0.75f, 1.9f } };
        const int c = V.t % 100, wait = r->v == 0 ? 30 : 6, lit = c >= wait && c < wait + 30;
        const f32 press = c < 50 ? vm_spark(c) : 0, b = vm_clamp(r->e - 1.0f, 0, 1), q = lit ? vm_bump(c - wait) : 0.82f;
        VmPart* p;
        DISC(1.35f, 1.05f, 0.5f, GOLD, -1.35f, -0.3f, 0);
        DISC(0.95f, 0, 0.9f, RED, -1.35f, -0.3f, 0.3f - 0.5f * press);
        p = size(ADD(OUTLINE(M_SPARK, bolt, 0.55f, 0.09f), GOLD, 1.45f, 0.25f, 0), q, q, 1);
        p->lit = lit ? 1.0f : 0.35f;
        if (b > 0.02f) {
            p = size(ADD(notched(M_REV, 40, 2, 1, 2.2f, 2.45f, 2.0f, 0.22f, 0.04f), RED, 1.45f, 0.25f, -0.5f), b * 0.9f, b * 0.9f, 1);
            p->r[2] = -2.0f * vm_mark((f32) (V.t % 200));
        }
        o->s = vm_mix(1.0f, 0.86f, b);
        break;
    }
    case MU_VIDEO_TOP: shade(o, r, 1.0f); break;
    case MU_VIDEO_BOTTOM: shade(o, r, -1.0f); break;
    case MU_VIDEO_WAIT: {   /* a gate with a counterweight: the flip is held that many lines */
        const f32 y = 1.9f - r->e / 12.0f * 3.36f;
        BAR(0.4f, 4.4f, 0.6f, GOLD, -2, 0.1f, 0);
        BAR(5, 0.4f, 0.9f, GOLD, 0, -2, 0);
        for (i = 0; i <= 12; i++) {
            BAR(0.26f, 0.08f, 0.2f, i <= r->e ? PALE : DARK, -1.62f, 1.9f - i * 0.28f, 0.2f);
        }
        BAR(3.7f, 0.3f, 0.4f, RED, 0.2f, y, 0.3f);
        DISC(0.32f, 0.1f, 0.7f, GOLD, -2, y, 0.3f);
        BAR(0.7f, 0.9f, 0.7f, GOLD, 1.6f, y - 0.5f, 0.3f);
        break;
    }
    case MU_VIDEO_BUDGET: {   /* a balance: more weight on the safe side as the share goes up */
        static const f32 stand[4][2] = { { -1, -2.1f }, { 1, -2.1f }, { 0.2f, 0.7f }, { -0.2f, 0.7f } };
        const f32 a = vm_mix(-0.3f, 0.24f, r->e / 3.0f);
        ADD(OUTLINE(M_STAND, stand, 0.7f, 0.1f), GOLD, 0, 0, 0);
        BAR(5, 0.28f, 0.4f, GOLD, 0, 0.85f, 0.2f)->r[2] = -a;
        DISC(0.3f, 0, 0.8f, RED, 0, 0.85f, 0.2f);
        for (d = -1; d <= 1; d += 2) {
            const f32 x = d * 2.2f * cosf(a), y = 0.85f - d * 2.2f * sinf(a);
            BAR(0.1f, 1.1f, 0.1f, GOLD, x, y - 0.55f, 0.2f);
            DISC(0.8f, 0, 0.24f, GOLD, x, y - 1.15f, 0.2f)->r[0] = VM_PI * 0.5f;
            for (i = 0; i < (d > 0 ? r->v + 1 : 1); i++) {
                BAR(0.8f, 0.34f, 0.7f, d > 0 ? RED : DARK, x, y - 0.88f + i * 0.36f, 0.2f);
            }
        }
        break;
    }
    case MU_VIDEO_ROOM: {   /* a wheel wound back with its spring: the room kept to wind back in */
        static const s8 many[4] = { 0, 2, 4, 7 };
        const int n = many[vm_clamp(r->v, 0, 3) == r->v ? r->v : 0], q = V.t % 100;
        const f32 back = (q < 50 ? vm_turn((f32) q) : 1.0f - vm_rise((f32) (q - 50))) * n / 8.0f * 2.0f * VM_PI;
        ADD(notched(M_REEL, 32, 4, 2, 1.5f, 1.28f, 0.3f, 0.5f, 0.08f), GOLD, 0, 0, 0)->r[2] = back;
        DISC(0.42f, 0, 1, RED, 0, 0, 0);
        for (i = 0; i < 8; i++) {
            const f32 a = VM_PI * 0.5f + i / 8.0f * 2.0f * VM_PI;
            BAR(0.42f, 0.3f, 0.3f, i > 0 && i <= n ? RED : i ? DARK : PALE, 2.05f * cosf(a), 2.05f * sinf(a), 0)->r[2] = a;
        }
        BAR(0.24f, 1, 0.2f, PALE, -0.85f * sinf(back), 0.85f * cosf(back), 0.35f)->r[2] = back;
        break;
    }
    case MU_VIDEO_TEAR: {   /* a film strip cut across */
        int s;
        for (d = 1; d >= -1; d -= 2) {
            const f32 y = d * 1.02f + 0.1f;
            BAR(3.6f, 1.95f, 0.3f, GOLD, 0, y, 0);
            BAR(2.4f, 1.45f, 0.1f, DARK, 0, y, 0.16f);
            for (s = -1; s <= 1; s += 2) {
                for (i = 0; i < 3; i++) {
                    BAR(0.3f, 0.3f, 0.1f, DARK, s * 1.48f, y + (i - 1) * 0.58f, 0.16f);
                }
            }
        }
        break;
    }
    case MU_VIDEO_LOAD: {   /* a weight set down on a plate: heavier, bigger, and the plate gives */
        static const f32 weight[4][2] = { { -1.5f, -1.1f }, { 1.5f, -1.1f }, { 1, 1.1f }, { -1, 1.1f } };
        const f32 k = vm_mix(0.55f, 1, r->e / 5.0f), sink = -0.12f * r->e + 0.3f * out1(r);
        f32 rim[24];
        for (i = 0; i < 24; i++) {
            rim[i] = 0.62f;
        }
        size(ADD(OUTLINE(M_WEIGHT, weight, 1.6f, 0.14f), GOLD, 0, sink - 0.55f + 1.1f * k, 0), k, k, k);
        size(ADD(vm_round(M_EYE, rim, 24, 0.36f, 0.35f, 0.06f), GOLD, 0, sink - 0.55f + 2.45f * k, 0), k, k, k);
        BAR(3.6f, 0.3f, 1.8f, RED, 0, sink - 0.75f, 0);
        BAR(0.7f, 1.1f, 0.7f, DARK, 0, -1.5f, 0);
        BAR(4.4f, 0.3f, 2, GOLD, 0, -2.05f, 0);
        break;
    }
    }
}

static void shape_objects(int row, VmObj* o, const VmState* r)
{
    int d;
    switch (row) {
    case MU_VIDEO_ASPECT: {   /* a picture frame whose sides slide out, pulled by a handle at each end */
        static const f32 as[5] = { 73.0f / 60.0f, 73.0f / 60.0f, 4.0f / 3.0f, 16.0f / 9.0f, 2.02f };
        const int i = (int) r->e;
        const f32 h = 2.55f, w = h * vm_mix(as[i], as[i < 4 ? i + 1 : 4], r->e - i);
        size(BAR(1, 0.36f, 0.6f, GOLD, 0, h * 0.5f, 0), w, 1, 1);
        size(BAR(1, 0.36f, 0.6f, GOLD, 0, -h * 0.5f, 0), w, 1, 1);
        size(BAR(1, 1, 0.1f, DARK, 0, 0, -0.1f), w, h, 1);
        for (d = -1; d <= 1; d += 2) {
            BAR(0.42f, 3.05f, 0.8f, GOLD, d * w * 0.5f, 0, 0);
            grip(o, d * (w * 0.5f + 0.3f + 0.3f * out1(r)), 0, 0, d < 0 ? VM_PI : 0)->s[0] = 0.72f;
        }
        break;
    }
    case MU_VIDEO_WIDTH: {   /* the television's picture pulled wide or narrow by its two sides */
        const f32 w = vm_mix(2.4f, 4.4f, (r->e - 80.0f) / 40.0f);
        BAR(5.6f, 0.3f, 0.8f, GOLD, 0, -1.7f, -0.2f);
        size(BAR(1, 2.6f, 0.5f, GOLD, 0, 0, 0), w, 1, 1);
        size(BAR(1, 2.1f, 0.1f, DARK, 0, 0, 0.25f), w - 0.5f, 1, 1);
        for (d = -1; d <= 1; d += 2) {
            grip(o, d * (w * 0.5f + 0.22f + 0.3f * out1(r)), 0, 0.2f, d < 0 ? VM_PI : 0)->s[1] = 1.5f;
        }
        break;
    }
    case MU_VIDEO_WIDE:   /* two doors that slide apart */
        BAR(5.6f, 0.34f, 0.9f, GOLD, 0, 1.85f, 0);
        BAR(5.6f, 0.34f, 0.9f, GOLD, 0, -1.65f, 0);
        BAR(5.2f, 3.2f, 0.1f, DARK, 0, 0.1f, -0.35f);
        for (d = -1; d <= 1; d += 2) {
            const f32 x = d * vm_mix(0.95f, 2.15f, r->e);
            size(BAR(1, 3.1f, 0.3f, GOLD, x, 0.1f, 0), vm_mix(1.85f, 0.85f, r->e), 1, 1);
            BAR(0.16f, 0.9f, 0.3f, RED, x - d * vm_mix(0.62f, 0.2f, r->e), 0.1f, 0.25f);
        }
        size(BAR(0.1f, 3.1f, 0.1f, PALE, 0, 0.1f, -0.2f), more_than(r->e * 22.0f, 0.01f), 1, 1);
        break;
    case MU_VIDEO_HPOS: wheel(o, r, 0); break;
    case MU_VIDEO_VPOS: wheel(o, r, 1); break;
    }
}

static void stair(VmObj* o, const VmState* r)   /* a stair that wears down to a slope */
{
    static const s8 steps[4] = { 3, 6, 12, 1 };
    const int n = steps[r->v & 3];
    const f32 up = more_than(vm_rise((f32) r->k), 0.02f);
    f32 p[26][2];
    int i, at = 2;
    p[0][0] = -2.3f; p[0][1] = -1.7f; p[1][0] = 2.3f; p[1][1] = -1.7f;
    if (n == 1) {
        p[2][0] = 2.3f; p[2][1] = 1.9f;
        at = 3;
    } else {
        for (i = n; i > 0; i--) {
            const f32 y = -1.7f + 3.6f * i / n;
            p[at][0] = -2.3f + 4.6f * i / n; p[at++][1] = y;
            p[at][0] = -2.3f + 4.6f * (i - 1) / n; p[at++][1] = y;
        }
    }
    size(ADD(vm_solid(M_STAIR + n, p, at, 1.3f, n > 6 ? 0.03f : 0.07f), GOLD, 0, 0.1f - 1.7f * (1.0f - vm_rise((f32) r->k)), 0), 1, up, 1);
}

static void picture_objects(int row, VmObj* o, const VmState* r)
{
    int i, j;
    switch (row) {
    case MU_VIDEO_RESOLUTION: {   /* one slab that breaks into more and smaller blocks */
        const int n = r->v == 0 ? 4 : r->v + 1;
        const f32 k = r->k < 5 ? 1.0f - vm_rise((f32) r->k) : 0, w = 3.7f / n;
        for (i = 0; i < n; i++) {
            for (j = 0; j < n; j++) {
                const f32 x = (i + 0.5f) * w - 1.85f, y = (j + 0.5f) * w - 1.7f;
                size(BAR(1, 1, 1, (i + j) % 2 ? 0x696969 : GOLD, x * (1 + 0.3f * k), y * (1 + 0.3f * k), k * 1.6f * sinf(i * 2.1f + j * 3.3f)),
                     w * 0.93f, w * 0.93f, more_than(w * 0.7f, 0.35f));
            }
        }
        break;
    }
    case MU_VIDEO_AA: stair(o, r); break;
    case MU_VIDEO_TEXTURES:   /* a chequered tile, laid back: the finer the filter, the flatter it can lie and still be read */
        BAR(4.7f, 4.7f, 0.5f, GOLD, 0, 0, 0);
        vm_face(o, 4.3f, 4.3f, PIC_CHECK, 0, 0, 0.27f);
        o->r[0] = vm_mix(-0.35f, -1.12f, r->e / 4.0f);
        o->y = 0.15f;
        o->s = vm_mix(0.78f, 0.96f, r->e / 4.0f);
        break;
    case MU_VIDEO_SHADERS: {   /* the cube being made: a side that turns up late, one heavy block, or a plain side finished as it turns */
        const int c = V.t % 75, now = V.t / 75 % 4, uber = r->v == 1;
        BAR(2.9f, 2.9f, 2.9f, uber ? GOLD : DARK, 0, 0, 0);
        for (i = 0; i < 4; i++) {
            const f32 a = i * VM_PI * 0.5f;
            const int late = i == now;
            f32 z;
            if (uber) {
                vm_face(o, 2.9f, 2.9f, PIC_PAT + i, 1.47f * sinf(a), 0, 1.47f * cosf(a))->r[1] = a;
                continue;
            }
            if (late && r->v == 0 && c < 38) {
                continue;
            }
            z = 1.5f + (late && r->v == 0 ? (1.0f - vm_rise((f32) (c - 38))) * 1.6f : 0);
            BAR(2.9f, 2.9f, 0.14f, GOLD, z * sinf(a), 0, z * cosf(a))->r[1] = a;
            if (!(late && r->v == 2 && c < 30)) {
                vm_face(o, 2.9f, 2.9f, PIC_PAT + i, (z + 0.08f) * sinf(a), 0, (z + 0.08f) * cosf(a))->r[1] = a;
            }
        }
        if (uber) {
            BAR(3.35f, 0.5f, 3.35f, RED, 0, -1.2f, 0);
            BAR(3.35f, 0.5f, 3.35f, RED, 0, 1.2f, 0);
        }
        o->r[1] = -(now - 1 + vm_turn((f32) c)) * VM_PI * 0.5f;
        o->s = 0.93f;
        break;
    }
    case MU_VIDEO_RENDERER:   /* the engine is a block with a name on each side: choosing turns the next one to the front */
        BAR(3.2f, 3.2f, 3.2f, GOLD, 0, 0, 0);
        for (i = 0; i < 3; i++) {
            const f32 a = i * VM_PI * 0.5f;
            vm_face(o, 2.9f, 2.9f, PIC_NAME + i, 1.62f * sinf(a), 0, 1.62f * cosf(a))->r[1] = a;
        }
        o->r[1] = -r->e * VM_PI * 0.5f;
        break;
    case MU_VIDEO_DEFLICKER: {   /* Melee's own cube */
        VmPart* p = vm_add(o, vm_bar(1, 1, 1), GOLD, 0, 0, 0);
        p->kind = 2;
        p->r[0] = (1.0f - V.t % 300 / 300.0f) * 2.0f * VM_PI;
        o->r[0] = -0.610865f;
        o->r[1] = -0.61084f + vm_cube(V.t);
        break;
    }
    }
}

static void motion_objects(int row, VmObj* o, const VmState* r)
{
    int i;
    switch (row) {
    case MU_VIDEO_BEAM: {   /* a picture tube: On, the gun at the back lights and a line runs down its face */
        const f32 y = 1.25f - V.t % 60 / 60.0f * 2.5f;
        f32 rim[28];
        for (i = 0; i < 28; i++) {
            rim[i] = 1.1f;
        }
        BAR(4.4f, 3.5f, 0.5f, GOLD, 0, 0, 1);
        BAR(3.8f, 2.9f, 0.2f, DARK, 0, 0, 1.22f);
        ADD(vm_round(M_CONE, rim, 28, 0, 1.6f, 0.5f), GOLD, 0, 0, 0);
        DISC(0.5f, 0, 1.6f, GOLD, 0, 0, -1.2f);
        DISC(0.62f, 0, 0.4f, r->e > 0.5f ? RED : DARK, 0, 0, -2);
        if (r->e > 0.3f) {
            for (i = 1; i < 6; i++) {
                const int c = 230 - i * 38;
                const f32 q = y + i * 0.24f;
                BAR(3.7f, 0.22f, 0.05f, c << 16 | c << 8 | c, 0, q > 1.3f ? q - 2.6f : q, 1.33f);
            }
            BAR(3.7f, 0.2f, 0.08f, PALE, 0, y, 1.36f);
        }
        break;
    }
    case MU_VIDEO_BRIGHT: {   /* a sun: its rays grow */
        static const f32 ray[3][2] = { { 0, -0.2f }, { 1, 0 }, { 0, 0.2f } };
        const f32 k = (r->e - 10.0f) / 90.0f;
        DISC(1, 0, 0.8f, GOLD, 0, 0, 0);
        for (i = 0; i < 12; i++) {
            const f32 a = i / 12.0f * 2.0f * VM_PI + vm_slow(V.t), l = vm_mix(0.12f, i % 2 ? 1.0f : 1.35f, k);
            VmPart* p = ADD(OUTLINE(M_RAY, ray, 0.36f, 0.05f), GOLD, 1.12f * cosf(a), 1.12f * sinf(a), 0);
            p->r[2] = a;
            size(p, l, vm_mix(0.7f, 1.15f, k), 1);
        }
        o->y = 0.15f;
        break;
    }
    case MU_VIDEO_GAMMA:   /* steps from dark to light: the bend of the row is the gamma */
        BAR(5.2f, 0.26f, 1.1f, GOLD, 0, -1.75f, 0);
        for (i = 0; i < 7; i++) {
            const f32 x = (i + 1) / 7.0f, h = 3.6f * powf(x, r->e / 10.0f);
            const int c = (int) (40.0f + 215.0f * x);
            size(BAR(0.56f, 1, 0.8f, c << 16 | c << 8 | c, -2.1f + i * 0.7f, -1.6f + h * 0.5f, 0), 1, more_than(h, 0.06f), 1);
        }
        break;
    case MU_VIDEO_SCAN: {   /* an arrow that swings to the way the beam runs, and moves along it */
        static const f32 arrow[7][2] = { { -1.7f, -0.5f }, { 0.2f, -0.5f }, { 0.2f, -1.3f }, { 1.9f, 0 }, { 0.2f, 1.3f }, { 0.2f, 0.5f }, { -1.7f, 0.5f } };
        static const f32 to[5] = { 0, -VM_PI * 0.5f, VM_PI * 0.5f, 0, VM_PI };
        f32 a, m;
        if (r->v == 0) {
            DISC(1.6f, 1, 0.6f, GOLD, 0, 0, 0);
            BAR(2.6f, 0.5f, 0.5f, RED, 0, 0, 0)->r[2] = VM_PI * 0.25f;
            break;
        }
        a = fmodf(to[r->v] - r->from + 3.0f * VM_PI, 2.0f * VM_PI) - VM_PI;
        a = r->from + a * vm_turn((f32) r->k);
        m = 0.35f * vm_rise(V.t % 50 / 4.0f);
        ADD(OUTLINE(M_ARROW, arrow, 0.7f, 0.11f), GOLD, m * cosf(a), m * sinf(a), 0)->r[2] = a;
        break;
    }
    case MU_VIDEO_START: {   /* a dial with a pointer */
        const f32 a = VM_PI * 1.25f - r->e / 95.0f * VM_PI * 1.5f;
        ADD(notched(M_KNOB, 48, 2, 1, 1.28f, 1.36f, 0, 1, 0.1f), GOLD, 0, -0.1f, 0.2f);
        BAR(0.24f, 0.95f, 0.3f, RED, 0.75f * cosf(a), -0.1f + 0.75f * sinf(a), 0.74f)->r[2] = a - VM_PI * 0.5f;
        for (i = 0; i <= 10; i++) {
            const f32 q = VM_PI * 1.25f - i / 10.0f * VM_PI * 1.5f;
            BAR(0.4f, 0.13f, 0.2f, i / 10.0f <= r->e / 95.0f + 0.01f ? PALE : DARK, 1.8f * cosf(q), -0.1f + 1.8f * sinf(q), 0)->r[2] = q;
        }
        break;
    }
    case MU_VIDEO_LCD: {   /* a shield in front of the panel: On, it closes over it */
        static const f32 shield[10][2] = { { 0, -1.9f }, { 0.95f, -1.2f }, { 1.45f, -0.1f }, { 1.45f, 1.35f }, { 0.75f, 1.45f },
                                           { 0, 1.8f }, { -0.75f, 1.45f }, { -1.45f, 1.35f }, { -1.45f, -0.1f }, { -0.95f, -1.2f } };
        BAR(4.4f, 3, 0.3f, GOLD, 0, 0.1f, -0.5f);
        BAR(3.9f, 2.5f, 0.1f, DARK, 0, 0.1f, -0.32f);
        ADD(OUTLINE(M_SHIELD, shield, 0.5f, 0.14f), GOLD, vm_mix(2.4f, 0, r->e), 0.1f - vm_mix(0.6f, 0, r->e), 0.7f);
        break;
    }
    case MU_VIDEO_TIMING: {   /* a padlock: Steady shuts it; Stretch, it is open on its spring */
        const f32 up = r->e;
        f32 p[34][2];
        int n = 0;
        for (i = 0; i <= 14; i++) {
            p[n][0] = 1.15f * cosf(i / 14.0f * VM_PI); p[n++][1] = 1.15f * sinf(i / 14.0f * VM_PI);
        }
        p[n][0] = -1.15f; p[n++][1] = -1.5f;
        p[n][0] = -0.72f; p[n++][1] = -1.5f;
        for (i = 14; i >= 0; i--) {
            p[n][0] = 0.72f * cosf(i / 14.0f * VM_PI); p[n++][1] = 0.72f * sinf(i / 14.0f * VM_PI);
        }
        p[n][0] = 0.72f; p[n++][1] = -0.5f;
        p[n][0] = 1.15f; p[n++][1] = -0.5f;
        ADD(vm_solid(M_SHACKLE, p, n, 0.42f, 0.06f), GOLD, 0, 0.75f + up, 0);
        BAR(3.3f, 2.4f, 1, GOLD, 0, -0.85f, 0);
        DISC(0.36f, 0, 0.2f, DARK, 0, -0.65f, 0.5f);
        BAR(0.26f, 0.8f, 0.2f, DARK, 0, -1.05f, 0.5f);
        if (up > 0.05f) {
            for (i = 0; i < 4; i++) {
                BAR(0.62f, 0.12f, 0.5f, RED, 0.93f, 0.42f + i * up / 4.0f, 0)->r[2] = i % 2 ? 0.35f : -0.35f;
            }
        }
        o->y = -0.15f + (r->v == 0 ? vm_shiver(r->k - 5) : 0);
        o->s = 0.93f;
        break;
    }
    }
}

/* How each stands: tipped, turned, leaned. The ones left out face the front. */
static const struct { u8 row; f32 tip, turn, lean; } poses[] = {
    { MU_VIDEO_DISPLAY, 0.12f, 0.46f, 0 }, { MU_VIDEO_LZ4, 0.26f, -0.55f, 0 }, { MU_VIDEO_TVTYPE, -0.14f, 0.34f, 0 },
    { MU_VIDEO_CLOCK, 0.34f, -0.24f, 0 }, { MU_VIDEO_OUTPUT, 0.08f, -0.3f, 0 }, { MU_VIDEO_VRRDELAY, -0.12f, 0.3f, 0.16f },
    { MU_VIDEO_FLIP, 0.14f, -0.6f, 0 }, { MU_VIDEO_REFLEX, 0.42f, 0.2f, 0 }, { MU_VIDEO_WAIT, 0.1f, 0.5f, 0 },
    { MU_VIDEO_ROOM, -0.2f, -0.42f, 0 }, { MU_VIDEO_LOAD, 0.3f, 0.62f, 0 }, { MU_VIDEO_TEAR, 0.06f, -0.24f, -0.17f },
    { MU_VIDEO_WIDE, 0.16f, -0.38f, 0 }, { MU_VIDEO_HPOS, 0.32f, 0.26f, 0 }, { MU_VIDEO_RESOLUTION, -0.34f, -0.6f, 0 },
    { MU_VIDEO_AA, 0.2f, 0.68f, 0 }, { MU_VIDEO_SHADERS, 0.44f, -0.34f, 0 }, { MU_VIDEO_RENDERER, 0.2f, 0.4f, 0 },
    { MU_VIDEO_BEAM, 0.16f, -0.78f, 0 }, { MU_VIDEO_GAMMA, 0.24f, 0.5f, 0 }, { MU_VIDEO_START, -0.38f, 0.16f, 0 },
    { MU_VIDEO_LCD, 0.06f, -0.5f, 0 }, { MU_VIDEO_TIMING, 0.1f, 0.36f, -0.13f },
};

/* What a CRT uses, whatever the setting says. */
static int used_on_crt(int row) { return row == MU_VIDEO_SYNC ? 3 : row == MU_VIDEO_RESOLUTION ? 1 : 0; }

void vm_object(int row, VmObj* o)
{
    VmState r = V.r[row];
    int i;
    vm_new(o);
    if (vm_locked(row)) {
        r.v = used_on_crt(row);
        r.e = r.f = (f32) r.v;
        r.k = 99;
    }
    screen_objects(row, o, &r);
    sync_objects(row, o, &r);
    shape_objects(row, o, &r);
    picture_objects(row, o, &r);
    motion_objects(row, o, &r);
    for (i = 0; i < (int) (sizeof poses / sizeof poses[0]); i++) {
        if (poses[i].row == row) {   /* turned first, then tipped, so its uprights stay upright */
            const f32 far = sqrtf(poses[i].tip * poses[i].tip + poses[i].turn * poses[i].turn) / 0.5f;
            o->turn[1] = o->r[1] + poses[i].turn;
            o->yaw = poses[i].turn;
            o->r[0] = poses[i].tip;
            o->r[1] = 0;
            o->r[2] = poses[i].lean;
            o->lit = row == MU_VIDEO_START || row == MU_VIDEO_ROOM ? 1.0f : 1.0f + 0.42f * (far < 1.0f ? far : 1.0f);
            break;
        }
    }
}
