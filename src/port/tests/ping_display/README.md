# Ping display check

Draws the ping display (`runtime/gx/gx_osd.*`) without the game: over a match picture at 480 lines and at 240p, and in the black bar at several window sizes. It also checks that pieces stay inside the bar and off each other, that unchanged lines aren't drawn again, that the lines go away after a second, and prints the slowest frame.

It doesn't run the renderers: how each one places the pictures in the window has to be seen in the game.

From `src/port` (MinGW g++):

    g++ -std=c++17 -O2 -c -Iruntime/gx -Itests/hit_effects/stub -Itests/hit_effects tests/hit_effects/gxmini.cpp -o gxmini.o
    g++ -std=c++17 -O2 -w -Iruntime/gx -Iruntime/host -Iruntime/ppc -Iruntime -Itests/hit_effects tests/ping_display/ping_display_check.cpp runtime/gx/gx_osd.cpp runtime/gx/gx_texture.cpp gxmini.o -static -o ping_check.exe
    ping_check.exe ../../old-build/game/build/main.dol match.ppm <out folder>

`match.ppm` is any 640x480 picture (P6). The disc's `main.dol` and the pictures are never committed.
