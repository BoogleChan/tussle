/* Training CE's event menu: the program's calls for mu_event_stage.c, MuHostApi::event_clip (version 73). Apart from it because
 * the host's headers and the decomp's controller header each define ssize_t. SPDX-License-Identifier: GPL-2.0-or-later */
#include <string.h>
#include "mu_shim.h"
#include "mu_event_host.h"

static int have(void) { return mu_host != NULL && mu_host->version >= 73 && mu_host->event_clip != NULL; }

int me_clip_host(const char* name, int frame, const float* box, float bright, int* length, unsigned* buttons, float* stick, float* c)
{
    MuEventClip io;
    int state;
    if (!have()) {
        return 0;
    }
    memset(&io, 0, sizeof io);
    io.name = name;
    io.frame = frame;
    io.x0 = box[0];
    io.y0 = box[1];
    io.x1 = box[2];
    io.y1 = box[3];
    io.bright = bright;
    state = mu_host->event_clip(&io);
    *length = io.length;
    *buttons = io.buttons;
    memcpy(stick, io.stick, sizeof io.stick);
    memcpy(c, io.c, sizeof io.c);
    return state;
}

void mu_wg_flush(void);

void me_clip_draw(void)
{
    if (mu_host != NULL && mu_host->version >= 75 && mu_host->event_clip_draw != NULL) {
        mu_wg_flush();   /* what the game has drawn so far comes before it */
        mu_host->event_clip_draw();
    }
}

void me_clip_close(void)
{
    if (have()) {
        mu_host->event_clip(NULL);
    }
}
