/* Akaneia's art for Tag Mode, Turbo Mode and Tennis Mode's deuce (mu_akaneia.c).
 * SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef MU_AKANEIA_H
#define MU_AKANEIA_H
#include <sysdolphin/baselib/forward.h>
enum { AK_TAG, AK_TURBO, AK_DEUCE };
/* The archive's one public object, in the match's memory; NULL when it cannot be read. Load it as the match starts. */
void* mu_akaneia_art(int which);
/* Volleyball's deuce sign: its model, motion and camera, as its court has them. Returns whether they are all there. */
int mu_akaneia_deuce(HSD_Joint** joint, HSD_AnimJoint** anim, HSD_CObjDesc** camera);
#endif
