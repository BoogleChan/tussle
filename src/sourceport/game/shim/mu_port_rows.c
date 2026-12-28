/* The port's rows in Melee's own menus (slippi-crt-recomp): Options > Port Settings, Data > Replay and Data > Cosmetics.
 * The menu side is in mn/mnmain.c (under MU_NATIVE); this file is its way to the host, which opens the
 * in-game menu and makes the labels and description lines (the same code the Recomp's rows use,
 * port/runtime/hle/options_label.h). Offline menus only: nothing here runs in a match.
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include "mu_shim.h"
#include "mu_native.h"

int mu_port_rows_enabled(void)
{
    return mu_host && mu_host->port_menu_rows && mu_host->port_menu_open && mu_host->port_menu_rows() != 0;
}

void mu_port_rows_open(const char* page)
{
    if (mu_host && mu_host->port_menu_open) mu_host->port_menu_open(page);
}

int mu_port_rows_label(const char* text, const MuPortLabelImage* labels, unsigned int count, unsigned char* out,
                       unsigned int out_size)
{
    MuPlateLabelImage images[MU_PORT_LABEL_IMAGES];
    unsigned int i;
    if (!mu_host || !mu_host->port_menu_label) return 0;
    if (count > MU_PORT_LABEL_IMAGES) count = MU_PORT_LABEL_IMAGES;
    for (i = 0; i < count; ++i) {
        images[i].pixels = labels[i].pixels;
        images[i].width = labels[i].width;
        images[i].height = labels[i].height;
        images[i].format = labels[i].format;
    }
    return mu_host->port_menu_label(text, images, count, out, out_size) != 0;
}

int mu_port_rows_description(const char* text, const unsigned char* model, unsigned int model_size, unsigned char* out,
                             unsigned int out_capacity)
{
    uint32_t size = 0;
    if (!mu_host || !mu_host->port_menu_description || !model) return 0;
    return mu_host->port_menu_description(text, model, model_size, out, out_capacity, &size) != 0 && size > 0;
}
