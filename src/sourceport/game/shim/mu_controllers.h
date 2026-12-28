/* Options > Controllers, inside: what its files share (docs/controllers-menu-mockup-2026-12-24.md). mu_controllers_draw.c draws
 * the controllers and every other picture, mu_controllers_kit.c the pages' parts, mu_controllers_pages.c Ports, Mapping and
 * Shortcuts, mu_controllers_precise.c Mapping's sticks and triggers, the keyboard and the input test, mu_controllers_phob.c a real
 * Phob's calibration, mu_controllers_text.c the words, mu_controllers_menu.c what the buttons do.
 * SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef MU_CONTROLLERS_H
#define MU_CONTROLLERS_H
#include <Runtime/platform.h>
#include <mu_controllers_menu.h>
#include "mu_video.h"   /* vm_box, vm_text and the movements */
struct HSD_JObj;
struct HSD_GObj;
struct HSD_ImageDesc;

enum { S_PORTS, S_MAPPING, S_PHOB, S_RUMBLE, S_SHORTCUTS, S_COUNT };
enum { P_OPTIONS = -2, P_LIST = -1 };   /* and a section */
enum { PG_BUTTONS, PG_STICKS, PG_TRIGGERS, PG_KEYS };   /* Mapping's lists; a keyboard has its own page */

/* A Phob's own settings, by its firmware's commands (mu_controllers_phobset.c), and the pages they stand on. */
enum { PS_SX, PS_SY, PS_WX, PS_WY, PS_MX, PS_MY, PS_CARD, PS_SCALE, PS_SHOWA, PS_CMX, PS_CMY, PS_CWX, PS_CWY, PS_CCARD, PS_CSCALE, PS_SHOWC,
       PS_LM, PS_RM, PS_LO, PS_RO, PS_SHOWT, PS_RUMBLE, PS_AUTO, PS_TOURN, PS_RAW, PS_REMAP, PS_UNMAP, PS_VERSION, PS_SAFE, PS_SOFT,
       PS_HARD, PS_COUNT };
enum { PH_MAIN, PH_STICK, PH_CSTICK, PH_TRIGGERS, PH_MORE };

/* Everything the stick can stand on. */
enum {
    R_PORT0, R_LOOSE0 = R_PORT0 + 4, R_BACK = R_LOOSE0 + 6,
    R_ACT0, R_LISTS = R_ACT0 + MU_CTL_ACTIONS,
    R_SDEAD, R_SRANGE, R_SROUND, R_CDEAD, R_CRANGE, R_CROUND, R_PUSH,
    R_LSTART, R_LCLICK, R_LTOP, R_LDEP, R_RSTART, R_RCLICK, R_RTOP, R_RDEP, R_LEVEL, R_RESET,
    R_ACAL, R_CCAL, R_PS0, R_GOL = R_PS0 + PS_COUNT, R_GOA, R_GOR, R_GOC, R_GOM, R_MENU, R_CLIP, R_MENUKEYS, R_CLIPKEYS, R_COUNT
};
#define R_ACT(a) (R_ACT0 + (a))
#define R_PS(id) (R_PS0 + (id))
typedef struct { int k; int way; } McRow;   /* frames since it changed; which way */

enum { TOLD = 260, LISTEN = 480 };
typedef struct {
    int on, t;
    int page, sec, row;
    int at, out, out_at, back, cool;
    int since[S_COUNT];
    int full, about, ask;
    int lists;               /* which of Mapping's lists */
    int port, port_k;        /* the port Mapping and Phob are about, and since when */
    int me;                  /* the controller in your hands */
    int presses;
    int grab, from, rep;     /* a value held, or -1; what it was; frames the stick has been held */
    int hold, h_from, h_at, h_col, h_ask, h_row, h_base[4];   /* a controller carried */
    unsigned int h_was; int h_wait;   /* what one that asks for a port held already; frames until it is read */
    int cap, cap_at;         /* the action a button is awaited for, or -1 */
    int rec, rec_t, rec_last, peak;   /* the row whose buttons are being held, or -1 */
    int round, round_t, round_roll;   /* the stick being measured, or -1 */
    int no, on_at, told_at, bad;
    char told[2][64];
    int leave, hot[2];
    int cal;                 /* a Phob being calibrated: its stick 1 or 2, 0 none */
    int phob, phob_out;      /* which of Phob's pages, and the one just left */
    int hear;                /* the row whose setting the page listens for, plus 1; 0 none */
    int panel_left;
    int order[28], orders;   /* what is plugged in, as it came */
    int ports[4];            /* who plays where, as shown: while carried, not yet so */
    int loose[6], n_loose;
    signed char trail[4][40][4];
    int trail_n;
    f32 box[R_COUNT][4];
    u8 has[R_COUNT];
    McRow r[R_COUNT];
    MuControllersStatus s;
    MuControllerDevice d;    /* the one of C.port, or in your hands */
    struct HSD_GObj* gobj;
    struct HSD_JObj *plates, *cursor, *bar, *pad, *vi;   /* Rumble's cursor, a controller of its, its page */
} McMenu;
extern McMenu C;

/* ---- a controller ---- */
int mc_kind(int ctl);
const char* mc_name(int ctl);        /* "Xbox controller" */
const char* mc_lamp(int ctl);        /* "XBOX PAD 1"; good until eight calls later */
int mc_here(int ctl);
int mc_dev(void);                    /* the page's: C.port's */
int mc_pads(void);                   /* it has sticks and triggers of its own to set */
int mc_page(void);                   /* PG_ */
int mc_travels(int a);               /* what does a can be pressed part of the way */
int mc_deep(int row);                /* its depth can be set, with Z */
int mc_next_port(void);
int mc_value(int row);               /* percent */
int mc_live(int sec, u8* list);      /* the rows there now, in order */
int mc_shown(int row);
const char* mc_section(int sec);
void mc_say(int row, char* to);      /* the line under the page */
const char* mc_side(int row);
const char* mc_label(int act);       /* "Stick up" */
void mc_spoken(int act, char* to);   /* "stick up" */
void mc_details(int row, char* kind, int* blue);
typedef struct { const char* what; const char* name[3]; const char* each[4]; } McAbout;
void mc_about(int row, McAbout* a);
int mc_needs(const char** a, const char** b);   /* why Phob can't start */
const char* mc_keys(int mask, char* to);        /* "L + R + A" */

/* ---- pictures (mu_controllers_draw.c): made here, once each, the first time they are asked for ---- */
#define MC_ORANGE 0xFFB829
#define MC_RIM 0xFFFFCC
#define MC_GREY 0xCCCCCC
#define MC_GOLD 0xDBAD4D
#define MC_WHITE 0xF2F2F2
#define MC_LIT 0xFFDB6B
#define MC_BLUE 0x78BDFF
#define MC_HINT 0x9E9E9E
#define MC_Z 17.65f
extern const int mc_port_rgb[4];
typedef struct { f32 press[MU_CTL_ACTIONS]; u32 lit; f32 stick[2], c[2]; u8 stick_lit, c_lit; } McPad;
enum { CAP_A, CAP_B, CAP_X, CAP_Y, CAP_Z, CAP_START, CAP_L, CAP_R, CAP_DU, CAP_DD, CAP_DL, CAP_DR, CAP_STICK, CAP_C = CAP_STICK + 6,
       CAPS = CAP_C + 4 };
void mc_warm(void);                                         /* one more picture made ahead of its page */
void mc_live_pad(f32 x, f32 y, f32 w, int rgb, const McPad* p);   /* Melee's controller, held; w: half its width */
void mc_device(int kind, f32 x, f32 y, f32 w, int rgb);
void mc_console(f32 y, f32 h);
void mc_screen(int clip, int n, f32 x, f32 y);
void mc_cap(int cap, f32 x, f32 y, f32 half, int lit);
void mc_stick_cap(int c, f32 x, f32 y, f32 half, int rgb, f32 a);
void mc_key(f32 x, f32 y, f32 r, int small, int rgb, f32 fill, int lit);
void mc_box_back(f32 x, f32 y, f32 hw, f32 hh, int rgb);
void mc_dot(f32 x, f32 y, f32 r, int rgb, f32 fill, f32 z);
void mc_glow(f32 x0, f32 y0, f32 x1, f32 y1, f32 sx, f32 sy, int rgb);
struct HSD_ImageDesc* mc_next_picture(int sec, const struct HSD_ImageDesc* own);
extern const s16 mc_key_at[MU_CTL_ACTIONS][2];              /* the box's buttons, in its picture's pixels; 0 none */

/* ---- the pages' parts (mu_controllers_kit.c) ---- */
int mc_rgb(f32 r, f32 g, f32 b);
int mc_dim(int rgb, f32 on);
f32 mc_up(int t);                    /* a frame coming up, frames 5 to 10 */
f32 mc_nudge(void);
int mc_blink(int t);                 /* PRESS and HOLD: on 25 frames of 40 */
enum { MC_LEFT, MC_MID, MC_RIGHT };
void mc_words(const char* s, f32 x, f32 y, f32 w, int rgb, f32 k, int how);   /* y: about their middle */
void mc_text(const char* s, f32 x, f32 top, f32 w, int rgb, f32 k, int how, f32 z);
void mc_two(const char* a, const char* b);
void mc_line(f32 x0, f32 y0, f32 x1, f32 y1, f32 half, int rgb, f32 a, f32 z);
void mc_gate(f32 x, f32 y, f32 r, f32 half, int rgb, f32 z);      /* the eight-sided edge */
void mc_ring(f32 x, f32 y, f32 r, f32 half, int rgb, f32 z);
void mc_flat(f32 x, f32 y, f32 hw, f32 hh, int rgb, f32 a, f32 z);
void mc_edge(f32 x0, f32 x1, f32 y0, f32 y1, int rgb, f32 t);
void mc_frame(f32 x0, f32 x1, f32 y0, f32 y1, int t, int rgb);
void mc_cord(const f32 (*p)[2], int n, int rgb);
void mc_cord_up(f32 x, f32 y0, f32 y1);
void mc_heading(const char* s, f32 x, f32 y, f32 w);
void mc_small_heading(const char* s, f32 x, f32 y, f32 w, f32 h);
f32 mc_sign(const char* s, f32 x, f32 y, f32 most, f32 h, f32 on, int dead, int red);
void mc_cursor(f32 x0, f32 x1, f32 y0, f32 y1);
void mc_numeral(int port, f32 x, f32 y, f32 hw, f32 hh);
void mc_red_x(f32 x, f32 y, f32 s);
void mc_mark(f32 x, f32 y);          /* Rumble's arrow, under what is chosen */
void mc_side_arrow(f32 x, f32 y, f32 s, int way);
void mc_hold_arrows(f32 x0, f32 x1, f32 y, int row, f32 s);
void mc_rule(f32 x0, f32 x1, f32 y, f32 half, int rgb);
void mc_post(f32 x, f32 y0, f32 y1, f32 half, int rgb);
typedef struct { f32 cell, on; const char* lamp; u8 left, red, blink; } McEntry;   /* cell 3.4 and on 1 when 0; left: the lamp's side */
void mc_entry(int row, f32 x0, f32 x1, f32 y, f32 h, const char* name, McEntry o);
void mc_place(int row, f32 x0, f32 x1, f32 y0, f32 y1);
void mc_wait(f32 left);              /* how long it still listens, 1 to 0 */
f32 mc_paragraph(const char* s, f32 x, f32 y, f32 w, int rgb);
void mc_plate(f32 x, f32 y, f32 hw, f32 hh);
int mc_input_cap(const char* name);  /* CAP_ or -1 */
int mc_act_cap(int act);
void mc_pressing(McPad* p, int act, f32 q);
void mc_reading(McPad* p, const MuControllerPad* from);
f32 mc_melee(int v);                 /* 80 a full push, to what Melee makes of it */
void mc_four(f32 v, char* to);       /* 0.0000 */

/* ---- pages ---- */
void mc_ports(int t);
void mc_mapping(int t);
void mc_shortcuts(int t);
void mc_sticks(int t);
void mc_triggers(int t);
void mc_keyboard(int t);
void mc_test(void);
void mc_depth_bar(f32 x, f32 y, f32 w, int act);
void mc_phob(int t);
void mc_phob_gate(f32 x, f32 y, f32 r, f32 half, int rgb);
void mc_phob_unlock(int then);       /* waking it and safe mode off, then listening on a row (-1: only that) */
void mc_phob_start(int stick);
void mc_phob_running(int stick);     /* it began calibrating by itself: the page from where it measures */
/* its settings (mu_controllers_phobset.c) */
void mc_ps_new(void);                /* another controller: nothing is known of it */
int mc_ps_of(int row);               /* PS_, or -1 */
void mc_ps_open(int open);           /* safe mode was seen to go off, or on */
int mc_ps_is_open(void);
void mc_ps_listen(int row);
void mc_ps_tick(void);
void mc_ps_two(char* a, char* b);
const char* mc_ps_lamp(int row, int* dead);
const char* mc_ps_name(int row);     /* "Snapback X" */
void mc_ps_say(int row, char* to);
void mc_ps_about(int row, McAbout* a);
const char* mc_ps_does(int row);
void mc_trigger(int right, f32 x, f32 y, f32 hw, f32 hh, int rgb);
/* the Phob's own filters (mu_phob_filter.c, GPL-3.0-only) */
typedef struct { f32 p[2], v[2], f[2], vf[2], w[2], wv[2], wo[2], s[2]; } McFilter;
typedef struct { int snap[2], wave[2], smooth[2]; } McFilterSet;
void mc_phob_rest(McFilter* st);
void mc_phob_filter(McFilter* st, const f32* z, const McFilterSet* s, int cstick, f32* out);
void mc_phob_tick(void);
void mc_phob_page(void);
void mc_draw(struct HSD_GObj* gobj, intptr_t pass);
void mc_panel(struct HSD_JObj* panel);
void mc_panel_back(struct HSD_JObj* panel);
void mc_tell(int bad, const char* a, const char* b);

int mc_words_ready(void);
struct HSD_ImageDesc* mc_word_label(int i);   /* 0 Controllers, 1 Ports, 2 Mapping, 3 Phob, 4 Shortcuts */
struct HSD_ImageDesc* mc_word_title(int i);
#endif
