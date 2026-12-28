/* Who plays a CPU, on the character select (slippi-crt-recomp): shim/mu_phillip_menu.c, for mn/mncharsel.c's window
 * (mu_cpu_type.inc). The host's structs again (mu_host.h, MuPhillipState and MuPhillipAi, where they are explained): its
 * header and the decomp's each define ssize_t.
 * SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef MU_PHILLIP_MENU_H
#define MU_PHILLIP_MENU_H

typedef struct MuCtState {
    unsigned serial, plays;
    int ai[4];
    char like[4][24];
    char date[16];
    int here, server;
    signed char refresh;
    unsigned char ready, runs, reserved;
    unsigned char room[4];   /* bits: 1 a lobby room's select, 2 this player may change it, 4 this PC's choice */
    signed char pct[4];
} MuCtState;
typedef struct MuCtAi {
    char label[40];
    char plays[48], against[48], learned[24], version[16];
    unsigned mask;
    signed char who, foe;
    unsigned char single, here;
    signed char download;
    unsigned char percent, delay, reserved;
    int mb, likes;
} MuCtAi;
typedef struct MuCtPreset {
    char name[24];
    signed char kind, who, costume;   /* kind: MU_CT_AUTO... */
    unsigned char reserved;
} MuCtPreset;
enum { MU_CT_STATE = 0, MU_CT_LIST_OP, MU_CT_AI, MU_CT_PICK, MU_CT_LIKE, MU_CT_SET, MU_CT_DOWNLOAD, MU_CT_REFRESH, MU_CT_WANT,
       MU_CT_PRESETS_OP, MU_CT_PRESET, MU_CT_MATCH };
enum { MU_CT_PRESET_ID = 100000 };   /* MU_PHILLIP_PRESET_ID: the presets' numbers after Auto, which is 1 */
enum { MU_CT_AUTO = 0, MU_CT_LEVEL, MU_CT_BASIC, MU_CT_PRO };
int mu_phillip_menu(int op, int a, int b, void* io);   /* 0 from a host without it */
int mu_phillip_menu_here(void);                        /* this host has it */

#endif
