#!/bin/bash
# build.sh <folder with melee_game.dll, .dbg, .snapexcl and the mu_host.h they were built with> <output folder>
set -e
here="$(cd "$(dirname "$0")" && pwd)"; lib="$1"; out="$2"; mkdir -p "$out"
[ "$lib/melee_game.names" -nt "$lib/melee_game.dbg" ] || nm "$lib/melee_game.dbg" | awk '$3=="unseen"||$3=="HSD_RandSeedPtr"{print $3, $1}' > "$lib/melee_game.names"
g++ -std=c++20 -O2 -Wall -Wno-cast-function-type -Wno-invalid-constexpr -I"$lib" -I"$here" "$here/engine.cpp" "$here/${3:-check}.cpp" -static -o "$out/${3:-check}.exe"
