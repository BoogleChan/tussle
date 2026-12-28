#!/bin/bash
# Builds clip_check on Linux or MinGW (objects and program in tests/event_clips/obj/, or OBJ; rebuilt when the .cpp or
# any file it includes is newer: g++ -MMD writes the list beside each). Run from port/.
set -e
cd "$(dirname "$0")/../.."
O=${OBJ:-tests/event_clips/obj}   # where the objects and the program go
mkdir -p $O
SRCS="tests/event_clips/clip_check.cpp tests/hit_effects/gxmini.cpp app/settings.cpp runtime/hle/replay_library.cpp runtime/online/lobby_state.cpp runtime/online/lobby_authority.cpp runtime/online/lobby_tour.cpp runtime/online/lobby_bracket.cpp runtime/online/lobby_iron.cpp runtime/gx/gx_texture.cpp runtime/cosmetics/skin.cpp runtime/cosmetics/pictures.cpp runtime/cosmetics/places.cpp runtime/cosmetics/materials.cpp runtime/cosmetics/store.cpp $(ls runtime/cosmetics_audio/*.cpp) $(ls app/launcher/*.cpp | grep -v launcher_host)"
OBJS=""
stale() {   # stale <source> <object>: it has to be compiled
  [ -f $2 ] && [ -f ${2%.o}.d ] || return 0
  local f
  for f in $(sed 's/^[^:]*: / /; s/\\$//' ${2%.o}.d); do [ ! -e "$f" ] && return 0; [ "$f" -nt $2 ] && return 0; done
  return 1
}
pids=()
for s in $SRCS; do o=$O/$(echo $s | tr / _).o; OBJS="$OBJS $o"
  if stale $s $o; then g++ -std=c++17 -O1 -w -MMD -MF ${o%.o}.d -Itests/hit_effects/stub -Itests/hit_effects -include cstddef -Iapp -Iapp/launcher -Iruntime/hle -Iruntime/gx -Iruntime/cosmetics -Iruntime/cosmetics_audio -Iruntime/host -Ithird_party -c $s -o $o & pids+=($!); fi
  while [ $(jobs -rp | wc -l) -ge 8 ]; do sleep 0.2; done
done
for p in ${pids[@]}; do wait $p; done
LIBS=""; case "$(uname -s)" in MINGW*|MSYS*) LIBS="-lgdi32 -static";; esac   # label_text.cpp
g++ $OBJS -o $O/clip_check $LIBS
echo built
