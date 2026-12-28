/* The online settings, inside: what their files share (docs/online-settings-mockup-2026-12-24.md). mu_online_settings.c has what
 * the buttons do, mu_online_settings_pages.c the pages, mu_online_settings_photos.c the pictures of a match on them,
 * mu_online_settings_stage.c the fighters in those, mu_online_settings_words.c the words made of the disc's letters.
 * SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef MU_ONLINE_SETTINGS_SHIM_H
#define MU_ONLINE_SETTINGS_SHIM_H
#include <Runtime/platform.h>
#include <mu_online_settings.h>
#include "mu_video.h"          /* vm_box, vm_text, the sheet and the movements */
#include "mu_controllers.h"    /* mc_text, mc_sign, mc_cap */
struct HSD_JObj;
struct HSD_GObj;
struct HSD_ImageDesc;

enum { OP_GONE = -2, OP_LIST = -1, OP_DELAY, OP_SLIPPI, OP_RECOMP, OP_SECTIONS, OP_YOUGAME = OP_SECTIONS };
/* What the stick can stand on: the settings by the host's numbers, and the two accounts. */
enum { OR_ACCOUNT = MU_ONLINE_SETTINGS, OR_YOUGAME, OR_COUNT };
enum { ASK_NONE, ASK_SLIPPI, ASK_YOUGAME };

typedef struct {
    int on, mint;
    int t;                   /* frames, for what moves by itself */
    int page, sec, row;
    int at, out, out_at, back, cool;
    int since[OP_SECTIONS];  /* the list's rows: frames since each was chosen or left */
    int grab, was;           /* a setting held, or -1, and the value it had */
    int about, ask, ask_at, yes;
    int full, leave, ping, pressed;   /* Try it: frames B has been held, the ping chosen, frames since A */
    int no, on_at, tapped;   /* frames since a shake of the head, since the row was chosen, since a key was pressed */
    int panel_left;          /* frames left on the frame of the menu it goes back to */
    int v[OR_COUNT], old[OR_COUNT], k[OR_COUNT], way[OR_COUNT];   /* values, the ones before, frames since, which way */
    f32 box[OR_COUNT][4];    /* where each is on its page: x0 x1 y0 y1 */
    u8 has[OR_COUNT];
    MuOnlineStatus s;
    int slippi_now, yougame_at;   /* the account as Slippi's menu last heard it; frames since YouGame's state changed */
    struct HSD_GObj* gobj;
    struct HSD_JObj *plates, *cursor, *rule, *digits, *box_model, *key, *warning, *no_key, *yes_key;
} OsMenu;
extern OsMenu O;

int os_live(int page, u8* list);         /* the rows of a page, in order */
int os_choices(int row);                 /* how many values, from os_low on */
int os_low(int row);
const char* os_word(int row, int v);     /* "ON", "3" */
const char* os_name(int row);            /* "Online delay" */
void os_say(int row, char* to);          /* the line under the page */
void os_yougame_says(char* to);
int os_auto(void);                       /* Auto delay's number at O.ping */
int os_used(void);

/* ---- the pages ---- */
void os_mc(const char* s, f32 x, f32 y, f32 w, int rgb, f32 k, int how, f32 z);   /* y: about the line's middle */
void os_draw(struct HSD_GObj* gobj, intptr_t pass);
void os_panel(struct HSD_JObj* panel);
void os_panel_back(struct HSD_JObj* panel);

/* ---- pictures of a match (mu_online_settings_photos.c): 640 by 480 at x, y, half as wide as hw; cut: how much of its height is seen ---- */
void os_photo(int row, f32 x, f32 y, f32 hw, f32 cut);
void os_try_it(void);

/* ---- fighters (mu_online_settings_stage.c) ---- */
enum { OF_FOX, OF_SKIN, OF_MARTH, OF_COUNT };
enum { OF_WAIT, OF_JAB, OF_MOVES };
void os_stage_open(void);
void os_stage_close(void);
void os_stage_step(void);                /* every frame: what has come off the disc is made into models */
f32 os_length(int who, int move);        /* in frames, 0: not there yet */
/* A picture's own camera: `whole` is where all of its 640 by 480 would be on the screen, `seen` the part shown (x0 y0 x1 y1, in the
 * screen's 640 by 480). os_stand: feet at x, y of the picture, a unit of the game `px` of its pixels, way 1 facing right, -1 left. */
int os_stage_begin(const f32* whole, const f32* seen);
void os_stand(int who, int move, f32 frame, f32 x, f32 y, f32 px, int way);
void os_stage_end(void);

/* ---- words ---- */
enum { OW_ONLINE, OW_SETTINGS, OW_DELAY, OW_SLIPPI, OW_RECOMP, OW_YOUGAME, OW_COUNT };
int os_words(void);
struct HSD_ImageDesc* os_label(int i);
struct HSD_ImageDesc* os_title(int i);
struct HSD_ImageDesc* os_rule_name(int row);   /* the Delay page's names in Custom Rules' letters */
/* The window's picture beside a list: 0 to 2 a section's, 3 the list's own. frame: Screen Display's, for its edge and icons. */
struct HSD_ImageDesc* os_next(int i, const struct HSD_ImageDesc* frame);
int mu_rules_label(const char* text, const void* table, unsigned char* px);   /* mn/mnmainrule.c: 152 by 16, I4 */
#endif
