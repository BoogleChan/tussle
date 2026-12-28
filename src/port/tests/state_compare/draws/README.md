# The replay preview against the real game, draw by draw

Plays a replay in the Native engine (the real game's code) and in the launcher's preview, writes down everything each one draws, and compares the two. It finds what a picture or a joint log doesn't: a wrong texture, a colour, a light, blending, a mesh drawn at the wrong time or not at all. No window opens.

**What it can't tell.** The reference is our Native engine, not a console. Things the game decides at random (sparks, egg-shell pieces, pill colours, some particles) never match. The dataset has only the six tournament stages.

## How it works
- `gx_draws.h` reads a stream of GX commands and lists every draw: its mesh, place, textures (hashed), TEV stages, blending, depth, fog, lights. Both sides are read by this same code, so **change it and both sides must be recorded again**.
- The game's side: `build_recorder.py` links a private copy of `melee_game.dll` with `gx_recorder.c` in it, from the last build's objects (`build-sourceport`, only read; don't run it while a build is going). The shipped library has no recorder.
- The preview's side: `../probe.cpp`, which draws in the launcher's order.
- `compare_draws.py` matches meshes by their own bytes, as both run the disc's display lists. `tev.py` works out the colours, so two setups that give the same picture count as the same.

## Run (MinGW first on PATH; `OUT` on a drive with room: about 200 MB a match)
    OUT=D:/x bash record.sh build               # the recorder and the preview's runner; `build preview` for the second alone
    python fetch_replays.py D:/x/replays        # varied ranked replays, every character (about 350 MB is read)
    OUT=D:/x JOBS=4 LIMIT=300 GXD_FRAMES=-39:20000:151 bash record.sh D:/x/replays/*.slp
    PREVIEW_ONLY=1 OUT=... bash record.sh ...   # after changing only the preview
    python summary.py D:/x/r                    # all matches together

`GXD_FRAMES` is from:to:step. Use a step that isn't a multiple of 2 or 4, or blinking things are always seen in the same half. To follow one fault, record every frame of a short stretch (step 1).

## Finding a fault
| Script | Shows |
|---|---|
| `summary.py <folder>` | totals for each model, and the matches where each difference is commonest |
| `why.py <folder/name> <what>` | one difference grouped by model and mesh |
| `show.py <folder/name> <frame> <game draw> <preview draw>` | one matched pair in full |
| `missing.py <folder/name>` | meshes only the game draws |
| `order.py <folder/name> [frame]` | the drawing order of both |
| `passes.py <folder/name>` | differences by pass and lights |

## The P1-P4 tags, the camera and its shakes
`TAGS=<file>` makes the recorder (`tag_trace.c`; also give `GXD_FRAMES=0:30000:1`) and the probe write, for every frame, whether each tag is up and where, the match camera, and its shake; and, as `quake <frame> <kind>`, each shake asked for (the recorder adds the functions that asked, and its kinds count one higher). `python tag_check.py <game.txt> <prev.txt>` compares them. A tag a few pixels off on every frame of a stretch usually means the camera is: that is how two camera faults were found (Yoshi's Story's countdown, Nana's respawn).

## Effects: missing, at the wrong time, in the wrong place
Particles are placed at random, so they can't be paired one by one. Four checks, from the quickest:

| Check | Finds |
|---|---|
| `OUT=D:/x JOBS=6 bash record.sh effects <replay.slp>...`, then `python effect_starts.py D:/x [names] [all]` | effects one side starts and the other doesn't ("never", "not game"), a different number ("differs"), the same number at other frames ("when"). A stage's own are listed per stage. `PREVIEW_ONLY=1` redoes only our side. About 20 seconds a match |
| `python effect_places.py <game.gxd> <prev.gxd> [all]` | effects that start but are drawn elsewhere: how much of each picture is in view, how far apart the two sides are on the screen |
| `python ambient.py <name> [all]` | a stage's constant effects: the share of frames, the number, the middle and spread |
| the state logs (`../check_all.sh`, `CMPS=misc`) | particles by bank against the game's memory |

**Use both of the first two.** Fountain of Dreams' hit bursts were started in the right number and drawn off the screen; only the second sees that. A handful of random drawings moves the middle a lot: believe a difference only with many drawings, and over a whole match for things that come in clusters (Fountain's falling stars: 17 at a time).

**Sounds:** `SOUNDS=<file>` makes the recorder and the probe write each sound started (`<frame> start <id> <volume> <pan> <track> <channel>`; the recorder adds who asked). `python sound_starts.py` compares them, by the function that asks. Run it after a change to `effects_sounds.cpp` or to when effects start.

**Pictures side by side** settle the rest: the game's with `melee_port --hidden --fast --engine native --replay <file> --frames N --screenshot <folder> --screenshot-at a,b,c`, ours with the launcher picture tool, at the same match clock (game picture n is match frame n - 125). They found the clock a frame ahead, the damage number a frame early, the missing bubble and Stadium's wrong text, none of which a count shows.

Never commit the replays or the recordings.
