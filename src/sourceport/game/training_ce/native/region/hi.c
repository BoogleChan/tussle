/* The end of a TM-CE module's data (see lo.c). SPDX-License-Identifier: GPL-2.0-or-later */
#define NAME_(m, part) tmce_region_##m##_##part
#define NAME(m, part) NAME_(m, part)
char NAME(TMCE_MODULE, data_hi)[32] __attribute__((aligned(32))) = { 1 };
char NAME(TMCE_MODULE, bss_hi)[32] __attribute__((aligned(32)));
