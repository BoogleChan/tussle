/* Training CE's event menu, inside: what its files share (docs/event-menu-2026-12-24.md). mu_event_menu.c has the buttons and
 * the panel, mu_event_draw.c the page, mu_event_pad.c the controller, mu_event_stage.c the example on the television and what
 * is read off the disc, mu_event_host.c the program's side of it. Its places are the mockup's, in 640 by 480. SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef MU_EVENT_MENU_SHIM_H
#define MU_EVENT_MENU_SHIM_H
#include <Runtime/platform.h>
#include "mu_event_host.h"
struct HSD_GObj;
struct HSD_JObj;

typedef struct {                      /* a frame of the television's recorded example */
    int length;                       /* the clip's frames */
    f32 stick[2], c[2];
    int lit;                          /* the same buttons and sticks for me_pad */
    int over;                         /* it has ended, and its end has stayed */
} MePlayed;

/* an event as it is shown: with a fighter's own cast in the Characters tab, `who` (me_who's), else -1 */
typedef struct { s16 event, who; } MeShown;

typedef struct {
    int on;
    int t;                   /* frames, for what moves by itself */
    int at;                  /* since the page came; the buttons work from 20 */
    int tab, old_tab, tab_at;
    int row, row_at;
    int fig, fig_at, into;   /* the Characters tab: the fighter (me_who's), and 1 among their events */
    int rows[8];             /* each tab's row */
    int since_l, since_r;    /* frames since a trigger was pressed */
    MeShown shown;           /* on the television, how far it is open (5: all), and its frame */
    int win, demo;
    MePlayed played;         /* what it shows now */
    int out;                 /* frames since the menu left, 0 while it is here */
    int rest;                /* frames since the cursor moved */
    char score[16];
    int timed;
    struct HSD_GObj* gobj;
    struct HSD_JObj* bar;    /* the score bar and the character button */
} MeMenu;
extern MeMenu E;

int me_rows(int tab);                 /* how many events the tab lists now */
int me_event_at(int tab, int row);
int me_icons(void);                   /* a fighter is being chosen */
int me_has(int fig);                  /* how many events are that fighter's */

/* ---- drawing (mu_event_draw.c): colours 0 to 1; places go through the map, the page's unless set ---- */
typedef struct { f32 r, g, b; } MeRgb;
#define ME_Z 17.2f
#define ME_U 0.0534206f               /* the scene's units to a pixel there: 2 (51 - Z) tan(41.539 / 2) / 480 */
extern const MeRgb me_white, me_line_color;
void me_map(f32 kx, f32 x0, f32 ky, f32 y0, f32 z);   /* x kx + x0, y ky + y0 */
void me_map_page(void);
void me_screen(f32* x, f32* y);       /* a place of the page in the picture's own 640 by 480 */
MeRgb me_rgb(f32 r, f32 g, f32 b);
MeRgb me_times(MeRgb c, f32 k);
void me_poly(const f32 (*p)[2], int n, MeRgb c, f32 a);
void me_box(f32 x0, f32 y0, f32 x1, f32 y1, MeRgb c, f32 a);
void me_line(const f32 (*p)[2], int n, f32 wide, MeRgb c, f32 a);
void me_tint(MeRgb c, f32 a);
void me_quad(f32 x0, f32 y0, f32 x1, f32 y1, f32 u0, f32 v0, f32 u1, f32 v1);   /* the picture set, in the way set */
f32 me_text(const char* s, f32 x, f32 y, f32 k, int al, f32 w, MeRgb c, f32 a);   /* al: 0 left, 1 middle, 2 right; w: no wider, 0 any */
int me_draw_open(void);               /* the pictures the page is made of: 0 when they aren't the ones expected */
void me_draw(struct HSD_GObj* gobj, intptr_t pass);

/* ---- the controller (mu_event_pad.c) ---- */
enum { ME_LIT_STICK = 1 << 12, ME_LIT_C = 1 << 13 };   /* and a bit for each of the generated table's twelve */
void me_pad(f32 x0, f32 y0, f32 x1, f32 y1, int lit, const f32* stick, const f32* c);

/* ---- the television's recorded example, and the disc's files (mu_event_stage.c) ---- */
void me_stage_open(void);
void me_stage_close(void);
void me_stage_step(void);             /* every frame: what has come off the disc */
struct MeClip;
const struct MeClip* me_clip_of(MeShown s);   /* the generated table's */
int me_clip_frame(MeShown s, int demo);
/* Once a frame: the example wanted at that frame of the television's, in `box` (x0 y0 x1 y1 of the picture's own 640 by 480),
 * 0 dark to 1. 0: there is none, 1: not ready, 2: ready, and `out` is there. */
int me_clip_step(MeShown s, int demo, const f32* box, f32 bright, MePlayed* out);
void me_television_box(f32* box);     /* where it is, open (mu_event_draw.c) */
int me_icon(int character, int grey, f32 x0, f32 y0, f32 x1, f32 y1, f32 v);   /* 0: not here yet */
enum { ME_TAG_CPU, ME_TAG_HMN, ME_TAG_NA };
int me_tag(int which, f32 x0, f32 y0, f32 x1, f32 y1);
#endif
