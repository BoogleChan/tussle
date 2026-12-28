#ifndef REC_CONSOLE_H
#define REC_CONSOLE_H

/* Native build: recordings exported by Training Mode CE on a console or in Dolphin. */

#include "../MexTK/mex.h"
#include "rec_data.h"
#include "rec_console_layout.h"

static inline u32 RecConsole_U16(const u8 *p) { return ((u32)p[0] << 8) | p[1]; }
static inline u32 RecConsole_U32(const u8 *p) { return (RecConsole_U16(p) << 16) | RecConsole_U16(p + 2); }

/* An export starts with its format's number, big-endian on the console. */
static inline bool RecConsole_Is(const u8 *export) {
    u32 version = RecConsole_U16(export + CM_version);
    return version == 1 || version == 2;
}

/* The header of a console export, made native where it is; a native one is left alone. */
static inline ExportMetadata *RecConsole_FixMetadata(ExportMetadata *metadata) {
    u8 console[CM_SIZE];
    memcpy(console, metadata, sizeof(console));
    if (!RecConsole_Is(console)) return metadata;
    metadata->version = RecConsole_U16(console + CM_version);
    metadata->image_width = RecConsole_U16(console + CM_image_width);
    metadata->image_height = RecConsole_U16(console + CM_image_height);
    metadata->enable_hazards = console[CM_image_height + 2] >> 7;
    metadata->stage_external = RecConsole_U16(console + CM_stage_external);
    metadata->stage_internal = RecConsole_U16(console + CM_stage_internal);
    metadata->year = RecConsole_U16(console + CM_year);
    metadata->filename[sizeof(metadata->filename) - 1] = 0;
    // the import screen looks these up in tables of names; a file they are wrong in can't be loaded
    if (metadata->stage_internal >= 38 || metadata->hmn >= 33 || metadata->cpu >= 33)
        metadata->version = metadata->stage_internal = metadata->hmn = metadata->cpu = 0;
    return metadata;
}

/* A savestate's copy of the Lab's own data (LabData), made native: lab.c. */
void RecConsole_LabData(u8 *dst, const u8 *src);

/* Applies every event of a console export, each made native first. False when the file is damaged. */
bool RecConsole_Apply(const u8 *export, u32 size, bool (*apply_event)(void *data, u32 event));

#endif
