/* Options > Video, inside: what its files share (docs/video-menu-mockup-2026-12-23.md). mu_video_kit.c draws the gold solids and
 * the flat pictures, mu_video_objects.c has each setting's object, mu_video_text.c the words, mu_video_pages.c the pages,
 * mu_video_menu.c what the buttons do. SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef MU_VIDEO_H
#define MU_VIDEO_H
#include <Runtime/platform.h>
#include <mu_video_menu.h>
struct HSD_JObj;
struct HSD_GObj;
struct HSD_MObj;
struct HSD_ImageDesc;

enum { SCREEN, SYNC, SHAPE, PICTURE, MOTION, SECTIONS };
enum { PAGE_OPTIONS = -2, PAGE_LIST = -1 };   /* and 0 to 4, a section */

/* ---- the settings ---- */
typedef struct {
    u8 sec, n;               /* n: how many choices, 0: a number from lo to hi */
    const char* side;        /* its name */
    const char* word[7];     /* what the lamp says */
    s16 lo, hi;
    s8 step, zero, up;       /* zero: a mark there; up: which way the stick's up goes */
    f32 tw, th, tx, ty;      /* all the room its object ever takes, and that room's middle */
    f32 half;                /* half its lamp at size 1 */
} VmRow;
typedef struct {
    int v;                   /* the value */
    int k;                   /* frames since it changed */
    int way;
    f32 e, f, from;          /* where it is on its way there, and where it came from; from: the scan arrow's */
} VmState;
extern const VmRow vm_row[MU_VIDEO_SETTINGS];

typedef struct {
    int on, can_crt;
    int t;                   /* frames, for what moves by itself */
    int page, sec, row;
    int at, out, out_at, back, visit, cool;
    int since[5];            /* the list's rows: frames since each was chosen or left */
    int full, about, hide;
    int grab, from;          /* a setting is held; the value it had */
    int no, tap, on_at, run, ran, run_dir;
    int dark, todo, waited, keep, keep_left;   /* a setting being tried; todo: 1 to be tried, 2 to be undone */
    int set_at, set_was;     /* Output's display turning round */
    int top, ring_i, ring_n;
    int looking;             /* for a MiSTer */
    int sizes, size[12][2];
    int panel_left;          /* frames left on Options' frame after leaving */
    f32 box[MU_VIDEO_SETTINGS][4];   /* where each setting is: x0 x1 y0 y1 */
    u8 has[MU_VIDEO_SETTINGS];
    VmState r[MU_VIDEO_SETTINGS];
    MuVideoStatus s;
    struct HSD_GObj* gobj;
    struct HSD_JObj *df, *so, *plates, *cursor;
} VmMenu;
extern VmMenu V;

int vm_shown(int row, int full);            /* it has a place on its section now */
int vm_live(int sec, int full, u8* list);   /* a section's, in order: how many */
int vm_locked(int row);                     /* a CRT decides it */
const char* vm_value(int row);              /* the lamp's word; good until eight calls later */
const char* vm_say(int row);
int vm_pc(void);
int vm_tv(void);

/* ---- Melee's own movements (kit): each from a joint's keyframes in MnMaAll, brought to 0..1 ---- */
f32 vm_rise(f32 f);     /* Rumble's posts: 5 frames, straight */
f32 vm_slide(int f);    /* Erase Data's rows coming in: 9, soft */
f32 vm_leave(int f);    /* and going: 6 */
f32 vm_grow(int f);     /* Deflicker's cube coming out of its stand: 3 */
f32 vm_turn(f32 f);     /* the rules' dial: 10, soft */
f32 vm_over(int f);     /* the main menu's half turn: 15 */
f32 vm_bump(int f);     /* Sound Test's button: 1, up in 5, under in 3, back in 2 */
f32 vm_push(int f);     /* Sound's arrow: out in 3, back in 3 */
f32 vm_shiver(int f);   /* Rumble's controller, 13 frames */
f32 vm_pulse(int f);    /* the rules' cursor: 1 to 1.03 and back in 20 */
f32 vm_flash(int f);    /* the chosen row's flash, closing in 10 */
f32 vm_cross(int f);    /* Snapshots' runner, -1 to 1: still 10, across in 30, still 20, back in 30, still 10 */
f32 vm_spark(int f);    /* up in 5, gone in 5, nothing until 50 */
f32 vm_mark(f32 f);     /* a round mark: a turn in 200 */
f32 vm_slow(int f);     /* the panel's ring: a turn in 800 */
f32 vm_cube(int f);     /* Deflicker's cube: a turn in 300 */
f32 vm_mix(f32 a, f32 b, f32 k);
f32 vm_clamp(f32 v, f32 a, f32 b);
#define VM_PI 3.14159265f

/* ---- solids (kit): of the material on the edges of Melee's Deflicker cube, lit by the menu's own lights ---- */
enum { GOLD = -1, RED = 0xBE2822, DARK = 0x2C2C34, PALE = 0xFFFFFF };
typedef struct { int at, quads, tris; } VmMesh;
typedef struct {
    VmMesh mesh;
    u8 kind;                 /* 0 a solid, 1 a flat face with a picture, 2 the cube's own two */
    u8 pic;
    int col;
    f32 t[3], r[3], s[3], lit;
} VmPart;
enum { VM_PARTS = 96 };
typedef struct {
    int n;
    VmPart p[VM_PARTS];
    f32 r[3], turn[3], y, s, yaw, lit;
} VmObj;
enum { PIC_PAT, PIC_CHECK = PIC_PAT + 4, PIC_NAME, PICS = PIC_NAME + 3 };
void vm_new(VmObj* o);
VmPart* vm_add(VmObj* o, VmMesh m, int col, f32 x, f32 y, f32 z);
VmPart* vm_face(VmObj* o, f32 w, f32 h, int pic, f32 x, f32 y, f32 z);
VmMesh vm_bar(f32 w, f32 h, f32 d);
VmMesh vm_cut(f32 w, f32 h, f32 d);                  /* a bar of any length, its corners the same */
VmMesh vm_disc(f32 r, f32 ri, f32 d);
VmMesh vm_solid(int id, const f32 (*p)[2], int n, f32 d, f32 b);   /* an outline, anticlockwise; id: its own number */
VmMesh vm_round(int id, const f32* r, int n, f32 ri, f32 d, f32 b);
void vm_put(VmObj* o, f32 x, f32 y, f32 s, f32 on, int row);       /* row: seen from straight ahead, -1 as it stands */
void vm_object(int row, VmObj* o);                                 /* mu_video_objects.c */

/* ---- flat pieces (kit), in the scene's units; colours 0 to 255 ---- */
int vm_kit_open(void);
void vm_kit_close(void);
void vm_view(void);                                  /* at the head of a draw: how the camera sees */
f32 vm_edge_x(f32 z);                                /* the picture's right and top edges, at a depth */
f32 vm_edge_y(f32 z);
void vm_clip(f32 x0, f32 y0, f32 x1, f32 y1, f32 z);
void vm_unclip(void);
#define VM_FRONT 17.65f
void vm_box(f32 x0, f32 y0, f32 x1, f32 y1, f32 z, int rgb, f32 a);
void vm_side(const char* word, f32 x, f32 y, f32 w, f32 h, int rgb);
void vm_arrow(f32 x, f32 y, f32 z, int way, f32 k);  /* way: 0 left, 1 right, 2 up, 3 down */
void vm_glow(f32 x0, f32 y0, f32 x1, f32 y1, f32 soft, int rgb);
void vm_text(const char* s, f32 x, f32 y, f32 w, f32 size, int rgb, f32 z, int centred);   /* y: the line's top */

/* a sheet: a rectangle of the scene drawn on in units of its own, x right and y down, nothing outside it */
void vm_sheet(f32 x, f32 y, f32 hw, f32 hh, f32 w, f32 h, f32 z, f32 on);
void vm_sheet_end(void);
void vm_sheet_move(f32 dx, f32 dy);                  /* what follows is drawn that much further, until the sheet's end */
void vm_sheet_clip(f32 x, f32 y, f32 w, f32 h);      /* a smaller part of it, until vm_unclip() */
void vm_rect(f32 x, f32 y, f32 w, f32 h, int rgb, f32 a);
void vm_poly(const f32 (*p)[2], int n, int rgb, f32 a);
void vm_line(f32 x0, f32 y0, f32 x1, f32 y1, f32 wide, int rgb, f32 a);
void vm_rounded(f32 x, f32 y, f32 w, f32 h, f32 r, int rgb, f32 a);
void vm_rounded_line(f32 x, f32 y, f32 w, f32 h, f32 r, f32 wide, int rgb, f32 a);
void vm_ring(f32 x, f32 y, f32 rx, f32 ry, f32 wide, int rgb, f32 a);
void vm_word(const char* s, f32 x, f32 y, f32 w, f32 h, int rgb);
enum { ART_PLAIN, ART_GAMMA };
void vm_art(f32 x, f32 y, f32 w, f32 h, f32 s0, f32 s1, f32 a, int look);   /* Melee's sample picture, its columns s0 to s1 of 670 */
void vm_art_blocks(f32 x, f32 y, f32 w, f32 h, int across);        /* the same in `across` squares */
void vm_edges(f32 x, f32 y, f32 r, int samples);                   /* a slanted edge under a glass */
void vm_floor(f32 x, f32 y, f32 w, f32 h, int filter);
void vm_real_floor(void);                                          /* the scene's own, for the whole screen's test */

/* ---- words and pictures made of the disc's letters ---- */
int vm_words(void);
struct HSD_ImageDesc* vm_word_label(int i);      /* 0 Video, 1 to 5 the sections */
struct HSD_ImageDesc* vm_word_title(int i);
struct HSD_ImageDesc* vm_next_picture(int sec, const struct HSD_ImageDesc* own);   /* the list's window */
typedef struct { const char* what; const char* name[7]; const char* each[7]; const char* shows; const char* kind; } VmAbout;
extern const VmAbout vm_about[MU_VIDEO_SETTINGS];

/* ---- pages ---- */
void vm_draw(struct HSD_GObj* gobj, intptr_t pass);
void vm_panel(struct HSD_JObj* panel);
void vm_panel_back(struct HSD_JObj* panel);
extern const char* const vm_section_says[SECTIONS];
#endif
