#ifndef _EGGS_H_
#define _EGGS_H_

#include "../MexTK/mex.h"
#include "events.h"
#ifdef MU_NATIVE
#include "mu_egg_rules.h"
#endif

enum options_main
{
    OPT_RETRY,
    OPT_FREEPRACTICE,
#ifdef MU_NATIVE
    OPT_SCORING,
#endif
    OPT_DAMAGETHRESHOLD,
    OPT_SCALE,
    OPT_VELOCITY,
    OPT_COLLISION,
    OPT_EXIT,

    OPT_COUNT
};

void StartFreePractice(GOBJ *gobj);
GOBJ *Egg_Spawn(int egg);
#ifdef MU_NATIVE
void Egg_OnChangeScoring(GOBJ *menu, int value);
#endif
void Exit(GOBJ *menu);
void Retry(GOBJ *menu);
void Egg_OnChangeSize(GOBJ *menu, int value);
void ChangeHitDisplay(GOBJ *menu_gobj, int value);
void Event_Init(GOBJ *gobj);
float RandomRange(float low, float high);
int Egg_OnTakeDamage(GOBJ *gobj);
void Event_Think(GOBJ *event);

static GXColor text_gold = {255, 211, 0, 255};
static GXColor text_white = {255, 255, 255, 255};

static float EggOptions_Size[] = {1.0f, .5f, 2.0f};
static const char *EggOptions_SizeText[] = {"Normal", "Small", "Large"};

#ifdef MU_NATIVE
static const char *EggOptions_ScoringText[MU_EGG_MODES] = {"Race", "Co-op", "One Egg Each"};
#endif

static EventOption Options_Main[OPT_COUNT] = {
    {
        .kind = OPTKIND_FUNC,
        .name = "Retry",
        .desc = { "Retry this event. Pressing Z while paused also does this." },
        .OnSelect = Retry
    },
    {
        .kind = OPTKIND_FUNC,
        .name = "Enable Free Practice",
        .desc = { "Start Free Practice mode." },
        .OnSelect = StartFreePractice
    },
#ifdef MU_NATIVE
    {
        // several players only (Event_Init)
        .kind = OPTKIND_STRING,
        .value_num = MU_EGG_MODES,
        .name = "Scoring",
        .desc = {"Race: whoever breaks the egg scores.",
                 "Co-op: everyone breaks eggs for one count.",
                 "One Egg Each: only your own egg counts."},
        .values = EggOptions_ScoringText,
        .disable = 1,
        .OnChange = Egg_OnChangeScoring
    },
#endif
    {
        .kind = OPTKIND_INT,
        .name = "Egg Damage Threshold",
        .desc = { "Adjust the minimum damage needed to break an egg." },
        .val = 12,
        .format = "%d",
        .value_min = 0,
        .value_num = 200,
        .disable = 1
    },
    {
        .kind = OPTKIND_STRING,
        .value_num = countof(EggOptions_SizeText),
        .name = "Egg Scale",
        .desc = { "Adjust egg size." },
        .values = EggOptions_SizeText,
        .disable = 1,
        .OnChange = Egg_OnChangeSize
    },
    {
        .kind = OPTKIND_TOGGLE,
        .name = "Egg Spawn Velocity",
        .desc = { "Toggle whether eggs spawn with vertical velocity." },
        .val = 1,
        .disable = 1
    },
    {
        .kind = OPTKIND_TOGGLE,
        .name = "Fighter Collision",
        .desc = {"Toggle hitbox and hurtbox visualization.",
                 "Hurtboxes: yellow=hurt, purple=ungrabbable, blue=shield.",
                 "Hitboxes: (by priority) red, green, blue, purple."},
        .disable = 1,
        .OnChange = ChangeHitDisplay,
    },
    {
        .kind = OPTKIND_FUNC,
        .name = "Exit",
        .desc = { "Return to the Event Select Screen." },
        .OnSelect = Exit,
    },
};
static EventMenu Menu_Main = {
    .name = "Eggs-ercise",
    .option_num = countof(Options_Main),
    .options = Options_Main,
};

#endif // _EGGS_H_
