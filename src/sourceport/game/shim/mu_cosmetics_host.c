/* The players' own skins: the host's side of shim/mu_cosmetics.c (MuHostApi::cosmetics, cosmetics_ask). Apart from it
 * because the host's headers and the decomp's each define ssize_t.
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include "mu_shim.h"
#include "mu_native.h"

void mu_cosmetics_fighter(int kind, int costume, int added, int player, const char* costume_file, void* costume_data,
                          const char* own_file, void* own_root)
{
    MuLoadedFile f[2] = { { costume_file, costume_data, 0, player, kind, costume, added },
                          { own_file, own_root, 1, player, kind, costume, added } };
    if (mu_host != NULL && mu_host->cosmetics != NULL && player >= 0) mu_host->cosmetics(f, 2);
}

void mu_cosmetics_stage(const char* file, void* data)
{
    MuLoadedFile f = { file, data, 0, -1, -1, 0, 0 };
    if (mu_host != NULL && mu_host->cosmetics != NULL) mu_host->cosmetics(&f, 1);
}

/* A file the stage reads beside its own: player -2 says so (a host from before takes it for a stage's, and finds no
 * skin for its name). */
void mu_cosmetics_stage_part(const char* file, void* data)
{
    MuLoadedFile f = { file, data, 0, -2, -1, 0, 0 };
    if (mu_host != NULL && mu_host->cosmetics != NULL) mu_host->cosmetics(&f, 1);
}

static int ask(MuCosmeticsAsk* a, int none)
{
    if (mu_host == NULL || mu_host->cosmetics_ask == NULL) return none;
    return mu_host->cosmetics_ask(a);
}

void mu_cosmetics_begin(void)
{
    MuCosmeticsAsk a = { .op = MU_COSM_BEGIN };
    ask(&a, 0);
}

int mu_cosmetics_host_slots(int port, int ckind)
{
    MuCosmeticsAsk a = { .op = MU_COSM_SLOTS, .port = port, .character = ckind };
    return ask(&a, 0);
}

int mu_cosmetics_host_base(int match, int port, int ckind, const char* file, int added)
{
    MuCosmeticsAsk a = { .op = MU_COSM_BASE, .match = match, .port = port, .character = ckind, .file = file, .added = added };
    return ask(&a, -1);
}

int mu_cosmetics_host_file(int port, const char* file, int added, void* to, unsigned int room)
{
    MuCosmeticsAsk a = { .op = MU_COSM_FILE, .match = 1, .port = port, .character = -1, .file = file, .added = added, .to = to, .room = room };
    return ask(&a, 0);
}

int mu_cosmetics_host_stage(const char* file, void* to, unsigned int room)
{
    MuCosmeticsAsk a = { .op = MU_COSM_STAGE, .match = 1, .port = -1, .character = -1, .file = file, .to = to, .room = room };
    return ask(&a, 0);
}

int mu_cosmetics_host_effect(int port, const char* costume_file, int costume, int added, void* to, unsigned int room)
{
    MuCosmeticsAsk a = { .op = MU_COSM_EFFECT, .match = 1, .port = port, .character = -1, .file = costume_file, .costume = costume,
                         .added = added, .to = to, .room = room };
    return ask(&a, 0);
}

int mu_cosmetics_host_picture(int picture, int match, int port, int ckind, int costume, int added, void* to, unsigned int room,
                              unsigned long long* key)
{
    MuCosmeticsAsk a = { .op = MU_COSM_PICTURE, .match = match, .port = port, .character = ckind, .costume = costume, .added = added,
                         .picture = picture, .to = to, .room = room, .key = *key };
    const int got = ask(&a, 0);
    if (got == 2) *key = a.key;
    return got;
}

/* A fighter's model for the character select (mu_css64.c): its costume's file, or its own data's (`own`), with the skin
 * the door's player wears there. Its size, -1 still being read, 0 the host has none (then the disc's own serves). */
int mu_cosmetics_host_model(int port, const char* costume_file, int kind, int costume, int added, int own, void* to, unsigned int room)
{
    MuCosmeticsAsk a = { .op = MU_COSM_MODEL, .port = port, .character = -1, .file = costume_file, .costume = costume, .added = added,
                         .picture = own, .to = to, .room = room, .key = (unsigned long long) kind };
    return ask(&a, 0);
}

int mu_css_try_asked(void)   /* 0 no, 1 Melee's select, 2 Smash 64's: once */
{
    MuCosmeticsAsk a = { .op = MU_COSM_TRY, .character = -1 };
    return ask(&a, 0);
}

int mu_css_style(void)   /* MU_GAME_OPTION_CSS_*: bit 0 the Smash 64 style, 1 to 3 its pose */
{
    const unsigned int o = mu_game_options();
    return (int) ((o & MU_GAME_OPTION_CSS64 ? 1u : 0u) | ((o & MU_GAME_OPTION_CSS64_POSE_MASK) >> MU_GAME_OPTION_CSS64_POSE_SHIFT) << 1);
}
