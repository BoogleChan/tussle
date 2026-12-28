/* Hazard Mode's stills: a fighter frozen in an attack, as one of the game's own Fighting Wire Frames.
 *
 * - Made from the player's disc when a card of it is dealt, a little in each frame while everyone places (hz_wire_step), and
 *   kept until its room is needed: there are over 500, and at most 45 are wanted at once. The fighter's costume in the attack's frame, its triangles in the wire frames' see-through skin, the lines running round each limb and along it
 *   one CELL apart, their emblem on the front of the head; inside, their own skeleton, joints and heart, each bone moved to
 *   where this fighter has it. What it holds is drawn too (mu_hazard_arms.inc). The way it is worked out is the mockup's (tools/melee_mockup/kit.js, KIT.wireframe).
 * - The files are only read into a corner of the work memory: no fighter is loaded and nothing of the match is touched. All
 *   that lasts from one frame to the next is there too, outside the rollback snapshots: only the picture depends on it.
 * - What is kept are plain display lists: positions and the lines' places, no picture but the wire frames' two.
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <dolphin/gx.h>
#include <dolphin/mtx.h>
#include <dolphin/os.h>
#include <melee/ft/fighter.h>
#include <melee/ft/ftparts.h>
#include <melee/ft/types.h>
#include <melee/it/types.h>
#include <melee/lb/lbanim.h>
#include <melee/lb/lbfile.h>
#include <mu_native.h>
#include <mu_work.h>
#include <sysdolphin/baselib/aobj.h>
#include <sysdolphin/baselib/archive.h>
#include <sysdolphin/baselib/dobj.h>
#include <sysdolphin/baselib/fobj.h>
#include <sysdolphin/baselib/jobj.h>
#include <sysdolphin/baselib/mobj.h>
#include <sysdolphin/baselib/pobj.h>
#include <sysdolphin/baselib/state.h>
#include <sysdolphin/baselib/tev.h>
#include <sysdolphin/baselib/tobj.h>
#include "mu_hazard.h"

extern float floorf(float);

#define CELL 1.25F
#define PI_2 6.2831853F
enum { FILE_ROOM = 0x120000, BOY_ROOM = 0x18000, KEEP_ROOM = 0x100000, BONES = 53, JOINTS = 128, TRIS = 7200, SPOTS = 12000, MATS = 10 };
enum { SKIN, SHELL, FACE, GROUPS };
enum { BONE_MESHES = 8, PARTS = 11 };
enum { ROOMS = 48, ROOM = 0x2C000 };   /* the stills that are kept, and how large one can be */

const HzMove hz_move[HZ_STILLS] = {
#define HZ_MOVE_ROWS
#include "mu_hazard_moves.h"
#undef HZ_MOVE_ROWS
};

const HzMoveHit hz_move_hit[] = {
#define HZ_MOVE_HITS
#include "mu_hazard_moves.h"
#undef HZ_MOVE_HITS
};

static const struct Whose {
    u8 kind;
    char code[3];        /* its files: Pl..Nr.dat, Pl...dat, Pl..AJ.dat */
    s8 neck, head;       /* joints the game's list of parts has no number for, 0: as listed */
    const char* name;
} whose[] = {
#define HZ_MOVE_FIGHTERS
#include "mu_hazard_moves.h"
#undef HZ_MOVE_FIGHTERS
};

typedef struct Joint {
    HSD_Joint* d;
    int up;
    f32 r[3], s[3], t[3];
    int own_bind, hidden;                             /* hidden: a weapon's only (mu_hazard_arms.inc) */
    Mtx at, rest, bind;
} Joint;

typedef struct Body {
    Joint j[JOINTS];
    int joints;
    s16 bone[BONES];
} Body;

typedef struct Tri {
    f32 v[3][3], uv[3][2];
    s16 home;
    u8 cull, core, group;
} Tri;

typedef struct List { u8* at; u32 size; } List;

typedef struct Kept {
    int still;                                        /* -1: none */
    u32 wanted;                                       /* the last frame it was */
    List list[GROUPS][3][2];                          /* by group, by which side is left out, and as it faces right or left */
    struct { List l; u8 cull; GXColor color; } bones[BONE_MESHES];
    int bone_meshes;
} Kept;

/* For making strips: a triangle's corners by number, and for each corner the side that starts there. */
enum { CORNERS = TRIS * 3, SAME = 32768 };

static struct {
    _Alignas(32) u8 keep[KEEP_ROOM];
    _Alignas(32) u8 file[FILE_ROOM];
    _Alignas(32) u8 boy_file[BOY_ROOM];
    _Alignas(32) u8 grid[128 * 128 / 2], board[256 * 256 / 2];
    Body boy, body;
    Mtx placed[JOINTS];
    u8 is_placed[JOINTS];
    Tri tri[TRIS];
    f32 spot[SPOTS][3];
    u8 which[SPOTS];
    u8 raw[CORNERS * 10];
    u16 corner[CORNERS], next[CORNERS], first[CORNERS], same[SAME], strip[CORNERS];
    u8 taken[TRIS];
    _Alignas(32) u8 room[ROOMS][ROOM];
    Kept kept[ROOMS], now;                            /* now: the one being made */
    u32 used, clock;
    f32 mid[3];
    HSD_Archive costume, own, move, effects;          /* its files */
    ftData* data;
    u32 file_used, move_size;
    int arm;                                          /* the first joint of what it holds: the rest of the body's */
    int tris, step;                                   /* step: what is next for it, 0 none is being made */
    int state;                                        /* 0 not looked, 1 can be made, -1 a file is missing */
    s16 known[JOINTS], home[JOINTS];                  /* -2: none */
    u8 is_part[JOINTS];                               /* some part's own joint, so nothing that hangs */
    u8 cannot[HZ_STILLS];
}* w_at;
#define W (*w_at)
MU_WORK(hazard_wire, w_at)

static _Alignas(32) u16 grid_lut[16], board_lut[16];
static GXTlutFmt grid_fmt, board_fmt;

/* ---- vectors ---- */

static f32 dot(const f32* a, const f32* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static f32 len(const f32* a) { return sqrtf(dot(a, a)); }
static void sub(const f32* a, const f32* b, f32* o) { o[0] = a[0] - b[0]; o[1] = a[1] - b[1]; o[2] = a[2] - b[2]; }
static void cross(const f32* a, const f32* b, f32* o)
{
    const f32 x = a[1] * b[2] - a[2] * b[1], y = a[2] * b[0] - a[0] * b[2], z = a[0] * b[1] - a[1] * b[0];
    o[0] = x;
    o[1] = y;
    o[2] = z;
}
static void unit(f32* a)
{
    const f32 n = len(a);
    if (n > 0.0F) {
        a[0] /= n;
        a[1] /= n;
        a[2] /= n;
    }
}
static void at_of(Mtx m, f32* o) { o[0] = m[0][3]; o[1] = m[1][3]; o[2] = m[2][3]; }
static void turned(Mtx m, const f32* v, f32* o)
{
    int r;
    for (r = 0; r < 3; r++) {
        o[r] = m[r][0] * v[0] + m[r][1] * v[1] + m[r][2] * v[2];
    }
}
static void moved(Mtx m, const f32* v, f32* o)
{
    f32 a[3];
    turned(m, v, a);
    o[0] = a[0] + m[0][3];
    o[1] = a[1] + m[1][3];
    o[2] = a[2] + m[2][3];
}

static void srt(Mtx m, const f32* s, const f32* r, const f32* t)
{
    const f32 cx = cosf(r[0]), cy = cosf(r[1]), cz = cosf(r[2]), sx = sinf(r[0]), sy = sinf(r[1]), sz = sinf(r[2]);
    m[0][0] = s[0] * cy * cz;
    m[1][0] = s[0] * cy * sz;
    m[2][0] = -s[0] * sy;
    m[0][1] = s[1] * (sx * sy * cz - cx * sz);
    m[1][1] = s[1] * (sx * sy * sz + cx * cz);
    m[2][1] = s[1] * sx * cy;
    m[0][2] = s[2] * (cx * sy * cz + sx * sz);
    m[1][2] = s[2] * (cx * sy * sz - sx * cz);
    m[2][2] = s[2] * cx * cy;
    m[0][3] = t[0];
    m[1][3] = t[1];
    m[2][3] = t[2];
}

static void sized_turned(Mtx m, f32 z)   /* a match's fighter facing right */
{
    const f32 s[3] = { z, z, z }, r[3] = { 0.0F, 1.5707963F, 0.0F }, t[3] = { 0 };
    srt(m, s, r, t);
}

/* ---- files ---- */

static u32 be16(const u8* p) { return (u32) p[0] << 8 | p[1]; }
static u32 be32(const u8* p) { return (u32) p[0] << 24 | (u32) p[1] << 16 | (u32) p[2] << 8 | p[3]; }
static f32 float_at(const u8* p)
{
    union { u32 u; f32 f; } v;
    v.u = be32(p);
    return v.f;
}

static void* first_of(HSD_Archive* a, u8* data, u32 size)
{
    if (HSD_ArchiveParse(a, data, size) == -1 || a->header.nb_public == 0) {
        return NULL;
    }
    return a->data + a->public_info[0].offset;
}

const char* hz_wire_whose(int still) { return whose[hz_move[still].of].name; }

static u32 read_whole(const char* name, u8* to, u32 room)
{
    const int entry = DVDConvertPathToEntrynum(lbFileGetFullName(name));
    const u32 size = entry == -1 ? 0 : (u32) lbFile_8001634C(entry);
    if (size == 0 || size > room || !lbFile_ReadRange(name, 0, to, size)) {
        OSReport("hazard: %s could not be read (%d)\n", name, (int) size);
        return 0;
    }
    return size;
}

/* ---- a body: its joints at rest and in the attack ---- */

static void joints_of(Body* b, HSD_Joint* d, int up)
{
    for (; d != NULL && b->joints < JOINTS; d = DP(d->next)) {
        const int n = b->joints++;
        Joint* j = &b->j[n];
        memset(j, 0, sizeof *j);
        j->d = d;
        j->up = up;
        j->r[0] = d->rotation.x;
        j->r[1] = d->rotation.y;
        j->r[2] = d->rotation.z;
        j->s[0] = d->scale.x;
        j->s[1] = d->scale.y;
        j->s[2] = d->scale.z;
        j->t[0] = d->position.x;
        j->t[1] = d->position.y;
        j->t[2] = d->position.z;
        if (!DISC_NULL(d->mtx)) {
            const u8* m = (const u8*) DP(d->mtx);
            int k;
            for (k = 0; k < 12; k++) {
                j->bind[k / 4][k % 4] = float_at(m + 4 * k);
            }
            j->own_bind = 1;
        }
        if (!(d->flags & JOBJ_INSTANCE)) {
            joints_of(b, DP(d->child), n);
        }
    }
}

static void place(Body* b, int rest, Mtx root)
{
    int i;
    for (i = 0; i < b->joints; i++) {
        Joint* j = &b->j[i];
        MtxPtr to = rest ? j->rest : j->at;
        Mtx own;
        srt(own, j->s, j->r, j->t);
        if (j->up >= 0) {
            PSMTXConcat(rest ? b->j[j->up].rest : b->j[j->up].at, own, to);
        } else if (root != NULL) {
            PSMTXConcat(root, own, to);
        } else {
            PSMTXCopy(own, to);
        }
    }
}

static void track_value(void* joint, u32 type, HSD_ObjData* v)
{
    Joint* j = joint;
    if (type >= 1 && type <= 3) {
        j->r[type - 1] = v->fv;
    } else if (type >= 5 && type <= 7) {
        j->t[type - 5] = v->fv;
    } else if (type >= 8 && type <= 10) {
        j->s[type - 8] = v->fv;
    }
}

static void attack(Body* b, const FigaTree* tree, f32 frame)
{
    const s8* nodes = DP(tree->nodes);
    FigaTrack* track = DP(tree->tracks);
    int i, k;
    for (i = 0; nodes[i] >= 0 && i < b->joints; i++) {
        for (k = 0; k < nodes[i]; k++, track++) {
            HSD_FObj f;
            memset(&f, 0, sizeof f);
            f.ad_head = DP(track->ad_head);
            f.length = track->length;
            f.startframe = (s16) track->startframe;
            f.obj_type = track->obj_type;
            f.frac_value = track->frac_value;
            f.frac_slope = track->frac_slope;
            HSD_FObjReqAnimAll(&f, frame);
            HSD_FObjInterpretAnimAll(&f, &b->j[i], (void*) track_value, 0.0F);
        }
    }
}

static void bones_of(Body* b, int kind)   /* which joint each part is, without those the game adds to the model */
{
    const u8* table = DP(DP(ftPartsTable[kind])->part_to_joint);
    int p, i, n;
    for (p = 0; p < BONES; p++) {
        b->bone[p] = -1;
        if (table[p] != 255 && ftParts_8007506C(kind, table[p]) == 0) {
            n = table[p];
            for (i = 0; i < table[p]; i++) {
                n -= ftParts_8007506C(kind, i) != 0;
            }
            if (n < b->joints) {
                b->bone[p] = (s16) n;
            }
        }
    }
}

static int joint_at(const Body* b, const HSD_Joint* d)
{
    int i;
    for (i = 0; i < b->joints && b->j[i].d != d; i++) {
    }
    return i < b->joints ? i : 0;
}

/* ---- a mesh's vertices and triangles ---- */

static u32 attr_size(const HSD_VtxDescList* a)   /* what one of its vertices takes in the list */
{
    static const u8 color[6] = { 2, 3, 4, 2, 3, 4 }, part[5] = { 1, 1, 2, 2, 4 };
    if (a->attr < GX_VA_POS || a->attr_type == GX_INDEX8) {
        return 1;
    }
    if (a->attr_type == GX_INDEX16) {
        return 2;
    }
    if (a->attr == GX_VA_CLR0 || a->attr == GX_VA_CLR1) {
        return color[a->comp_type % 6];
    }
    return (a->attr == GX_VA_POS ? (a->comp_cnt ? 3 : 2) : a->comp_cnt ? 2 : 1) * part[a->comp_type % 5];
}

static void spot_read(const HSD_VtxDescList* a, const u8* p, f32* o)
{
    const f32 by = 1.0F / (f32) (1 << a->frac);
    const int n = a->comp_cnt ? 3 : 2;
    int i;
    o[2] = 0.0F;
    for (i = 0; i < n; i++) {
        o[i] = a->comp_type == GX_U8    ? (f32) p[i] * by
               : a->comp_type == GX_S8  ? (f32) (s8) p[i] * by
               : a->comp_type == GX_U16 ? (f32) be16(p + 2 * i) * by
               : a->comp_type == GX_S16 ? (f32) (s16) be16(p + 2 * i) * by
                                        : float_at(p + 4 * i);
    }
}

/* Calls back for each triangle, with its corners' numbers in W.spot and W.which (the matrix each hangs on). */
static void mesh_read(HSD_PObjDesc* g, void (*tri)(void*, int, int, int), void* own)
{
    const HSD_VtxDescList *list = DP(g->verts), *a;
    const u8 *p = DP(g->display), *end = p + g->n_display * 32;
    while (p < end && *p != 0) {
        const int op = *p & 0xF8, n = (int) be16(p + 1);
        int i;
        p += 3;
        if (n > SPOTS) {
            return;
        }
        for (i = 0; i < n; i++) {
            W.which[i] = 0;
            for (a = list; a->attr != GX_VA_NULL; a++) {
                if (a->attr == GX_VA_PNMTXIDX) {
                    W.which[i] = *p / 3;
                } else if (a->attr == GX_VA_POS) {
                    if (a->attr_type == GX_DIRECT) {
                        spot_read(a, p, W.spot[i]);
                    } else {
                        const u32 k = a->attr_type == GX_INDEX8 ? *p : be16(p);
                        spot_read(a, (const u8*) DP(a->vertex) + k * a->stride, W.spot[i]);
                    }
                }
                p += attr_size(a);
            }
        }
        if (op == GX_QUADS) {
            for (i = 0; i + 3 < n; i += 4) {
                tri(own, i, i + 1, i + 2);
                tri(own, i, i + 2, i + 3);
            }
        } else if (op == GX_TRIANGLES) {
            for (i = 0; i + 2 < n; i += 3) {
                tri(own, i, i + 1, i + 2);
            }
        } else if (op == GX_TRIANGLESTRIP) {
            for (i = 0; i + 2 < n; i++) {
                tri(own, i & 1 ? i + 1 : i, i & 1 ? i : i + 1, i + 2);
            }
        } else if (op == GX_TRIANGLEFAN) {
            for (i = 1; i + 1 < n; i++) {
                tri(own, 0, i, i + 1);
            }
        }
    }
}

typedef struct Hang {   /* what a mesh's corners hang on */
    Mtx m[MATS];
    HSD_EnvelopeDesc* list[MATS];   /* NULL: all on the joint it is of */
    int joint;
    u8 cull;
} Hang;

static u8 cull_of(const HSD_PObjDesc* g)
{
    return g->flags & 0x8000 ? 2 : g->flags & 0x4000 ? 1 : 0;
}

/* The matrices of a skinned mesh; how: the joints' own places, or where the wire frame's bones go. */
static void hang_make(Hang* h, const Body* b, int joint, HSD_PObjDesc* g, Mtx* moved_to)
{
    int n;
    memset(h, 0, sizeof *h);
    h->joint = joint;
    h->cull = cull_of(g);
    if ((g->flags & 0x3000) != 0x2000) {
        for (n = 0; n < MATS; n++) {
            PSMTXCopy(moved_to != NULL ? moved_to[joint] : (MtxPtr) b->j[joint].at, h->m[n]);
        }
        return;
    }
    {
        const DISC_PTR(HSD_EnvelopeDesc)* all = (const void*) DP(g->u.envelope_p);
        Mtx right;
        int has_right = 0;
        if (moved_to == NULL && !(b->j[joint].d->flags & JOBJ_SKELETON_ROOT)) {   /* _HSD_mkEnvelopeModelNodeMtx */
            int x = joint;
            while (x >= 0 && !(b->j[x].d->flags & (JOBJ_SKELETON | JOBJ_SKELETON_ROOT))) {
                x = b->j[x].up;
            }
            if (x == joint) {
                if (b->j[x].own_bind) {
                    PSMTXInverse((MtxPtr) b->j[x].bind, right);
                    has_right = 1;
                }
            } else if (x >= 0) {
                Mtx a;
                if (b->j[x].d->flags & JOBJ_SKELETON_ROOT) {
                    PSMTXCopy((MtxPtr) b->j[x].at, a);
                } else {
                    PSMTXConcat((MtxPtr) b->j[x].at, (MtxPtr) b->j[x].bind, a);
                }
                PSMTXInverse(a, a);
                PSMTXConcat(a, (MtxPtr) b->j[joint].at, right);
                has_right = 1;
            }
        }
        for (n = 0; n < MATS && !DISC_NULL(all[n]); n++) {
            HSD_EnvelopeDesc* e;
            int r, c;
            h->list[n] = DP(all[n]);
            for (e = h->list[n]; !DISC_NULL(e->joint); e++) {
                const int k = joint_at(b, DP(e->joint));
                const f32 part = e->weight;
                Mtx a;
                if (part < 0.99999F && b->j[k].own_bind) {
                    PSMTXConcat(moved_to != NULL ? moved_to[k] : (MtxPtr) b->j[k].at, (MtxPtr) b->j[k].bind, a);
                } else {
                    PSMTXCopy(moved_to != NULL ? moved_to[k] : (MtxPtr) b->j[k].at, a);
                }
                for (r = 0; r < 3; r++) {
                    for (c = 0; c < 4; c++) {
                        h->m[n][r][c] += a[r][c] * part;
                    }
                }
            }
            if (has_right) {
                PSMTXConcat(h->m[n], right, h->m[n]);
            }
        }
    }
}

/* ---- display lists ---- */

static u8* put16(u8* p, f32 v)
{
    const s32 n = (s32) (v < 0.0F ? v - 0.5F : v + 0.5F);
    const s16 s = (s16) (n > 32767 ? 32767 : n < -32768 ? -32768 : n);
    p[0] = (u8) ((u16) s >> 8);
    p[1] = (u8) s;
    return p + 2;
}

static u8 *list_from, *list_to;
static int list_count;

static int list_begin(u32 most)
{
    if (W.used + most + 64 > KEEP_ROOM) {
        OSReport("hazard: no room for a still (%d)\n", (int) (W.used + most));
        return 0;
    }
    list_from = W.keep + W.used;
    list_to = list_from + 3;
    list_count = 0;
    return 1;
}

/* The triangle that has the side from x to y and isn't taken: its corner x, -1 none. */
static int side_of(int x, int y)
{
    int c;
    for (c = W.first[x]; c != 0xFFFF; c = W.next[c]) {
        if (!W.taken[c / 3] && W.corner[c / 3 * 3 + (c + 1) % 3] == y) {
            return c;
        }
    }
    return -1;
}

/* A strip as long as it goes from triangle t, its corner r first. mark: they are taken; not marked, only counted. */
static int strip_from(int t, int r, int mark)
{
    int n = 3, c, k;
    for (k = 0; k < 3; k++) {
        W.strip[k] = W.corner[t * 3 + (r + k) % 3];
    }
    W.taken[t] = 1;
    while (n < CORNERS && (c = n & 1 ? side_of(W.strip[n - 1], W.strip[n - 2]) : side_of(W.strip[n - 2], W.strip[n - 1])) >= 0) {
        W.taken[c / 3] = 1;
        W.strip[n++] = W.corner[c / 3 * 3 + (c + 2) % 3];
    }
    if (!mark) {   /* given back, by the same walk */
        W.taken[t] = 0;
        for (k = 3; k < n; k++) {
            const int x = k & 1 ? W.strip[k - 1] : W.strip[k - 2], y = k & 1 ? W.strip[k - 2] : W.strip[k - 1];
            for (c = W.first[x]; c != 0xFFFF; c = W.next[c]) {
                if (W.corner[c / 3 * 3 + (c + 1) % 3] == y && W.corner[c / 3 * 3 + (c + 2) % 3] == W.strip[k]) {
                    W.taken[c / 3] = 0;
                }
            }
        }
    }
    return n;
}

static void corners_put(const u16* from, int n, int kind, int size)
{
    int i;
    if (list_to + 3 + n * size + 32 > W.keep + KEEP_ROOM) {
        return;
    }
    list_to[0] = (u8) (kind | GX_VTXFMT0);
    list_to[1] = (u8) (n >> 8);
    list_to[2] = (u8) n;
    list_to += 3;
    for (i = 0; i < n; i++) {
        memcpy(list_to, W.raw + from[i] * size, (size_t) size);
        list_to += size;
    }
}

/* The triangles as strips: a corner that several share is in the list once or twice, not five or six times. */
static List list_end(void)
{
    List l = { NULL, 0 };
    const int size = list_count > 0 ? (int) ((list_to - list_from - 3) / list_count) : 0, tris = list_count / 3;
    int i, k, single = 0, corners = 0;
    if (tris == 0 || tris > TRIS) {
        return l;
    }
    memcpy(W.raw, list_from + 3, (size_t) (list_count * size));
    memset(W.same, 0xFF, sizeof W.same);
    memset(W.first, 0xFF, sizeof W.first);
    memset(W.taken, 0, sizeof W.taken);
    for (i = 0; i < tris * 3; i++) {   /* the same corners get one number */
        const u8* v = W.raw + i * size;
        u32 h = 2166136261u;
        for (k = 0; k < size; k++) {
            h = (h ^ v[k]) * 16777619u;
        }
        for (h = (h ^ h >> 15) % SAME; W.same[h] != 0xFFFF && memcmp(W.raw + W.same[h] * size, v, (size_t) size); h = (h + 1) % SAME) {
        }
        if (W.same[h] == 0xFFFF) {
            W.same[h] = (u16) i;
        }
        W.corner[i] = W.same[h];
        W.next[i] = W.first[W.corner[i]];
        W.first[W.corner[i]] = (u16) i;
    }
    list_to = list_from;
    for (i = 0; i < tris; i++) {
        int best = 0, at = 0;
        if (W.taken[i]) {
            continue;
        }
        for (k = 0; k < 3; k++) {
            const int n = strip_from(i, k, 0);
            if (n > best) {
                best = n;
                at = k;
            }
        }
        if (best == 3) {   /* alone: with the others that are, at the end */
            W.taken[i] = 2;
            single++;
            continue;
        }
        corners_put(W.strip, strip_from(i, at, 1), GX_TRIANGLESTRIP, size);
    }
    for (i = 0; i < tris && single > 0; i++) {
        if (W.taken[i] == 2) {
            for (k = 0; k < 3; k++) {
                W.strip[corners++] = W.corner[i * 3 + k];
            }
        }
    }
    if (corners > 0) {
        corners_put(W.strip, corners, GX_TRIANGLES, size);
    }
    while ((list_to - list_from) & 31) {
        *list_to++ = 0;
    }
    l.at = list_from;
    l.size = (u32) (list_to - list_from);
    W.used += l.size;
    return l;
}

/* ---- the skeleton ---- */

static const s8 next_part[BONES] = { [4] = 34, [5] = 34, [16] = 34, [7] = 8, [8] = 10, [12] = 13, [13] = 15,
                                     [19] = 20, [20] = 21, [38] = 39, [39] = 40 };

static f32 bone_long(const Body* b, int p, int e)
{
    f32 a[3], c[3];
    if (b->bone[p] < 0 || b->bone[e] < 0) {
        return 0.0F;
    }
    at_of((MtxPtr) b->j[b->bone[p]].rest, a);
    at_of((MtxPtr) b->j[b->bone[e]].rest, c);
    sub(a, c, a);
    return len(a);
}

static int part_of(int j)   /* the first part the wire frame's joint is that this fighter has too */
{
    int p;
    for (p = 0; p < BONES; p++) {
        if (W.boy.bone[p] == j && W.body.bone[p] >= 0) {
            return p;
        }
    }
    return -1;
}

static void bone_place(int j, f32 body, f32 scale)
{
    const Body *b = &W.boy, *f = &W.body;
    int own = j, p;
    Mtx a, m;
    if (W.is_placed[j]) {
        return;
    }
    W.is_placed[j] = 1;
    while (own >= 0 && part_of(own) < 0) {
        own = b->j[own].up;
    }
    if (own < 0) {
        sized_turned(W.placed[j], scale);
    } else if (own != j) {
        bone_place(own, body, scale);
        PSMTXInverse((MtxPtr) b->j[own].rest, a);
        PSMTXConcat(W.placed[own], a, m);
        PSMTXConcat(m, (MtxPtr) b->j[j].rest, W.placed[j]);
    } else {
        f32 z = body, from[3], to[3], v[3], c;
        int e, there;
        p = part_of(j);
        e = next_part[p];
        there = f->bone[p];
        if (e && bone_long(b, p, e) > 0.0F) {
            z = bone_long(f, p, e) / bone_long(b, p, e);
        }
        /* both at rest face the same way: what turns this fighter's joint from its rest turns the bone */
        PSMTXInverse((MtxPtr) f->j[there].rest, a);
        PSMTXConcat((MtxPtr) f->j[there].at, a, m);
        PSMTXTrans(a, f->j[there].rest[0][3], f->j[there].rest[1][3], f->j[there].rest[2][3]);
        PSMTXConcat(m, a, m);
        PSMTXScale(a, z, z, z);
        if (e && z > 0.0F && b->bone[e] >= 0 && f->bone[e] >= 0) {
            f32 q[3];
            at_of((MtxPtr) b->j[b->bone[e]].rest, from);
            at_of((MtxPtr) b->j[j].rest, q);
            sub(from, q, from);
            unit(from);
            at_of((MtxPtr) f->j[f->bone[e]].rest, to);
            at_of((MtxPtr) f->j[there].rest, q);
            sub(to, q, to);
            unit(to);
            cross(from, to, v);
            c = dot(from, to);
            if (c <= 0.9999F && c >= -0.999F) {
                const f32 k = 1.0F / (1.0F + c);
                Mtx aim = { { v[0] * v[0] * k + c, v[0] * v[1] * k - v[2], v[0] * v[2] * k + v[1], 0.0F },
                            { v[0] * v[1] * k + v[2], v[1] * v[1] * k + c, v[1] * v[2] * k - v[0], 0.0F },
                            { v[0] * v[2] * k - v[1], v[1] * v[2] * k + v[0], v[2] * v[2] * k + c, 0.0F } };
                PSMTXConcat(aim, a, a);
            }
        }
        PSMTXConcat(m, a, m);
        PSMTXTrans(a, -b->j[j].rest[0][3], -b->j[j].rest[1][3], -b->j[j].rest[2][3]);
        PSMTXConcat(m, a, m);
        PSMTXConcat(m, (MtxPtr) b->j[j].rest, W.placed[j]);
    }
}

static void bone_tri(void* own, int a, int b, int c)
{
    const Hang* h = own;
    const int corner[3] = { a, b, c };
    int i, k;
    if (list_to + 18 > W.keep + KEEP_ROOM - 32) {
        return;
    }
    for (i = 0; i < 3; i++) {
        f32 v[3];
        moved((MtxPtr) h->m[W.which[corner[i]] % MATS], W.spot[corner[i]], v);
        for (k = 0; k < 3; k++) {
            list_to = put16(list_to, (v[k] - W.mid[k]) * 512.0F);
        }
        list_count++;
    }
}

static void skeleton_make(f32 scale)
{
    const Body* b = &W.boy;
    f32 body = bone_long(b, 4, 34) > 0.0F ? bone_long(&W.body, 4, 34) / bone_long(b, 4, 34) : 0.0F;
    int i;
    if (body <= 0.0F) {
        body = 0.5F;
    }
    memset(W.is_placed, 0, sizeof W.is_placed);
    for (i = 0; i < b->joints; i++) {
        bone_place(i, body, scale);
    }
    for (i = 0; i < b->joints; i++) {
        HSD_DObjDesc* o = b->j[i].d->flags & (JOBJ_SPLINE | JOBJ_PTCL) ? NULL : DP(b->j[i].d->u.dobjdesc);
        for (; o != NULL; o = DP(o->next)) {
            HSD_MObjDesc* mat = DP(o->mobjdesc);
            HSD_PObjDesc* g;
            if (mat == NULL || !DISC_NULL(mat->texdesc)) {
                continue;   /* its skin */
            }
            for (g = DP(o->pobjdesc); g != NULL; g = DP(g->next)) {
                const int n = W.now.bone_meshes;
                Hang h;
                if (n >= BONE_MESHES || !list_begin(0x4000)) {
                    return;
                }
                hang_make(&h, b, i, g, W.placed);
                mesh_read(g, bone_tri, &h);
                W.now.bones[n].l = list_end();
                W.now.bones[n].cull = h.cull;
                W.now.bones[n].color = DP(mat->mat)->diffuse;
                W.now.bone_meshes++;
            }
        }
    }
}

/* ---- the skin ---- */

static void homes_make(void)
{
    const Body* f = &W.body;
    const int head = f->bone[35], trunk = f->bone[4];
    int k, i;
    for (i = 0; i < JOINTS; i++) {
        W.known[i] = W.home[i] = -2;
        W.is_part[i] = 0;
    }
    for (k = 4; k < 52; k++) {
        const int j = f->bone[k];
        if (j >= 0) {
            W.known[j] = (s16) (j == head                                                              ? head
                              : k == 4 || k == 5 || (k >= 16 && k <= 18) || k == 34 || k == 36 || k == 37 ? trunk
                              : k > 20 && k < 34                                                     ? f->bone[21]
                              : k > 39                                                               ? f->bone[40]
                              : k == 9 || k == 14 || k == 6 || k == 11                               ? f->bone[k + 1]
                                                                                                     : j);
        }
    }
    for (i = 0; i < f->joints; i++) {
        if (W.known[i] == -1) {
            W.known[i] = (s16) i;
        }
        if (W.known[i] >= 0) {
            W.is_part[W.known[i]] = 1;
        }
    }
    for (i = W.arm; i < f->joints; i++) {   /* what it holds: one thing */
        W.home[i] = (s16) W.arm;
    }
    for (i = 0; i < W.arm; i++) {
        int e = i, was = -1;
        while (e >= 0 && W.known[e] < 0) {
            was = e;
            e = f->j[e].up;
        }
        if (e < 0) {
            W.home[i] = (s16) i;
        } else if (was < 0 || W.known[e] == head || W.known[e] == f->bone[21] || W.known[e] == f->bone[40]) {
            W.home[i] = W.known[e];
        } else {
            W.home[i] = (s16) was;   /* a tail, a cape: its first joint */
        }
    }
}

static void skin_tri(void* own, int a, int b, int c)   /* it belongs to the joint that moves it most */
{
    const Hang* h = own;
    const int corner[3] = { a, b, c };
    s16 who[24];
    f32 much[24];
    int n = 0, i, k, best = 0;
    Tri* t;
    if (W.tris >= TRIS) {
        return;
    }
    t = &W.tri[W.tris++];
    for (i = 0; i < 3; i++) {
        const int m = W.which[corner[i]] % MATS;
        const HSD_EnvelopeDesc* e = h->list[m];
        moved((MtxPtr) h->m[m], W.spot[corner[i]], t->v[i]);
        do {
            const int j = e != NULL ? joint_at(&W.body, DP(e->joint)) : h->joint;
            const f32 part = e != NULL ? e->weight : 1.0F;
            for (k = 0; k < n && who[k] != j; k++) {
            }
            if (k == n && n < 24) {
                who[n] = (s16) j;
                much[n++] = 0.0F;
            }
            if (k < 24) {
                much[k] += part;
            }
        } while (e != NULL && !DISC_NULL((++e)->joint));
    }
    for (k = 1; k < n; k++) {
        if (much[k] > much[best] + 0.00002F) {
            best = k;
        }
    }
    t->home = W.home[who[best]];
    t->core = t->home == who[best];
    t->cull = h->cull;
}

static void skin_read(const ftData* data, const s8* show)
{
    const FtPartsDesc* desc = &DP(data->x8)->x0;
    FtPartsVisRow* rows = DP(desc->vis_table);
    static u8 hidden[256];
    const int outlined = whose[hz_move[W.now.still].of].kind == Ft_Kind_GameWatch;
    int detail, m, g, k, i, n = 0;
    memset(hidden, 0, sizeof hidden);
    for (detail = outlined ? 2 : 1; detail >= 0; detail--) {   /* low detail's meshes never, nor Mr. Game & Watch's outline (his
                                                                * 11th article); of full detail's variants a match's first */
        FtPartsVisLookup* look = detail == 2 ? DP(((const DISC_PTR(FtPartsVisLookup)*) DP(data->x48_items))[10]) : DP(rows[0][detail]);
        for (m = 0; look != NULL && m < (int) desc->model_num; m++) {
            for (g = 0; g < look[m].x0; g++) {
                TempS* group = &DP(look[m].x4)[g];
                for (k = 0; k < group->x0; k++) {
                    hidden[DP(group->x4)[k]] = detail || m >= PARTS || g != show[m];
                }
            }
        }
    }
    for (i = 0; i < W.arm; i++) {
        const HSD_Joint* d = W.body.j[i].d;
        HSD_DObjDesc* o = d->flags & (JOBJ_SPLINE | JOBJ_PTCL) ? NULL : DP(d->u.dobjdesc);
        for (; o != NULL; o = DP(o->next), n++) {
            HSD_PObjDesc* mesh;
            if (n >= 256 || hidden[n] || d->flags & JOBJ_HIDDEN) {
                continue;
            }
            for (mesh = DP(o->pobjdesc); mesh != NULL; mesh = DP(mesh->next)) {
                Hang h;
                hang_make(&h, &W.body, i, mesh, NULL);
                mesh_read(mesh, skin_tri, &h);
            }
        }
    }
}

#include "mu_hazard_arms.inc"

static f32 size_of(int of)   /* across, from corner to corner */
{
    f32 lo[3] = { 1e9F, 1e9F, 1e9F }, hi[3] = { -1e9F, -1e9F, -1e9F };
    int i, c, k;
    for (i = 0; i < W.tris; i++) {
        for (c = 0; W.tri[i].home == of && c < 3; c++) {
            for (k = 0; k < 3; k++) {
                const f32 v = W.tri[i].v[c][k];
                lo[k] = v < lo[k] ? v : lo[k];
                hi[k] = v > hi[k] ? v : hi[k];
            }
        }
    }
    sub(hi, lo, hi);
    return hi[0] < -1e8F ? 0.0F : len(hi);
}

/* The lines' places on one part: round it and along it. */
static void part_lines(int of, const f32* fore, const f32* high, const f32* side)
{
    const Body* f = &W.body;
    const int is_head = of == f->bone[35], is_trunk = of == f->bone[4], hangs = !W.is_part[of];
    f32 mid[3] = { 0 }, axis[3], a0[3], b0[3], lo[2] = { 1e9F, 1e9F }, hi[2] = { -1e9F, -1e9F }, round = 0.0F, around;
    int cores = 0, n = 0, i, c, k, p, e = 0, only;
    for (i = 0; i < W.tris; i++) {
        cores += W.tri[i].home == of && W.tri[i].core;
    }
    only = is_head && cores > 20;
#define EACH_CORNER                                                                                                        \
    for (i = 0; i < W.tris; i++)                                                                                           \
        for (c = 0; W.tri[i].home == of && (!only || W.tri[i].core) && c < 3; c++)
    EACH_CORNER
    {
        for (k = 0; k < 3; k++) {
            mid[k] += W.tri[i].v[c][k];
        }
        n++;
    }
    if (n == 0) {
        return;
    }
    for (k = 0; k < 3; k++) {
        mid[k] /= (f32) n;
    }
    for (p = 0; p < BONES && f->bone[p] != of; p++) {
    }
    e = p < BONES ? next_part[p] : 0;
    if (is_head) {
        memcpy(axis, high, sizeof axis);
    } else if ((is_trunk && f->bone[34] >= 0) || (e && f->bone[e] >= 0)) {
        f32 from[3];
        at_of((MtxPtr) f->j[f->bone[is_trunk && f->bone[34] >= 0 ? 34 : e]].at, axis);
        at_of((MtxPtr) f->j[of].at, from);
        sub(axis, from, axis);
        unit(axis);
    } else {   /* the way it is longest */
        f32 m[9] = { 0 };
        EACH_CORNER
        {
            f32 d[3];
            sub(W.tri[i].v[c], mid, d);
            for (k = 0; k < 9; k++) {
                m[k] += d[k / 3] * d[k % 3];
            }
        }
        axis[0] = 0.3F;
        axis[1] = 0.9F;
        axis[2] = 0.2F;
        for (k = 0; k < 30; k++) {
            const f32 o[3] = { dot(m, axis), dot(m + 3, axis), dot(m + 6, axis) };
            memcpy(axis, o, sizeof o);
            unit(axis);
        }
    }
    cross(axis, fabsf(dot(axis, fore)) > 0.9F ? high : fore, a0);
    unit(a0);
    cross(axis, a0, b0);
    EACH_CORNER
    {
        f32 d[3], x, y;
        sub(W.tri[i].v[c], mid, d);
        x = dot(d, a0);
        y = dot(d, b0);
        round += sqrtf(x * x + y * y);
        x = dot(d, side);
        y = dot(d, high);
        lo[0] = x < lo[0] ? x : lo[0];
        hi[0] = x > hi[0] ? x : hi[0];
        lo[1] = y < lo[1] ? y : lo[1];
        hi[1] = y > hi[1] ? y : hi[1];
    }
    around = floorf(PI_2 * round / (f32) n / CELL + 0.5F);
    around = around < 4.0F ? 4.0F : around;
    for (i = 0; i < W.tris; i++) {
        Tri* t = &W.tri[i];
        f32 d[3][3], x[3], y[3], norm[3], flat[3], base = 0.0F, area, much;
        if (t->home != of) {
            continue;
        }
        for (c = 0; c < 3; c++) {
            sub(t->v[c], mid, d[c]);
        }
        sub(t->v[1], t->v[0], x);
        sub(t->v[2], t->v[0], y);
        cross(x, y, norm);
        area = len(norm);
        if (area < 0.00001F) {   /* a strip's turn: counted, never drawn */
            t->group = GROUPS;
            continue;
        }
        if (is_head && area > 0.0F && fabsf(dot(norm, fore)) / area > 0.35F && dot(d[0], fore) > 0.0F &&
            dot(d[1], fore) > 0.0F && dot(d[2], fore) > 0.0F)
        {
            const f32 w = hi[0] - lo[0], h = hi[1] - lo[1], wide = (w < h ? w : h) * 1.05F;
            t->group = FACE;
            for (c = 0; c < 3; c++) {
                t->uv[c][0] = 0.492F + dot(d[c], side) / wide * 0.66F;
                t->uv[c][1] = 0.49F - dot(d[c], high) / wide * 0.82F;
            }
            continue;
        }
        t->group = is_trunk || is_head || hangs ? SHELL : SKIN;
        for (c = 0; c < 3; c++) {
            f32 a = atan2f(dot(d[c], b0), dot(d[c], a0));
            if (c == 0) {
                base = a;
            }
            while (a - base > PI_2 * 0.5F) {
                a -= PI_2;
            }
            while (a - base < -PI_2 * 0.5F) {
                a += PI_2;
            }
            t->uv[c][0] = a / PI_2 * around;
            t->uv[c][1] = dot(d[c], axis) / CELL;
        }
        /* round it only where that leaves squares; else straight on */
        much = fabsf((t->uv[1][0] - t->uv[0][0]) * (t->uv[2][1] - t->uv[0][1]) -
                     (t->uv[2][0] - t->uv[0][0]) * (t->uv[1][1] - t->uv[0][1])) /
               ((area > 0.0F ? area : 1e-9F) / CELL / CELL);
        if (hangs || much < 0.4F || much > 3.0F) {
            const f32 *one, *two;
            flat[0] = fabsf(dot(norm, a0));
            flat[1] = fabsf(dot(norm, b0));
            flat[2] = fabsf(dot(norm, axis));
            k = flat[0] >= flat[1] && flat[0] >= flat[2] ? 0 : flat[1] >= flat[2] ? 1 : 2;
            one = k == 0 ? b0 : a0;
            two = k == 2 ? b0 : axis;
            for (c = 0; c < 3; c++) {
                t->uv[c][0] = dot(d[c], one) / CELL;
                t->uv[c][1] = dot(d[c], two) / CELL;
            }
        }
        for (c = 0; c < 3; c++) {
            t->uv[c][0] *= 0.1F;
            t->uv[c][1] *= 0.1F;
        }
    }
#undef EACH_CORNER
}

/* Whether a camera in front can see it: it faces right, or left (turned half round). Generous: cameras look a little
 * from the side. */
static int seen_from(const Tri* t, int left)
{
    f32 a[3], b[3], n[3];
    if (t->cull == 0) {
        return 1;
    }
    sub(t->v[1], t->v[0], a);
    sub(t->v[2], t->v[0], b);
    cross(a, b, n);
    unit(n);
    return (t->cull == 1 ? n[2] : -n[2]) * (left ? -1.0F : 1.0F) > -0.55F;
}

static void skin_lines(void)
{
    Body* f = &W.body;
    const int head = f->bone[35], trunk = f->bone[4];
    const f32 z1[3] = { 0.0F, 0.0F, 1.0F }, y1[3] = { 0.0F, 1.0F, 0.0F };
    f32 fore[3], high[3], side[3], tall = 0.0F, size[JOINTS];
    int i, k;
    Mtx m;
    if (head >= 0) {
        Mtx a;
        PSMTXInverse(f->j[head].rest, a);
        PSMTXConcat(f->j[head].at, a, m);
    } else {
        sized_turned(m, 1.0F);
    }
    turned(m, z1, fore);
    turned(m, y1, high);
    unit(fore);
    unit(high);
    cross(high, fore, side);
    for (i = 0; i < f->joints; i++) {
        size[i] = size_of(i);
        tall = i < W.arm && size[i] > tall ? size[i] : tall;
    }
    for (i = 0; i < W.arm; i++) {   /* small things (a collar, a strap's end) go with what they hang on */
        if (!W.is_part[i] && size[i] > 0.0F && size[i] < tall * 0.45F) {
            int e = i, to;
            while (e >= 0 && W.known[e] < 0) {
                e = f->j[e].up;
            }
            to = e < 0 ? trunk : W.known[e];
            for (k = 0; k < W.tris; k++) {
                if (W.tri[k].home == i) {
                    W.tri[k].home = (s16) to;
                }
            }
        }
    }
    for (i = 0; i < f->joints; i++) {
        part_lines(i, fore, high, side);
    }
}

static void skin_lists(int group)
{
    int g, i, c, k;
    for (g = 0; g < 6; g++) {
        const int cull = g / 2;
        if (!list_begin((u32) W.tris * 30)) {
            return;
        }
        for (i = 0; i < W.tris; i++) {
            const Tri* t = &W.tri[i];
            if (t->group != group || t->cull != cull || !seen_from(t, g & 1)) {
                continue;
            }
            for (c = 0; c < 3; c++) {
                for (k = 0; k < 3; k++) {
                    list_to = put16(list_to, (t->v[c][k] - W.mid[k]) * 512.0F);
                }
                list_to = put16(list_to, t->uv[c][0] * 2048.0F);
                list_to = put16(list_to, t->uv[c][1] * 2048.0F);
                list_count++;
            }
        }
        W.now.list[group][cull][g & 1] = list_end();
    }
}

/* ---- all of them ---- */

#ifdef TEST_WIRE
static void bounds(int n)   /* for tools/hazard_moves.py */
{
    f32 lo[7], hi[7];
    int i, c, k;
    for (k = 0; k < 7; k++) {
        lo[k] = 1e9F;
        hi[k] = -1e9F;
    }
    for (i = 0; i < W.tris; i++) {
        for (c = 0; c < 3; c++) {
            const f32* v = W.tri[i].v[c];
            const f32 at[5] = { v[0], v[1], v[2], v[0] + v[1], v[0] - v[1] };
            for (k = 0; k < 5; k++) {
                lo[k] = at[k] < lo[k] ? at[k] : lo[k];
                hi[k] = at[k] > hi[k] ? at[k] : hi[k];
            }
        }
    }
#define H(v) (int) ((v) * 100.0F)
    OSReport("still %d %d %d %d %d %d %d %d %d %d\n", n, H((lo[0] + hi[0]) / 2), H((lo[1] + hi[1]) / 2), H((lo[2] + hi[2]) / 2), H(hi[0] - lo[0]),
             H(hi[1] - lo[1]), H(hi[0] + hi[1] - hi[3]), H(hi[1] - lo[0] + lo[4]), H(lo[3] - lo[0] - lo[1]), H(hi[0] - lo[1] - hi[4]));
}
#endif

/* A still is made in STEPS steps, one or a few a frame. 0: it can't be. */
enum { STEP_FILES = 1, STEP_BONES, STEP_SKIN, STEP_LINES, STEP_LISTS, STEP_KEEP = STEP_LISTS + GROUPS };

static int files_read(int n)
{
    const HzMove* s = &hz_move[n];
    const char* code = whose[s->of].code;
    char name[16];
    Fighter_WaitAnimData* a;
    HSD_Joint* root;
    u32 used, size;
    sprintf(name, "Pl%sNr.dat", code);
    used = read_whole(name, W.file, FILE_ROOM);
    if (used == 0 || (root = first_of(&W.costume, W.file, used)) == NULL) {
        return 0;
    }
    used = OSRoundUp32B(used);
    sprintf(name, "Pl%s.dat", code);
    size = read_whole(name, W.file + used, FILE_ROOM - used);
    if (size == 0 || (W.data = first_of(&W.own, W.file + used, size)) == NULL) {
        return 0;
    }
    used += OSRoundUp32B(size);
    a = &DP(W.data->xC)[s->move];
    size = a->x8;
    sprintf(name, "Pl%sAJ.dat", code);
    if (size == 0 || used + size > FILE_ROOM || !lbFile_ReadRange(name, a->x4, W.file + used, size)) {
        OSReport("hazard: %s has no move %d\n", name, s->move);
        return 0;
    }
    W.file_used = used;
    W.body.joints = 0;
    joints_of(&W.body, root, -1);
    W.arm = W.body.joints;
    W.move_size = size;
    return HSD_ArchiveParse(&W.move, W.file + used, size) != -1 && W.move.header.nb_public != 0;
}

static int body_pose(int n)
{
    const HzMove* s = &hz_move[n];
    const struct Whose* of = &whose[s->of];
    const FigaTree* tree = (const FigaTree*) (W.move.data + W.move.public_info[0].offset);
    const f32 scale = float_at((const u8*) DP(W.data->x0) + 0x8C);
    Mtx stands;
    int i;
    bones_of(&W.body, of->kind);
    if (of->neck) {
        W.body.bone[34] = of->neck;
    }
    if (of->head) {
        W.body.bone[35] = of->head;
    }
    if (W.body.bone[4] < 0) {
        return 0;
    }
    place(&W.body, 1, NULL);
    attack(&W.body, tree, (f32) s->frame);
    sized_turned(stands, scale);
    place(&W.body, 0, stands);
    for (i = 0; i < 3; i++) {
        W.mid[i] = (f32) s->mid[i] * 0.01F;
    }
    skeleton_make(scale);
    arm_pose(s, of->kind);
    return 1;
}

static int moved_in(void)   /* it is made: into the room that has been unwanted the longest */
{
    int i, at = -1, g;
    if (W.used > ROOM) {
        OSReport("hazard: still %d is too large (%d KB)\n", W.now.still, (int) (W.used >> 10));
        return 0;
    }
    for (i = 0; i < ROOMS; i++) {   /* the last few frames may still be on their way to the screen */
        if (W.kept[i].still < 0 || W.clock - W.kept[i].wanted > 8) {
            if (at < 0 || W.kept[i].still < 0 || (W.kept[at].still >= 0 && W.kept[i].wanted < W.kept[at].wanted)) {
                at = i;
            }
        }
    }
    if (at < 0) {
        return 1;   /* not now: it is asked for again */
    }
    memcpy(W.room[at], W.keep, W.used);
#define MOVED(l) ((l).at = (l).size != 0 ? W.room[at] + ((l).at - W.keep) : NULL)
    for (g = 0; g < GROUPS * 6; g++) {
        MOVED(W.now.list[g / 6][g / 2 % 3][g & 1]);
    }
    for (g = 0; g < W.now.bone_meshes; g++) {
        MOVED(W.now.bones[g].l);
    }
#undef MOVED
    W.now.wanted = W.clock;
    W.kept[at] = W.now;
    return 1;
}

static void still_step(void)
{
    const int n = W.now.still, step = W.step++;
    int good = 1;
    if (step == STEP_FILES) {
        good = files_read(n);
    } else if (step == STEP_BONES) {
        good = body_pose(n);
    } else if (step == STEP_SKIN) {
        homes_make();
        W.tris = 0;
        skin_read(W.data, hz_move[n].show);
        arm_skin();
#ifdef TEST_WIRE
        bounds(n);
#endif
    } else if (step == STEP_LINES) {
        skin_lines();
    } else if (step < STEP_KEEP) {
        skin_lists(step - STEP_LISTS);
    } else {
        good = moved_in();
        W.step = 0;
    }
    if (!good) {
        OSReport("hazard: still %d could not be made\n", n);
        W.cannot[n] = 1;
        W.step = 0;
    }
}

static void still_begin(int n)
{
    memset(&W.now, 0, sizeof W.now);
    W.now.still = n;
    W.used = 0;
    W.step = STEP_FILES;
}

static int wanted_first, wanted_missing;   /* within hz_wire_step only */

static Kept* kept_of(int still)
{
    int i;
    for (i = 0; i < ROOMS; i++) {
        if (W.kept[i].still == still) {
            return &W.kept[i];
        }
    }
    return NULL;
}

static void want(int kind)
{
    Kept* k;
    if (kind < HZ_STILL || W.cannot[kind - HZ_STILL]) {
        return;
    }
    k = kept_of(kind - HZ_STILL);
    if (k != NULL) {
        k->wanted = W.clock;
    } else {
        wanted_first = wanted_missing++ == 0 ? kind - HZ_STILL : wanted_first;
    }
}

void hz_wire_step(void)
{
    int i, k, n;
    if (W.state != 1) {
        return;
    }
    W.clock++;
    wanted_missing = 0;
    for (i = 0; i < HZ_SLOTS; i++) {
        if (hz_piece[i].on) {
            want(hz_piece[i].kind);
        }
    }
    for (k = 0; k < hz_pickers; k++) {
        const HzPicker* p = &hz_picker[k];
        if (p->state >= HZS_TOOK) {
            want(p->piece);
        }
    }
    for (i = 0; i < HZ_CARDS; i++) {
        for (k = 0; k < hz_pickers; k++) {
            if (hz_picker[k].state <= HZS_TOOK) {
                want(hz_picker[k].hand[i]);
            }
        }
    }
    /* Two steps when many wait; the longest one goes alone: about 2 ms at most on a PC of 2020. */
    for (n = wanted_missing > 2 ? 2 : 1; n > 0 && (W.step != 0 || wanted_missing > 0); n--) {
        if (W.step == STEP_LINES) {
            n = 1;
        }
        if (W.step == 0) {
            if (kept_of(wanted_first) != NULL || W.cannot[wanted_first]) {
                break;   /* the next one is looked for in the next frame */
            }
            still_begin(wanted_first);
        }
        still_step();
    }
}

static void picture_take(HSD_DObjDesc* o)   /* the wire frames' lines, and their board with the emblem */
{
    for (; o != NULL; o = DP(o->next)) {
        HSD_TObjDesc* t = DISC_NULL(o->mobjdesc) ? NULL : DP(DP(o->mobjdesc)->texdesc);
        HSD_ImageDesc* p = t != NULL ? DP(t->imagedesc) : NULL;
        HSD_TlutDesc* l = t != NULL ? DP(t->tlutdesc) : NULL;
        if (p != NULL && l != NULL && p->format == GX_TF_C4 && l->n_entries <= 16) {
            if (p->width == 128 && p->height == 128 && grid_lut[0] == 0 && grid_lut[1] == 0) {
                memcpy(W.grid, DP(p->image_ptr), sizeof W.grid);
                memcpy(grid_lut, DP(l->lut), (size_t) l->n_entries * 2);
                grid_fmt = l->fmt;
            } else if (p->width == 256 && p->height == 256) {
                memcpy(W.board, DP(p->image_ptr), sizeof W.board);
                memcpy(board_lut, DP(l->lut), (size_t) l->n_entries * 2);
                board_fmt = l->fmt;
            }
        }
    }
}

void hz_wire_load(void)
{
    HSD_Archive boy;
    HSD_Joint* root;
    u32 size;
    int i;
    if (W.state != 0) {
        return;
    }
    W.state = -1;
    size = read_whole("PlBoNr.dat", W.boy_file, BOY_ROOM);
    if (size == 0 || (root = first_of(&boy, W.boy_file, size)) == NULL) {
        return;
    }
    joints_of(&W.boy, root, -1);
    bones_of(&W.boy, Ft_Kind_Boy);
    place(&W.boy, 1, NULL);
    for (i = 0; i < W.boy.joints; i++) {
        if (!(W.boy.j[i].d->flags & (JOBJ_SPLINE | JOBJ_PTCL))) {
            picture_take(DP(W.boy.j[i].d->u.dobjdesc));
        }
    }
    for (i = 0; i < ROOMS; i++) {
        W.kept[i].still = -1;
    }
    W.state = 1;
#ifdef TEST_WIRE
    extern char* getenv(const char*);
    if (getenv("TEST_SIZES")) {   /* prints every still's size, for tools/hazard_moves.py */
        for (i = 0; i < HZ_STILLS; i++) {
            for (still_begin(i); W.step != 0; W.clock++) {
                still_step();
            }
            OSReport("room %d %d\n", i, (int) W.used);
        }
    }
#endif
}

void hz_board_load(int board)
{
    GXTexObj t;
    GXTlutObj l;
    GXInitTlutObj(&l, board ? board_lut : grid_lut, board ? board_fmt : grid_fmt, 16);
    GXLoadTlut(&l, GX_TLUT0);
    GXInitTexObjCI(&t, board ? W.board : W.grid, board ? 256 : 128, board ? 256 : 128, GX_TF_C4, GX_REPEAT, GX_REPEAT, GX_FALSE,
                   GX_TLUT0);
    GXInitTexObjLOD(&t, GX_LINEAR, GX_LINEAR, 0.0F, 0.0F, 0.0F, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GXLoadTexObj(&t, GX_TEXMAP0);
}

static u8 half(f32 v) { return v >= 2.0F ? 255 : (u8) (v * 127.5F); }

static void sides(int cull)
{
    GXSetCullMode(cull == 0 ? GX_CULL_NONE : cull == 1 ? GX_CULL_FRONT : GX_CULL_BACK);
}

static void group_draw(const Kept* k, int g, int left)
{
    int cull;
    hz_board_load(g == FACE);
    for (cull = 0; cull < 3; cull++) {
        const List* l = &k->list[g][cull][left];
        if (l->size != 0) {
            sides(cull);
            GXCallDisplayList(l->at, l->size);
        }
    }
}

void hz_wire_draw(int still, int weak, Mtx at, const f32* tint)
{
    static const f32 plain[3] = { 1.0F, 1.0F, 1.0F };
    static const f32 light[3] = { 0.35F, 0.9F, 1.3F };   /* the weak hit's: the same frame in blue */
    f32 both[3];
    GXColor c = { 0, 0, 0, (u8) (255.0F * hz_alpha) };
    const int left = at[2][2] < 0.0F;
    int i;
    const Kept* k = W.state == 1 ? kept_of(still) : NULL;
    if (k == NULL) {   /* not made yet */
        return;
    }
    if (tint == NULL) {
        tint = plain;
    }
    if (weak) {
        for (i = 0; i < 3; i++) {
            both[i] = light[i] * tint[i];
        }
        tint = both;
    }
    GXLoadPosMtxImm(at, GX_PNMTX0);
    GXSetCurrentMtx(GX_PNMTX0);
    HSD_StateSetNumChans(0);
    GXSetNumTexGens(0);
    GXSetNumTevStages(1);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR_NULL);
    GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_C0);
    GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_A0);
    GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_2, GX_TRUE, GX_TEVPREV);
    GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_S16, 9);
    GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
    GXSetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
    GXSetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
    GXSetColorUpdate(GX_ENABLE);
    GXSetAlphaUpdate(GX_DISABLE);
    for (i = 0; i < k->bone_meshes; i++) {
        const GXColor own = k->bones[i].color;
        c.r = half((f32) own.r / 255.0F * tint[0]);
        c.g = half((f32) own.g / 255.0F * tint[1]);
        c.b = half((f32) own.b / 255.0F * tint[2]);
        GXSetTevColor(GX_TEVREG0, c);
        sides(k->bones[i].cull);
        if (k->bones[i].l.size != 0) {
            GXCallDisplayList(k->bones[i].l.at, k->bones[i].l.size);
        }
    }
    c.r = half(tint[0]);
    c.g = half(tint[1]);
    c.b = half(tint[2]);
    GXSetTevColor(GX_TEVREG0, c);
    GXSetNumTexGens(1);
    GXSetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
    GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_TEXC, GX_CC_C0, GX_CC_ZERO);
    GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_TEXA, GX_CA_A0, GX_CA_ZERO);
    GXSetVtxDesc(GX_VA_TEX0, GX_DIRECT);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_TEX_ST, GX_S16, 11);
    /* the limbs show through each other as the wire frames' do; of the trunk and head only the outside */
    GXSetZMode(GX_TRUE, GX_LEQUAL, GX_FALSE);
    group_draw(k, SKIN, left);
    GXSetColorUpdate(GX_DISABLE);
    GXSetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
    group_draw(k, SHELL, left);
    group_draw(k, FACE, left);
    GXSetColorUpdate(GX_ENABLE);
    GXSetZMode(GX_TRUE, GX_LEQUAL, GX_FALSE);
    group_draw(k, SHELL, left);
    group_draw(k, FACE, left);
    HSD_StateInvalidate(-1);
}
