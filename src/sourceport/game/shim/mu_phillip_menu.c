/* Who plays a CPU, on the character select (slippi-crt-recomp): the host's call, MuHostApi::phillip (version 56; the presets 60).
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include <stddef.h>
#include "mu_shim.h"
#include "mu_phillip_menu.h"

_Static_assert(sizeof(MuCtState) == sizeof(MuPhillipState) && offsetof(MuCtState, ready) == offsetof(MuPhillipState, ready) &&
                   offsetof(MuCtState, pct) == offsetof(MuPhillipState, pct),
               "MuCtState is MuPhillipState");
_Static_assert(sizeof(MuCtAi) == sizeof(MuPhillipAi) && offsetof(MuCtAi, likes) == offsetof(MuPhillipAi, likes),
               "MuCtAi is MuPhillipAi");
_Static_assert(sizeof(MuCtPreset) == sizeof(MuPhillipPreset) && offsetof(MuCtPreset, costume) == offsetof(MuPhillipPreset, costume),
               "MuCtPreset is MuPhillipPreset");
_Static_assert((int) MU_CT_MATCH == (int) MU_PHILLIP_MATCH && (int) MU_CT_PRESET_ID == (int) MU_PHILLIP_PRESET_ID, "the ops are the host's");

int mu_phillip_menu_here(void)
{
    return mu_host != NULL && mu_host->version >= 61 && mu_host->phillip != NULL;
}

int mu_phillip_menu(int op, int a, int b, void* io)
{
    return mu_phillip_menu_here() ? mu_host->phillip(op, a, b, io) : 0;
}
