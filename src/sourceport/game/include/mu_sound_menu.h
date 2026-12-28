/* Options > Sound with the port's audio settings (shim/mu_sound_menu.c). The numbers are the host's too
 * (runtime/abi/mu_host.h, MuHostApi::sound_menu). SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef MU_SOUND_MENU_H
#define MU_SOUND_MENU_H
struct HSD_JObj;
struct HSD_GObj;

/* From mn/mnsound.c. */
void mu_sound_open(struct HSD_GObj* gobj);    /* the screen's model is up */
int mu_sound_input(unsigned int events);      /* 1: the buttons were for the list or a row of ours */
int mu_sound_frame(void);                     /* each frame; 1: the list is on */
void mu_sound_leave(void);                    /* B */
void mu_sound_close(void);                    /* its GObj goes */
/* From mn/mnmain.c: the menu's frame, after its animation. */
void mu_sound_panel(struct HSD_JObj* panel);

/* shim/mu_sound_menu_host.c, apart because the host's headers and the decomp's each define ssize_t. */
int mu_sound_host(int op, int a, int b, void* io);
#ifndef MU_HOST_API_VERSION
enum { MU_SOUND_OPEN = 0, MU_SOUND_GET = 1, MU_SOUND_SET = 2, MU_SOUND_DEVICES = 3, MU_SOUND_DEVICE_NAME = 4,
       MU_SOUND_CLOSE = 5 };
enum { MU_SOUND_MASTER = 0, MU_SOUND_OUTPUT = 1, MU_SOUND_BUFFER = 2, MU_SOUND_DEVICE = 3, MU_SOUND_REPLAY = 4,
       MU_SOUND_VOICES = 5,
       MU_SOUND_NAME = 64 };
#endif
#endif
