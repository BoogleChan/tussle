/* The Akaneia Build's art for its Tag and Turbo modes and Volleyball's deuce sign (../akaneia/assets/README.md): all of it Akaneia's own, so it is
 * kept in the repository and built into this library (tools/embed_dat.py). Copied into the match's memory each time, as
 * a file from the disc would be: reading an archive writes its pointers.
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include <string.h>
#include <dolphin/os.h>
#include <sysdolphin/baselib/archive.h>
#include <sysdolphin/baselib/memory.h>
#include "mu_akaneia.h"
#include "mu_akaneia_assets.h"

static HSD_Archive* akaneia_open(int which)
{
    static const struct { const u8* at; u32 size; } files[] = {
        { dat_IfTag, sizeof dat_IfTag }, { dat_IfTrb, sizeof dat_IfTrb }, { dat_IfDeuce, sizeof dat_IfDeuce },
    };
    const u32 size = files[which].size;
    HSD_Archive* ar = HSD_MemAlloc(sizeof *ar);
    u8* data = HSD_MemAlloc((ssize_t) ((size + 31) & ~31u));
    if (ar == NULL || data == NULL) {
        return NULL;
    }
    memcpy(data, files[which].at, size);
    return HSD_ArchiveParse(ar, data, size) == 0 ? ar : NULL;
}

void* mu_akaneia_art(int which)
{
    HSD_Archive* ar = akaneia_open(which);
    return ar == NULL ? NULL : HSD_ArchiveGetPublicAddress(ar, which == AK_TAG ? "Tag_scene_models" : "turboColAnimData");
}

int mu_akaneia_deuce(HSD_Joint** joint, HSD_AnimJoint** anim, HSD_CObjDesc** camera)
{
    HSD_Archive* ar = akaneia_open(AK_DEUCE);
    if (ar == NULL) {
        return 0;
    }
    *joint = HSD_ArchiveGetPublicAddress(ar, "deuce_joint");
    *anim = HSD_ArchiveGetPublicAddress(ar, "deuce_anim");
    *camera = HSD_ArchiveGetPublicAddress(ar, "deuce_camera");
    return *joint != NULL && *anim != NULL && *camera != NULL;
}
