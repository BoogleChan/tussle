# Melee mockup kit

Makes a playable mockup of a menu in a browser, out of the game's own models, animations, pictures and text font, taken
from your own disc. For agreeing on a look before writing it in C++. The full guide is `docs/melee-mockup-tool.md`.

    python tools/melee_mockup/pack.py new "<your Melee 1.02 .iso>" mockups/my-menu     then open mockups/my-menu/index.html
    python tools/melee_mockup/pack.py list "<iso>" GmTou1p.usd                         what a disc file holds
    python tools/melee_mockup/pack.py pack "<iso>" mockups/my-menu/recipe.json mockups/my-menu     after changing the recipe
    python tools/melee_mockup/shot.py mockups/my-menu mockups/shots first="60" open="60,a,40"      pictures at exact frames

| File | What it is |
|---|---|
| `pack.py` | Reads the disc and writes `pack.js` / `pics.js`. Python with NumPy |
| `hsd_archive.py`, `gx_textures.py` | Its readers for the game's model archives and pictures |
| `hsd.js` | Plays the models in WebGL as the game's engine does |
| `kit.js` | The page's engine: 60 ticks a second, input, text, plates, windows, cursor, hints |
| `viewer.html` | Every model in a pack: scrub its frames, show one joint, read what moves when |
| `starter/` | The page `new` copies: a small menu to change |
| `examples/lobby/` | The agreed lobby mockup (`new ... --example lobby`) |
| `examples/war-stocks/` | War Mode's stocks on the match display: the game's own stock flight, effects and "+1" (needs the three effect files its recipe names) |
| `examples/game-mode/` | The Game Mode window over the real character select (`--example game-mode`); agreed and built |
| `examples/hazard-mode/` | Hazard Mode: the select's icons as cards, pieces of many stages placed on a real one, fighter stills under the wire frames' grid (needs `spark12.json` and `break.json`, made by `effect/effect_frames`) |
| `win_show.py`, `win_show.js` | The win on the doors (lights, confetti, Success! and Failure), from the game's own numbers in `mu_win_show.h` |
| `shot.py` | Screenshots without opening a browser. Needs playwright |

`mockups/` is git-ignored. `pack.js` and `pics.js` hold the game's art: never commit them.
