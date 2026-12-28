# slippi-crt-recomp

Super Smash Bros. Melee (NTSC 1.02) as a native Windows program, with Slippi online and CRTs at the lowest latency
as the first display target. It is a modified version of [Melee Unlocked](https://github.com/Hero88go/melee-unlocked).

One program holds two engines (Settings > Game > Engine):
- **Native** (the default): the game's code from the Melee decompilation, compiled for the PC;
- **Recomp**: the game's code translated from your own disc.

Around the game: online lobbies with rooms, spectating and tournaments, extra game modes, Training Mode CE, a replay
browser and player, custom skins and music, and Phillip's AI.

**You need your own Melee NTSC 1.02 ISO.** It is not in this repository, and neither are the disc's files:
- to **build**: the Recomp's code is translated from your disc's `main.dol`;
- to **play**: models, stages, menus and sounds are read from your disc when the game starts.

## Layout
| Folder | What it holds |
|---|---|
| `src/port/` | The program: `app/` (main, settings, controls, the launcher), `runtime/` (the console's system, the renderers, Slippi and lobby online), Slippi's code tables (`slippi_sys*`) and the tests |
| `src/sourceport/` | The Native engine's game library: `game/` (our code beside the decompilation's) and `patches/` (the changes to it) |
| `src/crt/` | The CRT display module: frame delay on the beam, Switchres modes, the Vulkan presenter, Groovy MiSTer output. No game code; other programs can use it |
| `tools/` | The translator (`tools/recomp/`) and build and test tools ([list](tools/README.md)) |
| `tests/` | The CRT module's tests |
| `third_party/` | Switchres and Vulkan-Headers (`src/port/third_party` has the port's) |
| `docs/licenses/` | Licences and credits [NOTICE](NOTICE) points to |

Comments in the source sometimes name other files in `docs/`: those are the developer's own notes and are not published.

## Building
Windows x64. Install:
- Visual Studio 2022 or 2026 with "Desktop development with C++" (it brings CMake);
- Python 3 and Git;
- MinGW-w64 GCC 14 or newer with Ninja, for the Native engine: `winget install BrechtSanders.WinLibs.POSIX.UCRT`.

Then, in PowerShell in this folder (with `cmake` and `python` on the PATH):

1. Translate the game's code from your ISO (writes `src/port/generated/`):
   ```powershell
   mkdir build
   python tools/extract_dol.py "<your.iso>" build/main.dol
   python tools/recomp/recomp.py --dol build/main.dol --gct-base 0x8065CC80
   ```
2. Optional, for Phillip's AI (the game builds and runs without them):
   ```powershell
   python tools/fetch_onnxruntime.py --windows
   python tools/fetch_pro_ai.py
   ```
3. Build the program:
   ```powershell
   cmake -S src -B build -G "Visual Studio 17 2022" -A x64
   cmake --build build --config Release --target melee_port --parallel
   ```
4. Build the Native engine's game library. `<mingw>` is the folder that holds `bin\gcc.exe`, with forward slashes. The
   first command fetches the decompilation and applies the patches:
   ```powershell
   python tools/prepare_native_sources.py
   cmake -S src/sourceport/game -B build-sourceport -G Ninja "-DCMAKE_MAKE_PROGRAM=<mingw>/bin/ninja.exe" "-DCMAKE_TOOLCHAIN_FILE=$PWD/src/sourceport/cmake/mingw-w64-x86_64.cmake" "-DMELEE_MINGW_ROOT=<mingw>" -DYOUGAME_RANKED_BRANCH=OFF
   cmake --build build-sourceport --target melee_game --parallel
   copy build-sourceport/melee_game.dll, build-sourceport/melee_game.snapexcl, build-sourceport/melee_game.confn build/port/Release/
   ```
5. Play:
   ```powershell
   build/port/Release/melee_port.exe --iso "<your.iso>"
   ```

The program and the game library only work as a pair: after changing `src/port/runtime/abi/`, build both.

## Credits and licence
GPL-3.0-or-later (see [LICENSE](LICENSE)). Everyone whose work is in it, and under what terms, is in [NOTICE](NOTICE): Melee
Unlocked by Hero88go, Project Slippi, the Melee decompilation (doldecomp/melee), Training Mode - Community Edition by UnclePunch
and contributors, the Akaneia Build, Smash Remix, Switchres and others. Some of these projects publish no licence of their own;
their parts are credited there and stay their authors'.

Super Smash Bros. Melee is the property of Nintendo and HAL Laboratory. This project is not affiliated with or endorsed by
them, or by the projects above.
