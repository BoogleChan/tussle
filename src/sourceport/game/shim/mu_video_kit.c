/* Options > Video's drawing (mu_video.h). SPDX-License-Identifier: GPL-2.0-or-later */
#include <math.h>
#include <string.h>
#include <dolphin/gx.h>
#include <dolphin/os.h>
#include <melee/lb/lbspdisplay.h>
#include <sysdolphin/baselib/cobj.h>
#include <sysdolphin/baselib/displayfunc.h>
#include <sysdolphin/baselib/dobj.h>
#include <sysdolphin/baselib/jobj.h>
#include <sysdolphin/baselib/lobj.h>
#include <sysdolphin/baselib/mobj.h>
#include <sysdolphin/baselib/mtx.h>
#include <sysdolphin/baselib/pobj.h>
#include <sysdolphin/baselib/state.h>
#include <sysdolphin/baselib/tobj.h>
#include <mu_native.h>
#include <mu_work.h>
#include "mu_menu_kit.h"
#include "mu_video.h"

float floorf(float);   /* the decomp's math.h hasn't it */

enum { VERTS = 48000, MESHES = 420, ART_W = 288, ART_H = 156 };
enum { BLOCKS_W = 208, BLOCKS_H = 104, FLOOR_W = 288, FLOOR_H = 88, EDGE_N = 16 };
typedef struct { int id; f32 a, b, c; VmMesh m; } Kept;

static struct {
    f32 v[VERTS][6];
    int used;
    Kept kept[MESHES];
    int n_kept;
    _Alignas(32) u8 pat[4][32 * 32 / 2];
    _Alignas(32) u8 check[8 * 8 / 2];
    _Alignas(32) u8 name[3][128 * 128 / 2];
    _Alignas(32) u8 glow[32 * 32 / 2];
    _Alignas(32) u8 blocks[BLOCKS_W * BLOCKS_H * 2];
    _Alignas(32) u8 floor[FLOOR_W * FLOOR_H / 2];
    _Alignas(32) u8 edge[EDGE_N * EDGE_N / 2];
    _Alignas(32) u8 tiles[64 * 64 / 2 * 2];      /* the real floor's, with its smaller sizes */
    int blocks_now, floor_now, edge_now, gamma_now;
    HSD_MObj *gold, *cube;
    HSD_JObj* joint;
    HSD_TObj* face;
    HSD_ImageDesc face_pic[PICS];
    const HSD_ImageDesc* art;
    const HSD_Tlut* lut;
    const HSD_ImageDesc* arrow;
    f32 ex, ey, px;                              /* the camera: half a picture at distance 1, pixels a unit there */
    int clips;
    f32 clip[4][4];
    struct { f32 x0, y1, kx, ky, z, on; } c;
}* k_at;   /* outside the library: mu_work.h */
#define K (*k_at)

static _Alignas(32) u8 gamma_lut[512];   /* a palette: not in work memory */

MU_WORK(video_kit, k_at)
MU_EXCLUSIONS(video_kit, MU_EXCLUDE(k_at), MU_EXCLUDE(gamma_lut))

#define EYE 51.0f
#define DEEP 18.4f

/* ---- movements ---- */

f32 vm_mix(f32 a, f32 b, f32 k) { return a + (b - a) * k; }
f32 vm_clamp(f32 v, f32 a, f32 b) { return v < a ? a : v > b ? b : v; }
static f32 soft(f32 x) { x = vm_clamp(x, 0.0f, 1.0f); return x * x * (3.0f - 2.0f * x); }   /* two keys with level ends */
f32 vm_rise(f32 f) { return vm_clamp(f / 5.0f, 0.0f, 1.0f); }
f32 vm_slide(int f) { return soft(f / 9.0f); }
f32 vm_leave(int f) { return soft(f / 6.0f); }
f32 vm_grow(int f) { return vm_clamp(f / 3.0f, 0.0f, 1.0f); }
f32 vm_turn(f32 f) { return soft(f / 10.0f); }
f32 vm_over(int f) { return soft(f / 15.0f); }
f32 vm_bump(int f)
{
    static const f32 at[11] = { 1.0f, 1.0946f, 1.1791f, 1.2459f, 1.288f, 1.298f, 1.2319f, 1.0902f, 0.932f, 1.0007f, 1.0f };
    return f < 0 || f > 10 ? 1.0f : at[f];
}
f32 vm_push(int f) { return f < 0 || f > 6 ? 0.0f : fabsf(3 - f) / 3.0f; }
f32 vm_shiver(int f) { return f < 1 || f > 12 ? 0.0f : f % 2 ? 0.0938f : -0.0937f; }
f32 vm_pulse(int f)
{
    f %= 100;
    return 1.0f + 0.03f * (f > 90 ? soft((100 - f - 1) / 9.0f) : f / 10 % 2 ? soft((10 - f % 10) / 10.0f) : soft(f % 10 / 10.0f));
}
f32 vm_flash(int f) { return 1.0f - soft(f / 10.0f); }
f32 vm_cross(int f)
{
    f %= 100;
    return f < 10 ? -1.0f : f < 40 ? (f - 25) / 15.0f : f < 60 ? 1.0f : f < 90 ? (75 - f) / 15.0f : -1.0f;
}
f32 vm_spark(int f) { f %= 50; return f <= 5 ? f / 5.0f : f < 10 ? (10 - f) / 5.0f : 0.0f; }
f32 vm_mark(f32 f) { return f / 199.0f * 2.0f * VM_PI; }
f32 vm_slow(int f) { return f % 800 / 799.0f * 2.0f * VM_PI; }
f32 vm_cube(int f) { return -(f % 300) / 300.0f * 2.0f * VM_PI; }

/* ---- solids ---- */

static VmMesh mesh;   /* being made: all its quads, then its triangles */
static void vert(f32 x, f32 y, f32 z, f32 nx, f32 ny, f32 nz)
{
    f32* v = K.v[K.used++];
    v[0] = x; v[1] = y; v[2] = z; v[3] = nx; v[4] = ny; v[5] = nz;
}

static Kept* keep(int id, f32 a, f32 b, f32 c, int verts)   /* m.at < 0: to be made now */
{
    Kept* k;
    int i;
    for (i = 0; i < K.n_kept; i++) {
        k = &K.kept[i];
        if (k->id == id && k->a == a && k->b == b && k->c == c) {
            return k;
        }
    }
    if (K.n_kept >= MESHES || K.used + verts > VERTS) {
        return NULL;
    }
    k = &K.kept[K.n_kept++];
    k->id = id; k->a = a; k->b = b; k->c = c;
    k->m.at = -1;
    return k;
}

static void unit2(f32 x, f32 y, f32* ox, f32* oy)
{
    const f32 n = sqrtf(x * x + y * y);
    *ox = n > 0.0f ? x / n : 0.0f;
    *oy = n > 0.0f ? y / n : 0.0f;
}

static f32 side_of(const f32* a, const f32* b, const f32* c)
{
    return (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]);
}

/* An outline (anticlockwise) with thickness d and a sloped edge b wide. */
static void make_solid(const f32 (*p)[2], int n, f32 d, f32 b)
{
    f32 N[40][2], in[40][2];
    u8 id[40];
    const f32 z = d * 0.5f;
    int i, s, left = n, tries = 0;
    for (i = 0; i < n; i++) {
        const f32* w = p[(i + 1) % n];
        unit2(w[1] - p[i][1], p[i][0] - w[0], &N[i][0], &N[i][1]);
    }
    for (i = 0; i < n; i++) {
        const f32 *a = N[(i + n - 1) % n], *c = N[i];
        f32 k = 1.0f + a[0] * c[0] + a[1] * c[1];
        k = b / (k < 0.35f ? 0.35f : k);
        in[i][0] = p[i][0] - (a[0] + c[0]) * k;
        in[i][1] = p[i][1] - (a[1] + c[1]) * k;
        id[i] = (u8) i;
    }
    for (i = 0; i < n; i++) {
        const int j = (i + 1) % n;
        const f32 x = N[i][0], y = N[i][1], l = 1.0f / sqrtf(0.75f * 0.75f + 0.66f * 0.66f);
        const f32 *a = p[i], *c = p[j];
        vert(a[0], a[1], b - z, x, y, 0.0f); vert(c[0], c[1], b - z, x, y, 0.0f);
        vert(c[0], c[1], z - b, x, y, 0.0f); vert(a[0], a[1], z - b, x, y, 0.0f);
        for (s = -1; s <= 1; s += 2) {
            const f32 nx = x * 0.75f * l, ny = y * 0.75f * l, nz = 0.66f * s * l;
            vert(a[0], a[1], (z - b) * s, nx, ny, nz); vert(c[0], c[1], (z - b) * s, nx, ny, nz);
            vert(in[j][0], in[j][1], z * s, nx, ny, nz); vert(in[i][0], in[i][1], z * s, nx, ny, nz);
        }
        mesh.quads += 3;
    }
    while (left > 2 && tries < left) {   /* its faces, cut into triangles an ear at a time */
        const int A = id[(tries + left - 1) % left], B = id[tries], C = id[(tries + 1) % left];
        int ok = side_of(p[A], p[B], p[C]) > 1e-9f, k;
        for (k = 0; k < left && ok; k++) {
            const int q = id[k];
            if (q != A && q != B && q != C && side_of(p[A], p[B], p[q]) >= 0.0f && side_of(p[B], p[C], p[q]) >= 0.0f &&
                side_of(p[C], p[A], p[q]) >= 0.0f)
            {
                ok = 0;
            }
        }
        if (!ok) {
            tries++;
            continue;
        }
        for (s = -1; s <= 1; s += 2) {
            vert(in[A][0], in[A][1], z * s, 0.0f, 0.0f, (f32) s);
            vert(in[B][0], in[B][1], z * s, 0.0f, 0.0f, (f32) s);
            vert(in[C][0], in[C][1], z * s, 0.0f, 0.0f, (f32) s);
        }
        mesh.tris += 2;
        for (k = tries; k < left - 1; k++) {
            id[k] = id[k + 1];
        }
        left--;
        tries = 0;
    }
}

/* A turned part: its rim at r[i], a hole of radius ri. */
static void make_round(const f32* r, int n, f32 ri, f32 d, f32 b)
{
    const f32 z = d * 0.5f, l = 1.0f / sqrtf(0.75f * 0.75f + 0.66f * 0.66f);
    int i, s;
    for (i = 0; i < n; i++) {
        const f32 a = 2.0f * VM_PI * i / n, c = 2.0f * VM_PI * (i + 1) / n, r0 = r[i], r1 = r[(i + 1) % n];
        const f32 ca = cosf(a), sa = sinf(a), cc = cosf(c), sc = sinf(c);
        f32 ax = ca, ay = sa, bx = cc, by = sc;
        if (fabsf(r0 - r1) >= 1e-6f) {
            unit2(r1 * sc - r0 * sa, r0 * ca - r1 * cc, &ax, &ay);
            bx = ax;
            by = ay;
        }
        vert(r0 * ca, r0 * sa, b - z, ax, ay, 0.0f); vert(r1 * cc, r1 * sc, b - z, bx, by, 0.0f);
        vert(r1 * cc, r1 * sc, z - b, bx, by, 0.0f); vert(r0 * ca, r0 * sa, z - b, ax, ay, 0.0f);
        for (s = -1; s <= 1; s += 2) {
            const f32 m = 0.75f * l, nz = 0.66f * s * l;
            vert(r0 * ca, r0 * sa, (z - b) * s, ax * m, ay * m, nz); vert(r1 * cc, r1 * sc, (z - b) * s, bx * m, by * m, nz);
            vert((r1 - b) * cc, (r1 - b) * sc, z * s, bx * m, by * m, nz); vert((r0 - b) * ca, (r0 - b) * sa, z * s, ax * m, ay * m, nz);
            vert((r0 - b) * ca, (r0 - b) * sa, z * s, 0.0f, 0.0f, (f32) s); vert((r1 - b) * cc, (r1 - b) * sc, z * s, 0.0f, 0.0f, (f32) s);
            vert(ri * cc, ri * sc, z * s, 0.0f, 0.0f, (f32) s); vert(ri * ca, ri * sa, z * s, 0.0f, 0.0f, (f32) s);
        }
        mesh.quads += 5;
        if (ri > 0.0f) {
            vert(ri * ca, ri * sa, -z, -ca, -sa, 0.0f); vert(ri * cc, ri * sc, -z, -cc, -sc, 0.0f);
            vert(ri * cc, ri * sc, z, -cc, -sc, 0.0f); vert(ri * ca, ri * sa, z, -ca, -sa, 0.0f);
            mesh.quads++;
        }
    }
}

static const VmMesh nothing = { 0, 0, 0 };

VmMesh vm_solid(int id, const f32 (*p)[2], int n, f32 d, f32 b)
{
    Kept* k = keep(id, d, b, (f32) n, n * 12 + (n - 2) * 6);
    if (k == NULL) {
        return nothing;
    }
    if (k->m.at < 0) {
        mesh.at = K.used;
        mesh.quads = mesh.tris = 0;
        make_solid(p, n, d, b);
        k->m = mesh;
    }
    return k->m;
}

VmMesh vm_round(int id, const f32* r, int n, f32 ri, f32 d, f32 b)
{
    Kept* k = keep(id, ri, d, b, n * 24);
    if (k == NULL) {
        return nothing;
    }
    if (k->m.at < 0) {
        mesh.at = K.used;
        mesh.quads = mesh.tris = 0;
        make_round(r, n, ri, d, b);
        k->m = mesh;
    }
    return k->m;
}

static VmMesh box(int id, f32 w, f32 h, f32 d, f32 b)
{
    const f32 p[4][2] = { { -w * 0.5f, -h * 0.5f }, { w * 0.5f, -h * 0.5f }, { w * 0.5f, h * 0.5f }, { -w * 0.5f, h * 0.5f } };
    Kept* k = keep(id, w, h, d, 60);
    if (k == NULL) {
        return nothing;
    }
    if (k->m.at < 0) {
        mesh.at = K.used;
        mesh.quads = mesh.tris = 0;
        make_solid(p, 4, d, b);
        k->m = mesh;
    }
    return k->m;
}

static f32 least(f32 a, f32 b) { return a < b ? a : b; }

VmMesh vm_bar(f32 w, f32 h, f32 d) { return box(-1, w, h, d, least(least(w, h), d) * 0.16f); }

VmMesh vm_cut(f32 w, f32 h, f32 d)
{
    w = (f32) (int) (w * 10.0f + 0.5f) * 0.1f;
    h = (f32) (int) (h * 10.0f + 0.5f) * 0.1f;
    return box(-2, w, h, d, least(least(0.14f, w * 0.25f), least(h * 0.25f, d * 0.25f)));
}

VmMesh vm_disc(f32 r, f32 ri, f32 d)
{
    f32 rim[40];
    int i;
    for (i = 0; i < 40; i++) {
        rim[i] = r;
    }
    return vm_round(-100 - (int) (r * 100.0f + 0.5f), rim, 40, ri, d, least(d, r - ri) * 0.2f);
}

void vm_new(VmObj* o)
{
    o->n = 0;
    memset(o->r, 0, sizeof o->r);
    memset(o->turn, 0, sizeof o->turn);
    o->y = o->yaw = 0.0f;
    o->s = o->lit = 1.0f;
}

VmPart* vm_add(VmObj* o, VmMesh m, int col, f32 x, f32 y, f32 z)
{
    VmPart* p = &o->p[o->n < VM_PARTS ? o->n++ : VM_PARTS - 1];
    memset(p, 0, sizeof *p);
    p->mesh = m;
    p->col = col;
    p->t[0] = x; p->t[1] = y; p->t[2] = z;
    p->s[0] = p->s[1] = p->s[2] = p->lit = 1.0f;
    return p;
}

VmPart* vm_face(VmObj* o, f32 w, f32 h, int pic, f32 x, f32 y, f32 z)
{
    VmPart* p = vm_add(o, nothing, GOLD, x, y, z);
    p->kind = 1;
    p->pic = (u8) pic;
    p->s[0] = w;
    p->s[1] = h;
    return p;
}

static void srt(Mtx m, const f32* s, const f32* r, f32 x, f32 y, f32 z)
{
    const f32 cx = cosf(r[0]), sx = sinf(r[0]), cy = cosf(r[1]), sy = sinf(r[1]), cz = cosf(r[2]), sz = sinf(r[2]);
    m[0][0] = s[0] * cy * cz; m[1][0] = s[0] * cy * sz; m[2][0] = -s[0] * sy;
    m[0][1] = s[1] * (sx * sy * cz - cx * sz); m[1][1] = s[1] * (sx * sy * sz + cx * cz); m[2][1] = s[1] * sx * cy;
    m[0][2] = s[2] * (cx * sy * cz + sx * sz); m[1][2] = s[2] * (cx * sy * sz - sx * cz); m[2][2] = s[2] * cx * cy;
    m[0][3] = x; m[1][3] = y; m[2][3] = z;
}

static u8 times(int c, f32 k)
{
    const f32 v = c * k + 0.5f;
    return (u8) (v > 255.0f ? 255.0f : v);
}

/* The depth behind an object cleared, so nothing drawn before cuts into it. */
static void clear_depth(f32 x, f32 y, f32 half)
{
    const f32 z = -3900.0f, k = (EYE - z) / (EYE - DEEP);
    mk_flat(MK_SHAPES, 0.0f);
    GXSetColorUpdate(GX_DISABLE);
    GXSetZMode(GX_TRUE, GX_ALWAYS, GX_TRUE);
    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    GXPosition3f32((x - half) * k, (y + half) * k, z); GXColor4u8(0, 0, 0, 255);
    GXPosition3f32((x + half) * k, (y + half) * k, z); GXColor4u8(0, 0, 0, 255);
    GXPosition3f32((x + half) * k, (y - half) * k, z); GXColor4u8(0, 0, 0, 255);
    GXPosition3f32((x - half) * k, (y - half) * k, z); GXColor4u8(0, 0, 0, 255);
    GXEnd();
    GXSetColorUpdate(GX_ENABLE);
    mk_models();
}

static void lit_as(HSD_MObj* m, const HSD_Material* own, int col, f32 on)
{
    HSD_Material* t = m->mat;
    t->diffuse.r = times(col < 0 ? own->diffuse.r : col >> 16 & 255, on);
    t->diffuse.g = times(col < 0 ? own->diffuse.g : col >> 8 & 255, on);
    t->diffuse.b = times(col < 0 ? own->diffuse.b : col & 255, on);
    t->ambient.r = times(own->ambient.r, on);
    t->ambient.g = times(own->ambient.g, on);
    t->ambient.b = times(own->ambient.b, on);
    t->specular.r = times(own->specular.r, on);
    t->specular.g = times(own->specular.g, on);
    t->specular.b = times(own->specular.b, on);
}

static void emit(const f32 (*v)[6], int n, int prim)
{
    int i;
    if (n == 0) {
        return;
    }
    GXBegin(prim, GX_VTXFMT0, (u16) n);
    for (i = 0; i < n; i++, v++) {
        GXPosition3f32((*v)[0], (*v)[1], (*v)[2]);
        GXNormal3f32((*v)[3], (*v)[4], (*v)[5]);
    }
    GXEnd();
}

static void matrices(Mtx m)
{
    Mtx n;
    HSD_ClearVtxDesc();
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_NRM, GX_NRM_XYZ, GX_F32, 0);
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetVtxDesc(GX_VA_NRM, GX_DIRECT);
    GXSetCullMode(GX_CULL_NONE);
    HSD_MtxInverseTranspose(m, n);
    GXSetCurrentMtx(GX_PNMTX0);
    GXLoadPosMtxImm(m, GX_PNMTX0);
    GXLoadNrmMtxImm(n, GX_PNMTX0);
}

static void draw_face(const VmPart* p, Mtx m, f32 on, const HSD_Material* own)
{
    HSD_TObj* t = K.face;
    HSD_ImageDesc* pic = t->imagedesc;
    const GXTexWrapMode ws = t->wrap_s, wt = t->wrap_t;
    const u8 rs = t->repeat_s, rt = t->repeat_t;
    const GXTexFilter mag = t->magFilt;
    const Vec3 scale = t->scale, move = t->translate;
    lit_as(K.cube, own, GOLD, on);
    t->imagedesc = &K.face_pic[p->pic];
    t->wrap_s = t->wrap_t = GX_CLAMP;
    t->repeat_s = t->repeat_t = 1;
    t->scale.x = t->scale.y = 1.0f;
    t->translate.x = t->translate.y = 0.0f;
    t->magFilt = p->pic < PIC_NAME ? GX_NEAR : GX_LINEAR;
    HSD_MObjSetup(K.cube, 0);
    matrices(m);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_TEX_ST, GX_F32, 0);
    GXSetVtxDesc(GX_VA_TEX0, GX_DIRECT);
    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    GXPosition3f32(-0.5f, -0.5f, 0.0f); GXNormal3f32(0.0f, 0.0f, 1.0f); GXTexCoord2f32(0.0f, 1.0f);
    GXPosition3f32(0.5f, -0.5f, 0.0f); GXNormal3f32(0.0f, 0.0f, 1.0f); GXTexCoord2f32(1.0f, 1.0f);
    GXPosition3f32(0.5f, 0.5f, 0.0f); GXNormal3f32(0.0f, 0.0f, 1.0f); GXTexCoord2f32(1.0f, 0.0f);
    GXPosition3f32(-0.5f, 0.5f, 0.0f); GXNormal3f32(0.0f, 0.0f, 1.0f); GXTexCoord2f32(0.0f, 0.0f);
    GXEnd();
    t->imagedesc = pic;
    t->wrap_s = ws; t->wrap_t = wt;
    t->repeat_s = rs; t->repeat_t = rt;
    t->magFilt = mag;
    t->scale = scale;
    t->translate = move;
}

void vm_put(VmObj* o, f32 x, f32 y, f32 s, f32 on, int row)
{
    const HSD_Material gold = *K.gold->mat, cube = *K.cube->mat;
    const f32 one[3] = { 1.0f, 1.0f, 1.0f }, k = 1.17f * s * o->s, size[3] = { k, k, k };
    f32 ax = 0.0f, ay = 0.0f, reach = 60.0f;
    Mtx view, a, b, m;
    int i;
    if (k <= 0.0001f) {
        return;
    }
    if (row >= 0) {   /* leaned along the line of sight, so it is seen from straight ahead wherever it stands */
        const VmRow* r = &vm_row[row];
        ax = (-x - s * r->tx) / (EYE - DEEP);
        ay = (-y - s * r->ty) / (EYE - DEEP);
        reach = (r->tw + r->th) * s;
    }
    clear_depth(x, y, reach);
    HSD_CObjGetViewingMtx(HSD_CObjGetCurrent(), view);
    srt(a, size, o->r, x, y + o->y * s, DEEP);
    for (i = 0; i < 4; i++) {
        a[0][i] += ax * (a[2][i] - (i == 3 ? DEEP : 0.0f));
        a[1][i] += ay * (a[2][i] - (i == 3 ? DEEP : 0.0f));
    }
    MTXConcat(view, a, b);
    srt(a, one, o->turn, 0.0f, 0.0f, 0.0f);
    MTXConcat(b, a, view);
    on *= o->lit;
    HSD_JObjSetCurrent(K.joint);
    for (i = 0; i < o->n; i++) {
        const VmPart* p = &o->p[i];
        srt(a, p->s, p->r, p->t[0], p->t[1], p->t[2]);
        MTXConcat(view, a, m);
        HSD_LObjSetupSpecularInit(m);
        if (p->kind == 1) {
            draw_face(p, m, on * p->lit, &cube);
        } else if (p->kind == 2) {
            HSD_DObj* d = HSD_JObjGetDObj(K.joint);
            lit_as(K.cube, &cube, GOLD, on * p->lit);
            lit_as(K.gold, &gold, GOLD, on * p->lit);
            HSD_PObjClearMtxMark(NULL, 0);
            for (; d != NULL; d = d->next) {
                HSD_DObjSetCurrent(d);
                HSD_DOBJ_METHOD(d)->disp(d, view, m, 0);
            }
            HSD_DObjSetCurrent(NULL);
        } else {
            lit_as(K.gold, &gold, p->col, on * p->lit);
            HSD_MObjSetup(K.gold, 0);
            matrices(m);
            emit(&K.v[p->mesh.at], p->mesh.quads * 4, GX_QUADS);
            emit(&K.v[p->mesh.at + p->mesh.quads * 4], p->mesh.tris * 3, GX_TRIANGLES);
        }
    }
    HSD_JObjSetCurrent(NULL);
    HSD_ClearVtxDesc();
    HSD_PObjClearMtxMark(NULL, 0);
    HSD_StateInvalidate(-1);
    *K.gold->mat = gold;
    *K.cube->mat = cube;
}

/* ---- the camera, and clipping ---- */

void vm_view(void)
{
    f32 p[7];
    GXGetProjectionv(p);
    K.ex = 1.0f / p[1];
    K.ey = 1.0f / p[3];
    K.clips = 0;
}

f32 vm_edge_x(f32 z) { return K.ex * (EYE - z); }
f32 vm_edge_y(f32 z) { return K.ey * (EYE - z); }

static void scissor(void)
{
    f32 r[4] = { 0.0f, 0.0f, 640.0f, 480.0f };
    int i;
    for (i = 0; i < K.clips; i++) {
        const f32* c = K.clip[i];
        r[0] = c[0] > r[0] ? c[0] : r[0];
        r[1] = c[1] > r[1] ? c[1] : r[1];
        r[2] = c[2] < r[2] ? c[2] : r[2];
        r[3] = c[3] < r[3] ? c[3] : r[3];
    }
    if (r[2] < r[0] || r[3] < r[1]) {
        r[0] = r[1] = r[2] = r[3] = 0.0f;
    }
    GXSetScissor((u32) (r[0] + 0.5f), (u32) (r[1] + 0.5f), (u32) (r[2] + 0.5f) - (u32) (r[0] + 0.5f),
                 (u32) (r[3] + 0.5f) - (u32) (r[1] + 0.5f));
}

void vm_clip(f32 x0, f32 y0, f32 x1, f32 y1, f32 z)
{
    f32* c = K.clip[K.clips < 3 ? K.clips++ : 3];
    c[0] = 320.0f + 320.0f * x0 / vm_edge_x(z);
    c[2] = 320.0f + 320.0f * x1 / vm_edge_x(z);
    c[1] = 240.0f - 240.0f * y1 / vm_edge_y(z);
    c[3] = 240.0f - 240.0f * y0 / vm_edge_y(z);
    scissor();
}

void vm_unclip(void)
{
    K.clips -= K.clips > 0;
    scissor();
}

/* ---- flat pieces ---- */

static void corner(f32 x, f32 y, f32 z, int rgb, u8 a)
{
    GXPosition3f32(x, y, z);
    GXColor4u8((u8) (rgb >> 16), (u8) (rgb >> 8), (u8) rgb, a);
}

void vm_box(f32 x0, f32 y0, f32 x1, f32 y1, f32 z, int rgb, f32 a)
{
    const u8 q = times(255, a);
    mk_flat(MK_SHAPES, 0.0f);
    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    corner(x0, y1, z, rgb, q);
    corner(x1, y1, z, rgb, q);
    corner(x1, y0, z, rgb, q);
    corner(x0, y0, z, rgb, q);
    GXEnd();
}

static void tint(int rgb, f32 on, f32 a) { mk_color4(times(rgb >> 16 & 255, on), times(rgb >> 8 & 255, on), times(rgb & 255, on), times(255, a)); }

void vm_side(const char* word, f32 x, f32 y, f32 w, f32 h, int rgb)
{
    if (w <= 0.0f) {
        return;
    }
    mk_flat(MK_LETTERS, 0.0f);
    mk_image(mk_side(word, 136));
    tint(rgb, 1.0f, 1.0f);
    mk_quad(x - w, y + h, x + w, y - h, VM_FRONT, 0.0f, 0.0f, 1.0f, 1.0f);
}

void vm_arrow(f32 x, f32 y, f32 z, int way, f32 k)   /* the picture's point is at its left */
{
    static const s8 to[4][2] = { { -1, 0 }, { 1, 0 }, { 0, 1 }, { 0, -1 } };
    const f32 tx = to[way][0] * 0.2285f * k, ty = to[way][1] * 0.2285f * k, sx = to[way][1] * 0.47f * k, sy = -to[way][0] * 0.47f * k;
    mk_flat(MK_PICTURES, 0.0f);
    mk_image(K.arrow);
    mk_color(255, 194, 71);
    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    GXPosition3f32(x + tx - sx, y + ty - sy, z); GXTexCoord2f32(0.0f, 0.0f);
    GXPosition3f32(x + tx + sx, y + ty + sy, z); GXTexCoord2f32(0.0f, 1.0f);
    GXPosition3f32(x - tx + sx, y - ty + sy, z); GXTexCoord2f32(1.0f, 1.0f);
    GXPosition3f32(x - tx - sx, y - ty - sy, z); GXTexCoord2f32(1.0f, 0.0f);
    GXEnd();
}

void vm_glow(f32 x0, f32 y0, f32 x1, f32 y1, f32 soft_, int rgb)   /* a lit plate and its light around it */
{
    const f32 xs[4] = { x0 - soft_, x0 + soft_, x1 - soft_, x1 + soft_ }, ys[4] = { y1 + soft_, y1 - soft_, y0 + soft_, y0 - soft_ };
    static const f32 u[4] = { 0.0f, 0.98f, 0.98f, 0.0f };
    int i, k;
    mk_flat(MK_LETTERS, 0.0f);
    mk_texture(K.glow, 32, 32, GX_TF_I4);
    tint(rgb, 1.0f, 1.0f);
    for (i = 0; i < 3; i++) {
        for (k = 0; k < 3; k++) {
            mk_quad(xs[i], ys[k], xs[i + 1], ys[k + 1], VM_FRONT, u[i], u[k], u[i + 1], u[k + 1]);
        }
    }
}

void vm_text(const char* s, f32 x, f32 y, f32 w, f32 size, int rgb, f32 z, int centred)
{
    if (s == NULL || s[0] == 0) {
        return;
    }
    mk_flat(MK_LETTERS, 0.0f);
    tint(rgb, 1.0f, 1.0f);
    mk_text(s, centred ? x + w * 0.5f : x, y - 16.0f * 0.0521f * size, z, w, size, centred);
}

/* ---- a sheet ---- */

void vm_sheet(f32 x, f32 y, f32 hw, f32 hh, f32 w, f32 h, f32 z, f32 on)
{
    K.c.x0 = x - hw;
    K.c.y1 = y + hh;
    K.c.kx = 2.0f * hw / w;
    K.c.ky = 2.0f * hh / h;
    K.c.z = z;
    K.c.on = on;
    vm_clip(x - hw, y - hh, x + hw, y + hh, z);
}

void vm_sheet_end(void) { vm_unclip(); }

#define SX(v) (K.c.x0 + (v) * K.c.kx)
#define SY(v) (K.c.y1 - (v) * K.c.ky)

void vm_sheet_move(f32 dx, f32 dy)
{
    K.c.x0 += dx * K.c.kx;
    K.c.y1 -= dy * K.c.ky;
}

void vm_sheet_clip(f32 x, f32 y, f32 w, f32 h) { vm_clip(SX(x), SY(y + h), SX(x + w), SY(y), K.c.z); }

static int dim(int rgb)
{
    return times(rgb >> 16 & 255, K.c.on) << 16 | times(rgb >> 8 & 255, K.c.on) << 8 | times(rgb & 255, K.c.on);
}

void vm_rect(f32 x, f32 y, f32 w, f32 h, int rgb, f32 a)
{
    if (w > 0.0f && h > 0.0f && a > 0.002f) {
        vm_box(SX(x), SY(y + h), SX(x + w), SY(y), K.c.z, dim(rgb), a);
    }
}

void vm_poly(const f32 (*p)[2], int n, int rgb, f32 a)
{
    const int c = dim(rgb);
    const u8 q = times(255, a);
    int i;
    mk_flat(MK_SHAPES, 0.0f);
    GXBegin(GX_TRIANGLEFAN, GX_VTXFMT0, (u16) n);
    for (i = 0; i < n; i++) {
        corner(SX(p[i][0]), SY(p[i][1]), K.c.z, c, q);
    }
    GXEnd();
}

void vm_line(f32 x0, f32 y0, f32 x1, f32 y1, f32 wide, int rgb, f32 a)
{
    f32 nx, ny, p[4][2];
    unit2(y0 - y1, x1 - x0, &nx, &ny);
    nx *= wide * 0.5f;
    ny *= wide * 0.5f;
    p[0][0] = x0 + nx; p[0][1] = y0 + ny; p[1][0] = x1 + nx; p[1][1] = y1 + ny;
    p[2][0] = x1 - nx; p[2][1] = y1 - ny; p[3][0] = x0 - nx; p[3][1] = y0 - ny;
    vm_poly(p, 4, rgb, a);
}

enum { ARC = 7, AROUND = 4 * ARC };
static void outline(f32 (*p)[2], f32 x, f32 y, f32 w, f32 h, f32 r)
{
    int i, k;
    for (i = 0; i < 4; i++) {
        const f32 cx = i == 0 || i == 3 ? x + w - r : x + r, cy = i < 2 ? y + r : y + h - r;
        for (k = 0; k < ARC; k++) {
            const f32 a = (i + k / (f32) (ARC - 1)) * VM_PI * 0.5f;
            p[i * ARC + k][0] = cx + r * cosf(a);
            p[i * ARC + k][1] = cy - r * sinf(a);
        }
    }
}

void vm_rounded(f32 x, f32 y, f32 w, f32 h, f32 r, int rgb, f32 a)
{
    f32 p[AROUND][2];
    outline(p, x, y, w, h, r);
    vm_poly(p, AROUND, rgb, a);
}

static void band(const f32 (*p)[2], const f32 (*q)[2], int n, int rgb, f32 a)
{
    const int c = dim(rgb);
    const u8 k = times(255, a);
    int i;
    mk_flat(MK_SHAPES, 0.0f);
    GXBegin(GX_TRIANGLESTRIP, GX_VTXFMT0, (u16) (2 * n + 2));
    for (i = 0; i <= n; i++) {
        corner(SX(p[i % n][0]), SY(p[i % n][1]), K.c.z, c, k);
        corner(SX(q[i % n][0]), SY(q[i % n][1]), K.c.z, c, k);
    }
    GXEnd();
}

void vm_rounded_line(f32 x, f32 y, f32 w, f32 h, f32 r, f32 wide, int rgb, f32 a)
{
    f32 p[AROUND][2], q[AROUND][2];
    const f32 t = wide * 0.5f;
    outline(p, x - t, y - t, w + wide, h + wide, r + t);
    outline(q, x + t, y + t, w - wide, h - wide, r > t ? r - t : 0.0f);
    band(p, q, AROUND, rgb, a);
}

void vm_ring(f32 x, f32 y, f32 rx, f32 ry, f32 wide, int rgb, f32 a)
{
    f32 p[48][2], q[48][2];
    int i;
    for (i = 0; i < 48; i++) {
        const f32 c = cosf(i / 24.0f * VM_PI), s = sinf(i / 24.0f * VM_PI);
        p[i][0] = x + (rx + wide * 0.5f) * c; p[i][1] = y + (ry + wide * 0.5f) * s;
        q[i][0] = x + (rx - wide * 0.5f) * c; q[i][1] = y + (ry - wide * 0.5f) * s;
    }
    band(p, q, 48, rgb, a);
}

void vm_word(const char* s, f32 x, f32 y, f32 w, f32 h, int rgb)   /* block letters filling x, y, w, h */
{
    mk_flat(MK_LETTERS, 0.0f);
    tint(rgb, K.c.on, 1.0f);
    mk_block_wide(s, SX(x), SX(x + w), SY(y + h * 0.5f), K.c.z, h * 0.8f * K.c.ky);
}

/* ---- the sample picture. The page stretches its middle: these are its model's own columns ---- */
static const f32 art_x[4] = { 0.0f, 23.5f, 594.8f, 670.0f }, art_u[4] = { 0.0f, 0.03516f, 0.88672f, 1.0f };

static f32 art_at(f32 x)
{
    int i = 0;
    while (i < 2 && x > art_x[i + 1]) {
        i++;
    }
    return vm_mix(art_u[i], art_u[i + 1], (x - art_x[i]) / (art_x[i + 1] - art_x[i]));
}

static int lut_color(int i)   /* the picture's palette, as 0xRRGGBB */
{
    const u8* p = (const u8*) K.lut->lut + 2 * i;
    const int v = p[0] << 8 | p[1];
    if (K.lut->fmt == GX_TL_RGB565) {
        return (v >> 11) * 255 / 31 << 16 | (v >> 5 & 63) * 255 / 63 << 8 | (v & 31) * 255 / 31;
    }
    return v & 0x8000 ? (v >> 10 & 31) * 255 / 31 << 16 | (v >> 5 & 31) * 255 / 31 << 8 | (v & 31) * 255 / 31
                      : (v >> 8 & 15) * 17 << 16 | (v >> 4 & 15) * 17 << 8 | (v & 15) * 17;
}

static void put565(u8* to, int r, int g, int b)
{
    const int v = r >> 3 << 11 | g >> 2 << 5 | b >> 3;
    to[0] = (u8) (v >> 8);
    to[1] = (u8) v;
}

static void art_texture(int look)
{
    GXTlutObj lut;
    GXTexObj t;
    if (look == ART_GAMMA && V.r[MU_VIDEO_GAMMA].v != 24) {
        const int g = V.r[MU_VIDEO_GAMMA].v;
        if (K.gamma_now != g) {
            int i;
            K.gamma_now = g;
            for (i = 0; i < 256 && i < K.lut->n_entries; i++) {
                const int c = lut_color(i);
                const f32 p = g / 24.0f;
                put565(&gamma_lut[2 * i], (int) (255.0f * powf((c >> 16) / 255.0f, p)), (int) (255.0f * powf((c >> 8 & 255) / 255.0f, p)),
                       (int) (255.0f * powf((c & 255) / 255.0f, p)));
            }
        }
        GXInitTlutObj(&lut, gamma_lut, GX_TL_RGB565, K.lut->n_entries);
    } else {
        GXInitTlutObj(&lut, K.lut->lut, K.lut->fmt, K.lut->n_entries);
    }
    GXLoadTlut(&lut, GX_TLUT0);
    GXInitTexObjCI(&t, DP(K.art->image_ptr), K.art->width, K.art->height, K.art->format, GX_CLAMP, GX_CLAMP, GX_FALSE, GX_TLUT0);
    GXLoadTexObj(&t, GX_TEXMAP0);
}

void vm_art(f32 x, f32 y, f32 w, f32 h, f32 s0, f32 s1, f32 a, int look)
{
    f32 cut[4];
    int n = 0, i;
    if (w <= 0.0f || h <= 0.0f) {
        return;
    }
    cut[n++] = s0;
    for (i = 1; i < 3; i++) {
        if (art_x[i] > s0 && art_x[i] < s1) {
            cut[n++] = art_x[i];
        }
    }
    cut[n++] = s1;
    mk_flat(MK_PICTURES, 0.0f);
    art_texture(look);
    tint(0xFFFFFF, K.c.on, a);
    for (i = 0; i < n - 1; i++) {
        mk_quad(SX(x + w * (cut[i] - s0) / (s1 - s0)), SY(y), SX(x + w * (cut[i + 1] - s0) / (s1 - s0)), SY(y + h), K.c.z,
                art_at(cut[i]), 0.0f, art_at(cut[i + 1]), 1.0f);
    }
}

static int art_pixel(f32 u, f32 v)
{
    const u8* px = DP(K.art->image_ptr);
    const int x = (int) vm_clamp(u * K.art->width, 0.0f, K.art->width - 1.0f), y = (int) vm_clamp(v * K.art->height, 0.0f, K.art->height - 1.0f);
    return lut_color(px[((y / 4) * ((K.art->width + 7) / 8) + x / 8) * 32 + (y % 4) * 8 + x % 8]);
}

void vm_art_blocks(f32 x, f32 y, f32 w, f32 h, int across)
{
    const int down = (int) (across * 286.0f / 578.0f + 0.5f);
    GXTexObj t;
    if (K.blocks_now != across) {
        int i, k, m;
        K.blocks_now = across;
        for (k = 0; k < down; k++) {
            for (i = 0; i < across; i++) {
                int r = 0, g = 0, b = 0;
                for (m = 0; m < 9; m++) {
                    const int c = art_pixel(art_at((i + (m % 3 + 0.5f) / 3.0f) * 578.0f / across), (k + (m / 3 + 0.5f) / 3.0f) / down);
                    r += c >> 16; g += c >> 8 & 255; b += c & 255;
                }
                put565(&K.blocks[((k / 4) * (BLOCKS_W / 4) + i / 4) * 32 + (k % 4) * 8 + (i % 4) * 2], r / 9, g / 9, b / 9);
            }
        }
    }
    mk_flat(MK_PICTURES, 0.0f);
    GXInitTexObj(&t, K.blocks, BLOCKS_W, BLOCKS_H, GX_TF_RGB565, GX_CLAMP, GX_CLAMP, GX_FALSE);
    GXInitTexObjLOD(&t, GX_NEAR, GX_NEAR, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GXLoadTexObj(&t, GX_TEXMAP0);
    tint(0xFFFFFF, K.c.on, 1.0f);
    mk_quad(SX(x), SY(y), SX(x + w), SY(y + h), K.c.z, 0.0f, 0.0f, across / (f32) BLOCKS_W, down / (f32) BLOCKS_H);
}

static void put4(u8* px, int w, int x, int y, int v)
{
    u8* b = &px[((y / 8) * (w / 8) + x / 8) * 32 + (y % 8) * 4 + (x % 8) / 2];
    *b = x % 2 == 0 ? (u8) ((*b & 0x0F) | v << 4) : (u8) ((*b & 0xF0) | v);
}

static void near4(const void* px, int w, int h)
{
    GXTexObj t;
    GXInitTexObj(&t, (void*) px, (u16) w, (u16) h, GX_TF_I4, GX_CLAMP, GX_CLAMP, GX_FALSE);
    GXInitTexObjLOD(&t, GX_NEAR, GX_NEAR, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GXLoadTexObj(&t, GX_TEXMAP0);
}

void vm_edges(f32 x, f32 y, f32 r, int samples)
{
    enum { N = 14 };
    int i, k, u, w;
    if (K.edge_now != samples) {
        K.edge_now = samples;
        memset(K.edge, 0, sizeof K.edge);
        for (i = 0; i < N; i++) {
            for (k = 0; k < N; k++) {
                int hit = 0;
                for (u = 0; u < samples; u++) {
                    for (w = 0; w < samples; w++) {
                        hit += k + (w + 0.5f) / samples > N - 1.2f - 0.72f * (i + (u + 0.5f) / samples);
                    }
                }
                put4(K.edge, EDGE_N, i, k, (int) (15.0f * (int) (hit / (f32) samples + 0.5f) / samples + 0.5f));
            }
        }
    }
    vm_ring(x, y, r * 0.5f, r * 0.5f, r, 0x282C50, 1.0f);   /* under the picture: its dark colour */
    mk_flat(MK_LETTERS, 0.0f);
    near4(K.edge, EDGE_N, EDGE_N);
    tint(0xFFD660, K.c.on, 1.0f);
    GXBegin(GX_TRIANGLEFAN, GX_VTXFMT0, 48);
    for (i = 0; i < 48; i++) {
        const f32 c = cosf(i / 24.0f * VM_PI) * r, s = sinf(i / 24.0f * VM_PI) * r;
        GXPosition3f32(SX(x + c), SY(y + s), K.c.z);
        GXTexCoord2f32((c / 280.0f + 0.5f) * N / EDGE_N, (s / 280.0f + 0.5f) * N / EDGE_N);
    }
    GXEnd();
    vm_ring(x, y, r, r, 10.0f, 0x697577, 1.0f);
    vm_ring(x, y, r, r, 3.0f, 0xBEC8CA, 1.0f);
}

void vm_floor(f32 x, f32 y, f32 w, f32 h, int filter)
{
    int i, k, m;
    if (K.floor_now != filter) {
        K.floor_now = filter;
        for (k = 0; k < FLOOR_H; k++) {
            const f32 z = 150.0f / (k + 3.5f), sharp = vm_clamp(1.25f * (1 << filter) / powf(z, 1.25f), 0.0f, 1.0f);
            for (i = 0; i < FLOOR_W; i++) {
                f32 s = 0.0f;
                for (m = 0; m < 4; m++) {
                    const f32 a = m & 1 ? 0.75f : 0.25f, b = m & 2 ? 0.75f : 0.25f;
                    s += (f32) (((int) floorf((i + a - FLOOR_W / 2) * z / 46.0f + 100.0f) + (int) floorf(150.0f / (k + b + 3.0f) * 1.5f)) & 1);
                }
                put4(K.floor, FLOOR_W, i, k, (int) (15.0f * vm_mix(0.5f, s * 0.25f, sharp) + 0.5f));
            }
        }
    }
    for (i = 0; i < 5; i++) {   /* its far end fades in, a row at a time; the rest whole */
        const f32 a = (i + 1) / 5.0f, v0 = i / (f32) FLOOR_H, v1 = i == 4 ? 1.0f : (i + 1) / (f32) FLOOR_H;
        vm_rect(x, y + h * v0, w, h * (v1 - v0), 0x3C301E, a);
        mk_flat(MK_LETTERS, 0.0f);
        mk_texture(K.floor, FLOOR_W, FLOOR_H, GX_TF_I4);
        tint(0xECC468, K.c.on, a);
        mk_quad(SX(x), SY(y + h * v0), SX(x + w), SY(y + h * v1), K.c.z, 0.0f, v0, 1.0f, v1);
    }
}

/* A chequered floor in the scene itself, its picture with all its smaller sizes: what the texture filter works on. */
void vm_real_floor(void)
{
    const f32 y = -11.0f, near_z = 24.0f, far_z = -900.0f, w = 900.0f, k = 1.0f / 12.0f;
    GXTexObj t;
    vm_box(-w, -400.0f, w, 0.0f, far_z - 1.0f, 0x101626, 1.0f);
    mk_flat(MK_PICTURES, 0.0f);
    GXInitTexObj(&t, K.tiles, 64, 64, GX_TF_I4, GX_REPEAT, GX_REPEAT, GX_TRUE);
    GXInitTexObjLOD(&t, GX_LIN_MIP_LIN, GX_LINEAR, 0.0f, 3.0f, 0.0f, GX_FALSE, GX_TRUE, GX_ANISO_4);
    GXLoadTexObj(&t, GX_TEXMAP0);
    mk_color(236, 196, 104);
    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    GXPosition3f32(-w, y, far_z); GXTexCoord2f32(-w * k, far_z * k);
    GXPosition3f32(w, y, far_z); GXTexCoord2f32(w * k, far_z * k);
    GXPosition3f32(w, y, near_z); GXTexCoord2f32(w * k, near_z * k);
    GXPosition3f32(-w, y, near_z); GXTexCoord2f32(-w * k, near_z * k);
    GXEnd();
}

/* ---- what is made once ---- */

static int texel4(const HSD_ImageDesc* d, int x, int y)
{
    const u8* px = DP(d->image_ptr);
    const u8 b = px[((y / 8) * (d->width / 8) + x / 8) * 32 + (y % 8) * 4 + (x % 8) / 2];
    return x % 2 == 0 ? b >> 4 : b & 15;
}

static void face_picture(int i, const void* px, int w)
{
    HSD_ImageDesc* d = &K.face_pic[i];
    memset(d, 0, sizeof *d);
    DISC_SET(d->image_ptr, px);
    d->width = d->height = (u16) w;
    d->format = GX_TF_I4;
}

static void name_face(int i, const char* a, const char* b)   /* a white side, two lines round it, a renderer's name */
{
    u8* px = K.name[i];
    int x, y;
    for (y = 0; y < 128; y++) {
        for (x = 0; x < 128; x++) {
            int e = x < y ? x : y;
            e = e < 127 - x ? e : 127 - x;
            e = e < 127 - y ? e : 127 - y;
            put4(px, 128, x, y, (e >= 8 && e < 14) || (e >= 17 && e < 20) ? 0 : 15);
        }
    }
    if (b != NULL) {
        mk_block_into(px, 128, a, 64, 49, 82, 32);
        mk_block_into(px, 128, b, 64, 82, 82, 38);
    } else {
        mk_block_into(px, 128, a, 64, 64, 82, 31);
    }
}

static void pictures(const HSD_ImageDesc* cube)
{
    int i, x, y, m, at = 0;
    for (i = 0; i < 4; i++) {
        for (y = 0; y < 32; y++) {
            for (x = 0; x < 32; x++) {
                put4(K.pat[i], 32, x, y, texel4(cube, i * 32 + x, y < 16 ? y : 31 - y));
            }
        }
        face_picture(PIC_PAT + i, K.pat[i], 32);
    }
    for (y = 0; y < 8; y++) {
        for (x = 0; x < 8; x++) {
            put4(K.check, 8, x, y, (x + y) & 1 ? 2 : 15);
        }
    }
    face_picture(PIC_CHECK, K.check, 8);
    name_face(0, "VULKAN", NULL);
    name_face(1, "D3D", "12");
    name_face(2, "D3D", "11");
    for (i = 0; i < 3; i++) {
        face_picture(PIC_NAME + i, K.name[i], 128);
    }
    for (y = 0; y < 32; y++) {   /* the lamp's light: half at the plate's edge, gone 16 pixels out, twice over */
        for (x = 0; x < 32; x++) {
            const f32 a = soft((x + 0.5f) / 32.0f) * soft((y + 0.5f) / 32.0f), b = 1.0f - (1.0f - a) * (1.0f - a);
            put4(K.glow, 32, x, y, (int) (b * 15.0f + 0.5f));
        }
    }
    for (m = 0; m < 4; m++) {   /* 64, 32, 16 and 8 */
        const int n = 64 >> m;
        for (y = 0; y < n; y++) {
            for (x = 0; x < n; x++) {
                put4(&K.tiles[at], n, x, y, (x * 2 / n + y * 2 / n) & 1 ? 15 : 4);
            }
        }
        at += n * n / 2;
    }
}

int vm_kit_open(void)
{
    HSD_TObj* t;
    HSD_DObj* d;
    K.joint = mk_joint(V.df, 7);
    d = K.joint != NULL ? HSD_JObjGetDObj(K.joint) : NULL;
    t = mk_tobj_of(V.df, 4, 0);
    K.arrow = mk_image_of(V.so, 13, 0);
    if (d == NULL || d->next == NULL || t == NULL || K.arrow == NULL || d->mobj->tobj == NULL) {
        return 0;
    }
    K.cube = d->mobj;
    K.gold = d->next->mobj;
    K.face = K.cube->tobj;
    K.art = t->imagedesc;
    K.lut = t->tlut;
    if (K.art == NULL || K.lut == NULL || K.art->format != GX_TF_C8 || K.art->width != ART_W || K.art->height != ART_H ||
        K.face->imagedesc->format != GX_TF_I4 || K.face->imagedesc->width < 128 || K.face->imagedesc->height < 16)
    {
        return 0;
    }
    K.used = K.n_kept = 0;
    K.blocks_now = K.floor_now = K.edge_now = K.gamma_now = -1;
    pictures(K.face->imagedesc);
    return 1;
}

void vm_kit_close(void)
{
    K.gold = K.cube = NULL;
    K.joint = NULL;
    K.face = NULL;
    K.art = K.arrow = NULL;
    K.lut = NULL;
}
