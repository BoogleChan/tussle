# video_to_slp: finding a match's inputs again

Steps 1 and 2 of `docs/video-to-slp-plan-2026-12-26.md`: a real replay's inputs are hidden, and found again from what a video could show (each fighter's action, place, facing, percent and stocks, and roughly how far into an attack its pose is). No video is read yet. Results: `docs/video-to-slp-step1-2026-12-27.md`, `docs/video-to-slp-step2-2026-12-27.md`.

It runs the Native engine's own library (`melee_game.dll`) with no window, picture or sound. Nothing of the port is changed by it, and nothing here ships with the port.

| File | What it does |
|---|---|
| `engine.h`, `engine.cpp` | The game library in a program of its own: plays a frame with any inputs, keeps the match's state, goes back to a kept one |
| `search.cpp` | Finds the inputs, frame by frame |
| `blur.py`, `beam.cpp` | Clues made as poor as a video's, and the search for those: many versions of the match at once, plans played ahead |
| `check.cpp` | Plays a file of inputs against the clues; also the test that going back is exact, with times |
| `clues.py` | What the search may see of a replay |
| `habits.py` | What players usually press for each change of action, counted from other replays |
| `truth.py`, `against.py`, `judge.py` | The real inputs, for judging only; found against true inputs; every recorded field against the real match |
| `make_slp.py` | A `.slp` with the found inputs, for `melee_port --replay` |
| `scan.cpp`, `swap.cpp`, `profile.py` | For working on the search: what each stick value gives at a frame; how far back the true inputs are needed for a frame it couldn't do; where the time goes |

**To use it** (g++; `LIB` holds `melee_game.dll`, `.dbg`, `.snapexcl` and `src/port/runtime/abi/*.h`, copied from one build):

    bash build.sh LIB BIN check; bash build.sh LIB BIN search
    python habits.py a.habits NAME_OF_THE_GAME_TO_REBUILD replays/*.slp
    python clues.py GAME.slp GAME.clues 18FFFF
    BIN/search LIB/melee_game.dll GAME.iso GAME.clues a.habits GAME.found
    VSLP_ONCE=1 VSLP_DUMP=GAME.dump BIN/check LIB/melee_game.dll GAME.iso GAME.clues GAME.found
    python make_slp.py GAME.slp GAME.dump FOUND.slp

With blurred clues (step 2), instead of `search`:

    bash build.sh LIB BIN beam
    python blur.py GAME.clues GAME.blur round=0.5 every=2
    BIN/beam LIB/melee_game.dll GAME.iso GAME.blur a.habits GAME.found 60

`VSLP_FROM="FRAME GAME.truth"` starts from the real match at a frame, `VSLP_LONG` sets how many frames, `VSLP_EXACT=GAME.clues` judges the result, `VSLP_TALK=1` tells what happens. `check` with `VSLP_NEAR` (1.25 times the grid, at least 0.4) plays the inputs against the blurred clues (percent as a whole number then).

`18FFFF` is the replay's codes mask, as `melee_port --replay` prints it. `VSLP_RESUME=20` goes on from an earlier run, 20 frames back. Two players only; Ice Climbers' second climber is not looked at.

None of its inputs or outputs is committed: replays, clues and states hold players' or the disc's data.
