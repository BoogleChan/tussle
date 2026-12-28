/* Memory for the port's own large buffers (pictures it draws, files on their way in), outside the game library.
 *
 * The library, its zeroed storage included, shares the first 64 MB with the in-game menu and the lobby's screens
 * (source_host.cpp, MENU_MEMORY_*), whose palettes need the last megabyte: past 0x83F00000 they don't open.
 * So a buffer over about 100 KB goes here instead:
 *
 *     static struct { _Alignas(32) u8 pixels[512 * 512]; int ready; }* d_at;
 *     #define D (*d_at)
 *     MU_WORK(my_page, d_at)               and its name in mu_work.c's list
 *
 * Zeroed, 64-byte aligned, there before the game starts, never freed, and in no rollback snapshot. Textures may be here
 * (GX's texture addresses reach 512 MB). A palette may not: it stays a static (GXInitTlutObj, first 64 MB only).
 * SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef MU_WORK_H
#define MU_WORK_H

void* mu_work_take(unsigned int size);
void mu_work_init(void);   /* mu_entry.c, once the host is known */

#define MU_WORK(name, pointer) void mu_work_##name(void) { (pointer) = mu_work_take(sizeof *(pointer)); }

#endif
