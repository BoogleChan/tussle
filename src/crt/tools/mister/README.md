# Groovy MiSTer output: offline test

`fake_groovy.cpp` stands in for MiSTer_groovy and the Groovy core: it runs a raster at the
modeline's line rate, answers INIT, SWITCHRES, GET_STATUS, GET_VERSION and blits with ACKs (as
`Main_MiSTer/support/groovy/groovy.cpp` does), with a network delay each way. Per blit it reports
where the header landed against the first picture line of the field it was meant for.

`client_test.cpp` drives `crt::mister::Output` the way the game's loop does: frame delay plans each
start, 3-7 ms of work, the picture is packed, the send waits for the hidden window.

Linux (from the repo root):

    g++ -std=c++17 -O2 crt/tools/mister/fake_groovy.cpp -o fake -lpthread
    gcc -O2 -c crt/third_party/lz4/lz4.c -o lz4.o
    g++ -std=c++17 -O2 -Icrt/include -Icrt/third_party/lz4 crt/tools/mister/client_test.cpp \
        crt/src/groovy_mister.cpp crt/src/frame_delay.cpp crt/src/frame_budget.cpp \
        crt/src/scan_timing.cpp crt/src/std_clock.cpp lz4.o -o client -lpthread
    ./fake 32100 0.3 0 12 &     # port, one-way delay ms, raw line of the first picture line, seconds
    ./client 0 1 0              # (unused), interlaced, lz4

Results on 2026-12-17 (0.3 ms each way): the one-way estimate settles at 0.30-0.33 ms, headers land
about 22 lines before the target field's picture (in its blanking), 0-4 late of ~230, for 480i,
240p, raw and LZ4, and with the picture starting at raw line 0 or 20.
