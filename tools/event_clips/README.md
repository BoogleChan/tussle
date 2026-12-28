# event_clips: the recordings on Training CE's event menu's television

Each example is a recording of the event itself: the real game, the event's own code and CPU, and port 1 played frame by frame from a script. The program's replay viewer plays it. The clips hold Slippi's events and nothing from the disc; they are in `src/port/app/source/event_clips/` (31 of them, 335 KB) and are built into the program.

| File | What it does |
|---|---|
| `takes.py` | every take: the event, the seed, the frames shown, the speed, the crop, the captions, the controller. **Change this one.** |
| `record.py` | records takes in the game and packs them |
| `recorder.patch` | what the game library needs to record: scripted controllers, a fixed random seed, Slippi's events in a file, Slalom's poles and Brinstar's lava. Never in a build for players |
| `pack.py` | a recording into a clip; the format is described in `app/launcher/event_clip.cpp` |
| `embed_clips.py` | the clips as a header (CMake runs it) |

## Changing an example
1. In a copy of the source: `patch -p1 < tools/event_clips/recorder.patch`, and build `melee_game.dll`. Put it beside a `melee_port.exe` in a folder of its own.
2. Change the take in `takes.py`. Frames are Slippi's: -123 the fight's first, 0 GO.
3. `python tools/event_clips/record.py <run folder> <iso> <work folder> src/port/app/source/event_clips <take>`
4. Look at it: `src/port/tests/event_clips/build_check.sh`, then `clip_check` (it writes the frames asked for as pictures).
5. If the speed, captions or length changed, make the menu's tables again: `tools/melee_mockup/examples/event-menu/tables.py`.

The same take gives the same recording. Checked 2026-12-24: all 31 recorded again, 27 the same byte for byte, 4 with only the stored seed different.
