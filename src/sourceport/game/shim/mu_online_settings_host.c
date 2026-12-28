/* The host's call for shim/mu_online_settings.c, MuHostApi::online_menu (version 74). SPDX-License-Identifier: GPL-2.0-or-later */
#include "mu_shim.h"
#include <mu_online_settings.h>

_Static_assert(MU_ONLINE_OP_CLOSE == 9 && MU_ONLINE_SETTINGS == 10 && MU_SLIPPI_NONE == 3 && MU_YOUGAME_FAILED == 5 && sizeof(MuOnlineStatus) == 220,
               "mu_online_settings.h has the same numbers");

int mu_online_settings_host(int op, int a, int b, void* io)
{
    if (mu_host == NULL || mu_host->version < 74 || mu_host->online_menu == NULL) return 0;
    return mu_host->online_menu(op, a, b, io);
}
