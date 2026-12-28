/* The port's large buffers, outside the game library (mu_work.h). SPDX-License-Identifier: GPL-2.0-or-later */
#include "mu_host.h"
#include "mu_shim.h"
#include <mu_work.h>

#define USERS(X) X(controllers_draw) X(event_stage) X(event_pad) X(video_kit) X(menu_kit) X(cosmetics) X(online_words) X(online_stage) X(hazard_lines) X(hazard_models) X(hazard_wire) X(hazard_kinds) X(hazard_cards)

#define DECLARE(name) void mu_work_##name(void);
USERS(DECLARE)
#undef DECLARE

static unsigned char *next, *end;

void* mu_work_take(unsigned int size)
{
    unsigned char* at = next;
    size = (size + 63u) & ~63u;
    if (at == 0 || (unsigned int) (end - at) < size) {
        mu_host->panic("mu_work.c", __LINE__, "no room left for the port's work memory (WORK_MEMORY_SIZE, source_host.cpp)");
    }
    next += size;
    return at;
}

void mu_work_init(void)
{
    uint32_t size = 0;
    next = mu_host->work_memory(&size);
    end = next + size;
#define TAKE(name) mu_work_##name();
    USERS(TAKE)
#undef TAKE
}
