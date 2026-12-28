# Tag, Turbo and Volleyball Mode's art, as source

From the Akaneia Build 1.0.1 by Team Akaneia (https://github.com/akaneia/akaneia-build), whose game modes these are:
- `IfTag/`: the arrow over the player who is "it" (`IfTag.dat`).
- `IfTrb/`: Turbo's pink flash, a fighter colour animation (`IfTrb.dat`).
- `GrMVb/`: Volleyball's court with its ball (`GrMVb.dat`), without the console code compiled into it
  (`tools/training_ce/strip_mex_code.py`). 78 of its pieces (22,724 bytes) are Melee's: only where they are on the disc is kept.
- `IfDeuce/`: Volleyball's deuce sign alone, for Tennis Mode: model, motion and camera, cut out of `GrMVb.dat` by
  `tools/training_ce/take_part.py` (`deuce_joint=ddbb0 deuce_anim=<the first pointer at ddbf0> deuce_camera=ddc0c`).
  Built into the library like the two above.
- `volley.ssm`: Volleyball's six sounds. None of the sample data is in Melee's own sound files.

Taken apart by `tools/training_ce/split_dat.py` as Training CE's art is (`../../training_ce/assets/README.md`). Nothing
in Tag's and Turbo's comes from Melee's disc: all of it is Akaneia's own, and every sound and effect those two use is the
game's, read from the player's disc. The build puts those two together again (`tools/embed_dat.py`, byte for byte Akaneia's files) into the
game library; `shim/mu_akaneia.c` loads them.
Volleyball's are too large for that: they are built with Training CE's files, once, on the player's PC
(`tools/training_ce/embed_assets.py`, `DiscFiles\training_ce`), and the game reads them as `TCE/GrMVb.dat` and
`TCE/volley.ssm`. Akaneia's repositories carry no license: see
`docs/tag-turbo-modes-2026-12-21.md` before publishing.
