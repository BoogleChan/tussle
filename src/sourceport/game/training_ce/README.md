# Training CE: Training Mode Community Edition, natively

Training Mode - Community Edition by UnclePunch and the TM-CE contributors
(github.com/AlexanderHarrison/TrainingMode-CommunityEdition), compiled into the Source Port's game library
and grown here into our own edition. Plan and status: `docs/training-ce-plan.md`.

| Folder | What it is |
|---|---|
| `src/` | TM-CE's C, **1.4 dev 4** (commit `25167c5`), with Melee Unlocked's native edits (`#ifdef MU_NATIVE`) carried over from its port of `dda765b` (just after 1.4 d2) by a three-way merge. |
| `native/` | Melee Unlocked's native runtime for it: the module loader and C library shims (`tmce_runtime.c`), the on-screen displays (`tmce_osd.c`), UnclePunch's original assembly events rewritten in C (`legacy_*.c`). |
| `shim/`, `include/` | Melee Unlocked's glue: the game-side code TM-CE's PowerPC patches became (`mu_tmce*.c`), called from hooks in the decomp. To be reviewed one by one as they come in. |
| `MexTK-upstream/` | TM-CE's MexTK headers as they are (dev 4): the input `tools/tmce/gen_mextk.py` turns into the native MexTK headers (pointer sizes and layouts of the decomp's structs). |
| `assets/` | TM-CE's art as source (see its README); the port builds the `.dat` files from it and the player's disc. |

**Built with the game library** (`sourceport/game/CMakeLists.txt`, 2026-12-21). The decomp calls it through the `mu_tmce_*`
hooks (every one compared with TM-CE's patch list, 2026-12-21: `docs/training-ce-plan.md`, "Audit"), which run vanilla unless the 1P menu's Training CE row is chosen; it is never on online.

Recordings exported by a console TM-CE are converted by `src/rec_console.c` and `shim/mu_tmce_console.c`; `src/rec_console_layout.h` and `shim/mu_tmce_console_tables.inc` are generated (`tools/tmce/gen_console_tables.py`). See `docs/training-ce-plan.md`.
