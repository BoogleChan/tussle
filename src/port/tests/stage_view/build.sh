#!/bin/bash
# Builds tests/stage_view/stage_view (objects in tests/stage_view/obj/, rebuilt when the .cpp is newer; delete that
# folder after changing a header). Run from src/port, with g++ on the PATH.
set -e
cd "$(dirname "$0")/../.."
mkdir -p tests/stage_view/obj
SRCS="tests/stage_view/stage_view.cpp tests/hit_effects/gxmini.cpp runtime/hle/replay_library.cpp runtime/gx/gx_texture.cpp $(ls app/launcher/*.cpp | grep -v 'launcher_host\|/launcher.cpp\|lobby_')"
OBJS=""
for s in $SRCS; do o=tests/stage_view/obj/$(echo $s | tr / _).o; OBJS="$OBJS $o"
  if [ ! -f $o ] || [ $s -nt $o ]; then echo "$s $o"; fi
done | xargs -r -P 8 -L 1 bash -c 'g++ -std=c++17 -O1 -w -Itests/hit_effects/stub -Itests/hit_effects -include cstddef -Iapp -Iapp/launcher -Iruntime/hle -Iruntime/gx -Ithird_party -c $0 -o $1'
g++ tests/stage_view/obj/*.o -o tests/stage_view/stage_view
echo built
