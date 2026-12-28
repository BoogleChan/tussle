# Training CE's art, as source

Training Mode CE (UnclePunch and the TM-CE contributors; 1.4 dev 4, commit `25167c5`) keeps its art in four
HSD archives: `eventMenu.dat` (the Lab's menus, the tip pop-up), `lab.dat` (the controller display, the DI
sticks, the recording export menu, the memory card icon and banner), `labCSS.dat` (the recording import menu
on the character select) and `wavedash.dat` (the Wavedash HUD and target). Part of each is copied from Melee.

Each folder here is one archive, taken apart by `tools/training_ce/split_dat.py`:
- `own.bin`: TM-CE's own bytes, object after object (pointer words zeroed).
- `manifest.json`: every object in order, either `own` (its offset in own.bin) or `disc` (a Melee file, the
  offset, a SHA-1 of the bytes, and TM-CE's bytes where the padding after it differs); then the archive's
  pointers, symbols and header.

Nothing of Melee's is here. The archives are built on the player's PC from this and their own disc
(`tools/training_ce/build_dat.py` is the reference; the port's builder, `src/port/runtime/host/training_ce_files.cpp`, does the same once into `DiscFiles\training_ce\` with the disc's extraction, and the Native engine serves them to the game as `TCE/<name>`), and come out byte for
byte as TM-CE's. To change TM-CE's art, change the source here (later: pictures as PNG, models as data).
