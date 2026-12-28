#!/bin/bash
# Builds tests/cosmetics/coverage/stage_render (what a skin can't reach on a stage) with g++: the launcher's stage model
# and the checks' stand-ins for the game, as tests/stage_view/build.sh builds its program. Run from src/port.
#   bash tests/cosmetics/coverage/stage_build.sh && ../../build-cosmetics-coverage/stage_render <model_files> <main.dol> <out> all
set -e
cd "$(dirname "$0")/../../.."
O=../../build-cosmetics-coverage/stage; mkdir -p $O
F="-std=c++17 -O1 -w -Itests/hit_effects/stub -Itests/hit_effects -include cstddef -Iapp -Iapp/launcher -Iruntime/hle -Iruntime/gx -Iruntime/cosmetics -Ithird_party"
SRCS="tests/cosmetics/coverage/stage_render.cpp tests/hit_effects/gxmini.cpp runtime/hle/replay_library.cpp runtime/gx/gx_texture.cpp runtime/cosmetics/skin.cpp runtime/cosmetics/places.cpp runtime/cosmetics/portrait_pose.cpp runtime/cosmetics/pictures.cpp runtime/cosmetics/materials.cpp runtime/cosmetics/store.cpp runtime/cosmetics/match.cpp runtime/cosmetics/nucleus.cpp runtime/cosmetics/downloads.cpp runtime/cosmetics/file_check.cpp runtime/cosmetics/sheik_portrait.cpp $(ls app/launcher/*.cpp | grep -v 'launcher_host\|/launcher.cpp\|lobby_\|replay_audio\|cosmetics_ui\|highlights\|event_clip\|tour_kit\|label_text')"
OBJS=""
for s in $SRCS; do o=$O/$(echo $s | tr / _).o; OBJS="$OBJS $o"
  if [ ! -f $o ] || [ $s -nt $o ]; then echo "$s $o"; fi
done | xargs -r -P 8 -L 1 bash -c "g++ $F -c \$0 -o \$1"
for s in $SRCS; do OBJS2="$OBJS2 $O/$(echo $s | tr / _).o"; done
LIBS=""; case "$(uname -s)" in MINGW*|MSYS*) LIBS="-static -lgdi32";; esac
g++ $OBJS2 -o ../../build-cosmetics-coverage/stage_render $LIBS
echo built
