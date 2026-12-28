# Smashketball's and Soccer's files

For the lobby game modes after Smash Remix's (https://github.com/JSsixtyfour/smashremix); `docs/smashketball-mode-2026-12-25.md`.
- `GrSkb.dat`, `GrSoc.dat`: the two courts. Remix's shapes, sizes and layout; models, textures and lighting made by
  `python tools/court_builder/courts.py <out>`. Change the script, not the files.
- `hoops.ssm`: the ball's and the buzzer's sounds, Remix's own, made into Melee's format by
  `python tools/court_builder/sounds.py <Remix's .aifc folder> <out .ssm>`.

Nothing here is from Melee's disc. The build packs them with Training CE's files (`tools/training_ce/embed_assets.py`).
Remix's repository carries no license: see the design document before publishing.
