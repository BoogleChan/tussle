// Cosmetics, module sheik_portrait: Sheik's picture for a room's character select (docs/sheik-switch-2026-12-26.md).
//
// The disc has a portrait of every fighter but her. This one is made from what it does have: her model in the costume,
// in her victory pose of the results screen, lit as the game lights fighters there, with the shadow the others'
// portraits have behind them. Worked out here, on a thread of its own, so nothing is drawn or compiled for it in the game.
//
// Plain computation on the files' bytes, like skin.h. SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "pictures.h"
#include "skin.h"

namespace cosmetics {

// 136x188, as MnSlChr's portraits. `costume`: PlSk<costume>.dat, a skin's colours already in it or not; `data`: PlSk.dat;
// `results`: GmRstMSk.dat. Empty when one of them isn't what it should be.
Bitmap sheik_portrait(const DatFile& costume, const DatFile& data, const DatFile& results);

}  // namespace cosmetics
