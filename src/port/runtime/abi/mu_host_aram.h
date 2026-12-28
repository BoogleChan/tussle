/* ARAM the native host backs (MuHostApi::aram_size): 32 MiB. The game sizes its animation heap (AllA)
 * from it. Kept out of mu_host.h, which is the ABI table and carries no build switches.
 * (Melee Unlocked gave Squad Strike builds 64 MiB; Squad Strike is not in slippi-crt-recomp.)
 * SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef MU_HOST_ARAM_H
#define MU_HOST_ARAM_H

#ifndef MU_HOST_ARAM_BYTES
#define MU_HOST_ARAM_BYTES 0x02000000u
#endif

#endif
