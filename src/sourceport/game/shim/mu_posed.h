/* A fighter's model posed by the results screen's animations or its idle, away from any match (mu_posed.c).
 * SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef MU_POSED_H
#define MU_POSED_H
#include <melee/ft/types.h>
#include <sysdolphin/baselib/jobj.h>

enum { POSED_LOSE = 0, POSED_WIN1 = 1, POSED_WIN2 = 2, POSED_WIN3 = 3,
       POSED_SELECTED = 4,   /* on the disc beside them for every fighter */
       POSED_WAIT = 5, POSED_POSES = 6 };
enum { POSED_PARTS = 11, POSED_HANDS = 5, POSED_FACES = 5, POSED_EFFECTS = 6 };

/* What a model is made from. Its files stay in memory, the caller's, as long as the model does. */
typedef struct PosedSource {
    int kind, costume;            /* a FighterKind; the vanilla costume, or the one an added costume is made on */
    ftData* data;                 /* PlXx.dat's */
    HSD_Joint* joint;             /* the costume file's */
    HSD_MatAnimJoint* faces;      /* that file's pictures of the eyes; NULL: they stay as they are */
    HSD_Archive* archive;         /* that file (Jigglypuff's hats) */
    s8 part[POSED_PARTS];         /* the variant of each part it starts with, -1 none */
    u32 poses;                    /* which to load, a bit each */
    const char* results;          /* the file of the results screen's animations */
    u32 results_at;               /* where this fighter's start in its data (Nana's are behind Popo's) */
    const char* actions;          /* PlXxAJ.dat, for the idle */
    ftData* idle;                 /* whose list the idle is in; NULL: its own */
} PosedSource;

typedef struct PosedModel {
    int kind;                 /* a FighterKind; -1 none */
    HSD_JObj* root;
    HSD_JObj* turn;           /* mu_posed_turn's, above the root */
    int joints, dobjs, parts;
    HSD_JObj** joint;         /* depth first, as the animations count them */
    HSD_Joint** rest;
    HSD_DObj** dobj;          /* in the order the part lists count them */
    s8 part[POSED_PARTS];
    FtPartsVisLookup *shown, *outline;
    ftData* data;
    FigaTree* tree[POSED_POSES];
    const u8* script[POSED_POSES];
    void* pose_data[POSED_POSES];
    HSD_JObj* hat;
    int hat_joint;
    HSD_JObj *item[2], *item_hold;
    Vec3 item_scale[2];
    int item_hand, item_poses;
    f32 depth;                /* Mr. Game & Watch's width; 0 the others */
    f32 size;                 /* mu_posed_size's */
    HSD_TObj* face[POSED_FACES];
    s16 face_now[POSED_FACES];
    int faces;
} PosedModel;

typedef struct PosedScript {
    s8 part[POSED_PARTS];
    s8 hand[POSED_HANDS];
    u8 item;
    u8 hidden;                /* it isn't seen for a while (Falco in the air) */
    s8 trail;                 /* a sword's light goes on (1) or off (-1) on this very frame */
    u8 effects;               /* the effects and sounds that start on this very frame */
    const u8* effect[POSED_EFFECTS];
    u8 sounds;
    struct { int id; u8 vol, pan, of; const u8* any; } sound[4];   /* any: one of these `of` */
    s16 face[POSED_FACES];
} PosedScript;

void mu_posed_common(void* const* tables);   /* PlCo.dat's table, where no match has loaded it; NULL: the match's */
void mu_posed_load(PosedModel* m, const PosedSource* src);
void mu_posed_free(PosedModel* m);
void mu_posed_size(PosedModel* m, f32 size);   /* as large as the game has it (ftCo_DatAttrs), once a turn is set */
HSD_JObj* mu_posed_bone(const PosedModel* m, int bone);   /* the joint a fighter's bone is, NULL: none */
void mu_posed_turn(PosedModel* m, f32 angle, f32 beside);
void mu_posed_script(const PosedModel* m, int pose, f32 frame, PosedScript* s);   /* what the script has done by then */
void mu_posed_set(PosedModel* m, int pose, f32 frame, const PosedScript* s);
void mu_posed_between(PosedModel* m, int from, f32 from_frame, int pose, f32 frame, f32 u, const PosedScript* s);
void mu_posed_back(GXColor c);               /* the box behind it, and its depth cleared */
void mu_posed_draw(PosedModel* m, int pose, f32 frame, const PosedScript* script, f32 alpha);
#endif
