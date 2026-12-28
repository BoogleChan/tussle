#!/bin/bash
# Builds the netplay tests with g++ (MinGW, on Windows) and runs them: the real online layer and ENet, the rest of the
# host stood in for by netplay_stubs.cpp. No game, disc or server needed. Run from src/port:
#   bash tests/netplay_check.sh [folder for the build, default ../../build/netplay-check]
# Prints each test's result; the online flow's "=" lines go to <folder>/flow.txt, to compare before and after a change.
cd "$(dirname "$0")/.." || exit 1
O=${1:-../../build/netplay-check}; mkdir -p "$O"
F="-std=c++17 -O1 -D_WIN32_WINNT=0x0A00 -DNOMINMAX -Iruntime -Iruntime/host -Iruntime/ppc -Iruntime/hle -Iruntime/gx -Iruntime/abi -Iruntime/online -Iapp -Ithird_party -Ithird_party/enet/include -I../../build/port/generated_native -I. -I./generated"
L="-Wl,--wrap=enet_packet_create -static -lws2_32 -lwinmm -lwinhttp -lcrypt32 -lbcrypt"
SRCS="runtime/hle/slippi_net runtime/hle/slippi_online runtime/online/lobby_net runtime/online/lobby_match runtime/hle/slippi_mm_ws runtime/hle/slippi_input_suggestions runtime/host/early_input tests/netplay_stubs"
TESTS="online_flow slippi_account slippi_netplay_rematch slippi_lobby_round slippi_lobby_guests slippi_lobby_drop"
pids=(); LIB=""
job() { "$@" & pids+=($!); while [ "$(jobs -rp | wc -l)" -ge 6 ]; do sleep 0.1; done; }
for s in $SRCS; do o="$O/$(basename $s).o"; LIB="$LIB $o"; job g++ $F -c $s.cpp -o "$o"; done
for t in $TESTS; do job g++ $F -c tests/${t}_test.cpp -o "$O/$t.o"; done
for c in callbacks compress host list packet peer protocol win32; do LIB="$LIB $O/enet_$c.o"
  job gcc -O1 -w -Ithird_party/enet/include -D_WIN32_WINNT=0x0A00 -c third_party/enet/$c.c -o "$O/enet_$c.o"; done
for p in "${pids[@]}"; do wait $p || { echo "a file does not compile"; exit 1; }; done
pids=(); for t in $TESTS; do job g++ "$O/$t.o" $LIB -o "$O/$t.exe" $L; done
for p in "${pids[@]}"; do wait $p || { echo "a test does not link"; exit 1; }; done
fail=0; pids=()   # each test has ports of its own, so they can run together
for t in $TESTS; do ( NETPLAY_WIRE=1 timeout 110 "$O/$t.exe" > "$O/$t.txt" 2>&1 ) & pids+=($!); done
i=0; for t in $TESTS; do if wait ${pids[$i]}; then echo "PASS $t"; else echo "FAIL $t"; tail -5 "$O/$t.txt"; fail=1; fi; i=$((i+1)); done
grep "^=" "$O/online_flow.txt" | sort > "$O/flow.txt"
exit $fail
