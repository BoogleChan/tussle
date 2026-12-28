#!/bin/bash
# build.sh : compile the probe from $HOME/work/src (a copy of src/port), objects cached in src/obj, 4 at a time
cd $HOME/work/src; mkdir -p obj
F="tests/state_compare/probe.cpp tests/hit_effects/gxmini.cpp app/launcher/canvas.cpp app/launcher/hsd_model.cpp app/launcher/hsd_anim.cpp app/launcher/fighter_model.cpp app/launcher/fighter_dynamics.cpp app/launcher/stadium_screen.cpp app/launcher/stage_model.cpp app/launcher/menu_art.cpp app/launcher/match_hud.cpp app/launcher/particles.cpp app/launcher/effects.cpp app/launcher/effects_fighters.cpp app/launcher/effects_articles.cpp app/launcher/effects_sounds.cpp app/launcher/effects_colanim.cpp app/launcher/col_anim.cpp app/launcher/hit_detect.cpp app/launcher/match_camera.cpp runtime/hle/replay_library.cpp runtime/gx/gx_texture.cpp"
fail=0; n=0
for f in $F; do o=obj/$(echo $f|tr / _).o
  if [ ! -f $o ] || [ $f -nt $o ] || [ -n "$(find app runtime -name '*.h' -newer $o | head -1)" ]; then
    ( g++ -std=c++17 -O2 -w -include cstddef -include cstring -Itests/hit_effects/stub -Iapp/launcher -Iruntime/hle -Iruntime/gx -Ithird_party -c $f -o $o.tmp && mv $o.tmp $o || { echo "FAIL $f"; rm -f $o.tmp; } ) &
    n=$((n+1)); [ $((n % 4)) = 0 ] && wait
  fi
done
wait
for f in $F; do o=obj/$(echo $f|tr / _).o; [ $f -nt $o ] && { echo "NOT BUILT $f"; fail=1; }; done
[ $fail = 0 ] && g++ obj/*.o -Wl,--wrap=_ZNK8launcher8HsdModel4drawERNS_6CanvasERKNS_6View3DE -o ../probe && echo BUILD OK
