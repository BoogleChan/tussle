/* The effects of a posed model (mu_posed.c) away from any match: Mario's fire, Bowser's landing, Samus's shots, Zelda's
 * magic, the light a sword leaves. The game's own code makes and moves them all; what is here gives it what it expects:
 *
 * - a fighter to ask: a stand-in with only the fields the effects read (its joints, file, size), in no list of the game;
 * - the effect files, which the character select has no use for otherwise: the common one, and Zelda's (the only fighter
 *   whose results poses have effects of her own file);
 * - a place each: the particles of all are in one list by a number of theirs, 4 to 7 here, so that a door draws its own.
 *
 * The match's random numbers are put back after every use.
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include <string.h>
#include <melee/ef/efasync.h>
#include <melee/ef/efdata.h>
#include <melee/ef/eflib.h>
#include <melee/ef/types.h>
#include <melee/ft/ftafterimage.h>
#include <melee/ft/types.h>
#include <melee/lb/types.h>
#include <mu_native.h>
#include <sysdolphin/baselib/displayfunc.h>
#include <sysdolphin/baselib/generator.h>
#include <sysdolphin/baselib/gobj.h>
#include <sysdolphin/baselib/gobjgxlink.h>
#include <sysdolphin/baselib/gobjplink.h>
#include <sysdolphin/baselib/gobjproc.h>
#include <sysdolphin/baselib/jobj.h>
#include <sysdolphin/baselib/memory.h>
#include <sysdolphin/baselib/particle.h>
#include <sysdolphin/baselib/psdisp.h>
#include <sysdolphin/baselib/psstructs.h>
#include <sysdolphin/baselib/random.h>
#include <sysdolphin/baselib/state.h>
#include "mu_posed_fx.h"

extern HSD_Particle* hsd_804D0908[16];
extern EF_DAT_Entry efAsync_DatEntries[EF_DAT_FILE_MAX + 1];
void ftAction_80071028(Fighter_GObj* gobj, CommandInfo* cmd);
void ftCo_800C2600(Fighter_GObj* gobj, u32 pass);
void ftCo_800C2FD8(Fighter_GObj* gobj);

enum { BONES = 140, PLACE = 4, PLACES = 4, FILE_COMMON = 0, FILE_ZELDA = 17 };

struct PosedFx {
    HSD_GObj gobj;            /* the stand-in; the effects' owner */
    Fighter fighter;
    FighterBone bone[BONES];
    PosedModel* m;
    int place;
};

static struct { int on; u32 dice; } fx_all;
MU_EXCLUSIONS(posed_fx, MU_EXCLUDE(fx_all))

static u32 dice_ours(void)
{
    const u32 game = *HSD_RandSeedPtr;
    *HSD_RandSeedPtr = fx_all.dice;
    return game;
}

static void dice_back(u32 game)
{
    fx_all.dice = *HSD_RandSeedPtr;
    *HSD_RandSeedPtr = game;
}

int mu_posed_fx_enter(void)
{
    static const int files[2] = { FILE_COMMON, FILE_ZELDA };
    int link, i;
    efLib_Init();
    for (link = HSD_GOBJ_PLINK_EFFECT_UNK0; link <= HSD_GOBJ_PLINK_EFFECT_UNK1; link++) {   /* what moves and draws a match's */
        HSD_GObj *g = HSD_GObjPLinkHead[link], *next;
        for (; g != NULL; g = next) {
            next = g->next;
            if (g->classifier == HSD_GOBJ_CLASS_EFFECT && g->user_data == NULL) {
                HSD_GObjFree(g);
            }
        }
    }
    for (i = 0; i < 2; i++) {
        efAsync_LoadSync(files[i]);
    }
    fx_all.dice = (u32) OSGetTime();
    fx_all.on = efAsync_DatEntries[FILE_COMMON].data != NULL && efAsync_DatEntries[FILE_ZELDA].data != NULL;
    return fx_all.on;
}

void mu_posed_fx_leave(void)   /* the scene's memory goes with it: nothing may be left in the lists that are searched */
{
    int i;
    if (!fx_all.on) {
        return;
    }
    fx_all.on = 0;
    hsd_8039D354(0);
    hsd_80398A08(0);
    for (i = 0; i < EF_DAT_FILE_MAX; i++) {
        efAsync_DatEntries[i].data = NULL;
    }
}

PosedFx* mu_posed_fx_make(PosedModel* m, int place)
{
    PosedFx* fx;
    Fighter* fp;
    int i;
    if (!fx_all.on || m->root == NULL || (fx = HSD_MemAlloc(sizeof *fx)) == NULL) {
        return NULL;
    }
    memset(fx, 0, sizeof *fx);
    fx->m = m;
    fx->place = PLACE + place;
    fp = &fx->fighter;
    fx->gobj.classifier = HSD_GOBJ_CLASS_FIGHTER;
    fx->gobj.obj_kind = HSD_GObj_JObjKind;
    fx->gobj.hsd_obj = m->root;
    fx->gobj.user_data = fp;
    fp->gobj = &fx->gobj;
    fp->kind = m->kind;
    fp->player_idx = 6;       /* no player's: a skin's effects are a match's */
    fp->ft_data = m->data;
    fp->dat_attrs = DP(m->data->ext_attr);
    fp->parts = fx->bone;
    fp->x34_scale.x = fp->x34_scale.y = fp->x34_scale.z = 1.0f;
    fp->facing_dir = 0.0f;    /* as the results screen has it */
    fp->ground_or_air = GA_Ground;
    fp->coll_data.floor.normal.y = 1.0f;
    fp->x2100 = -1;
    for (i = 0; i < BONES; i++) {
        fx->bone[i].joint = mu_posed_bone(m, i);
    }
    return fx;
}

/* The particles and their makers of one place, or (place < 0) of none of ours. */
static void sweep(int place)
{
    HSD_Generator *g, *next;
    int link;
    for (g = hsd_804D78FC; g != NULL; g = next) {
        next = g->next;
        if (place < 0 ? g->linkNo < PLACE : g->linkNo == place) {
            hsd_8039D0A0(g);
            hsd_8039D4DC(g);
        }
    }
    for (link = place < 0 ? 0 : place; link <= (place < 0 ? PLACE - 1 : place); link++) {
        HSD_Particle* p;
        for (p = hsd_804D0908[link]; p != NULL; p = p->next) {   /* their maker is gone: they go in the next frame */
            p->cmdWait = 0;
            p->size = 0.0f;
            p->life = 1;
        }
    }
}

static void adopt(const PosedFx* fx)   /* what the game made just now is this place's */
{
    HSD_Generator* g;
    for (g = hsd_804D78FC; g != NULL; g = g->next) {
        if (g->linkNo < PLACE) {
            g->linkNo = (u8) fx->place;
        }
    }
}

static int is_ours(const HSD_GObj* g, const PosedFx* fx)
{
    return g->classifier == HSD_GOBJ_CLASS_EFFECT && g->user_data != NULL &&
           ((const EF_Effect*) g->user_data)->parent_gobj == &fx->gobj;
}

void mu_posed_fx_clear(PosedFx* fx)
{
    if (fx == NULL || !fx_all.on) {
        return;
    }
    fx->fighter.x2100 = -1;
    efAsync_QueueClear(&fx->fighter.x60C);
    efLib_DestroyAll(&fx->gobj);
    sweep(fx->place);
}

void mu_posed_fx_free(PosedFx* fx)
{
    if (fx != NULL) {
        mu_posed_fx_clear(fx);
        HSD_Free(fx);
    }
}

void mu_posed_fx_step(PosedFx* fx, const PosedScript* s)
{
    Fighter* fp;
    HSD_GObj *g, *next;
    u32 game;
    int i, link;
    if (fx == NULL || !fx_all.on) {
        return;
    }
    fp = &fx->fighter;
    game = dice_ours();
    sweep(-1);   /* the select's own models have none */
    for (i = 0; i < s->effects; i++) {
        CommandInfo cmd;
        memset(&cmd, 0, sizeof cmd);
        cmd.u = (void*) s->effect[i];
        ftAction_80071028(&fx->gobj, &cmd);
    }
    efAsync_QueueFlush(&fx->gobj, &fp->x60C);
    for (link = HSD_GOBJ_PLINK_EFFECT_UNK0; link <= HSD_GOBJ_PLINK_EFFECT_UNK1; link++) {
        for (g = HSD_GObjPLinkHead[link]; g != NULL; g = next) {
            next = g->next;
            if (!is_ours(g, fx)) {
                continue;
            }
            if (g->gx_link != HSD_GOBJ_GXLINK_NONE) {   /* new: moved and drawn from here */
                HSD_GObjGXLink_8039084C(g);
                HSD_GObjProc_RemoveAllProcs(g);
            }
            efLib_Update(g);
        }
    }
    adopt(fx);
    if (s->trail != 0) {   /* the script turned it on or off on this frame */
        fp->x2100 = s->trail > 0 ? 0 : -1;
        fp->x2101_bits_0to6 = 0;
        fp->x2101_bits_8 = 0;
    }
    if (fp->x2100 >= 0) {
        ftCo_800C2FD8(&fx->gobj);
    }
    dice_back(game);
}

void mu_posed_fx_run(void)
{
    const u32 others = 0xFF0F0000;
    u32 game;
    if (!fx_all.on) {
        return;
    }
    game = dice_ours();
    hsd_8039CEAC(others);
    hsd_8039EE24(others);
    dice_back(game);
}

void mu_posed_fx_draw(PosedFx* fx)
{
    HSD_GObj* g;
    int link;
    if (fx == NULL || !fx_all.on) {
        return;
    }
    if (fx->fighter.x2100 > 1) {
        ftCo_800C2600(&fx->gobj, 2);
    }
    for (link = HSD_GOBJ_PLINK_EFFECT_UNK0; link <= HSD_GOBJ_PLINK_EFFECT_UNK1; link++) {
        for (g = HSD_GObjPLinkHead[link]; g != NULL; g = g->next) {
            if (is_ours(g, fx)) {
                HSD_JObjDispAll(g->hsd_obj, NULL, 7, 0);
            }
        }
    }
}

void mu_posed_fx_particles(int place)
{
    if (!fx_all.on || hsd_804D0908[PLACE + place] == NULL) {
        return;
    }
    HSD_StateSetColorUpdate(1);
    psDispParticles(1u << (PLACE + place), 0);
    psDispParticles(1u << (PLACE + place), 1);
    psDispParticles(1u << (PLACE + place), 2);
    HSD_StateInvalidate(-1);
}
