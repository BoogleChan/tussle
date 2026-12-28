/* Options > Screen Display as Video, the port's video and CRT settings (shim/mu_video_menu.c). The numbers and the status are
 * the host's too (runtime/abi/mu_host.h, MuHostApi::video_menu). SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef MU_VIDEO_MENU_H
#define MU_VIDEO_MENU_H
struct HSD_JObj;
struct HSD_GObj;
struct HSD_ImageDesc;

/* From mn/mndeflicker.c. */
void mu_video_open(struct HSD_GObj* gobj);     /* the screen's model is up */
int mu_video_input(unsigned int events);       /* each frame the menu takes buttons: 0 the screen is the game's own; 1 the
                                                * buttons were for our pages; 2 B on the list of sections: back to Options */
int mu_video_frame(void);                      /* each frame; 1: the screen is ours */
int mu_video_closing(void);                    /* each frame after it: 0 not ours, 1 still going, 2 gone: the GObj goes */
/* From mn/mnmain.c. */
void mu_video_panel(struct HSD_JObj* panel);   /* the menu's frame, after its animation */
int mu_video_on(void);                         /* this session has the settings: Options names the row Video */
/* The pictures of Options' row and titles, made of the disc's letters: NULL when they can't be. */
struct HSD_ImageDesc* mu_video_label(void);
struct HSD_ImageDesc* mu_video_title(void);

/* shim/mu_video_menu_host.c, apart because the host's headers and the decomp's each define ssize_t. */
int mu_video_host(int op, int a, int b, void* io);
#ifndef MU_HOST_API_VERSION
enum { MU_VIDEO_OP_OPEN, MU_VIDEO_OP_GET, MU_VIDEO_OP_SET, MU_VIDEO_OP_SIZES, MU_VIDEO_OP_TRY, MU_VIDEO_OP_KEEP, MU_VIDEO_OP_UNDO,
       MU_VIDEO_OP_STATUS, MU_VIDEO_OP_RESET, MU_VIDEO_OP_LOAD, MU_VIDEO_OP_MISTER, MU_VIDEO_OP_CLOSE };
/* The settings, in the order of the menu's sections. A value is its place among the choices, or the number itself. */
enum { MU_VIDEO_OUTPUT, MU_VIDEO_MISTER, MU_VIDEO_LZ4, MU_VIDEO_LINES, MU_VIDEO_TVTYPE, MU_VIDEO_CLOCK, MU_VIDEO_DISPLAY,
       MU_VIDEO_WINDOW, MU_VIDEO_SYNC, MU_VIDEO_VRRDELAY, MU_VIDEO_FLIP, MU_VIDEO_REFLEX, MU_VIDEO_TOP, MU_VIDEO_BOTTOM,
       MU_VIDEO_WAIT, MU_VIDEO_BUDGET, MU_VIDEO_ROOM, MU_VIDEO_TEAR, MU_VIDEO_LOAD, MU_VIDEO_ASPECT, MU_VIDEO_WIDTH,
       MU_VIDEO_WIDE, MU_VIDEO_HPOS, MU_VIDEO_VPOS, MU_VIDEO_RESOLUTION, MU_VIDEO_AA, MU_VIDEO_TEXTURES, MU_VIDEO_SHADERS,
       MU_VIDEO_RENDERER, MU_VIDEO_DEFLICKER, MU_VIDEO_BEAM, MU_VIDEO_BRIGHT, MU_VIDEO_GAMMA, MU_VIDEO_SCAN, MU_VIDEO_START,
       MU_VIDEO_LCD, MU_VIDEO_TIMING, MU_VIDEO_SETTINGS };
enum { MU_VIDEO_CAN = 1, MU_VIDEO_CAN_CRT = 2 };   /* OPEN's answer */
/* What the program measures and finds out, for the screens that test a setting (MU_VIDEO_OP_STATUS). */
typedef struct {
    int display_w, display_h, display_hz;   /* the window's display; hz in hundredths */
    int window_w, window_h;
    int drawn_scale;     /* times 640 x 480 */
    int input_us;        /* from the controllers' read to the picture's hand-over, 0 not known yet */
    int drawing_us;      /* the graphics card's work on a frame, 0 not known */
    int frames, late;    /* since RESET */
    int torn;            /* tears in the picture, -1: this Sync does not count them */
    int tear_line;       /* the last one's, -1 none; of tear_lines */
    int tear_lines;
    int timed;           /* 1: frame delay, a CRT or the beam simulator times the frames: Reflex is not used */
    int crt;             /* running now: 0 none, 1 on this PC, 2 a MiSTer */
    int beam;            /* refreshes the beam simulator gives a frame, 0: it is not running */
    int busy;            /* a new setting is being put into effect */
    int left_ms;         /* until a tried setting has to be kept; it counts from when the picture is back */
    int searching;       /* for a MiSTer; found: how many, -1 not looked yet */
    int found;
    char mode[64];           /* the CRT's mode, or why there is none; in the game font's letters */
    char mister[32];         /* its address, "" the first one found */
} MuVideoStatus;
#endif
#endif
