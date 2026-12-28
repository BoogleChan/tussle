/* The host's call for shim/mu_video_menu.c, MuHostApi::video_menu (version 69). SPDX-License-Identifier: GPL-2.0-or-later */
#include "mu_shim.h"
#include "mu_video_menu.h"

_Static_assert(MU_VIDEO_OP_CLOSE == 11 && MU_VIDEO_SETTINGS == 37 && sizeof(MuVideoStatus) == 20 * 4 + 64 + 32,
               "mu_video_menu.h has the same numbers");

int mu_video_host(int op, int a, int b, void* io)
{
    if (mu_host == NULL || mu_host->version < 69 || mu_host->video_menu == NULL) return 0;
    return mu_host->video_menu(op, a, b, io);
}
