#!/bin/bash
# Builds tests/highlights/highlights_check on Linux (objects in tests/highlights/obj/, rebuilt when the .cpp is
# newer; delete that folder after changing a header). Run from port/.
set -e
cd "$(dirname "$0")/../.."
mkdir -p tests/highlights/obj
SRCS="tests/highlights/highlights_check.cpp tests/hit_effects/gxmini.cpp app/settings.cpp runtime/hle/replay_library.cpp runtime/gx/gx_texture.cpp $(ls app/launcher/*.cpp | grep -v launcher_host)"
OBJS=""
pids=()
for s in $SRCS; do o=tests/highlights/obj/$(echo $s | tr / _).o; OBJS="$OBJS $o"
  if [ ! -f $o ] || [ $s -nt $o ]; then g++ -std=c++17 -O1 -w -Itests/hit_effects/stub -Itests/hit_effects -include cstddef -Iapp -Iapp/launcher -Iruntime/hle -Iruntime/gx -Iruntime/cosmetics -Ithird_party -c $s -o $o & pids+=($!); fi
  while [ $(jobs -rp | wc -l) -ge 4 ]; do sleep 0.2; done
done
for p in ${pids[@]}; do wait $p; done
case "$(uname)" in MINGW*|MSYS*) LIBS="-static -lgdi32" ;; esac   # the lettering (label_text.cpp)
g++ $OBJS -o tests/highlights/highlights_check $LIBS
echo built
