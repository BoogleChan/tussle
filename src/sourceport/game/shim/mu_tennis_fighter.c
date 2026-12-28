/* The fighters on Tennis Mode's score board (mu_tennis_board.c): the results screen's own poses, the side that scored in
 * a victory pose and the others clapping, seen by a camera that never moves. The models: mu_posed.c, made with the match
 * (mu_tennis_fighter_make), and only posed and drawn while the board is up. The light is the one the game gives fighters
 * where there is no stage, the results screen included (Ground_803E06C8).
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
#include "mu_tennis.h"

char* gm_80160438(s32 ckind);         /* a character's file of the results screen's animations */

#define KINDS 27
#define POSES 4            /* 0 clapping, 1-3 the victory poses */

/* Each fighter's camera: how much of it is seen from top to bottom, in its own units, and for each pose the point in the
 * middle of the picture. Worked out from the poses: the middle of what is seen of the fighter, 15% further out than the
 * first mockup (the user). take: the poses in the order they come up; one the fighter leaves the picture in is left out. */
/* frames: how long each is (the clapping turns round by its own length: Jigglypuff's 320 is a 0 here). */
typedef struct Look { f32 height; u8 take[3]; u8 frames[4]; f32 at[POSES][2]; } Look;
static const Look looks[KINDS] = {
    { 11.0f, { 1, 2, 3 }, { 18, 120, 120, 120 }, { { 0.2f, 7.5f }, { -0.5f, 7.4f }, { 0.2f, 7.6f }, { -0.2f, 6.8f } } },   /* Mario */
    { 12.07f, { 3, 1, 2 }, { 60, 120, 120, 120 }, { { 0.2f, 9.8f }, { 1.2f, 9.8f }, { -0.5f, 9.5f }, { 1.9f, 9.8f } } },   /* Fox */
    { 11.0f, { 1, 2, 0 }, { 80, 120, 120, 120 }, { { -0.6f, 17.5f }, { 1.1f, 10.0f }, { 0.1f, 9.0f }, { -0.6f, 17.0f } } },   /* CaptainFalcon */
    { 20.0f, { 1, 2, 3 }, { 30, 120, 120, 120 }, { { -0.1f, 12.2f }, { -0.2f, 12.9f }, { -0.5f, 13.4f }, { -0.2f, 12.6f } } },   /* DonkeyKong */
    { 16.0f, { 1, 0, 0 }, { 160, 175, 175, 175 }, { { 0.0f, 9.0f }, { 0.2f, 6.0f }, { 0.0f, 6.0f }, { -1.8f, 6.0f } } },   /* Kirby */
    { 26.0f, { 1, 2, 0 }, { 40, 130, 120, 120 }, { { -0.5f, 17.1f }, { -1.0f, 21.5f }, { 0.7f, 21.5f }, { -2.2f, 20.0f } } },   /* Bowser */
    { 9.77f, { 3, 2, 1 }, { 60, 120, 120, 120 }, { { 0.6f, 10.6f }, { -0.1f, 10.5f }, { -1.3f, 11.2f }, { 0.2f, 10.4f } } },   /* Link */
    { 10.0f, { 1, 3, 2 }, { 17, 160, 93, 120 }, { { 0.0f, 10.2f }, { 0.2f, 9.9f }, { -0.1f, 9.2f }, { 0.6f, 7.6f } } },   /* Sheik */
    { 10.35f, { 1, 2, 3 }, { 15, 80, 100, 120 }, { { 0.0f, 7.4f }, { 0.0f, 7.2f }, { -0.1f, 7.4f }, { 0.2f, 6.5f } } },   /* Ness */
    { 11.0f, { 1, 2, 3 }, { 40, 150, 120, 120 }, { { -0.2f, 11.3f }, { 0.3f, 10.8f }, { 0.1f, 10.9f }, { 0.2f, 10.5f } } },   /* Peach */
    { 11.5f, { 1, 2, 3 }, { 30, 144, 120, 120 }, { { -2.0f, 5.5f }, { -4.5f, 8.0f }, { -5.2f, 5.2f }, { -0.1f, 5.0f } } },   /* IceClimbers */
    { 0.0f },   /* Nana: Popo stands for both */
    { 14.0f, { 1, 2, 3 }, { 72, 120, 120, 120 }, { { 0.2f, 9.5f }, { 0.1f, 10.3f }, { 0.1f, 9.5f }, { -0.2f, 4.4f } } },   /* Pikachu */
    { 13.0f, { 1, 2, 3 }, { 20, 100, 120, 110 }, { { -0.3f, 16.3f }, { -0.4f, 14.8f }, { -0.2f, 9.4f }, { -0.8f, 15.8f } } },   /* Samus */
    { 15.0f, { 1, 2, 3 }, { 40, 90, 120, 99 }, { { -0.1f, 11.0f }, { 0.2f, 11.0f }, { -0.6f, 10.5f }, { 0.5f, 10.5f } } },   /* Yoshi */
    { 16.0f, { 1, 2, 3 }, { 0, 100, 120, 120 }, { { 0.0f, 5.0f }, { 0.0f, 6.0f }, { 0.0f, 5.8f }, { -0.7f, 5.0f } } },   /* Jigglypuff */
    { 14.0f, { 1, 2, 3 }, { 130, 100, 120, 120 }, { { -1.1f, 12.3f }, { 0.1f, 12.0f }, { 0.7f, 11.3f }, { -0.2f, 17.2f } } },   /* Mewtwo */
    { 11.5f, { 2, 3, 0 }, { 120, 100, 120, 120 }, { { -0.1f, 7.4f }, { 2.6f, 3.0f }, { 0.5f, 7.4f }, { -0.1f, 7.3f } } },   /* Luigi */
    { 9.77f, { 3, 1, 2 }, { 56, 120, 120, 120 }, { { -1.7f, 12.0f }, { -2.0f, 11.6f }, { -1.9f, 12.4f }, { 1.0f, 12.2f } } },   /* Marth */
    { 11.0f, { 1, 2, 3 }, { 40, 120, 155, 130 }, { { 0.2f, 11.0f }, { 0.2f, 10.8f }, { 0.2f, 10.5f }, { 0.0f, 10.9f } } },   /* Zelda */
    { 11.0f, { 1, 3, 2 }, { 60, 120, 120, 120 }, { { 0.7f, 11.6f }, { 0.7f, 11.6f }, { -1.2f, 10.8f }, { 0.1f, 11.4f } } },   /* YoungLink */
    { 11.0f, { 1, 2, 3 }, { 120, 120, 120, 120 }, { { 0.1f, 7.5f }, { -0.5f, 7.2f }, { 0.6f, 7.8f }, { -0.2f, 6.8f } } },   /* DrMario */
    { 12.07f, { 3, 1, 0 }, { 50, 152, 120, 120 }, { { 0.7f, 9.8f }, { -1.0f, 7.6f }, { -1.8f, 4.6f }, { -0.2f, 9.7f } } },   /* Falco */
    { 19.0f, { 1, 3, 0 }, { 144, 120, 126, 133 }, { { -1.7f, 10.0f }, { -0.3f, 10.0f }, { -0.2f, 10.0f }, { 0.5f, 11.0f } } },   /* Pichu */
    { 17.0f, { 1, 2, 3 }, { 30, 140, 150, 120 }, { { 0.0f, 6.3f }, { 0.3f, 6.3f }, { 0.2f, 6.2f }, { -0.7f, 7.75f } } },   /* GameAndWatch: by his joints in the game */
    { 13.0f, { 3, 2, 1 }, { 80, 80, 110, 139 }, { { -1.0f, 17.5f }, { 1.0f, 16.0f }, { -1.6f, 16.5f }, { 0.5f, 17.5f } } },   /* Ganondorf */
    { 10.0f, { 2, 3, 0 }, { 56, 100, 125, 105 }, { { -1.5f, 12.2f }, { -3.5f, 7.9f }, { 1.0f, 12.1f }, { 0.3f, 10.7f } } },   /* Roy */
};

static struct {
    PosedModel model[4][2];   /* a card's; the second Sheik beside Zelda */
    HSD_CObj* cobj;
    HSD_LObj* lights;
} posed;

int mu_tennis_pose_frames(int kind, int pose)
{
    return kind >= 0 && kind < KINDS ? looks[kind].frames[pose & 3] : 0;
}

int mu_tennis_pose_pick(int kind, int nth)
{
    const u8* take;
    int n = 0;
    if (kind < 0 || kind >= KINDS) {
        return 1;
    }
    take = looks[kind].take;
    while (n < 3 && take[n] != 0) {
        n++;
    }
    return n == 0 ? 1 : take[nth % n];
}

static void model_load(PosedModel* m, Fighter* fp, int character)
{
    UnkCostumeStruct* costume;
    PosedSource src;
    int i;
    if (fp == NULL || fp->kind < 0 || fp->kind >= KINDS || looks[fp->kind].height == 0.0f || fp->x108_costume_joint == NULL) {
        return;
    }
    costume = mu_ftData_costume(fp);
    memset(&src, 0, sizeof src);
    src.kind = fp->kind;
    src.costume = fp->costume_id;
    src.data = fp->ft_data;
    src.joint = fp->x108_costume_joint;
    src.archive = costume != NULL ? costume->x14_archive : NULL;
    for (i = 0; i < POSED_PARTS; i++) {
        src.part[i] = (s8) fp->x5F4_arr[i].prev;
    }
    src.poses = 1 << POSED_LOSE;
    for (i = 0; i < 3; i++) {
        src.poses |= 1u << looks[fp->kind].take[i];
    }
    src.results = gm_80160438(character);
    mu_posed_load(m, &src);
}

void mu_tennis_fighters_clear(void)
{
    int i;
    memset(&posed, 0, sizeof posed);
    mu_posed_common(NULL);   /* a match has the tables */
    for (i = 0; i < 4; i++) {
        posed.model[i][0].kind = posed.model[i][1].kind = -1;
    }
}

void mu_tennis_fighter_make(int card, int slot)
{
    int i;
    if (posed.cobj == NULL) {
        void* const stage_lights = stage_info.map_plit;
        posed.cobj = HSD_CObjAlloc();
        HSD_CObjSetEyePosition(posed.cobj, &(Vec3) { 0.0f, 0.0f, 100.0f });
        HSD_CObjSetInterest(posed.cobj, &(Vec3) { 0.0f, 0.0f, 0.0f });
        stage_info.map_plit = NULL;   /* the lights of a place that has none of its own */
        posed.lights = lb_80011AC4(Ground_801C49B4());
        stage_info.map_plit = stage_lights;
    }
    for (i = 0; i < 2; i++) {
        HSD_GObj* gobj = Player_GetEntityAtIndex(slot, i);
        Fighter* fp = gobj != NULL ? GET_FIGHTER(gobj) : NULL;
        if (i == 0 || (fp != NULL && (fp->kind == Ft_Kind_Seak || fp->kind == Ft_Kind_Zelda))) {
            model_load(&posed.model[card][i], fp,
                       fp == NULL                  ? 0
                       : fp->kind == Ft_Kind_Seak  ? CKind_Seak
                       : fp->kind == Ft_Kind_Zelda ? CKind_Zelda
                                                   : Player_GetPlayerCharacter(slot));
        }
    }
}

/* A card's fighter in the box x0 y0 - x1 y1 (pixels of 640x480), wide: the box's own width over its height. The current
 * camera is ended, and is the caller's to set again. */
void mu_tennis_fighter_draw(int card, int kind, int pose, f32 frame, const f32* box, f32 wide, GXColor back, f32 alpha)
{
    PosedModel* m = &posed.model[card][posed.model[card][1].kind == kind ? 1 : 0];
    const Look* look;
    PosedScript script;
    HSD_RectF32 view;
    Vec3 eye, at;
    if (m->kind < 0 || m->root == NULL || posed.cobj == NULL || alpha <= 0.002f) {
        return;
    }
    look = &looks[m->kind];
    if (m->tree[pose] != NULL) {
        const f32 end = m->tree[pose]->frames - 0.02f;   /* the last frame stays */
        frame = pose == 0 ? fmodf(frame, m->tree[pose]->frames) : frame > end ? end : frame;
    }
    mu_posed_script(m, pose, frame, &script);
    mu_posed_set(m, pose, frame, &script);

    at.x = eye.x = look->at[pose][0];
    at.y = eye.y = look->at[pose][1];
    at.z = 0.0f;
    eye.z = look->height * 0.5f / 0.17632698f;   /* tan 10 */
    HSD_CObjSetEyePosition(posed.cobj, &eye);
    HSD_CObjSetInterest(posed.cobj, &at);
    HSD_CObjSetNear(posed.cobj, 1.0f);
    HSD_CObjSetFar(posed.cobj, 1000.0f);
    HSD_CObjSetPerspective(posed.cobj, 20.0f, wide);
    view.xmin = box[0];
    view.ymin = box[1];
    view.xmax = box[2];
    view.ymax = box[3];
    HSD_CObjSetViewportf(posed.cobj, &view);
    HSD_CObjSetScissorx4(posed.cobj, (u16) (box[0] + 0.5f), (u16) (box[2] + 0.5f), (u16) (box[1] + 0.5f), (u16) (box[3] + 0.5f));
    if (!HSD_CObjSetCurrent(posed.cobj)) {
        return;
    }
    back.a = (u8) (255.0f * alpha);
    mu_posed_back(back);
    HSD_LObj_803668EC(posed.lights);
    HSD_LObjSetupInit(posed.cobj);
    mu_posed_draw(m, pose, frame, &script, alpha);
    HSD_CObjEndCurrent();
}
