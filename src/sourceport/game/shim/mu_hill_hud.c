/* King of the Hill's part of the match display (mu_hill.c has the rules): beside every percent the player's stock icon and
 * their clock in the match timer's own digits. The king's icon wears the results screen's crown (every icon of a king team),
 * the emblem behind their percent goes to its full color as War Mode's last stock does, and with five seconds or fewer left
 * the match's own 5, 4, 3, 2, 1 counts them. Everything is the disc's: IfAll and GmRst.
 * Design: docs/king-of-the-hill-mockup-2026-12-26.md. SPDX-License-Identifier: GPL-2.0-or-later */
#include <string.h>
#include <dolphin/os.h>
#include <melee/gm/gm_1601.h>
#include <melee/gm/types.h>
#include <melee/if/ifall.h>
#include <melee/if/ifstatus.h>
#include <melee/if/types.h>
#include <melee/lb/lb_00B0.h>
#include <melee/lb/lbarchive.h>
#include <melee/pl/player.h>
#include <melee/sc/types.h>
#include <mu_native.h>
#include <sysdolphin/baselib/aobj.h>
#include <sysdolphin/baselib/displayfunc.h>
#include <sysdolphin/baselib/dobj.h>
#include <sysdolphin/baselib/gobj.h>
#include <sysdolphin/baselib/gobjgxlink.h>
#include <sysdolphin/baselib/gobjobject.h>
#include <sysdolphin/baselib/gobjproc.h>
#include <sysdolphin/baselib/jobj.h>
#include <sysdolphin/baselib/mobj.h>
#include <sysdolphin/baselib/tobj.h>
#include "mu_hill.h"

#define CROWN_JOINT 71      /* of the results' panels (GmRst "pnlsce") */
#define CROWN_FRAME 24.0F
#define CROWN_SIZE 0.56F    /* half of what it has there */
#define CROWN_IN 10         /* down from three times its size, as Tournament stamps its mark of a win (fn_801985D4) */
#define CROWN_OUT 6
#define DIGITS 10           /* the match timer's: 6, 7 the hundredths, 8, 9 the seconds */
#define DIGIT_SIZE 0.62F

static struct {
    HSD_GObj* gobj;
    HSD_JObj* icon[HILL_SLOTS];
    HSD_JObj* face[HILL_SLOTS];    /* the icon's own joint */
    HSD_JObj* clock[HILL_SLOTS];
    HSD_JObj* digit[HILL_SLOTS][DIGITS];
    HSD_JObj* crown[HILL_SLOTS];
    s16 worn[HILL_SLOTS];          /* frames as king; less than 0: since the last time */
    Vec3 middle;                   /* the clock's, its own units */
    HSD_JObj* count;
    DynamicModelDesc* count_model;
    int counted;                   /* the second on screen; 0 none */
} hud;

void mu_hill_hud_reset(void)
{
    memset(&hud, 0, sizeof hud);
}

/* The results' crown alone. */
static HSD_Joint* hud_joint(HSD_Joint* j, HSD_AnimJoint* a, HSD_MatAnimJoint* m, int* n, HSD_AnimJoint** move, HSD_MatAnimJoint** anim)
{
    for (; j != NULL; j = DP(j->next), a = a != NULL ? DP(a->next) : NULL, m = m != NULL ? DP(m->next) : NULL) {
        HSD_Joint* in;
        if ((*n)-- == 0) {
            *move = a;
            *anim = m;
            return j;
        }
        in = hud_joint(DP(j->child), a != NULL ? DP(a->child) : NULL, m != NULL ? DP(m->child) : NULL, n, move, anim);
        if (in != NULL) {
            return in;
        }
    }
    return NULL;
}

static void hud_crowns(void)
{
    SceneDesc* scene = NULL;
    DynamicModelDesc* model;
    HSD_AnimJoint* move = NULL;
    HSD_MatAnimJoint* anim = NULL;
    HSD_Joint* joint;
    int i, n = CROWN_JOINT;
    lbArchive_80016DBC("GmRst", (void*) &scene, "pnlsce", NULL);
    if (scene == NULL) {
        OSReport("hill: no crown (GmRst)\n");
        return;
    }
    model = DP(DP(scene->models)[0]);
    joint = hud_joint(DP(model->joint), DISC_NULL(model->anims) ? NULL : DP(DP(model->anims)[0]),
                      DISC_NULL(model->matanims) ? NULL : DP(DP(model->matanims)[0]), &n, &move, &anim);
    if (joint == NULL) {
        OSReport("hill: no crown (GmRst's panels are not the disc's)\n");
        return;
    }
    DISC_SET(joint->next, NULL);   /* this copy of the file is ours */
    DISC_SET(joint->child, NULL);
    if (move != NULL) {
        DISC_SET(move->next, NULL);
        DISC_SET(move->child, NULL);
    }
    for (i = 0; i < HILL_SLOTS; i++) {
        HSD_DObj* d;
        int first = 1;
        if (hud.icon[i] == NULL) {
            continue;
        }
        hud.crown[i] = HSD_JObjLoadJoint(joint);
        HSD_JObjAddAnimAll(hud.crown[i], move, anim, NULL);
        HSD_JObjReqAnimAll(hud.crown[i], CROWN_FRAME);
        HSD_JObjAnimAll(hud.crown[i]);
        HSD_JObjClearFlagsAll(hud.crown[i], JOBJ_HIDDEN | JOBJ_OPA | JOBJ_TEXEDGE);
        HSD_JObjSetFlagsAll(hud.crown[i], JOBJ_XLU);   /* after the icon */
        for (d = hud.crown[i]->u.dobj; d != NULL; d = d->next, first = 0) {
            if (!first) {
                d->flags |= DOBJ_HIDDEN;
            }
            d->mobj->rendermode |= RENDER_XLU | RENDER_ZMODE_ALWAYS | RENDER_NO_ZUPDATE;
            if (d->mobj->pe != NULL) {   /* the material's own depth test, or the icon under it hides half */
                d->mobj->pe->z_comp = GX_ALWAYS;
            }
            /* Its own gold: the results have lights for it, the match display has none. */
            d->mobj->rendermode = (d->mobj->rendermode & ~(RENDER_DIFFUSE | RENDER_SPECULAR | RENDER_VERTEX)) | RENDER_CONSTANT;
            if (d->mobj->tobj != NULL) {   /* its shading laid over the gold, not dimming it */
                d->mobj->tobj->flags = (d->mobj->tobj->flags & ~TEX_COLORMAP_MASK) | TEX_COLORMAP_BLEND;
                d->mobj->tobj->blending = 0.35F;
            }
            HSD_MObjCompileTev(d->mobj);   /* it was made for the other */
        }
    }
}

static void hud_digit(HSD_JObj* jobj, int value)
{
    HSD_AObj* aobj = jobj->u.dobj->mobj->tobj->aobj;
    HSD_AObjReqAnim(aobj, (f32) value);
    HSD_AObjSetRate(aobj, 0.0F);
}

static void hud_icon(int slot)
{
    HSD_TObj* tobj = hud.face[slot]->u.dobj->mobj->tobj;
    HSD_TObjReqAnimAll(tobj, gm_80168BF8(slot));   /* as the stock row's: who they are now, in their costume */
    HSD_AObjSetRate(tobj->aobj, 0.0F);
    HSD_JObjAnimAll(hud.icon[slot]);
}

static void hud_clock(int slot, int king)
{
    HSD_JObj* const* d = hud.digit[slot];
    const int left = hill_frames_left(hill_side(slot)), part = (left % 60) * 100 / 60;
    const u8 full = king >= 0 && !hill_is_king(slot) ? 184 : 255;   /* the others' step back while someone is king */
    int i;
    hud_digit(d[8], left / 600);
    hud_digit(d[9], left / 60 % 10);
    hud_digit(d[6], part / 10);
    hud_digit(d[7], part % 10);
    HSD_JObjAnimAll(hud.clock[slot]);
    for (i = 0; i < DIGITS; i++) {
        if (i >= (left < 600 ? 9 : 8) || i == 6 || i == 7) {
            HSD_JObjClearFlagsAll(d[i], JOBJ_HIDDEN);
            d[i]->u.dobj->mobj->mat->diffuse.r = d[i]->u.dobj->mobj->mat->diffuse.g = d[i]->u.dobj->mobj->mat->diffuse.b = full;
        } else {
            HSD_JObjSetFlagsAll(d[i], JOBJ_HIDDEN);
        }
    }
}

/* Where the player's percent is (if/ifall.c): the icon and the clock over it. */
static void hud_place(int slot)
{
    const Vec3* at = ifAll_GetPlayerHUDPosition(slot);
    HSD_JObjSetTranslateX(hud.icon[slot], at->x - 4.7F - HSD_JObjGetTranslationX(hud.face[slot]));
    HSD_JObjSetTranslateY(hud.icon[slot], at->y + 5.0F - HSD_JObjGetTranslationY(hud.face[slot]));
    HSD_JObjSetTranslateX(hud.clock[slot], at->x + 0.9F - DIGIT_SIZE * hud.middle.x);
    HSD_JObjSetTranslateY(hud.clock[slot], at->y + 5.1F - DIGIT_SIZE * hud.middle.y);
    HSD_JObjSetScaleX(hud.clock[slot], DIGIT_SIZE);
    HSD_JObjSetScaleY(hud.clock[slot], DIGIT_SIZE);
}

/* The king's last five seconds, as the match's own (if/iftime.c). */
static void hud_count(int king, int phase)
{
    const int left = king >= 0 && phase == HILL_PLAY && !hill_match_counts() ? hill_frames_left(king) : 0;
    const int second = left > 0 && left <= 300 ? (left + 59) / 60 : 0;
    if (hud.count == NULL) {
        return;
    }
    if (second == 0) {
        HSD_JObjSetFlagsAll(hud.count, JOBJ_HIDDEN);
    } else if (second != hud.counted) {
        HSD_JObjRemoveAnimAll(hud.count);
        lb_8000C0E8(hud.count, 5 - second, hud.count_model);
        HSD_JObjReqAnimAll(hud.count, (f32) ((300 - left) % 60));
        HSD_JObjClearFlagsAll(hud.count, JOBJ_HIDDEN);
    }
    if (second != 0) {
        HSD_JObjAnimAll(hud.count);
    }
    hud.counted = second;
}

static void hud_frame(HSD_GObj* gobj)
{
    int king, i;
    const int phase = hill_state(&king);
    for (i = 0; i < HILL_SLOTS; i++) {
        HSD_GObj* mark = ifStatus_GetHUDInfo()->players[i].next;   /* the emblem behind the percent */
        f32 lit;
        if (hud.icon[i] == NULL) {
            continue;
        }
        if (hill_is_king(i)) {
            hud.worn[i] = hud.worn[i] < 0 ? 1 : hud.worn[i] < 100 ? hud.worn[i] + 1 : 100;
        } else {
            hud.worn[i] = hud.worn[i] > 0 ? -1 : hud.worn[i] > -100 ? hud.worn[i] - 1 : -100;
        }
        hud_icon(i);
        hud_clock(i, king);
        hud_place(i);
        lit = (hud.worn[i] < 0 ? -hud.worn[i] : hud.worn[i]) / 10.0F;
        lit = lit > 1.0F ? 1.0F : lit;
        if (mark != NULL) {
            HSD_JObjGetChild((HSD_JObj*) mark->hsd_obj)->u.dobj->mobj->mat->alpha =
                0.699F + 0.3F * (hud.worn[i] > 0 ? lit : 1.0F - lit);
        }
    }
    hud_count(king, phase);
}

static void hud_draw(HSD_GObj* gobj, intptr_t pass)
{
    const u32 which = HSD_GObj_80390EB8(pass);
    int i;
    for (i = 0; i < HILL_SLOTS; i++) {
        const int worn = hud.worn[i];
        if (hud.icon[i] == NULL || ifStatus_GetHUDInfo()->players[i].flags.hide_all_digits) {
            continue;
        }
        HSD_JObjDispAll(hud.icon[i], NULL, which, 0);
        HSD_JObjDispAll(hud.clock[i], NULL, which, 0);
        if (hud.crown[i] != NULL) {   /* unseen when nobody has it: its shaders are there when it comes */
            const f32 in = worn > 0 ? (worn < CROWN_IN ? (f32) worn / CROWN_IN : 1.0F) : 1.0F;
            const f32 seen = worn > 0 ? in : 1.0F + (f32) worn / CROWN_OUT;
            const f32 size = CROWN_SIZE * (3.0F - 2.0F * in);
            const Vec3* at = ifAll_GetPlayerHUDPosition(i);
            HSD_JObjSetTranslateX(hud.crown[i], at->x - 4.7F);
            HSD_JObjSetTranslateY(hud.crown[i], at->y + 6.5F);
            HSD_JObjSetTranslateZ(hud.crown[i], 0.0F);
            HSD_JObjSetScaleX(hud.crown[i], size);
            HSD_JObjSetScaleY(hud.crown[i], size);
            HSD_JObjSetScaleZ(hud.crown[i], 0.05F);   /* round as it is, the camera would see the outer ones from the side */
            mu_alpha_scale = seen > 0.0F ? seen : 0.001F;
            HSD_JObjDispAll(hud.crown[i], NULL, which, 0);
            mu_alpha_scale = 1.0F;
        }
    }
    if (hud.count != NULL) {
        HSD_JObjDispAll(hud.count, NULL, which, 0);
    }
}

/* The match display is made (ifStock_802FAEC4). */
void mu_hill_hud_make(void)
{
    DISC_PTR(DynamicModelDesc)* stocks = NULL;
    DISC_PTR(DynamicModelDesc)* timer = NULL;
    DISC_PTR(DynamicModelDesc)* count = NULL;
    int i, k;
    if (!mu_hill_now()) {
        return;
    }
    mu_hill_hud_reset();
    lbArchive_LoadSections(*ifAll_GetArchive(), (void**) &stocks, "Stc_scemdls", (void**) &timer, "ScInfTim_scene_models",
                           (void**) &count, "tdsce", NULL);
    if (stocks == NULL || timer == NULL) {
        OSReport("hill: no icons or digits (IfAll)\n");
        return;
    }
    for (i = 0; i < HILL_SLOTS; i++) {
        DynamicModelDesc* model = DP(stocks[0]);
        const int kind = Player_GetPlayerSlotType(i);
        HSD_JObj* j;
        if (kind != Gm_PKind_Human && kind != Gm_PKind_Cpu) {
            continue;
        }
        hud.icon[i] = HSD_JObjLoadJoint(DP(model->joint));
        gm_8016895C(hud.icon[i], model, 0);
        HSD_JObjReqAnimAll(hud.icon[i], 0.0F);
        HSD_JObjAnimAll(hud.icon[i]);
        hud.face[i] = hud.icon[i]->child;
        for (j = hud.face[i]; j != NULL; j = j->next) {
            if (j == hud.face[i]) {
                HSD_JObjClearFlagsAll(j, JOBJ_HIDDEN);
            } else {
                HSD_JObjSetFlagsAll(j, JOBJ_HIDDEN);
            }
        }
        model = DP(timer[0]);
        hud.clock[i] = HSD_JObjLoadJoint(DP(model->joint));
        lb_8000C07C(hud.clock[i], 0, DP(model->anims), DP(model->matanims), DP(model->shapeanims));
        HSD_JObjReqAnimAll(hud.clock[i], 0.0F);
        HSD_JObjAnimAll(hud.clock[i]);
        for (k = 0, j = hud.clock[i]->child; k < DIGITS && j != NULL; k++, j = j->next) {
            hud.digit[i][k] = j;
        }
        hud.middle.x = 0.5F * (HSD_JObjGetTranslationX(hud.digit[i][8]) + HSD_JObjGetTranslationX(hud.digit[i][7]));
        hud.middle.y = HSD_JObjGetTranslationY(hud.digit[i][8]);
        hud.worn[i] = -100;
        mu_cosmetics_icon(mu_cosmetics_tobj(hud.face[i]), i, Player_GetPlayerCharacter(i), Player_GetCostumeId(i),
                          Player_80036394(i));   /* the skin's, as ifStock_802F98E8 */
        hud_icon(i);
        hud_clock(i, HILL_NOBODY);
        hud_place(i);
    }
    if (count != NULL) {
        hud.count_model = DP(count[0]);
        hud.count = HSD_JObjLoadJoint(DP(hud.count_model->joint));
        lb_8000C0E8(hud.count, 0, hud.count_model);
        HSD_JObjReqAnimAll(hud.count, 0.0F);
        HSD_JObjAnimAll(hud.count);
        HSD_JObjSetTranslate(hud.count, ifAll_GetTimerPosition());
        HSD_JObjSetFlagsAll(hud.count, JOBJ_HIDDEN);
    }
    hud_crowns();
    hud.gobj = GObj_Create(14, 15, 0);
    GObj_SetupGXLink(hud.gobj, hud_draw, 11, 1);
    HSD_GObj_SetupProc(hud.gobj, hud_frame, 17);
}
