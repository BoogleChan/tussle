/* The fighters in the online settings' pictures of a match: costumes off the disc, posed with the disc's own animations.
 *
 * - The files come while the menu runs: a batch of reads goes into a buffer of ours, never into the scene's memory (a scene may
 *   end while the disc is still turning), and is made into models once it is all there. Until then a picture is without them.
 * - Not fighters of the game's: plain models posed from a frame alone, as mu_tennis_fighter.c does it, whose way of posing
 *   this is. Here nobody holds or draws a weapon, so their scripts aren't read.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include <math.h>
#include <string.h>
#include <dolphin/dvd.h>
#include <dolphin/gx.h>
#include <dolphin/mtx.h>
#include <dolphin/os.h>
#include <melee/ft/fighter.h>
#include <melee/ft/ftparts.h>
#include <melee/ft/types.h>
#include <melee/gr/ground.h>
#include <melee/gr/types.h>
#include <melee/lb/lb_00B0.h>
#include <melee/lb/lb_0192.h>
#include <melee/lb/lbanim.h>
#include <melee/lb/lbfile.h>
#include <melee/lb/lbspdisplay.h>
#include <sysdolphin/baselib/archive.h>
#include <sysdolphin/baselib/class.h>
#include <sysdolphin/baselib/cobj.h>
#include <sysdolphin/baselib/devcom.h>
#include <sysdolphin/baselib/displayfunc.h>
#include <sysdolphin/baselib/dobj.h>
#include <sysdolphin/baselib/fobj.h>
#include <sysdolphin/baselib/fog.h>
#include <sysdolphin/baselib/gobj.h>
#include <sysdolphin/baselib/jobj.h>
#include <sysdolphin/baselib/lobj.h>
#include <sysdolphin/baselib/memory.h>
#include <sysdolphin/baselib/state.h>
#include <mu_native.h>
#include <mu_work.h>
#include "mu_menu_kit.h"
#include "mu_online_settings.h"

enum { PARTS_MAX = 11, JOBS = 8, ROOM = 0x200000 };
enum { NONE, READING, THERE, MADE, FAILED };

typedef struct {
    int state;
    u8* data;
    u32 size;
    HSD_Archive archive;
} File;

/* Whose data and animations: Fox and Marth. */
enum { FOX, MARTH, SETS };
static const struct { const char *data, *root, *moves; s8 index[OF_MOVES]; s8 part1; } sets[SETS] = {
    { "PlFx.dat", "ftDataFox", "PlFxAJ.dat", { 2, 46 }, -1 },   /* Wait1, Attack11 */
    { "PlMs.dat", "ftDataMars", "PlMsAJ.dat", { 2, -1 }, 0 },
};
static const struct { const char *model, *root; u8 set; } costumes[OF_COUNT] = {
    { "PlFxNr.dat", "PlyFox5K_Share_joint", FOX },
    { "PlFxLa.dat", "PlyFox5KLa_Share_joint", FOX },
    { "PlMsNr.dat", "PlyMars5K_Share_joint", MARTH },
};

typedef struct {
    File data, move[OF_MOVES];
    ftData* ft;
    FigaTree* tree[OF_MOVES];
} Set;

typedef struct {
    File model;
    HSD_JObj* root;
    int joints, dobjs;
    HSD_JObj** joint;              /* depth first, as the animations count them */
    HSD_Joint** rest;
    HSD_DObj** dobj;               /* in the order the part lists count them */
    int move;                      /* how it stands now */
    f32 frame;
} Actor;

/* What the disc is asked for. It writes here whatever becomes of the menu. */
static struct {
    _Alignas(32) u8 room[ROOM];
    struct { File* to; u32 at, size; } job[JOBS];
    int jobs;
    u32 used;
    volatile int left, bad;
}* r_at;   /* outside the library: mu_work.h */
#define R (*r_at)

static struct {
    Set set[SETS];
    Actor actor[OF_COUNT];
    HSD_CObj *cobj, *page;
    HSD_LObj* lights;
} S;

MU_WORK(online_stage, r_at)
MU_EXCLUSIONS(online_stage, MU_EXCLUDE(r_at), MU_EXCLUDE(S))

/* ---- the disc ---- */

static void read_done(int request, uintptr_t args, void* buffer, bool cancelled)
{
    (void) request;
    (void) args;
    (void) buffer;
    R.bad |= cancelled;
    R.left--;
}

static void want(File* to, const char* name, u32 from, u32 size)   /* a file, or `size` bytes of it from `from` */
{
    int entry;
    if (to->state != NONE || R.jobs >= JOBS) {
        return;
    }
    entry = DVDConvertPathToEntrynum(lbFileGetFullName(name));
    if (entry != -1 && size == 0) {
        size = (u32) lbFile_8001634C(entry);
    }
    if (entry == -1 || size == 0 || from % 32 != 0 || OSRoundUp32B(size) > ROOM) {
        OSReport("online settings: %s can't be read\n", name);
        to->state = FAILED;
        return;
    }
    if (R.used + OSRoundUp32B(size) > ROOM) {
        return;   /* when the ones before are through */
    }
    to->state = READING;
    to->size = size;
    R.job[R.jobs].to = to;
    R.job[R.jobs].at = R.used;
    R.job[R.jobs].size = size;
    R.jobs++;
    R.left++;
    HSD_DevComRequest(entry, from, (uintptr_t) &R.room[R.used], OSRoundUp32B(size), 0x21, 1, read_done, 0);
    R.used += OSRoundUp32B(size);
}

static void reads_through(void)
{
    int i;
    if (R.jobs == 0 || R.left > 0) {
        return;
    }
    for (i = 0; i < R.jobs; i++) {
        File* f = R.job[i].to;
        if (f == NULL) {   /* nobody waits for it any more */
            continue;
        }
        f->data = R.bad ? NULL : HSD_MemAlloc(OSRoundUp32B(f->size));
        if (f->data == NULL) {
            f->state = FAILED;
            continue;
        }
        memcpy(f->data, &R.room[R.job[i].at], R.job[i].size);
        f->state = THERE;
    }
    R.jobs = R.bad = 0;
    R.used = 0;
}

static void file_free(File* f)
{
    if (f->data != NULL) {
        HSD_Free(f->data);
    }
    memset(f, 0, sizeof *f);
}

static int parsed(File* f)   /* 1 the moment it has come and is an archive */
{
    if (f->state != THERE) {
        return 0;
    }
    f->state = HSD_ArchiveParse(&f->archive, f->data, f->size) == -1 ? FAILED : MADE;
    return f->state == MADE;
}

static f32 float_at(const u8* p)
{
    union { u32 u; f32 f; } v;
    v.u = (u32) p[0] << 24 | (u32) p[1] << 16 | (u32) p[2] << 8 | p[3];
    return v.f;
}

/* ---- a model ---- */

static void walk(Actor* m, HSD_JObj* j, HSD_Joint* d, int fill)
{
    for (; j != NULL && d != NULL; j = j->next, d = DP(d->next)) {
        if (fill) {
            m->joint[m->joints] = j;
            m->rest[m->joints] = d;
        }
        m->joints++;
        if (union_type_dobj(j)) {
            HSD_DObj* o;
            for (o = j->u.dobj; o != NULL; o = o->next, m->dobjs++) {
                if (fill) {
                    m->dobj[m->dobjs] = o;
                }
            }
        }
        if (!(j->flags & JOBJ_INSTANCE)) {
            walk(m, j->child, DP(d->child), fill);
        }
    }
}

static void list_set(Actor* m, FtPartsVisLookup* list, int parts, const s8* wanted)   /* NULL: none of it */
{
    int i, g, k;
    for (i = 0; list != NULL && i < parts; i++) {
        for (g = 0; g < list[i].x0; g++) {
            TempS* group = &DP(list[i].x4)[g];
            const u8* at = DP(group->x4);
            for (k = 0; k < group->x0; k++) {
                if (at[k] >= m->dobjs) {
                    continue;
                }
                if (wanted == NULL || wanted[i] != g) {
                    m->dobj[at[k]]->flags |= DOBJ_HIDDEN;
                } else {
                    m->dobj[at[k]]->flags &= ~DOBJ_HIDDEN;
                }
            }
        }
    }
}

static void actor_make(int who)
{
    Actor* m = &S.actor[who];
    const Set* own = &S.set[costumes[who].set];
    HSD_Joint* joint = HSD_ArchiveGetPublicAddress(&m->model.archive, costumes[who].root);
    s8 part[PARTS_MAX];
    FtPartsDesc* desc;
    FtPartsVisRow* rows;
    int parts;
    f32 scale;
    if (joint == NULL) {
        OSReport("online settings: %s isn't the file expected\n", costumes[who].model);
        m->model.state = FAILED;
        return;
    }
    m->root = HSD_JObjLoadJoint(joint);
    walk(m, m->root, joint, 0);
    m->joint = HSD_MemAlloc(sizeof(void*) * m->joints);
    m->rest = HSD_MemAlloc(sizeof(void*) * m->joints);
    m->dobj = HSD_MemAlloc(sizeof(void*) * m->dobjs + 8);
    m->joints = m->dobjs = 0;
    walk(m, m->root, joint, 1);
    desc = &DP(own->ft->x8)->x0;
    rows = DP(desc->vis_table);
    parts = desc->model_num > PARTS_MAX ? PARTS_MAX : (int) desc->model_num;
    list_set(m, DP(rows[0][1]), parts, NULL);   /* low detail's, never shown */
    list_set(m, DP(rows[0][3]), parts, NULL);
    memset(part, -1, sizeof part);
    part[0] = 0;
    part[1] = sets[costumes[who].set].part1;
    list_set(m, DP(rows[0][0]), parts, part);
    scale = float_at((const u8*) DP(own->ft->x0) + 0x8C);
    HSD_JObjSetScaleX(m->root, scale);
    HSD_JObjSetScaleY(m->root, scale);
    HSD_JObjSetScaleZ(m->root, scale);
    m->move = -1;
}

/* ---- opened, every frame, shut ---- */

void os_stage_open(void)
{
    void* const stage_lights = stage_info.map_plit;
    int i;
    for (i = 0; i < R.jobs; i++) {
        R.job[i].to = NULL;   /* one still turning goes on into our buffer, for nobody */
    }
    memset(&S, 0, sizeof S);
    S.cobj = HSD_CObjAlloc();
    stage_info.map_plit = NULL;   /* the lights the game gives fighters where there is no stage */
    S.lights = lb_80011AC4(Ground_801C49B4());
    stage_info.map_plit = stage_lights;
}

void os_stage_close(void)
{
    int i, k;
    for (i = 0; i < R.jobs; i++) {
        R.job[i].to = NULL;
    }
    for (i = 0; i < OF_COUNT; i++) {
        Actor* m = &S.actor[i];
        if (m->root != NULL) {
            HSD_JObjRemoveAll(m->root);
            HSD_Free(m->joint);
            HSD_Free(m->rest);
            HSD_Free(m->dobj);
        }
        file_free(&m->model);
    }
    for (i = 0; i < SETS; i++) {
        for (k = 0; k < OF_MOVES; k++) {
            file_free(&S.set[i].move[k]);
        }
        file_free(&S.set[i].data);
    }
    if (S.cobj != NULL) {
        hsdDelete(S.cobj);
    }
    if (S.lights != NULL) {
        HSD_LObjRemoveAll(S.lights);
    }
    memset(&S, 0, sizeof S);
}

void os_stage_step(void)
{
    int i, k;
    if (S.cobj == NULL) {
        return;
    }
    reads_through();
    for (i = 0; i < SETS; i++) {
        Set* s = &S.set[i];
        want(&s->data, sets[i].data, 0, 0);
        if (parsed(&s->data)) {
            s->ft = HSD_ArchiveGetPublicAddress(&s->data.archive, sets[i].root);
        }
        for (k = 0; k < OF_MOVES && s->ft != NULL; k++) {
            Fighter_WaitAnimData* a = (Fighter_WaitAnimData*) DP(s->ft->xC) + sets[i].index[k];
            if (sets[i].index[k] < 0) {
                continue;
            }
            want(&s->move[k], sets[i].moves, (u32) a->x4, (u32) a->x8);
            if (parsed(&s->move[k])) {
                s->tree[k] = HSD_ArchiveGetPublicAddress(&s->move[k].archive, DP(a->x0));
            }
        }
    }
    for (i = 0; i < OF_COUNT; i++) {
        want(&S.actor[i].model, costumes[i].model, 0, 0);
        if (S.set[costumes[i].set].ft != NULL && parsed(&S.actor[i].model)) {
            actor_make(i);
        }
    }
}

f32 os_length(int who, int move)
{
    const FigaTree* t = S.set[costumes[who].set].tree[move];
    return t != NULL && S.actor[who].root != NULL ? t->frames : 0.0f;
}

/* ---- the pose (mu_tennis_fighter.c) ---- */

static void pose_set(Actor* m, const FigaTree* tree, f32 frame)
{
    const s8* nodes = DP(tree->nodes);
    FigaTrack* track = DP(tree->tracks);
    int i, k;
    for (i = 1; i < m->joints; i++) {
        lb_8000B4FC(m->joint[i], m->rest[i]);
    }
    for (i = 0; nodes[i] >= 0 && i < m->joints; i++) {
        if (nodes[i] > 0) {
            if (tree->type & 1) {
                HSD_JObjSetFlags(m->joint[i], JOBJ_CLASSICAL_SCALE);
            } else {
                HSD_JObjClearFlags(m->joint[i], JOBJ_CLASSICAL_SCALE);
            }
        }
        for (k = 0; k < nodes[i]; k++, track++) {
            HSD_FObj f;
            if (i == 0 || (i == 1 && track->obj_type == HSD_A_J_TRAZ)) {
                continue;   /* where it stands is the picture's */
            }
            memset(&f, 0, sizeof f);
            f.ad_head = DP(track->ad_head);
            f.length = track->length;
            f.startframe = track->startframe;
            f.obj_type = track->obj_type;
            f.frac_value = track->frac_value;
            f.frac_slope = track->frac_slope;
            HSD_FObjReqAnimAll(&f, frame);
            HSD_FObjInterpretAnimAll(&f, m->joint[i], JObjUpdateFunc, 0.0f);
        }
    }
    HSD_JObjSetMtxDirty(m->root);
}

/* ---- the picture's camera: a pixel of the 640 by 480 is a unit ---- */

static void again(s8 kind)   /* the page's own lights and fog, as its scene set them */
{
    int i;
    for (i = 0; i <= HSD_GObjLibInitData.gx_link_max; i++) {
        HSD_GObj* g;
        for (g = HSD_GObjGXLinkHead[i]; g != NULL; g = g->next_gx) {
            if ((s8) g->obj_kind == kind && g->render_cb != NULL) {
                g->render_cb(g, 0);
            }
        }
    }
}

static void depth_clear(void)   /* this rectangle's: nothing before or after it is cut by it */
{
    const f32 half = 3000.0f, z = -1500.0f;
    mk_flat(MK_SHAPES, 0.0f);
    GXSetColorUpdate(GX_DISABLE);
    HSD_StateSetZMode(GX_TRUE, GX_ALWAYS, GX_TRUE);
    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    GXPosition3f32(-half, half, z); GXColor4u8(0, 0, 0, 255);
    GXPosition3f32(half, half, z); GXColor4u8(0, 0, 0, 255);
    GXPosition3f32(half, -half, z); GXColor4u8(0, 0, 0, 255);
    GXPosition3f32(-half, -half, z); GXColor4u8(0, 0, 0, 255);
    GXEnd();
    GXSetColorUpdate(GX_ENABLE);
    mk_models();
}

int os_stage_begin(const f32* whole, const f32* seen)
{
    static Vec3 at = { 0.0f, 0.0f, 0.0f }, eye = { 0.0f, 0.0f, 240.0f / 0.2216947f };   /* tan 12.5 */
    HSD_RectF32 view;
    if (S.cobj == NULL || seen[2] - seen[0] < 1.0f || seen[3] - seen[1] < 1.0f) {
        return 0;
    }
    S.page = HSD_CObjGetCurrent();
    mk_models();
    HSD_CObjEndCurrent();
    HSD_CObjSetEyePosition(S.cobj, &eye);
    HSD_CObjSetInterest(S.cobj, &at);
    HSD_CObjSetNear(S.cobj, 400.0f);
    HSD_CObjSetFar(S.cobj, 2600.0f);
    HSD_CObjSetPerspective(S.cobj, 25.0f, 4.0f / 3.0f);
    view.xmin = whole[0];
    view.ymin = whole[1];
    view.xmax = whole[2];
    view.ymax = whole[3];
    HSD_CObjSetViewportf(S.cobj, &view);
    HSD_CObjSetScissorx4(S.cobj, (u16) (seen[0] + 0.5f), (u16) (seen[2] + 0.5f), (u16) (seen[1] + 0.5f), (u16) (seen[3] + 0.5f));
    if (!HSD_CObjSetCurrent(S.cobj)) {
        HSD_CObjSetCurrent(S.page);
        return 0;
    }
    HSD_FogSet(NULL);
    depth_clear();
    HSD_LObj_803668EC(S.lights);
    HSD_LObjSetupInit(S.cobj);
    return 1;
}

void os_stand(int who, int move, f32 frame, f32 x, f32 y, f32 px, int way)
{
    Actor* m = &S.actor[who];
    const FigaTree* tree = S.set[costumes[who].set].tree[move];
    Mtx view, turn, to;
    if (m->root == NULL || tree == NULL) {
        return;
    }
    frame = frame < 0.0f ? 0.0f : frame > tree->frames - 1.0f ? tree->frames - 1.0f : frame;
    if (m->move != move || m->frame != frame) {   /* the same one is drawn again as it stands */
        pose_set(m, tree, frame);
        m->move = move;
        m->frame = frame;
    }
    memset(turn, 0, sizeof turn);   /* a quarter turn to that side, `px` its size */
    turn[0][2] = way * px;
    turn[1][1] = px;
    turn[2][0] = -way * px;
    turn[0][3] = x - 320.0f;
    turn[1][3] = 240.0f - y;
    HSD_CObjGetViewingMtx(HSD_CObjGetCurrent(), view);
    MTXConcat(view, turn, to);
    HSD_JObjDispAll(m->root, to, HSD_TRSP_OPA | HSD_TRSP_XLU | HSD_TRSP_TEXEDGE, 0);
}

void os_stage_end(void)
{
    HSD_CObjEndCurrent();   /* the see-through parts, before what goes over them */
    HSD_StateInvalidate(-1);
    depth_clear();
    HSD_CObjEndCurrent();
    HSD_CObjSetCurrent(S.page);
    HSD_StateInvalidate(-1);
    again((s8) HSD_GObj_LightKind);
    again((s8) HSD_GObj_FogKind);
    mk_start();
}
