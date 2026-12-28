/* Moved out of shim/mu_pro_tag_robot.c (dropped with the Pro AI tag, slippi-crt-recomp): a port crash fix,
 * used by if/ifnametag.c's initSis. */
#include "mu_native.h"
#include <sysdolphin/baselib/sislib.h>

/* A text's whole buffer reserved at once (12-13): SIS grows a buffer 128 bytes at a time into a new block and never
 * reuses the old one for a larger size, so a text that keeps growing (the name tags, a sub-text per respawn) used up
 * the match's text heap ("Memory Empty" at sislib.c:86, 1.0.71). Contents only shrink in place, so a reserved buffer
 * never moves. Display only. */
void mu_sis_reserve(HSD_Text* t, unsigned size)
{
    SisBuffer* a = t != NULL ? t->alloc_data : NULL;
    u8* nb;
    unsigned used;
    if (a == NULL || a->data == NULL || a->size >= size) return;
    used = (unsigned) (a->end - a->data) + 1u;
    nb = HSD_SisLib_Alloc((s32) size);
    __builtin_memcpy(nb, a->data, used);
    HSD_SisLib_Free(a->data);
    a->end = nb + (used - 1u);
    a->data = nb;
    a->size = size;
    t->sis_buffer = nb;
}
