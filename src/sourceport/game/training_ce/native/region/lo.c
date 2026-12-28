/* The start of a TM-CE module's data (CMakeLists.txt puts this first in the module, hi.c last): its options, which an
 * online event starts from TM-CE's own (shim/mu_event_online.c). SPDX-License-Identifier: GPL-2.0-or-later */
#define NAME_(m, part) tmce_region_##m##_##part
#define NAME(m, part) NAME_(m, part)
char NAME(TMCE_MODULE, data_lo)[32] __attribute__((aligned(32))) = { 1 };
char NAME(TMCE_MODULE, bss_lo)[32] __attribute__((aligned(32)));
