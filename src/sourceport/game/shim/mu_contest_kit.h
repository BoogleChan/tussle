/* The drawing kit of the contest's screens (mu_contest_screens.c): Tournament mode's own parts at any size, the game's
 * text, and the fighters' portraits and stock icons, all from the player's disc. Places are the 640x480 picture's
 * pixels, y down, on the z = 0 plane of Tournament's camera. The same kit in a browser, where the look was agreed:
 * tools/melee_mockup/kit.js. SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef MU_CONTEST_KIT_H
#define MU_CONTEST_KIT_H
#include <Runtime/platform.h>

typedef struct CkColor { f32 r, g, b, a; } CkColor;
extern const CkColor ck_white, ck_gold, ck_grey, ck_dim, ck_green, ck_port[4];
extern int ck_t;              /* frames since the scene began */

/* A scene begins: reads the parts, the portraits only when asked. 0: the disc lacks them. */
int ck_open(int portraits);
void ck_close(void);
/* Between them everything is drawn, in the order it is asked for; from the draw of a GObj with no camera of its own. */
void ck_begin(void);
void ck_end(void);
/* The same, inside a match's picture and behind it: from the draw of a GObj of link 0, before the stage's lights. */
void ck_behind(void (*draw)(void));

void ck_background(void);                        /* the sphere of letters */
void ck_screen(const char* title);               /* the page's frame, its title in the plate at the top */
void ck_rect(f32 x0, f32 y0, f32 x1, f32 y1, CkColor c);
void ck_outline(f32 x0, f32 y0, f32 x1, f32 y1, f32 corner, CkColor c);
/* Text with its capitals' middle at y: from x (align 0), in the middle of w (1) or ending at x + w (2); narrowed to w
 * when it is longer (0: never). sx, sy: 1 is a 32 pixel letter. */
void ck_text(const char* s, f32 x, f32 y, f32 w, int align, f32 sx, f32 sy, CkColor c);
f32 ck_width(const char* s, f32 sx);
/* An option's plate w wide, its middle at y; lit: it glows and its ring turns; box1 > box0: a value's box in it. */
void ck_plate(f32 x, f32 y, f32 w, int lit, f32 size, f32 box0, f32 box1, f32 bright);
/* A window over the page, dimming it; it grows for 9 frames. 1 once it is open: what is in it is drawn then. */
int ck_window(f32 x0, f32 y0, f32 x1, f32 y1, const char* title, const char* right, int age);
void ck_hints(const char* const* says, int n, int age);   /* the bars along the bottom */

/* Player `who`'s own fighter, in their own skin; (x, y) the middle. */
void ck_icon(int who, int ckind, int costume, f32 x, f32 y, f32 size, f32 bright);
void ck_portrait(int who, int ckind, int costume, f32 x, f32 y, f32 height);
void ck_portrait_of(int ckind, int costume, f32 x, f32 y, f32 w, f32 h, f32 bright);   /* a fighter's own, as the pool shows them */

/* A stage's picture, by its place on the stage select; ck_stages reads them, once: 0 when the disc lacks them. */
int ck_stages(void);
void ck_stage(int place, f32 x, f32 y, f32 w, f32 h, f32 bright);

/* Tournament's line of players along the top: the first in the inner frame. */
void ck_people(const int* ckind, const int* costume, int n);
void ck_champion(int frame);                     /* Tournament's "Champion", its wreath and stand: 110 frames */
/* A name in large letters, its middle at x, y, `size` high; enter: frames since it came in. */
void ck_letters(const char* names);              /* the letters ck_name will need: made once, as the scene loads */
void ck_name(const char* s, f32 x, f32 y, f32 size, f32 w, CkColor c, int enter);
#endif
