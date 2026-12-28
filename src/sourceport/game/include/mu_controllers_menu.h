/* Options > Rumble as Controllers: ports, button mapping, a Phob's calibration, Melee's Rumble and the shortcuts
 * (shim/mu_controllers_menu.c). The numbers and the structs are the host's too (runtime/abi/mu_host.h,
 * MuHostApi::controllers_menu). SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef MU_CONTROLLERS_MENU_H
#define MU_CONTROLLERS_MENU_H
struct HSD_JObj;
struct HSD_GObj;
struct HSD_ImageDesc;

/* From mn/mnvibration.c, whose screen (menu 0x13) both share. */
int mu_controllers_init(void);                 /* the menu opens: 1, our list came up instead of the game's Rumble screen */
int mu_controllers_rumble_back(void);          /* B on the game's Rumble screen: 1, our list is back; 0, on to Options */
int mu_controllers_rumble(void);               /* the game's Rumble screen is what the menu shows */
int mu_controllers_still(void);                /* a page the C-stick is tried out on: the menu's camera stays */
void mnVibration_Open(void);                   /* mn/mnvibration.c: that screen, from our list */
/* From mn/mnmain.c. */
void mu_controllers_panel(struct HSD_JObj* panel);   /* the menu's frame, after its animation */
int mu_controllers_on(void);                   /* this session has the settings: Options names the row Controllers */
/* The pictures of Options' row and titles, made of the disc's letters: NULL when they can't be. */
struct HSD_ImageDesc* mu_controllers_label(void);
struct HSD_ImageDesc* mu_controllers_title(void);

/* shim/mu_controllers_menu_host.c, apart because the host's headers and the decomp's each define ssize_t. */
int mu_controllers_host(int op, int a, int b, void* io);
#ifndef MU_HOST_API_VERSION
/* Options > Controllers (MuHostApi::controllers_menu, version 71). A controller: its kind times 4 and its number, 0 none. */
enum { MU_CTL_NONE, MU_CTL_KEYBOARD, MU_CTL_XBOX, MU_CTL_PS, MU_CTL_GC, MU_CTL_SWITCH, MU_CTL_BOX, MU_CTL_KINDS };
enum { MU_CTL_OP_OPEN, MU_CTL_OP_FRAME, MU_CTL_OP_DEVICE, MU_CTL_OP_SET, MU_CTL_OP_SEAT, MU_CTL_OP_CARRY, MU_CTL_OP_CAPTURE,
       MU_CTL_OP_FOCUS, MU_CTL_OP_RESET, MU_CTL_OP_ROUND, MU_CTL_OP_OPTION, MU_CTL_OP_QUIET, MU_CTL_OP_CLOSE };
/* What a button can do, in the order of the settings file's (host::BindAction). */
enum { MU_CTL_A, MU_CTL_B, MU_CTL_X, MU_CTL_Y, MU_CTL_Z, MU_CTL_START, MU_CTL_L, MU_CTL_R, MU_CTL_DU, MU_CTL_DD, MU_CTL_DL, MU_CTL_DR,
       MU_CTL_CU, MU_CTL_CD, MU_CTL_CL, MU_CTL_CR, MU_CTL_SU, MU_CTL_SD, MU_CTL_SL, MU_CTL_SR, MU_CTL_LA, MU_CTL_RA, MU_CTL_MODX,
       MU_CTL_MODY, MU_CTL_LIGHT, MU_CTL_MID, MU_CTL_STICKMOD, MU_CTL_ACTIONS };
/* A controller's own numbers, in percent. The ones from CLICK on are how deep an action's input counts: L's and R's click, a
 * button's depth on the light press; MU_CTL_DEPTH + an action, any other's. */
enum { MU_CTL_SDEAD, MU_CTL_SRANGE, MU_CTL_CDEAD, MU_CTL_CRANGE, MU_CTL_PUSH, MU_CTL_LSTART, MU_CTL_LTOP, MU_CTL_RSTART, MU_CTL_RTOP,
       MU_CTL_LCLICK, MU_CTL_RCLICK, MU_CTL_LDEP, MU_CTL_RDEP, MU_CTL_VALUES, MU_CTL_DEPTH = 32 };
enum { MU_CTL_BACKGROUND, MU_CTL_MENU, MU_CTL_CLIP, MU_CTL_MENU_BUTTONS, MU_CTL_CLIP_BUTTONS, MU_CTL_OPTIONS };
enum { MU_CTL_LISTENING = 1, MU_CTL_PLACED, MU_CTL_REFUSED, MU_CTL_CANCELLED };   /* MuControllersStatus::capture */
enum { MU_CTL_MIDDLE, MU_CTL_KEEP, MU_CTL_DROP };                                 /* MU_CTL_OP_ROUND's b */
typedef struct {
    int port;                /* where it plays, -1 nowhere */
    unsigned int actions;    /* what it presses, a bit an action */
    unsigned short button;   /* as the game reads it: PAD_BUTTON_*, sticks 80 a full push, triggers 0 to 255 */
    signed char sx, sy, cx, cy;
    unsigned char l, r;
} MuControllerPad;
typedef struct {
    unsigned int here;       /* plugged in: a bit a controller */
    int port[4];             /* who plays as it */
    int last, presses;       /* the controller that pressed a button last, and how many presses there were */
    int asks;                /* one that pressed a button with all four ports taken; told once */
    int capture, other;      /* of the last CAPTURE; the action that traded places (-1), or that has the button already */
    MuControllerPad pad[4];
    MuControllerPad focus;   /* FOCUS's own, whether or not it plays; the game may not see what it does now */
    signed char raw[4];      /* its sticks before anything is done to them, 127 a full push */
    unsigned char depth[MU_CTL_ACTIONS];   /* how far each action's input is pressed, 255 all the way */
    char pressed[4][12];     /* each port's newest press still held, by the controller's own name, */
    signed char does[4];     /* and what it does, -1 none */
    int option[MU_CTL_OPTIONS];
    int closed;              /* the stick being measured: its ring is closed */
    float ring[34];          /* its middle and its edge 32 ways, 1 a full push */
    /* Since version 80. A GameCube controller's sticks and triggers as it sends them, nothing taken off (sent_ok 0: not known):
     * a PhobGCC shows its settings there, 127 its middle. */
    unsigned char sent[6];   /* stick x, y, C-stick x, y, L, R */
    unsigned char sent_ok;
} MuControllersStatus;
typedef struct {
    char name[MU_CTL_ACTIONS][12];   /* each action's button, in the block letters; "" none */
    unsigned char travels[MU_CTL_ACTIONS];   /* 1: that can be pressed part of the way */
    unsigned char depth[MU_CTL_ACTIONS];     /* and where it counts as pressed, percent */
    unsigned int can;                /* the actions it has inputs for */
    int own;                         /* sticks and triggers of its own to set */
    int value[MU_CTL_VALUES];
    int measured[2];                 /* a stick is calibrated */
    float ring[2][34];
} MuControllerDevice;
#endif
#endif
