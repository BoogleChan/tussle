/* The online settings: Online Play > Settings and Options > Online, one set of pages (shim/mu_online_settings.c). The numbers
 * and the struct are the host's too (runtime/abi/mu_host.h, MuHostApi::online_menu). SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef MU_ONLINE_SETTINGS_H
#define MU_ONLINE_SETTINGS_H
struct HSD_JObj;
struct HSD_TObj;
struct HSD_ImageDesc;

/* From mn/mnmain.c and shim/mu_slippi_menu.c. */
int mu_online_settings_on(void);                /* this session has them */
int mu_online_settings_open(int from_online);   /* A on the row: 1, the list came up (the caller's menu goes) */
int mu_online_settings_mint(void);              /* opened from Online Play: its light, not Options' */
void mu_online_settings_panel(struct HSD_JObj* panel);   /* the menu's frame, after its animation */
/* The row's picture on either list, made of the disc's letters: Online, or Settings. NULL when it can't be. */
struct HSD_ImageDesc* mu_online_settings_label(int settings);
/* The window's picture beside that row, in the frame of Screen Display's own. */
struct HSD_ImageDesc* mu_online_settings_preview(const struct HSD_TObj* window);
struct HSD_ImageDesc* mu_online_play_title(void);        /* mn/mnmain.c: Online Play's own, NULL when there is none */

/* shim/mu_online_settings_host.c, apart because the host's headers and the decomp's each define ssize_t. */
int mu_online_settings_host(int op, int a, int b, void* io);
#ifndef MU_HOST_API_VERSION
enum { MU_ONLINE_OP_OPEN, MU_ONLINE_OP_GET, MU_ONLINE_OP_SET, MU_ONLINE_OP_STATUS, MU_ONLINE_OP_LOG_IN, MU_ONLINE_OP_LOG_OUT,
       MU_ONLINE_OP_SIGN_IN, MU_ONLINE_OP_CANCEL, MU_ONLINE_OP_SIGN_OUT, MU_ONLINE_OP_CLOSE };
/* DELAY 1-9, OFFLINE 0-9; CHAT 0 on, 1 Direct only, 2 off; SKINS 0 only this player's, 1 everyone's; the others 0 or 1. */
enum { MU_ONLINE_DELAY, MU_ONLINE_OFFLINE, MU_ONLINE_AUTO, MU_ONLINE_VARIABLE, MU_ONLINE_SUGGEST, MU_ONLINE_CHAT, MU_ONLINE_SPECTATORS,
       MU_ONLINE_PING, MU_ONLINE_SKINS, MU_ONLINE_EARLY, MU_ONLINE_SETTINGS };
enum { MU_SLIPPI_OUT, MU_SLIPPI_IN, MU_SLIPPI_LOOKING, MU_SLIPPI_NONE };
enum { MU_YOUGAME_OUT, MU_YOUGAME_IN, MU_YOUGAME_CHECKING, MU_YOUGAME_ASKING, MU_YOUGAME_CODE, MU_YOUGAME_FAILED };
typedef struct {
    int slippi, yougame;
    int left;                /* CODE: thousandths of its time left */
    int ran_out;             /* OUT: the last code ran out */
    char slippi_name[32], slippi_code[16];
    char name[32], code[16];
    char user_code[12];
    char message[96];
} MuOnlineStatus;
#endif
#endif
