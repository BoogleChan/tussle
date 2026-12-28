#!/bin/bash
# build.sh <folder for the objects and the program>: effect_frames, with g++, from the launcher's sources
set -e
cd "$(dirname "$0")/../../../src/port"
O="$1"; mkdir -p "$O"; T=tests/hit_effects; L=app/launcher
for f in ../../tools/melee_mockup/effect/effect_frames.cpp $T/gxmini.cpp $L/{canvas,hsd_model,hsd_anim,fighter_model,fighter_dynamics,stadium_screen,stage_model,menu_art,particles,effects,effects_fighters,effects_articles,effects_colanim,effects_sounds,col_anim,hit_detect}.cpp runtime/hle/replay_library.cpp runtime/gx/gx_texture.cpp; do
  o="$O/$(basename $f .cpp).o"
  [ "$o" -nt "$f" ] || g++ -std=c++17 -O1 -w -include cstddef -include cstring -include cmath -I$T/stub -I$T -I$L -Iruntime/hle -Iruntime/gx -Ithird_party -c $f -o "$o" &
done; wait
g++ "$O"/*.o -static -o "$O/effect_frames"
