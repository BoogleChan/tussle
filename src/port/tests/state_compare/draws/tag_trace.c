/* Where the real game shows each player's P1-P4 tag (if/ifnametag.c), a line a frame: TAGS=<file>. Linked into the
 * recorder's private copy only, compiled as the decomp is. SPDX-License-Identifier: GPL-2.0-or-later */
#include <melee/cm/types.h>
#include <melee/ft/types.h>
#include <melee/pl/player.h>
#include <sysdolphin/baselib/gobj.h>
#include <sysdolphin/baselib/jobj.h>

extern Camera game_camera;
extern void* mu_nametag_gobj(int slot);
extern void mu_camera_line(void* file, int frame, const float* v);   /* gx_recorder.c */
extern void mu_tag_line(void* file, int frame, int slot, int shown, float x, float y, int timer);   /* gx_recorder.c: the decomp's stdio has no fprintf */

void mu_tag_trace(void* file, int frame)
{
    int i;
    float cam[9];
    for (i = 0; i < 3; i++) {
        cam[i] = (&game_camera.transform.position.x)[i];
        cam[3 + i] = (&game_camera.transform.interest.x)[i];
    }
    cam[6] = game_camera.transform.fov;
    cam[7] = game_camera.translation.x; /* the shake */
    cam[8] = game_camera.translation.y;
    mu_camera_line(file, frame, cam);
    for (i = 0; i < 4; i++) {
        HSD_GObj* g = mu_nametag_gobj(i);
        HSD_GObj* f;
        HSD_JObj* j;
        if (g == NULL || Player_GetPlayerSlotType(i) == 3) {
            continue;
        }
        j = g->hsd_obj;
        f = Player_GetEntity(i);
        mu_tag_line(file, frame, i, !(HSD_JObjGetChild(j)->flags & JOBJ_HIDDEN), j->translate.x,
                j->translate.y, f != NULL ? ((Fighter*) f->user_data)->x209A : -1);
    }
}
