/* A fighter's model posed by the results screen's animations, or standing in its idle, away from any match: Tennis Mode's
 * score board (mu_tennis_fighter.c) and the character select's Smash 64 style (mu_css64.c).
 *
 * - Not a fighter: a costume loaded once more as a plain model, so nothing of a match is touched.
 * - A pose is worked out from its frame alone, straight from the animation's tracks: a rollback or a skipped frame can't
 *   leave it behind.
 * - What the animation's script does to the model is done here too: parts (a sword drawn or put away), the hands' poses,
 *   what is held. Fox's blaster, Ness's bat and Dr. Mario's pill are those files' own articles.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include <math.h>
#include <string.h>
#include <dolphin/gx.h>
#include <dolphin/mtx.h>
#include <dolphin/os.h>
#include <melee/ft/fighter.h>
#include <melee/ft/ftdata.h>
#include <melee/ft/ftparts.h>
#include <melee/ft/inlines.h>
#include <melee/ft/types.h>
#include <melee/ft/kinds/ftGameWatch/types.h>
#include <melee/gm/gm_1601.h>
#include <melee/gr/ground.h>
#include <melee/gr/types.h>
#include <melee/it/types.h>
#include <melee/lb/lb_00B0.h>
#include <melee/lb/lb_00F9.h>
#include <melee/lb/lbanim.h>
#include <melee/lb/lbfile.h>
#include <melee/lb/lbspdisplay.h>
#include <melee/pl/player.h>
#include <mu_native.h>
#include <sysdolphin/baselib/aobj.h>
#include <sysdolphin/baselib/archive.h>
#include <sysdolphin/baselib/cobj.h>
#include <sysdolphin/baselib/displayfunc.h>
#include <sysdolphin/baselib/dobj.h>
#include <sysdolphin/baselib/fobj.h>
#include <sysdolphin/baselib/jobj.h>
#include <sysdolphin/baselib/lobj.h>
#include <sysdolphin/baselib/memory.h>
#include <sysdolphin/baselib/mobj.h>
#include <sysdolphin/baselib/state.h>
#include <sysdolphin/baselib/tev.h>
#include "mu_posed.h"

extern float mu_alpha_scale;
extern char* ftPr_Init_803D05B4[5];   /* Jigglypuff's costumes' hats */

/* What is held in a pose: the article in the fighter's file, its size there, the poses it is in (a bit each), its hand
 * (0: it stands where the fighter does and moves by itself, in these states). */
static const struct { u8 kind, item, poses, hand, states[2]; f32 size; } holds[] = {
    { 1, 1, 1 << 1 | 1 << 2, 49, { 0, 0 }, 1.0f },
    { 8, 9, 1 << 3, 49, { 0, 0 }, 0.8f },
    { 21, 1, 1 << 2, 0, { 4, 3 }, 0.71428f },
};

static u32 word_at(const u8* p)
{
    return (u32) p[0] << 24 | (u32) p[1] << 16 | (u32) p[2] << 8 | p[3];
}

static f32 float_at(const u8* p)
{
    union { u32 u; f32 f; } v;
    v.u = word_at(p);
    return v.f;
}

/* ---- loading ---- */
static void walk(PosedModel* m, HSD_JObj* j, HSD_Joint* d, int fill)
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

static void list_set(PosedModel* m, FtPartsVisLookup* list, const s8* want, int hide)
{
    int i, g, k;
    if (list == NULL) {
        return;
    }
    for (i = 0; i < m->parts; i++) {
        for (g = 0; g < list[i].x0; g++) {
            TempS* group = &DP(list[i].x4)[g];
            const u8* at = DP(group->x4);
            for (k = 0; k < group->x0; k++) {
                if (at[k] >= m->dobjs) {
                    continue;
                }
                if (hide || want[i] != g) {
                    m->dobj[at[k]]->flags |= DOBJ_HIDDEN;
                } else {
                    m->dobj[at[k]]->flags &= ~DOBJ_HIDDEN;
                }
            }
        }
    }
}

static struct { FighterPartsTableSlot* parts; Fighter_804D6540_Slot* added; } common;   /* PlCo.dat's, a match's when NULL */

void mu_posed_common(void* const* tables)
{
    DISC_PTR(void)* list = (void*) tables;
    common.parts = list != NULL ? DP(list[4]) : NULL;
    common.added = list != NULL ? DP(list[5]) : NULL;
}

static int bone_added(int kind, int bone)   /* ftParts_8007506C: a bone the game adds */
{
    Fighter_804D6540_t* own;
    Fighter_804D6540_x0_t* at;
    u32 i;
    if (common.added == NULL) {
        return ftParts_8007506C(kind, bone) != 0;
    }
    own = DP(common.added[kind]);
    if (own == NULL) {
        return 0;
    }
    at = DP(own->x0);
    for (i = 0; i < (u32) own->x4; i++) {
        if (at[i].x0 == bone) {
            return 1;
        }
    }
    return 0;
}

static int joint_of(int kind, int bone)   /* a fighter's bone, without those the game adds to the model */
{
    int i, n = bone;
    for (i = 0; i < bone; i++) {
        n -= bone_added(kind, i);
    }
    return n;
}

HSD_JObj* mu_posed_bone(const PosedModel* m, int bone)
{
    const int i = joint_of(m->kind, bone);
    return !bone_added(m->kind, bone) && i >= 0 && i < m->joints ? m->joint[i] : NULL;
}

/* A range of a file with one animation in it (an archive of its own). */
static void pose_load(PosedModel* m, int pose, const char* file, u32 at, u32 size, const char* name)
{
    HSD_Archive archive;
    u8* data;
    if (file == NULL || size == 0 || size > 0x10000) {
        return;
    }
    data = HSD_MemAlloc(OSRoundUp32B(size));
    if (data == NULL) {
        return;
    }
    if (!lbFile_ReadRange(file, at, data, size) || HSD_ArchiveParse(&archive, data, size) == -1) {
        OSReport("posed: %s has no pose %d for fighter %d\n", file, pose, m->kind);
        HSD_Free(data);
        return;
    }
    m->pose_data[pose] = data;
    m->tree[pose] = HSD_ArchiveGetPublicAddress(&archive, name);
}

static int named(const char* name, const char* part)
{
    const size_t n = strlen(part);
    for (; *name != '\0'; name++) {
        if (strncmp(name, part, n) == 0) {
            return 1;
        }
    }
    return 0;
}

static void poses_load(PosedModel* m, const PosedSource* src)
{
    static const u8 slot[] = { 9, 0, 2, 5, 7 };   /* Lose, Win1, Win2, Win3, Selected in ftData +0x14 */
    Fighter_WaitAnimData* list = DP(m->data->x14);
    int i;
    for (i = 0; i <= POSED_SELECTED && list != NULL; i++) {
        if (src->poses >> i & 1) {
            /* The file is an archive whose data starts with these (Nana's: at her own symbol), the table's places counted from it. */
            pose_load(m, i, src->results, 0x20 + src->results_at + list[slot[i]].x4, list[slot[i]].x8, DP(list[slot[i]].x0));
            m->script[i] = (const u8*) DP(list[slot[i]].xC);
        }
    }
    /* The idle: "Wait1", or "Wait" of a fighter with one alone, by the names of the actions' list. Nana's is Popo's. */
    list = DP((src->idle != NULL ? src->idle : m->data)->xC);
    if ((src->poses >> POSED_WAIT & 1) && list != NULL) {
        int found = -1;
        for (i = 0; i < 64; i++) {
            const char* name = DISC_NULL(list[i].x0) ? NULL : DP(list[i].x0);
            if (name != NULL && named(name, "_ACTION_Wait1_")) {
                found = i;
                break;
            }
            if (name != NULL && found < 0 && named(name, "_ACTION_Wait_")) {
                found = i;
            }
        }
        if (found >= 0) {
            pose_load(m, POSED_WAIT, src->actions, list[found].x4, list[found].x8, DP(list[found].x0));
            m->script[POSED_WAIT] = (const u8*) DP(list[found].xC);
        }
    }
}

static void item_load(PosedModel* m)
{
    int i, k;
    for (i = 0; i < (int) (sizeof holds / sizeof holds[0]); i++) {
        DISC_PTR(Article)* list = (void*) DP(m->data->x48_items);
        Article* article;
        ItemModelDesc* desc;
        f32 size;
        if (holds[i].kind != m->kind || list == NULL || (article = DP(list[holds[i].item])) == NULL ||
            (desc = DP(article->x10_modelDesc)) == NULL)
        {
            continue;
        }
        size = holds[i].size * float_at((const u8*) DP(article->x0_common_attr) + 0x60);
        for (k = 0; k < (holds[i].hand ? 1 : 2); k++) {
            HSD_JObj* j = HSD_JObjLoadJoint(DP(desc->x0_joint));
            if (!holds[i].hand) {
                ItemStateDesc* states = (ItemStateDesc*) DP(article->xC_itemStates);
                ItemStateDesc* state = &states[holds[i].states[k]];
                static u32 color;   /* one of its nine, another each time (it_80273670 with ftMr_SpecialN_VitaminRandom's) */
                HSD_JObjAddAnimAll(j, NULL, DP(states[1].x4_matanim_joint), NULL);
                HSD_JObjReqAnimAll(j, (f32) (color++ * 4 % 9));
                HSD_JObjAnimAll(j);
                HSD_JObjRemoveAnimAll(j);
                HSD_JObjAddAnimAll(j, DP(state->x0_anim_joint), DP(state->x4_matanim_joint), NULL);
            }
            HSD_JObjClearFlagsAll(j, JOBJ_HIDDEN);
            HSD_JObjGetScale(j, &m->item_scale[k]);
            m->item_scale[k].x *= size;
            m->item_scale[k].y *= size;
            m->item_scale[k].z *= size;
            m->item[k] = j;
        }
        m->item_poses = holds[i].poses;
        m->item_hand = -1;
        if (holds[i].hand) {
            m->item_hand = joint_of(m->kind, DP(DP((common.parts != NULL ? common.parts : ftPartsTable)[m->kind])->part_to_joint)[holds[i].hand]);
            m->item_hold = m->item[0];
            for (k = 0; k < desc->x8_bone_attach_id && m->item_hold != NULL; k++) {
                m->item_hold = m->item_hold->child;   /* these two's hold joints are one below the other */
            }
        }
    }
}

static void hat_load(PosedModel* m, const PosedSource* src)   /* ftPr_Init_8013C360 */
{
    HSD_Joint* joint = NULL;
    if (src->costume < 5 && ftPr_Init_803D05B4[src->costume] != NULL && src->archive != NULL) {
        joint = HSD_ArchiveGetPublicAddress(src->archive, ftPr_Init_803D05B4[src->costume]);
    }
    if (joint != NULL) {
        DISC_PTR(void)* items = DP(m->data->x48_items);
        Kirby_Unk* own = DP(items[1]);
        FtPartsVisRow* rows = DP(own->x4.vis_table);
        PosedModel hat;
        void* low;
        memset(&hat, 0, sizeof hat);
        m->hat = HSD_JObjLoadJoint(joint);
        m->hat_joint = joint_of(m->kind, FtPart_LLegJA);
        /* its low detail's meshes stay hidden */
        walk(&hat, m->hat, joint, 0);
        hat.joint = HSD_MemAlloc(sizeof(void*) * hat.joints);
        hat.rest = HSD_MemAlloc(sizeof(void*) * hat.joints);
        hat.dobj = HSD_MemAlloc(sizeof(void*) * hat.dobjs + 4);
        hat.joints = hat.dobjs = 0;
        walk(&hat, m->hat, joint, 1);
        hat.parts = own->x4.model_num;
        low = DP(rows[src->costume][1]) ? DP(rows[src->costume][1]) : DP(rows[0][1]);
        list_set(&hat, low, NULL, 1);
        HSD_Free(hat.joint);
        HSD_Free(hat.rest);
        HSD_Free(hat.dobj);
    }
}

static void faces_load(PosedModel* m, const PosedSource* src)   /* ftAnim_80070308 */
{
    ftData_x8_x8* own = &DP(m->data->x8)->x8;
    be_u16* at;
    int i, d;
    if (src->faces == NULL) {
        return;
    }
    HSD_JObjAddAnimAll(m->root, NULL, src->faces, NULL);
    HSD_JObjReqAnimAll(m->root, 0.0f);
    at = DP(DP(own->xC)[src->costume]) ? DP(DP(own->xC)[src->costume]) : DP(DP(own->xC)[0]);
    for (i = 0; i < (int) own->x8 && i < POSED_FACES; i++) {
        const int want = BEV(at[i]);
        HSD_TObj* t = NULL;
        int n = 0;
        for (d = 0; d < m->dobjs && t == NULL; d++) {   /* ftParts_80075240 */
            HSD_TObj* o = m->dobj[d]->mobj != NULL ? m->dobj[d]->mobj->tobj : NULL;
            for (; o != NULL; o = o->next, n++) {
                if (n == want) {
                    t = o;
                    break;
                }
            }
        }
        if (t == NULL || t->aobj == NULL) {
            break;
        }
        HSD_AObjSetRate(t->aobj, 0.0f);
        m->face[i] = t;
        m->face_now[i] = -1;
        m->faces = i + 1;
    }
}

static void faces_set(PosedModel* m, const s16* want)
{
    int i;
    for (i = 0; i < m->faces; i++) {
        if (m->face_now[i] != want[i]) {
            HSD_AObjReqAnim(m->face[i]->aobj, (f32) want[i]);
            HSD_TObjAnim(m->face[i]);
            m->face_now[i] = want[i];
        }
    }
}

static void recolor(HSD_DObj* d, GXColor diffuse, const GXColor* ambient)
{
    if (d->mobj != NULL && d->mobj->mat != NULL) {
        d->mobj->mat->diffuse = diffuse;
        if (ambient != NULL) {
            d->mobj->mat->ambient = *ambient;
        }
    }
}

static void flat_load(PosedModel* m, const PosedSource* src)   /* Mr. Game & Watch: ftGw_Init_OnLoad */
{
    const ftGameWatchAttributes* own = DP(m->data->ext_attr);
    DISC_PTR(void)* items = DP(m->data->x48_items);
    static const GXColor black = { 0, 0, 0, 255 };
    int i, g, k;
    m->depth = own->x0_GAMEWATCH_WIDTH;
    for (i = 0; i < m->dobjs; i++) {
        recolor(m->dobj[i], own->x4_GAMEWATCH_COLOR[src->costume & 3], NULL);
    }
    m->outline = DP(items[10]);
    for (i = 0; m->outline != NULL && i < m->parts; i++) {
        for (g = 0; g < m->outline[i].x0; g++) {
            TempS* group = &DP(m->outline[i].x4)[g];
            for (k = 0; k < group->x0; k++) {
                if (DP(group->x4)[k] < m->dobjs) {
                    HSD_DObj* d = m->dobj[DP(group->x4)[k]];
                    recolor(d, black, &own->x14_GAMEWATCH_OUTLINE);
                    d->mobj->rendermode |= RENDER_NO_ZUPDATE;
                }
            }
        }
    }
}

void mu_posed_load(PosedModel* m, const PosedSource* src)
{
    FtPartsDesc* desc;
    FtPartsVisRow* rows;
    void* list[4];
    int i;
    m->kind = src->kind;
    m->data = src->data;
    m->root = HSD_JObjLoadJoint(src->joint);
    walk(m, m->root, src->joint, 0);
    m->joint = HSD_MemAlloc(sizeof(void*) * m->joints);
    m->rest = HSD_MemAlloc(sizeof(void*) * m->joints);
    m->dobj = HSD_MemAlloc(sizeof(void*) * m->dobjs + 4);
    m->joints = m->dobjs = 0;
    walk(m, m->root, src->joint, 1);
    /* The costume's part lists (ftParts_8007487C): full detail's variants, and low detail's and the others', never shown. */
    desc = &DP(m->data->x8)->x0;
    rows = DP(desc->vis_table);
    m->parts = desc->model_num > POSED_PARTS ? POSED_PARTS : (int) desc->model_num;
    for (i = 0; i < 4; i++) {
        list[i] = DP(rows[src->costume][i]) ? DP(rows[src->costume][i]) : DP(rows[0][i]);
    }
    m->shown = list[0];
    list_set(m, list[1], NULL, 1);
    list_set(m, list[3], NULL, 1);
    memcpy(m->part, src->part, sizeof m->part);
    m->size = 1.0f;
    poses_load(m, src);
    item_load(m);
    faces_load(m, src);
    if (m->kind == Ft_Kind_Purin) {
        hat_load(m, src);
    } else if (m->kind == Ft_Kind_GameWatch) {
        flat_load(m, src);
    }
}

/* Gives everything of a model back; the files it was made from are the caller's. */
void mu_posed_free(PosedModel* m)
{
    int i;
    if (m->root != NULL) {
        HSD_JObjRemoveAll(m->turn != NULL ? m->turn : m->root);
        HSD_Free(m->joint);
        HSD_Free(m->rest);
        HSD_Free(m->dobj);
    }
    if (m->hat != NULL) {
        HSD_JObjRemoveAll(m->hat);
    }
    for (i = 0; i < 2; i++) {
        if (m->item[i] != NULL) {
            HSD_JObjRemoveAll(m->item[i]);
        }
    }
    for (i = 0; i < POSED_POSES; i++) {
        if (m->pose_data[i] != NULL) {
            HSD_Free(m->pose_data[i]);
        }
    }
    memset(m, 0, sizeof *m);
    m->kind = -1;
}

void mu_posed_size(PosedModel* m, f32 size)
{
    m->size = size;
}

/* Stands it turned (radians) and beside its middle: under a joint of ours, which the model's own don't know of. */
void mu_posed_turn(PosedModel* m, f32 angle, f32 beside)
{
    Vec3 at;
    if (m->root == NULL) {
        return;
    }
    if (m->turn == NULL) {
        m->turn = HSD_JObjAlloc();
        HSD_JObjAddChild(m->turn, m->root);
        HSD_JObjSetFlags(m->turn, JOBJ_ROOT_MASK);
    }
    at.x = cosf(angle) * beside;
    at.y = 0.0f;
    at.z = -sinf(angle) * beside;
    HSD_JObjSetRotationY(m->turn, angle);
    HSD_JObjSetScaleX(m->turn, m->size);
    HSD_JObjSetScaleY(m->turn, m->size);
    HSD_JObjSetScaleZ(m->turn, m->size);
    HSD_JObjSetTranslate(m->turn, &at);
    HSD_JObjSetMtxDirty(m->turn);
}

/* ---- the pose ---- */
void mu_posed_script(const PosedModel* m, int pose, f32 frame, PosedScript* s)   /* what the script has done by then */
{
    static const u8 words[] = { 5, 5, 1, 1, 1, 1, 1, 3, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 3, 1, 1,
                                1, 7, 4, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 3, 3, 2, 1, 4 };   /* ftAction_803C0870 */
    const u8 *p = m->script[pose], *back[4], *start[4];
    s32 left[4], now = 0;
    int loops = 0, calls = 0, steps = 2000;
    memcpy(s->part, m->part, sizeof s->part);
    memset(s->hand, -1, sizeof s->hand);
    memset(s->face, 0, sizeof s->face);
    s->item = 1;
    s->sounds = s->effects = s->hidden = 0;
    s->trail = 0;
    while (p != NULL && steps-- > 0 && now <= frame) {
        const u32 w = word_at(p), op = w >> 26, n = w & 0x3FFFFFF;
        if (op == 0) {
            return;
        } else if (op == 1) {
            now += n;
            p += 4;
        } else if (op == 2) {
            now = n;
            p += 4;
        } else if (op == 3 && loops < 4) {
            p += 4;
            start[loops] = p;
            left[loops++] = n;
        } else if (op == 4 && loops > 0) {
            if (--left[loops - 1] > 0) {
                p = start[loops - 1];
            } else {
                loops--;
                p += 4;
            }
        } else if (op == 5 && calls < 4) {
            back[calls++] = p + 8;
            p = (const u8*) MU_Z(word_at(p + 4));
        } else if (op == 6 && calls > 0) {
            p = back[--calls];
        } else if (op == 7) {
            p = (const u8*) MU_Z(word_at(p + 4));
        } else if (op < 10 || op - 10 >= sizeof words) {
            return;
        } else {
            if (op == 31 && n >> 19 < POSED_PARTS) {
                s->part[n >> 19] = (s8) ((s32) (n << 13) >> 13);
            } else if (op == 17 && now > frame - 1.0f && s->sounds < 4) {   /* ftAction_80071B50 */
                s->sound[s->sounds].id = (int) word_at(p + 4);
                s->sound[s->sounds].vol = p[10];
                s->sound[s->sounds].any = NULL;
                s->sound[s->sounds++].pan = p[11];
            } else if (op == 38 && now > frame - 1.0f && s->sounds < 4) {   /* ftAction_80071FC8: one of up to six */
                s->sound[s->sounds].vol = (u8) (n >> 18);
                s->sound[s->sounds].pan = (u8) (n >> 10);
                s->sound[s->sounds].of = (u8) (n & 63);
                s->sound[s->sounds++].any = p + 4;
            } else if (op == 10 && now > frame - 1.0f && s->effects < POSED_EFFECTS) {
                s->effect[s->effects++] = p;
            } else if (op == 37) {
                s->hidden = n != 0;
            } else if (op == 40) {   /* ftAction_800726F4: the eyes */
                const s16 to = (s16) ((s32) (n << 21) >> 21);
                if ((n >> 18 & 127) < POSED_FACES) {
                    s->face[n >> 18 & 127] = to;
                }
                if (n >> 25 && (n >> 11 & 127) < POSED_FACES) {
                    s->face[n >> 11 & 127] = to;
                }
            } else if (op == 49 && now > frame - 1.0f && !(n >> 25)) {   /* ftAction_80072B3C, the fighter's own sword */
                s->trail = n >> 24 & 1 ? -1 : 1;
            } else if (op == 35) {
                s->item = n & 1;
            } else if (op == 41 && n >> 19 < POSED_HANDS) {
                s->hand[n >> 19] = (s8) (n >> 12 & 127);
            }
            p += 4 * words[op - 10];
        }
    }
}

static void track_set(HSD_JObj* j, u8* ad, u32 length, s16 start, u8 type, u8 value, u8 slope, f32 frame)
{
    HSD_FObj f;
    memset(&f, 0, sizeof f);
    f.ad_head = ad;
    f.length = length;
    f.startframe = start;
    f.obj_type = type;
    f.frac_value = value;
    f.frac_slope = slope;
    HSD_FObjReqAnimAll(&f, frame);
    HSD_FObjInterpretAnimAll(&f, j, JObjUpdateFunc, 0.0f);
}

static void hand_set(PosedModel* m, HSD_AnimJoint* a, int* at)   /* a hand's pose: what it sets, joint by joint */
{
    for (; a != NULL; a = DP(a->next)) {
        HSD_AObjDesc* own = DP(a->aobjdesc);
        const int i = (*at)++;
        if (own != NULL && i < m->joints) {
            HSD_FObjDesc* f;
            for (f = DP(own->fobjdesc); f != NULL; f = DP(f->next)) {
                track_set(m->joint[i], DP(f->ad), f->length, (s16) f->startframe, f->type, f->frac_value, f->frac_slope, 0.0f);
            }
        }
        hand_set(m, DP(a->child), at);
    }
}

void mu_posed_set(PosedModel* m, int pose, f32 frame, const PosedScript* s)
{
    FigaTree* tree = m->tree[pose];
    int i, k;
    for (i = 0; i < m->joints; i++) {
        lb_8000B4FC(m->joint[i], m->rest[i]);
    }
    if (tree != NULL) {
        const s8* nodes = DP(tree->nodes);
        FigaTrack* track = DP(tree->tracks);
        for (i = 0; nodes[i] >= 0 && i < m->joints; i++) {
            if (nodes[i] > 0) {
                if (tree->type & 1) {
                    HSD_JObjSetFlags(m->joint[i], JOBJ_CLASSICAL_SCALE);
                } else {
                    HSD_JObjClearFlags(m->joint[i], JOBJ_CLASSICAL_SCALE);
                }
            }
            for (k = 0; k < nodes[i]; k++, track++) {
                track_set(m->joint[i], DP(track->ad_head), track->length, track->startframe, track->obj_type,
                          track->frac_value, track->frac_slope, frame);
            }
        }
    }
    for (i = 0; i < POSED_HANDS; i++) {
        if (s->hand[i] >= 0 && !DISC_NULL(m->data->x1C)) {
            ftData_x1C* own = DP(DP(m->data->x1C)[i]);
            int at = joint_of(m->kind, own->x0);
            hand_set(m, DP(DP(own->x8)[s->hand[i]]), &at);
        }
    }
    if (m->depth > 0.0f) {   /* as the results screen stands him (gm_1798.c): turned to his side, and as thin through it as in a match */
        HSD_JObjSetRotationY(m->root, -1.5707964f);
        HSD_JObjSetScaleX(m->root, m->depth);
    }
    HSD_JObjSetMtxDirty(m->root);
}

/* The same with u (0 to 1) of another pose's still in it, joint by joint as the game's own actions go into each other. */
void mu_posed_between(PosedModel* m, int from, f32 from_frame, int pose, f32 frame, f32 u, const PosedScript* s)
{
    typedef struct Kept { Vec3 translate, scale; Quaternion rotate; u32 flags; } Kept;
    Kept* kept = HSD_MemAlloc(sizeof(Kept) * m->joints);
    HSD_JObj* spare = kept != NULL ? HSD_JObjAlloc() : NULL;
    int i;
    if (spare != NULL) {
        PosedScript own;
        mu_posed_script(m, from, from_frame, &own);
        mu_posed_set(m, from, from_frame, &own);
        for (i = 0; i < m->joints; i++) {
            kept[i].translate = m->joint[i]->translate;
            kept[i].scale = m->joint[i]->scale;
            kept[i].rotate = m->joint[i]->rotate;
            kept[i].flags = m->joint[i]->flags;
        }
    }
    mu_posed_set(m, pose, frame, s);
    if (spare != NULL) {
        for (i = 0; i < m->joints; i++) {
            spare->translate = kept[i].translate;
            spare->scale = kept[i].scale;
            spare->rotate = kept[i].rotate;
            spare->flags = kept[i].flags & JOBJ_USE_QUATERNION;
            lb_8000C490(spare, m->joint[i], m->joint[i], 1.0f - u, u);
        }
        spare->flags = 0;
        HSD_JObjRemoveAll(spare);
        HSD_JObjSetMtxDirty(m->root);
    }
    if (kept != NULL) {
        HSD_Free(kept);
    }
}

/* ---- drawing ---- */
static const HSD_PEDesc depth_only = { 1 << 3 | 1 << 4 | 1 << 5, 0, 0, 0, GX_BM_NONE, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA,
                                       GX_LO_SET, GX_LEQUAL, GX_ALWAYS, GX_AOP_AND, GX_ALWAYS };
static const HSD_PEDesc blended = { 1 << 0 | 1 << 3 | 1 << 4, 0, 0, 0, GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA,
                                    GX_LO_SET, GX_LEQUAL, GX_ALWAYS, GX_AOP_AND, GX_ALWAYS };

static void solid_pe(HSD_JObj* j, HSD_PEDesc* pe)   /* every solid material's; NULL: as they were */
{
    for (; j != NULL; j = j->next) {
        if (union_type_dobj(j)) {
            HSD_DObj* d;
            for (d = j->u.dobj; d != NULL; d = d->next) {
                HSD_MObj* o = d->mobj;
                if (o != NULL && !(o->rendermode & RENDER_XLU) &&
                    (o->pe == NULL || o->pe == &depth_only || o->pe == &blended))
                {
                    o->pe = pe;
                }
            }
        }
        if (!(j->flags & JOBJ_INSTANCE)) {
            solid_pe(j->child, pe);
        }
    }
}

static void tree_draw(HSD_JObj* root, f32 alpha)
{
    if (alpha < 0.998f) {   /* while it comes and goes: its depth first, so that only its front is seen through */
        solid_pe(root, (HSD_PEDesc*) &depth_only);
        mu_alpha_scale = 0.0f;
        HSD_JObjDispAll(root, NULL, 7, 0);
        solid_pe(root, (HSD_PEDesc*) &blended);
        mu_alpha_scale = alpha;
        HSD_JObjDispAll(root, NULL, 7, 0);
        solid_pe(root, NULL);
        mu_alpha_scale = 1.0f;
    } else {
        HSD_JObjDispAll(root, NULL, 7, 0);
    }
}

static void item_draw(PosedModel* m, int pose, f32 frame, f32 alpha)
{
    int k;
    if (!(m->item_poses >> pose & 1)) {
        return;
    }
    for (k = 0; k < 2 && m->item[k] != NULL; k++) {
        HSD_JObj* j = m->item[k];
        if (m->item_hand < 0) {
            /* where the fighter is, turned as it is and always at its own size: only what is below moves (itDrMarioPill_802C061C) */
            const Vec3 size = { m->item_scale[k].x * m->size, m->item_scale[k].y * m->size, m->item_scale[k].z * m->size };
            Vec3 at = { 0.0f, 0.0f, 0.0f };
            f32 angle = 0.0f;
            if (m->turn != NULL) {
                HSD_JObjGetTranslation(m->turn, &at);
                angle = HSD_JObjGetRotationY(m->turn);
            }
            HSD_JObjReqAnimAll(j, frame);
            HSD_JObjAnimAll(j);
            HSD_JObjSetTranslate(j, &at);
            HSD_JObjSetRotationY(j, angle);
            HSD_JObjSetScale(j, (Vec3*) &size);
            tree_draw(j, alpha);
        } else if (m->item_hold != NULL && m->item_hand < m->joints) {
            /* its hold joint in the hand's place, turned as the hand is, at the item's own size (it_802742F4) */
            Mtx own, pin, inverse, move;
            HSD_JObj* hand = m->joint[m->item_hand];
            int r, c;
            j->flags &= ~(JOBJ_USER_DEF_MTX | JOBJ_MTX_INDEP_PARENT | JOBJ_MTX_INDEP_SRT);
            const Vec3 size = { m->item_scale[k].x * m->size, m->item_scale[k].y * m->size, m->item_scale[k].z * m->size };
            HSD_JObjSetScale(j, (Vec3*) &size);
            HSD_JObjSetMtxDirty(j);
            HSD_JObjSetupMatrix(m->item_hold);
            HSD_JObjSetupMatrix(hand);
            PSMTXCopy(m->item_hold->mtx, own);
            PSMTXCopy(hand->mtx, pin);
            for (c = 0; c < 3; c++) {
                const f32 a = sqrtf(own[0][c] * own[0][c] + own[1][c] * own[1][c] + own[2][c] * own[2][c]);
                const f32 b = sqrtf(pin[0][c] * pin[0][c] + pin[1][c] * pin[1][c] + pin[2][c] * pin[2][c]);
                for (r = 0; r < 3; r++) {
                    pin[r][c] *= b > 0.0f ? a / b : 1.0f;
                }
            }
            PSMTXInverse(own, inverse);
            PSMTXConcat(pin, inverse, move);
            PSMTXConcat(move, j->mtx, own);
            HSD_JObjCopyMtx(j, own);
            j->flags |= JOBJ_USER_DEF_MTX | JOBJ_MTX_INDEP_PARENT | JOBJ_MTX_INDEP_SRT;
            HSD_JObjSetMtxDirty(j);
            tree_draw(j, alpha);
        }
    }
}

void mu_posed_back(GXColor c)   /* the box behind it, and its depth cleared */
{
    Mtx one;
    PSMTXIdentity(one);
    GXSetCurrentMtx(0);
    GXLoadPosMtxImm(one, 0);
    HSD_StateSetNumChans(0);
    GXClearVtxDesc();
    GXSetCullMode(GX_CULL_NONE);
    GXSetNumTexGens(0);
    GXSetNumTevStages(1);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_RGBA6, 0);
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR_NULL);
    GXSetTevColor(GX_TEVREG0, c);
    GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_C0);
    GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_A0);
    GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_FALSE, GX_TEVPREV);
    GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_FALSE, GX_TEVPREV);
    GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
    GXSetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
    GXSetZMode(GX_TRUE, GX_ALWAYS, GX_TRUE);
    GXSetColorUpdate(c.a != 0 ? GX_ENABLE : GX_DISABLE);   /* depth alone: nothing of it shows, whatever draws it */
    GXSetAlphaUpdate(GX_DISABLE);
    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    GXPosition3f32(-900.0f, 900.0f, -990.0f);
    GXPosition3f32(900.0f, 900.0f, -990.0f);
    GXPosition3f32(900.0f, -900.0f, -990.0f);
    GXPosition3f32(-900.0f, -900.0f, -990.0f);
    GXEnd();
    GXSetColorUpdate(GX_ENABLE);
    HSD_StateInvalidate(-1);
}

/* The model with what its script shows, by the camera and lights that are set. */
void mu_posed_draw(PosedModel* m, int pose, f32 frame, const PosedScript* script, f32 alpha)
{
    HSD_JObj* root = m->turn != NULL ? m->turn : m->root;
    faces_set(m, script->face);
    if (m->outline != NULL) {   /* its outline first, then itself over it */
        list_set(m, m->shown, NULL, 1);
        list_set(m, m->outline, script->part, 0);
        mu_alpha_scale = alpha;
        HSD_JObjDispAll(root, NULL, 7, 0);
        mu_alpha_scale = 1.0f;
        list_set(m, m->outline, NULL, 1);
    }
    list_set(m, m->shown, script->part, 0);
    tree_draw(root, alpha);
    if (m->hat != NULL) {
        HSD_JObjSetupMatrix(m->joint[m->hat_joint]);
        HSD_JObjCopyMtx(m->hat, m->joint[m->hat_joint]->mtx);
        m->hat->flags |= JOBJ_USER_DEF_MTX | JOBJ_MTX_INDEP_PARENT | JOBJ_MTX_INDEP_SRT;
        HSD_JObjSetMtxDirty(m->hat);
        tree_draw(m->hat, alpha);
    }
    if (script->item) {
        item_draw(m, pose, frame, alpha);
    }
}
