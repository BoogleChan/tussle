/* Training CE's event menu's calls to the program (mu_event_host.c), in plain types: the host's headers and the decomp's
 * controller header each define ssize_t. SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef MU_EVENT_HOST_H
#define MU_EVENT_HOST_H
/* A frame of a recorded example, by name; box: x0 y0 x1 y1 of the picture's 640 by 480; bright: 0 not shown, to 1. 0: there
 * is none, 1: not ready, 2: ready: its frames, and what was held: PAD's buttons, the stick and the C-stick, -1 to 1. */
int me_clip_host(const char* name, int frame, const float* box, float bright, int* length, unsigned* buttons, float* stick, float* c);
void me_clip_draw(void);    /* the frame it last chose, among the game's own drawing: call it from the menu's draw */
void me_clip_close(void);
#endif
