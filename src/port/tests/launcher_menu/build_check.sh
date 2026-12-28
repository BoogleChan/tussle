#!/bin/bash
# Builds tests/launcher_menu/launcher_menu_check on Linux (objects in tests/launcher_menu/obj/, rebuilt when the .cpp or
# any file it includes is newer: g++ -MMD writes the list beside each). Run from port/.
set -e
cd "$(dirname "$0")/../.."
mkdir -p tests/launcher_menu/obj
SRCS="tests/launcher_menu/launcher_menu_check.cpp tests/hit_effects/gxmini.cpp app/settings.cpp runtime/hle/replay_library.cpp runtime/online/lobby_state.cpp runtime/online/lobby_authority.cpp runtime/online/lobby_tour.cpp runtime/online/lobby_bracket.cpp runtime/online/lobby_iron.cpp runtime/gx/gx_texture.cpp runtime/cosmetics/skin.cpp runtime/cosmetics/pictures.cpp runtime/cosmetics/places.cpp runtime/cosmetics/materials.cpp runtime/cosmetics/store.cpp runtime/cosmetics/match.cpp runtime/cosmetics/nucleus.cpp runtime/cosmetics/downloads.cpp runtime/cosmetics/file_check.cpp runtime/cosmetics/nucleus_net.cpp runtime/cosmetics/nucleus_install.cpp runtime/cosmetics/png_file.cpp runtime/cosmetics/webp_file.cpp runtime/cosmetics/sheik_portrait.cpp runtime/cosmetics/portrait_pose.cpp runtime/cosmetics_audio/library.cpp runtime/cosmetics_audio/lists.cpp runtime/cosmetics_audio/hps_file.cpp runtime/cosmetics_audio/wav_file.cpp runtime/cosmetics_audio/sound_file.cpp runtime/cosmetics_audio/brstm_file.cpp runtime/cosmetics_audio/opus_file.cpp runtime/cosmetics_audio/sfx.cpp tests/launcher_menu/replay_sound_feed.cpp $(ls app/launcher/*.cpp | grep -v -e launcher_host -e replay_audio)"
OBJS=""
stale() {   # stale <source> <object>: it has to be compiled
  [ -f $2 ] && [ -f ${2%.o}.d ] || return 0
  local f
  for f in $(sed 's/^[^:]*: / /; s/\\$//' ${2%.o}.d); do [ ! -e "$f" ] && return 0; [ "$f" -nt $2 ] && return 0; done
  return 1
}
pids=()
for s in $SRCS; do o=tests/launcher_menu/obj/$(echo $s | tr / _).o; OBJS="$OBJS $o"
  # (The sound's file includes the port's own players: the program's host.h, not the stand-in.)
  STUB=-Itests/hit_effects/stub; case $s in */replay_sound_feed.cpp) STUB="-Iruntime/host -Iruntime -Iruntime/ppc";; esac
  if stale $s $o; then g++ -std=c++17 -O1 -w -MMD -MF ${o%.o}.d $STUB -Itests/hit_effects -include cstddef -Iapp -Iapp/launcher -Iruntime/hle -Iruntime/gx -Iruntime/cosmetics -Ithird_party -Iruntime/host -c $s -o $o & pids+=($!); fi
  while [ $(jobs -rp | wc -l) -ge 8 ]; do sleep 0.2; done
done
for p in ${pids[@]}; do wait $p; done
LIBS=""; case "$(uname -s)" in MINGW*|MSYS*) LIBS="-lgdi32 -static";; esac   # label_text.cpp
# libopus (third_party/opus), for opus_file.cpp: built once into obj/opus.
OPUS=tests/launcher_menu/obj/opus
if [ ! -f $OPUS/libopus.a ]; then
  mkdir -p $OPUS
  O=third_party/opus
  for c in $O/celt/*.c $O/silk/*.c $O/silk/float/*.c $O/src/*.c; do
    gcc -O2 -w -DOPUS_BUILD -DUSE_ALLOCA -DHAVE_LRINTF -DHAVE_LRINT -DPACKAGE_VERSION='"1.5.2"' -I$O -I$O/include -I$O/celt -I$O/silk -I$O/silk/float -I$O/src -c $c -o $OPUS/$(echo $c | tr / _).o &
    while [ $(jobs -rp | wc -l) -ge 8 ]; do sleep 0.1; done
  done
  wait
  ar rcs $OPUS/libopus.a $OPUS/*.o
fi
# libwebp's decoder (third_party/libwebp), for webp_file.cpp: built once into obj/webp.
WEBP=tests/launcher_menu/obj/webp
if [ ! -f $WEBP/libwebpdec.a ]; then
  mkdir -p $WEBP
  W=third_party/libwebp
  for c in $W/src/dec/*.c $W/src/dsp/*.c $W/src/utils/*.c; do
    gcc -O2 -w -I$W -c $c -o $WEBP/$(echo $c | tr / _).o &
    while [ $(jobs -rp | wc -l) -ge 8 ]; do sleep 0.2; done
  done
  wait
  ar rcs $WEBP/libwebpdec.a $WEBP/*.o
fi
g++ $OBJS $OPUS/libopus.a $WEBP/libwebpdec.a -o tests/launcher_menu/launcher_menu_check $LIBS
echo built
