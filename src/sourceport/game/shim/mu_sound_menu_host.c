/* The host's call for shim/mu_sound_menu.c, MuHostApi::sound_menu (version 66). SPDX-License-Identifier: GPL-2.0-or-later */
#include "mu_shim.h"
#include "mu_sound_menu.h"

_Static_assert(MU_SOUND_CLOSE == 5 && MU_SOUND_REPLAY == 4 && MU_SOUND_VOICES == 5 && MU_SOUND_NAME == 64, "mu_sound_menu.h has the same numbers");

int mu_sound_host(int op, int a, int b, void* io)
{
    if (mu_host == NULL || mu_host->version < 66 || mu_host->sound_menu == NULL) return 0;
    return mu_host->sound_menu(op, a, b, io);
}

int mu_voices(void)
{
    const int v = mu_host != NULL && mu_host->version >= 78 ? mu_sound_host(MU_SOUND_GET, MU_SOUND_VOICES, 0, NULL) : 0;
    return v == 1 ? 0 : v == 2 ? 1 : -1;
}

void mu_voices_follow(void)
{
    if (mu_voices() >= 0) {
        mu_sound_host(MU_SOUND_SET, MU_SOUND_VOICES, 0, NULL);
        mu_sound_host(MU_SOUND_CLOSE, 0, 0, NULL);
    }
}
