/* The host's call for shim/mu_controllers_menu.c, MuHostApi::controllers_menu (version 71). SPDX-License-Identifier: GPL-2.0-or-later */
#include "mu_shim.h"
#include "mu_controllers_menu.h"

_Static_assert(MU_CTL_OP_CLOSE == 12 && MU_CTL_ACTIONS == 27 && MU_CTL_VALUES == 13 && MU_CTL_OPTIONS == 5 && MU_CTL_KINDS == 7,
               "mu_controllers_menu.h has the same numbers");

int mu_controllers_host(int op, int a, int b, void* io)
{
    if (mu_host == NULL || mu_host->version < 71 || mu_host->controllers_menu == NULL) return 0;
    return mu_host->controllers_menu(op, a, b, io);
}
