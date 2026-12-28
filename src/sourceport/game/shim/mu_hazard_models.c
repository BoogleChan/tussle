/* Hazard Mode's pieces, what they look like (mu_hazard.c has the rules, mu_hazard_wire.c the wire frame stills).
 *
 * - Every model is the game's own: from the stages' files (read once, when the first such match starts) and from the items
 *   that are always there. Of a stage's map only the joints a piece needs are kept: the file's own tree is cut down.
 * - They are loaded once and drawn wherever a piece stands, with the place in the view's matrix, so a drawing changes
 *   nothing of the match. An animation is only asked for its frame.
 * - The files are in the port's work memory (mu_work.h); the palettes, which can't be there, in this file's own.
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include <math.h>
#include <string.h>
#include <dolphin/gx.h>
#include <dolphin/mtx.h>
#include <dolphin/os.h>
#include <melee/cm/camera.h>
#include <melee/gr/ground.h>
#include <melee/gr/types.h>
#include <melee/it/it_3F14.h>
#include <melee/it/types.h>
#include <melee/lb/lb_00B0.h>
#include <melee/lb/lbfile.h>
#include <melee/lb/lbspdisplay.h>
#include <mu_native.h>
#include <mu_work.h>
#include <sysdolphin/baselib/aobj.h>
#include <sysdolphin/baselib/archive.h>
#include <sysdolphin/baselib/cobj.h>
#include <sysdolphin/baselib/displayfunc.h>
#include <sysdolphin/baselib/dobj.h>
#include <sysdolphin/baselib/fobj.h>
#include <sysdolphin/baselib/gobj.h>
#include <sysdolphin/baselib/gobjgxlink.h>
#include <sysdolphin/baselib/gobjplink.h>
#include <sysdolphin/baselib/jobj.h>
#include <sysdolphin/baselib/lobj.h>
#include <sysdolphin/baselib/mobj.h>
#include <sysdolphin/baselib/state.h>
#include <sysdolphin/baselib/tev.h>
#include <sysdolphin/baselib/tobj.h>
#include "mu_hazard.h"

/* ---- which file, which of its models, which joints ---- */

enum { M_KLAP, M_BILL, M_BLAST, M_BARREL, M_N64, M_RC, M_CARPET, M_CS, M_I1, M_YT, M_CLOUD, M_FOX, M_FALCO, M_RACE, M_BOMB, M_FZ, M_TOOLS, M_NEON, MAPS };
enum { FILES = 14, KEPT = 6, MESHES = 48, ROOM = 0x890000, TLUT_ROOM = 0x6000, ITEM_OF_FILE = 0xFF };

static const char* const file_name[FILES] = { "GrGd.dat", "GrCs.dat", "GrKg.dat", "GrRc.dat", "GrI1.dat", "GrYt.dat", "GrTFc.dat",
                                              "GrFz.dat", "GrOk.dat", "GrOy.dat", "GrTFx.dat", "GrNPo.dat", "GrGr.dat", "GrTPr.dat" };
/* model: of the file's maps, ITEM_OF_FILE its own item's. joints: whose meshes are kept, -1 none, first -2 all.
 * whole: every joint stays, others' shapes hang on them. moves: how long its animation is, 0: it stands still. */
static const struct { u8 file, model, whole; s16 moves; s8 joint[KEPT]; } maps[MAPS] = {
    [M_KLAP] = { 0, 3, 1, 301, { -2 } },
    [M_BILL] = { 1, 8, 0, 0, { 1, 2, -1 } },
    [M_BLAST] = { 1, 1, 1, 100, { -2 } },
    [M_BARREL] = { 2, 5, 0, 0, { -2 } },
    [M_N64] = { 8, 1, 0, 0, { 2, -1 } },
    [M_RC] = { 3, 1, 0, 0, { 9, 10, 21, 23, 32, -1 } },
    [M_CARPET] = { 3, 4, 1, 60, { 2, -1 } },
    [M_CS] = { 1, 5, 0, 0, { 2, -1 } },
    [M_I1] = { 4, 3, 1, 0, { 3, 22, -1 } },
    [M_YT] = { 5, 1, 0, 0, { 10, -1 } },
    [M_CLOUD] = { 9, 2, 0, 0, { 2, 3, 4, -1 } },
    [M_FOX] = { 10, 2, 0, 0, { 15, 17, -1 } },
    [M_FALCO] = { 6, 2, 0, 0, { 13, 14, 17, -1 } },
    [M_RACE] = { 11, 1, 0, 0, { 0, -1 } },
    [M_BOMB] = { 12, 3, 0, 0, { 1, -1 } },
    [M_FZ] = { 7, 3, 0, 0, { 17, 18, -1 } },
    [M_TOOLS] = { 7, ITEM_OF_FILE, 0, 0, { 1, 2, 3, 4, 5, -1 } },
    [M_NEON] = { 13, 2, 0, 0, { 56, -1 } },
};

/* Race to the Finish is one mesh: these of joint 0's shapes are kept, and of the first two only what is in the box. */
enum { RACE_SHAPES = 8, RACE_WALL = 2 };
static const u8 race_shape[RACE_SHAPES] = { 42, 49, 5, 52, 53, 54, 55, 56 };
static const f32 race_box[4] = { 1734.9F, 1746.9F, 626.0F, 690.0F };   /* in the joint's own places */

enum { ITEM = 100 };   /* a map, or ITEM + the item's kind */
typedef struct Own {
    u8 from;
    s8 joint[2];       /* -1: all that are kept */
    f32 size[3], turn[3];   /* size 0: as large as the item is in the game */
    f32 mid[3];        /* its middle, once sized and turned */
} Own;
#define K3(k) { k, k, k }
#define HALF_PI 1.5707964F
static const Own own[HZ_STILL] = {
    [HZ_KLAP] = { M_KLAP, { -1, -1 }, K3(1.0F), { 0.0F, 3.1415927F, 0.0F }, { 57.0F, -13.0F, 0.0F } },
    [HZ_BILL] = { M_BILL, { -1, -1 }, K3(0.5F), { 0 }, { 0.02F, 262.23F, -0.02F } },
    [HZ_BARREL] = { M_BARREL, { -1, -1 }, K3(1.0F), { 0 }, { -95.74F, -55.66F, 0.0F } },
    [HZ_N64] = { M_N64, { -1, -1 }, K3(1.0F), { 0 }, { 118.0F, -53.25F, 11.47F } },
    [HZ_TOOLS] = { M_TOOLS, { 1, -1 }, K3(1.0F), { 0 }, { 0 } },
    [HZ_LEDGE] = { M_RC, { 21, -1 }, K3(0.66F), { 0 }, { 89.1F, 248.24F, 0.0F } },
    [HZ_WIDE] = { M_RC, { 23, -1 }, K3(0.66F), { 0 }, { 152.3F, 203.45F, 0.0F } },
    [HZ_BLOCK] = { M_CS, { -1, -1 }, K3(0.5F), { 0 }, { -0.02F, 162.5F, 0.0F } },
    [HZ_BRICK] = { M_I1, { 3, -1 }, K3(0.85F), { 0 }, { -25.5F, 29.75F, 0.0F } },
    [HZ_SPIN] = { M_YT, { 10, -1 }, K3(0.85F), { 0 }, { -38.25F, 38.25F, 0.0F } },
    [HZ_DONUT] = { M_RC, { 32, -1 }, K3(0.66F), { 0 }, { -384.45F, 200.64F, 0.0F } },
    [HZ_CARPET] = { M_CARPET, { -1, -1 }, K3(0.66F), { 0 }, { -412.67F, 135.6F, 0.0F } },
    [HZ_TILT] = { M_RC, { 9, 10 }, K3(0.66F), { 0 }, { -425.7F, 249.15F, 0.0F } },
    [HZ_CLOUD] = { M_CLOUD, { -1, -1 }, K3(1.0F), { 0 }, { -131.0F, 15.4F, -5.0F } },
    [HZ_PULLEY] = { M_I1, { 22, -1 }, K3(0.85F), { 0 }, { 0.0F, 53.6F, 0.0F } },
    [HZ_SHOCK] = { M_FALCO, { 13, -1 }, K3(1.0F), { 0 }, { -52.5F, -20.0F, 0.05F } },
    [HZ_SQUARE] = { M_FOX, { 15, -1 }, K3(1.0F), { 0 }, { -12.5F, -137.5F, 0.05F } },
    [HZ_RACE] = { M_RACE, { 1, -1 }, K3(1.0F), { 0 }, { 1352.4F, 658.3F, -8.8F } },
    [HZ_SPIKES] = { M_RACE, { 2, -1 }, K3(1.0F), { 0 }, { 2188.4F, 116.4F, -8.8F } },
    [HZ_FIRE] = { M_FALCO, { 14, -1 }, { 0.24F, 1.9F, 1.0F }, { 0 }, { -12.6F, -38.0F, 0.05F } },
    [HZ_LIGHT] = { M_FALCO, { 13, -1 }, { 0.16F, 2.6F, 1.0F }, { 0 }, { -8.4F, -52.0F, 0.05F } },
    [HZ_FLAME] = { M_FALCO, { 17, -1 }, K3(0.55F), { 0 }, { 30.25F, 35.75F, 0.0F } },
    [HZ_NEON] = { M_NEON, { -1, -1 }, K3(1.4F), { 0 }, { -483.0F, -18.9F, 0.7F } },
    [HZ_MINE] = { ITEM + 19, { -1, -1 }, { 0 }, { 0 }, { 0.0F, 0.1F, 0.27F } },
    [HZ_BOBOMB] = { ITEM + 6, { -1, -1 }, { 0 }, { 0.0F, HALF_PI, 0.0F }, { 0.0F, 0.0F, 0.0F } },
    [HZ_BUMPER] = { ITEM + 20, { -1, -1 }, { 0 }, { 0.0F, HALF_PI, 0.0F }, { 0.0F, 0.0F, 0.0F } },
    [HZ_FREEZE] = { ITEM + 17, { -1, -1 }, { 0 }, { 0 }, { -0.25F, 2.96F, -0.28F } },
    [HZ_BOMB] = { M_BOMB, { -1, -1 }, K3(0.75F), { 0 }, { 0.0F, 3.75F, 0.0F } },
    [HZ_OIL] = { M_FZ, { -1, -1 }, K3(1.0F), { -1.15F, 0.0F, 0.0F }, { 44.18F, -14.36F, 28.97F } },
    [HZ_ERASER] = { ITEM + 28, { -1, -1 }, K3(1.0F), { 0.0F, 0.5F, 0.5F }, { -5.24F, 7.54F, 0.0F } },
};
static const Own blast = { M_BLAST, { -1, -1 }, K3(0.5F), { 0 }, { 0 } };

/* ---- read once ---- */

typedef struct Map {
    HSD_Joint* joint;
    HSD_AnimJoint* anim;
    HSD_MatAnimJoint* mat;
    HSD_Joint* kept[KEPT];     /* maps[].joint's, in the file */
    HSD_Joint* part[4];        /* the pulleys' ends */
} Map;

static struct {
    _Alignas(32) u8 room[ROOM];
    HSD_Archive file[FILES];
    Map map[MAPS];
    int state;                 /* 0 not read, 1 there, -1 a file is missing */
}* d_at;
#define D (*d_at)
MU_WORK(hazard_models, d_at)

static _Alignas(32) u8 tlut[TLUT_ROOM];
static int tlut_used;

static const s16 pulley_part[4] = { 24, 25, 26, 28 };

/* A palette has to be in the library's own memory. */
void hz_tlut_near(void* tobjdesc)
{
    HSD_TObjDesc* t = tobjdesc;
    for (; t != NULL; t = DP(t->next)) {
        HSD_TlutDesc* p = DP(t->tlutdesc);
        const u8* from = p != NULL ? DP(p->lut) : NULL;
        const int size = p != NULL ? OSRoundUp32B(p->n_entries * 2) : 0;
        if (from == NULL || (from >= tlut && from < tlut + TLUT_ROOM)) {
            continue;
        }
        if (tlut_used + size > TLUT_ROOM) {
            OSReport("hazard: no room for a palette of %d\n", p->n_entries);
            DISC_SET(p->lut, (void*) tlut);
            continue;
        }
        memcpy(tlut + tlut_used, from, (size_t) p->n_entries * 2);
        DISC_SET(p->lut, (void*) (tlut + tlut_used));
        tlut_used += size;
    }
}

static int keeps(int m, int index)
{
    int k;
    if (maps[m].joint[0] == -2) {
        return 1;
    }
    for (k = 0; k < KEPT && maps[m].joint[k] >= 0; k++) {
        if (maps[m].joint[k] == index) {
            return 1;
        }
    }
    return 0;
}

/* Cuts a tree down to what is kept and what leads there; its animations with it. 0: nothing of it is. */
/* A stage's animation also starts particles and sounds, and reads what its stage set up: only its joints are moved. */
static void tracks_keep(HSD_AnimJoint* a)
{
    HSD_AObjDesc* o = a != NULL ? DP(a->aobjdesc) : NULL;
    HSD_FObjDesc *f, *last = NULL;
    for (f = o != NULL ? DP(o->fobjdesc) : NULL; f != NULL; f = DP(f->next)) {
        if (f->type <= HSD_A_J_BRANCH) {
            last = f;
        } else if (last != NULL) {
            DISC_SET(last->next, DP(f->next));
        } else {
            DISC_SET(o->fobjdesc, DP(f->next));
        }
    }
}

static int cut(int m, HSD_Joint* j, HSD_AnimJoint* a, HSD_MatAnimJoint* mat, int* n)
{
    const int index = (*n)++;
    const int shapes = !(j->flags & (JOBJ_SPLINE | JOBJ_PTCL)) && !DISC_NULL(j->u.dobjdesc);
    int any = maps[m].whole, k;
    HSD_Joint *c, *last = NULL;
    HSD_AnimJoint *ac, *alast = NULL;
    HSD_MatAnimJoint *mc, *mlast = NULL;
    tracks_keep(a);
    if (keeps(m, index)) {
        any = 1;
        for (k = 0; k < KEPT; k++) {
            if (maps[m].joint[k] == index) {
                D.map[m].kept[k] = j;
            }
        }
        if (shapes) {
            const HSD_DObjDesc* o;
            for (o = DP(j->u.dobjdesc); o != NULL; o = DP(o->next)) {
                if (!DISC_NULL(o->mobjdesc)) {
                    hz_tlut_near(DP(DP(o->mobjdesc)->texdesc));
                }
            }
        }
    } else {
        if (shapes) {
            DISC_SET(j->u.dobjdesc, (HSD_DObjDesc*) NULL);
        }
        if (mat != NULL) {
            DISC_SET(mat->matanim, (HSD_MatAnim*) NULL);
        }
    }
    for (k = 0; m == M_I1 && k < 4; k++) {
        if (pulley_part[k] == index) {
            D.map[m].part[k] = j;
        }
    }
    if (j->flags & JOBJ_INSTANCE) {
        return any;
    }
    c = DP(j->child);
    ac = a != NULL ? DP(a->child) : NULL;
    mc = mat != NULL ? DP(mat->child) : NULL;
    while (c != NULL) {
        HSD_Joint* next = DP(c->next);
        HSD_AnimJoint* anext = ac != NULL ? DP(ac->next) : NULL;
        HSD_MatAnimJoint* mnext = mc != NULL ? DP(mc->next) : NULL;
        if (cut(m, c, ac, mc, n)) {
            any = 1;
            last = c;
            alast = ac;
            mlast = mc;
        } else {   /* out of the list */
            if (last != NULL) {
                DISC_SET(last->next, next);
            } else {
                DISC_SET(j->child, next);
            }
            if (alast != NULL) {
                DISC_SET(alast->next, anext);
            } else if (a != NULL) {
                DISC_SET(a->child, anext);
            }
            if (mlast != NULL) {
                DISC_SET(mlast->next, mnext);
            } else if (mat != NULL) {
                DISC_SET(mat->child, mnext);
            }
        }
        c = next;
        ac = anext;
        mc = mnext;
    }
    return any;
}

/* ---- Race to the Finish's wall and spikes, out of the stage's one mesh ---- */

static u32 vertex_size(const HSD_VtxDescList* a)   /* in its lists every place is a number, one or two bytes */
{
    u32 n = 0;
    for (; a->attr != GX_VA_NULL; a++) {
        n += a->attr_type == GX_INDEX16 ? 2 : a->attr_type == GX_INDEX8 || a->attr < GX_VA_POS ? 1 : 0xFFFF;
    }
    return n;
}

static f32 number(const HSD_VtxDescList* a, const u8* p, int i)
{
    if (a->comp_type == GX_F32) {
        const u32 v = (u32) p[4 * i] << 24 | (u32) p[4 * i + 1] << 16 | (u32) p[4 * i + 2] << 8 | p[4 * i + 3];
        f32 to;
        memcpy(&to, &v, 4);
        return to;
    }
    return (f32) (s16) (p[2 * i] << 8 | p[2 * i + 1]) / (f32) (1 << a->frac);
}

/* The strips, triangles and squares whose first corner isn't in the box are taken out of the list. */
static void box_keep(HSD_PObjDesc* g, const f32* box)
{
    for (; g != NULL; g = DP(g->next)) {
        const HSD_VtxDescList *list = DP(g->verts), *a;
        const u32 size = vertex_size(list);
        u8 *p = DP(g->display), *to = p, *end = p + g->n_display * 32;
        u32 at = 0;
        for (a = list; a->attr != GX_VA_POS; a++) {
            at += a->attr_type == GX_INDEX16 ? 2 : 1;
        }
        while (size < 0xFFFF && p < end && *p != 0) {
            const u32 n = (u32) (p[1] << 8 | p[2]), all = 3 + n * size, kind = *p & 0xF8;
            const u32 one = kind == GX_TRIANGLES ? 3 : kind == GX_QUADS ? 4 : n;
            u8* head = to;
            u32 i, kept = 0;
            for (i = 0; i + one <= n; i += one) {
                const u8 *from = p + 3 + i * size, *q = from + at;
                const u8* spot = (const u8*) DP(a->vertex) + (a->attr_type == GX_INDEX16 ? (u32) (q[0] << 8 | q[1]) : q[0]) * a->stride;
                const f32 x = number(a, spot, 0), y = number(a, spot, 1);
                if (x > box[0] && x < box[1] && y > box[2] && y < box[3]) {
                    if (kept == 0) {
                        memmove(head, p, 3);
                    }
                    memmove(head + 3 + kept * size, from, one * size);
                    kept += one;
                }
            }
            if (kept > 0) {
                head[1] = (u8) (kept >> 8);
                head[2] = (u8) kept;
                to = head + 3 + kept * size;
            }
            p += all;
        }
        memset(to, 0, (size_t) (end - to));
    }
}

static void race_cut(HSD_Joint* j)
{
    HSD_DObjDesc *all[64], *last = NULL;
    HSD_DObjDesc* o = DP(j->u.dobjdesc);
    int n = 0, k;
    for (; o != NULL && n < 64; o = DP(o->next)) {
        all[n++] = o;
    }
    for (k = 0; k < RACE_SHAPES; k++) {
        o = race_shape[k] < n ? all[race_shape[k]] : NULL;
        if (o == NULL) {
            continue;
        }
        if (k < RACE_WALL) {
            box_keep(DP(o->pobjdesc), race_box);
        }
        if (last == NULL) {
            DISC_SET(j->u.dobjdesc, o);
        } else {
            DISC_SET(last->next, o);
        }
        last = o;
    }
    if (last != NULL) {
        DISC_SET(last->next, (HSD_DObjDesc*) NULL);
    }
}

static void read(void)
{
    u32 used = 0;
    int i, n;
    D.state = -1;
    tlut_used = 0;
    if (!hz_cards_read(D.room, ROOM)) {
        return;
    }
    for (i = 0; i < FILES; i++) {
        const int entry = DVDConvertPathToEntrynum(lbFileGetFullName(file_name[i]));
        const u32 size = entry == -1 ? 0 : (u32) lbFile_8001634C(entry);
        if (size == 0 || used + OSRoundUp32B(size) > ROOM || !lbFile_ReadRange(file_name[i], 0, D.room + used, size) ||
            HSD_ArchiveParse(&D.file[i], D.room + used, size) == -1)
        {
            OSReport("hazard: %s could not be read (%d)\n", file_name[i], (int) size);
            return;
        }
        used += OSRoundUp32B(size);
    }
    for (i = 0; i < MAPS; i++) {
        Map* m = &D.map[i];
        UnkStageDat* head = HSD_ArchiveGetPublicAddress(&D.file[maps[i].file], "map_head");
        struct UnkStageDat_x8_t* e;
        if (maps[i].model == ITEM_OF_FILE) {
            DISC_PTR(struct GroundItemData)* list = HSD_ArchiveGetPublicAddress(&D.file[maps[i].file], "itemdata");
            const Article* a = list != NULL && !DISC_NULL(list[0]) ? DP(DP(list[0])->unk4) : NULL;
            if (a == NULL || DISC_NULL(a->x10_modelDesc)) {
                OSReport("hazard: %s has no item\n", file_name[maps[i].file]);
                return;
            }
            m->joint = DP(DP(a->x10_modelDesc)->x0_joint);
            m->anim = NULL;
            m->mat = NULL;
            n = 0;
            cut(i, m->joint, NULL, NULL, &n);
            continue;
        }
        if (head == NULL || head->unkC <= maps[i].model) {
            OSReport("hazard: %s has no model %d\n", file_name[maps[i].file], maps[i].model);
            return;
        }
        e = &DP(head->unk8)[maps[i].model];
        m->joint = DP(e->unk0);
        m->anim = DISC_NULL(e->unk4) ? NULL : DP(DP(e->unk4)[0]);
        m->mat = DISC_NULL(e->unk8) ? NULL : DP(DP(e->unk8)[0]);
        if (i == M_RACE) {
            race_cut(m->joint);
        }
        n = 0;
        cut(i, m->joint, m->anim, m->mat, &n);
    }
    D.map[M_FZ].anim = NULL;   /* the slick is hidden by it until it is spilled */
    D.map[M_FZ].mat = NULL;
    D.map[M_RACE].anim = NULL;
    D.map[M_RACE].mat = NULL;
    D.state = 1;
}

/* ---- a match's ---- */

typedef struct Mesh { HSD_DObj* d; s8 joint; } Mesh;
typedef struct Tree {
    HSD_JObj* root;
    Mesh mesh[MESHES];
    int meshes, moves;
} Tree;

static Tree tree[MAPS], item[HZ_STILL];
static HSD_JObj *pulley[4], *slick;
static HSD_LObj* lights;

static void walk(Tree* t, HSD_JObj* j, HSD_Joint* d, int m)
{
    for (; j != NULL && d != NULL; j = j->next, d = DP(d->next)) {
        int k, at = -1;
        for (k = 0; m >= 0 && k < KEPT; k++) {
            if (D.map[m].kept[k] == d) {
                at = maps[m].joint[k];
                if (m == M_FZ && at == 18) {
                    slick = j;
                }
            }
        }
        for (k = 0; m == M_I1 && k < 4; k++) {
            if (D.map[m].part[k] == d) {
                pulley[k] = j;
            }
        }
        if (union_type_dobj(j)) {
            HSD_DObj* o;
            int nth = 0;
            for (o = j->u.dobj; o != NULL; o = o->next, nth++) {
                if (t->meshes < MESHES) {
                    t->mesh[t->meshes].d = o;
                    t->mesh[t->meshes++].joint = (s8) (m == M_RACE ? 1 + (nth >= RACE_WALL) : at);
                }
            }
        }
        if (!(j->flags & JOBJ_INSTANCE)) {
            walk(t, j->child, DP(d->child), m);
        }
    }
}

static HSD_Joint* item_joint(int kind)
{
    const Article* a = kind >= It_Kind_Kuriboh ? DP(it_804D6D38[kind - It_Kind_Kuriboh]) : DP(it_804D6D24[kind]);
    return a == NULL || DISC_NULL(a->x10_modelDesc) ? NULL : DP(DP(a->x10_modelDesc)->x0_joint);
}

static f32 item_size(int kind)   /* as large as the game makes it */
{
    const Article* a = kind >= It_Kind_Kuriboh ? DP(it_804D6D38[kind - It_Kind_Kuriboh]) : DP(it_804D6D24[kind]);
    return a == NULL || DISC_NULL(a->x0_common_attr) ? 1.0F : DP(a->x0_common_attr)->x60_scale;
}

HSD_LObj* hz_lights(void)   /* the light the game gives fighters where there is no stage */
{
    if (lights == NULL) {
        void* const stage_lights = stage_info.map_plit;
        stage_info.map_plit = NULL;
        lights = lb_80011AC4(Ground_801C49B4());
        stage_info.map_plit = stage_lights;
    }
    return lights;
}

void hz_models_load(void)
{
    int i;
    memset(tree, 0, sizeof tree);
    memset(item, 0, sizeof item);
    memset(pulley, 0, sizeof pulley);
    lights = NULL;
    slick = NULL;
    if (D.state == 0) {
        read();
    }
    for (i = 0; i < MAPS && D.state == 1; i++) {
        const Map* m = &D.map[i];
        tree[i].root = HSD_JObjLoadJoint(m->joint);
        walk(&tree[i], tree[i].root, m->joint, i);
        if (m->anim != NULL || m->mat != NULL) {
            HSD_JObjAddAnimAll(tree[i].root, m->anim, m->mat, NULL);
            HSD_JObjReqAnimAll(tree[i].root, 0.0F);
            HSD_JObjAnimAll(tree[i].root);
            tree[i].moves = maps[i].moves;
            if (!tree[i].moves) {
                HSD_JObjRemoveAnimAll(tree[i].root);
            }
        }
        if (maps[i].moves == 0 || i == M_CARPET) {   /* what a stage only shows at times */
            HSD_JObjClearFlagsAll(tree[i].root, JOBJ_HIDDEN);
        }
        if (i == M_FZ || i == M_TOOLS) {   /* black on a dark stage: the shadow becomes a light rim */
            int k;
            for (k = 0; k < tree[i].meshes; k++) {
                if (i == M_FZ ? tree[i].mesh[k].joint == 18 : tree[i].mesh[k].d->mobj->mat->alpha < 0.5F) {
                    HSD_Material* mat = tree[i].mesh[k].d->mobj->mat;
                    static const GXColor rim = { 150, 120, 200, 255 };
                    mat->diffuse = mat->ambient = rim;
                    mat->alpha = 1.0F;
                }
            }
            if (i == M_FZ && slick != NULL) {
                Vec3 at = { 0.0F, -28.914783F, -1.4F }, size = { 1.05F, 1.16F, 1.0F };
                HSD_JObjSetTranslate(slick, &at);
                HSD_JObjSetScale(slick, &size);
            }
        }
    }
    for (i = 0; i < HZ_STILL; i++) {
        HSD_Joint* d = own[i].from >= ITEM ? item_joint(own[i].from - ITEM) : NULL;
        if (d != NULL) {
            item[i].root = HSD_JObjLoadJoint(d);
            walk(&item[i], item[i].root, d, -1);
            HSD_JObjClearFlagsAll(item[i].root, JOBJ_HIDDEN);
        }
    }
    hz_lights();
    hz_wire_load();
    hz_cards_load();
}

/* ---- a model where a piece is ---- */

static void turn_x(Mtx m, f32 a) { MTXRotRad(m, 'x', a); }

/* From the piece's own middle to the view's. */
static void place(Mtx to, f32 x, f32 y, int dir, f32 turn, f32 size)
{
    Mtx v, m;
    HSD_CObjGetViewingMtx(HSD_CObjGetCurrent(), v);
    PSMTXTrans(m, x, y, 0.0F);
    PSMTXConcat(v, m, to);
    PSMTXScale(m, size, size, size);
    PSMTXConcat(to, m, to);
    if (turn != 0.0F) {
        MTXRotRad(m, 'z', turn);
        PSMTXConcat(to, m, to);
    }
    if (dir < 0) {
        MTXRotRad(m, 'y', 3.14159265F);
        PSMTXConcat(to, m, to);
    }
}

f32 hz_alpha = 1.0F;
extern float mu_alpha_scale;
static const HSD_PEDesc blended = { 1 << 0 | 1 << 3 | 1 << 4, 0, 0, 0, GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA,
                                    GX_LO_SET, GX_LEQUAL, GX_ALWAYS, GX_AOP_AND, GX_ALWAYS };

static void seen_through(Tree* t, HSD_PEDesc* pe)   /* its solid materials, while a card fades (mu_tennis_fighter.c); NULL: again as they were */
{
    int i;
    for (i = 0; i < t->meshes; i++) {
        HSD_MObj* o = t->mesh[i].d->mobj;
        if (o != NULL && !(o->rendermode & RENDER_XLU) && (o->pe == NULL || o->pe == &blended)) {
            o->pe = pe;
        }
    }
}

static u8 lit(u8 c, f32 by)
{
    const f32 v = (f32) c * by;
    return v > 255.0F ? 255 : (u8) v;
}

static void tree_draw(Tree* t, const Own* o, Mtx at, const f32* tint)
{
    GXColor was[MESHES][2];
    const f32 size = o->size[0] == 0.0F ? item_size(o->from - ITEM) : 1.0F;
    Mtx to, m;
    int i;
    if (t->root == NULL) {
        return;
    }
    PSMTXTrans(m, -o->mid[0] * size, -o->mid[1] * size, -o->mid[2] * size);
    PSMTXConcat(at, m, to);
    if (o->turn[2] != 0.0F) {
        MTXRotRad(m, 'z', o->turn[2]);
        PSMTXConcat(to, m, to);
    }
    if (o->turn[1] != 0.0F) {
        MTXRotRad(m, 'y', o->turn[1]);
        PSMTXConcat(to, m, to);
    }
    if (o->turn[0] != 0.0F) {
        turn_x(m, o->turn[0]);
        PSMTXConcat(to, m, to);
    }
    PSMTXScale(m, o->size[0] == 0.0F ? size : o->size[0], o->size[0] == 0.0F ? size : o->size[1], o->size[0] == 0.0F ? size : o->size[2]);
    PSMTXConcat(to, m, to);
    for (i = 0; i < t->meshes; i++) {
        HSD_DObj* d = t->mesh[i].d;
        if (o->from < ITEM && maps[o->from].joint[0] >= 0) {
            if (o->joint[0] < 0 || t->mesh[i].joint == o->joint[0] || (o->joint[1] >= 0 && t->mesh[i].joint == o->joint[1])) {
                d->flags &= ~DOBJ_HIDDEN;
            } else {
                d->flags |= DOBJ_HIDDEN;
            }
        }
        if (tint != NULL && d->mobj != NULL && d->mobj->mat != NULL) {
            HSD_Material* mat = d->mobj->mat;
            was[i][0] = mat->diffuse;
            was[i][1] = mat->ambient;
            mat->diffuse.r = lit(mat->diffuse.r, tint[0]);
            mat->diffuse.g = lit(mat->diffuse.g, tint[1]);
            mat->diffuse.b = lit(mat->diffuse.b, tint[2]);
            mat->ambient.r = lit(mat->ambient.r, tint[0]);
            mat->ambient.g = lit(mat->ambient.g, tint[1]);
            mat->ambient.b = lit(mat->ambient.b, tint[2]);
        }
    }
    if (hz_alpha < 0.998F) {
        seen_through(t, (HSD_PEDesc*) &blended);
        mu_alpha_scale = hz_alpha;
        HSD_JObjDispAll(t->root, to, 7, 0);
        mu_alpha_scale = 1.0F;
        seen_through(t, NULL);
    } else {
        HSD_JObjDispAll(t->root, to, 7, 0);
    }
    for (i = 0; i < t->meshes && tint != NULL; i++) {
        HSD_DObj* d = t->mesh[i].d;
        if (d->mobj != NULL && d->mobj->mat != NULL) {
            d->mobj->mat->diffuse = was[i][0];
            d->mobj->mat->ambient = was[i][1];
        }
    }
}

/* Keys of a stage's animation: at a frame, what lies between them. */
typedef struct Key { f32 at, v; } Key;
static f32 keyed(const Key* k, int n, f32 f)
{
    int i;
    for (i = 0; i < n - 1; i++) {
        if (f < k[i + 1].at) {
            return k[i].v + (k[i + 1].v - k[i].v) * (f - k[i].at) / (k[i + 1].at - k[i].at);
        }
    }
    return k[n - 1].v;
}

/* Kongo Jungle N64's barrel as someone lands in it and as it shoots them out (GrOk.dat, map 1, animations 1 and 2). */
static void n64_shape(const HzPiece* q, Mtx at)
{
    static const Key in_y[] = { { 0, 0 }, { 3, -7 }, { 6, 4.5F }, { 9, -3 }, { 12, 1.2F }, { 14, -0.8F }, { 16, 0 } };
    static const Key in_w[] = { { 0, 1 }, { 3, 1.08F }, { 6, 1 } }, in_h[] = { { 0, 1 }, { 3, 0.87F }, { 6, 1 } };
    static const Key out_y[] = { { 0, 0 }, { 6.9F, 0 }, { 7, -11 }, { 12, 15 }, { 16, -5.8F }, { 21, 4.5F }, { 24, -2.5F }, { 27, 0 } };
    static const Key out_w[] = { { 0, 0.94F }, { 3, 1 },      { 7, 2.1F },   { 8, 0.7F }, { 12, 1.2F },
                                 { 15, 0.84F }, { 17, 1.5F }, { 20, 1.03F }, { 23, 1 } };
    static const Key out_h[] = { { 0, 1.01F }, { 3, 1 }, { 7, 0.81F }, { 12, 1.7F }, { 15, 0.9F }, { 20, 1.12F }, { 23, 1 } };
    const f32 out = q->fire > 0 ? (f32) (12 - q->fire) : q->hold < -14 && q->hold >= -30 ? (f32) (42 + q->hold) : 99.0F;
    f32 y = 0.0F, w = 1.0F, h = 1.0F;
    Mtx m;
#define AT(k, f) keyed(k, (int) (sizeof k / sizeof k[0]), f)
    if (out < 27.0F) {
        y = AT(out_y, out);
        w = AT(out_w, out);
        h = AT(out_h, out);
    } else if (q->hold > 0 && q->hold < 16) {
        y = AT(in_y, (f32) q->hold);
        w = AT(in_w, (f32) q->hold);
        h = AT(in_h, (f32) q->hold);
    }
    PSMTXTrans(m, 0.0F, y, 0.0F);
    PSMTXConcat(at, m, at);
    PSMTXScale(m, w, h, 1.0F);
    PSMTXConcat(at, m, at);
    if (out < 27.0F) {
        MTXRotRad(m, 'z', 6.2831853F * out / 27.0F);
        PSMTXConcat(at, m, at);
    }
}

static void tree_frame(Tree* t, f32 frame)
{
    if (t->moves > 0 && t->root != NULL) {
        HSD_JObjReqAnimAll(t->root, frame);
        HSD_JObjAnimAll(t->root);
    }
}

void hz_model_draw(int kind, f32 x, f32 y, int dir, int turn, int weak, f32 size, f32 frame, const f32* tint, const HzPiece* live)
{
    static const f32 flash[3] = { 2.0F, 0.7F, 0.6F };
    const int runs = live != NULL && hz_live > 0;
    Own o = own[kind < HZ_STILL ? kind : 0];
    f32 around = (f32) turn * 0.017453292F;
    Tree* t;
    Mtx at;
    if (kind == HZ_KLAP) {   /* its way is in its animation: 177 is the middle of the leap */
        const int f = runs ? hz_klap_frame() : -1;
        frame = f < 0 ? 177.0F : (f32) f;
        if (runs) {
            x = live->x;
            y = live->y;
        }
    }
    if ((kind == HZ_TILT || kind == HZ_N64 || kind == HZ_TOOLS) && runs) {
        around = live->tip;
    }
    if (kind == HZ_BILL && runs) {
        if (live->way == BILL_BLAST) {
            place(at, x, y, 1, 0.0F, size);
            tree_frame(&tree[M_BLAST], (f32) live->t);
            tree_draw(&tree[M_BLAST], &blast, at, NULL);
            return;
        }
        if (live->way == BILL_DRILL) {   /* it shakes as it digs */
            x += (live->t & 2 ? 0.7F : -0.7F) * cosf(around);
            y += (live->t & 2 ? 0.7F : -0.7F) * sinf(around);
        } else if (live->way == BILL_FLASH && live->t >> 2 & 1) {
            tint = flash;
        }
    }
    if (kind == HZ_DONUT && runs && live->way == DONUT_SHAKE) {
        x += (f32) (live->t >> 1 & 1) * 1.32F - 0.66F;
    }
    place(at, x, y, dir, around, size);
    if (kind >= HZ_STILL) {
        hz_wire_draw(kind - HZ_STILL, weak, at, tint);
        return;
    }
    if (kind == HZ_SPIN && live != NULL && live->away) {   /* turning over: 13 times */
        Mtx m;
        turn_x(m, (f32) live->t * 0.25210F);
        PSMTXConcat(at, m, at);
    }
    if (kind == HZ_N64 && runs) {
        n64_shape(live, at);
    }
    if ((kind == HZ_SHOCK || kind == HZ_SQUARE) && hz_age & 1) {   /* two colours, every other frame, as there */
        o.joint[0] = kind == HZ_SHOCK ? 14 : 17;
    }
    if (kind == HZ_TOOLS) {
        static const s8 part[5] = { 2, 3, 4, 1, 5 };   /* screwdriver, hammer, pliers, bucket, wrench */
        o.joint[0] = part[runs ? live->fire : ((int) frame / 30) % 5];
    }
    t = o.from >= ITEM ? &item[kind] : &tree[o.from];
    if (t->root == NULL) {
        return;
    }
    if (kind == HZ_CARPET) {
        frame = fmodf(frame, 60.0F);
    }
    tree_frame(t, frame);
    if (kind == HZ_PULLEY && pulley[0] != NULL) {
        const f32 v = runs ? live->dy / 0.85F : 0.0F, fall = runs && live->way ? live->v / 0.85F : 0.0F;
        const f32 to[4][2] = { { -65.0F, 105.0F }, { 65.0F, 105.0F }, { 65.0F, 60.0F - v - fall }, { -65.0F, 60.0F + v - fall } };
        int i;
        for (i = 0; i < 4; i++) {
            if (pulley[i] != NULL) {
                HSD_JObjSetTranslateX(pulley[i], to[i][0]);
                HSD_JObjSetTranslateY(pulley[i], to[i][1]);
            }
        }
    }
    tree_draw(t, &o, at, tint);
}

/* ---- plain colours, for the shots and what is drawn round a piece ---- */

static Mtx paint_view;

void hz_paint_begin(int add)
{
    HSD_CObjGetViewingMtx(HSD_CObjGetCurrent(), paint_view);
    GXLoadPosMtxImm(paint_view, GX_PNMTX0);
    GXSetCurrentMtx(GX_PNMTX0);
    HSD_StateSetNumChans(1);
    GXSetChanCtrl(GX_COLOR0A0, GX_FALSE, GX_SRC_REG, GX_SRC_VTX, 0, GX_DF_NONE, GX_AF_NONE);
    GXSetCullMode(GX_CULL_NONE);
    GXSetNumTexGens(0);
    GXSetNumTevStages(1);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR0A0);
    GXSetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetVtxDesc(GX_VA_CLR0, GX_DIRECT);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
    GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, add ? GX_BL_ONE : GX_BL_INVSRCALPHA, GX_LO_CLEAR);
    GXSetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
    GXSetColorUpdate(GX_ENABLE);
    GXSetAlphaUpdate(GX_DISABLE);
}

void hz_paint_end(void)
{
    HSD_StateInvalidate(-1);
}

static u8 byte(f32 v) { return v <= 0.0F ? 0 : v >= 1.0F ? 255 : (u8) (v * 255.0F + 0.5F); }

void hz_paint_quad(const f32 (*p)[2], f32 z, const f32* c, f32 a)
{
    int i;
    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    for (i = 0; i < 4; i++) {
        GXPosition3f32(p[i][0], p[i][1], z);
        GXColor4u8(byte(c[0]), byte(c[1]), byte(c[2]), byte(a));
    }
    GXEnd();
}

void hz_paint_line(f32 x0, f32 y0, f32 x1, f32 y1, f32 wide, f32 z, const f32* c, f32 a)
{
    const f32 dx = x1 - x0, dy = y1 - y0, n = sqrtf(dx * dx + dy * dy);
    const f32 ox = n > 0.0F ? -dy / n * wide * 0.5F : 0.0F, oy = n > 0.0F ? dx / n * wide * 0.5F : 0.0F;
    const f32 p[4][2] = { { x0 + ox, y0 + oy }, { x1 + ox, y1 + oy }, { x1 - ox, y1 - oy }, { x0 - ox, y0 - oy } };
    hz_paint_quad(p, z, c, a);
}

/* ---- the pieces in the stage ---- */

static void piece_draw(int i, int old, int aimed)
{
    static const f32 goes[3] = { 1.7F, 0.55F, 0.55F }, hit[3] = { 1.9F, 0.6F, 0.6F };
    const HzPiece* q = &hz_piece[i];
    const f32 n = (f32) hz_age - q->grow_at, u = n < 8.0F ? (n + 4.0F) / 12.0F : 1.0F;
    const f32 size = 0.6F + 0.4F * (1.0F - (1.0F - u) * (1.0F - u) * (1.0F - u)), seen = hz_seen(q);
    if (!q->on || (seen <= 0.004F && !(q->kind == HZ_BILL && q->way == BILL_BLAST))) {
        return;
    }
    if (seen > 0.004F) {
        hz_alpha = seen;
    }
    hz_model_draw(q->kind, q->x + q->dx, q->y + (q->kind == HZ_PULLEY ? 0.0F : q->dy), q->dir, q->turn, q->weak, size, n,
                  old ? goes : aimed ? hit : NULL, q);
    hz_alpha = 1.0F;
}

static void world_draw(HSD_GObj* gobj, intptr_t pass)
{
    int i, k, old = -1, aimed = 0;
    (void) gobj;
    /* The camera draws this link several times (fn_800301D0): last before the fighters, and next once they are drawn. */
    if (Camera_8003108C() != 0 || pass < 1 || pass > 2) {
        return;
    }
    if (pass == 1) {
        hz_wire_step();
    }
    for (k = 0; k < hz_pickers; k++) {
        if (hz_picker[k].state == HZS_PLACE) {
            if (hz_picker[k].piece != HZ_ERASER) {
                old = hz_oldest();
            } else if (hz_picker[k].over >= 0) {
                aimed |= 1 << hz_picker[k].over;
            }
        }
    }
    if (old >= 0 && hz_age % 24 >= 12) {
        old = -1;
    }
    for (i = 0; i < HZ_SLOTS; i++) {   /* the stills are seen through: after what is behind them */
        if (hz_piece[i].on && (hz_kind[hz_piece[i].kind].cat == HZC_FIGHTER) == (pass == 2)) {
            piece_draw(i, i == old, aimed >> i & 1);
        }
    }
    if (pass == 2) {
        hz_places_draw();
    }
}

void hz_look_make(void)
{
    HSD_GObj* gobj = GObj_Create(3, 5, 0);
    GObj_SetupGXLink(gobj, world_draw, 3, 0);
}
